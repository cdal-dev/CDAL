// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "hud_runtime.hpp"
#include "hud_views.hpp"
#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#ifdef CDAL_HAS_HOOKS
#include <cdal/hooks.hpp>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace bsx::lua::hud_runtime {
#ifdef CDAL_HAS_HOOKS
namespace {

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

constexpr std::size_t kMaxSeenElements = 2048u;
constexpr std::size_t kMaxHudQueue = 1024u;
constexpr uint64_t kKeepHiddenMs = 50u;

class SrwExclusiveGuard {
    SRWLOCK& lock_;
public:
    explicit SrwExclusiveGuard(SRWLOCK& lock) noexcept : lock_(lock) { AcquireSRWLockExclusive(&lock_); }
    ~SrwExclusiveGuard() { ReleaseSRWLockExclusive(&lock_); }
    SrwExclusiveGuard(const SrwExclusiveGuard&) = delete;
    SrwExclusiveGuard& operator=(const SrwExclusiveGuard&) = delete;
};

using FindByNameFn = void*(__fastcall*)(void* mgr, const char* name);
using InternFn = uint32_t*(__fastcall*)(uint32_t* out_id, const char* text, uint32_t a3, uint32_t a4);
using AddAndRefreshFn = void(__fastcall*)(void* style_holder, const uint32_t* id_ptr);
using ClassRemoveFn = int32_t(__fastcall*)(void* class_list, const uint32_t* id_ptr);
using RefreshClassStyleFn = void(__fastcall*)(void* style_holder);
using SetFloatPropFn = void(__fastcall*)(void* style_holder, const uint8_t* prop_id,
                                          const float* value, const uint8_t* flag, uint8_t* out_res);

enum class HudOpKind : uint8_t {
    HideElement = 1,
    ShowElement = 2,
    AddClass = 3,
    RemoveClass = 4,
    SetFloatProperty = 5,
    ProbeElement = 6,
    RestoreElement = 7,  // shows the view only if BSX hid it
};

struct PendingHudOp {
    HudOpKind kind = HudOpKind::ProbeElement;
    char name[128]{};
    char class_name[128]{};
    uint8_t prop_id = 0;
    uint8_t flag = 1;
    float value = 0.0f;
};

struct SeenElement {
    char name[128]{};
    bool found = false;
    bool has_visibility_override = false;
    bool visible = true;
};

struct HudRuntimeState {
    SRWLOCK init_lock = SRWLOCK_INIT;
    SRWLOCK lock = SRWLOCK_INIT;

    // Letterbox state and hook
    bool letterbox_attempted = false;
    bool letterbox_ready = false;
    std::string letterbox_err;
    cdal::hooks::MidHook letterbox_hook;
    std::atomic<bool> letterbox_enabled{true};
    std::atomic<float> letterbox_scale{1.0f};

    // Native UI control hooks and state
    bool ui_attempted = false;
    bool ui_ready = false;
    std::string ui_err;
    cdal::hooks::FunctionHook<FindByNameFn> find_hook;
    cdal::hooks::MidHook tick_hook;
    std::uintptr_t addr_find = 0;
    std::uintptr_t addr_intern = 0;
    std::uintptr_t addr_cpp_none = 0;
    std::uintptr_t addr_add_refresh = 0;
    std::uintptr_t addr_class_remove = 0;
    std::uintptr_t addr_refresh_style = 0;
    std::uintptr_t addr_set_float = 0;
    std::uintptr_t off_ctrl_array = 0x30EB8u;
    std::uintptr_t off_ctrl_count = 0x30EC0u;
    std::uintptr_t off_ctrl_name_cache = 0x108u;
    std::atomic<bool> need_enum{true};
    std::atomic<uint32_t> enum_ticks{0};
    // UI thread only. The game hides views with the same class, so BSX remembers which control it added it to.
    uint64_t keep_hidden_at = 0;
    std::map<std::string, void*> hidden_by_us;

    std::vector<PendingHudOp> queue;
    std::vector<SeenElement> seen;
    // Active visibility overrides kept independent of the passive `seen` cache cap.
    std::map<std::string, bool> visibility_overrides;
};

HudRuntimeState g_hud;
thread_local bool tl_in_hud_drain = false;

bool seh_read_u32(std::uintptr_t addr, uint32_t& out) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        out = *reinterpret_cast<const volatile uint32_t*>(addr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_copy_cstr(const char* src, char* dst, std::size_t cap) noexcept {
    if (!src || !dst || cap < 2) return false;
    const auto p = reinterpret_cast<std::uintptr_t>(src);
    if (!is_canon_ptr(p)) return false;
    __try {
        std::size_t i = 0;
        for (; i + 1 < cap; ++i) {
            const char c = src[i];
            dst[i] = c;
            if (c == '\0') return i > 0;
        }
        dst[cap - 1] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        dst[0] = '\0';
        return false;
    }
}

bool seh_call_find(FindByNameFn fn, void* mgr, const char* name, void*& out_ctrl) noexcept {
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

bool seh_read_style_holder(void* ctrl, void*& out_holder) noexcept {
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

void seh_patch_letterbox_stack(std::uintptr_t rsp, bool enabled, float scale) noexcept {
    if (!is_canon_ptr(rsp)) return;
    __try {
        auto patch_slot = [&](std::uintptr_t off) {
            auto* pf = reinterpret_cast<float*>(rsp + off);
            const float v = *pf;
            if (!std::isfinite(v) || v < 0.0f || v > 5000.0f) return;
            if (!enabled) {
                *pf = 0.0f;
            } else if (std::fabs(scale - 1.0f) > 1e-5f) {
                *pf = (std::max)(0.0f, v * scale);
            }
        };
        patch_slot(0x68u);
        patch_slot(0x30u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

bool seh_call_intern(std::uintptr_t fn_addr, uint32_t& out_id, const char* text) noexcept {
    out_id = 0;
    if (!fn_addr || !text || !*text) return false;
    __try {
        uint32_t tmp = 0;
        reinterpret_cast<InternFn>(fn_addr)(&tmp, text, 1u, 0x2FFFFu);
        out_id = tmp;
        return tmp != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_id = 0;
        return false;
    }
}

bool seh_add_and_refresh(std::uintptr_t fn_addr, void* holder, uint32_t class_id) noexcept {
    if (!fn_addr || !holder || class_id == 0u) return false;
    __try {
        uint32_t id = class_id;
        reinterpret_cast<AddAndRefreshFn>(fn_addr)(holder, &id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_remove_and_refresh(std::uintptr_t fn_remove, std::uintptr_t fn_refresh, void* holder,
                            uint32_t class_id) noexcept {
    if (!fn_remove || !fn_refresh || !holder || class_id == 0u) return false;
    __try {
        uint32_t id = class_id;
        auto* list = *reinterpret_cast<void* const*>(reinterpret_cast<std::uintptr_t>(holder) + 8u);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(list))) return false;
        const int32_t res = reinterpret_cast<ClassRemoveFn>(fn_remove)(list, &id);
        if (res >= 0) {
            reinterpret_cast<RefreshClassStyleFn>(fn_refresh)(holder);
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The class list is {u32* items at +0, u32 count at +8} (ID 2899).
bool seh_has_class(void* holder, uint32_t class_id, bool& out) noexcept {
    out = false;
    if (!holder || class_id == 0u) return false;
    __try {
        const auto list = *reinterpret_cast<const std::uintptr_t*>(reinterpret_cast<std::uintptr_t>(holder) + 8u);
        if (list == 0u) return true;
        if (!is_canon_ptr(list)) return false;
        const uint32_t count = *reinterpret_cast<const uint32_t*>(list + 8u);
        if (count == 0u) return true;
        const auto items = *reinterpret_cast<const std::uintptr_t*>(list);
        if (!is_canon_ptr(items) || count > 4096u) return false;
        for (uint32_t i = 0; i < count && !out; ++i) out = reinterpret_cast<const uint32_t*>(items)[i] == class_id;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_set_float_prop(std::uintptr_t fn_addr, void* holder, uint8_t prop_id, float value,
                        uint8_t flag) noexcept {
    if (!fn_addr || !holder || !std::isfinite(value)) return false;
    __try {
        uint8_t pid = prop_id;
        float val = value;
        uint8_t flg = flag;
        uint8_t out_res = 0;
        reinterpret_cast<SetFloatPropFn>(fn_addr)(holder, &pid, &val, &flg, &out_res);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void push_hud_op_locked(const PendingHudOp& op) {
    if (g_hud.queue.size() >= kMaxHudQueue) {
        auto probe_it = std::find_if(g_hud.queue.begin(), g_hud.queue.end(),
                                     [](const PendingHudOp& item) { return item.kind == HudOpKind::ProbeElement; });
        if (probe_it != g_hud.queue.end()) {
            g_hud.queue.erase(probe_it);
        } else {
            g_hud.queue.erase(g_hud.queue.begin());
        }
    }
    g_hud.queue.push_back(op);
}

void prune_visibility_ops_locked(const char* name) {
    if (!name || !*name) return;
    g_hud.queue.erase(
        std::remove_if(g_hud.queue.begin(), g_hud.queue.end(), [&](const PendingHudOp& item) {
            return (item.kind == HudOpKind::HideElement || item.kind == HudOpKind::ShowElement ||
                    item.kind == HudOpKind::RestoreElement) &&
                   std::strcmp(item.name, name) == 0;
        }),
        g_hud.queue.end());
}

bool record_seen_locked(const char* name, bool found, const bool* opt_visible = nullptr,
                        bool* out_apply_override = nullptr, bool* out_visible = nullptr) {
    if (!name || !*name) return false;
    const auto ov_it = g_hud.visibility_overrides.find(name);
    const bool has_ov = (opt_visible != nullptr) || (ov_it != g_hud.visibility_overrides.end());
    const bool eff_vis = opt_visible ? *opt_visible : (ov_it != g_hud.visibility_overrides.end() ? ov_it->second : true);

    for (auto& e : g_hud.seen) {
        if (std::strcmp(e.name, name) == 0) {
            const bool newly_found = found && !e.found;
            if (found) e.found = true;
            if (opt_visible) {
                e.has_visibility_override = true;
                e.visible = *opt_visible;
            } else if (newly_found && has_ov && !eff_vis && out_apply_override && out_visible) {
                e.has_visibility_override = true;
                e.visible = eff_vis;
                *out_apply_override = true;
                *out_visible = eff_vis;
            }
            return true;
        }
    }
    if (g_hud.seen.size() >= kMaxSeenElements) {
        if (found && !opt_visible && has_ov && !eff_vis && out_apply_override && out_visible) {
            *out_apply_override = true;
            *out_visible = eff_vis;
        }
        return false;
    }
    SeenElement entry{};
    std::strncpy(entry.name, name, sizeof(entry.name) - 1u);
    entry.found = found;
    if (has_ov) {
        entry.has_visibility_override = true;
        entry.visible = eff_vis;
    }
    g_hud.seen.push_back(entry);
    if (found && !opt_visible && has_ov && !eff_vis && out_apply_override && out_visible) {
        *out_apply_override = true;
        *out_visible = eff_vis;
    }
    return true;
}

void* __fastcall detour_find_by_name(void* mgr, const char* name) {
    const auto orig = g_hud.find_hook.original();
    void* res = orig ? orig(mgr, name) : nullptr;
    if (tl_in_hud_drain) return res;
    char buf[128]{};
    if (seh_copy_cstr(name, buf, sizeof(buf))) {
        SrwExclusiveGuard lk(g_hud.lock);
        bool apply_ov = false;
        bool vis = true;
        record_seen_locked(buf, res != nullptr, nullptr, &apply_ov, &vis);
        if (apply_ov && !vis) {
            PendingHudOp op{};
            op.kind = HudOpKind::HideElement;
            std::strncpy(op.name, buf, sizeof(op.name) - 1u);
            push_hud_op_locked(op);
        }
    }
    return res;
}

uint32_t resolve_cpp_none_id(std::uintptr_t addr_global, std::uintptr_t addr_intern) noexcept {
    uint32_t id = 0;
    if (addr_global && seh_read_u32(addr_global, id) && id != 0u) return id;
    if (addr_intern) (void)seh_call_intern(addr_intern, id, "!cpp-none");
    return id;
}

// Adds the hidden class unless it is there already, from BSX or from the game itself. `keeping` is the repeated check:
// it leaves a view alone when its classes can't be read.
void hide_ctrl(void* ctrl, void* holder, const char* name, uint32_t class_id, std::uintptr_t addr_add_refresh,
               bool keeping) {
    bool has = false;
    const bool known = seh_has_class(holder, class_id, has);
    if (has || (!known && keeping)) return;
    if (seh_add_and_refresh(addr_add_refresh, holder, class_id)) g_hud.hidden_by_us[name] = ctrl;
}

void apply_hud_op_on_ctrl(void* ctrl, const PendingHudOp& op,
                          std::uintptr_t addr_intern, std::uintptr_t addr_cpp_none,
                          std::uintptr_t addr_add_refresh, std::uintptr_t addr_class_remove,
                          std::uintptr_t addr_refresh_style, std::uintptr_t addr_set_float) {
    if (!ctrl || op.kind == HudOpKind::ProbeElement) return;
    void* holder = nullptr;
    if (!seh_read_style_holder(ctrl, holder)) return;

    switch (op.kind) {
    case HudOpKind::HideElement: {
        if (op.name == kWholeHud) break;  // no menu opens without the game's own HudView
        const uint32_t cid = resolve_cpp_none_id(addr_cpp_none, addr_intern);
        if (cid != 0u) hide_ctrl(ctrl, holder, op.name, cid, addr_add_refresh, false);
        break;
    }
    case HudOpKind::RestoreElement:
    case HudOpKind::ShowElement: {
        const auto ours = g_hud.hidden_by_us.find(op.name);
        const bool hidden_by_us = ours != g_hud.hidden_by_us.end() && ours->second == ctrl;
        if (ours != g_hud.hidden_by_us.end()) g_hud.hidden_by_us.erase(ours);
        if (op.kind == HudOpKind::RestoreElement && !hidden_by_us) break;
        const uint32_t cid = resolve_cpp_none_id(addr_cpp_none, addr_intern);
        if (cid != 0u) (void)seh_remove_and_refresh(addr_class_remove, addr_refresh_style, holder, cid);
        break;
    }
    case HudOpKind::AddClass: {
        uint32_t cid = 0;
        if (seh_call_intern(addr_intern, cid, op.class_name) && cid != 0u) {
            (void)seh_add_and_refresh(addr_add_refresh, holder, cid);
        }
        break;
    }
    case HudOpKind::RemoveClass: {
        uint32_t cid = 0;
        if (seh_call_intern(addr_intern, cid, op.class_name) && cid != 0u) {
            (void)seh_remove_and_refresh(addr_class_remove, addr_refresh_style, holder, cid);
        }
        break;
    }
    case HudOpKind::SetFloatProperty:
        (void)seh_set_float_prop(addr_set_float, holder, op.prop_id, op.value, op.flag);
        break;
    case HudOpKind::ProbeElement:
        break;
    }
}

bool seh_read_ctrl_manager_slice(void* mgr, std::uintptr_t off_array, std::uintptr_t off_count,
                                 std::uintptr_t off_name_cache, std::vector<std::string>& out_names) noexcept {
    out_names.clear();
    const auto m = reinterpret_cast<std::uintptr_t>(mgr);
    if (!is_canon_ptr(m)) return false;
    __try {
        const auto arr = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(m + off_array));
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(m + off_count);
        if (!is_canon_ptr(arr) || cnt == 0u || cnt > 8192u) return false;
        const uint32_t cap = (std::min)(cnt, static_cast<uint32_t>(kMaxSeenElements));
        for (uint32_t i = 0; i < cap; ++i) {
            std::uintptr_t node = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(arr + i * 8u));
            if (!is_canon_ptr(node)) continue;
            for (int depth = 0; depth < 8; ++depth) {
                const auto a0 = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(node + 0xA0u));
                if (is_canon_ptr(a0) && *reinterpret_cast<void* const*>(a0 + 8u) != nullptr) {
                    const auto next = reinterpret_cast<std::uintptr_t>(*reinterpret_cast<void* const*>(node + 0x38u));
                    if (!is_canon_ptr(next)) {
                        node = 0;
                        break;
                    }
                    node = next;
                } else {
                    break;
                }
            }
            if (!is_canon_ptr(node)) continue;
            const auto name_ptr = reinterpret_cast<const char*>(*reinterpret_cast<void* const*>(node + off_name_cache));
            if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(name_ptr))) continue;
            char buf[128]{};
            std::size_t k = 0;
            for (; k + 1 < sizeof(buf); ++k) {
                const char ch = name_ptr[k];
                if (ch == '\0') break;
                if (static_cast<unsigned char>(ch) < 0x20u) {
                    k = 0;
                    break;
                }
                buf[k] = ch;
            }
            if (k > 0) {
                buf[k] = '\0';
                out_names.emplace_back(buf, k);
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void parse_find_by_name_offsets(std::uintptr_t f_find, std::uintptr_t& off_array,
                                std::uintptr_t& off_count, std::uintptr_t& off_name_cache) noexcept {
    const auto bytes = cdal::hooks::read_original(f_find, 160u);
    if (bytes.size() < 96u) return;
    // Match `mov r11, [rcx + disp32]` (4C 8B 99 disp32) and `mov eax, [rcx + disp32]` (8B 81 disp32)
    for (std::size_t i = 0; i + 7 <= bytes.size(); ++i) {
        if (bytes[i] == 0x4C && bytes[i + 1] == 0x8B && bytes[i + 2] == 0x99) {
            uint32_t d = 0;
            std::memcpy(&d, &bytes[i + 3], 4);
            if (d >= 0x100u && d < 0x100000u) off_array = d;
        }
        if (bytes[i] == 0x8B && bytes[i + 1] == 0x81) {
            uint32_t d = 0;
            std::memcpy(&d, &bytes[i + 2], 4);
            if (d >= 0x100u && d < 0x100000u) off_count = d;
        }
        if (bytes[i] == 0x49 && bytes[i + 1] == 0x83 && bytes[i + 2] == 0xBA && i + 8 <= bytes.size() && bytes[i + 7] == 0x00) {
            uint32_t d = 0;
            std::memcpy(&d, &bytes[i + 3], 4);
            if (d >= 0x40u && d < 0x400u) off_name_cache = d;
        }
    }
}

// The game shows its HUD again by itself, for example after the map or the inventory closes. Hides again what
// scripts want hidden, and touches only the views that are showing.
void keep_views_hidden(void* mgr) {
    const uint64_t now = ::GetTickCount64();
    if (now - g_hud.keep_hidden_at < kKeepHiddenMs) return;
    g_hud.keep_hidden_at = now;
    std::set<std::string> names;
    FindByNameFn find_fn = nullptr;
    std::uintptr_t addr_intern = 0, addr_cpp_none = 0, addr_add_refresh = 0;
    {
        SrwExclusiveGuard lk(g_hud.lock);
        if (g_hud.visibility_overrides.empty()) return;
        names = hidden_hud_views(g_hud.visibility_overrides);
        find_fn = g_hud.find_hook.original();
        if (!find_fn) find_fn = reinterpret_cast<FindByNameFn>(g_hud.addr_find);
        addr_intern = g_hud.addr_intern;
        addr_cpp_none = g_hud.addr_cpp_none;
        addr_add_refresh = g_hud.addr_add_refresh;
    }
    if (names.empty() || !find_fn) return;
    const uint32_t hidden_class = resolve_cpp_none_id(addr_cpp_none, addr_intern);
    if (hidden_class == 0u) return;
    tl_in_hud_drain = true;
    for (const auto& name : names) {
        void* ctrl = nullptr;
        void* holder = nullptr;
        if (seh_call_find(find_fn, mgr, name.c_str(), ctrl) && ctrl && seh_read_style_holder(ctrl, holder))
            hide_ctrl(ctrl, holder, name.c_str(), hidden_class, addr_add_refresh, true);
    }
    tl_in_hud_drain = false;
}

void drain_hud_queue(void* mgr) {
    if (!mgr) return;
    const uint32_t tick = g_hud.enum_ticks.fetch_add(1u, std::memory_order_relaxed);
    const bool do_enum = g_hud.need_enum.exchange(false, std::memory_order_acq_rel) || (tick % 180u == 0u);
    std::vector<PendingHudOp> todo;
    FindByNameFn find_fn = nullptr;
    std::uintptr_t addr_intern = 0;
    std::uintptr_t addr_cpp_none = 0;
    std::uintptr_t addr_add_refresh = 0;
    std::uintptr_t addr_class_remove = 0;
    std::uintptr_t addr_refresh_style = 0;
    std::uintptr_t addr_set_float = 0;
    std::uintptr_t off_array = 0x30EB8u;
    std::uintptr_t off_count = 0x30EC0u;
    std::uintptr_t off_name_cache = 0x108u;
    {
        SrwExclusiveGuard lk(g_hud.lock);
        if (g_hud.queue.empty() && !do_enum) return;
        todo.swap(g_hud.queue);
        find_fn = g_hud.find_hook.original();
        if (!find_fn) find_fn = reinterpret_cast<FindByNameFn>(g_hud.addr_find);
        addr_intern = g_hud.addr_intern;
        addr_cpp_none = g_hud.addr_cpp_none;
        addr_add_refresh = g_hud.addr_add_refresh;
        addr_class_remove = g_hud.addr_class_remove;
        addr_refresh_style = g_hud.addr_refresh_style;
        addr_set_float = g_hud.addr_set_float;
        off_array = g_hud.off_ctrl_array;
        off_count = g_hud.off_ctrl_count;
        off_name_cache = g_hud.off_ctrl_name_cache;
    }

    std::vector<std::string> discovered_names;
    if (do_enum) {
        (void)seh_read_ctrl_manager_slice(mgr, off_array, off_count, off_name_cache, discovered_names);
    }

    struct FoundUpdate {
        std::size_t idx = 0;
        bool found = false;
    };
    std::vector<FoundUpdate> updates;
    if (!todo.empty() && find_fn) {
        tl_in_hud_drain = true;
        updates.reserve(todo.size());
        for (std::size_t i = 0; i < todo.size(); ++i) {
            void* ctrl = nullptr;
            (void)seh_call_find(find_fn, mgr, todo[i].name, ctrl);
            updates.push_back({i, ctrl != nullptr});
            if (ctrl) {
                apply_hud_op_on_ctrl(ctrl, todo[i], addr_intern, addr_cpp_none,
                                     addr_add_refresh, addr_class_remove,
                                     addr_refresh_style, addr_set_float);
            }
        }
        tl_in_hud_drain = false;
    }

    if (!discovered_names.empty() || !updates.empty()) {
        SrwExclusiveGuard lk(g_hud.lock);
        for (const auto& nm : discovered_names) {
            bool apply_ov = false;
            bool vis = true;
            record_seen_locked(nm.c_str(), true, nullptr, &apply_ov, &vis);
            if (apply_ov && !vis) {
                PendingHudOp op{};
                op.kind = HudOpKind::HideElement;
                std::strncpy(op.name, nm.c_str(), sizeof(op.name) - 1u);
                push_hud_op_locked(op);
            }
        }
        for (const auto& u : updates) {
            if (u.found) record_seen_locked(todo[u.idx].name, true);
        }
    }
}

bool ensure_letterbox_hook(std::string& error) {
    SrwExclusiveGuard init_lk(g_hud.init_lock);
    if (g_hud.letterbox_ready) return true;
    if (g_hud.letterbox_attempted) {
        error = g_hud.letterbox_err;
        return false;
    }
    g_hud.letterbox_attempted = true;
    if (!cdal_build_supports(
            cdal::ids::pa::uiCommonScript::UiLetterBoxControlView::InterpolateValue_StoreRounded, 0)) {
        g_hud.letterbox_err = "UiLetterBoxControlView::InterpolateValue_StoreRounded unavailable on this build";
        error = g_hud.letterbox_err;
        return false;
    }
    std::string h_err;
    auto hook = cdal::hooks::MidHook::create(
        cdal::ids::pa::uiCommonScript::UiLetterBoxControlView::InterpolateValue_StoreRounded,
        [](cdal_context& ctx) {
            const bool enabled = g_hud.letterbox_enabled.load(std::memory_order_acquire);
            const float scale = g_hud.letterbox_scale.load(std::memory_order_acquire);
            if (!enabled) {
                ctx.xmm1.f32[0] = 0.0f;
                seh_patch_letterbox_stack(ctx.rsp, false, 0.0f);
            } else if (std::fabs(scale - 1.0f) > 1e-5f) {
                ctx.xmm1.f32[0] = (std::max)(0.0f, ctx.xmm1.f32[0] * scale);
                seh_patch_letterbox_stack(ctx.rsp, true, scale);
            }
        },
        {"BSX.Lua.HUD.Letterbox", 0}, &h_err);
    if (!hook) {
        g_hud.letterbox_err = h_err.empty() ? "failed installing letterbox MidHook" : h_err;
        error = g_hud.letterbox_err;
        return false;
    }
    g_hud.letterbox_hook = std::move(hook);
    g_hud.letterbox_ready = true;
    return true;
}

bool ensure_ui_hooks(std::string& error) {
    SrwExclusiveGuard init_lk(g_hud.init_lock);
    if (g_hud.ui_ready) return true;
    if (g_hud.ui_attempted) {
        error = g_hud.ui_err;
        return false;
    }
    g_hud.ui_attempted = true;

    auto opt_addr = [](uint32_t id, std::uintptr_t& dst) {
        dst = cdal_build_supports(id, 0) ? cdal_address(id) : 0;
        return dst != 0;
    };

    std::uintptr_t f_find = 0, f_intern = 0, f_cpp_none = 0, f_add_ref = 0,
                   f_cls_rem = 0, f_ref_sty = 0, f_set_flt = 0;
    if (!opt_addr(cdal::ids::UiControlManager::FindByName, f_find) ||
        !cdal_build_supports(cdal::ids::UiControlManager::GetMenuTimeScale, 0) ||
        !opt_addr(cdal::ids::pa::IndexedStringA::Intern, f_intern) ||
        !opt_addr(cdal::ids::UiNameList::AddAndRefresh, f_add_ref) ||
        !opt_addr(cdal::ids::UIClassList::Remove, f_cls_rem) ||
        !opt_addr(cdal::ids::UIElement::RefreshClassStyle, f_ref_sty) ||
        !opt_addr(cdal::ids::Unclassified::UIScriptSetFloatProperty, f_set_flt)) {
        g_hud.ui_err = "UI control CDAL IDs unavailable on this build";
        error = g_hud.ui_err;
        return false;
    }
    (void)opt_addr(cdal::ids::pa::IndexedStringA::Global_CppNone, f_cpp_none);

    std::uintptr_t off_arr = 0x30EB8u, off_cnt = 0x30EC0u, off_nc = 0x108u;
    parse_find_by_name_offsets(f_find, off_arr, off_cnt, off_nc);

    {
        SrwExclusiveGuard data_lk(g_hud.lock);
        g_hud.addr_find = f_find;
        g_hud.addr_intern = f_intern;
        g_hud.addr_cpp_none = f_cpp_none;
        g_hud.addr_add_refresh = f_add_ref;
        g_hud.addr_class_remove = f_cls_rem;
        g_hud.addr_refresh_style = f_ref_sty;
        g_hud.addr_set_float = f_set_flt;
        g_hud.off_ctrl_array = off_arr;
        g_hud.off_ctrl_count = off_cnt;
        g_hud.off_ctrl_name_cache = off_nc;
    }
    g_hud.need_enum.store(true, std::memory_order_release);

    std::string h_err;
    if (!g_hud.find_hook.install(cdal::ids::UiControlManager::FindByName, &detour_find_by_name,
                                 {"BSX.Lua.HUD.FindByName", 0}, &h_err)) {
        g_hud.ui_err = h_err.empty() ? "failed hooking UiControlManager::FindByName" : h_err;
        error = g_hud.ui_err;
        return false;
    }
    h_err.clear();
    auto tick = cdal::hooks::MidHook::create(
        cdal::ids::UiControlManager::GetMenuTimeScale,
        [](cdal_context& ctx) {
            drain_hud_queue(reinterpret_cast<void*>(ctx.rcx));
            if (ctx.rcx) keep_views_hidden(reinterpret_cast<void*>(ctx.rcx));
        },
        {"BSX.Lua.HUD.UiControlManager", 0}, &h_err);
    if (!tick) {
        g_hud.ui_err = h_err.empty() ? "failed hooking UiControlManager::GetMenuTimeScale" : h_err;
        error = g_hud.ui_err;
        return false;
    }
    g_hud.tick_hook = std::move(tick);
    g_hud.ui_ready = true;
    return true;
}

// Queues the change for one view, and for the whole HUD the change for each of its views. A view that is still
// wanted hidden, by its own name or as a part of the whole HUD, stays hidden. Only a view that a script asks for by
// name is shown when the game itself has hidden it.
void push_visibility_ops_locked(const char* name) {
    const auto push = [name](const std::string& view) {
        const auto own = g_hud.visibility_overrides.find(view);
        const bool asked_for = view == name && own != g_hud.visibility_overrides.end() && own->second;
        PendingHudOp op{};
        op.kind = hud_view_hidden(g_hud.visibility_overrides, view) ? HudOpKind::HideElement
                  : asked_for                                       ? HudOpKind::ShowElement
                                                                    : HudOpKind::RestoreElement;
        std::strncpy(op.name, view.c_str(), sizeof(op.name) - 1u);
        prune_visibility_ops_locked(op.name);
        push_hud_op_locked(op);
    };
    if (name == kWholeHud) {
        for (const auto view : kWholeHudViews) push(std::string(view));
    } else {
        push(name);
    }
}

bool enqueue_hud_op(PendingHudOp op, const bool* opt_visible, std::string& error) {
    if (!op.name[0]) {
        error = "hud element name must not be empty";
        return false;
    }
    if (!ensure_ui_hooks(error)) return false;
    SrwExclusiveGuard lk(g_hud.lock);
    if (opt_visible) {
        g_hud.visibility_overrides[op.name] = *opt_visible;
        record_seen_locked(op.name, false, opt_visible);
        push_visibility_ops_locked(op.name);
        return true;
    }
    push_hud_op_locked(op);
    return true;
}

}  // namespace

void reset() noexcept {
    SrwExclusiveGuard lk(g_hud.lock);
    g_hud.letterbox_enabled.store(true, std::memory_order_release);
    g_hud.letterbox_scale.store(1.0f, std::memory_order_release);

    std::set<std::string> to_restore = hidden_hud_views(g_hud.visibility_overrides);
    for (auto& e : g_hud.seen) {
        if (e.has_visibility_override && !e.visible) {
            to_restore.insert(e.name);
        }
        e.has_visibility_override = false;
        e.visible = true;
    }
    g_hud.visibility_overrides.clear();
    g_hud.queue.clear();
    for (const auto& name : to_restore) {
        PendingHudOp restore{};
        restore.kind = HudOpKind::RestoreElement;
        std::strncpy(restore.name, name.c_str(), sizeof(restore.name) - 1u);
        push_hud_op_locked(restore);
    }
}

bool set_letterbox(bool enabled, float height_scale, std::string& error) {
    if (!std::isfinite(height_scale) || height_scale < 0.0f || height_scale > 4.0f) {
        error = "letterbox scale out of range [0.0, 4.0]";
        return false;
    }
    if (!ensure_letterbox_hook(error)) return false;
    SrwExclusiveGuard lk(g_hud.lock);
    g_hud.letterbox_enabled.store(enabled, std::memory_order_release);
    g_hud.letterbox_scale.store(height_scale, std::memory_order_release);
    return true;
}

void get_letterbox(bool& out_enabled, float& out_scale) noexcept {
    out_enabled = g_hud.letterbox_enabled.load(std::memory_order_acquire);
    out_scale = g_hud.letterbox_scale.load(std::memory_order_acquire);
}

bool set_hud_element(const char* name, bool visible, std::string& error) {
    PendingHudOp op{};
    op.kind = visible ? HudOpKind::ShowElement : HudOpKind::HideElement;
    if (name) std::strncpy(op.name, name, sizeof(op.name) - 1u);
    return enqueue_hud_op(op, &visible, error);
}

bool clear_hud_element(const char* name, std::string& error) {
    if (!name || !*name) {
        error = "hud element name must not be empty";
        return false;
    }
    if (!ensure_ui_hooks(error)) return false;
    char key[sizeof(SeenElement::name)]{};
    std::strncpy(key, name, sizeof(key) - 1u);
    SrwExclusiveGuard lk(g_hud.lock);
    g_hud.visibility_overrides.erase(key);
    for (auto& e : g_hud.seen) {
        if (std::strcmp(e.name, key) == 0) {
            e.has_visibility_override = false;
            e.visible = true;
            break;
        }
    }
    push_visibility_ops_locked(key);
    return true;
}

bool add_class(const char* name, const char* class_name, std::string& error) {
    if (!class_name || !*class_name) {
        error = "class_name must not be empty";
        return false;
    }
    PendingHudOp op{};
    op.kind = HudOpKind::AddClass;
    if (name) std::strncpy(op.name, name, sizeof(op.name) - 1u);
    std::strncpy(op.class_name, class_name, sizeof(op.class_name) - 1u);
    return enqueue_hud_op(op, nullptr, error);
}

bool remove_class(const char* name, const char* class_name, std::string& error) {
    if (!class_name || !*class_name) {
        error = "class_name must not be empty";
        return false;
    }
    PendingHudOp op{};
    op.kind = HudOpKind::RemoveClass;
    if (name) std::strncpy(op.name, name, sizeof(op.name) - 1u);
    std::strncpy(op.class_name, class_name, sizeof(op.class_name) - 1u);
    return enqueue_hud_op(op, nullptr, error);
}

bool set_float_property(const char* name, uint8_t prop_id, float value, uint8_t flag,
                        std::string& error) {
    if (!std::isfinite(value)) {
        error = "float property value must be finite";
        return false;
    }
    PendingHudOp op{};
    op.kind = HudOpKind::SetFloatProperty;
    if (name) std::strncpy(op.name, name, sizeof(op.name) - 1u);
    op.prop_id = prop_id;
    op.value = value;
    op.flag = flag;
    return enqueue_hud_op(op, nullptr, error);
}

bool clear_hud_overrides(std::string& error) {
    if (!ensure_ui_hooks(error)) return false;
    SrwExclusiveGuard lk(g_hud.lock);
    std::set<std::string> to_restore = hidden_hud_views(g_hud.visibility_overrides);
    for (auto& e : g_hud.seen) {
        if (e.has_visibility_override && !e.visible) {
            to_restore.insert(e.name);
        }
        e.has_visibility_override = false;
        e.visible = true;
    }
    g_hud.visibility_overrides.clear();
    for (const auto& name : to_restore) {
        prune_visibility_ops_locked(name.c_str());
        PendingHudOp restore{};
        restore.kind = HudOpKind::RestoreElement;
        std::strncpy(restore.name, name.c_str(), sizeof(restore.name) - 1u);
        push_hud_op_locked(restore);
    }
    return true;
}

bool get_hud_element(const char* name, HudElementInfo& out, std::string& error) {
    out = HudElementInfo{};
    if (!name || !*name) {
        error = "hud element name must not be empty";
        return false;
    }
    if (!ensure_ui_hooks(error)) return false;
    SrwExclusiveGuard lk(g_hud.lock);
    const auto ov_it = g_hud.visibility_overrides.find(name);
    for (const auto& e : g_hud.seen) {
        if (std::strcmp(e.name, name) == 0) {
            std::strncpy(out.name, e.name, sizeof(out.name) - 1u);
            out.found = e.found;
            if (ov_it != g_hud.visibility_overrides.end()) {
                out.has_visibility_override = true;
                out.visible = ov_it->second;
            } else {
                out.has_visibility_override = e.has_visibility_override;
                out.visible = e.visible;
            }
            if (hud_view_hidden(g_hud.visibility_overrides, name)) out.visible = false;
            return true;
        }
    }
    PendingHudOp probe{};
    probe.kind = HudOpKind::ProbeElement;
    std::strncpy(probe.name, name, sizeof(probe.name) - 1u);
    push_hud_op_locked(probe);
    record_seen_locked(name, false);
    std::strncpy(out.name, name, sizeof(out.name) - 1u);
    out.found = false;
    if (ov_it != g_hud.visibility_overrides.end()) {
        out.has_visibility_override = true;
        out.visible = ov_it->second;
    } else {
        out.has_visibility_override = false;
        out.visible = !hud_view_hidden(g_hud.visibility_overrides, name);
    }
    return true;
}

std::vector<HudElementInfo> list_hud_elements(std::string& error) {
    std::vector<HudElementInfo> out;
    if (!ensure_ui_hooks(error)) return out;
    g_hud.need_enum.store(true, std::memory_order_release);
    SrwExclusiveGuard lk(g_hud.lock);
    out.reserve(g_hud.seen.size() + g_hud.visibility_overrides.size());
    std::set<std::string> emitted;
    for (const auto& e : g_hud.seen) {
        HudElementInfo item{};
        std::strncpy(item.name, e.name, sizeof(item.name) - 1u);
        item.found = e.found;
        const auto ov_it = g_hud.visibility_overrides.find(e.name);
        if (ov_it != g_hud.visibility_overrides.end()) {
            item.has_visibility_override = true;
            item.visible = ov_it->second;
        } else {
            item.has_visibility_override = e.has_visibility_override;
            item.visible = e.visible;
        }
        if (hud_view_hidden(g_hud.visibility_overrides, e.name)) item.visible = false;
        emitted.insert(e.name);
        out.push_back(item);
    }
    for (const auto& [name, vis] : g_hud.visibility_overrides) {
        if (emitted.find(name) != emitted.end()) continue;
        HudElementInfo item{};
        std::strncpy(item.name, name.c_str(), sizeof(item.name) - 1u);
        item.found = false;
        item.has_visibility_override = true;
        item.visible = vis;
        out.push_back(item);
    }
    return out;
}

#else

void reset() noexcept {}
bool set_letterbox(bool, float, std::string& error) { error = "CDAL hooks disabled"; return false; }
void get_letterbox(bool& out_enabled, float& out_scale) noexcept { out_enabled = true; out_scale = 1.0f; }
bool set_hud_element(const char*, bool, std::string& error) { error = "CDAL hooks disabled"; return false; }
bool clear_hud_element(const char*, std::string& error) { error = "CDAL hooks disabled"; return false; }
bool add_class(const char*, const char*, std::string& error) { error = "CDAL hooks disabled"; return false; }
bool remove_class(const char*, const char*, std::string& error) { error = "CDAL hooks disabled"; return false; }
bool set_float_property(const char*, uint8_t, float, uint8_t, std::string& error) { error = "CDAL hooks disabled"; return false; }
bool clear_hud_overrides(std::string& error) { error = "CDAL hooks disabled"; return false; }
bool get_hud_element(const char*, HudElementInfo&, std::string& error) { error = "CDAL hooks disabled"; return false; }
std::vector<HudElementInfo> list_hud_elements(std::string& error) { error = "CDAL hooks disabled"; return {}; }

#endif
}  // namespace bsx::lua::hud_runtime
