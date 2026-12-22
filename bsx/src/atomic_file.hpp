// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace bsx {
// Writes a temporary file beside path and moves it over path, so a crash leaves the old file or
// the new one, never half of it. what names the file in err.
inline bool atomic_write(const std::filesystem::path& path, std::string_view bytes,
                         const std::string& what, std::string& err) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            err = "cannot create " + what + " directory: " + ec.message();
            return false;
        }
    }

    static std::atomic<std::uint64_t> serial{0};
    const auto seq = serial.fetch_add(1, std::memory_order_relaxed) + 1;
#if defined(_WIN32)
    const unsigned long pid = static_cast<unsigned long>(::GetCurrentProcessId());
#else
    const unsigned long pid = static_cast<unsigned long>(::getpid());
#endif
    auto tmp = path;
    tmp += ".tmp." + std::to_string(pid) + "." + std::to_string(seq);
#if defined(_WIN32)
    tmp += "." + std::to_string(::GetCurrentThreadId());
#endif

    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            err = "cannot create temporary " + what;
            return false;
        }
        if (!bytes.empty()) {
            out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        }
        out.close();
        if (!out) {
            err = "cannot write temporary " + what;
            std::filesystem::remove(tmp, ec);
            return false;
        }
    }

#if defined(_WIN32)
    if (!::MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD last_err = ::GetLastError();
        std::filesystem::remove(tmp, ec);
        err = "MoveFileExW failed with error " + std::to_string(last_err);
        return false;
    }
#else
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        const std::string msg = ec.message();
        std::filesystem::remove(tmp, ec);
        err = "rename failed: " + msg;
        return false;
    }
#endif
    return true;
}
}  // namespace bsx
