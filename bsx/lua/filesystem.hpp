// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace bsx::lua {
// Failure thrown by sandbox path checks or the directory watcher. Permanent
// failures (such as a reparse point or unsupported volume) do not retry.
class PathError : public std::runtime_error {
public:
    PathError(const std::string& message, bool permanent)
        : std::runtime_error(message), permanent_(permanent) {}
    bool permanent() const noexcept { return permanent_; }
private:
    bool permanent_;
};
// ASCII relative paths, with Windows aliases/streams/devices rejected.
bool safe_relative_path(std::string_view);
constexpr std::size_t source_limit = 256 * 1024; // Lua text only, before decoding
std::string file_size_error(std::string_view relative, std::uint64_t bytes, std::size_t maximum);
void check_source_size(std::string_view relative, std::uint64_t bytes);
using ScriptFiles = std::map<std::string, std::string, std::less<>>;
std::string changes_fingerprint(const ScriptFiles&);
class Directory {
public:
    explicit Directory(const std::filesystem::path&);
    ~Directory();
    Directory(const Directory&) = delete;
    Directory& operator=(const Directory&) = delete;
    std::string read(std::string_view relative, std::size_t max_bytes, bool optional = false) const;
    // Missing and empty are distinct for require(). Every other failure throws.
    std::optional<std::string> read_source(std::string_view relative) const;
    void consume(std::string_view relative, std::size_t max_bytes,
                 const std::function<void(std::string_view, const std::filesystem::path&)>&) const;
    void create_child(std::string_view name) const;
    void write(std::string_view relative, std::string_view bytes, std::size_t quota) const;
    void write_settings(std::string_view bytes) const;
    bool exists(std::string_view relative) const;
    std::vector<std::string> list(std::string_view subdir, std::size_t max_entries = 256) const;
    bool remove(std::string_view relative) const;
    bool mkdir(std::string_view subdir) const;
    // For a script folder: deletes the temporary files of settings.ini and data/ that a crash during a write left
    // behind. They would fill the script's space for good, and the one of settings.ini would change the approval hash.
    void remove_leftovers() const noexcept;
    // Size of every file below the folder, keyed by normalize_path(). Files whose
    // names scripts can't open still count towards the quota.
    std::map<std::string, std::uint64_t> sizes() const;
    std::size_t usage(std::size_t quota) const;
    // Size of the file a write would replace, 0 when there is none. Refuses the
    // links and folders write() refuses.
    std::uint64_t replaced_size(std::string_view relative) const;
    ScriptFiles changes_snapshot() const; // all static files; excludes writable data/
    const std::filesystem::path& path() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// Lower-case with forward slashes: the file Windows opens for this name.
std::string normalize_path(std::string_view);

// Writes files on a worker thread, so a slow disk, antivirus or sync tool doesn't
// hold the game's frame. Each write still goes through Directory::write.
class FileWriter {
public:
    using Owner = const void*;
    struct Failure { Owner owner; std::string path, why; };
    FileWriter() = default;
    ~FileWriter(); // finishes every queued write first
    FileWriter(const FileWriter&) = delete;
    FileWriter& operator=(const FileWriter&) = delete;
    // Replaces a write of the same file that hasn't started. Waits only when more
    // than max_queued_bytes are queued.
    void write(Owner, std::shared_ptr<const Directory>, std::string path, std::string bytes, std::size_t quota);
    void wait(Owner); // until this owner has no write left
    void wait_all();
    std::vector<Failure> take_failures();
    static constexpr std::size_t max_queued_bytes = 8 * 1024 * 1024;
private:
    struct Job { Owner owner; std::shared_ptr<const Directory> directory; std::string path, key, bytes; std::size_t quota; };
    void run();
    std::mutex mutex_;
    std::condition_variable work_, done_;
    std::deque<Job> jobs_;
    std::size_t queued_bytes_ = 0;
    Owner active_ = nullptr;
    std::vector<Failure> failures_;
    bool stopping_ = false;
    std::thread thread_;
};
} // namespace bsx::lua
