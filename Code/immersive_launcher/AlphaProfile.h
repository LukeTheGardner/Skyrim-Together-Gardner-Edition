#pragma once

#include <Windows.h>
#include <ShlObj.h>
#include <cstdio>
#include <cstring>
#include <cwchar>

namespace Gardner::Alpha
{
inline constexpr char kSavePath[] = "GardnerAlphaSaves\\";
inline bool s_gameFoldersBound = false;

// Both the host and the player kit use a private profile. Active selects kit-specific behavior.
// All mutable paths are derived from the player home, never the input game.
struct PlayerPaths
{
    char Runtime[MAX_PATH]{}, Profile[MAX_PATH]{}, Documents[MAX_PATH]{}, Local[MAX_PATH]{}, Roaming[MAX_PATH]{};
    char Ini[MAX_PATH]{}, Custom[MAX_PATH]{};
    wchar_t Game[MAX_PATH]{}, GameExe[MAX_PATH]{}, Client[MAX_PATH]{};
    bool Active{false};
    bool Display144{false};
};
inline PlayerPaths s_player;
inline bool s_otherFolderApi = false;

inline bool PlainPath(const char* apPath, const char* apSuffix) noexcept
{
    char full[MAX_PATH]{};
    const DWORD length = GetFullPathNameA(apPath, MAX_PATH, full, nullptr);
    const size_t suffix = std::strlen(apSuffix);
    return length > suffix + 2 && length < MAX_PATH && full[1] == ':' && full[2] == '\\' &&
           !_stricmp(full, apPath) && !_stricmp(full + length - suffix, apSuffix);
}

inline bool PlayerPathsFromEnvironment() noexcept
{
    char home[MAX_PATH]{}, game[MAX_PATH]{}, client[MAX_PATH]{}, stamp[MAX_PATH]{};
    const DWORD h = GetEnvironmentVariableA("GARDNER_PLAYER_HOME", home, MAX_PATH);
    const DWORD g = GetEnvironmentVariableA("GARDNER_PLAYER_GAME", game, MAX_PATH);
    auto& p = s_player;
    p.Active = h != 0 || g != 0;
    if (p.Active)
    {
        if (!h || !g || h > 145 || g > 165 || !PlainPath(home, "\\GardnerCD2\\Player") ||
            !PlainPath(game, "\\Game") || !_strnicmp(home, game, h < g ? h : g))
            return false;
        if (sprintf_s(stamp, "%s\\FamilySkyrim-1.8.4.txt", game) <= 0 ||
            GetFileAttributesA(stamp) == INVALID_FILE_ATTRIBUTES ||
            sprintf_s(client, "%s\\Client\\SkyrimTogether.exe", home) <= 0 ||
            sprintf_s(p.Profile, "%s\\Profile", home) <= 0)
            return false;
    }
    else
    {
#ifdef TP_SKYRIM_1_6_1170
        // The host launcher sets USERPROFILE for this process only. Derive the
        // installation root from that profile, never from the working directory.
        constexpr char suffix[] = "\\Profiles\\GardnerEdition\\Alpha";
        const DWORD length = GetEnvironmentVariableA("USERPROFILE", home, MAX_PATH);
        if (!length || length > 165 || !PlainPath(home, suffix) || strcpy_s(p.Profile, home) != 0)
            return false;
        home[length - (sizeof(suffix) - 1)] = '\0';
        if (sprintf_s(game, "%s\\Game\\GardnerEdition\\Alpha-1170", home) <= 0 ||
            sprintf_s(client, "%s\\Data\\SkyrimTogetherReborn\\SkyrimTogether.exe", game) <= 0)
            return false;
#else
        return false;
#endif
    }

    if (sprintf_s(p.Runtime, "%s\\SkyrimSE.exe", game) <= 0 ||
        sprintf_s(p.Documents, "%s\\Documents", p.Profile) <= 0 ||
        sprintf_s(p.Local, "%s\\AppData\\Local", p.Profile) <= 0 ||
        sprintf_s(p.Roaming, "%s\\AppData\\Roaming", p.Profile) <= 0 ||
        sprintf_s(p.Ini, "%s\\My Games\\Skyrim Special Edition\\Skyrim.ini", p.Documents) <= 0 ||
        sprintf_s(p.Custom, "%s\\My Games\\Skyrim Special Edition\\SkyrimCustom.ini", p.Documents) <= 0)
        return false;
    if (!MultiByteToWideChar(CP_ACP, 0, game, -1, p.Game, MAX_PATH) ||
        !MultiByteToWideChar(CP_ACP, 0, p.Runtime, -1, p.GameExe, MAX_PATH) ||
        !MultiByteToWideChar(CP_ACP, 0, client, -1, p.Client, MAX_PATH))
        return false;

    // Snapshot the private panel's opt-in before any native folders are bound.
    // Only the newer Steam runtime has a verified guest display kit.
#ifndef TP_SKYRIM_1_6_1170
    wchar_t display[2]{};
    p.Display144 = GetEnvironmentVariableW(L"GARDNER_PLAYER_144", display, 2) == 1 && display[0] == L'1';
#endif
    return true;
}

// The 1.6.1170 engine requests its folders through shell32!SHGetFolderPathA.
// Use the existing launcher callback solely for the game's own named import.
// Neither the desktop, the registry nor Steam's folder mapping is changed.
inline HRESULT WINAPI GameFolder(HWND, int aFolder, HANDLE apToken, DWORD aFlags, LPSTR apPath) noexcept
{
    if (!apPath)
        return E_INVALIDARG;
    apPath[0] = '\0';
    if (apToken || aFlags != SHGFP_TYPE_CURRENT)
        return E_ACCESSDENIED;

    const char* pRoot = nullptr;
    switch (aFolder & ~CSIDL_FLAG_MASK)
    {
    case CSIDL_PERSONAL: pRoot = s_player.Documents; break;
    case CSIDL_LOCAL_APPDATA: pRoot = s_player.Local; break;
    case CSIDL_APPDATA: pRoot = s_player.Roaming; break;
    case CSIDL_PROFILE: pRoot = s_player.Profile; break;
    default: return E_ACCESSDENIED;
    }

    const DWORD attributes = GetFileAttributesA(pRoot);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return E_FAIL;
    return strcpy_s(apPath, MAX_PATH, pRoot) == 0 ? S_OK : E_FAIL;
}

inline FARPROC GameFunction(HMODULE aModule, const char* apName) noexcept
{
    if (aModule == GetModuleHandleW(L"shell32.dll") && std::strcmp(apName, "SHGetFolderPathA") == 0)
    {
        s_gameFoldersBound = true;
        return reinterpret_cast<FARPROC>(&GameFolder);
    }
    if (aModule == GetModuleHandleW(L"shell32.dll") &&
        (!std::strncmp(apName, "SHGetKnownFolder", 16) || !std::strncmp(apName, "SHGetFolderPath", 15) ||
         !std::strncmp(apName, "SHGetSpecialFolder", 18)))
        s_otherFolderApi = true;
    return GetProcAddress(aModule, apName);
}

inline bool SaveOverride(const char* apIni) noexcept
{
    char buffer[MAX_PATH]{};
    const DWORD length = GetPrivateProfileStringA("General", "SLocalSavePath", "", buffer, MAX_PATH, apIni);
    return length == sizeof(kSavePath) - 1 && std::strcmp(buffer, kSavePath) == 0;
}

inline bool Arguments(int aArgc, char** apArgv) noexcept
{
    return aArgc == 3 && std::strcmp(apArgv[1], "--exePath") == 0 && std::strcmp(apArgv[2], s_player.Runtime) == 0;
}

inline bool Ready(int aArgc, char** apArgv, const char* apBuild) noexcept
{
    char session[128]{};
    wchar_t client[MAX_PATH]{};
    const DWORD count = GetEnvironmentVariableA("GARDNER_ALPHA_BUILD", session, sizeof(session));
    const DWORD length = GetModuleFileNameW(nullptr, client, MAX_PATH);
    if (!count || count >= sizeof(session) || std::strcmp(session, apBuild) || !length || length >= MAX_PATH ||
        !PlayerPathsFromEnvironment() || !Arguments(aArgc, apArgv))
        return false;
    return !_wcsicmp(client, s_player.Client) && SaveOverride(s_player.Ini) && SaveOverride(s_player.Custom);
}
}
