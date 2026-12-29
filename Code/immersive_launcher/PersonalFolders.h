#pragma once

#include "AlphaProfile.h"
#include <KnownFolders.h>
#include <objbase.h>

// The two optional local display modules import their own Windows folder APIs.
// Use only this game's process and only the known folder IDs in its private profile.
namespace Gardner::Alpha
{
inline decltype(&SHGetFolderPathA) s_folderOriginal{};
inline decltype(&SHGetKnownFolderPath) s_knownOriginal{};

inline HRESULT WINAPI PersonalFolder(HWND aWindow, int aFolder, HANDLE aToken, DWORD aFlags, LPSTR apPath) noexcept
{
    switch (aFolder & ~CSIDL_FLAG_MASK)
    {
    case CSIDL_PERSONAL:
    case CSIDL_LOCAL_APPDATA:
    case CSIDL_APPDATA:
    case CSIDL_PROFILE:
        if (!aToken && (aFlags == SHGFP_TYPE_CURRENT || aFlags == SHGFP_TYPE_DEFAULT))
            return GameFolder(aWindow, aFolder, nullptr, SHGFP_TYPE_CURRENT, apPath);
    }
    return s_folderOriginal(aWindow, aFolder, aToken, aFlags, apPath);
}

inline HRESULT WINAPI PersonalKnownFolder(REFKNOWNFOLDERID aId, DWORD aFlags, HANDLE aToken, PWSTR* apPath) noexcept
{
    int folder = -1;
    if (IsEqualGUID(aId, FOLDERID_Documents))
        folder = CSIDL_PERSONAL;
    else if (IsEqualGUID(aId, FOLDERID_LocalAppData))
        folder = CSIDL_LOCAL_APPDATA;
    else if (IsEqualGUID(aId, FOLDERID_RoamingAppData))
        folder = CSIDL_APPDATA;
    else if (IsEqualGUID(aId, FOLDERID_Profile))
        folder = CSIDL_PROFILE;
    if (folder < 0 || aToken)
        return s_knownOriginal(aId, aFlags, aToken, apPath);
    if (!apPath)
        return E_INVALIDARG;
    *apPath = nullptr;
    char path[MAX_PATH]{};
    const HRESULT status = GameFolder(nullptr, folder, nullptr, SHGFP_TYPE_CURRENT, path);
    if (FAILED(status))
        return status;
    const int length = MultiByteToWideChar(CP_ACP, 0, path, -1, nullptr, 0);
    if (!length)
        return E_FAIL;
    PWSTR pPath = static_cast<PWSTR>(CoTaskMemAlloc(length * sizeof(wchar_t)));
    if (!pPath)
        return E_OUTOFMEMORY;
    if (!MultiByteToWideChar(CP_ACP, 0, path, -1, pPath, length))
    {
        CoTaskMemFree(pPath);
        return E_FAIL;
    }
    *apPath = pPath;
    return S_OK;
}
}
