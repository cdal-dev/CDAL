// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "watcher.hpp"
#include "filesystem.hpp"
#include <windows.h>
#include <array>
#include <stdexcept>

namespace bsx::lua {
namespace {
bool permanent_watch_error(DWORD err) noexcept {
    return err == ERROR_INVALID_FUNCTION || err == ERROR_NOT_SUPPORTED ||
           err == ERROR_INVALID_PARAMETER || err == ERROR_CALL_NOT_IMPLEMENTED ||
           err == ERROR_INVALID_NAME || err == ERROR_BAD_PATHNAME || err == ERROR_BAD_NETPATH;
}
}
struct Watcher::Impl {
    HANDLE handle = INVALID_HANDLE_VALUE;
    OVERLAPPED operation{};
    alignas(DWORD) std::array<unsigned char, 32768> buffer{};
    bool pending = false;
    ~Impl() {
        if (pending) {
            CancelIoEx(handle, &operation);
            DWORD ignored = 0;
            GetOverlappedResult(handle, &operation, &ignored, TRUE);
        }
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        if (operation.hEvent) CloseHandle(operation.hEvent);
    }
    void arm() {
        ResetEvent(operation.hEvent);
        if (!ReadDirectoryChangesW(handle, buffer.data(), static_cast<DWORD>(buffer.size()), TRUE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
                nullptr, &operation, nullptr)) {
            const DWORD err = GetLastError();
            throw PathError("cannot watch scripts directory", permanent_watch_error(err));
        }
        pending = true;
    }
};
Watcher::Watcher(const std::filesystem::path& root) : impl_(std::make_unique<Impl>()) {
    Directory checked(root);
    impl_->handle = CreateFileW(root.c_str(), FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (impl_->handle == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        throw PathError("cannot watch scripts directory", permanent_watch_error(err));
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(impl_->handle, &info))
        throw PathError("cannot watch scripts directory", false);
    if (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
        throw PathError("reparse points are forbidden", true);
    impl_->operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!impl_->operation.hEvent) throw PathError("cannot create directory notification event", false);
    impl_->arm();
}
Watcher::~Watcher() = default;
std::vector<WatchEvent> Watcher::poll() {
    DWORD bytes = 0;
    if (!GetOverlappedResult(impl_->handle, &impl_->operation, &bytes, FALSE)) {
        const DWORD err = GetLastError();
        if (err == ERROR_IO_INCOMPLETE) return {};
        if (err == ERROR_NOTIFY_ENUM_DIR) {
            impl_->pending = false;
            impl_->arm();
            return {{"*", false}};
        }
        throw PathError("directory notification failed", permanent_watch_error(err));
    }
    impl_->pending = false;
    std::vector<WatchEvent> events;
    if (!bytes) events.push_back({"*", false});
    for (std::size_t at = 0; at < bytes;) {
        constexpr auto header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
        if (bytes - at < header) { events.push_back({"*", false}); break; }
        const auto& entry = *reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(impl_->buffer.data() + at);
        if (entry.FileNameLength % sizeof(wchar_t) || entry.FileNameLength > bytes - at - header) {
            events.push_back({"*", false}); break;
        }
        const std::wstring path(entry.FileName, entry.FileNameLength / sizeof(wchar_t));
        const auto split = path.find(L'\\');
        const auto child = split == std::wstring::npos ? std::wstring{} : path.substr(split + 1);
        const auto component = child.substr(0, child.find(L'\\'));
        // Script output must never trigger a reload loop (Windows is case insensitive).
        // Adding data/ can also report its parent's timestamp as MODIFIED.
        // Folder add/remove/rename still matters; timestamp-only notifications
        // for the script root do not describe a changed source file.
        if (_wcsicmp(component.c_str(), L"data") != 0 &&
            !(split == std::wstring::npos && entry.Action == FILE_ACTION_MODIFIED)) {
            const auto folder = std::filesystem::path(path.substr(0, split)).u8string();
            const bool settings_only = split != std::wstring::npos &&
                (_wcsicmp(child.c_str(), L"settings.ini") == 0 ||
                 _wcsnicmp(child.c_str(), L".bsx_settings_tmp_", 18) == 0);
            if (safe_relative_path(folder)) events.push_back({folder, settings_only});
        }
        if (!entry.NextEntryOffset) break;
        if (entry.NextEntryOffset % alignof(DWORD) || entry.NextEntryOffset < header + entry.FileNameLength ||
            entry.NextEntryOffset > bytes - at) { events.push_back({"*", false}); break; }
        at += entry.NextEntryOffset;
    }
    impl_->arm();
    return events;
}
}
