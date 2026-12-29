#pragma once

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

namespace Gardner
{
// Where this edition keeps its saves. Both launchers give the game a home of its own and the same folder in it.
inline std::filesystem::path SaveFolder()
{
    wchar_t* pHome = nullptr;
    size_t size = 0;
    if (_wdupenv_s(&pHome, &size, L"USERPROFILE") || !pHome)
        return {};
    const std::filesystem::path home = pHome;
    std::free(pHome);
    return home / "Documents" / "My Games" / "Skyrim Special Edition" / "GardnerAlphaSaves";
}

// When the game has last written an autosave. It only looks at names, sizes and times, and never opens a save.
// Empty if the folder can't be read, which says nothing about the saves. Without a folder there is none yet.
inline std::optional<std::filesystem::file_time_type> LastAutosave(const std::filesystem::path& acFolder)
{
    std::error_code error;
    auto newest = std::filesystem::file_time_type::min();
    std::filesystem::directory_iterator file(acFolder, error);
    for (; !error && file != std::filesystem::directory_iterator(); file.increment(error))
    {
        const std::wstring name = file->path().filename().wstring();
        if (name.rfind(L"Autosave", 0) != 0 || file->path().extension() != L".ess")
            continue;
        std::error_code gone;
        const auto size = file->file_size(gone); // On a full disk only the name may be there.
        if (gone || !size)
            continue;
        if (const auto time = file->last_write_time(gone); !gone)
            newest = std::max(newest, time);
    }
    if (error && error != std::errc::no_such_file_or_directory)
        return std::nullopt;
    return newest;
}
}
