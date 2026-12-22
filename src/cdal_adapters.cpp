#include "adapters.hpp"
#include "runtime.hpp"

#include <Zydis/Zydis.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cdal::adapters {

namespace {

inline std::uint64_t mask_sized(std::uint64_t v, std::uint8_t sz) noexcept {
    switch (sz) {
    case 1: return v & 0xFFu;
    case 2: return v & 0xFFFFu;
    case 4: return v & 0xFFFFFFFFu;
    default: return v;
    }
}

inline std::uint64_t read_sized(std::uintptr_t ptr, std::uint8_t sz) noexcept {
    if (!ptr) return 0;
    switch (sz) {
    case 1: {
        std::uint8_t v = 0;
        std::memcpy(&v, reinterpret_cast<const void*>(ptr), 1);
        return v;
    }
    case 2: {
        std::uint16_t v = 0;
        std::memcpy(&v, reinterpret_cast<const void*>(ptr), 2);
        return v;
    }
    case 4: {
        std::uint32_t v = 0;
        std::memcpy(&v, reinterpret_cast<const void*>(ptr), 4);
        return v;
    }
    case 8: {
        std::uint64_t v = 0;
        std::memcpy(&v, reinterpret_cast<const void*>(ptr), 8);
        return v;
    }
    default: return 0;
    }
}

inline void write_sized(std::uintptr_t ptr, std::uint64_t val, std::uint8_t sz) noexcept {
    if (!ptr) return;
    switch (sz) {
    case 1: {
        const auto v = static_cast<std::uint8_t>(val);
        std::memcpy(reinterpret_cast<void*>(ptr), &v, 1);
        break;
    }
    case 2: {
        const auto v = static_cast<std::uint16_t>(val);
        std::memcpy(reinterpret_cast<void*>(ptr), &v, 2);
        break;
    }
    case 4: {
        const auto v = static_cast<std::uint32_t>(val);
        std::memcpy(reinterpret_cast<void*>(ptr), &v, 4);
        break;
    }
    case 8: {
        const auto v = static_cast<std::uint64_t>(val);
        std::memcpy(reinterpret_cast<void*>(ptr), &v, 8);
        break;
    }
    default: break;
    }
}

inline std::uintptr_t* reg_ptr_gpr(cdal_context* ctx, std::uint8_t code) noexcept {
    switch (code) {
    case 0: return &ctx->rax;
    case 1: return &ctx->rcx;
    case 2: return &ctx->rdx;
    case 3: return &ctx->rbx;
    case 4: return &ctx->rsp;
    case 5: return &ctx->rbp;
    case 6: return &ctx->rsi;
    case 7: return &ctx->rdi;
    case 8: return &ctx->r8;
    case 9: return &ctx->r9;
    case 10: return &ctx->r10;
    case 11: return &ctx->r11;
    case 12: return &ctx->r12;
    case 13: return &ctx->r13;
    case 14: return &ctx->r14;
    case 15: return &ctx->r15;
    case 32: return &ctx->rflags;
    default: return nullptr;
    }
}

inline cdal_xmm* reg_ptr_xmm(cdal_context* ctx, std::uint8_t code) noexcept {
    switch (code) {
    case 16: return &ctx->xmm0;
    case 17: return &ctx->xmm1;
    case 18: return &ctx->xmm2;
    case 19: return &ctx->xmm3;
    case 20: return &ctx->xmm4;
    case 21: return &ctx->xmm5;
    case 22: return &ctx->xmm6;
    case 23: return &ctx->xmm7;
    case 24: return &ctx->xmm8;
    case 25: return &ctx->xmm9;
    case 26: return &ctx->xmm10;
    case 27: return &ctx->xmm11;
    case 28: return &ctx->xmm12;
    case 29: return &ctx->xmm13;
    case 30: return &ctx->xmm14;
    case 31: return &ctx->xmm15;
    default: return nullptr;
    }
}

inline void read_reg(const cdal_context& ctx, std::uint8_t code, cdal_xmm& out_xmm, std::uintptr_t& out_gpr) noexcept {
    if (const auto* xp = reg_ptr_xmm(const_cast<cdal_context*>(&ctx), code)) {
        out_xmm = *xp;
    } else if (const auto* p = reg_ptr_gpr(const_cast<cdal_context*>(&ctx), code)) {
        out_gpr = *p;
    }
}

inline void write_reg(cdal_context& ctx, std::uint8_t code, const cdal_xmm& in_xmm, std::uintptr_t in_gpr) noexcept {
    if (auto* xp = reg_ptr_xmm(&ctx, code)) {
        *xp = in_xmm;
    } else if (auto* p = reg_ptr_gpr(&ctx, code)) {
        *p = in_gpr;
    }
}

inline bool reg_changed(const cdal_context& a, const cdal_context& b, std::uint8_t code) noexcept {
    if (const auto* xa = reg_ptr_xmm(const_cast<cdal_context*>(&a), code)) {
        const auto* xb = reg_ptr_xmm(const_cast<cdal_context*>(&b), code);
        return xb && std::memcmp(xa, xb, sizeof(cdal_xmm)) != 0;
    }
    const auto* pa = reg_ptr_gpr(const_cast<cdal_context*>(&a), code);
    const auto* pb = reg_ptr_gpr(const_cast<cdal_context*>(&b), code);
    return pa && pb && *pa != *pb;
}

#ifdef _WIN32

struct AdapterTlsFrame {
    AdapterTlsFrame* prev = nullptr;
    std::uint64_t entry_tag = 0;
    std::uintptr_t saved_out_ptr = 0;
    std::uint8_t called_original = 0;
    bool linked = false;
};

struct alignas(16) AdapterCallBuf {
    std::uint64_t args[12]{};       // +0x00
    cdal_xmm xmms[4]{};             // +0x60
    cdal_xmm ret_xmm0{};            // +0xA0
    cdal_xmm saved_xmm45[2]{};      // +0xB0
    std::uint64_t ret_rax = 0;      // +0xD0
    std::uint64_t local_tmp = 0;    // +0xD8
    std::uint64_t saved_r10 = 0;    // +0xE0
    std::uint64_t saved_r11 = 0;    // +0xE8
    AdapterTlsFrame tls_frame{};    // +0xF0
};

static_assert(offsetof(AdapterCallBuf, args) == 0x00);
static_assert(offsetof(AdapterCallBuf, xmms) == 0x60);
static_assert(offsetof(AdapterCallBuf, ret_xmm0) == 0xA0);
static_assert(offsetof(AdapterCallBuf, saved_xmm45) == 0xB0);
static_assert(offsetof(AdapterCallBuf, ret_rax) == 0xD0);
static_assert(offsetof(AdapterCallBuf, local_tmp) == 0xD8);
static_assert(offsetof(AdapterCallBuf, saved_r10) == 0xE0);
static_assert(offsetof(AdapterCallBuf, saved_r11) == 0xE8);
static_assert(offsetof(AdapterCallBuf, tls_frame) == 0xF0);
static_assert(sizeof(AdapterCallBuf) <= 0x170);

constexpr std::int32_t kBufRbpOffset = -0x180;

thread_local AdapterTlsFrame* t_adapter_head = nullptr;

inline void link_tls_frame(AdapterTlsFrame& f, std::uint64_t tag, std::uintptr_t saved_out) noexcept {
    f.entry_tag = tag;
    f.saved_out_ptr = saved_out;
    f.called_original = 0;
    f.prev = t_adapter_head;
    f.linked = true;
    t_adapter_head = &f;
}

inline void unlink_tls_frame(AdapterTlsFrame& f) noexcept {
    if (!f.linked) return;
    AdapterTlsFrame* cur = t_adapter_head;
    while (cur && cur != &f) {
        cur->linked = false;
        cur = cur->prev;
    }
    if (cur == &f) t_adapter_head = f.prev;
    f.linked = false;
}

inline AdapterTlsFrame* find_active_frame(std::uint64_t tag) noexcept {
    for (AdapterTlsFrame* cur = t_adapter_head; cur; cur = cur->prev) {
        if (cur->entry_tag == tag && cur->called_original == 0) return cur;
    }
    return nullptr;
}

enum class ThunkRole : std::uint8_t {
    CallThunk = 0,
    InboundDetour = 1,
    OutboundOriginal = 2,
};

struct ThunkCtx {
    ThunkRole role = ThunkRole::CallThunk;
    AdapterRecord rec{};
    std::atomic<std::uintptr_t> target_addr{0};
    void* mod_detour = nullptr;
    void* next_entry = nullptr;
    std::uint64_t entry_tag = 0;
    std::uintptr_t code_start = 0;
    std::uintptr_t code_end = 0;
    std::string label;
};

static std::uint32_t g_marker_ready = 0;

static std::uintptr_t __cdecl pre_marshal(ThunkCtx* ctx, AdapterCallBuf* buf) noexcept {
    buf->tls_frame = {};
    const auto& ad = ctx->rec;
    const auto oa = ad.old_arity;
    const auto pos = ad.param_a;

    if (ad.kind == AdapterKind::InsertArg) {
        if (ctx->role == ThunkRole::CallThunk) {
            // Convert old_arity args -> old_arity + 1 args for target_addr.
            for (int i = static_cast<int>(oa); i > static_cast<int>(pos); --i) {
                buf->args[i] = buf->args[i - 1];
                if (i < 4) buf->xmms[i] = buf->xmms[i - 1];
            }
            if (ad.source_is_const()) {
                buf->args[pos] = mask_sized(ad.imm64(), ad.param_b);
            } else {
                buf->local_tmp = mask_sized(ad.imm64(), ad.param_b);
                buf->args[pos] = reinterpret_cast<std::uintptr_t>(&buf->local_tmp);
            }
            return ctx->target_addr.load(std::memory_order_acquire);
        }

        if (ctx->role == ThunkRole::InboundDetour) {
            // Convert old_arity + 1 incoming args -> old_arity args for mod_detour.
            const std::uintptr_t saved_out = ad.source_is_const() ? 0 : static_cast<std::uintptr_t>(buf->args[pos]);
            for (int i = static_cast<int>(pos); i < static_cast<int>(oa); ++i) {
                buf->args[i] = buf->args[i + 1];
                if (i < 3) {
                    buf->xmms[i] = buf->xmms[i + 1];
                } else if (i == 3) {
                    buf->xmms[3] = {};
                    std::memcpy(&buf->xmms[3], &buf->args[4], 8);  // args[4] is on the stack for both kinds
                }
            }
            link_tls_frame(buf->tls_frame, ctx->entry_tag, saved_out);
            return reinterpret_cast<std::uintptr_t>(ctx->mod_detour);
        }

        // ThunkRole::OutboundOriginal: convert old_arity args -> old_arity + 1 args for *next_slot.
        std::uintptr_t out_ptr = 0;
        if (!ad.source_is_const()) {
            if (auto* f = find_active_frame(ctx->entry_tag)) {
                f->called_original = 1;
                out_ptr = f->saved_out_ptr;
            } else {
                buf->local_tmp = mask_sized(ad.imm64(), ad.param_b);
                out_ptr = reinterpret_cast<std::uintptr_t>(&buf->local_tmp);
            }
        }
        for (int i = static_cast<int>(oa); i > static_cast<int>(pos); --i) {
            buf->args[i] = buf->args[i - 1];
            if (i < 4) buf->xmms[i] = buf->xmms[i - 1];
        }
        buf->args[pos] = ad.source_is_const() ? mask_sized(ad.imm64(), ad.param_b) : out_ptr;
        return reinterpret_cast<std::uintptr_t>(ctx->next_entry);
    }

    if (ad.kind == AdapterKind::MoveArg) {
        std::array<std::uint64_t, 12> old_args{};
        std::array<cdal_xmm, 4> old_xmms{};
        for (int i = 0; i < static_cast<int>(oa); ++i) {
            old_args[i] = buf->args[i];
            if (i < 4) old_xmms[i] = buf->xmms[i];
        }
        if (ctx->role == ThunkRole::InboundDetour) {
            for (int i = 0; i < static_cast<int>(oa); ++i) {
                const std::uint8_t src = ad.payload[i];
                buf->args[i] = old_args[src];
                if (i < 4) {
                    if (src < 4) {
                        buf->xmms[i] = old_xmms[src];
                    } else {
                        buf->xmms[i] = {};
                        std::memcpy(&buf->xmms[i], &old_args[src], 8);
                    }
                }
            }
            return reinterpret_cast<std::uintptr_t>(ctx->mod_detour);
        }
        for (int i = 0; i < static_cast<int>(oa); ++i) {
            const std::uint8_t dst = ad.payload[i];
            buf->args[dst] = old_args[i];
            if (dst < 4) {
                if (i < 4) {
                    buf->xmms[dst] = old_xmms[i];
                } else {
                    buf->xmms[dst] = {};
                    std::memcpy(&buf->xmms[dst], &old_args[i], 8);
                }
            }
        }
        return ctx->role == ThunkRole::CallThunk ? ctx->target_addr.load(std::memory_order_acquire)
                                                 : reinterpret_cast<std::uintptr_t>(ctx->next_entry);
    }

    if (ad.kind == AdapterKind::DropArg) {
        if (ctx->role == ThunkRole::InboundDetour) {
            for (int i = static_cast<int>(oa) - 1; i > static_cast<int>(pos); --i) {
                buf->args[i] = buf->args[i - 1];
                if (i < 4) buf->xmms[i] = buf->xmms[i - 1];
            }
            buf->args[pos] = ad.imm64();
            if (pos < 4) {
                buf->xmms[pos] = {};
                std::memcpy(&buf->xmms[pos], &buf->args[pos], 8);
            }
            return reinterpret_cast<std::uintptr_t>(ctx->mod_detour);
        }
        for (int i = static_cast<int>(pos); i + 1 < static_cast<int>(oa); ++i) {
            buf->args[i] = buf->args[i + 1];
            if (i < 3) {
                buf->xmms[i] = buf->xmms[i + 1];
            } else if (i == 3) {
                buf->xmms[3] = {};
                std::memcpy(&buf->xmms[3], &buf->args[4], 8);
            }
        }
        return ctx->role == ThunkRole::CallThunk ? ctx->target_addr.load(std::memory_order_acquire)
                                                 : reinterpret_cast<std::uintptr_t>(ctx->next_entry);
    }

    if (ad.kind == AdapterKind::ReturnPtrToValue) {
        if (!ad.scalar_to_out_ptr()) {
            // out_ptr_to_scalar: old = scalar fn(old_arity), new = T* fn(..., T* out at pos, ...).
            if (ctx->role == ThunkRole::InboundDetour) {
                const std::uintptr_t saved_out = static_cast<std::uintptr_t>(buf->args[pos]);
                for (int i = static_cast<int>(pos); i < static_cast<int>(oa); ++i) {
                    buf->args[i] = buf->args[i + 1];
                    if (i < 3) {
                        buf->xmms[i] = buf->xmms[i + 1];
                    } else if (i == 3) {
                        buf->xmms[3] = {};
                        std::memcpy(&buf->xmms[3], &buf->args[4], 8);
                    }
                }
                link_tls_frame(buf->tls_frame, ctx->entry_tag, saved_out);
                return reinterpret_cast<std::uintptr_t>(ctx->mod_detour);
            }
            if (ctx->role == ThunkRole::OutboundOriginal) {
                if (auto* f = find_active_frame(ctx->entry_tag)) f->called_original = 1;
            }
            for (int i = static_cast<int>(oa); i > static_cast<int>(pos); --i) {
                buf->args[i] = buf->args[i - 1];
                if (i < 4) buf->xmms[i] = buf->xmms[i - 1];
            }
            buf->local_tmp = 0;
            buf->args[pos] = reinterpret_cast<std::uintptr_t>(&buf->local_tmp);
            return ctx->role == ThunkRole::CallThunk ? ctx->target_addr.load(std::memory_order_acquire)
                                                     : reinterpret_cast<std::uintptr_t>(ctx->next_entry);
        }

        // scalar_to_out_ptr: old = T* fn(..., T* out at pos, ...) (oa >= 1), new = scalar fn(oa - 1).
        if (ctx->role == ThunkRole::InboundDetour) {
            for (int i = static_cast<int>(oa) - 1; i > static_cast<int>(pos); --i) {
                buf->args[i] = buf->args[i - 1];
                if (i < 4) buf->xmms[i] = buf->xmms[i - 1];
            }
            buf->local_tmp = 0;
            buf->args[pos] = reinterpret_cast<std::uintptr_t>(&buf->local_tmp);
            link_tls_frame(buf->tls_frame, ctx->entry_tag, 0);
            return reinterpret_cast<std::uintptr_t>(ctx->mod_detour);
        }
        if (ctx->role == ThunkRole::OutboundOriginal) {
            if (auto* f = find_active_frame(ctx->entry_tag)) f->called_original = 1;
        }
        buf->local_tmp = buf->args[pos];
        for (int i = static_cast<int>(pos); i + 1 < static_cast<int>(oa); ++i) {
            buf->args[i] = buf->args[i + 1];
            if (i < 3) {
                buf->xmms[i] = buf->xmms[i + 1];
            } else if (i == 3) {
                buf->xmms[3] = {};
                std::memcpy(&buf->xmms[3], &buf->args[4], 8);
            }
        }
        return ctx->role == ThunkRole::CallThunk ? ctx->target_addr.load(std::memory_order_acquire)
                                                 : reinterpret_cast<std::uintptr_t>(ctx->next_entry);
    }

    return 0;
}

static void __cdecl post_marshal(ThunkCtx* ctx, AdapterCallBuf* buf) noexcept {
    const auto& ad = ctx->rec;

    if (ad.kind == AdapterKind::InsertArg) {
        if (ctx->role == ThunkRole::InboundDetour) {
            const std::uintptr_t saved_out = buf->tls_frame.saved_out_ptr;
            const bool called = buf->tls_frame.called_original != 0;
            unlink_tls_frame(buf->tls_frame);
            if (!ad.source_is_const() && !called && saved_out) {
                write_sized(saved_out, mask_sized(ad.imm64(), ad.param_b), ad.param_b);
            }
            if (!ad.source_is_const() && ad.returns_out_ptr()) {
                buf->ret_rax = saved_out;
            }
        } else if (!ad.source_is_const() && ad.returns_out_ptr()) {
            // Direct call thunk and outbound original(): caller follows old void/non-out-ptr return contract.
            buf->ret_rax = 0;
        }
    } else if (ad.kind == AdapterKind::ReturnPtrToValue) {
        const auto sz = ad.param_b;
        if (!ad.scalar_to_out_ptr()) {
            if (ctx->role == ThunkRole::InboundDetour) {
                const std::uintptr_t saved_out = buf->tls_frame.saved_out_ptr;
                unlink_tls_frame(buf->tls_frame);
                write_sized(saved_out, mask_sized(buf->ret_rax, sz), sz);
                buf->ret_rax = saved_out;
            } else {
                buf->ret_rax = read_sized(reinterpret_cast<std::uintptr_t>(&buf->local_tmp), sz);
            }
        } else {
            if (ctx->role == ThunkRole::InboundDetour) {
                unlink_tls_frame(buf->tls_frame);
                buf->ret_rax = read_sized(reinterpret_cast<std::uintptr_t>(&buf->local_tmp), sz);
            } else {
                const std::uintptr_t out_ptr = static_cast<std::uintptr_t>(buf->local_tmp);
                write_sized(out_ptr, mask_sized(buf->ret_rax, sz), sz);
                buf->ret_rax = out_ptr;
            }
        }
    }
}

extern "C" int __cdecl adapter_unwind_handler(void* record, void* establisher, void*, void* dispatcher) noexcept {
    constexpr std::uint32_t unwinding = 0x2u | 0x4u;
    std::uint32_t flags = 0;
    if (record) std::memcpy(&flags, static_cast<const std::uint8_t*>(record) + 4, 4);
    if (!(flags & unwinding) || !establisher) return 1;
    if (dispatcher) {
        const auto* d = static_cast<const std::uint8_t*>(dispatcher);
        std::uint64_t pc = 0, base = 0;
        const std::uint32_t* entry = nullptr;
        std::memcpy(&pc, d, 8);
        std::memcpy(&base, d + 8, 8);
        std::memcpy(&entry, d + 0x10, 8);
        if (!entry || pc < base + entry[0] + g_marker_ready) return 1;
    }
    auto* frame = *reinterpret_cast<AdapterTlsFrame* const*>(static_cast<const std::uint8_t*>(establisher) - 8);
    if (frame) unlink_tls_frame(*frame);
    return 1;  // ExceptionContinueSearch
}

struct Emitter {
    std::vector<std::uint8_t> code;
    void b(std::initializer_list<std::uint8_t> xs) { code.insert(code.end(), xs); }
    void u8(std::uint8_t v) { code.push_back(v); }
    void i32(std::int32_t v) {
        const auto at = code.size();
        code.resize(at + 4);
        std::memcpy(code.data() + at, &v, 4);
    }
    void u64(std::uint64_t v) {
        const auto at = code.size();
        code.resize(at + 8);
        std::memcpy(code.data() + at, &v, 8);
    }
};

std::uint8_t thunk_in_arity(ThunkRole role, const AdapterRecord& ad) noexcept {
    switch (ad.kind) {
    case AdapterKind::InsertArg:
        return role == ThunkRole::InboundDetour ? static_cast<std::uint8_t>(ad.old_arity + 1) : ad.old_arity;
    case AdapterKind::MoveArg:
        return ad.old_arity;
    case AdapterKind::DropArg:
        return role == ThunkRole::InboundDetour ? static_cast<std::uint8_t>(ad.old_arity - 1) : ad.old_arity;
    case AdapterKind::ReturnPtrToValue:
        if (!ad.scalar_to_out_ptr()) {
            return role == ThunkRole::InboundDetour ? static_cast<std::uint8_t>(ad.old_arity + 1) : ad.old_arity;
        }
        return role == ThunkRole::InboundDetour ? static_cast<std::uint8_t>(ad.old_arity - 1) : ad.old_arity;
    default:
        return 0;
    }
}

std::uint8_t thunk_out_arity(ThunkRole role, const AdapterRecord& ad) noexcept {
    switch (ad.kind) {
    case AdapterKind::InsertArg:
        return role == ThunkRole::InboundDetour ? ad.old_arity : static_cast<std::uint8_t>(ad.old_arity + 1);
    case AdapterKind::MoveArg:
        return ad.old_arity;
    case AdapterKind::DropArg:
        return role == ThunkRole::InboundDetour ? ad.old_arity : static_cast<std::uint8_t>(ad.old_arity - 1);
    case AdapterKind::ReturnPtrToValue:
        if (!ad.scalar_to_out_ptr()) {
            return role == ThunkRole::InboundDetour ? ad.old_arity : static_cast<std::uint8_t>(ad.old_arity + 1);
        }
        return role == ThunkRole::InboundDetour ? ad.old_arity : static_cast<std::uint8_t>(ad.old_arity - 1);
    default:
        return 0;
    }
}

std::vector<std::uint8_t> encode_thunk(ThunkCtx* ctx, std::uint32_t& marker_ready_out) {
    Emitter e;
    const std::uint8_t in_arity = thunk_in_arity(ctx->role, ctx->rec);
    const std::uint8_t out_arity = thunk_out_arity(ctx->role, ctx->rec);
    const int in_stack = in_arity > 4 ? static_cast<int>(in_arity) - 4 : 0;
    const int out_stack = out_arity > 4 ? static_cast<int>(out_arity) - 4 : 0;

    // Fixed 4-byte prologue matching UNWIND_INFO: push rbp; mov rbp, rsp.
    e.b({0x55});                    // push rbp
    e.b({0x48, 0x89, 0xE5});        // mov rbp, rsp
    e.b({0x48, 0x81, 0xEC, 0x80, 0x02, 0x00, 0x00});  // sub rsp, 0x280
    e.b({0x48, 0x83, 0xE4, 0xF0});                    // and rsp, -16
    e.b({0x48, 0xC7, 0x45, 0xF8, 0x00, 0x00, 0x00, 0x00});  // mov qword ptr [rbp-8], 0
    marker_ready_out = static_cast<std::uint32_t>(e.code.size());

    // Save incoming Win64 registers into buf.args[0..3] and buf.xmms[0..3].
    e.b({0x48, 0x89, 0x8D}); e.i32(kBufRbpOffset + 0x00);  // rcx
    e.b({0x48, 0x89, 0x95}); e.i32(kBufRbpOffset + 0x08);  // rdx
    e.b({0x4C, 0x89, 0x85}); e.i32(kBufRbpOffset + 0x10);  // r8
    e.b({0x4C, 0x89, 0x8D}); e.i32(kBufRbpOffset + 0x18);  // r9
    for (int i = 0; i < in_stack; ++i) {
        e.b({0x48, 0x8B, 0x45}); e.u8(static_cast<std::uint8_t>(0x30 + i * 8));
        e.b({0x48, 0x89, 0x85}); e.i32(kBufRbpOffset + 0x20 + i * 8);
    }
    e.b({0xF3, 0x0F, 0x7F, 0x85}); e.i32(kBufRbpOffset + 0x60);  // xmm0
    e.b({0xF3, 0x0F, 0x7F, 0x8D}); e.i32(kBufRbpOffset + 0x70);  // xmm1
    e.b({0xF3, 0x0F, 0x7F, 0x95}); e.i32(kBufRbpOffset + 0x80);  // xmm2
    e.b({0xF3, 0x0F, 0x7F, 0x9D}); e.i32(kBufRbpOffset + 0x90);  // xmm3
    e.b({0xF3, 0x0F, 0x7F, 0xA5}); e.i32(kBufRbpOffset + 0xB0);  // xmm4
    e.b({0xF3, 0x0F, 0x7F, 0xAD}); e.i32(kBufRbpOffset + 0xC0);  // xmm5

    // Call pre_marshal(ctx, &buf) -> rax = target_to_call.
    e.b({0x48, 0xB9}); e.u64(reinterpret_cast<std::uintptr_t>(ctx));
    e.b({0x48, 0x8D, 0x95}); e.i32(kBufRbpOffset);
    e.b({0x49, 0xBA}); e.u64(reinterpret_cast<std::uintptr_t>(&pre_marshal));
    e.b({0x41, 0xFF, 0xD2});  // call r10

    // Publish &buf.tls_frame at [rbp - 8] only after pre_marshal initialized and linked it for InboundDetour.
    if (ctx->role == ThunkRole::InboundDetour) {
        e.b({0x48, 0x8D, 0x8D}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, tls_frame)));
        e.b({0x48, 0x89, 0x4D, 0xF8});  // mov [rbp-8], rcx
    }

    // Save target in r10, write outgoing stack args, restore xmm4..xmm5, load xmm0..xmm3 and rcx..r9, call r10.
    e.b({0x49, 0x89, 0xC2});  // mov r10, rax
    for (int i = 0; i < out_stack; ++i) {
        e.b({0x48, 0x8B, 0x85}); e.i32(kBufRbpOffset + 0x20 + i * 8);
        e.b({0x48, 0x89, 0x44, 0x24}); e.u8(static_cast<std::uint8_t>(0x20 + i * 8));
    }
    e.b({0xF3, 0x0F, 0x6F, 0xA5}); e.i32(kBufRbpOffset + 0xB0);  // xmm4
    e.b({0xF3, 0x0F, 0x6F, 0xAD}); e.i32(kBufRbpOffset + 0xC0);  // xmm5
    e.b({0xF3, 0x0F, 0x6F, 0x85}); e.i32(kBufRbpOffset + 0x60);  // xmm0
    e.b({0xF3, 0x0F, 0x6F, 0x8D}); e.i32(kBufRbpOffset + 0x70);  // xmm1
    e.b({0xF3, 0x0F, 0x6F, 0x95}); e.i32(kBufRbpOffset + 0x80);  // xmm2
    e.b({0xF3, 0x0F, 0x6F, 0x9D}); e.i32(kBufRbpOffset + 0x90);  // xmm3
    e.b({0x48, 0x8B, 0x8D}); e.i32(kBufRbpOffset + 0x00);        // rcx
    e.b({0x48, 0x8B, 0x95}); e.i32(kBufRbpOffset + 0x08);        // rdx
    e.b({0x4C, 0x8B, 0x85}); e.i32(kBufRbpOffset + 0x10);        // r8
    e.b({0x4C, 0x8B, 0x8D}); e.i32(kBufRbpOffset + 0x18);        // r9
    e.b({0x41, 0xFF, 0xD2});                                      // call r10

    // Save return registers and volatiles, run post_marshal(ctx, &buf), clear [rbp-8], restore registers.
    e.b({0x48, 0x89, 0x85}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, ret_rax)));
    e.b({0x4C, 0x89, 0x95}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, saved_r10)));
    e.b({0x4C, 0x89, 0x9D}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, saved_r11)));
    e.b({0xF3, 0x0F, 0x7F, 0x85}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, ret_xmm0)));
    e.b({0xF3, 0x0F, 0x7F, 0xA5}); e.i32(kBufRbpOffset + 0xB0);  // xmm4
    e.b({0xF3, 0x0F, 0x7F, 0xAD}); e.i32(kBufRbpOffset + 0xC0);  // xmm5
    e.b({0x48, 0xB9}); e.u64(reinterpret_cast<std::uintptr_t>(ctx));
    e.b({0x48, 0x8D, 0x95}); e.i32(kBufRbpOffset);
    e.b({0x49, 0xBA}); e.u64(reinterpret_cast<std::uintptr_t>(&post_marshal));
    e.b({0x41, 0xFF, 0xD2});  // call r10
    e.b({0x48, 0xC7, 0x45, 0xF8, 0x00, 0x00, 0x00, 0x00});
    e.b({0x4C, 0x8B, 0x95}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, saved_r10)));
    e.b({0x4C, 0x8B, 0x9D}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, saved_r11)));
    e.b({0xF3, 0x0F, 0x6F, 0xA5}); e.i32(kBufRbpOffset + 0xB0);  // xmm4
    e.b({0xF3, 0x0F, 0x6F, 0xAD}); e.i32(kBufRbpOffset + 0xC0);  // xmm5
    e.b({0x48, 0x8B, 0x85}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, ret_rax)));
    e.b({0xF3, 0x0F, 0x6F, 0x85}); e.i32(kBufRbpOffset + static_cast<std::int32_t>(offsetof(AdapterCallBuf, ret_xmm0)));
    e.b({0x48, 0x89, 0xEC});  // mov rsp, rbp
    e.b({0x5D});              // pop rbp
    e.b({0xC3});              // ret
    return e.code;
}

struct ExecSlab {
    std::uint8_t* page = nullptr;
    std::size_t used = 0;
    static constexpr std::size_t kPageSize = 4096;
    static constexpr std::uint32_t kUnwindOffset = 16;
};

struct State {
    std::mutex mutex;
    std::vector<ExecSlab> slabs;
    std::deque<ThunkCtx> thunks;
    std::unordered_map<std::uint32_t, std::size_t> call_by_id;
    std::unordered_map<std::uintptr_t, ThunkLookup> active_thunks;

    // Lock-free symbolication ring appended atomically via relaxed/acquire-release count.
    static constexpr std::size_t kMaxSym = 2048;
    struct SymRange {
        std::uintptr_t lo;
        std::uintptr_t hi;
        const char* label;
    };
    SymRange sym_ranges[kMaxSym]{};
    std::atomic<std::size_t> sym_count{0};
};

State& state() {
    static State* s = new State();
    return *s;
}

void register_symbol_locked(State& st, std::uintptr_t lo, std::uintptr_t hi, const char* label) noexcept {
    const auto n = st.sym_count.load(std::memory_order_relaxed);
    if (n < State::kMaxSym) {
        st.sym_ranges[n] = {lo, hi, label};
        st.sym_count.store(n + 1, std::memory_order_release);
    }
}

bool alloc_and_emit_locked(State& st, ThunkCtx& ctx, std::string& err) {
    std::uint32_t marker = 0;
    const auto bytes = encode_thunk(&ctx, marker);
    if (!g_marker_ready) g_marker_ready = marker;

    const std::size_t need = ((bytes.size() + 3) & ~std::size_t{3}) + sizeof(RUNTIME_FUNCTION);
    ExecSlab* slab = nullptr;
    for (auto& s : st.slabs) {
        const std::size_t aligned = (s.used + 15) & ~std::size_t{15};
        if (aligned + need <= ExecSlab::kPageSize) {
            s.used = aligned;
            slab = &s;
            break;
        }
    }
    if (!slab) {
        auto* p = static_cast<std::uint8_t*>(
            ::VirtualAlloc(nullptr, ExecSlab::kPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!p) {
            err = "VirtualAlloc failed for contract adapter thunk";
            return false;
        }
        // Page+0: jmp [rip+0]; qword &adapter_unwind_handler
        p[0] = 0xFF;
        p[1] = 0x25;
        std::memset(p + 2, 0, 4);
        const auto h = reinterpret_cast<std::uintptr_t>(&adapter_unwind_handler);
        std::memcpy(p + 6, &h, 8);
        p[14] = 0xCC;
        p[15] = 0xCC;
        // Page+16: shared UNWIND_INFO for push rbp; mov rbp, rsp + UNW_FLAG_UHANDLER -> ExceptionHandlerRva = 0.
        const std::uint8_t unwind[12] = {0x11, 0x04, 0x02, 0x05, 0x04, 0x03, 0x01, 0x50, 0x00, 0x00, 0x00, 0x00};
        std::memcpy(p + ExecSlab::kUnwindOffset, unwind, sizeof unwind);
        st.slabs.push_back({p, 32});
        slab = &st.slabs.back();
    }

    const std::uint32_t begin_off = static_cast<std::uint32_t>(slab->used);
    std::memcpy(slab->page + begin_off, bytes.data(), bytes.size());
    const std::uint32_t end_off = begin_off + static_cast<std::uint32_t>(bytes.size());
    const std::size_t rt_off = (end_off + 3) & ~std::size_t{3};
    RUNTIME_FUNCTION rt{};
    rt.BeginAddress = begin_off;
    rt.EndAddress = end_off;
    rt.UnwindData = ExecSlab::kUnwindOffset;
    std::memcpy(slab->page + rt_off, &rt, sizeof rt);
    slab->used = rt_off + sizeof rt;

    ::FlushInstructionCache(::GetCurrentProcess(), slab->page + begin_off, bytes.size());
    if (!::RtlAddFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(slab->page + rt_off), 1,
                               reinterpret_cast<DWORD64>(slab->page))) {
        err = "RtlAddFunctionTable failed for contract adapter thunk";
        return false;
    }

    ctx.code_start = reinterpret_cast<std::uintptr_t>(slab->page + begin_off);
    ctx.code_end = reinterpret_cast<std::uintptr_t>(slab->page + end_off);
    register_symbol_locked(st, ctx.code_start, ctx.code_end, ctx.label.c_str());
    return true;
}

bool same_shape(const AdapterRecord& a, const AdapterRecord& b) noexcept {
    return a.id == b.id && a.kind == b.kind && a.flags == b.flags && a.old_arity == b.old_arity &&
           a.param_a == b.param_a && a.param_b == b.param_b && std::memcmp(a.payload, b.payload, 16) == 0;
}

#else

struct State {
    std::mutex mutex;
};

State& state() {
    static State* s = new State();
    return *s;
}

#endif  // _WIN32

bool is_supported_function_kind(AdapterKind k) noexcept {
    return k == AdapterKind::InsertArg || k == AdapterKind::MoveArg || k == AdapterKind::DropArg ||
           k == AdapterKind::ReturnPtrToValue;
}

std::string format_label(const char* old_name, const char* target_name, AdapterKind kind, const char* owner) {
    std::string s = old_name && *old_name ? old_name : "adapter";
    if (target_name && *target_name) {
        s += " -> ";
        s += target_name;
    }
    s += " (";
    s += kind_label(kind);
    s += ")";
    if (owner && *owner) {
        s += " [";
        s += owner;
        s += "]";
    }
    return s;
}

}  // namespace

const char* kind_label(AdapterKind k) noexcept {
    switch (k) {
    case AdapterKind::InsertArg: return "insert_arg";
    case AdapterKind::MoveArg: return "move_arg";
    case AdapterKind::DropArg: return "drop_arg";
    case AdapterKind::ReturnPtrToValue: return "return_ptr_to_value";
    case AdapterKind::RegAlias: return "reg_alias";
    case AdapterKind::ReturnAddressMap: return "return_address_map";
    default: return "none";
    }
}

void reset_runtime_cache() noexcept {
#ifdef _WIN32
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.active_thunks.clear();
#endif
}

std::uintptr_t ensure_call_thunk(const AdapterRecord& ad, std::uintptr_t target_addr, const char* old_name,
                                 const char* target_name, std::string& err) {
    if (!is_supported_function_kind(ad.kind)) {
        err = std::string("adapter kind ") + kind_label(ad.kind) + " does not provide a callable function thunk";
        return 0;
    }
#ifdef _WIN32
    if (!target_addr) {
        err = "adapter target address is null";
        return 0;
    }
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.call_by_id.find(ad.id);
    if (it != st.call_by_id.end() && same_shape(st.thunks[it->second].rec, ad)) {
        auto& ctx = st.thunks[it->second];
        ctx.target_addr.store(target_addr, std::memory_order_release);
        st.active_thunks[ctx.code_start] = ThunkLookup{ad.id, ad.target_id, target_addr, ad};
        return ctx.code_start;
    }

    st.thunks.emplace_back();
    ThunkCtx& ctx = st.thunks.back();
    ctx.role = ThunkRole::CallThunk;
    ctx.rec = ad;
    ctx.target_addr.store(target_addr, std::memory_order_release);
    ctx.label = format_label(old_name, target_name, ad.kind, "call");
    if (!alloc_and_emit_locked(st, ctx, err)) {
        st.thunks.pop_back();
        return 0;
    }
    const std::size_t idx = st.thunks.size() - 1;
    st.call_by_id[ad.id] = idx;
    st.active_thunks[ctx.code_start] = ThunkLookup{ad.id, ad.target_id, target_addr, ad};
    return ctx.code_start;
#else
    (void)target_addr;
    (void)old_name;
    (void)target_name;
    err = "Win64 function contract adapters require Windows";
    return 0;
#endif
}

bool lookup_call_thunk(std::uintptr_t addr, ThunkLookup& out) noexcept {
#ifdef _WIN32
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.active_thunks.find(addr);
    if (it == st.active_thunks.end()) return false;
    out = it->second;
    return true;
#else
    (void)addr;
    (void)out;
    return false;
#endif
}

bool create_hook_wrappers(const AdapterRecord& ad, std::uint64_t entry_tag, void* mod_detour, void* next_entry,
                          const char* old_name, const char* target_name, const char* owner, void*& inbound_out,
                          void*& outbound_out, std::string& err) {
    if (!is_supported_function_kind(ad.kind)) {
        err = std::string("adapter kind ") + kind_label(ad.kind) + " does not provide function hook wrappers";
        return false;
    }
#ifdef _WIN32
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.thunks.emplace_back();
    ThunkCtx& in_ctx = st.thunks.back();
    in_ctx.role = ThunkRole::InboundDetour;
    in_ctx.rec = ad;
    in_ctx.mod_detour = mod_detour;
    in_ctx.next_entry = next_entry;
    in_ctx.entry_tag = entry_tag;
    in_ctx.label = format_label(old_name, target_name, ad.kind, owner);
    if (!alloc_and_emit_locked(st, in_ctx, err)) {
        st.thunks.pop_back();
        return false;
    }

    st.thunks.emplace_back();
    ThunkCtx& out_ctx = st.thunks.back();
    out_ctx.role = ThunkRole::OutboundOriginal;
    out_ctx.rec = ad;
    out_ctx.mod_detour = mod_detour;
    out_ctx.next_entry = next_entry;
    out_ctx.entry_tag = entry_tag;
    out_ctx.label = format_label(old_name, target_name, ad.kind, owner) + " (original)";
    if (!alloc_and_emit_locked(st, out_ctx, err)) {
        st.thunks.pop_back();
        return false;
    }

    inbound_out = reinterpret_cast<void*>(in_ctx.code_start);
    outbound_out = reinterpret_cast<void*>(out_ctx.code_start);
    return true;
#else
    (void)entry_tag;
    (void)mod_detour;
    (void)next_entry;
    (void)old_name;
    (void)target_name;
    (void)owner;
    (void)inbound_out;
    (void)outbound_out;
    err = "Win64 function contract adapters require Windows";
    return false;
#endif
}

bool build_mid_projection(const AdapterRecord& ad, RegProjection& out, std::string& err) {
    out = {};
    if (ad.kind == AdapterKind::InsertArg) {
        if (ad.old_arity > 3 || ad.param_a > 3) {
            err = "mid hook on insert_arg with stack arguments is not supported";
            return false;
        }
        // Win64 integer/pointer arg register codes in order: RCX(1), RDX(2), R8(8), R9(9).
        static constexpr std::uint8_t kWin64ArgGpr[4] = {1, 2, 8, 9};
        for (std::uint8_t old_i = ad.param_a; old_i < ad.old_arity; ++old_i) {
            const std::uint8_t new_i = static_cast<std::uint8_t>(old_i + 1);
            out.old_regs[out.count] = kWin64ArgGpr[old_i];
            out.new_regs[out.count] = kWin64ArgGpr[new_i];
            ++out.count;
        }
        return true;
    }
    if (ad.kind == AdapterKind::MoveArg) {
        if (ad.old_arity > 4) {
            err = "mid hook on move_arg with stack arguments is not supported";
            return false;
        }
        static constexpr std::uint8_t kWin64ArgGpr[4] = {1, 2, 8, 9};
        for (std::uint8_t old_i = 0; old_i < ad.old_arity; ++old_i) {
            out.old_regs[out.count] = kWin64ArgGpr[old_i];
            out.new_regs[out.count] = kWin64ArgGpr[ad.payload[old_i]];
            ++out.count;
        }
        return true;
    }
    if (ad.kind == AdapterKind::RegAlias) {
        out.count = ad.param_a;
        for (std::uint8_t i = 0; i < out.count; ++i) {
            out.old_regs[i] = ad.payload[2 * i];
            out.new_regs[i] = ad.payload[2 * i + 1];
        }
        return true;
    }
    if (ad.kind == AdapterKind::ReturnAddressMap) {
        out.count = ad.param_b;
        for (std::uint8_t i = 0; i < out.count; ++i) {
            out.old_regs[i] = ad.payload[2 * i];
            out.new_regs[i] = ad.payload[2 * i + 1];
        }
        return true;
    }
    err = std::string("mid hook on adapter kind ") + kind_label(ad.kind) + " is not supported";
    return false;
}

bool run_projected_mid_call(cdal_mid_fn fn, void* user, const RegProjection& proj, cdal_context* ctx) {
    if (!proj.count) {
        fn(ctx, user);
        return true;
    }
    const cdal_context incoming = *ctx;
    cdal_context view = incoming;
    cdal_xmm x{};
    std::uintptr_t g = 0;
    std::uint64_t old_mask = 0, new_mask = 0;  // register codes 0..32: rax..r15, xmm0..xmm15, rflags
    for (std::uint8_t i = 0; i < proj.count; ++i) {
        old_mask |= std::uint64_t{1} << (proj.old_regs[i] & 63u);
        new_mask |= std::uint64_t{1} << (proj.new_regs[i] & 63u);
        read_reg(incoming, proj.new_regs[i], x, g);
        write_reg(view, proj.old_regs[i], x, g);
    }
    const cdal_context pre_call = view;
    fn(&view, user);
    // Registers the adapter doesn't rename mean the same on both builds, so a change to one goes
    // straight through. One that now carries a renamed value (r11 for "old r12, new r11") had another
    // meaning on the build the mod was written for: there is nowhere to put that change.
    bool kept_all = true;
    constexpr std::uint8_t kRsp = 4;  // read-only for callbacks, as without an adapter
    for (std::uint8_t code = 0; code <= 32; ++code) {
        const std::uint64_t bit = std::uint64_t{1} << code;
        if (code == kRsp || (old_mask & bit) || !reg_changed(view, pre_call, code)) continue;
        if (new_mask & bit) {
            kept_all = false;
            continue;
        }
        read_reg(view, code, x, g);
        write_reg(*ctx, code, x, g);
    }
    if (view.trampoline_rsp != pre_call.trampoline_rsp) ctx->trampoline_rsp = view.trampoline_rsp;
    if (view.rip != pre_call.rip) ctx->rip = view.rip;
    // Renamed registers: only the ones the callback changed (safe for swap cycles via snapshot comparison).
    for (std::uint8_t i = 0; i < proj.count; ++i) {
        if (reg_changed(view, pre_call, proj.old_regs[i])) {
            read_reg(view, proj.old_regs[i], x, g);
            write_reg(*ctx, proj.new_regs[i], x, g);
        }
    }
    return kept_all;
}

bool verify_code_adapter(const AdapterRecord& ad, std::uintptr_t target_addr, std::size_t max_bytes, std::string& err) {
    if (ad.kind != AdapterKind::ReturnAddressMap) return true;
    if (!target_addr || ad.param_a < 1 || ad.param_a > 15 || max_bytes < ad.param_a) {
        err = "return_address_map target is out of image or too short";
        return false;
    }
    const std::size_t n = std::min<std::size_t>(15, max_bytes);
    std::uint8_t buf[15]{};
    std::memcpy(buf, reinterpret_cast<const void*>(target_addr), n);
    // Restore any original bytes overwritten by CDAL hooks so repeated lookups agree.
    if (const auto hb = cdal_runtime_hooked_bytes()) {
        for (const auto& entry : *hb) {
            const std::uintptr_t h_lo = entry.address;
            const std::uintptr_t h_hi = h_lo + entry.original.size();
            const std::uintptr_t r_lo = target_addr;
            const std::uintptr_t r_hi = target_addr + n;
            const std::uintptr_t ov_lo = std::max(h_lo, r_lo);
            const std::uintptr_t ov_hi = std::min(h_hi, r_hi);
            if (ov_lo < ov_hi) {
                std::memcpy(buf + (ov_lo - r_lo), entry.original.data() + (ov_lo - h_lo), ov_hi - ov_lo);
            }
        }
    }
    ZydisDecoder decoder{};
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
    ZydisDecodedInstruction insn{};
    if (!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&decoder, nullptr, buf, n, &insn))) {
        err = "return_address_map could not decode target instruction";
        return false;
    }
    if (insn.length != ad.param_a) {
        err = "return_address_map expected instruction length " + std::to_string(ad.param_a) +
              ", decoded " + std::to_string(insn.length);
        return false;
    }
    return true;
}

const char* symbolicate_pc(std::uintptr_t pc) noexcept {
#ifdef _WIN32
    const auto& st = state();
    const auto n = st.sym_count.load(std::memory_order_acquire);
    for (std::size_t i = 0; i < n; ++i) {
        if (pc >= st.sym_ranges[i].lo && pc < st.sym_ranges[i].hi) return st.sym_ranges[i].label;
    }
    return nullptr;
#else
    (void)pc;
    return nullptr;
#endif
}

std::size_t tls_frame_depth() noexcept {
#ifdef _WIN32
    std::size_t n = 0;
    for (AdapterTlsFrame* f = t_adapter_head; f; f = f->prev) ++n;
    return n;
#else
    return 0;
#endif
}

}  // namespace cdal::adapters
