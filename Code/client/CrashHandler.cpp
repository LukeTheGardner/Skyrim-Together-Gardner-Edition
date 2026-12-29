#include <BranchInfo.h>
#include "CrashHandler.h"
#include "VersionDb.h"

#include <Forms/TESForm.h>
#include <Gardner/CrashPlace.h>
#include <Gardner/Edition.h>
#include <TiltedCore/Filesystem.hpp>

#include <DbgHelp.h>
#include <Windows.h>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <strsafe.h>

using time_point = std::chrono::system_clock::time_point;

std::string SerializeTimePoint(const time_point& time, const std::string& format)
{
    std::time_t tt = std::chrono::system_clock::to_time_t(time);
    std::tm tm = *std::gmtime(&tt); // GMT (UTC)
    // std::tm tm = *std::localtime(&tt); //Locale time-zone, usually UTC by default.
    std::stringstream ss;
    ss << std::put_time(&tm, format.c_str());
    return ss.str();
}

namespace
{
// The game and this client are one program at a fixed place, everything else is a library.
std::string Describe(const uintptr_t aAddress)
{
    const auto program = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(aAddress), &module))
        return fmt::format("{:X}", aAddress);
    if (reinterpret_cast<uintptr_t>(module) == program)
    {
        const auto place = Gardner::CrashPlace::Find(VersionDb::Get().GetIdMap(), aAddress - program);
        return place ? fmt::format("{:X} game {}+{:X}", aAddress, place->Id, place->Behind) : fmt::format("{:X} client", aAddress);
    }
    char path[MAX_PATH]{};
    GetModuleFileNameA(module, path, MAX_PATH);
    // Only the name of the file. Its folder can hold the name of a person.
    const std::string_view name(path);
    return fmt::format("{:X} {}+{:X}", aAddress, name.substr(name.find_last_of('\\') + 1), aAddress - reinterpret_cast<uintptr_t>(module));
}

bool IsCode(const uintptr_t aAddress)
{
    MEMORY_BASIC_INFORMATION page{};
    constexpr DWORD kRuns = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    return aAddress > 0x10000 && VirtualQuery(reinterpret_cast<const void*>(aAddress), &page, sizeof(page)) && page.Type == MEM_IMAGE && (page.Protect & kRuns);
}

// Whatever on the stack points into code, the latest first. Some of it is left from earlier calls, but the way to the crash is
// always among it. That is enough to find the cause without the big file.
void WriteTrail(const CONTEXT& acContext)
{
    constexpr size_t kWords = 1024, kMost = 48;
    const auto* pWord = reinterpret_cast<const uintptr_t*>(acContext.Rsp & ~7ull);
    const auto* pEnd = std::min(pWord + kWords, reinterpret_cast<const uintptr_t*>(reinterpret_cast<const NT_TIB*>(NtCurrentTeb())->StackBase));
    for (size_t found = 0; pWord < pEnd && found < kMost; ++pWord)
    {
        if (!IsCode(*pWord))
            continue;
        spdlog::error("  {:2} {}", found++, Describe(*pWord));
    }
}

// The system does the reading, so a wrong address is only an answer and not another fault.
template <class T> bool Read(const uintptr_t aAddress, T& aValue) noexcept
{
    return aAddress > 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(aAddress), &aValue, sizeof(T), nullptr);
}

// The class of an object of the game, and the number of a form. The compiler leaves a record of every class in front of the list of
// its functions. The name that somebody has in the game is not written down, it can be that of a person.
std::string DescribeObject(const uintptr_t aAddress)
{
    struct { uint32_t Signature, Inside, Unused, Type, Bases, Own; } record{};
    struct { uint32_t Signature, Kind, Count, List; } bases{};
    const auto program = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    uintptr_t functions{}, place{};
    // Such a record knows where it is itself. Nothing else can be taken for one.
    if (!Read(aAddress, functions) || !Read(functions - sizeof(place), place) || !Read(place, record) || record.Signature != 1 ||
        program + record.Own != place)
        return {};
    const auto name = [program](const uint32_t aType)
    {
        char text[64]{};
        if (!Read(program + aType + 2 * sizeof(uintptr_t), text) || std::string_view(text, 3) != ".?A")
            return std::string{};
        const std::string_view whole(text + 4, sizeof(text) - 5);
        return std::string(whole.substr(0, std::min(whole.find("@@"), whole.find('\0'))));
    };
    const auto type = name(record.Type);
    if (type.empty() || !Read(program + record.Bases, bases))
        return type;
    for (uint32_t i = 0; i < std::min(bases.Count, 32u); ++i)
    {
        uint32_t entry{}, form{};
        struct { uint32_t Type, Contained, Inside; } base{};
        if (Read(program + bases.List + i * sizeof(entry), entry) && Read(program + entry, base) && !base.Inside && name(base.Type) == "TESForm" &&
            Read(aAddress - record.Inside + offsetof(TESForm, formID), form))
            return fmt::format("{} {:X}", type, form);
    }
    return type;
}

// What the code was busy with: whatever the registers and the nearest part of the stack point to
void WriteObjects(const CONTEXT& acContext)
{
    constexpr size_t kWords = 128, kMost = 16;
    constexpr const char* kRegisters[]{"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
    static_assert(offsetof(CONTEXT, R15) - offsetof(CONTEXT, Rax) == (std::size(kRegisters) - 1) * sizeof(DWORD64));
    std::vector<uintptr_t> known;
    for (size_t i = 0; i < std::size(kRegisters) + kWords && known.size() < kMost; ++i)
    {
        const bool isRegister = i < std::size(kRegisters);
        const auto behind = isRegister ? 0 : (i - std::size(kRegisters)) * sizeof(uintptr_t);
        uintptr_t address{};
        if (isRegister)
            address = (&acContext.Rax)[i];
        else if (!Read((acContext.Rsp & ~7ull) + behind, address))
            break;
        if (std::ranges::find(known, address) != known.end())
            continue;
        const auto object = DescribeObject(address);
        if (object.empty())
            continue;
        known.push_back(address);
        spdlog::error("  {} {}", isRegister ? kRegisters[i] : fmt::format("+{:X}", behind), object);
    }
}
}

LONG WINAPI VectoredExceptionHandler(PEXCEPTION_POINTERS pExceptionInfo)
{
    // This also hears of faults that a mod expects and handles by itself. So the first one does not have to be the crash, and
    // the game may well go on after it.
    constexpr int kDescribed = 5;
    static int alreadyCrashed = 0;
    thread_local bool describing = false;
    auto retval = EXCEPTION_CONTINUE_SEARCH;
    if (pExceptionInfo->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || describing)
        return retval;

    // Serialize 
    static std::mutex singleThreaded;
    const std::lock_guard lock{singleThreaded};

    if (alreadyCrashed < kDescribed)
    {
        describing = true;
        const bool first = alreadyCrashed++ == 0;
        spdlog::critical (__FUNCTION__ ": crash occurred!"); 
        
        spdlog::error(__FUNCTION__ ": exception code is {:x}, at address {}, flags {:x} ",
                      pExceptionInfo->ExceptionRecord->ExceptionCode,
                      pExceptionInfo->ExceptionRecord->ExceptionAddress,
                      pExceptionInfo->ExceptionRecord->ExceptionFlags);
        const auto* pDetails = pExceptionInfo->ExceptionRecord->ExceptionInformation;
        spdlog::error("{} on Skyrim {}: {} {:X} at {}", Gardner::kEdition, VersionDb::Get().GetLoadedVersionString(),
                      pDetails[0] == 1 ? "write to" : pDetails[0] == 8 ? "jump to" : "read of", pDetails[1],
                      Describe(reinterpret_cast<uintptr_t>(pExceptionInfo->ExceptionRecord->ExceptionAddress)));
        // The rest may fail in a broken program.
        spdlog::default_logger()->flush();
        WriteTrail(*pExceptionInfo->ContextRecord);
        spdlog::default_logger()->flush();
        WriteObjects(*pExceptionInfo->ContextRecord);
        spdlog::default_logger()->flush();

#if (IS_MASTER)
        volatile static bool bMiniDump = false;
#else
        volatile static bool bMiniDump = true;
#endif
        if (bMiniDump && first)
        {
            HANDLE hDumpFile = INVALID_HANDLE_VALUE;
            std::string file;
            bool written = false;
            DWORD error = ERROR_SUCCESS;
            try
            {
                MINIDUMP_EXCEPTION_INFORMATION M;

                M.ThreadId = GetCurrentThreadId();
                M.ExceptionPointers = pExceptionInfo;
                M.ClientPointers = 0;

                std::ostringstream oss;
                oss << "crash_" << SerializeTimePoint(std::chrono::system_clock::now(), "UTC_%Y-%m-%d_%H-%M-%S")
                    << ".dmp";

                // Beside the log. The name of the running program is that of the game, whose folder nobody would look in.
                auto subPath = TiltedPhoques::GetPath() / "logs";

                CrashHandler::RemovePreviousDump(subPath);

                subPath /= oss.str();

                file = subPath.string();
                hDumpFile = CreateFileA(file.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

                // baseline settings from https://stackoverflow.com/a/63123214/5273909
                // Without the data segments. One of them is the whole gigabyte that is kept free for the game, and nobody can send that.
                auto dumpSettings = MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithProcessThreadData | MiniDumpWithHandleData |
                                    MiniDumpWithThreadInfo |
                                    /*
                                    //MiniDumpWithPrivateReadWriteMemory | // this one gens bad dump
                                    MiniDumpWithUnloadedModules |
                                    MiniDumpWithFullMemoryInfo |
                                    MiniDumpWithTokenInformation |
                                    MiniDumpWithPrivateWriteCopyMemory |
                                    */
                                    0;

                written = hDumpFile != INVALID_HANDLE_VALUE &&
                          MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hDumpFile, (MINIDUMP_TYPE)dumpSettings,
                                            (pExceptionInfo) ? &M : NULL, NULL, NULL);
                if (!written)
                    error = GetLastError();
            }
            catch (...) // Mini-dump is best effort only.
            {
            }

            if (hDumpFile != INVALID_HANDLE_VALUE)
            {
                CloseHandle(hDumpFile);
                // Nobody can read half of one, and somebody would send it.
                if (!written)
                    DeleteFileA(file.c_str());
            }
            if (written)
                spdlog::critical(__FUNCTION__ ": coredump created -> flush logs.");
            else
                spdlog::critical(__FUNCTION__ ": coredump failed with error {:X}, this log is all there is.", error);
        }

        // Something in STR breaks top-level unhandled exception filters.
        // The Win API for them is pretty clunky (non-atomic, not chainable), 
        // but they can do some important things. If someone actually set one
        // they probably meant it; make sure it actually runs.
        // This will make more CrashLogger mods work with STR.

        // Get the current unhandled exception filter. If it has changed
        // from when STR started up, invoke it here.
        LPTOP_LEVEL_EXCEPTION_FILTER pCurrentUnhandledExceptionFilter = SetUnhandledExceptionFilter(CrashHandler::GetOriginalUnhandledExceptionFilter());
        SetUnhandledExceptionFilter(pCurrentUnhandledExceptionFilter);
        if (first && pCurrentUnhandledExceptionFilter != CrashHandler::GetOriginalUnhandledExceptionFilter())
        {
            spdlog::critical(__FUNCTION__ ": UnhandledExceptionFilter() workaround triggered.");

            singleThreaded.unlock();        // Might reenter, but is safe at this point.
            if ((*pCurrentUnhandledExceptionFilter)(pExceptionInfo) == EXCEPTION_CONTINUE_EXECUTION)
                retval = EXCEPTION_CONTINUE_EXECUTION;
            singleThreaded.lock();
        }

        // Shutting the log down here would take it away from everybody else, and their next line would be a crash of its own.
        spdlog::default_logger()->flush();
        describing = false;
    }
    return retval;
}

LPTOP_LEVEL_EXCEPTION_FILTER CrashHandler::m_pUnhandled;
CrashHandler::CrashHandler()
{
    // Record the original (or as close as we can get) top-level unhandled exception handler.
    // We grab this so we can see if it is changed, presumably by a mod or even graphics drivers.
    // Something in STR breaks unhandled exception handling, so we'll fake it if necessary.
    // This is the only way to get the current setting, but the race is small.
    m_pUnhandled = SetUnhandledExceptionFilter(NULL);
    SetUnhandledExceptionFilter(m_pUnhandled);

    m_handler = AddVectoredExceptionHandler(1, &VectoredExceptionHandler);
}

CrashHandler::~CrashHandler()
{
}

void CrashHandler::RemovePreviousDump(std::filesystem::path path)
{
    for (auto& entry : std::filesystem::directory_iterator(path))
    {
        if (Gardner::IsCrashFile(entry.path().filename().string()))
        {
            DeleteFileA(entry.path().string().c_str());
        }
    }
}
