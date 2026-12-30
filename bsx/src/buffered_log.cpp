// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "buffered_log.hpp"
#include <cstdio>
#include <cstring>
#include <ctime>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace bsx {
namespace {
std::filesystem::path rotate_target(const std::filesystem::path& path) {
    auto stem = path.stem();
    stem += ".old";
    stem += path.extension();
    return path.parent_path() / stem;
}
void rotate_previous(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return;
    const auto old = rotate_target(path);
#ifdef _WIN32
    ::MoveFileExW(path.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING);
#else
    std::filesystem::rename(path, old, ec);
#endif
}
std::ofstream open_rotated(const std::filesystem::path& path) {
    rotate_previous(path);
#ifdef _WIN32
    return std::ofstream();
#else
    {
        std::ofstream trunc_out(path, std::ios::binary | std::ios::trunc);
    }
    return std::ofstream(path, std::ios::binary | std::ios::app);
#endif
}
}  // namespace

BufferedLog::BufferedLog(const std::filesystem::path& path, std::function<void()> maintenance)
    : file_(open_rotated(path)), maintenance_(std::move(maintenance)) {
#ifdef _WIN32
    HANDLE trunc_h = ::CreateFileW(path.c_str(), GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (trunc_h != INVALID_HANDLE_VALUE) ::CloseHandle(trunc_h);
    HANDLE h = ::CreateFileW(path.c_str(), FILE_APPEND_DATA,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) raw_handle_ = h;
#endif
    io_buffer_.reserve(capacity);
    pending_.reserve(capacity);
    worker_ = std::thread([this] { run(); });
}
BufferedLog::~BufferedLog() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_ = true; }
    wake_.notify_one();
    worker_.join();
#ifdef _WIN32
    if (raw_handle_) {
        ::CloseHandle(static_cast<HANDLE>(raw_handle_));
        raw_handle_ = nullptr;
    }
#endif
}
void BufferedLog::write(const std::string& name, bsx_log_level level, const std::string& message, bool critical) {
    write(name, level, message, critical ? LogUrgency::Critical : LogUrgency::Normal);
}
void BufferedLog::write(const std::string& name, bsx_log_level level, const std::string& message, LogUrgency urgency) {
    const auto now = std::chrono::steady_clock::now();
    const bool bypass_rate = urgency != LogUrgency::Normal;
    std::unique_lock<std::mutex> io_lock;
    if (urgency == LogUrgency::Critical) io_lock = std::unique_lock<std::mutex>(io_mutex_);
    bool wake_worker = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!bypass_rate && !name.empty()) {
            auto& rate = rates_[name];
            if (now - rate.start >= std::chrono::seconds(1)) { rate.start = now; rate.count = 0; }
            if (rate.count >= lines_per_second) { ++rate.suppressed; return; }
            ++rate.count;
        }
        const auto wall = std::chrono::system_clock::now();
        const auto t = std::chrono::system_clock::to_time_t(wall);
        std::tm tm{};
#ifdef _WIN32
        ::localtime_s(&tm, &t);
#else
        ::localtime_r(&t, &tm);
#endif
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(wall.time_since_epoch()).count() % 1000;
        const char* levels[] = {"debug", "info ", "warn ", "error"};
        const auto index = static_cast<unsigned>(level);
        char stamp[64];
        std::snprintf(stamp, sizeof stamp, "%04d-%02d-%02d %02d:%02d:%02d.%03d %s ",
                      tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
                      tm.tm_hour, tm.tm_min, tm.tm_sec,
                      static_cast<int>(ms), index < 4 ? levels[index] : "?    ");
        std::string line = stamp;
        if (!name.empty()) line += "[" + name.substr(0, 256) + "] ";
        line.append(message, 0, message_limit);
        if (message.size() > message_limit) line += " [truncated]";
        line += '\n';
        if (urgency == LogUrgency::Critical) {
            pending_ += line;
            take_pending_locked(io_buffer_);
        } else {
            const std::size_t limit = urgency == LogUrgency::Diagnostic ? capacity + diagnostic_headroom : capacity;
            if (pending_.size() + line.size() <= limit) {
                pending_ += line;
            } else {
                ++overflow_;
            }
            if (urgency == LogUrgency::Diagnostic) {
                flush_requested_ = true;
                wake_worker = true;
            }
        }
    }
    if (urgency == LogUrgency::Critical) {
        write_batch_locked(io_buffer_);
        io_buffer_.clear();
    } else if (wake_worker) {
        wake_.notify_one();
    }
}
bool BufferedLog::has_pending_locked() const noexcept {
    if (!pending_.empty() || overflow_) return true;
    for (const auto& entry : rates_) {
        if (entry.second.suppressed) return true;
    }
    return false;
}
void BufferedLog::take_pending_locked(std::string& out) {
    for (auto& entry : rates_) {
        if (!entry.second.suppressed) continue;
        pending_ += "warn  [" + entry.first + "] suppressed " + std::to_string(entry.second.suppressed)
                 + " log line(s): rate limit " + std::to_string(lines_per_second) + "/s\n";
        entry.second.suppressed = 0;
    }
    if (overflow_) {
        pending_ += "warn  BSX log buffer full: dropped " + std::to_string(overflow_) + " line(s)\n";
        overflow_ = 0;
    }
    out.clear();
    if (!pending_.empty()) out.swap(pending_);
}
void BufferedLog::write_batch_locked(const std::string& data) noexcept {
    if (data.empty()) return;
#ifdef _WIN32
    if (!raw_handle_) return;
    DWORD done = 0;
    const auto len = data.size();
    std::size_t off = 0;
    while (off < len) {
        const DWORD chunk = static_cast<DWORD>((std::min)(len - off, std::size_t(1u << 20)));
        if (!::WriteFile(static_cast<HANDLE>(raw_handle_), data.data() + off, chunk, &done, nullptr) || !done)
            break;
        off += done;
    }
#else
    try {
        file_ << data;
        file_.flush();
    } catch (...) {}
#endif
}
void BufferedLog::flush() {
    std::lock_guard<std::mutex> io_lock(io_mutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        take_pending_locked(io_buffer_);
    }
    write_batch_locked(io_buffer_);
    io_buffer_.clear();
}
void BufferedLog::try_flush() noexcept {
    std::unique_lock<std::mutex> io_lock(io_mutex_, std::try_to_lock);
    if (!io_lock.owns_lock()) return;
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;
    write_batch_locked(pending_);
    pending_.clear();
}
void BufferedLog::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    auto next_tick = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
    for (;;) {
        wake_.wait_until(lock, next_tick, [this] { return stopping_ || flush_requested_; });
        const bool stop = stopping_;
        const bool need_flush = flush_requested_ || stop || has_pending_locked();
        flush_requested_ = false;
        const auto now = std::chrono::steady_clock::now();
        const bool tick = !stop && now >= next_tick;
        lock.unlock();
        if (need_flush) flush();
        if (stop) return;
        if (tick) {
            next_tick = std::chrono::steady_clock::now() + std::chrono::milliseconds(250);
            maintenance_();
        }
        lock.lock();
    }
}
}
