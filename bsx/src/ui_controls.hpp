// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// Reads the game's UI controls: which screens are open and whether a view is hidden. BSX.World/1 in BSX.asi samples
// them; BSX.Lua's HUD code uses the same view and class reads. Everything here only reads, on the game's UI thread
// (inside UiControlManager::GetMenuTimeScale). Windows only.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace bsx::ui_controls {

using FindByNameFn = void*(__fastcall*)(void* mgr, const char* name);

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept { return p >= 0x10000ull && p < 0x00007FFFFFFFFFFFull; }

inline bool seh_read_u32(std::uintptr_t addr, std::uint32_t& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile std::uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

inline bool seh_call_find(FindByNameFn fn, void* mgr, const char* name, void*& out_ctrl) noexcept {
    out_ctrl = nullptr;
    if (!fn || !mgr || !name || !*name) return false;
    __try {
        out_ctrl = fn(mgr, name);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ctrl = nullptr;
        return false;
    }
}

inline bool seh_read_style_holder(void* ctrl, void*& out_holder) noexcept {
    out_holder = nullptr;
    const auto p = reinterpret_cast<std::uintptr_t>(ctrl);
    if (!is_canon_ptr(p)) return false;
    __try {
        std::uintptr_t elem = p;
        const auto a0 = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(elem + 0xA0u));
        if (is_canon_ptr(a0) && *reinterpret_cast<void* const*>(a0 + 8u) != nullptr) {
            const auto desc = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(a0 + 0x28u));
            if (!is_canon_ptr(desc)) return false;
            elem = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(desc + 0x120u));
            if (!is_canon_ptr(elem)) return false;
            const auto ea0 = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(elem + 0xA0u));
            if (is_canon_ptr(ea0) && *reinterpret_cast<void* const*>(ea0 + 8u) != nullptr) return false;
        }
        const auto holder = *reinterpret_cast<void* const*>(elem + 0x20u);
        const auto hp = reinterpret_cast<std::uintptr_t>(holder);
        if (!is_canon_ptr(hp)) return false;
        if (*reinterpret_cast<void* const*>(hp) != reinterpret_cast<void*>(elem)) return false;
        out_holder = holder;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_holder = nullptr;
        return false;
    }
}

// The class list is {u32* items at +0, u32 count at +8} (ID 2899).
inline bool seh_has_class(void* holder, std::uint32_t class_id, bool& out) noexcept {
    out = false;
    if (!holder || class_id == 0u) return false;
    __try {
        const auto list = *reinterpret_cast<const std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(holder) + 8u);
        if (list == 0u) return true;
        if (!is_canon_ptr(list)) return false;
        const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(list + 8u);
        if (count == 0u) return true;
        const auto items = *reinterpret_cast<const std::uintptr_t*>(list);
        if (!is_canon_ptr(items) || count > 4096u) return false;
        for (std::uint32_t i = 0; i < count && !out; ++i) out = reinterpret_cast<const std::uint32_t*>(items)[i] == class_id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Where the screen fields are on this game build. The two offsets without an ID come from the game's own code.
struct ScreenLayout {
    std::uintptr_t off_desc_link = 0;
    std::uintptr_t off_req_scale = 0;
    std::uintptr_t off_state = 0;
    std::uintptr_t off_script = 0;
    std::uintptr_t vt_world_map = 0;
    std::uintptr_t vt_main_menu = 0;
};

struct Screens {
    bool world_map_open = false;
    bool main_menu_open = false;
    bool menu_open = false;
    float menu_time_scale = 1.0f;
    std::uint32_t active_control_count = 0;
};

// Finds the descriptor's active-state byte (`0F B6 ?? disp32`, movzx r32, byte ptr [reg + disp32]) and its script
// pointer (`48 8B ?? disp32`, mov r64, qword ptr [reg + disp32]) in the code of GetMenuTimeScale. rm == 4 has a SIB byte.
inline bool parse_descriptor_offsets(const std::vector<std::uint8_t>& code, ScreenLayout& out) {
    out.off_state = out.off_script = 0;
    for (std::size_t i = 0; i + 7 <= code.size(); ++i) {
        std::uint32_t d = 0;
        std::memcpy(&d, &code[i + 3], 4);
        const bool base_disp32 = (code[i + 2] & 0xC0u) == 0x80u && (code[i + 2] & 7u) != 4u;
        if (!base_disp32) continue;
        if (!out.off_state && code[i] == 0x0F && code[i + 1] == 0xB6 && d >= 0x100u && d < 0x1000u) out.off_state = d;
        if (out.off_state && !out.off_script && code[i] == 0x48 && code[i + 1] == 0x8B && d >= 0x80u && d < out.off_state)
            out.off_script = d;
    }
    return out.off_state && out.off_script;
}

inline bool seh_sample_screens(std::uintptr_t mgr, const ScreenLayout& at, Screens& out) noexcept {
    out = Screens{};
    if (mgr < 0x10000u || !at.off_desc_link || !at.off_req_scale || !at.off_state || !at.off_script) return false;
    __try {
        const std::uintptr_t list_hdr = *reinterpret_cast<const std::uintptr_t*>(mgr + 0x38u);
        if (list_hdr < 0x10000u) return false;
        const std::uintptr_t arr = *reinterpret_cast<const std::uintptr_t*>(list_hdr);
        const std::uint32_t count = *reinterpret_cast<const std::uint32_t*>(list_hdr + 8u);
        if (count == 0u) return true;
        if (arr < 0x10000u) return false;
        const std::uint32_t capped = count > 256u ? 256u : count;
        for (std::uint32_t i = 0; i < capped; ++i) {
            const std::uintptr_t ctrl = reinterpret_cast<const std::uintptr_t*>(arr)[i];
            if (ctrl < 0x10000u) continue;
            const std::uintptr_t link = *reinterpret_cast<const std::uintptr_t*>(ctrl + 0xA0u);
            if (link < 0x10000u) continue;
            const std::uintptr_t desc = *reinterpret_cast<const std::uintptr_t*>(link + at.off_desc_link);
            if (desc < 0x10000u) continue;
            const std::uint8_t st = *reinterpret_cast<const std::uint8_t*>(desc + at.off_state);
            if (st != 0u && st != 1u) continue;
            ++out.active_control_count;
            const float req = *reinterpret_cast<const float*>(desc + at.off_req_scale);
            if (req == req && req >= 0.0f && req < 0.999f) {
                out.menu_open = true;
                if (req < out.menu_time_scale) out.menu_time_scale = req;
            }
            const std::uintptr_t script = *reinterpret_cast<const std::uintptr_t*>(desc + at.off_script);
            if (script >= 0x10000u) {
                const std::uintptr_t vt = *reinterpret_cast<const std::uintptr_t*>(script);
                if (at.vt_world_map && vt == at.vt_world_map) out.world_map_open = out.menu_open = true;
                if (at.vt_main_menu && vt == at.vt_main_menu) out.main_menu_open = out.menu_open = true;
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace bsx::ui_controls
