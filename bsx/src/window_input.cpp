// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include "window_input.hpp"
#include "loader.hpp"
#include <chrono>
#include <cstdio>

namespace bsx {
struct WindowInput::Impl {
    Loader& loader;
    KeyObserver& keys;
    std::mutex mutex;
    std::atomic<HWND> attached{nullptr};
    HWND requested = nullptr, pending = nullptr;
    HWND reported = nullptr; // FRAME only, avoid per-frame diagnostic allocations
    HHOOK hook = nullptr;
    HMODULE module = nullptr;
    std::chrono::steady_clock::time_point attempted{}, next_poll{};
    std::atomic<bool> focused{false};
    std::atomic<bool> diagnostics{false};
    std::atomic<uint64_t> messages{0}, keys_before{0}, keys_forwarded{0}, keys_focus_dropped{0};
    std::atomic<uint64_t> raw{0}, raw_keyboard{0}, focus_changes{0}, consumed_messages{0};
    std::atomic<uint32_t> last_message{0}, last_key{0}, last_modifiers{0};
    std::string status;
    struct Filter { std::atomic<HWND> window; WindowFilter fn; void* user; };
    std::atomic<Filter*> filter{nullptr};
    WindowInputService api{};
    static std::atomic<Impl*> installing;

    Impl(Loader& l, KeyObserver& k) : loader(l), keys(k) {
        api = {sizeof api, 1, this, [](void* p, uintptr_t w, WindowFilter fn, void* user) {
            auto& self = *static_cast<Impl*>(p);
            if (!fn || !self.request(reinterpret_cast<HWND>(w))) return false;
            const auto window = reinterpret_cast<HWND>(w);
            auto f = std::unique_ptr<Filter>(new Filter{{window}, fn, user});
            Filter* empty = nullptr;
            if (!self.filter.compare_exchange_strong(empty, f.get())) {
                // The same handler may follow the game to a new window once its old one is gone.
                if (empty->fn != fn || empty->user != user) return false;
                auto old = empty->window.load();
                return old == window || (!IsWindow(old) && empty->window.compare_exchange_strong(old, window));
            }
            f.release(); // handler and its module must remain resident
            return true;
        }, [](void* p, WindowInputSnapshot* out) {
            return out && out->struct_size >= sizeof(*out) && static_cast<Impl*>(p)->snapshot(*out);
        }};
    }
    bool snapshot(WindowInputSnapshot& out) {
        diagnostics = true;
        out = {}; out.attached = reinterpret_cast<uintptr_t>(attached.load());
        {
            std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
            if (lock) { out.requested = reinterpret_cast<uintptr_t>(requested); out.pending = reinterpret_cast<uintptr_t>(pending); }
        }
        const auto foreground = GetForegroundWindow();
        out.foreground = reinterpret_cast<uintptr_t>(foreground);
        out.window_thread = GetWindowThreadProcessId(reinterpret_cast<HWND>(out.attached), nullptr);
        out.foreground_thread = GetWindowThreadProcessId(foreground, nullptr);
        GUITHREADINFO gui{}; gui.cbSize = sizeof gui;
        if (out.window_thread && GetGUIThreadInfo(out.window_thread, &gui)) out.focus = reinterpret_cast<uintptr_t>(gui.hwndFocus);
        if (out.foreground_thread && GetGUIThreadInfo(out.foreground_thread, &gui)) out.foreground_focus = reinterpret_cast<uintptr_t>(gui.hwndFocus);
        RAWINPUTDEVICE devices[32]{}; UINT count = 32;
        const auto n = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
        out.registration_count = n == UINT(-1) ? count : n;
        if (n == UINT(-1)) out.registration_error = GetLastError();
        if (n != UINT(-1)) for (UINT i = 0; i < n; ++i) if (devices[i].usUsagePage == 1 && devices[i].usUsage == 6) {
            out.keyboard_target = reinterpret_cast<uintptr_t>(devices[i].hwndTarget); out.keyboard_flags = devices[i].dwFlags;
        }
        out.focused = focused; out.messages = messages; out.keys_before = keys_before;
        out.keys_forwarded = keys_forwarded; out.keys_focus_dropped = keys_focus_dropped;
        out.raw = raw; out.raw_keyboard = raw_keyboard; out.focus_changes = focus_changes; out.consumed = consumed_messages;
        out.last_message = last_message; out.last_key = last_key; out.last_modifiers = last_modifiers;
        return true;
    }
    static bool owned(HWND w) {
        DWORD pid = 0;
        return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId() &&
               GetAncestor(w, GA_ROOT) == w;
    }
    bool request(HWND w) {
        if (!owned(w)) return false;
        std::lock_guard<std::mutex> lock(mutex);
        const auto current = attached.load();
        if ((current && current != w) || (pending && pending != w)) return false;
        requested = w; next_poll = {};
        return true;
    }
    void report(const std::string& text) {
        if (status == text) return;
        status = text; loader.log(nullptr, BSX_LOG_INFO, text);
    }
    static uint32_t modifiers() {
        uint32_t m = 0;
        if (GetKeyState(VK_CONTROL) < 0) m |= BSX_KEY_MOD_CTRL;
        if (GetKeyState(VK_MENU) < 0) m |= BSX_KEY_MOD_ALT;
        if (GetKeyState(VK_SHIFT) < 0) m |= BSX_KEY_MOD_SHIFT;
        if (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) m |= BSX_KEY_MOD_WIN;
        return m;
    }
    static LRESULT CALLBACK subclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
        auto& self = *reinterpret_cast<Impl*>(data);
        const bool debug = self.diagnostics.load();
        const bool key = msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP ||
                         msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP || msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP;
        // Attaching while another window is in front leaves the cached flag
        // false, and no activation message need follow when the game comes to
        // the front (seen on 3460 relaunches: every key, F10 included, was
        // dropped). A key arriving while our window is the foreground window
        // proves focus, so recover the flag here instead of dropping it.
        if (key && !self.focused && foreground_source() == reinterpret_cast<uintptr_t>(GetAncestor(hwnd, GA_ROOT))) {
            self.focused = true;
            if (debug) ++self.focus_changes;
        }
        const auto mods = (self.focused || (debug && key) || msg == WM_KILLFOCUS || msg == WM_ACTIVATEAPP || msg == WM_NCDESTROY) ? modifiers() : 0u;
        if (debug) {
            ++self.messages; self.last_message = msg;
            if (key) { ++self.keys_before; self.last_key = static_cast<uint32_t>(wp); self.last_modifiers = mods; }
            if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS || msg == WM_ACTIVATEAPP) ++self.focus_changes;
            if (msg == WM_INPUT) {
                ++self.raw;
                RAWINPUTHEADER header{}; UINT size = sizeof header;
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_HEADER, &header, &size, sizeof header) == sizeof header && header.dwType == RIM_TYPEKEYBOARD)
                    ++self.raw_keyboard;
            }
        }
        if (msg == WM_SETFOCUS || (msg == WM_ACTIVATEAPP && wp)) self.focused = true;
        if (msg == WM_KILLFOCUS || (msg == WM_ACTIVATEAPP && !wp)) self.focused = false;
        if (self.focused || msg == WM_KILLFOCUS || msg == WM_ACTIVATEAPP || msg == WM_NCDESTROY) {
            self.keys.observe(msg, wp, lp, mods);
            if (debug && key) ++self.keys_forwarded;
        } else if (debug && key) ++self.keys_focus_dropped;
        // Only the overlay handler can consume a message. Observation is passive.
        intptr_t result = 0;
        bool consumed = false;
        if (const auto* f = self.filter.load(); f && f->window == hwnd) {
            try { consumed = f->fn(reinterpret_cast<uintptr_t>(hwnd), msg, wp, lp, &result, f->user); }
            catch (...) {} // shipped handler also guards native faults
        }
        if (debug && consumed) ++self.consumed_messages;
        if (msg == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, subclass, id);
            self.attached = nullptr;
            return DefSubclassProc(hwnd, msg, wp, lp);
        }
        return consumed ? static_cast<LRESULT>(result) : DefSubclassProc(hwnd, msg, wp, lp);
    }
    static LRESULT CALLBACK bootstrap(int code, WPARAM wp, LPARAM lp) {
        if (code == HC_ACTION && wp == PM_REMOVE) if (auto* self = installing.load()) {
            const auto& msg = *reinterpret_cast<const MSG*>(lp);
            std::unique_lock<std::mutex> lock(self->mutex, std::try_to_lock);
            if (lock && self->pending == msg.hwnd && owned(msg.hwnd) &&
                GetWindowThreadProcessId(msg.hwnd, nullptr) == GetCurrentThreadId()) {
                // Microsoft forbids SetWindowSubclass across threads. This
                // short, thread-specific hook is only an installation courier.
                if (SetWindowSubclass(msg.hwnd, subclass, reinterpret_cast<UINT_PTR>(self), reinterpret_cast<DWORD_PTR>(self))) {
                    self->focused = GetForegroundWindow() == msg.hwnd;
                    self->keys.reset();
                    self->attached = msg.hwnd;
                    self->pending = nullptr;
                }
            }
        }
        return CallNextHookEx(nullptr, code, wp, lp);
    }
    void cancel_hook() {
        pending = nullptr;
        if (hook) { UnhookWindowsHookEx(hook); hook = nullptr; }
        Impl* expected = this; installing.compare_exchange_strong(expected, nullptr);
    }
    void poll() {
        std::unique_lock<std::mutex> lock(mutex, std::try_to_lock);
        if (!lock) return;
        if (const auto current = attached.load()) {
            if (hook) cancel_hook();
            if (current != reported) {
                char line[192]{};
                std::snprintf(line, sizeof line, "keys: passive window observer attached hwnd=%p on thread %lu; delivery on FRAME", current, GetWindowThreadProcessId(current, nullptr));
                report(line);
                reported = current;
            }
            return;
        }
        reported = nullptr;
        const auto now = std::chrono::steady_clock::now();
        if (hook) {
            if (now - attempted < std::chrono::seconds(2)) {
                const auto target = pending;
                lock.unlock(); PostMessageW(target, WM_NULL, 0, 0); return;
            }
            cancel_hook();
            report("keys: window-thread installation timed out; waiting to retry");
            next_poll = now + std::chrono::seconds(1);
        }
        if (now < next_poll) return;
        next_poll = now + std::chrono::seconds(1);
        HWND target = owned(requested) ? requested : nullptr;
        if (!target) {
            struct Candidates { HWND window = nullptr; unsigned count = 0; } found;
            EnumWindows([](HWND w, LPARAM data) -> BOOL {
                if (!owned(w) || !IsWindowVisible(w) || GetWindow(w, GW_OWNER) ||
                    (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)) return TRUE;
                RECT rect{}; GetClientRect(w, &rect);
                if (rect.right < 320 || rect.bottom < 240) return TRUE;
                auto& f = *reinterpret_cast<Candidates*>(data); f.window = w; ++f.count;
                return TRUE;
            }, reinterpret_cast<LPARAM>(&found));
            if (found.count == 1) target = found.window;
        }
        if (!target) { report("keys: waiting for one unambiguous process window"); return; }
        if (!module && !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                reinterpret_cast<LPCWSTR>(&bootstrap), &module)) {
            report("keys: cannot pin window observer module"); return;
        }
        Impl* empty = nullptr;
        if (!installing.compare_exchange_strong(empty, this)) return;
        pending = target; attempted = now;
        // Observe a posted wake-up as GetMessage/PeekMessage removes it. The
        // target belongs to this process; this never installs a global hook.
        hook = SetWindowsHookExW(WH_GETMESSAGE, bootstrap, nullptr, GetWindowThreadProcessId(target, nullptr));
        if (!hook) {
            cancel_hook(); report("keys: cannot schedule window-thread installation; waiting to retry");
            return;
        }
        report("keys: window-thread installation queued");
        // Do not wake the owner while holding the install mutex: the courier
        // deliberately refuses to wait on it, even for the initial WM_NULL.
        lock.unlock();
        if (!PostMessageW(target, WM_NULL, 0, 0)) {
            lock.lock(); cancel_hook(); report("keys: window disappeared before installation");
        }
    }
};
std::atomic<WindowInput::Impl*> WindowInput::Impl::installing{nullptr};
namespace {
uintptr_t system_foreground() { return reinterpret_cast<uintptr_t>(GetForegroundWindow()); }
std::atomic<ForegroundSource> foreground_source_override{nullptr};
}
uintptr_t foreground_source() {
    const auto source = foreground_source_override.load();
    return source ? source() : system_foreground();
}
void set_foreground_source_for_tests(ForegroundSource source) { foreground_source_override = source; }
WindowInput::WindowInput(Loader& l, KeyObserver& k) : impl_(std::make_unique<Impl>(l, k)) {}
WindowInput::~WindowInput() {
    HWND attached_win = nullptr;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->cancel_hook();
        attached_win = impl_->attached.exchange(nullptr);
    }
    if (attached_win)
        RemoveWindowSubclass(attached_win, Impl::subclass, reinterpret_cast<UINT_PTR>(impl_.get()));
    delete impl_->filter.exchange(nullptr);
}
void WindowInput::poll() { impl_->poll(); }
bool WindowInput::request_window(uintptr_t w) { return impl_->request(reinterpret_cast<HWND>(w)); }
WindowInputService* WindowInput::service() { return &impl_->api; }
uintptr_t WindowInput::window() const { return reinterpret_cast<uintptr_t>(impl_->attached.load()); }
}
