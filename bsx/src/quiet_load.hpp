// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace bsx {

// LoadLibraryExW without Windows' own error box. For a damaged DLL that box would hold the game's
// start until someone clicks it, and behind a full-screen game nobody sees it (PF-832b).
// GetLastError() is the load's own error when this returns null.
inline HMODULE load_library_quiet(const wchar_t* path, DWORD flags) {
    DWORD mode = 0;
    const BOOL quiet = ::SetThreadErrorMode(::GetThreadErrorMode() | SEM_FAILCRITICALERRORS, &mode);
    const HMODULE m = ::LoadLibraryExW(path, nullptr, flags);
    const DWORD error = ::GetLastError();
    if (quiet) ::SetThreadErrorMode(mode, nullptr);
    ::SetLastError(error);
    return m;
}

}  // namespace bsx
#endif
