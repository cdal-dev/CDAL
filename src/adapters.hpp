#pragma once

#include "cdal/cdal.hpp"
#include "cdal/hooks.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace cdal::adapters {

struct ThunkLookup {
    std::uint32_t old_id = 0;
    std::uint32_t target_id = 0;
    std::uintptr_t target_addr = 0;
    AdapterRecord record{};
};

struct RegProjection {
    std::uint8_t count = 0;
    std::uint8_t old_regs[8]{};
    std::uint8_t new_regs[8]{};
    bool operator==(const RegProjection& o) const noexcept {
        return count == o.count && std::memcmp(old_regs, o.old_regs, sizeof old_regs) == 0 &&
               std::memcmp(new_regs, o.new_regs, sizeof new_regs) == 0;
    }
};

// Clear active call-thunk -> target mappings when cdal_init() reloads a database.
void reset_runtime_cache() noexcept;

// Get or lazily allocate the executable call thunk for a function adapter.
// Returns 0 and sets `err` on failure.
std::uintptr_t ensure_call_thunk(const AdapterRecord& ad, std::uintptr_t target_addr, const char* old_name,
                                 const char* target_name, std::string& err);

// Look up a call thunk previously returned by ensure_call_thunk().
bool lookup_call_thunk(std::uintptr_t addr, ThunkLookup& out) noexcept;

// Allocate process-lifetime inbound + outbound FunctionHook wrappers for an adapted entry.
bool create_hook_wrappers(const AdapterRecord& ad, std::uint64_t entry_tag, void* mod_detour, void* next_entry,
                          const char* old_name, const char* target_name, const char* owner, void*& inbound_out,
                          void*& outbound_out, std::string& err);

// Build register projection for cdal_hook_mid_id on an adapted ID.
// Returns false and sets `err` when mid hooks are unsupported on that adapter.
bool build_mid_projection(const AdapterRecord& ad, RegProjection& out, std::string& err);

// Snapshot/project `cdal_context` around a mid-hook callback and write back what the callback changed: renamed
// registers to their new place, every other register, rflags, rip and trampoline_rsp as they are. False if it
// changed a register that now carries a renamed value, whose change has no place on this build and is dropped.
bool run_projected_mid_call(cdal_mid_fn fn, void* user, const RegProjection& proj, cdal_context* ctx);

// Validate code adapter invariants against the resolved target address (always succeeds for non-code adapters).
bool verify_code_adapter(const AdapterRecord& ad, std::uintptr_t target_addr, std::size_t max_bytes, std::string& err);

// Lock-free symbolication of an instruction pointer inside any generated adapter call thunk or wrapper.
const char* symbolicate_pc(std::uintptr_t pc) noexcept;

// Human-readable name for AdapterKind in logs and diagnostics.
const char* kind_label(AdapterKind k) noexcept;

// Current thread's active adapter TLS frame count (diagnostics/testing).
std::size_t tls_frame_depth() noexcept;

}  // namespace cdal::adapters
