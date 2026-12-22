// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "input.hpp"
#include <algorithm>
#include <cmath>

// The pinned Win32 backend deliberately makes this mapping non-static for
// other input producers. Use its scan-code/layout handling, not a second map.
extern ImGuiKey ImGui_ImplWin32_KeyEventToImGuiKey(WPARAM, LPARAM);

namespace bsx::overlay {
bool overlay_input_message(UINT m) {
    return (m >= WM_KEYFIRST && m <= WM_KEYLAST) ||
           (m >= WM_MOUSEFIRST && m <= WM_MOUSELAST);
}
unsigned input_modifiers() {
    return (GetKeyState(VK_CONTROL) < 0 ? 1u : 0u) |
           (GetKeyState(VK_SHIFT) < 0 ? 2u : 0u) |
           (GetKeyState(VK_MENU) < 0 ? 4u : 0u) |
           (GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0 ? 8u : 0u);
}
InputEvent copy_input_message(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    InputEvent e; e.msg = msg; e.wp = wp; e.lp = lp; e.modifiers = input_modifiers();
    if (wp == VK_SHIFT && (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP))
        e.wp = MapVirtualKeyW((lp >> 16) & 0xff, MAPVK_VSC_TO_VK_EX);
    if (wp == VK_CONTROL && (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP))
        e.wp = (lp & (1 << 24)) ? VK_RCONTROL : VK_LCONTROL;
    if (wp == VK_MENU && (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP))
        e.wp = (lp & (1 << 24)) ? VK_RMENU : VK_LMENU;
    if (msg == WM_CHAR && !IsWindowUnicode(hwnd)) {
        wchar_t ch = 0; const char byte = static_cast<char>(wp);
        if (MultiByteToWideChar(CP_ACP, 0, &byte, 1, &ch, 1)) e.wp = ch;
        else e.wp = 0;
    }
    return e;
}
bool read_raw_mouse(HWND hwnd, LPARAM lp, InputEvent& e) {
    RAWINPUT raw{}; UINT bytes = sizeof raw;
    const auto read = GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &bytes, sizeof(RAWINPUTHEADER));
    if (read == UINT(-1) || read < sizeof(RAWINPUTHEADER) + sizeof(RAWMOUSE) || raw.header.dwType != RIM_TYPEMOUSE) return false;
    e.kind = InputEvent::raw_mouse; e.x = raw.data.mouse.lLastX; e.y = raw.data.mouse.lLastY;
    e.absolute = (raw.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) != 0;
    e.buttons = raw.data.mouse.usButtonFlags; e.wheel = static_cast<SHORT>(raw.data.mouse.usButtonData);
    if (e.absolute) {
        const bool desktop = (raw.data.mouse.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
        POINT pos{MulDiv(e.x, GetSystemMetrics(desktop ? SM_CXVIRTUALSCREEN : SM_CXSCREEN) - 1, 65535),
                  MulDiv(e.y, GetSystemMetrics(desktop ? SM_CYVIRTUALSCREEN : SM_CYSCREEN) - 1, 65535)};
        if (desktop) { pos.x += GetSystemMetrics(SM_XVIRTUALSCREEN); pos.y += GetSystemMetrics(SM_YVIRTUALSCREEN); }
        if (!ScreenToClient(hwnd, &pos)) return false;
        e.x = pos.x; e.y = pos.y;
    }
    // Raw motion drives the software cursor. Buttons/wheel normally arrive as
    // legacy messages too: use raw edges only for an explicit NOLEGACY mouse.
    RAWINPUTDEVICE devices[32]{}; UINT count = 32;
    const auto n = GetRegisteredRawInputDevices(devices, &count, sizeof(RAWINPUTDEVICE));
    if (n != UINT(-1)) for (UINT i = 0; i < n; ++i)
        if (devices[i].usUsagePage == 1 && devices[i].usUsage == 2 &&
            (!devices[i].hwndTarget || devices[i].hwndTarget == hwnd))
            e.no_legacy = (devices[i].dwFlags & RIDEV_NOLEGACY) == RIDEV_NOLEGACY;
    return true;
}
bool GameReleases::passes(UINT msg, WPARAM wp, LPARAM lp) {
    const auto button = [&](unsigned n, bool down) {
        const unsigned bit = 1u << n;
        if (down) { buttons_ |= bit; return false; }
        const bool menu = (buttons_ & bit) != 0;
        buttons_ &= ~bit;
        return !menu;
    };
    const unsigned x = HIWORD(wp) == XBUTTON1 ? 3 : 4;
    switch (msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return button(0, true);
    case WM_LBUTTONUP: return button(0, false);
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return button(1, true);
    case WM_RBUTTONUP: return button(1, false);
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return button(2, true);
    case WM_MBUTTONUP: return button(2, false);
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: return button(x, true);
    case WM_XBUTTONUP: return button(x, false);
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        // Bit 30: it was already down. A repeat of a key the game saw pressed stays the game's.
        if (!(lp & (LPARAM(1) << 30))) keys_.set((lp >> 16) & 0x1ff);
        return false;
    case WM_KEYUP: case WM_SYSKEYUP: {
        const size_t key = (lp >> 16) & 0x1ff;
        const bool menu = keys_.test(key);
        keys_.reset(key);
        return !menu;
    }
    default: return false;
    }
}
bool GameReleases::passes_raw(const RAWINPUT& raw) {
    // A raw key press doesn't say whether it is a repeat, so every raw key release passes.
    if (raw.header.dwType == RIM_TYPEKEYBOARD) return (raw.data.keyboard.Flags & RI_KEY_BREAK) != 0;
    if (raw.header.dwType != RIM_TYPEMOUSE) return false;
    bool pass = false;
    for (unsigned n = 0; n < 5; ++n) {
        const unsigned bit = 1u << n;
        if (raw.data.mouse.usButtonFlags & (1u << (n * 2))) raw_buttons_ |= bit;
        if (raw.data.mouse.usButtonFlags & (2u << (n * 2))) {
            pass = pass || !(raw_buttons_ & bit);
            raw_buttons_ &= ~bit;
        }
    }
    return pass;
}
bool GameReleases::passes_raw(LPARAM lp) {
    RAWINPUT raw{}; UINT bytes = sizeof raw;
    const auto read = GetRawInputData(reinterpret_cast<HRAWINPUT>(lp), RID_INPUT, &raw, &bytes, sizeof(RAWINPUTHEADER));
    return read != UINT(-1) && read >= sizeof(RAWINPUTHEADER) && passes_raw(raw);
}
namespace {
bool only_moves(const InputEvent& e) {
    return e.kind == InputEvent::raw_mouse ? !e.buttons && !e.wheel : e.msg == WM_MOUSEMOVE;
}
}
bool InputQueue::push(const InputEvent& e) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++received;
    // A fast mouse sends thousands of moves a second: a run of moves takes one slot of each
    // kind, so a slow frame can't fill the queue with them. Presses keep their place.
    if (only_moves(e)) for (size_t i = count_; i-- && only_moves(events_[i]);) {
        auto& last = events_[i];
        if (last.kind != e.kind) continue; // raw and window moves are never both used
        if (e.kind == InputEvent::raw_mouse) {
            if (last.absolute != e.absolute || last.no_legacy != e.no_legacy) break;
            if (!e.absolute) { last.x += e.x; last.y += e.y; return true; }
        }
        last = e; return true;
    }
    if (count_ == events_.size()) { count_ = 0; reset_ = true; ++overflows; return false; }
    events_[count_++] = e; return true;
}
void InputQueue::reset() {
    std::lock_guard<std::mutex> lock(mutex_); count_ = 0; reset_ = true;
}
void InputQueue::frame(ImGuiIO& io, float width, float height, float seconds, bool open,
                       bool os_cursor_visible, bool has_os_pos, float os_x, float os_y) {
    std::array<InputEvent, 512> events; size_t count; bool reset;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        count = count_; std::copy_n(events_.begin(), count, events.begin());
        count_ = 0; reset = reset_; reset_ = false;
    }
    io.DisplaySize = ImVec2((std::max)(width, 0.0f), (std::max)(height, 0.0f));
    io.DeltaTime = std::isfinite(seconds) && seconds > 0 ? (std::min)(seconds, 0.25f) : 1.0f / 60.0f;
    io.MouseDrawCursor = open && !os_cursor_visible;
    if (reset || !open) {
        io.ClearEventsQueue(); io.ClearInputKeys(); io.ClearInputMouse();
        raw_ = position_ = was_os_cursor_ = false;
    }
    if (!open) return;
    if (os_cursor_visible) {
        raw_ = false;
        if (has_os_pos) { x_ = os_x; y_ = os_y; position_ = true; }
    } else if (was_os_cursor_ && has_os_pos) {
        x_ = os_x; y_ = os_y; position_ = true;
    }
    was_os_cursor_ = os_cursor_visible;
    if (!position_) {
        x_ = has_os_pos ? os_x : width * 0.5f;
        y_ = has_os_pos ? os_y : height * 0.5f;
        position_ = true;
    }
    if (!os_cursor_visible) {
        // Ignore OS recentering while the game hides its cursor, even if its
        // legacy move was queued before the first raw packet.
        for (size_t i = 0; i < count; ++i) if (events[i].kind == InputEvent::raw_mouse) raw_ = true;
    }
    const auto position = [&] {
        x_ = std::clamp(x_, 0.0f, (std::max)(width - 1, 0.0f));
        y_ = std::clamp(y_, 0.0f, (std::max)(height - 1, 0.0f));
        io.AddMousePosEvent(x_, y_);
    };
    position();
    for (size_t i = 0; i < count; ++i) {
        const auto& e = events[i];
        if (e.kind == InputEvent::raw_mouse) {
            if (!os_cursor_visible) {
                if (e.absolute) { x_ = float(e.x); y_ = float(e.y); }
                else { x_ += float(e.x); y_ += float(e.y); }
                position();
            }
            if (e.no_legacy) {
                for (int button = 0; button < 5; ++button) {
                    if (e.buttons & (1 << (button * 2))) io.AddMouseButtonEvent(button, true);
                    if (e.buttons & (2 << (button * 2))) io.AddMouseButtonEvent(button, false);
                }
                if (e.buttons & RI_MOUSE_WHEEL) io.AddMouseWheelEvent(0, float(e.wheel) / WHEEL_DELTA);
                if (e.buttons & RI_MOUSE_HWHEEL) io.AddMouseWheelEvent(-float(e.wheel) / WHEEL_DELTA, 0);
            }
            ++forwarded; continue;
        }
        switch (e.msg) {
        case WM_MOUSEMOVE:
            if (raw_ || (os_cursor_visible && has_os_pos)) continue;
            x_ = float(static_cast<SHORT>(LOWORD(e.lp))); y_ = float(static_cast<SHORT>(HIWORD(e.lp))); position();
            break;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: io.AddMouseButtonEvent(0, true); break;
        case WM_LBUTTONUP: io.AddMouseButtonEvent(0, false); break;
        case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: io.AddMouseButtonEvent(1, true); break;
        case WM_RBUTTONUP: io.AddMouseButtonEvent(1, false); break;
        case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: io.AddMouseButtonEvent(2, true); break;
        case WM_MBUTTONUP: io.AddMouseButtonEvent(2, false); break;
        case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
            io.AddMouseButtonEvent(HIWORD(e.wp) == XBUTTON1 ? 3 : 4, e.msg != WM_XBUTTONUP); break;
        case WM_MOUSEWHEEL: io.AddMouseWheelEvent(0, float(static_cast<SHORT>(HIWORD(e.wp))) / WHEEL_DELTA); break;
        case WM_MOUSEHWHEEL: io.AddMouseWheelEvent(-float(static_cast<SHORT>(HIWORD(e.wp))) / WHEEL_DELTA, 0); break;
        case WM_CHAR:
            if (e.wp == 0 || e.wp >= 0x10000) continue;
            io.AddInputCharacterUTF16(static_cast<ImWchar16>(e.wp)); break;
        case WM_UNICHAR:
            if (e.wp == UNICODE_NOCHAR) continue;
            io.AddInputCharacter(static_cast<unsigned>(e.wp)); break;
        case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: {
            io.AddKeyEvent(ImGuiMod_Ctrl, (e.modifiers & 1) != 0);
            io.AddKeyEvent(ImGuiMod_Shift, (e.modifiers & 2) != 0);
            io.AddKeyEvent(ImGuiMod_Alt, (e.modifiers & 4) != 0);
            io.AddKeyEvent(ImGuiMod_Super, (e.modifiers & 8) != 0);
            const auto key = ImGui_ImplWin32_KeyEventToImGuiKey(e.wp, e.lp);
            const bool down = e.msg == WM_KEYDOWN || e.msg == WM_SYSKEYDOWN;
            if (key != ImGuiKey_None) {
                if (key == ImGuiKey_PrintScreen && !down) io.AddKeyEvent(key, true);
                io.AddKeyEvent(key, down);
                io.SetKeyEventNativeData(key, static_cast<int>(e.wp), (e.lp >> 16) & 0xff);
            }
            break;
        }
        default: continue;
        }
        ++forwarded;
    }
}
}
