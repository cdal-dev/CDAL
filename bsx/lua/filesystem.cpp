// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "filesystem.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

namespace bsx::lua {
namespace {
namespace fs = std::filesystem;
[[noreturn]] void denied(const std::string& why, bool permanent = false) { throw PathError(why, permanent); }
// A name for messages: never throws, even for a name that isn't valid UTF-16.
std::string shown(const fs::path& p) {
    const auto wide = p.generic_wstring();
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size > 0 ? static_cast<std::size_t>(size) : 0, '\0');
    if (size > 0) WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), size, nullptr, nullptr);
    for (auto& c : out) if (static_cast<unsigned char>(c) < 32) c = '?';
    if (out.size() > 120) {
        std::size_t cut = 117;
        while (cut && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
        out.resize(cut); out += "...";
    }
    return "'" + out + "'";
}
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE h = INVALID_HANDLE_VALUE) : value(h) {}
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(Handle&& h) noexcept : value(h.value) { h.value = INVALID_HANDLE_VALUE; }
    Handle& operator=(Handle&& h) noexcept {
        if (this != &h) {
            if (value != INVALID_HANDLE_VALUE) CloseHandle(value);
            value = h.value;
            h.value = INVALID_HANDLE_VALUE;
        }
        return *this;
    }
    Handle(const Handle&) = delete;
};
BY_HANDLE_FILE_INFORMATION info(HANDLE h) {
    BY_HANDLE_FILE_INFORMATION i{};
    if (!GetFileInformationByHandle(h, &i)) denied("cannot inspect file handle");
    if (i.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) denied("reparse points are forbidden", true);
    if (!(i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && i.nNumberOfLinks != 1)
        denied("hard links are forbidden");
    return i;
}
bool wine_runtime() {
    static const bool value = [] {
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
    }();
    return value;
}
// Proton launches the game through Wine's Z: drive. Wine reports that drive root and
// Linux host mount points (for example /home and external libraries) as
// IO_REPARSE_TAG_MOUNT_POINT entries, so a strict "no reparse point in any ancestor"
// rule rejects every script below them. Proton can omit the reparse bit from
// GetFileAttributesW for some host mount points while the opened handle still reports
// the mount-point tag, so the handle tag is authoritative here. Path attributes are
// still checked in directory() to catch Wine directory symlinks that report reparse
// only through GetFileAttributesW. Accept those host ancestors only under Wine; the
// sandbox root and everything below it still reject all reparse points.
bool wine_host_mount_ancestor(HANDLE h, const BY_HANDLE_FILE_INFORMATION& i) {
    if (!wine_runtime() || !(i.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    FILE_ATTRIBUTE_TAG_INFO tag{};
    return GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) &&
           (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           tag.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT;
}
// Replaces dst even while another program has it open, as long as that program shares delete access.
// MoveFileExW refuses while anyone holds it. False where the system has no such rename (older Windows, Wine, FAT).
bool posix_replace(const fs::path& src, const fs::path& dst) noexcept {
    const auto& name = dst.native();
    const std::size_t name_bytes = name.size() * sizeof(wchar_t);
    alignas(FILE_RENAME_INFO) std::array<unsigned char, sizeof(FILE_RENAME_INFO) + 1024 * sizeof(wchar_t)> buffer{};
    if (name_bytes > 1024 * sizeof(wchar_t)) return false;
    Handle h(CreateFileW(src.c_str(), DELETE | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (h.value == INVALID_HANDLE_VALUE) return false;
    auto& rename = *reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    constexpr DWORD flags = 0x1 | 0x2; // FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS
    std::memcpy(buffer.data(), &flags, sizeof flags);
    rename.FileNameLength = static_cast<DWORD>(name_bytes);
    std::memcpy(rename.FileName, name.c_str(), name_bytes);
    constexpr auto rename_info_ex = static_cast<FILE_INFO_BY_HANDLE_CLASS>(22); // FileRenameInfoEx
    return SetFileInformationByHandle(h.value, rename_info_ex, buffer.data(), static_cast<DWORD>(buffer.size())) != 0;
}
bool move_file_replace_retry(const fs::path& src, const fs::path& dst) noexcept {
    for (int attempt = 0; attempt < 25; ++attempt) {
        if (posix_replace(src, dst) || MoveFileExW(src.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        const DWORD err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) break;
        Sleep(attempt < 5 ? 5 : attempt < 15 ? 25 : 50);
    }
    return false;
}
HANDLE create_tmp_file_retry(const fs::path& path) noexcept {
    for (int attempt = 0; attempt < 25; ++attempt) {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
            nullptr, CREATE_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h != INVALID_HANDLE_VALUE) return h;
        const DWORD err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION && err != ERROR_LOCK_VIOLATION) break;
        Sleep(attempt < 5 ? 5 : attempt < 15 ? 25 : 50);
    }
    return INVALID_HANDLE_VALUE;
}
std::uint64_t size(const BY_HANDLE_FILE_INFORMATION& i) {
    return (std::uint64_t(i.nFileSizeHigh) << 32) | i.nFileSizeLow;
}
Handle directory(const fs::path& p, bool optional = false, bool allow_wine_mount_ancestor = false) {
    Handle h(CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (h.value == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (optional && (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)) return h;
        const bool permanent = err == ERROR_INVALID_NAME || err == ERROR_BAD_PATHNAME || err == ERROR_BAD_NETPATH;
        denied("cannot open directory", permanent);
    }
    BY_HANDLE_FILE_INFORMATION i{};
    if (!GetFileInformationByHandle(h.value, &i)) denied("cannot inspect file handle");
    const DWORD attributes = GetFileAttributesW(p.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) denied("cannot inspect directory");
    const bool reparse = ((i.dwFileAttributes | attributes) & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    if (reparse && !(allow_wine_mount_ancestor && wine_host_mount_ancestor(h.value, i)))
        denied("reparse points are forbidden", true);
    if (!(i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) denied("not a directory");
    return h;
}
std::vector<Handle> pin(const fs::path& absolute) {
    std::vector<Handle> handles;
    fs::path current = absolute.root_path();
    // Local drive paths only. UNC/network/device namespaces are not part of this tier.
    const auto root = absolute.root_name().wstring();
    if (root.size() != 2 || root[1] != L':') denied("a local drive root is required", true);
    std::vector<fs::path> components;
    for (const auto& component : absolute.relative_path()) {
        if (component.empty()) continue;
        if (component == L"." || component == L"..") denied("dot path component", true);
        components.push_back(component);
    }
    // Components strictly above the sandbox root may be Wine host mount points; the
    // root itself (final component) and all descendants keep the strict reparse check.
    handles.push_back(directory(current, false, !components.empty()));
    for (std::size_t idx = 0; idx < components.size(); ++idx) {
        current /= components[idx];
        handles.push_back(directory(current, false, idx + 1 < components.size()));
    }
    return handles;
}
constexpr wchar_t data_tmp[] = L".bsx_tmp_", settings_tmp[] = L".bsx_settings_tmp_"; // and the process ID
// A temporary file of a process that is gone. A file of another process that still runs is in use.
bool leftover(std::wstring_view name, std::wstring_view prefix) noexcept {
    if (name.size() <= prefix.size() || name.size() > prefix.size() + 10 || name.substr(0, prefix.size()) != prefix) return false;
    std::uint64_t pid = 0;
    for (const wchar_t c : name.substr(prefix.size())) {
        if (c < L'0' || c > L'9') return false;
        pid = pid * 10 + static_cast<unsigned>(c - L'0');
    }
    if (!pid || pid > MAXDWORD || pid == GetCurrentProcessId()) return false;
    const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (!process) return GetLastError() == ERROR_INVALID_PARAMETER; // no such process
    const bool ended = WaitForSingleObject(process, 0) == WAIT_OBJECT_0;
    CloseHandle(process);
    return ended;
}
enum class Access { read, write, inspect };
Handle file(const fs::path& root, std::string_view name, Access access,
            std::vector<Handle>& parents, bool optional = false) {
    const bool write = access == Access::write;
    if (!safe_relative_path(name)) denied("unsafe relative path");
    const fs::path relative = fs::u8path(name);
    fs::path current = root;
    for (const auto& component : relative.parent_path()) {
        current /= component;
        if (write) {
            std::error_code ec;
            fs::create_directory(current, ec);
        }
        auto dir_handle = directory(current, !write && optional);
        if (dir_handle.value == INVALID_HANDLE_VALUE) return dir_handle;
        parents.push_back(std::move(dir_handle));
    }
    // Windows checks sharing only for read, write and delete access, so inspecting a file works while another
    // program has it open, whatever that program shares. It can still fail for a moment while it is being replaced.
    const bool inspect = access == Access::inspect;
    Handle h;
    DWORD err = 0;
    for (int attempt = 0; attempt < (inspect ? 5 : 1); ++attempt) {
        if (attempt) Sleep(5); // the game thread may be waiting
        h = Handle(CreateFileW((root / relative).c_str(),
            inspect ? FILE_READ_ATTRIBUTES : GENERIC_READ | (write ? GENERIC_WRITE : 0),
            inspect ? FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE : write ? 0 : FILE_SHARE_READ,
            nullptr, write ? OPEN_ALWAYS : OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
        if (h.value != INVALID_HANDLE_VALUE) break;
        err = GetLastError();
        if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION) break;
    }
    if (h.value == INVALID_HANDLE_VALUE) {
        if (optional && (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)) return h;
        denied("cannot open file");
    }
    if (info(h.value).dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) denied("not a regular file");
    if (GetFileType(h.value) != FILE_TYPE_DISK) denied("not a disk file");
    return h;
}
}

bool safe_relative_path(std::string_view p) {
    if (p.empty() || p.size() > 240 || p.front() == '/' || p.front() == '\\') return false;
    std::size_t start = 0, depth = 0;
    while (start < p.size()) {
        auto end = p.find_first_of("/\\", start);
        if (end == std::string_view::npos) end = p.size();
        auto c = p.substr(start, end - start);
        if (++depth > 8 || c.empty() || c.size() > 80 || c == "." || c == ".." ||
            c.back() == '.' || c.back() == ' ') return false;
        for (unsigned char ch : c)
            if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.' || ch == ' ')) return false;
        std::string stem(c.substr(0, c.find('.')));
        while (!stem.empty() && stem.back() == ' ') stem.pop_back();
        std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char ch) {
            return static_cast<char>(std::toupper(ch));
        });
        if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
            (stem.size() == 4 && (stem.substr(0, 3) == "COM" || stem.substr(0, 3) == "LPT") &&
             stem[3] >= '0' && stem[3] <= '9')) return false;
        if (end == p.size()) return true;
        start = end + 1;
    }
    return false;
}
struct Directory::Impl {
    fs::path root;
    explicit Impl(const fs::path& p) : root(fs::absolute(p)) { const auto checked = pin(root); }
};
Directory::Directory(const fs::path& p) : impl_(std::make_unique<Impl>(p)) {}
Directory::~Directory() = default;
const fs::path& Directory::path() const { return impl_->root; }
void Directory::create_child(std::string_view name) const {
    if (!safe_relative_path(name) || name.find_first_of("/\\") != name.npos) denied("unsafe child directory");
    const auto parents = pin(impl_->root);
    fs::create_directory(impl_->root / fs::u8path(name));
    const auto checked = directory(impl_->root / fs::u8path(name));
}
std::string file_size_error(std::string_view relative, std::uint64_t bytes, std::size_t maximum) {
    return std::string(relative) + " is " + std::to_string(bytes) + " bytes (maximum " +
           std::to_string(maximum) + " bytes)";
}
void check_source_size(std::string_view relative, std::uint64_t bytes) {
    if (bytes > source_limit)
        denied(file_size_error(relative, bytes, source_limit) + ". Split helpers into modules with require().");
}
namespace {
template<class CheckSize>
std::optional<std::string> read_file(const fs::path& root, std::string_view relative, bool optional,
                                     CheckSize check_size) {
    std::vector<Handle> parents;
    Handle h;
    std::uint64_t bytes;
    try {
        parents = pin(root);
        h = file(root, relative, Access::read, parents, optional);
        if (h.value == INVALID_HANDLE_VALUE) return std::nullopt;
        bytes = size(info(h.value));
    } catch (const PathError& e) {
        if (!safe_relative_path(relative)) throw;
        denied(std::string(relative) + ": " + e.what(), e.permanent());
    } catch (const std::runtime_error& e) {
        if (!safe_relative_path(relative)) throw;
        denied(std::string(relative) + ": " + e.what());
    }
    check_size(bytes);
    std::string result(static_cast<std::size_t>(bytes), '\0');
    DWORD got = 0;
    if (!ReadFile(h.value, result.data(), static_cast<DWORD>(result.size()), &got, nullptr) || got != bytes)
        denied(std::string(relative) + ": file read failed");
    return result;
}
}
std::string Directory::read(std::string_view relative, std::size_t max_bytes, bool optional) const {
    return read_file(impl_->root, relative, optional, [&](std::uint64_t bytes) {
        if (bytes > max_bytes) denied(file_size_error(relative, bytes, max_bytes));
    }).value_or(std::string{});
}
std::optional<std::string> Directory::read_source(std::string_view relative) const {
    return read_file(impl_->root, relative, true, [&](std::uint64_t bytes) {
        check_source_size(relative, bytes);
    });
}
void Directory::consume(std::string_view relative, std::size_t max_bytes,
                        const std::function<void(std::string_view, const fs::path&)>& use) const {
    auto parents = pin(impl_->root);
    auto h = file(impl_->root, relative, Access::read, parents);
    const auto bytes = size(info(h.value));
    if (bytes > max_bytes) denied(file_size_error(relative, bytes, max_bytes));
    std::string buffer(static_cast<std::size_t>(bytes), '\0');
    DWORD got = 0;
    if (!ReadFile(h.value, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr) || got != bytes)
        denied("file read failed");
    use(buffer, impl_->root / fs::u8path(relative));
}
std::string normalize_path(std::string_view path) {
    std::string out(path);
    for (auto& c : out) c = c == '\\' ? '/' : (c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c);
    return out;
}
std::map<std::string, std::uint64_t> Directory::sizes() const {
    std::map<std::string, std::uint64_t> files;
    std::size_t entries = 0;
    // Every directory remains pinned until this walk finishes. Iteration alone is
    // not a security check: each entry is opened without following reparse points.
    auto pinned = pin(impl_->root);
    for (fs::recursive_directory_iterator it(impl_->root), end; it != end; ++it) {
        const auto name = shown(it->path().lexically_relative(impl_->root));
        if (++entries > 1024) denied("more than 1024 entries in data directory");
        if (it.depth() >= 8) denied("data directory is too deep: " + name);
        const auto attrs = GetFileAttributesW(it->path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
            denied("unreadable or linked entry in data directory: " + name);
        std::string relative;
        try { relative = it->path().lexically_relative(impl_->root).generic_u8string(); } catch (const std::exception&) {}
        if (!safe_relative_path(relative)) {
            // A copy such as "presets (1).json" or a player's own file. Scripts
            // can't open it, so only its size matters.
            if (attrs & FILE_ATTRIBUTE_DIRECTORY) it.disable_recursion_pending();
            else {
                std::error_code ec;
                const auto bytes = it->file_size(ec);
                files["?" + std::to_string(entries)] = ec ? 0 : static_cast<std::uint64_t>(bytes);
            }
            continue;
        }
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            pinned.push_back(directory(it->path()));
        } else {
            std::vector<Handle> parents;
            auto h = file(impl_->root, relative, Access::inspect, parents);
            files[normalize_path(relative)] = size(info(h.value));
        }
    }
    return files;
}
std::size_t Directory::usage(std::size_t quota) const {
    std::size_t total = 0;
    for (const auto& [name, bytes] : sizes()) {
        if (bytes > quota - total) denied("file quota exceeded");
        total += static_cast<std::size_t>(bytes);
    }
    return total;
}
ScriptFiles Directory::changes_snapshot() const {
    ScriptFiles files;
    auto pinned = pin(impl_->root);
    std::vector<Handle> opened;
    std::size_t total = 0, entries = 0;
    for (fs::recursive_directory_iterator it(impl_->root), end; it != end; ++it) {
        const auto name = shown(it->path().lexically_relative(impl_->root));
        std::string relative;
        try { relative = it->path().lexically_relative(impl_->root).generic_u8string(); } catch (const std::exception&) {}
        if (it.depth() == 0 && _stricmp(relative.c_str(), "data") == 0) {
            it.disable_recursion_pending(); continue;
        }
        if (++entries > 1024) denied("more than 1024 files and folders in the script folder");
        if (it.depth() >= 8) denied("script folder is too deep: " + name);
        if (!safe_relative_path(relative))
            denied("rename or remove " + name + ": names here may use only A-Z, a-z, 0-9, space, _, - and .");
        const auto attrs = GetFileAttributesW(it->path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
            denied("unreadable or linked entry in the script folder: " + name);
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) { pinned.push_back(directory(it->path())); continue; }
        opened.push_back(file(impl_->root, relative, Access::read, pinned));
        const auto bytes = size(info(opened.back().value));
        if (bytes > 8 * 1024 * 1024 - total) denied("script files are larger than 8 MB together, at " + name);
        total += static_cast<std::size_t>(bytes);
        std::string data(static_cast<std::size_t>(bytes), '\0');
        DWORD got = 0;
        if (!ReadFile(opened.back().value, data.data(), static_cast<DWORD>(bytes), &got, nullptr) || got != bytes)
            denied("cannot read " + name);
        files.emplace(relative, std::move(data));
    }
    return files;
}
std::string changes_fingerprint(const ScriptFiles& files) {
    struct Hash {
        BCRYPT_ALG_HANDLE algorithm = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        ~Hash() { if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); }
    } h;
    if (BCryptOpenAlgorithmProvider(&h.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
        BCryptCreateHash(h.algorithm, &h.hash, nullptr, 0, nullptr, 0, 0) < 0) denied("cannot create approval hash");
    const auto append = [&](std::string_view bytes) {
        if (BCryptHashData(h.hash, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                           static_cast<ULONG>(bytes.size()), 0) < 0) denied("cannot hash script files");
    };
    const auto length = [&](std::uint64_t n) {
        std::array<char, 8> bytes{};
        for (unsigned i = 0; i < 8; ++i) bytes[i] = static_cast<char>(n >> (i * 8));
        append({bytes.data(), bytes.size()});
    };
    append("BSX changes v1\n");
    for (const auto& [name, bytes] : files) {
        // The player's settings are data, like data/: changing a hotkey must not revoke an approval.
        if (_stricmp(name.c_str(), "settings.ini") == 0) continue;
        length(name.size()); append(name); length(bytes.size()); append(bytes);
    }
    std::array<unsigned char, 32> digest{};
    if (BCryptFinishHash(h.hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0)
        denied("cannot finish approval hash");
    std::string hex;
    for (const auto byte : digest) { hex += "0123456789abcdef"[byte >> 4]; hex += "0123456789abcdef"[byte & 15]; }
    return hex;
}
std::uint64_t Directory::replaced_size(std::string_view relative) const {
    if (!safe_relative_path(relative)) denied("unsafe relative path");
    fs::path probe = impl_->root;
    std::vector<Handle> parents;
    for (const auto& component : fs::u8path(relative).parent_path()) {
        probe /= component;
        const auto attrs = GetFileAttributesW(probe.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return 0;
            denied("cannot inspect parent directory");
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) denied("reparse points are forbidden", true);
        parents.push_back(directory(probe));
    }
    const Handle existing = file(impl_->root, relative, Access::inspect, parents, true);
    return existing.value == INVALID_HANDLE_VALUE ? 0 : size(info(existing.value));
}
void Directory::write(std::string_view relative, std::string_view bytes, std::size_t quota) const {
    if (!safe_relative_path(relative)) denied("unsafe relative path");
    if (bytes.size() > quota) denied("file quota exceeded");
    auto parents = pin(impl_->root);
    const auto used = usage(quota);
    const fs::path rel = fs::u8path(relative);
    const std::uint64_t old = replaced_size(relative);
    if (old > used || bytes.size() > quota - (used - static_cast<std::size_t>(old)))
        denied("file quota exceeded");
    fs::path current = impl_->root;
    for (const auto& component : rel.parent_path()) {
        current /= component;
        std::error_code ec;
        fs::create_directory(current, ec);
        parents.push_back(directory(current));
    }
    const fs::path target_full = impl_->root / rel;
    const fs::path tmp_full = target_full.parent_path() / (data_tmp + std::to_wstring(GetCurrentProcessId()));
    {
        Handle tmp(create_tmp_file_retry(tmp_full));
        if (tmp.value == INVALID_HANDLE_VALUE) denied("cannot open temporary file");
        const auto tmp_info = info(tmp.value);
        if (tmp_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("not a regular file");
        }
        if (GetFileType(tmp.value) != FILE_TYPE_DISK) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("not a disk file");
        }
        DWORD written = 0;
        if ((!bytes.empty() && !WriteFile(tmp.value, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)) ||
            written != bytes.size() || !SetEndOfFile(tmp.value) || !FlushFileBuffers(tmp.value)) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("file write failed");
        }
    }
    {
        Handle existing = file(impl_->root, relative, Access::inspect, parents, true);
        if (existing.value != INVALID_HANDLE_VALUE) (void)info(existing.value);
    }
    if (!move_file_replace_retry(tmp_full, target_full)) {
        DeleteFileW(tmp_full.c_str());
        denied("file write failed");
    }
}
void Directory::write_settings(std::string_view bytes) const {
    if (bytes.size() > 65536) denied(file_size_error("settings.ini", bytes.size(), 65536));
    auto parents = pin(impl_->root);
    const fs::path target_full = impl_->root / L"settings.ini";
    const fs::path tmp_full = impl_->root / (settings_tmp + std::to_wstring(GetCurrentProcessId()));
    {
        Handle tmp(create_tmp_file_retry(tmp_full));
        if (tmp.value == INVALID_HANDLE_VALUE) denied("cannot open temporary settings file");
        const auto tmp_info = info(tmp.value);
        if (tmp_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("not a regular file");
        }
        if (GetFileType(tmp.value) != FILE_TYPE_DISK) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("not a disk file");
        }
        DWORD written = 0;
        if ((!bytes.empty() && !WriteFile(tmp.value, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)) ||
            written != bytes.size() || !SetEndOfFile(tmp.value) || !FlushFileBuffers(tmp.value)) {
            tmp = Handle(INVALID_HANDLE_VALUE);
            DeleteFileW(tmp_full.c_str());
            denied("settings write failed");
        }
    }
    {
        Handle existing = file(impl_->root, "settings.ini", Access::inspect, parents, true);
        if (existing.value != INVALID_HANDLE_VALUE) (void)info(existing.value);
    }
    if (!move_file_replace_retry(tmp_full, target_full)) {
        DeleteFileW(tmp_full.c_str());
        denied("settings write failed");
    }
}
bool Directory::exists(std::string_view relative) const {
    if (!safe_relative_path(relative)) denied("unsafe relative path");
    auto parents = pin(impl_->root);
    const fs::path rel = fs::u8path(relative);
    fs::path cur = impl_->root;
    for (const auto& component : rel.parent_path()) {
        cur /= component;
        const auto attrs = GetFileAttributesW(cur.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return false;
            denied("cannot inspect parent directory");
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) denied("reparse points are forbidden", true);
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) return false;
        parents.push_back(directory(cur));
    }
    const fs::path target = impl_->root / rel;
    Handle h(CreateFileW(target.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr));
    if (h.value == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return false;
        denied("cannot inspect path");
    }
    const auto fi = info(h.value);
    if (!(fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && GetFileType(h.value) != FILE_TYPE_DISK)
        denied("not a disk file");
    return true;
}
std::vector<std::string> Directory::list(std::string_view subdir, std::size_t max_entries) const {
    auto parents = pin(impl_->root);
    fs::path target = impl_->root;
    if (!subdir.empty()) {
        if (!safe_relative_path(subdir)) denied("unsafe relative path");
        const fs::path rel = fs::u8path(subdir);
        for (const auto& component : rel) {
            target /= component;
            parents.push_back(directory(target));
        }
    }
    std::vector<std::string> out;
    std::size_t scanned = 0;
    for (fs::directory_iterator it(target), end; it != end; ++it) {
        if (++scanned > 1024) break;
        std::string name;
        try { name = it->path().filename().generic_u8string(); } catch (const std::exception&) {}
        if (!safe_relative_path(name)) continue;
        const auto attrs = GetFileAttributesW(it->path().c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
            denied("unreadable or reparse entry in data directory");
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            parents.push_back(directory(it->path()));
            out.push_back(name + "/");
        } else {
            Handle h(CreateFileW(it->path().c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
            if (h.value != INVALID_HANDLE_VALUE) {
                (void)info(h.value);
                if (GetFileType(h.value) != FILE_TYPE_DISK) denied("not a disk file");
                out.push_back(name);
            }
        }
        if (out.size() >= max_entries) break;
    }
    std::sort(out.begin(), out.end());
    return out;
}
bool Directory::remove(std::string_view relative) const {
    if (!safe_relative_path(relative)) denied("unsafe relative path");
    auto parents = pin(impl_->root);
    const fs::path rel = fs::u8path(relative);
    fs::path cur = impl_->root;
    for (const auto& component : rel.parent_path()) {
        cur /= component;
        const auto attrs = GetFileAttributesW(cur.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) {
            const DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return false;
            denied("cannot inspect parent directory");
        }
        if (attrs & FILE_ATTRIBUTE_REPARSE_POINT) denied("reparse points are forbidden", true);
        if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) return false;
        parents.push_back(directory(cur));
    }
    HANDLE raw_h = INVALID_HANDLE_VALUE;
    DWORD last_err = 0;
    for (int attempt = 0; attempt < 20; ++attempt) {
        raw_h = CreateFileW((impl_->root / rel).c_str(), DELETE | FILE_READ_ATTRIBUTES, 0,
            nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (raw_h != INVALID_HANDLE_VALUE) break;
        last_err = GetLastError();
        if (last_err == ERROR_FILE_NOT_FOUND || last_err == ERROR_PATH_NOT_FOUND) return false;
        if (last_err != ERROR_ACCESS_DENIED && last_err != ERROR_SHARING_VIOLATION && last_err != ERROR_LOCK_VIOLATION) break;
        Sleep(attempt < 5 ? 5 : attempt < 15 ? 25 : 50);
    }
    Handle h(raw_h);
    if (h.value == INVALID_HANDLE_VALUE) {
        if (last_err == ERROR_FILE_NOT_FOUND || last_err == ERROR_PATH_NOT_FOUND) return false;
        denied("cannot open file for delete");
    }
    (void)info(h.value);
    if (GetFileType(h.value) != FILE_TYPE_DISK) denied("not a disk file");
    FILE_DISPOSITION_INFO disp{TRUE};
    if (!SetFileInformationByHandle(h.value, FileDispositionInfo, &disp, sizeof(disp))) {
        const DWORD err = GetLastError();
        denied(err == ERROR_DIR_NOT_EMPTY ? "directory is not empty" : "file delete failed");
    }
    return true;
}
void Directory::remove_leftovers() const noexcept {
    try {
        std::vector<std::string> found;
        std::size_t entries = 0;
        for (fs::recursive_directory_iterator it(impl_->root, fs::directory_options::skip_permission_denied), end;
             it != end && ++entries <= 1024; ++it) {
            const auto attrs = GetFileAttributesW(it->path().c_str());
            const bool in_data = it.depth() > 0; // the walk enters no other folder
            if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
                if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT) || it.depth() >= 8 ||
                    (!in_data && _wcsicmp(it->path().filename().c_str(), L"data") != 0)) it.disable_recursion_pending();
            } else if (leftover(it->path().filename().native(), in_data ? data_tmp : settings_tmp)) {
                found.push_back(it->path().lexically_relative(impl_->root).generic_u8string());
            }
        }
        for (const auto& name : found)
            try { remove(name); } catch (const std::exception&) {} // it stays until the next load
    } catch (const std::exception&) {}
}
bool Directory::mkdir(std::string_view subdir) const {
    if (!safe_relative_path(subdir)) denied("unsafe relative path");
    auto parents = pin(impl_->root);
    (void)usage((std::numeric_limits<std::size_t>::max)());
    const fs::path rel = fs::u8path(subdir);
    std::size_t depth = 0;
    fs::path cur = impl_->root;
    for (const auto& component : rel) {
        if (++depth > 4) denied("directory depth limit");
        cur /= component;
        std::error_code ec;
        fs::create_directory(cur, ec);
        parents.push_back(directory(cur));
    }
    return true;
}

FileWriter::~FileWriter() {
    { std::lock_guard<std::mutex> lock(mutex_); stopping_ = true; work_.notify_one(); }
    if (thread_.joinable()) thread_.join();
}
void FileWriter::write(Owner owner, std::shared_ptr<const Directory> directory, std::string path, std::string bytes,
                       std::size_t quota) {
    auto key = normalize_path(path);
    std::unique_lock<std::mutex> lock(mutex_);
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    done_.wait(lock, [&] { return jobs_.empty() || queued_bytes_ + bytes.size() <= max_queued_bytes; });
    for (auto& job : jobs_) {
        if (job.owner != owner || job.key != key || job.directory != directory) continue;
        queued_bytes_ = queued_bytes_ - job.bytes.size() + bytes.size();
        job.bytes = std::move(bytes);
        return;
    }
    queued_bytes_ += bytes.size();
    jobs_.push_back({owner, std::move(directory), std::move(path), std::move(key), std::move(bytes), quota});
    work_.notify_one();
}
void FileWriter::wait(Owner owner) {
    std::unique_lock<std::mutex> lock(mutex_);
    done_.wait(lock, [&] {
        return active_ != owner && std::none_of(jobs_.begin(), jobs_.end(),
            [&](const Job& job) { return job.owner == owner; });
    });
}
void FileWriter::wait_all() {
    std::unique_lock<std::mutex> lock(mutex_);
    done_.wait(lock, [&] { return !active_ && jobs_.empty(); });
}
std::vector<FileWriter::Failure> FileWriter::take_failures() {
    std::vector<Failure> out;
    std::lock_guard<std::mutex> lock(mutex_);
    out.swap(failures_);
    return out;
}
void FileWriter::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        work_.wait(lock, [&] { return stopping_ || !jobs_.empty(); });
        if (jobs_.empty()) return; // stopping, and every write is done
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        queued_bytes_ -= job.bytes.size();
        active_ = job.owner;
        lock.unlock();
        std::string why;
        try { job.directory->write(job.path, job.bytes, job.quota); }
        catch (const std::exception& e) { why = e.what(); }
        catch (...) { why = "file write failed"; }
        lock.lock();
        active_ = nullptr;
        if (!why.empty() && failures_.size() < 64) failures_.push_back({job.owner, std::move(job.path), std::move(why)});
        done_.notify_all();
    }
}
} // namespace bsx::lua
