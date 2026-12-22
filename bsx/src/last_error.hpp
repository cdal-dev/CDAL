// Keeps the thread's LastError as the game's own code left it across BSX's work in a detour.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace bsx {
// At entry it holds the caller's value. restore() just before the original function, so that sees
// it; capture() right after it; the destructor hands the original's value back to the game.
class LastError {
public:
    LastError() noexcept { capture(); }
    ~LastError() { restore(); }
    LastError(const LastError&) = delete;
    LastError& operator=(const LastError&) = delete;
#if defined(_WIN32)
    void capture() noexcept { value_ = ::GetLastError(); }
    void restore() const noexcept { ::SetLastError(value_); }
private:
    DWORD value_ = 0;
#else
    void capture() noexcept {}
    void restore() const noexcept {}
#endif
};
}  // namespace bsx
