// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "vfx_runtime.hpp"
#include <cdal/cdal.h>
#include <cdal/ids.hpp>
#ifdef CDAL_HAS_HOOKS
#include <cdal/hooks.hpp>
#endif
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <mutex>
#include <unordered_set>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <intrin.h>

namespace bsx::lua::vfx_runtime {
#ifdef CDAL_HAS_HOOKS
namespace {

constexpr uint32_t kMaxActiveVfx = 64u;
constexpr uint32_t kMaxHierarchyNodes = 256u;
constexpr uint32_t kMaxMeshSetParts = 128u;
constexpr uint32_t kMaxMetadataEmitters = 256u;

constexpr bool is_canon_ptr(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL;
}

struct EffectHandle24 {
    void* ref0 = nullptr;
    uint64_t instance_id = 0;
    void* ref2 = nullptr;
};
static_assert(sizeof(EffectHandle24) == 24, "EffectHandle24 size mismatch");

using detail::Transform44Pod;
using detail::make_local_transform44;
using detail::make_transform44;

struct EffectMetadataPod {
    bool prepared = false;
    bool cpu_active = false;
    bool gpu_active = false;
    bool has_instance = false;
    bool looping = false;
    float age = 0.0f;
    float duration = 0.0f;
    float rate = 1.0f;
    uint32_t emitter_count = 0;
    uint32_t gpu_emitter_count = 0;
    uint64_t generation = 0;
    std::uintptr_t instance = 0;
    uint64_t gpu_ticket = 0;
};

struct ControlSlot {
    std::atomic<uint64_t> seq{0};
    std::atomic<bool> active{false};
    std::atomic<std::uintptr_t> instance{0};
    std::atomic<std::uintptr_t> comp{0};
    std::atomic<uint64_t> comp_gen{0};
    std::atomic<float> speed{1.0f};
    std::atomic<bool> paused{false};
    std::atomic<int8_t> looping_override{-1};
};

using EffectInstanceUpdateFn = void(__fastcall*)(
    std::uintptr_t inst, float dt, std::uintptr_t pos, std::uintptr_t ctx_a, std::uintptr_t ctx_b);

ControlSlot g_ctrl_slots[kMaxActiveVfx];
std::atomic<uint64_t> g_ctrl_active_mask{0};
cdal::hooks::FunctionHook<EffectInstanceUpdateFn>* g_update_hook = nullptr;

// ---------------------------------------------------------------------------
// POD noexcept SEH leaf helpers (zero C++ destructors under /EHsc)
// ---------------------------------------------------------------------------

bool seh_copy_pod(void* dst, const void* src, std::size_t sz) noexcept {
    if (!dst || !src || sz == 0) return false;
    __try {
        std::memcpy(dst, src, sz);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_cstr_256(std::uintptr_t addr, char (&out)[256]) noexcept {
    if (!is_canon_ptr(addr)) return false;
    __try {
        const char* p = reinterpret_cast<const char*>(addr);
        std::size_t i = 0;
        for (; i < 255; ++i) {
            const char ch = p[i];
            out[i] = ch;
            if (ch == '\0') return i > 0;
        }
        out[255] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out[0] = '\0';
        return false;
    }
}

bool seh_call_init_param(std::uintptr_t fn_addr, void* param_obj) noexcept {
    if (!fn_addr || !param_obj) return false;
    __try {
        using Fn = void (*)(void*);
        reinterpret_cast<Fn>(fn_addr)(param_obj);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_assign_path(std::uintptr_t fn_addr, void* prop_slot, const char* path) noexcept {
    if (!fn_addr || !prop_slot || !path) return false;
    __try {
        using Fn = void (*)(void*, const char*);
        reinterpret_cast<Fn>(fn_addr)(prop_slot, path);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_destroy_desc(std::uintptr_t fn_addr, void* desc) noexcept {
    if (!fn_addr || !desc) return false;
    __try {
        using Fn = void (*)(void*);
        reinterpret_cast<Fn>(fn_addr)(desc);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_apply_overrides(std::uintptr_t fn_addr, void* param_map,
                              const void* ov_desc, const char* emitter_filter) noexcept {
    if (!fn_addr || !param_map || !ov_desc || !emitter_filter) return false;
    __try {
        using Fn = void (*)(void*, const void*, const char*);
        reinterpret_cast<Fn>(fn_addr)(param_map, ov_desc, emitter_filter);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_intern_string(std::uintptr_t fn_addr, uint32_t& out_id, const char* text) noexcept {
    if (!fn_addr || !text || !*text) return false;
    __try {
        using Fn = uint32_t* (*)(uint32_t*, const char*, uint32_t, uint32_t);
        uint32_t tmp = 0;
        reinterpret_cast<Fn>(fn_addr)(&tmp, text, 1u, 0x2FFFFu);
        out_id = tmp;
        return tmp != 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_id = 0u;
        return false;
    }
}

bool seh_call_spawn_effect(std::uintptr_t fn_addr, void* effect_comp, void* desc,
                           EffectHandle24& out_h, uint8_t& out_ok) noexcept {
    out_ok = 0;
    if (!fn_addr || !effect_comp || !desc) return false;
    __try {
        using Fn = uint8_t (*)(void*, void*, void*);
        out_ok = reinterpret_cast<Fn>(fn_addr)(effect_comp, desc, &out_h);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_ok = 0;
        return false;
    }
}

bool seh_call_set_local_xf(std::uintptr_t fn_addr, void* scene_obj, const Transform44Pod* xf) noexcept {
    if (!fn_addr || !scene_obj || !xf) return false;
    __try {
        using Fn = void (*)(void*, const void*, uint8_t, uint8_t);
        reinterpret_cast<Fn>(fn_addr)(scene_obj, xf, 0, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_effect_enable(std::uintptr_t fn_addr, std::uintptr_t comp, uint8_t enabled) noexcept {
    if (!fn_addr || !is_canon_ptr(comp)) return false;
    __try {
        using Fn = void (*)(std::uintptr_t, const uint8_t*);
        const uint8_t flag = enabled;
        reinterpret_cast<Fn>(fn_addr)(comp, &flag);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_lookup_indexed_string_direct(std::uintptr_t table_global, uint32_t id,
                                      char (&buf)[128], uint16_t& out_len) noexcept {
    out_len = 0;
    buf[0] = '\0';
    if (!table_global || id == 0u || id >= 0x2FFFFu) return false;
    __try {
        const std::uintptr_t table = *reinterpret_cast<const std::uintptr_t*>(table_global);
        if (!is_canon_ptr(table)) return false;
        const std::uintptr_t direct_arr = *reinterpret_cast<const std::uintptr_t*>(table + 0x58u);
        if (is_canon_ptr(direct_arr) && (direct_arr & 7u) == 0u) {
            const char* sptr = *reinterpret_cast<const char* const*>(
                direct_arr + static_cast<std::uintptr_t>(id) * 16u);
            if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(sptr))) {
                uint16_t len = 0;
                bool terminated = false;
                for (; len < 128u; ++len) {
                    const unsigned char ch = static_cast<unsigned char>(sptr[len]);
                    if (ch == '\0') {
                        terminated = true;
                        break;
                    }
                    if (ch < 0x20u || ch > 0x7Eu || len == 127u) {
                        len = 0;
                        break;
                    }
                    buf[len] = static_cast<char>(ch);
                }
                if (terminated && len > 0u) {
                    buf[len] = '\0';
                    out_len = len;
                    return true;
                }
            }
        }
        const uint32_t entry_count = *reinterpret_cast<const uint32_t*>(table + 0x34u);
        const std::uintptr_t entries = *reinterpret_cast<const std::uintptr_t*>(table + 0x48u);
        if (entry_count == 0u || !is_canon_ptr(entries) || (entries & 7u) != 0u) return false;
        const uint32_t limit = (entry_count < 32768u) ? entry_count : 32768u;
        for (uint32_t i = 0; i < limit; ++i) {
            const std::uintptr_t entry = entries + static_cast<std::uintptr_t>(i) * 0x20u;
            const uint32_t ekey = *reinterpret_cast<const uint32_t*>(entry + 0x18u);
            if (ekey != id) continue;
            const char* sptr = *reinterpret_cast<const char* const*>(entry + 0x08u);
            const uint16_t slen = *reinterpret_cast<const uint16_t*>(entry + 0x14u);
            if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(sptr)) || slen == 0u || slen >= 128u)
                return false;
            for (uint16_t j = 0; j < slen; ++j) {
                const unsigned char ch = static_cast<unsigned char>(sptr[j]);
                if (ch < 0x20u || ch > 0x7Eu) {
                    buf[0] = '\0';
                    return false;
                }
                buf[j] = static_cast<char>(ch);
            }
            if (sptr[slen] != '\0') {
                buf[0] = '\0';
                return false;
            }
            buf[slen] = '\0';
            out_len = slen;
            return true;
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buf[0] = '\0';
        out_len = 0;
        return false;
    }
}

bool seh_read_effect_component_state(std::uintptr_t comp, bool& prepared,
                                     bool& cpu_active, bool& gpu_active) noexcept {
    prepared = false;
    cpu_active = false;
    gpu_active = false;
    if (!is_canon_ptr(comp)) return false;
    __try {
        const uint8_t prep = *reinterpret_cast<const uint8_t*>(comp + 0x5Cu);
        const std::uintptr_t cpu = *reinterpret_cast<const std::uintptr_t*>(comp + 0x250u);
        const uint64_t ticket = *reinterpret_cast<const uint64_t*>(comp + 0x270u);
        prepared = (prep != 0u);
        cpu_active = is_canon_ptr(cpu);
        gpu_active = (ticket != (std::numeric_limits<uint64_t>::max)());
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        prepared = false;
        cpu_active = false;
        gpu_active = false;
        return false;
    }
}

bool seh_read_effect_metadata(std::uintptr_t comp, EffectMetadataPod& out) noexcept {
    out = EffectMetadataPod{};
    if (!is_canon_ptr(comp)) return false;
    __try {
        const uint8_t prep = *reinterpret_cast<const uint8_t*>(comp + 0x5Cu);
        const std::uintptr_t inst = *reinterpret_cast<const std::uintptr_t*>(comp + 0x250u);
        const uint64_t gen = *reinterpret_cast<const uint64_t*>(comp + 0x268u);
        const uint64_t ticket = *reinterpret_cast<const uint64_t*>(comp + 0x270u);
        out.prepared = (prep != 0u);
        out.cpu_active = is_canon_ptr(inst);
        out.gpu_active = (ticket != (std::numeric_limits<uint64_t>::max)());
        out.generation = gen;
        out.gpu_ticket = ticket;
        if (!out.cpu_active) return true;

        if (*reinterpret_cast<const uint32_t*>(inst) == 0xFEFEFEFEu) return true;
        if (*reinterpret_cast<const std::uintptr_t*>(inst + 0x28u) != comp) return true;

        out.has_instance = true;
        out.instance = inst;

        const double age = *reinterpret_cast<const double*>(inst + 0x170u);
        if (std::isfinite(age) && age >= 0.0) {
            out.age = static_cast<float>(age);
        }
        const float end_time = *reinterpret_cast<const float*>(inst + 0x78u);
        if (std::isfinite(end_time) && end_time >= 0.0f) {
            out.duration = end_time;
        }
        const float rate = *reinterpret_cast<const float*>(inst + 0x17Cu);
        if (std::isfinite(rate) && rate >= 0.0f) {
            out.rate = rate;
        }
        const uint8_t flags = *reinterpret_cast<const uint8_t*>(inst + 0x20u);
        out.looping = (flags & 0x08u) != 0u;

        const uint32_t raw_count = *reinterpret_cast<const uint32_t*>(inst + 0x2C0u);
        out.emitter_count = raw_count;
        const std::uintptr_t emitters = *reinterpret_cast<const std::uintptr_t*>(inst + 0x2B8u);
        if (is_canon_ptr(emitters) && raw_count > 0u) {
            const uint32_t n = (raw_count < kMaxMetadataEmitters) ? raw_count : kMaxMetadataEmitters;
            uint32_t gpu_cnt = 0;
            for (uint32_t i = 0; i < n; ++i) {
                const std::uintptr_t em = emitters + static_cast<std::uintptr_t>(i) * 0x310u;
                const int32_t em_ticket = *reinterpret_cast<const int32_t*>(em + 0x2D0u);
                if (em_ticket >= 0) ++gpu_cnt;
            }
            out.gpu_emitter_count = gpu_cnt;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out = EffectMetadataPod{};
        return false;
    }
}

bool seh_set_effect_instance_inheritance(std::uintptr_t comp, uint8_t mask) noexcept {
    if (!is_canon_ptr(comp)) return false;
    __try {
        const std::uintptr_t inst = *reinterpret_cast<const std::uintptr_t*>(comp + 0x250u);
        if (!is_canon_ptr(inst)) return false;
        if (*reinterpret_cast<const uint32_t*>(inst) == 0xFEFEFEFEu) return false;
        if (*reinterpret_cast<const std::uintptr_t*>(inst + 0x28u) != comp) return false;
        volatile char* flags = reinterpret_cast<volatile char*>(inst + 0x20u);
        _InterlockedOr8(flags, static_cast<char>(mask & 0x03u));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_scene_inheritance(std::uintptr_t scene_obj, const detail::SceneObjectLayoutPod& layout,
                                  uint8_t& pos, uint8_t& rot, uint8_t& scale) noexcept {
    pos = 1;
    rot = 1;
    scale = 1;
    if (!is_canon_ptr(scene_obj) || !layout.has_inherit) return false;
    __try {
        pos = *reinterpret_cast<const uint8_t*>(scene_obj + layout.off_inherit_pos);
        rot = *reinterpret_cast<const uint8_t*>(scene_obj + layout.off_inherit_rot);
        scale = *reinterpret_cast<const uint8_t*>(scene_obj + layout.off_inherit_scale);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_write_scene_inheritance(std::uintptr_t scene_obj, const detail::SceneObjectLayoutPod& layout,
                                   uint8_t pos, uint8_t rot, uint8_t scale) noexcept {
    if (!is_canon_ptr(scene_obj) || !layout.has_inherit) return false;
    __try {
        *reinterpret_cast<uint8_t*>(scene_obj + layout.off_inherit_pos) = pos ? 1u : 0u;
        *reinterpret_cast<uint8_t*>(scene_obj + layout.off_inherit_rot) = rot ? 1u : 0u;
        *reinterpret_cast<uint8_t*>(scene_obj + layout.off_inherit_scale) = scale ? 1u : 0u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_verify_and_apply_instance_ctrl(std::uintptr_t instance, std::uintptr_t expected_comp,
                                        uint64_t expected_gen, int8_t looping_override) noexcept {
    if (!is_canon_ptr(instance) || !is_canon_ptr(expected_comp)) return false;
    __try {
        if (*reinterpret_cast<const uint32_t*>(instance) == 0xFEFEFEFEu) return false;
        if (*reinterpret_cast<const std::uintptr_t*>(instance + 0x28u) != expected_comp) return false;
        if (*reinterpret_cast<const uint64_t*>(expected_comp + 0x268u) != expected_gen) return false;
        if (*reinterpret_cast<const std::uintptr_t*>(expected_comp + 0x250u) != instance) return false;
        if (looping_override >= 0) {
            volatile char* flags = reinterpret_cast<volatile char*>(instance + 0x20u);
            if (looping_override != 0) {
                _InterlockedOr8(flags, static_cast<char>(0x08u));
            } else {
                _InterlockedAnd8(flags, static_cast<char>(~0x08u));
            }
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct GuardedTransform44 {
    alignas(16) detail::Transform44Pod value{};
    uint32_t canary = 0x9B327E51u;
    uint32_t pad[3]{};
};

bool seh_call_get_world_xf(std::uintptr_t fn_addr, std::uintptr_t scene_obj,
                           detail::Transform44Pod& out) noexcept {
    if (!fn_addr || !is_canon_ptr(scene_obj)) return false;
    GuardedTransform44 buf{};
    __try {
        using Fn = detail::Transform44Pod* (__fastcall*)(void*, detail::Transform44Pod*);
        detail::Transform44Pod* ret = reinterpret_cast<Fn>(fn_addr)(
            reinterpret_cast<void*>(scene_obj), &buf.value);
        if (ret != &buf.value || buf.canary != 0x9B327E51u || !detail::valid_transform44(buf.value))
            return false;
        out = buf.value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_get_parent_world_xf(std::uintptr_t fn_addr, std::uintptr_t scene_obj,
                                  detail::Transform44Pod& out) noexcept {
    if (!fn_addr || !is_canon_ptr(scene_obj)) return false;
    GuardedTransform44 buf{};
    __try {
        using Fn = detail::Transform44Pod* (__fastcall*)(void*, detail::Transform44Pod*);
        detail::Transform44Pod* ret = reinterpret_cast<Fn>(fn_addr)(
            reinterpret_cast<void*>(scene_obj), &buf.value);
        if (ret != &buf.value || buf.canary != 0x9B327E51u || !detail::valid_transform44(buf.value))
            return false;
        out = buf.value;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_call_get_socket_world_xf(std::uintptr_t fn_addr, std::uintptr_t scene_obj, uint32_t bone_id,
                                  detail::Transform44Pod& out, bool& out_matched) noexcept {
    out_matched = false;
    if (!fn_addr || !is_canon_ptr(scene_obj)) return false;
    GuardedTransform44 buf{};
    __try {
        using Fn = bool(__fastcall*)(void*, detail::Transform44Pod*, const uint32_t*);
        const uint32_t bid = bone_id;
        const bool matched = reinterpret_cast<Fn>(fn_addr)(
            reinterpret_cast<void*>(scene_obj), &buf.value, &bid);
        if (buf.canary != 0x9B327E51u || !detail::valid_transform44(buf.value))
            return false;
        out = buf.value;
        out_matched = matched;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_matched = false;
        return false;
    }
}

std::uintptr_t resolve_scene_obj_no_seh(std::uintptr_t weak_ref) noexcept {
    if (!is_canon_ptr(weak_ref)) return 0;
    const std::uintptr_t ctrl = *reinterpret_cast<const std::uintptr_t*>(weak_ref + 8u);
    if (!is_canon_ptr(ctrl) || ctrl < 0x28u) return 0;
    if (*reinterpret_cast<const uint8_t*>(ctrl + 0x15u) != 0) return 0;
    return ctrl - 0x28u;
}

struct SceneNodePair {
    std::uintptr_t scene_obj = 0;
    std::uintptr_t weak_ref = 0;
};

struct MeshSetPartNode {
    uint32_t key = 0;
    std::uintptr_t scene_obj = 0;
    std::uintptr_t weak_ref = 0;
    uint32_t requested_socket = 0;
    uint32_t bag_socket = 0;
    uint8_t primary = 0;
    uint16_t name_len = 0;
    char name[128]{};
};

std::uintptr_t resolve_mesh_set_no_seh(std::uintptr_t wrapper) noexcept {
    if (!is_canon_ptr(wrapper)) return 0;
    const std::uintptr_t comp_weak = *reinterpret_cast<const std::uintptr_t*>(wrapper);
    if (!is_canon_ptr(comp_weak)) return 0;
    const std::uintptr_t comp_ref = *reinterpret_cast<const std::uintptr_t*>(comp_weak + 0x08u);
    if (!is_canon_ptr(comp_ref) || comp_ref < 0x28u) return 0;
    if (*reinterpret_cast<const uint8_t*>(comp_ref + 0x15u) != 0u) return 0;
    const std::uintptr_t comp = comp_ref - 0x28u;
    constexpr std::uintptr_t kAssemblyOffsets[] = {0xD8u, 0xA0u};
    for (const std::uintptr_t off : kAssemblyOffsets) {
        const std::uintptr_t cand = *reinterpret_cast<const std::uintptr_t*>(comp + off);
        if (!is_canon_ptr(cand)) continue;
        if (*reinterpret_cast<const std::uintptr_t*>(cand + 0x50u) == comp_weak) {
            return cand;
        }
    }
    return 0;
}

bool seh_collect_mesh_set_parts(std::uintptr_t wrapper, MeshSetPartNode* out_parts,
                                uint32_t cap, uint32_t& out_count) noexcept {
    out_count = 0;
    if (!is_canon_ptr(wrapper) || !out_parts || cap == 0u) return false;
    __try {
        const std::uintptr_t mesh_set = resolve_mesh_set_no_seh(wrapper);
        if (!is_canon_ptr(mesh_set)) return false;
        const std::uintptr_t arr = *reinterpret_cast<const std::uintptr_t*>(mesh_set + 0x58u);
        const uint32_t cnt = *reinterpret_cast<const uint32_t*>(mesh_set + 0x60u);
        if (!is_canon_ptr(arr) || cnt == 0u || cnt > 4096u) return false;
        for (uint32_t i = 0; i < cnt && out_count < cap; ++i) {
            const std::uintptr_t entry = arr + static_cast<std::uintptr_t>(i) * 16u;
            const uint32_t key = *reinterpret_cast<const uint32_t*>(entry);
            const std::uintptr_t node = *reinterpret_cast<const std::uintptr_t*>(entry + 8u);
            if (!is_canon_ptr(node)) continue;
            if (*reinterpret_cast<const uint8_t*>(node + 0x15u) != 0u) continue;
            if (*reinterpret_cast<const uint8_t*>(node + 0x93u) != 0u) continue;
            const std::uintptr_t weak_ref = *reinterpret_cast<const std::uintptr_t*>(node + 0x38u);
            const std::uintptr_t scene_obj = resolve_scene_obj_no_seh(weak_ref);
            if (!scene_obj) continue;

            MeshSetPartNode item{};
            item.key = key;
            item.scene_obj = scene_obj;
            item.weak_ref = weak_ref;
            item.requested_socket = *reinterpret_cast<const uint32_t*>(node + 0x4Cu);
            item.bag_socket = *reinterpret_cast<const uint32_t*>(node + 0x54u);
            item.primary = *reinterpret_cast<const uint8_t*>(node + 0x88u);

            const std::uintptr_t name_wrap = *reinterpret_cast<const std::uintptr_t*>(node + 0x40u);
            if (is_canon_ptr(name_wrap)) {
                const char* raw_str = *reinterpret_cast<const char* const*>(name_wrap);
                const uint32_t raw_len = *reinterpret_cast<const uint32_t*>(name_wrap + 0x08u);
                if (is_canon_ptr(reinterpret_cast<std::uintptr_t>(raw_str)) && raw_len >= 1u && raw_len < sizeof(item.name)) {
                    bool ok = true;
                    for (uint32_t k = 0; k < raw_len; ++k) {
                        const uint8_t ch = static_cast<uint8_t>(raw_str[k]);
                        if (ch < 0x21u || ch > 0x7Eu || ch == '/') { ok = false; break; }
                    }
                    if (ok && raw_str[raw_len] == '\0') {
                        std::memcpy(item.name, raw_str, raw_len);
                        item.name[raw_len] = '\0';
                        item.name_len = static_cast<uint16_t>(raw_len);
                    }
                }
            }
            out_parts[out_count++] = item;
        }
        return out_count > 0u;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

bool collect_node_sockets_no_seh(std::uintptr_t scene_obj, uint32_t* out_ids,
                                 uint32_t cap, uint32_t& out_count) noexcept {
    const std::uintptr_t registry = *reinterpret_cast<const std::uintptr_t*>(scene_obj + 0x110u);
    if (!is_canon_ptr(registry)) return false;
    const std::uintptr_t providers = *reinterpret_cast<const std::uintptr_t*>(registry + 0x20u);
    const uint32_t pcount = *reinterpret_cast<const uint32_t*>(registry + 0x28u);
    if (!is_canon_ptr(providers) || pcount == 0u) return false;
    const uint32_t max_p = (pcount < 64u) ? pcount : 64u;
    for (uint32_t i = 0; i < max_p; ++i) {
        const std::uintptr_t prov = *reinterpret_cast<const std::uintptr_t*>(
            providers + static_cast<std::uintptr_t>(i) * 8u);
        if (!is_canon_ptr(prov)) continue;
        const std::uintptr_t rows = *reinterpret_cast<const std::uintptr_t*>(prov);
        const uint32_t rcount = *reinterpret_cast<const uint32_t*>(prov + 8u);
        if (!is_canon_ptr(rows) || rcount == 0u) continue;
        const uint32_t max_r = (rcount < 2048u) ? rcount : 2048u;
        for (uint32_t r = 0; r < max_r; ++r) {
            const std::uintptr_t row = rows + static_cast<std::uintptr_t>(r) * 16u;
            const std::uintptr_t desc = *reinterpret_cast<const std::uintptr_t*>(row + 8u);
            if (!is_canon_ptr(desc)) continue;
            const uint32_t name_id = *reinterpret_cast<const uint32_t*>(desc + 0x28u);
            if (name_id > 0u && name_id < 0x2FFFFu && out_count < cap) {
                out_ids[out_count++] = name_id;
            }
        }
    }
    return true;
}

bool seh_collect_node_sockets(std::uintptr_t scene_obj, uint32_t* out_ids,
                              uint32_t cap, uint32_t& out_count) noexcept {
    out_count = 0;
    if (!is_canon_ptr(scene_obj) || !out_ids || cap == 0u) return false;
    __try {
        return collect_node_sockets_no_seh(scene_obj, out_ids, cap, out_count);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_count = 0;
        return false;
    }
}

bool node_has_socket_no_seh(std::uintptr_t scene_obj, uint32_t bone_id) noexcept {
    const std::uintptr_t registry = *reinterpret_cast<const std::uintptr_t*>(scene_obj + 0x110u);
    if (!is_canon_ptr(registry)) return false;
    const std::uintptr_t providers = *reinterpret_cast<const std::uintptr_t*>(registry + 0x20u);
    const uint32_t pcount = *reinterpret_cast<const uint32_t*>(registry + 0x28u);
    if (!is_canon_ptr(providers) || pcount == 0u) return false;
    const uint32_t max_p = (pcount < 64u) ? pcount : 64u;
    for (uint32_t i = 0; i < max_p; ++i) {
        const std::uintptr_t prov = *reinterpret_cast<const std::uintptr_t*>(
            providers + static_cast<std::uintptr_t>(i) * 8u);
        if (!is_canon_ptr(prov)) continue;
        const std::uintptr_t rows = *reinterpret_cast<const std::uintptr_t*>(prov);
        const uint32_t rcount = *reinterpret_cast<const uint32_t*>(prov + 8u);
        if (!is_canon_ptr(rows) || rcount == 0u) continue;
        const uint32_t max_r = (rcount < 2048u) ? rcount : 2048u;
        for (uint32_t r = 0; r < max_r; ++r) {
            const std::uintptr_t row = rows + static_cast<std::uintptr_t>(r) * 16u;
            const std::uintptr_t desc = *reinterpret_cast<const std::uintptr_t*>(row + 8u);
            if (!is_canon_ptr(desc)) continue;
            const uint32_t name_id = *reinterpret_cast<const uint32_t*>(desc + 0x28u);
            if (name_id == bone_id) return true;
        }
    }
    return false;
}

bool seh_collect_hierarchy_socket_ids(std::uintptr_t scene_root, const detail::SceneObjectLayoutPod& layout,
                                      uint32_t* out_ids, uint32_t cap, uint32_t& out_count,
                                      const MeshSetPartNode* extra_roots = nullptr,
                                      uint32_t extra_count = 0) noexcept {
    out_count = 0;
    if (!out_ids || cap == 0u || !is_canon_ptr(scene_root)) return false;
    __try {
        std::uintptr_t queue[kMaxHierarchyNodes]{};
        std::uintptr_t visited[kMaxHierarchyNodes]{};
        uint32_t q_head = 0, q_tail = 0, v_count = 0;
        queue[q_tail++] = scene_root;
        visited[v_count++] = scene_root;
        if (extra_roots && extra_count > 0u) {
            for (uint32_t i = 0; i < extra_count; ++i) {
                const std::uintptr_t sobj = extra_roots[i].scene_obj;
                if (!is_canon_ptr(sobj)) continue;
                bool seen = false;
                for (uint32_t v = 0; v < v_count; ++v) {
                    if (visited[v] == sobj) { seen = true; break; }
                }
                if (seen) continue;
                if (v_count >= kMaxHierarchyNodes || q_tail >= kMaxHierarchyNodes) break;
                visited[v_count++] = sobj;
                queue[q_tail++] = sobj;
            }
        }
        bool any_registry = false;
        while (q_head < q_tail) {
            const std::uintptr_t node = queue[q_head++];
            if (collect_node_sockets_no_seh(node, out_ids, cap, out_count)) {
                any_registry = true;
            }
            if (!layout.has_children) continue;
            const std::uintptr_t children = *reinterpret_cast<const std::uintptr_t*>(node + layout.off_children_ptr);
            const uint32_t child_count = *reinterpret_cast<const uint32_t*>(node + layout.off_children_cnt);
            if (!is_canon_ptr(children) || child_count == 0u || child_count > 4096u) continue;
            const uint32_t max_c = (child_count < kMaxHierarchyNodes) ? child_count : kMaxHierarchyNodes;
            for (uint32_t c = 0; c < max_c; ++c) {
                const std::uintptr_t child_weak = *reinterpret_cast<const std::uintptr_t*>(
                    children + static_cast<std::uintptr_t>(c) * 8u);
                const std::uintptr_t child_obj = resolve_scene_obj_no_seh(child_weak);
                if (!child_obj) continue;
                const std::uintptr_t parent_weak = *reinterpret_cast<const std::uintptr_t*>(child_obj + 0x80u);
                if (resolve_scene_obj_no_seh(parent_weak) != node) continue;
                bool seen = false;
                for (uint32_t v = 0; v < v_count; ++v) {
                    if (visited[v] == child_obj) { seen = true; break; }
                }
                if (seen) continue;
                if (v_count >= kMaxHierarchyNodes || q_tail >= kMaxHierarchyNodes) break;
                visited[v_count++] = child_obj;
                queue[q_tail++] = child_obj;
            }
        }
        return any_registry;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_find_scene_node_for_socket(std::uintptr_t root_scene_obj, std::uintptr_t root_weak_ref,
                                    const detail::SceneObjectLayoutPod& layout, uint32_t bone_id,
                                    std::uintptr_t& out_scene_obj, std::uintptr_t& out_weak_ref,
                                    const MeshSetPartNode* extra_roots = nullptr,
                                    uint32_t extra_count = 0) noexcept {
    out_scene_obj = root_scene_obj;
    out_weak_ref = root_weak_ref;
    if (!is_canon_ptr(root_scene_obj) || !is_canon_ptr(root_weak_ref) || bone_id == 0u || bone_id >= 0x2FFFFu)
        return false;
    __try {
        SceneNodePair queue[kMaxHierarchyNodes]{};
        std::uintptr_t visited[kMaxHierarchyNodes]{};
        uint32_t q_head = 0, q_tail = 0, v_count = 0;
        queue[q_tail++] = SceneNodePair{root_scene_obj, root_weak_ref};
        visited[v_count++] = root_scene_obj;
        if (extra_roots && extra_count > 0u) {
            for (uint32_t i = 0; i < extra_count; ++i) {
                const std::uintptr_t sobj = extra_roots[i].scene_obj;
                const std::uintptr_t wref = extra_roots[i].weak_ref;
                if (!is_canon_ptr(sobj) || !is_canon_ptr(wref)) continue;
                bool seen = false;
                for (uint32_t v = 0; v < v_count; ++v) {
                    if (visited[v] == sobj) { seen = true; break; }
                }
                if (seen) continue;
                if (v_count >= kMaxHierarchyNodes || q_tail >= kMaxHierarchyNodes) break;
                visited[v_count++] = sobj;
                queue[q_tail++] = SceneNodePair{sobj, wref};
            }
        }
        while (q_head < q_tail) {
            const SceneNodePair node = queue[q_head++];
            if (node_has_socket_no_seh(node.scene_obj, bone_id)) {
                out_scene_obj = node.scene_obj;
                out_weak_ref = node.weak_ref;
                return true;
            }
            if (!layout.has_children) continue;
            const std::uintptr_t children = *reinterpret_cast<const std::uintptr_t*>(node.scene_obj + layout.off_children_ptr);
            const uint32_t child_count = *reinterpret_cast<const uint32_t*>(node.scene_obj + layout.off_children_cnt);
            if (!is_canon_ptr(children) || child_count == 0u || child_count > 4096u) continue;
            const uint32_t max_c = (child_count < kMaxHierarchyNodes) ? child_count : kMaxHierarchyNodes;
            for (uint32_t c = 0; c < max_c; ++c) {
                const std::uintptr_t child_weak = *reinterpret_cast<const std::uintptr_t*>(
                    children + static_cast<std::uintptr_t>(c) * 8u);
                const std::uintptr_t child_obj = resolve_scene_obj_no_seh(child_weak);
                if (!child_obj) continue;
                const std::uintptr_t parent_weak = *reinterpret_cast<const std::uintptr_t*>(child_obj + 0x80u);
                if (resolve_scene_obj_no_seh(parent_weak) != node.scene_obj) continue;
                bool seen = false;
                for (uint32_t v = 0; v < v_count; ++v) {
                    if (visited[v] == child_obj) { seen = true; break; }
                }
                if (seen) continue;
                if (v_count >= kMaxHierarchyNodes || q_tail >= kMaxHierarchyNodes) break;
                visited[v_count++] = child_obj;
                queue[q_tail++] = SceneNodePair{child_obj, child_weak};
            }
        }
        out_scene_obj = root_scene_obj;
        out_weak_ref = root_weak_ref;
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_scene_obj = root_scene_obj;
        out_weak_ref = root_weak_ref;
        return false;
    }
}

bool seh_call_scene_destroy_vslot(void* inner, void* scene_obj, float fade_sec) noexcept {
    if (!inner || !scene_obj) return false;
    __try {
        const std::uintptr_t vt = *reinterpret_cast<const std::uintptr_t*>(inner);
        if (!is_canon_ptr(vt)) return false;
        const std::uintptr_t fn_addr = *reinterpret_cast<const std::uintptr_t*>(vt + 0xA0u);
        if (!is_canon_ptr(fn_addr)) return false;
        using DestroyFn = void (*)(void*, void*, uint8_t, uint8_t, uint8_t, float);
        reinterpret_cast<DestroyFn>(fn_addr)(inner, scene_obj, 1, 1, 0, fade_sec);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_retain_weak_ref(std::uintptr_t ref_ptr) noexcept {
    if (!is_canon_ptr(ref_ptr)) return false;
    __try {
        const std::uintptr_t block = *reinterpret_cast<const std::uintptr_t*>(ref_ptr + 8u);
        if (!is_canon_ptr(block)) return false;
        if (*reinterpret_cast<const uint8_t*>(block + 0x15u) != 0) return false;
        const uint8_t atomic_flag = *reinterpret_cast<const uint8_t*>(ref_ptr + 4u);
        if (atomic_flag != 0) {
            InterlockedIncrement(reinterpret_cast<volatile LONG*>(ref_ptr));
        } else {
            ++(*reinterpret_cast<int32_t*>(ref_ptr));
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---------------------------------------------------------------------------
// Non-SEH helpers & Runtime State
// ---------------------------------------------------------------------------

std::uintptr_t resolve_scene_object_from_ref(void* ref0) noexcept {
    if (!ref0) return 0;
    const std::uintptr_t ref = reinterpret_cast<std::uintptr_t>(ref0);
    if (!is_canon_ptr(ref)) return 0;
    std::uintptr_t ctrl = 0;
    uint8_t dead = 1;
    if (!seh_copy_pod(&ctrl, reinterpret_cast<const void*>(ref + 8u), sizeof ctrl) ||
        !is_canon_ptr(ctrl) || ctrl < 0x28u)
        return 0;
    if (!seh_copy_pod(&dead, reinterpret_cast<const void*>(ctrl + 0x15u), sizeof dead) || dead != 0)
        return 0;
    return ctrl - 0x28u;
}

bool seh_read_scene_parent_attached(std::uintptr_t scene_obj) noexcept {
    if (!is_canon_ptr(scene_obj)) return false;
    std::uintptr_t pweak = 0;
    if (!seh_copy_pod(&pweak, reinterpret_cast<const void*>(scene_obj + 0x80u), sizeof pweak) || !pweak)
        return false;
    return resolve_scene_object_from_ref(reinterpret_cast<void*>(pweak)) != 0;
}

void __fastcall effect_instance_update_detour(std::uintptr_t inst, float dt, std::uintptr_t pos,
                                              std::uintptr_t ctx_a, std::uintptr_t ctx_b) {
    const auto orig = g_update_hook ? g_update_hook->original() : nullptr;
    if (!orig) return;
    float effective_dt = dt;
    uint64_t mask = g_ctrl_active_mask.load(std::memory_order_acquire);
    while (mask != 0u) {
        unsigned long bit = 0;
        if (!_BitScanForward64(&bit, mask)) break;
        mask &= (mask - 1u);
        auto& slot = g_ctrl_slots[bit];
        const uint64_t seq1 = slot.seq.load(std::memory_order_acquire);
        if ((seq1 & 1u) != 0u) continue;
        if (!slot.active.load(std::memory_order_acquire)) continue;
        if (slot.instance.load(std::memory_order_acquire) != inst) continue;
        const std::uintptr_t comp = slot.comp.load(std::memory_order_acquire);
        const uint64_t gen = slot.comp_gen.load(std::memory_order_acquire);
        const int8_t looping_ov = slot.looping_override.load(std::memory_order_acquire);
        const bool paused = slot.paused.load(std::memory_order_acquire);
        const float speed = slot.speed.load(std::memory_order_acquire);
        if (slot.seq.load(std::memory_order_acquire) != seq1) continue;
        if (seh_verify_and_apply_instance_ctrl(inst, comp, gen, looping_ov)) {
            effective_dt = paused ? 0.0f : (dt * speed);
            break;
        }
    }
    orig(inst, effective_dt, pos, ctx_a, ctx_b);
}

struct ActiveEffectEntry {
    uint64_t id = 0;
    EffectHandle24 handle{};
    std::string path;
    std::uintptr_t attach_actor = 0;
    std::string bone;
    std::uintptr_t attach_part_scene = 0;
    bool watch_alias_part = false;
    std::uintptr_t target_actor = 0;
    std::string target_bone;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float scale_x = 1.0f, scale_y = 1.0f, scale_z = 1.0f;
    bool has_duration = false;
    float duration_sec = 0.0f;
    float remaining_sec = 0.0f;
    bool pending = false;
    bool stop_requested = false;
    bool restart_requested = false;
    float stop_fade = 0.0f;
    VfxTransformParams pending_xf{};
    bool has_pending_xf = false;
    bool reapply_on_prepared = false;
    bool reapply_on_attached = false;
    bool rebind_ctrl_on_prepared = false;
    bool has_rot_or_scale = false;
    bool pure_gpu = false;
    bool spawn_had_gpu_incompatible_override = false;
    uint32_t ctrl_slot = UINT32_MAX;
    float speed = 1.0f;
    bool paused = false;
    int8_t looping_override = -1;
    bool cached_world_valid = false;
    float world_x = 0.0f, world_y = 0.0f, world_z = 0.0f;
    float world_qx = 0.0f, world_qy = 0.0f, world_qz = 0.0f, world_qw = 1.0f;
    bool cached_parent_valid = false;
    float parent_x = 0.0f, parent_y = 0.0f, parent_z = 0.0f;
    float parent_qx = 0.0f, parent_qy = 0.0f, parent_qz = 0.0f, parent_qw = 1.0f;
    float parent_sx = 1.0f, parent_sy = 1.0f, parent_sz = 1.0f;
};

struct RuntimeState {
    std::mutex mutex;
    bool resolved = false;
    std::uintptr_t addr_spawn = 0;
    std::uintptr_t addr_init_param = 0;
    std::uintptr_t addr_assign_path = 0;
    std::uintptr_t addr_destroy_desc = 0;
    std::uintptr_t addr_construct_desc = 0;
    std::uintptr_t addr_set_local_xf = 0;
    std::uintptr_t addr_get_world_xf = 0;
    std::uintptr_t addr_get_parent_world_xf = 0;
    std::uintptr_t addr_get_socket_world_xf = 0;
    std::uintptr_t addr_apply_overrides = 0;
    std::uintptr_t addr_enable = 0;
    std::uintptr_t addr_intern_str = 0;
    std::uintptr_t addr_indexed_str_table = 0;
    std::uintptr_t addr_string_mgr_global = 0;
    std::uintptr_t addr_string_get_by_row = 0;
    std::uintptr_t addr_world_global = 0;
    std::uintptr_t off_world_actor_mgr = 0;
    std::uintptr_t off_mgr_controlled = 0;
    std::uintptr_t vt_client_user = 0;
    std::uintptr_t off_user_controlled = 0;
    std::uintptr_t off_actor_components = 0;
    detail::EffectSpawnDescLayoutPod desc_layout{};
    detail::SceneObjectLayoutPod scene_layout{};
    detail::StringTableLayoutPod str_table_layout{};

    bool hook_attempted = false;
    cdal::hooks::MidHook* forward_hook = nullptr;
    std::atomic<std::uintptr_t> last_scene{0};
    std::atomic<DWORD> frame_tid{0};

    uint64_t next_id = 1;
    std::vector<ActiveEffectEntry> active;
    std::vector<std::pair<uint64_t, VfxSpawnParams>> pending_spawns;
    bool catalog_cached = false;
    uint64_t last_catalog_scan_ms = 0;
    std::vector<VfxCatalogEntry> catalog;
    std::string last_spawn_error;
    uint32_t failed_spawns = 0;
    std::vector<std::string> pending_errors;
};

RuntimeState g_vfx;

void forward_to_inner_mid(cdal_context& ctx) {
    if (is_canon_ptr(static_cast<std::uintptr_t>(ctx.rcx))) {
        g_vfx.last_scene.store(static_cast<std::uintptr_t>(ctx.rcx), std::memory_order_release);
    }
}

void resolve_addrs_locked() {
    if (g_vfx.resolved) return;
    g_vfx.resolved = true;
    auto check_addr = [](uint32_t id, std::uintptr_t& out) {
        if (cdal_build_supports(id, 0)) out = cdal_address(id);
    };
    auto check_off = [](uint32_t id, std::uintptr_t& out) {
        uint64_t v = 0;
        if (cdal_build_supports(id, 0) && cdal_value(id, &v) == CDAL_OK && v <= 0x10000ULL)
            out = static_cast<std::uintptr_t>(v);
    };
    check_addr(cdal::ids::Unclassified::WhiteCrowCompanionFunctionA, g_vfx.addr_spawn);
    check_addr(cdal::ids::Unclassified::ReflectObjectDerivedDefaultConstructorA, g_vfx.addr_init_param);
    check_addr(cdal::ids::pa::StringVectorReflectPropertyBind::Slot65_Callee, g_vfx.addr_assign_path);
    check_addr(cdal::ids::Unclassified::SpouseOverhaulSiteC, g_vfx.addr_destroy_desc);
    check_addr(cdal::ids::Unclassified::EffectDisplayParamsConstruct, g_vfx.addr_construct_desc);
    check_addr(cdal::ids::Unclassified::SceneObject_SetLocalTransform_NativeBody, g_vfx.addr_set_local_xf);
    check_addr(cdal::ids::EffectParameterMap::ApplyOverrides, g_vfx.addr_apply_overrides);
    check_addr(cdal::ids::Unclassified::SetActiveByteWithParentGate, g_vfx.addr_enable);
    check_addr(cdal::ids::pa::IndexedStringA::Intern, g_vfx.addr_intern_str);
    check_addr(cdal::ids::pa::IndexedStringA::sTable, g_vfx.addr_indexed_str_table);
    check_addr(cdal::ids::StringInfoManager::sInstance, g_vfx.addr_string_mgr_global);
    check_addr(cdal::ids::StringInfo::GetByRow, g_vfx.addr_string_get_by_row);
    check_addr(cdal::ids::WorldSystem::sInstance, g_vfx.addr_world_global);
    check_off(cdal::ids::WorldSystem::ActorManager, g_vfx.off_world_actor_mgr);
    check_off(cdal::ids::ClientActorManager::ControlledActor, g_vfx.off_mgr_controlled);
    check_addr(cdal::ids::pa::ClientUserActor::vftable, g_vfx.vt_client_user);
    check_off(cdal::ids::ClientUserActor::ControlledActorOffset, g_vfx.off_user_controlled);
    check_off(cdal::ids::Actor::Components, g_vfx.off_actor_components);

    (void)resolve_effect_spawn_desc_layout(
        g_vfx.addr_destroy_desc, g_vfx.addr_construct_desc, g_vfx.desc_layout);

    if (g_vfx.addr_set_local_xf != 0) {
        std::string why;
        const auto bytes = cdal::hooks::read_original(g_vfx.addr_set_local_xf, 0x100, nullptr, &why);
        std::uintptr_t helper_addr = 0;
        if (!bytes.empty() &&
            detail::parse_scene_local_xf_body(bytes.data(), bytes.size(), g_vfx.addr_set_local_xf,
                                              g_vfx.scene_layout, helper_addr) &&
            helper_addr != 0) {
            const auto hbytes = cdal::hooks::read_original(helper_addr, 0xC0, nullptr, &why);
            std::uintptr_t parent_xf_addr = 0;
            if (!hbytes.empty() &&
                detail::parse_scene_inherit_helper(hbytes.data(), hbytes.size(), g_vfx.scene_layout,
                                                   helper_addr, &parent_xf_addr)) {
                g_vfx.addr_get_world_xf = helper_addr;
                if (parent_xf_addr != 0) {
                    std::uintptr_t parent_body = parent_xf_addr;
                    for (int hop = 0; hop < 2; ++hop) {
                        const auto jbytes = cdal::hooks::read_original(parent_body, 0x10, nullptr, &why);
                        std::uintptr_t next = 0;
                        if (jbytes.empty() || !detail::follow_jmp_rel32(jbytes.data(), jbytes.size(), parent_body, next))
                            break;
                        parent_body = next;
                    }
                    g_vfx.addr_get_parent_world_xf = parent_body;
                    const auto pbytes = cdal::hooks::read_original(parent_body, 0x1C0, nullptr, &why);
                    std::uintptr_t socket_xf_addr = 0;
                    if (!pbytes.empty() &&
                        detail::parse_scene_parent_world_body(pbytes.data(), pbytes.size(),
                                                              parent_body, socket_xf_addr) &&
                        socket_xf_addr != 0) {
                        const auto sbytes = cdal::hooks::read_original(socket_xf_addr, 0xA0, nullptr, &why);
                        if (!sbytes.empty() &&
                            detail::validate_scene_socket_world_body(sbytes.data(), sbytes.size(),
                                                                     socket_xf_addr, g_vfx.addr_get_world_xf)) {
                            g_vfx.addr_get_socket_world_xf = socket_xf_addr;
                        }
                    }
                }
            }
        }
    }

    if (g_vfx.addr_string_get_by_row != 0) {
        std::string why;
        std::uintptr_t cur = g_vfx.addr_string_get_by_row;
        std::uintptr_t body_addr = 0;
        for (int hop = 0; hop < 2 && cur != 0; ++hop) {
            const auto wbytes = cdal::hooks::read_original(cur, 0x40, nullptr, &why);
            if (wbytes.empty()) break;
            std::uintptr_t next = 0;
            bool is_jmp = false;
            if (!detail::parse_string_get_by_row_wrapper(wbytes.data(), wbytes.size(), cur, next, is_jmp)) {
                break;
            }
            if (!is_jmp) {
                body_addr = next;
                break;
            }
            cur = next;
            body_addr = next;
        }
        if (body_addr != 0) {
            const auto bbytes = cdal::hooks::read_original(body_addr, 0x160, nullptr, &why);
            if (!bbytes.empty()) {
                (void)detail::parse_string_table_body(bbytes.data(), bbytes.size(), g_vfx.str_table_layout);
            }
        }
    }
    std::uintptr_t off_entry_name = 0;
    check_off(cdal::ids::DefinitionEntry::InternalName, off_entry_name);
    if (!g_vfx.str_table_layout.valid) {
        std::uintptr_t off_cap = 0, off_dir = 0, off_er = 0;
        check_off(cdal::ids::DefinitionTable::Capacity, off_cap);
        check_off(cdal::ids::DefinitionTable::RowEntries, off_dir);
        check_off(cdal::ids::DefinitionEntry::Row, off_er);
        if (off_cap != 0 && off_dir != 0 && off_er != 0 && off_dir != off_cap) {
            g_vfx.str_table_layout.off_count = off_cap;
            g_vfx.str_table_layout.off_entries = off_dir;
            g_vfx.str_table_layout.entry_stride = (off_er >= 0x18u || off_entry_name != 0u) ? 0x30u : 0x18u;
            g_vfx.str_table_layout.off_entry_row = off_er;
            g_vfx.str_table_layout.off_row_holder = 0x10u;
            g_vfx.str_table_layout.valid = true;
        }
    }
    if (g_vfx.str_table_layout.valid && off_entry_name != 0u && g_vfx.str_table_layout.entry_stride >= 0x30u) {
        g_vfx.str_table_layout.off_entry_name = off_entry_name;
        g_vfx.str_table_layout.has_entry_name = true;
    }
}

void ensure_hooks_installed_locked() {
    if (g_vfx.hook_attempted) return;
    g_vfx.hook_attempted = true;
    if (cdal_build_supports(cdal::ids::Unclassified::ForwardToInnerSlot16, 0)) {
        std::string ignored;
        auto hook = cdal::hooks::MidHook::create(
            cdal::ids::Unclassified::ForwardToInnerSlot16, forward_to_inner_mid, {"BSX.Lua.Vfx", 0}, &ignored);
        if (hook) g_vfx.forward_hook = new cdal::hooks::MidHook(std::move(hook));
    }
    if (cdal_build_supports(cdal::ids::Unclassified::EffectInstance_Update, 0)) {
        if (!g_update_hook) g_update_hook = new cdal::hooks::FunctionHook<EffectInstanceUpdateFn>;
        if (!*g_update_hook) {
            std::string ignored;
            (void)g_update_hook->install(
                cdal::ids::Unclassified::EffectInstance_Update,
                effect_instance_update_detour,
                {"BSX.Lua.Vfx", 0},
                &ignored);
        }
    }
}

void clear_all_ctrl_slots_locked() noexcept {
    g_ctrl_active_mask.store(0u, std::memory_order_release);
    for (auto& slot : g_ctrl_slots) {
        const uint64_t seq = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store(seq + 1u, std::memory_order_release);
        slot.active.store(false, std::memory_order_release);
        slot.instance.store(0u, std::memory_order_release);
        slot.comp.store(0u, std::memory_order_release);
        slot.comp_gen.store(0u, std::memory_order_release);
        slot.speed.store(1.0f, std::memory_order_release);
        slot.paused.store(false, std::memory_order_release);
        slot.looping_override.store(-1, std::memory_order_release);
        slot.seq.store(seq + 2u, std::memory_order_release);
    }
}

void release_ctrl_slot_locked(ActiveEffectEntry& e) noexcept {
    if (e.ctrl_slot >= kMaxActiveVfx) {
        e.ctrl_slot = UINT32_MAX;
        return;
    }
    const uint32_t idx = e.ctrl_slot;
    e.ctrl_slot = UINT32_MAX;
    g_ctrl_active_mask.fetch_and(~(1ULL << idx), std::memory_order_release);
    auto& slot = g_ctrl_slots[idx];
    const uint64_t seq = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store(seq + 1u, std::memory_order_release);
    slot.active.store(false, std::memory_order_release);
    slot.instance.store(0u, std::memory_order_release);
    slot.comp.store(0u, std::memory_order_release);
    slot.comp_gen.store(0u, std::memory_order_release);
    slot.speed.store(1.0f, std::memory_order_release);
    slot.paused.store(false, std::memory_order_release);
    slot.looping_override.store(-1, std::memory_order_release);
    slot.seq.store(seq + 2u, std::memory_order_release);
}

void bind_ctrl_slot_locked(ActiveEffectEntry& e, std::uintptr_t comp, const EffectMetadataPod& meta) noexcept {
    const bool need_ctrl = (e.speed != 1.0f || e.paused || e.looping_override >= 0);
    if (!need_ctrl || !meta.has_instance || !is_canon_ptr(meta.instance) || !is_canon_ptr(comp)) {
        if (!need_ctrl) release_ctrl_slot_locked(e);
        return;
    }
    uint32_t idx = e.ctrl_slot;
    if (idx >= kMaxActiveVfx) {
        const uint64_t mask = g_ctrl_active_mask.load(std::memory_order_acquire);
        for (uint32_t i = 0; i < kMaxActiveVfx; ++i) {
            if ((mask & (1ULL << i)) == 0u) {
                idx = i;
                break;
            }
        }
        if (idx >= kMaxActiveVfx) return;
        e.ctrl_slot = idx;
    }
    auto& slot = g_ctrl_slots[idx];
    if (slot.active.load(std::memory_order_acquire) &&
        (g_ctrl_active_mask.load(std::memory_order_acquire) & (1ULL << idx)) != 0u &&
        slot.comp.load(std::memory_order_relaxed) == comp &&
        slot.comp_gen.load(std::memory_order_relaxed) == meta.generation &&
        slot.instance.load(std::memory_order_relaxed) == meta.instance &&
        slot.speed.load(std::memory_order_relaxed) == e.speed &&
        slot.paused.load(std::memory_order_relaxed) == e.paused &&
        slot.looping_override.load(std::memory_order_relaxed) == e.looping_override) {
        return;
    }
    const uint64_t seq = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store(seq + 1u, std::memory_order_release);
    slot.active.store(false, std::memory_order_release);
    slot.comp.store(comp, std::memory_order_release);
    slot.comp_gen.store(meta.generation, std::memory_order_release);
    slot.instance.store(meta.instance, std::memory_order_release);
    slot.speed.store(e.speed, std::memory_order_release);
    slot.paused.store(e.paused, std::memory_order_release);
    slot.looping_override.store(e.looping_override, std::memory_order_release);
    slot.active.store(true, std::memory_order_release);
    slot.seq.store(seq + 2u, std::memory_order_release);
    g_ctrl_active_mask.fetch_or(1ULL << idx, std::memory_order_release);
}

bool spawn_core_ready_locked() noexcept {
    return g_vfx.addr_spawn && g_vfx.addr_init_param && g_vfx.addr_assign_path &&
           g_vfx.addr_destroy_desc && g_vfx.desc_layout.valid &&
           g_vfx.addr_world_global &&
           g_vfx.off_world_actor_mgr && g_vfx.off_mgr_controlled && g_vfx.off_actor_components;
}

void release_handle_refs(const EffectHandle24& h) noexcept {
    if (!h.ref0 && !h.ref2) return;
    if (!g_vfx.addr_init_param || !g_vfx.addr_destroy_desc || !g_vfx.desc_layout.valid) return;
    alignas(16) uint8_t desc[detail::kEffectSpawnDescBufSize]{};
    if (!seh_call_init_param(g_vfx.addr_init_param, desc + 0x88u)) return;
    *reinterpret_cast<void**>(desc + g_vfx.desc_layout.off_target_weak_ref) = h.ref0;
    *reinterpret_cast<void**>(desc + 0x80u) = h.ref2;
    (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
}

bool destroy_scene_effect(const EffectHandle24& h, float fade_sec) noexcept {
    const std::uintptr_t scene = g_vfx.last_scene.load(std::memory_order_acquire);
    if (!scene || !h.ref0) return false;
    const std::uintptr_t scene_obj = resolve_scene_object_from_ref(h.ref0);
    if (!scene_obj) return false;
    std::uintptr_t inner = 0;
    if (!seh_copy_pod(&inner, reinterpret_cast<const void*>(scene + 0x30u), sizeof inner) ||
        !is_canon_ptr(inner))
        return false;
    return seh_call_scene_destroy_vslot(
        reinterpret_cast<void*>(inner), reinterpret_cast<void*>(scene_obj), fade_sec);
}

bool has_non_unit_scale_or_rot(bool has_rot, float sx, float sy, float sz) noexcept {
    return has_rot ||
           std::fabs(sx - 1.0f) > 1e-4f ||
           std::fabs(sy - 1.0f) > 1e-4f ||
           std::fabs(sz - 1.0f) > 1e-4f;
}

bool resolve_actor_root_scene(std::uintptr_t actor, std::uintptr_t& out_scene_obj,
                              std::uintptr_t& out_weak_ref,
                              std::uintptr_t* out_wrapper = nullptr) noexcept {
    out_scene_obj = 0;
    out_weak_ref = 0;
    if (out_wrapper) *out_wrapper = 0;
    if (!is_canon_ptr(actor) || !g_vfx.off_actor_components) return false;
    std::uintptr_t t_comps = 0, model_comp = 0, wrapper = 0, weak_ref = 0;
    if (!seh_copy_pod(&t_comps, reinterpret_cast<const void*>(actor + g_vfx.off_actor_components), sizeof t_comps) ||
        !is_canon_ptr(t_comps) ||
        !seh_copy_pod(&model_comp, reinterpret_cast<const void*>(t_comps + 0x40u), sizeof model_comp) ||
        !is_canon_ptr(model_comp) ||
        !seh_copy_pod(&wrapper, reinterpret_cast<const void*>(model_comp + 0x130u), sizeof wrapper) ||
        !is_canon_ptr(wrapper) ||
        !seh_copy_pod(&weak_ref, reinterpret_cast<const void*>(wrapper + 0x08u), sizeof weak_ref) ||
        !is_canon_ptr(weak_ref)) {
        return false;
    }
    const std::uintptr_t scene_obj = resolve_scene_object_from_ref(reinterpret_cast<void*>(weak_ref));
    if (!scene_obj) return false;
    out_scene_obj = scene_obj;
    out_weak_ref = weak_ref;
    if (out_wrapper) *out_wrapper = wrapper;
    return true;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const unsigned char ca = static_cast<unsigned char>(a[i]);
        const unsigned char cb = static_cast<unsigned char>(b[i]);
        const char la = (ca >= 'A' && ca <= 'Z') ? static_cast<char>(ca + ('a' - 'A')) : static_cast<char>(ca);
        const char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<char>(cb + ('a' - 'A')) : static_cast<char>(cb);
        if (la != lb) return false;
    }
    return true;
}

bool resolve_alias_in_parts(const MeshSetPartNode* parts, uint32_t part_count,
                            detail::PartAliasKind target_kind,
                            std::uintptr_t& out_scene_obj, std::uintptr_t& out_weak_ref) noexcept {
    out_scene_obj = 0;
    out_weak_ref = 0;
    if (!parts || part_count == 0u || target_kind == detail::PartAliasKind::None) return false;
    int best_score = -1;
    std::string_view best_name;
    char req_buf[128]{}, bag_buf[128]{};
    for (uint32_t i = 0; i < part_count; ++i) {
        if (parts[i].name_len == 0u || !parts[i].scene_obj) continue;
        std::string_view req_sv, bag_sv;
        if (g_vfx.addr_indexed_str_table && parts[i].requested_socket != 0u) {
            uint16_t len = 0;
            if (seh_lookup_indexed_string_direct(g_vfx.addr_indexed_str_table, parts[i].requested_socket, req_buf, len) && len > 0u) {
                req_sv = std::string_view(req_buf, len);
            }
        }
        if (g_vfx.addr_indexed_str_table && parts[i].bag_socket != 0u) {
            uint16_t len = 0;
            if (seh_lookup_indexed_string_direct(g_vfx.addr_indexed_str_table, parts[i].bag_socket, bag_buf, len) && len > 0u) {
                bag_sv = std::string_view(bag_buf, len);
            }
        }
        const std::string_view part_sv(parts[i].name, parts[i].name_len);
        const auto m = detail::classify_weapon_part_alias(part_sv, req_sv, bag_sv);
        if (m.kind != target_kind || m.score <= 0) continue;
        int score = m.score;
        if (parts[i].primary != 0u) score += 20;
        if (parts[i].requested_socket != 0u || parts[i].bag_socket != 0u) score += 10;
        if (score > best_score || (score == best_score && part_sv < best_name)) {
            best_score = score;
            best_name = part_sv;
            out_scene_obj = parts[i].scene_obj;
            out_weak_ref = parts[i].weak_ref;
        }
    }
    return out_scene_obj != 0;
}

bool find_mesh_set_part_node(std::uintptr_t wrapper, std::string_view part_name,
                             std::uintptr_t& out_scene_obj, std::uintptr_t& out_weak_ref,
                             bool* out_is_alias = nullptr) noexcept {
    out_scene_obj = 0;
    out_weak_ref = 0;
    if (out_is_alias) *out_is_alias = false;
    if (!wrapper || part_name.empty()) return false;
    MeshSetPartNode parts[kMaxMeshSetParts]{};
    uint32_t part_count = 0;
    if (!seh_collect_mesh_set_parts(wrapper, parts, kMaxMeshSetParts, part_count)) {
        return false;
    }
    const auto alias_kind = detail::parse_part_alias_name(part_name);
    if (alias_kind != detail::PartAliasKind::None) {
        if (out_is_alias) *out_is_alias = true;
        return resolve_alias_in_parts(parts, part_count, alias_kind, out_scene_obj, out_weak_ref);
    }
    bool found = false;
    uint8_t best_primary = 0;
    for (uint32_t i = 0; i < part_count; ++i) {
        if (parts[i].name_len == 0u) continue;
        const std::string_view sv(parts[i].name, parts[i].name_len);
        if (ascii_iequals(sv, part_name)) {
            if (!found || (parts[i].primary != 0u && best_primary == 0u)) {
                found = true;
                best_primary = parts[i].primary;
                out_scene_obj = parts[i].scene_obj;
                out_weak_ref = parts[i].weak_ref;
                if (best_primary != 0u) return true;
            }
        }
    }
    return found;
}

void refresh_entry_world_poses_locked(ActiveEffectEntry& e, std::uintptr_t scene_obj, bool attached) noexcept {
    e.cached_world_valid = false;
    e.cached_parent_valid = false;
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    if (ftid == 0 || tid != ftid || !is_canon_ptr(scene_obj)) return;
    if (g_vfx.addr_get_world_xf != 0) {
        detail::Transform44Pod wxf{};
        if (seh_call_get_world_xf(g_vfx.addr_get_world_xf, scene_obj, wxf)) {
            detail::transform44_world_pos(wxf, e.world_x, e.world_y, e.world_z);
            e.world_qx = wxf.quat[0];
            e.world_qy = wxf.quat[1];
            e.world_qz = wxf.quat[2];
            e.world_qw = wxf.quat[3];
            detail::normalize_quat(e.world_qx, e.world_qy, e.world_qz, e.world_qw);
            e.cached_world_valid = true;
        }
    }
    if (attached && g_vfx.addr_get_parent_world_xf != 0) {
        detail::Transform44Pod pxf{};
        if (seh_call_get_parent_world_xf(g_vfx.addr_get_parent_world_xf, scene_obj, pxf)) {
            detail::transform44_world_pos(pxf, e.parent_x, e.parent_y, e.parent_z);
            e.parent_qx = pxf.quat[0];
            e.parent_qy = pxf.quat[1];
            e.parent_qz = pxf.quat[2];
            e.parent_qw = pxf.quat[3];
            detail::normalize_quat(e.parent_qx, e.parent_qy, e.parent_qz, e.parent_qw);
            e.parent_sx = pxf.scale[0];
            e.parent_sy = pxf.scale[1];
            e.parent_sz = pxf.scale[2];
            e.cached_parent_valid = true;
        }
    }
}

// The client character being played. The manager's controlled slot holds Kliff
// while Damian or Oongka is played, and he can be far away. Without the user
// actor, that slot is the answer.
std::uintptr_t player_actor() noexcept {
    constexpr std::uintptr_t kOffMgrUser = 0x58u;
    const auto read = [](std::uintptr_t at, std::uintptr_t& out) noexcept {
        return seh_copy_pod(&out, reinterpret_cast<const void*>(at), sizeof out) && out;
    };
    std::uintptr_t world = 0, mgr = 0, user = 0, vt = 0, actor = 0, comps = 0;
    if (!read(g_vfx.addr_world_global, world) || !read(world + g_vfx.off_world_actor_mgr, mgr)) return 0;
    if (g_vfx.vt_client_user && g_vfx.off_user_controlled && read(mgr + kOffMgrUser, user) && read(user, vt) &&
        vt == g_vfx.vt_client_user && read(user + g_vfx.off_user_controlled, actor) &&
        read(actor + g_vfx.off_actor_components, comps)) return actor;
    return read(mgr + g_vfx.off_mgr_controlled, actor) ? actor : 0;
}

bool execute_spawn_native(const VfxSpawnParams& params, EffectHandle24& out_h,
                          float& out_x, float& out_y, float& out_z,
                          std::uintptr_t& out_attach_part_scene, bool& out_watch_alias,
                          std::string& error) {
    out_attach_part_scene = 0;
    out_watch_alias = false;
    if (params.path.empty()) {
        error = "effect path must not be empty";
        return false;
    }
    // The effect is played through this actor's effect component.
    std::uintptr_t comps = 0, effect_comp = 0;
    const std::uintptr_t ctrl = player_actor();
    if (!ctrl) {
        error = "controlled actor is unavailable";
        return false;
    }
    if (!seh_copy_pod(&comps, reinterpret_cast<const void*>(ctrl + g_vfx.off_actor_components), sizeof comps) || !comps ||
        !seh_copy_pod(&effect_comp, reinterpret_cast<const void*>(comps + 0x60u), sizeof effect_comp) || !effect_comp) {
        error = "controlled actor effect component is unavailable";
        return false;
    }
    std::uintptr_t owner_actor = 0, owner_meta = 0;
    if (!seh_copy_pod(&owner_actor, reinterpret_cast<const void*>(effect_comp + 8u), sizeof owner_actor) || !owner_actor ||
        !seh_copy_pod(&owner_meta, reinterpret_cast<const void*>(owner_actor + 0x88u), sizeof owner_meta) || !owner_meta) {
        error = "effect component owner state is invalid";
        return false;
    }

    alignas(16) uint8_t desc[detail::kEffectSpawnDescBufSize]{};
    if (!seh_call_init_param(g_vfx.addr_init_param, desc + 0x88u)) {
        error = "failed to initialize EffectSpawnDesc";
        return false;
    }
    if (!seh_call_assign_path(g_vfx.addr_assign_path, desc + 0xB0u, params.path.c_str())) {
        (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
        error = "failed to assign effect path";
        return false;
    }
    if (params.has_spawn_shape && g_vfx.addr_apply_overrides == 0) {
        (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
        error = "spawn_shape is unavailable: effect overrides are missing on this build";
        return false;
    }
    if (g_vfx.addr_apply_overrides != 0 &&
        (params.has_color || params.has_emissive || params.has_opacity ||
         params.has_spawn_count || params.has_particle_scale || params.has_lifetime ||
         params.has_spawn_shape)) {
        alignas(16) uint8_t ov[0x98]{};
        if (params.has_color) {
            const float rgb[3] = {params.color_r, params.color_g, params.color_b};
            std::memcpy(ov + 0x0Cu, rgb, sizeof rgb);
            ov[0x90u] |= 0x02u;
        }
        if (params.has_emissive) {
            const float rgb[3] = {params.emissive_r, params.emissive_g, params.emissive_b};
            std::memcpy(ov + 0x18u, rgb, sizeof rgb);
            ov[0x90u] |= 0x04u;
        }
        if (params.has_opacity) {
            std::memcpy(ov + 0x58u, &params.opacity, sizeof params.opacity);
            ov[0x90u] |= 0x10u;
        }
        if (params.has_spawn_count) {
            std::memcpy(ov + 0x5Cu, &params.spawn_count, sizeof params.spawn_count);
            ov[0x90u] |= 0x01u;
        }
        if (params.has_lifetime) {
            std::memcpy(ov + 0x54u, &params.lifetime, sizeof params.lifetime);
            ov[0x90u] |= 0x20u;
        }
        if (params.has_particle_scale) {
            std::memcpy(ov + 0x80u, &params.particle_scale, sizeof params.particle_scale);
            std::memcpy(ov + 0x84u, &params.particle_scale, sizeof params.particle_scale);
            ov[0x91u] |= 0x40u;
        }
        if (params.has_spawn_shape) {
            // SpawnVolumeType. An effect made for a character (SPAWN_ON_OWNER) has nothing to start from at a bare position.
            ov[0x8Cu] = params.spawn_shape;
            ov[0x90u] |= 0x40u;
        }
        static const char kEmptyEmitter[] = "";
        (void)seh_call_apply_overrides(g_vfx.addr_apply_overrides, desc + 0x88u, ov, kEmptyEmitter);
    }

    *reinterpret_cast<uint32_t*>(desc + 0x38u) = 0x0000FF00u;
    *reinterpret_cast<uint32_t*>(desc + 0x3Cu) = 1u;
    *reinterpret_cast<uint32_t*>(desc + 0x40u) = 1u;
    *reinterpret_cast<float*>(desc + 0x60u) = 1.0f;
    *reinterpret_cast<float*>(desc + g_vfx.desc_layout.off_tail_scale) = 1.0f;
    *reinterpret_cast<uint32_t*>(desc + g_vfx.desc_layout.off_tail_flags) = 0x0100FF00u;

    if (params.attach_actor != 0) {
        std::uintptr_t root_scene_obj = 0, root_weak_ref = 0, root_wrapper = 0;
        if (!resolve_actor_root_scene(params.attach_actor, root_scene_obj, root_weak_ref, &root_wrapper)) {
            (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
            error = "target actor has no active scene node";
            return false;
        }
        std::uintptr_t attach_scene_obj = root_scene_obj, attach_weak_ref = root_weak_ref;
        uint32_t bone_id = 0;
        if (!params.bone.empty()) {
            std::string_view part_name, sub_socket;
            if (detail::parse_part_socket_spec(params.bone, part_name, sub_socket)) {
                std::uintptr_t part_scene = 0, part_weak = 0;
                bool is_alias = false;
                if (!find_mesh_set_part_node(root_wrapper, part_name, part_scene, part_weak, &is_alias)) {
                    (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
                    error = "weapon mesh part not found: " + params.bone;
                    return false;
                }
                attach_scene_obj = part_scene;
                attach_weak_ref = part_weak;
                if (is_alias) {
                    out_attach_part_scene = part_scene;
                    out_watch_alias = true;
                }
                if (!sub_socket.empty() && g_vfx.addr_intern_str) {
                    std::string sub_z(sub_socket);
                    (void)seh_call_intern_string(g_vfx.addr_intern_str, bone_id, sub_z.c_str());
                }
            } else if (g_vfx.addr_intern_str &&
                       seh_call_intern_string(g_vfx.addr_intern_str, bone_id, params.bone.c_str()) &&
                       bone_id != 0u) {
                MeshSetPartNode parts[kMaxMeshSetParts]{};
                uint32_t part_count = 0;
                (void)seh_collect_mesh_set_parts(root_wrapper, parts, kMaxMeshSetParts, part_count);
                (void)seh_find_scene_node_for_socket(
                    root_scene_obj, root_weak_ref, g_vfx.scene_layout, bone_id,
                    attach_scene_obj, attach_weak_ref, parts, part_count);
            }
        }
        if (!attach_weak_ref || !seh_retain_weak_ref(attach_weak_ref)) {
            (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
            error = "target actor scene node weak ref unavailable";
            return false;
        }
        *reinterpret_cast<uint32_t*>(desc + 0x24u) = 0u;
        *reinterpret_cast<float*>(desc + 0x2Cu) = params.offset_x;
        *reinterpret_cast<float*>(desc + 0x30u) = params.offset_y;
        *reinterpret_cast<float*>(desc + 0x34u) = params.offset_z;
        desc[0x3Cu] = 1u;
        desc[0x3Du] = 1u;
        desc[0x3Fu] = 0u;
        desc[0x41u] = 1u;
        desc[0x42u] = 1u;
        *reinterpret_cast<void**>(desc + 0x80u) = reinterpret_cast<void*>(attach_weak_ref);
        if (bone_id != 0u) {
            *reinterpret_cast<uint32_t*>(desc + 0x20u) = bone_id;
        }
        out_x = params.offset_x;
        out_y = params.offset_y;
        out_z = params.offset_z;
    } else {
        *reinterpret_cast<uint32_t*>(desc + 0x24u) = 0u;
        desc[0x3Du] = 0u;
        desc[0x42u] = 1u;
        desc[0x43u] = 1u;
        *reinterpret_cast<float*>(desc + 0x48u) = params.x;
        *reinterpret_cast<float*>(desc + 0x4Cu) = params.y;
        *reinterpret_cast<float*>(desc + 0x50u) = params.z;
        desc[0x44u] = 1u;
        const Transform44Pod xf_q = make_transform44(
            params.x, params.y, params.z,
            params.qx, params.qy, params.qz, params.qw,
            params.scale_x, params.scale_y, params.scale_z);
        std::memcpy(desc + 0x54u, xf_q.quat, sizeof xf_q.quat);
        out_x = params.x;
        out_y = params.y;
        out_z = params.z;
    }

    if (params.target_actor != 0) {
        std::uintptr_t target_root_obj = 0, target_root_weak = 0;
        if (!resolve_actor_root_scene(params.target_actor, target_root_obj, target_root_weak)) {
            (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
            error = "tether target actor has no active scene node";
            return false;
        }
        std::uintptr_t target_scene_obj = target_root_obj, target_weak_ref = target_root_weak;
        uint32_t target_bone_id = 0;
        if (!params.target_bone.empty() && g_vfx.addr_intern_str) {
            if (seh_call_intern_string(g_vfx.addr_intern_str, target_bone_id, params.target_bone.c_str()) &&
                target_bone_id != 0u) {
                (void)seh_find_scene_node_for_socket(
                    target_root_obj, target_root_weak, g_vfx.scene_layout, target_bone_id,
                    target_scene_obj, target_weak_ref);
            }
        }
        if (!target_weak_ref || !seh_retain_weak_ref(target_weak_ref)) {
            (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);
            error = "tether target scene node weak ref unavailable";
            return false;
        }
        *reinterpret_cast<void**>(desc + g_vfx.desc_layout.off_target_weak_ref) = reinterpret_cast<void*>(target_weak_ref);
        if (target_bone_id != 0u) {
            *reinterpret_cast<uint32_t*>(desc + g_vfx.desc_layout.off_target_bone_id) = target_bone_id;
        }
    }

    uint8_t ok = 0;
    EffectHandle24 h{};
    const bool call_ok = seh_call_spawn_effect(g_vfx.addr_spawn, reinterpret_cast<void*>(effect_comp), desc, h, ok);
    (void)seh_call_destroy_desc(g_vfx.addr_destroy_desc, desc);

    const std::uintptr_t scene_obj = resolve_scene_object_from_ref(h.ref0);
    if (!call_ok || ok == 0 || !scene_obj) {
        release_handle_refs(h);
        error = call_ok ? "effect spawn failed (unknown path or inactive scene)" : "effect spawn fault";
        return false;
    }
    const bool scale_or_rot = has_non_unit_scale_or_rot(
        params.has_rot, params.scale_x, params.scale_y, params.scale_z);
    if (params.attach_actor == 0 && g_vfx.addr_set_local_xf) {
        const Transform44Pod xf = make_transform44(
            params.x, params.y, params.z,
            params.qx, params.qy, params.qz, params.qw,
            params.scale_x, params.scale_y, params.scale_z);
        (void)seh_call_set_local_xf(g_vfx.addr_set_local_xf, reinterpret_cast<void*>(scene_obj), &xf);
    } else if (params.attach_actor != 0 && scale_or_rot) {
        uint8_t ipos = 1, irot = 1, iscale = 1;
        if (seh_read_scene_inheritance(scene_obj, g_vfx.scene_layout, ipos, irot, iscale)) {
            if (ipos == 0 || irot == 0 || iscale == 0) {
                (void)seh_write_scene_inheritance(scene_obj, g_vfx.scene_layout, 1u, 1u, 1u);
            }
        }
    }
    if (scale_or_rot) {
        if (const std::uintptr_t comp = resolve_scene_object_from_ref(h.ref2)) {
            (void)seh_set_effect_instance_inheritance(comp, 0x03u);
        }
    }
    out_h = h;
    return true;
}

bool apply_transform_native(ActiveEffectEntry& entry, const VfxTransformParams& xf, std::string& error) {
    if (!g_vfx.addr_set_local_xf) {
        error = "SceneObject transform function unavailable";
        return false;
    }
    const std::uintptr_t scene_obj = resolve_scene_object_from_ref(entry.handle.ref0);
    if (!scene_obj) {
        error = "effect handle is no longer alive";
        return false;
    }
    if (xf.has_pos) {
        entry.x = xf.x;
        entry.y = xf.y;
        entry.z = xf.z;
    }
    if (xf.has_rot) {
        entry.qx = xf.qx;
        entry.qy = xf.qy;
        entry.qz = xf.qz;
        entry.qw = xf.qw;
        entry.has_rot_or_scale = true;
    }
    if (xf.has_scale) {
        entry.scale_x = xf.scale_x;
        entry.scale_y = xf.scale_y;
        entry.scale_z = xf.scale_z;
        entry.has_rot_or_scale = true;
    }
    if (entry.attach_actor != 0 && !seh_read_scene_parent_attached(scene_obj)) {
        entry.reapply_on_attached = true;
        return true;
    }
    if (entry.attach_actor != 0 && entry.has_rot_or_scale) {
        uint8_t ipos = 1, irot = 1, iscale = 1;
        if (seh_read_scene_inheritance(scene_obj, g_vfx.scene_layout, ipos, irot, iscale) &&
            (ipos == 0 || irot == 0 || iscale == 0)) {
            (void)seh_write_scene_inheritance(scene_obj, g_vfx.scene_layout, 1u, 1u, 1u);
        }
    }
    const Transform44Pod pod = (entry.attach_actor != 0)
        ? make_local_transform44(
            entry.x, entry.y, entry.z,
            entry.qx, entry.qy, entry.qz, entry.qw,
            entry.scale_x, entry.scale_y, entry.scale_z)
        : make_transform44(
            entry.x, entry.y, entry.z,
            entry.qx, entry.qy, entry.qz, entry.qw,
            entry.scale_x, entry.scale_y, entry.scale_z);
    if (!seh_call_set_local_xf(g_vfx.addr_set_local_xf, reinterpret_cast<void*>(scene_obj), &pod)) {
        error = "failed to update effect transform";
        return false;
    }
    if (entry.has_rot_or_scale) {
        if (const std::uintptr_t comp = resolve_scene_object_from_ref(entry.handle.ref2)) {
            (void)seh_set_effect_instance_inheritance(comp, 0x03u);
        }
    }
    const bool attached = (entry.attach_actor != 0) && seh_read_scene_parent_attached(scene_obj);
    refresh_entry_world_poses_locked(entry, scene_obj, attached);
    return true;
}

bool execute_restart_locked(ActiveEffectEntry& e, std::string& error) {
    if (!g_vfx.addr_enable) {
        error = "EffectComponent::Enable (ID 5809) unavailable on this build";
        return false;
    }
    const std::uintptr_t comp = resolve_scene_object_from_ref(e.handle.ref2);
    if (!comp) {
        error = "effect component is unavailable";
        return false;
    }
    release_ctrl_slot_locked(e);
    if (!seh_call_effect_enable(g_vfx.addr_enable, comp, 0u) ||
        !seh_call_effect_enable(g_vfx.addr_enable, comp, 1u)) {
        error = "failed to toggle EffectComponent::Enable";
        return false;
    }
    if (e.has_duration && e.duration_sec > 0.0f) {
        e.remaining_sec = e.duration_sec;
    }
    e.reapply_on_prepared = (e.attach_actor == 0);
    e.reapply_on_attached = (e.attach_actor != 0);
    e.rebind_ctrl_on_prepared = true;
    return true;
}

bool ends_with_ci(std::string_view s, std::string_view suffix) noexcept {
    if (s.size() < suffix.size()) return false;
    const std::size_t off = s.size() - suffix.size();
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        if (static_cast<char>(std::tolower(static_cast<unsigned char>(s[off + i]))) != suffix[i]) return false;
    }
    return true;
}

std::string classify_effect_kind(std::string_view path) {
    if (ends_with_ci(path, ".level.effect")) return "level";
    if (ends_with_ci(path, ".action.effect")) return "action";
    if (ends_with_ci(path, ".gimmick.effect")) return "gimmick";
    if (ends_with_ci(path, ".system.effect")) return "system";
    if (ends_with_ci(path, ".sequencer.effect")) return "sequencer";
    return "other";
}

bool seh_read_holder_cstr_256(std::uintptr_t holder, char (&buf)[256]) noexcept {
    buf[0] = '\0';
    if (!is_canon_ptr(holder)) return false;
    std::uintptr_t str_ptr = 0;
    if (!seh_copy_pod(&str_ptr, reinterpret_cast<const void*>(holder), sizeof str_ptr) || !str_ptr)
        return false;
    return seh_read_cstr_256(str_ptr, buf);
}

bool seh_read_indexed_entry_cstr(std::uintptr_t entries, uint32_t idx, char (&buf)[256]) noexcept {
    buf[0] = '\0';
    if (!is_canon_ptr(entries)) return false;
    __try {
        const std::uintptr_t entry = entries + static_cast<std::uintptr_t>(idx) * 0x20u;
        const char* sptr = *reinterpret_cast<const char* const*>(entry + 0x08u);
        const uint16_t slen = *reinterpret_cast<const uint16_t*>(entry + 0x14u);
        if (!is_canon_ptr(reinterpret_cast<std::uintptr_t>(sptr)) || slen == 0u || slen >= 255u)
            return false;
        for (uint16_t j = 0; j < slen; ++j) {
            const unsigned char ch = static_cast<unsigned char>(sptr[j]);
            if (ch < 0x20u || ch > 0x7Eu) {
                buf[0] = '\0';
                return false;
            }
            buf[j] = static_cast<char>(ch);
        }
        if (sptr[slen] != '\0') {
            buf[0] = '\0';
            return false;
        }
        buf[slen] = '\0';
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        buf[0] = '\0';
        return false;
    }
}

void build_catalog_if_needed_locked() {
    if (g_vfx.catalog_cached && g_vfx.catalog.size() >= 32u) return;
    const uint64_t now_ms = ::GetTickCount64();
    if (g_vfx.last_catalog_scan_ms != 0 &&
        (now_ms - g_vfx.last_catalog_scan_ms) < (g_vfx.catalog.empty() ? 2000ULL : 5000ULL)) {
        return;
    }
    g_vfx.last_catalog_scan_ms = now_ms;

    std::vector<VfxCatalogEntry> found = g_vfx.catalog;
    std::unordered_set<std::string> seen;
    seen.reserve(found.size() + 256u);
    auto lower_str = [](std::string s) {
        for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return s;
    };
    for (const auto& e : found) seen.insert(lower_str(e.path));

    auto try_add_path = [&](uint32_t row_id, const char* raw) {
        if (!raw || !raw[0]) return;
        std::string path(raw);
        if (!ends_with_ci(path, ".effect")) return;
        std::string lo = lower_str(path);
        if (!seen.insert(std::move(lo)).second) return;
        std::string kind = classify_effect_kind(path);
        found.push_back(VfxCatalogEntry{row_id, std::move(path), std::move(kind)});
    };

    const auto& layout = g_vfx.str_table_layout;
    if (g_vfx.addr_string_mgr_global && layout.valid) {
        std::uintptr_t mgr = 0, entries = 0;
        uint32_t count = 0;
        if (seh_copy_pod(&mgr, reinterpret_cast<const void*>(g_vfx.addr_string_mgr_global), sizeof mgr) && mgr &&
            seh_copy_pod(&count, reinterpret_cast<const void*>(mgr + layout.off_count), sizeof count) &&
            count > 0u && count <= 262144u &&
            seh_copy_pod(&entries, reinterpret_cast<const void*>(mgr + layout.off_entries), sizeof entries) && entries) {
            char buf[256]{};
            for (uint32_t row = 0; row < count; ++row) {
                const std::uintptr_t entry_addr = entries + static_cast<std::uintptr_t>(row) * layout.entry_stride;
                std::uintptr_t row_ptr = 0, holder = 0;
                if (seh_copy_pod(&row_ptr, reinterpret_cast<const void*>(entry_addr + layout.off_entry_row), sizeof row_ptr) && row_ptr) {
                    if (seh_copy_pod(&holder, reinterpret_cast<const void*>(row_ptr + layout.off_row_holder), sizeof holder) &&
                        seh_read_holder_cstr_256(holder, buf) && ends_with_ci(buf, ".effect")) {
                        try_add_path(row, buf);
                        continue;
                    }
                }
                if (layout.has_entry_name && layout.off_entry_name != 0u) {
                    std::uintptr_t name_holder = 0;
                    if (seh_copy_pod(&name_holder, reinterpret_cast<const void*>(entry_addr + layout.off_entry_name), sizeof name_holder) &&
                        seh_read_holder_cstr_256(name_holder, buf)) {
                        try_add_path(row, buf);
                    }
                }
            }
        }
    }

    if (g_vfx.addr_indexed_str_table) {
        std::uintptr_t idx_tbl = 0, idx_entries = 0;
        uint32_t idx_count = 0;
        if (seh_copy_pod(&idx_tbl, reinterpret_cast<const void*>(g_vfx.addr_indexed_str_table), sizeof idx_tbl) &&
            is_canon_ptr(idx_tbl) &&
            seh_copy_pod(&idx_count, reinterpret_cast<const void*>(idx_tbl + 0x34u), sizeof idx_count) &&
            idx_count > 0u &&
            seh_copy_pod(&idx_entries, reinterpret_cast<const void*>(idx_tbl + 0x48u), sizeof idx_entries) &&
            is_canon_ptr(idx_entries) && (idx_entries & 7u) == 0u) {
            const uint32_t limit = (idx_count < 65536u) ? idx_count : 65536u;
            char ibuf[256]{};
            for (uint32_t i = 0; i < limit; ++i) {
                if (seh_read_indexed_entry_cstr(idx_entries, i, ibuf)) {
                    try_add_path(0x80000000u + i, ibuf);
                }
            }
        }
    }

    if (!found.empty()) {
        g_vfx.catalog.swap(found);
        g_vfx.catalog_cached = true;
    }
}

ActiveEffectEntry* find_active_locked(uint64_t id) noexcept {
    for (auto& e : g_vfx.active) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

void erase_and_release_locked(std::size_t idx, bool destroy_native, float fade_sec) {
    auto entry = std::move(g_vfx.active[idx]);
    g_vfx.active.erase(g_vfx.active.begin() + static_cast<std::ptrdiff_t>(idx));
    release_ctrl_slot_locked(entry);
    if (destroy_native && !entry.pending) {
        (void)destroy_scene_effect(entry.handle, fade_sec);
    }
    if (!entry.pending) {
        release_handle_refs(entry.handle);
    }
}

void populate_spawn_entry_common(ActiveEffectEntry& entry, uint64_t id, const VfxSpawnParams& params,
                                 float sx, float sy, float sz) {
    entry.id = id;
    entry.path = params.path;
    entry.attach_actor = params.attach_actor;
    entry.bone = params.bone;
    entry.target_actor = params.target_actor;
    entry.target_bone = params.target_bone;
    entry.x = sx;
    entry.y = sy;
    entry.z = sz;
    entry.qx = params.qx;
    entry.qy = params.qy;
    entry.qz = params.qz;
    entry.qw = params.qw;
    entry.scale_x = params.scale_x;
    entry.scale_y = params.scale_y;
    entry.scale_z = params.scale_z;
    if (std::isfinite(params.duration) && params.duration > 0.0f) {
        entry.has_duration = true;
        entry.duration_sec = params.duration;
        entry.remaining_sec = params.duration;
    }
    entry.has_rot_or_scale = has_non_unit_scale_or_rot(
        params.has_rot, params.scale_x, params.scale_y, params.scale_z);
    entry.speed = params.has_speed ? params.speed : 1.0f;
    entry.paused = params.paused;
    entry.looping_override = params.has_looping ? (params.looping ? 1 : 0) : -1;
    entry.spawn_had_gpu_incompatible_override =
        ((params.has_speed && params.speed != 1.0f) || params.paused || params.has_looping);
    entry.reapply_on_prepared = (params.attach_actor == 0);
    entry.reapply_on_attached = (params.attach_actor != 0);
    entry.rebind_ctrl_on_prepared = (entry.speed != 1.0f || entry.paused || entry.looping_override >= 0);
}

} // namespace

void ensure_hooks_installed() noexcept {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();
}

void reset() noexcept {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    clear_all_ctrl_slots_locked();
    g_vfx.frame_tid.store(0, std::memory_order_release);
    g_vfx.last_scene.store(0, std::memory_order_release);
    g_vfx.pending_spawns.clear();
    g_vfx.active.clear();
    g_vfx.last_spawn_error.clear();
    g_vfx.failed_spawns = 0;
    g_vfx.pending_errors.clear();
    g_vfx.last_catalog_scan_ms = 0;
}

std::uint32_t frame_thread_id() noexcept {
    return static_cast<std::uint32_t>(g_vfx.frame_tid.load(std::memory_order_acquire));
}

std::uintptr_t last_scene_ptr() noexcept {
    return g_vfx.last_scene.load(std::memory_order_acquire);
}

VfxAvailability availability(void*) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();
    VfxAvailability out{};
    out.can_spawn = spawn_core_ready_locked();
    out.can_transform = out.can_spawn && g_vfx.addr_set_local_xf != 0;
    out.can_stop = out.can_spawn && (g_vfx.forward_hook != nullptr);
    out.can_catalog = (g_vfx.addr_string_mgr_global != 0) && g_vfx.str_table_layout.valid;
    out.can_sockets = g_vfx.addr_indexed_str_table != 0 && g_vfx.addr_world_global != 0 &&
                      g_vfx.off_world_actor_mgr != 0 && g_vfx.off_mgr_controlled != 0 &&
                      g_vfx.off_actor_components != 0;
    out.available = out.can_spawn;
    if (!out.available) {
        out.reason = "native VFX IDs unavailable on this build";
    } else if (!out.can_stop) {
        out.reason = "spawn available, stop hook (ID 5981) unavailable";
    }
    const bool has_update_hook = (g_update_hook != nullptr && static_cast<bool>(*g_update_hook));
    out.can_playback = out.can_spawn && has_update_hook;
    out.can_restart = out.can_spawn && (g_vfx.addr_enable != 0);
    out.can_looping = out.can_spawn && has_update_hook;
    out.can_tether = out.can_spawn;
    out.can_set_target = false;
    out.can_gpu_sync = false;
    out.can_params = (g_vfx.addr_apply_overrides != 0);
    out.last_error = g_vfx.last_spawn_error;
    out.failed_spawns = g_vfx.failed_spawns;
    return out;
}

bool catalog(void*, std::string_view filter, uint32_t limit,
             std::vector<VfxCatalogEntry>& out, uint32_t& total, std::string& error) {
    out.clear();
    total = 0;
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    if (!g_vfx.addr_string_mgr_global || !g_vfx.str_table_layout.valid) {
        error = "StringInfoManager table layout unavailable on this build";
        return false;
    }
    build_catalog_if_needed_locked();
    std::string needle(filter);
    for (char& ch : needle) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const uint32_t cap = (std::max)(1u, (std::min)(limit, 2000u));
    for (const auto& e : g_vfx.catalog) {
        if (!needle.empty()) {
            bool matched = false;
            if (e.path.size() >= needle.size()) {
                for (std::size_t pos = 0; pos + needle.size() <= e.path.size(); ++pos) {
                    bool eq = true;
                    for (std::size_t j = 0; j < needle.size(); ++j) {
                        if (static_cast<char>(std::tolower(static_cast<unsigned char>(e.path[pos + j]))) != needle[j]) {
                            eq = false;
                            break;
                        }
                    }
                    if (eq) { matched = true; break; }
                }
            }
            if (!matched) continue;
        }
        ++total;
        if (out.size() < cap) out.push_back(e);
    }
    return true;
}

bool sockets(void*, std::uintptr_t actor, std::vector<std::string>& out, std::string& error) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    if (!g_vfx.addr_indexed_str_table || !g_vfx.addr_world_global ||
        !g_vfx.off_world_actor_mgr || !g_vfx.off_mgr_controlled || !g_vfx.off_actor_components) {
        error = "socket enumeration IDs unavailable on this build";
        return false;
    }
    std::uintptr_t target = actor;
    if (target == 0) {
        target = player_actor();
        if (!target) {
            error = "controlled actor is unavailable";
            return false;
        }
    }
    std::uintptr_t scene_obj = 0, weak_ref = 0, wrapper = 0;
    if (!resolve_actor_root_scene(target, scene_obj, weak_ref, &wrapper)) {
        error = "actor has no active scene node";
        return false;
    }
    MeshSetPartNode parts[kMaxMeshSetParts]{};
    uint32_t part_count = 0;
    (void)seh_collect_mesh_set_parts(wrapper, parts, kMaxMeshSetParts, part_count);
    std::vector<uint32_t> ids(4096u, 0u);
    uint32_t id_count = 0;
    const bool has_hierarchy = seh_collect_hierarchy_socket_ids(
        scene_obj, g_vfx.scene_layout, ids.data(), static_cast<uint32_t>(ids.size()), id_count, parts, part_count);
    if (!has_hierarchy && part_count == 0u) {
        error = "actor socket registry unavailable";
        return false;
    }
    std::unordered_set<std::string> seen;
    char buf[128]{};
    for (uint32_t i = 0; i < id_count; ++i) {
        uint16_t len = 0;
        if (seh_lookup_indexed_string_direct(g_vfx.addr_indexed_str_table, ids[i], buf, len) && len > 0u) {
            std::string name(buf, len);
            if (seen.insert(name).second) out.push_back(std::move(name));
        }
    }
    auto emit_part_with_subsockets = [&](const std::string& prefix, std::uintptr_t part_scene_obj) {
        if (seen.insert(prefix).second) out.push_back(prefix);
        if (!part_scene_obj || !g_vfx.addr_indexed_str_table) return;
        std::vector<uint32_t> sub_ids(512u, 0u);
        uint32_t sub_count = 0;
        if (seh_collect_node_sockets(part_scene_obj, sub_ids.data(), static_cast<uint32_t>(sub_ids.size()), sub_count)) {
            for (uint32_t j = 0; j < sub_count; ++j) {
                uint16_t slen = 0;
                if (seh_lookup_indexed_string_direct(g_vfx.addr_indexed_str_table, sub_ids[j], buf, slen) && slen > 0u) {
                    std::string sub_spec = prefix + "/" + std::string(buf, slen);
                    if (seen.insert(sub_spec).second) out.push_back(std::move(sub_spec));
                }
            }
        }
    };
    struct AliasDef { detail::PartAliasKind kind; const char* name; };
    constexpr AliasDef kAliases[] = {
        {detail::PartAliasKind::MainWeapon, "part:@MainWeapon"},
        {detail::PartAliasKind::SubWeapon, "part:@SubWeapon"},
        {detail::PartAliasKind::RangedWeapon, "part:@RangedWeapon"},
    };
    for (const auto& ad : kAliases) {
        std::uintptr_t asobj = 0, aweak = 0;
        if (resolve_alias_in_parts(parts, part_count, ad.kind, asobj, aweak)) {
            emit_part_with_subsockets(ad.name, asobj);
        }
    }
    for (uint32_t i = 0; i < part_count; ++i) {
        if (parts[i].name_len > 0u) {
            std::string pname = std::string("part:") + std::string(parts[i].name, parts[i].name_len);
            emit_part_with_subsockets(pname, parts[i].scene_obj);
        }
    }
    std::sort(out.begin(), out.end());
    return true;
}

bool socket_transform(void*, std::uintptr_t actor, std::string_view socket_name,
                      VfxSocketTransform& out, std::string& error) {
    out = VfxSocketTransform{};
    if (socket_name.size() > 256u || socket_name.find('\0') != std::string_view::npos) {
        error = "socket_name must be <= 256 bytes and NUL-free";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    if (ftid == 0 || tid != ftid) {
        error = "socket_transform must be called on the frame thread";
        return false;
    }
    resolve_addrs_locked();
    if (!g_vfx.addr_world_global || !g_vfx.off_world_actor_mgr ||
        !g_vfx.off_mgr_controlled || !g_vfx.off_actor_components ||
        !g_vfx.addr_get_world_xf) {
        error = "socket transform IDs unavailable on this build";
        return false;
    }
    std::string_view part_name, sub_socket;
    const bool is_part_spec = detail::parse_part_socket_spec(socket_name, part_name, sub_socket);
    const bool needs_bone_lookup = !socket_name.empty() && (!is_part_spec || !sub_socket.empty());
    if (needs_bone_lookup && (!g_vfx.addr_intern_str || !g_vfx.addr_get_socket_world_xf)) {
        error = "socket transform lookup unavailable on this build";
        return false;
    }
    std::uintptr_t target = actor;
    if (target == 0) {
        target = player_actor();
        if (!target) {
            error = "controlled actor is unavailable";
            return false;
        }
    }
    std::uintptr_t root_scene_obj = 0, root_weak_ref = 0, root_wrapper = 0;
    if (!resolve_actor_root_scene(target, root_scene_obj, root_weak_ref, &root_wrapper)) {
        error = "actor has no active scene node";
        return false;
    }

    detail::Transform44Pod xf{};
    bool matched = false;
    if (socket_name.empty()) {
        if (!seh_call_get_world_xf(g_vfx.addr_get_world_xf, root_scene_obj, xf)) {
            error = "failed to query actor world transform";
            return false;
        }
        matched = true;
    } else if (is_part_spec) {
        std::uintptr_t part_scene = 0, part_weak = 0;
        if (find_mesh_set_part_node(root_wrapper, part_name, part_scene, part_weak)) {
            if (sub_socket.empty()) {
                if (!seh_call_get_world_xf(g_vfx.addr_get_world_xf, part_scene, xf)) {
                    error = "failed to query weapon part world transform";
                    return false;
                }
                matched = true;
            } else {
                std::string sub_z(sub_socket);
                uint32_t sub_bone_id = 0;
                if (seh_call_intern_string(g_vfx.addr_intern_str, sub_bone_id, sub_z.c_str()) && sub_bone_id != 0u) {
                    if (!seh_call_get_socket_world_xf(
                            g_vfx.addr_get_socket_world_xf, part_scene, sub_bone_id, xf, matched)) {
                        error = "failed to query weapon part socket world transform";
                        return false;
                    }
                } else {
                    if (!seh_call_get_world_xf(g_vfx.addr_get_world_xf, part_scene, xf)) {
                        error = "failed to query weapon part world transform";
                        return false;
                    }
                    matched = false;
                }
            }
        } else {
            if (!seh_call_get_world_xf(g_vfx.addr_get_world_xf, root_scene_obj, xf)) {
                error = "failed to query actor world transform";
                return false;
            }
            matched = false;
        }
    } else {
        std::string sock_z(socket_name);
        uint32_t bone_id = 0;
        if (seh_call_intern_string(g_vfx.addr_intern_str, bone_id, sock_z.c_str()) && bone_id != 0u) {
            MeshSetPartNode parts[kMaxMeshSetParts]{};
            uint32_t part_count = 0;
            (void)seh_collect_mesh_set_parts(root_wrapper, parts, kMaxMeshSetParts, part_count);
            std::uintptr_t target_scene_obj = root_scene_obj, target_weak_ref = root_weak_ref;
            (void)seh_find_scene_node_for_socket(
                root_scene_obj, root_weak_ref, g_vfx.scene_layout, bone_id,
                target_scene_obj, target_weak_ref, parts, part_count);
            if (!seh_call_get_socket_world_xf(
                    g_vfx.addr_get_socket_world_xf, target_scene_obj, bone_id, xf, matched)) {
                error = "failed to query socket world transform";
                return false;
            }
        } else {
            if (!seh_call_get_world_xf(g_vfx.addr_get_world_xf, root_scene_obj, xf)) {
                error = "failed to query actor world transform";
                return false;
            }
            matched = false;
        }
    }

    detail::transform44_world_pos(xf, out.x, out.y, out.z);
    out.qx = xf.quat[0];
    out.qy = xf.quat[1];
    out.qz = xf.quat[2];
    out.qw = xf.quat[3];
    detail::normalize_quat(out.qx, out.qy, out.qz, out.qw);
    out.sx = xf.scale[0];
    out.sy = xf.scale[1];
    out.sz = xf.scale[2];
    out.matched = matched;
    out.valid = true;
    return true;
}

bool spawn(void*, const VfxSpawnParams& params, uint64_t& out_id, std::string& error) {
    out_id = 0;
    if (params.has_speed && (!std::isfinite(params.speed) || params.speed < 0.0f || params.speed > 100.0f)) {
        error = "speed must be a finite number in 0.0..100.0";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();
    if (!spawn_core_ready_locked()) {
        error = "native VFX IDs unavailable on this build";
        return false;
    }
    if (params.path.empty()) {
        error = "effect path must not be empty";
        return false;
    }
    if (params.path.size() > 256 || params.path.find('\0') != std::string::npos) {
        error = "effect path must be <= 256 bytes and NUL-free";
        return false;
    }
    if ((params.has_speed || params.paused || params.has_looping) &&
        (!g_update_hook || !*g_update_hook)) {
        error = "EffectInstance::Update hook (ID 5886) unavailable";
        return false;
    }
    if (g_vfx.active.size() >= kMaxActiveVfx) {
        error = "active VFX limit reached (64)";
        return false;
    }
    const uint64_t id = g_vfx.next_id++;
    ActiveEffectEntry pending{};
    populate_spawn_entry_common(pending, id, params, params.x, params.y, params.z);
    pending.pending = true;
    g_vfx.active.push_back(std::move(pending));
    g_vfx.pending_spawns.emplace_back(id, params);
    out_id = id;
    return true;
}

bool set_transform(void*, uint64_t id, const VfxTransformParams& xf, std::string& error) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    ActiveEffectEntry* e = find_active_locked(id);
    if (!e || e->stop_requested) {
        error = "effect handle is inactive";
        return false;
    }
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    if (ftid != 0 && tid == ftid && !e->pending) {
        return apply_transform_native(*e, xf, error);
    }
    if (xf.has_pos) {
        e->pending_xf.has_pos = true;
        e->pending_xf.x = xf.x;
        e->pending_xf.y = xf.y;
        e->pending_xf.z = xf.z;
    }
    if (xf.has_rot) {
        e->pending_xf.has_rot = true;
        e->pending_xf.qx = xf.qx;
        e->pending_xf.qy = xf.qy;
        e->pending_xf.qz = xf.qz;
        e->pending_xf.qw = xf.qw;
    }
    if (xf.has_scale) {
        e->pending_xf.has_scale = true;
        e->pending_xf.scale_x = xf.scale_x;
        e->pending_xf.scale_y = xf.scale_y;
        e->pending_xf.scale_z = xf.scale_z;
    }
    e->has_pending_xf = true;
    return true;
}

bool stop(void*, uint64_t id, float fade_sec, std::string& error) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    for (std::size_t i = 0; i < g_vfx.active.size(); ++i) {
        if (g_vfx.active[i].id != id) continue;
        const DWORD tid = ::GetCurrentThreadId();
        const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
        const float clamped_fade = (std::isfinite(fade_sec) && fade_sec >= 0.0f) ? fade_sec : 0.0f;
        if (ftid != 0 && tid == ftid) {
            erase_and_release_locked(i, true, clamped_fade);
            return true;
        }
        g_vfx.active[i].stop_requested = true;
        g_vfx.active[i].stop_fade = clamped_fade;
        release_ctrl_slot_locked(g_vfx.active[i]);
        return true;
    }
    error = "effect handle is inactive";
    return false;
}

bool is_alive(void*, uint64_t id) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    const ActiveEffectEntry* e = find_active_locked(id);
    if (!e || e->stop_requested) return false;
    if (e->pending) return true;
    return resolve_scene_object_from_ref(e->handle.ref0) != 0;
}

bool list_active(void*, const std::vector<uint64_t>& ids, std::vector<VfxActiveInfo>& out) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    const bool on_frame = (ftid != 0 && tid == ftid);
    auto push_entry = [&](const ActiveEffectEntry& e) {
        VfxActiveInfo info{};
        info.id = e.id;
        info.path = e.path;
        info.pending = e.pending;
        std::uintptr_t scene_obj = 0;
        if (!e.stop_requested) {
            if (e.pending) {
                info.alive = true;
            } else {
                scene_obj = resolve_scene_object_from_ref(e.handle.ref0);
                info.alive = (scene_obj != 0);
            }
        }
        info.attach_actor = e.attach_actor;
        info.bone = e.bone;
        info.local_x = e.x;
        info.local_y = e.y;
        info.local_z = e.z;
        info.x = e.x;
        info.y = e.y;
        info.z = e.z;
        info.qx = e.qx;
        info.qy = e.qy;
        info.qz = e.qz;
        info.qw = e.qw;
        info.scale = e.scale_x;
        info.duration = e.duration_sec;
        info.rate = e.pure_gpu ? 1.0f : e.speed;
        info.paused = e.pure_gpu ? false : e.paused;
        if (!e.pure_gpu && e.looping_override >= 0) {
            info.looping = (e.looping_override != 0);
        }
        info.target_actor = e.target_actor;
        info.target_bone = e.target_bone;

        if (!e.pending && scene_obj != 0) {
            info.attached = seh_read_scene_parent_attached(scene_obj);
            if (const std::uintptr_t comp = resolve_scene_object_from_ref(e.handle.ref2)) {
                EffectMetadataPod meta{};
                if (seh_read_effect_metadata(comp, meta)) {
                    info.prepared = meta.prepared;
                    info.cpu_active = meta.cpu_active;
                    info.gpu_active = meta.gpu_active;
                    if (e.pure_gpu || detail::is_pure_gpu_state(meta.gpu_active, meta.cpu_active)) {
                        info.rate = 1.0f;
                        info.paused = false;
                        info.looping = false;
                    } else if (meta.has_instance) {
                        info.age = meta.age;
                        if (meta.duration > 0.0f) {
                            info.duration = meta.duration;
                        }
                        if (meta.rate > 0.0f) {
                            info.rate = meta.rate * e.speed;
                        }
                        info.looping = (e.looping_override >= 0)
                            ? (e.looping_override != 0)
                            : meta.looping;
                        info.emitter_count = meta.emitter_count;
                        info.gpu_emitter_count = meta.gpu_emitter_count;
                    }
                }
            }
            bool got_world = false;
            if (on_frame && g_vfx.addr_get_world_xf != 0) {
                detail::Transform44Pod wxf{};
                if (seh_call_get_world_xf(g_vfx.addr_get_world_xf, scene_obj, wxf)) {
                    detail::transform44_world_pos(wxf, info.x, info.y, info.z);
                    info.qx = wxf.quat[0];
                    info.qy = wxf.quat[1];
                    info.qz = wxf.quat[2];
                    info.qw = wxf.quat[3];
                    detail::normalize_quat(info.qx, info.qy, info.qz, info.qw);
                    info.world_valid = true;
                    got_world = true;
                }
            }
            if (!got_world && e.cached_world_valid) {
                info.x = e.world_x;
                info.y = e.world_y;
                info.z = e.world_z;
                info.qx = e.world_qx;
                info.qy = e.world_qy;
                info.qz = e.world_qz;
                info.qw = e.world_qw;
                info.world_valid = true;
            } else if (!got_world && e.attach_actor == 0) {
                info.world_valid = true;
            }

            if (info.attached) {
                bool got_parent = false;
                if (on_frame && g_vfx.addr_get_parent_world_xf != 0) {
                    detail::Transform44Pod pxf{};
                    if (seh_call_get_parent_world_xf(g_vfx.addr_get_parent_world_xf, scene_obj, pxf)) {
                        detail::transform44_world_pos(pxf, info.parent_x, info.parent_y, info.parent_z);
                        info.parent_qx = pxf.quat[0];
                        info.parent_qy = pxf.quat[1];
                        info.parent_qz = pxf.quat[2];
                        info.parent_qw = pxf.quat[3];
                        detail::normalize_quat(info.parent_qx, info.parent_qy, info.parent_qz, info.parent_qw);
                        info.parent_sx = pxf.scale[0];
                        info.parent_sy = pxf.scale[1];
                        info.parent_sz = pxf.scale[2];
                        info.parent_valid = true;
                        got_parent = true;
                    }
                }
                if (!got_parent && e.cached_parent_valid) {
                    info.parent_x = e.parent_x;
                    info.parent_y = e.parent_y;
                    info.parent_z = e.parent_z;
                    info.parent_qx = e.parent_qx;
                    info.parent_qy = e.parent_qy;
                    info.parent_qz = e.parent_qz;
                    info.parent_qw = e.parent_qw;
                    info.parent_sx = e.parent_sx;
                    info.parent_sy = e.parent_sy;
                    info.parent_sz = e.parent_sz;
                    info.parent_valid = true;
                }
            }
        } else if (e.attach_actor == 0) {
            info.world_valid = true;
        }
        out.push_back(std::move(info));
    };
    if (ids.empty()) {
        for (const auto& e : g_vfx.active) push_entry(e);
    } else {
        for (const uint64_t id : ids) {
            if (const ActiveEffectEntry* e = find_active_locked(id)) push_entry(*e);
        }
    }
    return true;
}

void tick(void*, float dt_sec) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    g_vfx.frame_tid.store(::GetCurrentThreadId(), std::memory_order_release);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();

    if (!g_vfx.pending_spawns.empty()) {
        constexpr std::size_t kMaxSpawnsPerTick = 3u;
        const std::size_t take = (std::min)(kMaxSpawnsPerTick, g_vfx.pending_spawns.size());
        std::vector<std::pair<uint64_t, VfxSpawnParams>> spawns(
            g_vfx.pending_spawns.begin(),
            g_vfx.pending_spawns.begin() + static_cast<std::ptrdiff_t>(take));
        g_vfx.pending_spawns.erase(
            g_vfx.pending_spawns.begin(),
            g_vfx.pending_spawns.begin() + static_cast<std::ptrdiff_t>(take));
        for (const auto& req : spawns) {
            ActiveEffectEntry* e = find_active_locked(req.first);
            if (!e) continue;
            if (e->stop_requested) {
                for (std::size_t i = 0; i < g_vfx.active.size(); ++i) {
                    if (g_vfx.active[i].id == req.first) {
                        release_ctrl_slot_locked(g_vfx.active[i]);
                        g_vfx.active.erase(g_vfx.active.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
                }
                continue;
            }
            auto record_spawn_error = [&](const std::string& reason) {
                std::string msg = req.second.path + ": " + (reason.empty() ? "spawn failed" : reason);
                g_vfx.last_spawn_error = msg;
                ++g_vfx.failed_spawns;
                if (g_vfx.pending_errors.size() < 16u) {
                    g_vfx.pending_errors.push_back(std::move(msg));
                }
            };
            EffectHandle24 h{};
            float sx = req.second.x, sy = req.second.y, sz = req.second.z;
            std::uintptr_t attach_part_scene = 0;
            bool watch_alias = false;
            std::string err;
            if (!execute_spawn_native(req.second, h, sx, sy, sz, attach_part_scene, watch_alias, err)) {
                record_spawn_error(err);
                for (std::size_t i = 0; i < g_vfx.active.size(); ++i) {
                    if (g_vfx.active[i].id == req.first) {
                        release_ctrl_slot_locked(g_vfx.active[i]);
                        g_vfx.active.erase(g_vfx.active.begin() + static_cast<std::ptrdiff_t>(i));
                        break;
                    }
                }
                continue;
            }
            if (const std::uintptr_t comp = resolve_scene_object_from_ref(h.ref2)) {
                EffectMetadataPod meta{};
                if (seh_read_effect_metadata(comp, meta)) {
                    if (!detail::validate_pure_gpu_spawn_overrides(
                            meta.gpu_active, meta.cpu_active,
                            req.second.has_speed, req.second.speed, req.second.paused,
                            req.second.has_looping, err)) {
                        record_spawn_error(err);
                        (void)destroy_scene_effect(h, 0.0f);
                        release_handle_refs(h);
                        for (std::size_t i = 0; i < g_vfx.active.size(); ++i) {
                            if (g_vfx.active[i].id == req.first) {
                                release_ctrl_slot_locked(g_vfx.active[i]);
                                g_vfx.active.erase(g_vfx.active.begin() + static_cast<std::ptrdiff_t>(i));
                                break;
                            }
                        }
                        continue;
                    }
                    if (detail::is_pure_gpu_state(meta.gpu_active, meta.cpu_active)) {
                        e->pure_gpu = true;
                        e->speed = 1.0f;
                        e->paused = false;
                        e->looping_override = -1;
                        e->rebind_ctrl_on_prepared = false;
                    }
                }
            }
            e->handle = h;
            e->attach_part_scene = attach_part_scene;
            e->watch_alias_part = watch_alias;
            e->x = sx;
            e->y = sy;
            e->z = sz;
            e->pending = false;
            e->reapply_on_prepared = (req.second.attach_actor == 0);
            e->reapply_on_attached = (req.second.attach_actor != 0);
            if (!e->pure_gpu) {
                e->rebind_ctrl_on_prepared = (e->speed != 1.0f || e->paused || e->looping_override >= 0);
            }
        }
    }

    const float dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? dt_sec : (1.0f / 60.0f);
    for (std::size_t i = g_vfx.active.size(); i > 0; --i) {
        const std::size_t idx = i - 1;
        auto& e = g_vfx.active[idx];
        if (e.stop_requested) {
            erase_and_release_locked(idx, true, e.stop_fade);
            continue;
        }
        if (e.pending) continue;
        const std::uintptr_t scene_obj = resolve_scene_object_from_ref(e.handle.ref0);
        if (!scene_obj) {
            erase_and_release_locked(idx, false, 0.0f);
            continue;
        }
        if (e.watch_alias_part && e.attach_actor != 0) {
            std::uintptr_t root_sobj = 0, root_wref = 0, root_wrap = 0;
            std::uintptr_t cur_part_sobj = 0, cur_part_wref = 0;
            std::string_view pname, sub_sock;
            const bool parsed = detail::parse_part_socket_spec(e.bone, pname, sub_sock);
            if (!parsed || !resolve_actor_root_scene(e.attach_actor, root_sobj, root_wref, &root_wrap) ||
                !find_mesh_set_part_node(root_wrap, pname, cur_part_sobj, cur_part_wref) ||
                cur_part_sobj != e.attach_part_scene) {
                erase_and_release_locked(idx, true, 0.0f);
                continue;
            }
        }
        if (e.restart_requested) {
            e.restart_requested = false;
            std::string ignored;
            (void)execute_restart_locked(e, ignored);
        }
        if (e.has_pending_xf) {
            std::string ignored;
            (void)apply_transform_native(e, e.pending_xf, ignored);
            e.has_pending_xf = false;
            e.pending_xf = VfxTransformParams{};
        } else if (e.reapply_on_attached) {
            if (seh_read_scene_parent_attached(scene_obj)) {
                std::string ignored;
                (void)apply_transform_native(e, VfxTransformParams{}, ignored);
                e.reapply_on_attached = false;
            }
        } else if (e.reapply_on_prepared) {
            if (const std::uintptr_t comp = resolve_scene_object_from_ref(e.handle.ref2)) {
                bool prepared = false, cpu = false, gpu = false;
                if (seh_read_effect_component_state(comp, prepared, cpu, gpu) && prepared) {
                    std::string ignored;
                    (void)apply_transform_native(e, VfxTransformParams{}, ignored);
                    e.reapply_on_prepared = false;
                }
            }
        }
        if (const std::uintptr_t comp = resolve_scene_object_from_ref(e.handle.ref2)) {
            EffectMetadataPod meta{};
            if (seh_read_effect_metadata(comp, meta)) {
                if (detail::is_pure_gpu_state(meta.gpu_active, meta.cpu_active)) {
                    e.pure_gpu = true;
                    release_ctrl_slot_locked(e);
                    bool should_erase = false;
                    (void)detail::resolve_pending_pure_gpu_overrides(
                        meta.gpu_active, meta.cpu_active, e.spawn_had_gpu_incompatible_override,
                        e.speed, e.paused, e.looping_override, e.rebind_ctrl_on_prepared, should_erase);
                    if (should_erase) {
                        erase_and_release_locked(idx, true, 0.0f);
                        continue;
                    }
                } else if (meta.has_instance) {
                    if (e.has_rot_or_scale) {
                        (void)seh_set_effect_instance_inheritance(comp, 0x03u);
                    }
                    const bool need_ctrl = (e.speed != 1.0f || e.paused || e.looping_override >= 0);
                    if (e.rebind_ctrl_on_prepared || need_ctrl) {
                        bind_ctrl_slot_locked(e, comp, meta);
                        if (e.looping_override >= 0) {
                            (void)seh_verify_and_apply_instance_ctrl(
                                meta.instance, comp, meta.generation, e.looping_override);
                        }
                        e.rebind_ctrl_on_prepared = false;
                    }
                }
            }
        }
        const bool attached = (e.attach_actor != 0) && seh_read_scene_parent_attached(scene_obj);
        refresh_entry_world_poses_locked(e, scene_obj, attached);
        if (!detail::advance_duration_tick(
                e.has_duration, e.duration_sec, e.remaining_sec,
                dt, e.speed, e.paused, e.looping_override, e.pure_gpu)) {
            erase_and_release_locked(idx, true, 0.0f);
        }
    }
}

void stop_handles(void*, const std::vector<uint64_t>& ids, float fade_sec) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    const bool world_left = fade_sec < 0.0f;
    if (world_left) {
        clear_all_ctrl_slots_locked();
        g_vfx.last_scene.store(0, std::memory_order_release);
        g_vfx.pending_spawns.clear();
        g_vfx.active.clear();
        return;
    }
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    const bool on_frame = (ftid != 0 && tid == ftid);
    for (const uint64_t id : ids) {
        g_vfx.pending_spawns.erase(
            std::remove_if(g_vfx.pending_spawns.begin(), g_vfx.pending_spawns.end(),
                           [id](const auto& req) { return req.first == id; }),
            g_vfx.pending_spawns.end());
        for (std::size_t i = 0; i < g_vfx.active.size(); ++i) {
            if (g_vfx.active[i].id != id) continue;
            if (on_frame || g_vfx.active[i].pending) {
                erase_and_release_locked(i, true, fade_sec);
            } else {
                g_vfx.active[i].stop_requested = true;
                g_vfx.active[i].stop_fade = fade_sec;
                release_ctrl_slot_locked(g_vfx.active[i]);
            }
            break;
        }
    }
}

bool set_playback(void*, uint64_t id, bool has_speed, float speed,
                  bool has_paused, bool paused, std::string& error) {
    if (has_speed && (!std::isfinite(speed) || speed < 0.0f || speed > 100.0f)) {
        error = "speed must be a finite number in 0.0..100.0";
        return false;
    }
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();
    if (!g_update_hook || !*g_update_hook) {
        error = "EffectInstance::Update hook (ID 5886) unavailable";
        return false;
    }
    ActiveEffectEntry* e = find_active_locked(id);
    if (!e || e->stop_requested) {
        error = "effect handle is inactive";
        return false;
    }
    if (e->pure_gpu) {
        error = "pure GPU-driven effect clock cannot be paused or speed-scaled";
        return false;
    }
    std::uintptr_t comp = 0;
    EffectMetadataPod meta{};
    if (!e->pending) {
        comp = resolve_scene_object_from_ref(e->handle.ref2);
        if (!comp) {
            error = "effect component is unavailable";
            return false;
        }
        if (seh_read_effect_metadata(comp, meta) && detail::is_pure_gpu_state(meta.gpu_active, meta.cpu_active)) {
            e->pure_gpu = true;
            error = "pure GPU-driven effect clock cannot be paused or speed-scaled";
            return false;
        }
    }
    if (has_speed) e->speed = speed;
    if (has_paused) e->paused = paused;
    if (!e->pending && comp != 0 && meta.has_instance) {
        bind_ctrl_slot_locked(*e, comp, meta);
        e->rebind_ctrl_on_prepared = false;
    } else {
        e->rebind_ctrl_on_prepared = (e->speed != 1.0f || e->paused || e->looping_override >= 0);
    }
    return true;
}

bool restart(void*, uint64_t id, std::string& error) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    if (!g_vfx.addr_enable) {
        error = "EffectComponent::Enable (ID 5809) unavailable on this build";
        return false;
    }
    ActiveEffectEntry* e = find_active_locked(id);
    if (!e || e->stop_requested) {
        error = "effect handle is inactive";
        return false;
    }
    const DWORD tid = ::GetCurrentThreadId();
    const DWORD ftid = g_vfx.frame_tid.load(std::memory_order_acquire);
    if (ftid != 0 && tid == ftid && !e->pending) {
        return execute_restart_locked(*e, error);
    }
    e->restart_requested = true;
    return true;
}

bool set_looping(void*, uint64_t id, bool looping, std::string& error) {
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    resolve_addrs_locked();
    ensure_hooks_installed_locked();
    if (!g_update_hook || !*g_update_hook) {
        error = "EffectInstance::Update hook (ID 5886) unavailable";
        return false;
    }
    ActiveEffectEntry* e = find_active_locked(id);
    if (!e || e->stop_requested) {
        error = "effect handle is inactive";
        return false;
    }
    if (e->pure_gpu) {
        error = "pure GPU-driven effect cannot override looping";
        return false;
    }
    std::uintptr_t comp = 0;
    EffectMetadataPod meta{};
    if (!e->pending) {
        comp = resolve_scene_object_from_ref(e->handle.ref2);
        if (!comp) {
            error = "effect component is unavailable";
            return false;
        }
        if (seh_read_effect_metadata(comp, meta) && detail::is_pure_gpu_state(meta.gpu_active, meta.cpu_active)) {
            e->pure_gpu = true;
            error = "pure GPU-driven effect cannot override looping";
            return false;
        }
    }
    e->looping_override = looping ? 1 : 0;
    if (!e->pending && comp != 0 && meta.has_instance) {
        bind_ctrl_slot_locked(*e, comp, meta);
        (void)seh_verify_and_apply_instance_ctrl(
            meta.instance, comp, meta.generation, e->looping_override);
        e->rebind_ctrl_on_prepared = false;
    } else {
        e->rebind_ctrl_on_prepared = true;
    }
    return true;
}

bool set_target(void*, uint64_t, std::uintptr_t, std::string_view, std::string& error) {
    error = "post-spawn set_target is unavailable: EffectComponent::SetTargetRef lacks a safe verified CDAL ID (use spawn-time target_actor/target_bone instead)";
    return false;
}

void take_errors(void*, std::vector<std::string>& out) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_vfx.mutex);
    out.swap(g_vfx.pending_errors);
}

bool resolve_effect_spawn_desc_layout(std::uintptr_t addr_destroy_desc,
                                      std::uintptr_t addr_construct_desc,
                                      detail::EffectSpawnDescLayoutPod& out) noexcept {
    out = detail::EffectSpawnDescLayoutPod{};
    std::string why;
    auto follow_thunks = [&why](std::uintptr_t addr) {
        std::uintptr_t cur = addr;
        for (int hop = 0; hop < 2 && cur != 0; ++hop) {
            const auto jbytes = cdal::hooks::read_original(cur, 0x10, nullptr, &why);
            std::uintptr_t next = 0;
            if (jbytes.empty() || !detail::follow_jmp_rel32(jbytes.data(), jbytes.size(), cur, next)) {
                break;
            }
            cur = next;
        }
        return cur;
    };

    bool have_dtor = false;
    detail::EffectSpawnDescLayoutPod dtor_layout{};
    if (addr_destroy_desc != 0) {
        const std::uintptr_t dtor_body = follow_thunks(addr_destroy_desc);
        const auto dbytes = cdal::hooks::read_original(dtor_body, 0x120, nullptr, &why);
        if (!dbytes.empty()) {
            have_dtor = detail::parse_effect_spawn_desc_dtor(dbytes.data(), dbytes.size(), dtor_layout);
        }
    }

    bool have_ctor = false;
    detail::EffectSpawnDescLayoutPod ctor_layout{};
    if (addr_construct_desc != 0) {
        const std::uintptr_t ctor_body = follow_thunks(addr_construct_desc);
        const auto cbytes = cdal::hooks::read_original(ctor_body, 0x140, nullptr, &why);
        if (!cbytes.empty()) {
            have_ctor = detail::parse_effect_spawn_desc_ctor(cbytes.data(), cbytes.size(), ctor_layout);
        }
    }

    return detail::combine_effect_spawn_desc_layouts(have_dtor, dtor_layout, have_ctor, ctor_layout, out);
}

#else

void reset() noexcept {}
void ensure_hooks_installed() noexcept {}
bool resolve_effect_spawn_desc_layout(std::uintptr_t, std::uintptr_t,
                                      detail::EffectSpawnDescLayoutPod& out) noexcept {
    out = detail::EffectSpawnDescLayoutPod{};
    return false;
}
std::uint32_t frame_thread_id() noexcept { return 0; }
std::uintptr_t last_scene_ptr() noexcept { return 0; }

VfxAvailability availability(void*) {
    VfxAvailability out{};
    out.reason = "CDAL hooks unavailable in this build";
    return out;
}

bool catalog(void*, std::string_view, uint32_t, std::vector<VfxCatalogEntry>& out, uint32_t& total, std::string& error) {
    out.clear();
    total = 0;
    error = "native VFX unavailable";
    return false;
}

bool sockets(void*, std::uintptr_t, std::vector<std::string>& out, std::string& error) {
    out.clear();
    error = "native VFX unavailable";
    return false;
}

bool socket_transform(void*, std::uintptr_t, std::string_view, VfxSocketTransform& out, std::string& error) {
    out = VfxSocketTransform{};
    error = "native VFX unavailable";
    return false;
}

bool spawn(void*, const VfxSpawnParams&, uint64_t& out_id, std::string& error) {
    out_id = 0;
    error = "native VFX unavailable";
    return false;
}

bool set_transform(void*, uint64_t, const VfxTransformParams&, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

bool stop(void*, uint64_t, float, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

bool is_alive(void*, uint64_t) { return false; }

bool list_active(void*, const std::vector<uint64_t>&, std::vector<VfxActiveInfo>& out) {
    out.clear();
    return true;
}

void tick(void*, float) {}
void take_errors(void*, std::vector<std::string>& out) { out.clear(); }
void stop_handles(void*, const std::vector<uint64_t>&, float) {}

bool set_playback(void*, uint64_t, bool, float, bool, bool, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

bool restart(void*, uint64_t, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

bool set_looping(void*, uint64_t, bool, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

bool set_target(void*, uint64_t, std::uintptr_t, std::string_view, std::string& error) {
    error = "native VFX unavailable";
    return false;
}

#endif
} // namespace bsx::lua::vfx_runtime
