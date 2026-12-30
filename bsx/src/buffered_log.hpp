// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace bsx {
enum class LogUrgency {
    Normal,     // per-plugin rate-limited, buffered, flushed on background thread
    Diagnostic, // bypasses per-plugin rate limit, wakes background thread, never blocks caller on file I/O
    Critical,   // bypasses per-plugin rate limit, writes to OS file handle immediately (no FlushFileBuffers)
};

class BufferedLog {
public:
    static constexpr unsigned lines_per_second = 100;
    static constexpr std::size_t capacity = 256 * 1024;
    static constexpr std::size_t diagnostic_headroom = 64 * 1024;
    static constexpr std::size_t message_limit = 2048;
    BufferedLog(const std::filesystem::path& path, std::function<void()> maintenance);
    ~BufferedLog();
    void write(const std::string& name, bsx_log_level level, const std::string& message, LogUrgency urgency);
    void write(const std::string& name, bsx_log_level level, const std::string& message, bool critical = false);
    void flush();
    // Fatal-exception / process-detach path: never wait for a possibly stopped writer.
    void try_flush() noexcept;
private:
    struct Rate {
        std::chrono::steady_clock::time_point start{};
        unsigned count = 0;
        std::uint64_t suppressed = 0;
    };
    bool has_pending_locked() const noexcept;
    void take_pending_locked(std::string& out);
    void write_batch_locked(const std::string& data) noexcept;
    void run();
    // Lock order whenever both are held: io_mutex_ before mutex_.
    // Normal and Diagnostic writes hold only mutex_, never blocking on file I/O.
    std::mutex io_mutex_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::ofstream file_;
    void* raw_handle_ = nullptr; // append-only Windows handle shared by worker, critical, and VEH flushes
    std::string io_buffer_;      // guarded by io_mutex_; swapped with pending_ to avoid per-flush allocations
    std::string pending_;
    std::map<std::string, Rate> rates_;
    std::uint64_t overflow_ = 0;
    bool flush_requested_ = false;
    bool stopping_ = false;
    std::function<void()> maintenance_;
    std::thread worker_;
};
}
