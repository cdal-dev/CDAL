// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <Windows.h>
#include <imgui.h>
#include <array>
#include <atomic>
#include <bitset>
#include <mutex>

namespace bsx::overlay {
// The window thread only copies scalars. No ImGui, renderer lock or retained
// HRAWINPUT crosses this boundary. The existing shared observer runs first.
struct InputEvent {
    enum Kind { message, raw_mouse } kind = message;
    UINT msg = 0;
    WPARAM wp = 0;
    LPARAM lp = 0;
    unsigned modifiers = 0;
    LONG x = 0, y = 0;
    USHORT buttons = 0;
    SHORT wheel = 0;
    bool absolute = false, no_legacy = false;
};
class InputQueue {
    std::mutex mutex_;
    std::array<InputEvent, 512> events_{};
    size_t count_ = 0;
    bool reset_ = true;
    bool raw_ = false, position_ = false, was_os_cursor_ = false;
    float x_ = 0, y_ = 0;
public:
    std::atomic<uint64_t> received{0}, forwarded{0}, overflows{0};
    bool push(const InputEvent&);
    void reset();
    // FRAME only, with the overlay ImGui context bound. When the OS cursor is
    // visible, follow OS client coordinates and avoid drawing a second cursor.
    void frame(ImGuiIO&, float width, float height, float seconds, bool open,
               bool os_cursor_visible = false, bool has_os_pos = false,
               float os_x = 0.0f, float os_y = 0.0f);
};
// While a menu takes input, the game still gets the release of everything it saw pressed;
// otherwise a key held as the menu opens stays down for the game. Window thread only.
class GameReleases {
    std::bitset<512> keys_;  // pressed in the menu, by scan code and extended bit
    unsigned buttons_ = 0, raw_buttons_ = 0;
public:
    void reset() { keys_.reset(); buttons_ = raw_buttons_ = 0; }
    // Each message the menu takes goes through here; true: hand it to the game as well.
    bool passes(UINT, WPARAM, LPARAM);
    bool passes_raw(const RAWINPUT&);
    bool passes_raw(LPARAM); // while the raw-input handle is still valid
};
bool overlay_input_message(UINT);
unsigned input_modifiers(); // message-time state, on the window thread
// Decode synchronously while the Windows raw-input handle is still valid.
bool read_raw_mouse(HWND, LPARAM, InputEvent&);
InputEvent copy_input_message(HWND, UINT, WPARAM, LPARAM);
}
