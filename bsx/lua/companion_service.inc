// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// The reads check the game thread and the snapshot provider here. Commands use World/1's command gate.
namespace {
bool gate_companion_read(Runtime& r, std::string& reason) noexcept {
    if (!r.limits.snapshot_provider || !r.requirements.snapshot_world) {
        reason = "companion reads require [Lua] SnapshotProvider=1";
        return false;
    }
    const uint32_t gt = r.game_thread_id.load(std::memory_order_acquire);
    if (gt == 0 || GetCurrentThreadId() != gt) {
        reason = "companion reads require the game thread";
        return false;
    }
    if (!r.world_ready.load(std::memory_order_acquire)) {
        reason = "world is not ready";
        return false;
    }
    if (r.requirements.install_snapshot && !r.snapshot_hook_ready) {
        reason = r.snapshot_hook_error.empty() ? "snapshot provider not installed" : r.snapshot_hook_error;
        return false;
    }
    return true;
}
} // namespace

bool Runtime::companion_snapshot(uint32_t selected, companions::Snapshot& out, std::string& error,
                                 companions::RosterDetails* details, bool inspect) {
    const auto epoch = world_epoch.load();
    if (!gate_companion_read(*this, error)) return false;
    if (!requirements.exact_build || !requirements.exact_build(requirements.user) || !requirements.read_companions) {
        error = "companion reader unavailable on this build"; return false;
    }
    out = {};
    out.struct_size = sizeof out;
    if (details) { *details = {}; details->inspect = inspect; }
    if (!requirements.read_companions(requirements.user, selected, out, details, error)) return false;
    if (!out.owner_key || out.count > BSX_COMPANIONS_MAX || out.active_count > BSX_COMPANIONS_ACTIVE_MAX ||
        world_epoch.load() != epoch || !world_ready.load()) {
        error = "invalid or stale companion snapshot"; return false;
    }
    companion_session.observe(out, epoch, GetTickCount64());
    return true;
}

// One snapshot, one selection. Shared by Lua and BSX.Companions/2. Only a
// selection by hire number can report that a valid roster lacks the record.
bsx_result Runtime::companion_select(uint32_t key, uint64_t number, uint32_t owner, companions::Snapshot& s,
                                     companions::RosterDetails* details, const companions::Entry*& entry,
                                     std::string& error, bool inspect) {
    entry = nullptr;
    if ((!key && !number) || (number && !companions::valid_number(number))) {
        error = "expected a live actor key or a valid hire number"; return BSX_E_ARGS;
    }
    if (!companion_snapshot(key, s, error, details, inspect)) {
        if (error.empty()) error = "companion snapshot unavailable";
        return BSX_E_UNAVAILABLE;
    }
    if (owner && owner != s.owner_key) { error = "controlled owner changed"; return BSX_E_UNAVAILABLE; }
    switch (companions::locate_hire(s, key, number, entry)) {
    case companions::Located::Found: return BSX_OK;
    case companions::Located::Ambiguous: error = "ambiguous companion selection"; break;
    case companions::Located::Mismatch: error = "selected actor is not the requested hire"; break;
    default:
        if (!key) { error = "hire not found in controlled clan"; return BSX_E_NOT_FOUND; }
        error = "actor is not an unambiguous owned hire";
        break;
    }
    return BSX_E_UNAVAILABLE;
}

bsx_result Runtime::companion_status(uint32_t key, uint64_t number, uint32_t owner,
                                     companions::HireStatus& out, std::string& error, companions::OperationNode* node,
                                     bsx_companion_inspection_v3* inspection) {
    if (node) *node = {};
    out = {};
    out.struct_size = sizeof out;
    companions::Snapshot s{};
    companions::RosterDetails details{};
    const companions::Entry* entry = nullptr;
    const auto result = companion_select(key, number, owner, s, &details, entry, error, inspection != nullptr);
    if (result == BSX_E_NOT_FOUND) {
        out.owner_key = s.owner_key;
        out.sequence = s.sequence;
        out.mercenary_no = number;
    }
    if (result != BSX_OK || !entry) return result == BSX_OK ? BSX_E_UNAVAILABLE : result;
    if (node && details.operations.count == s.count)
        *node = details.operations.at(static_cast<uint32_t>(entry - s.entries));
    companions::describe_hire(s, *entry, companions::support_verified(s, details.support) ? &details.support : nullptr,
                              key, out);
    if (inspection && out.verified_actor_key == key && key) {
        inspection->ai = details.ai;
        inspection->formation = details.formation;
    }
    return BSX_OK;
}

bsx_result Runtime::companion_inspect(uint32_t key, uint64_t number, uint32_t owner,
                                      bsx_companion_inspection_v3& out, std::string& error) {
    out = {};
    if (!key || !owner || !companions::valid_number(number)) {
        error = "expected actor key, decimal hire number and owner key";
        return BSX_E_ARGS;
    }
    companions::OperationNode node{};
    bsx_companion_inspection_v3 sample{};
    const auto rc = companion_status(key, number, owner, sample.status, error, &node, &sample);
    if (rc != BSX_OK) return rc;
    if (sample.status.verified_actor_key != key) {
        error = "companion actor not verified";
        return BSX_E_UNAVAILABLE;
    }
    sample.struct_size = sizeof sample;
    sample.operation_known = node.known;
    if (node.known) sample.operation_node = node.node;
    out = sample;
    return BSX_OK;
}

bool Runtime::companion_request(uint64_t requester, uint32_t command, uint32_t key, uint64_t number,
                                uint32_t& ticket, std::string& error) {
    ticket = 0;
    const auto epoch = world_epoch.load();
    if (!gate_command(*this, error)) return false;
    if (!requirements.request_companion) {
        error = "live companion commands unavailable until camp eligibility, orders and restoration are verified";
        return false;
    }
    if (movie_depth.load() || in_battle.load()) { error = "companion commands unavailable during a movie or battle"; return false; }
    companions::Snapshot s{};
    companions::RosterDetails details{};
    const bool joining = command == BSX_COMPANION_JOIN;
    if (!companion_snapshot(key, s, error, joining ? &details : nullptr)) return false;
    const companions::Entry* entry = nullptr;
    const auto located = companions::locate_hire(s, key, number, entry);
    if (located == companions::Located::Ambiguous) { error = "ambiguous companion selection"; return false; }
    if (located != companions::Located::Found || !entry || (!key && command != BSX_COMPANION_RELEASE)) {
        error = "selected companion no longer matches"; return false;
    }
    // The operation node and support list can disagree with the flags. Use
    // the same selected snapshot. Never infer either from the other or
    // prevent an existing session from releasing its hire because of them.
    if (joining) {
        if (!companions::support_verified(s, details.support)) {
            error = "combat support registration unavailable"; return false;
        }
        for (uint32_t i = 0; i < details.support.count; ++i)
            if (details.support.numbers[i] == entry->mercenary_no) {
                error = "hire registered for combat support"; return false;
            }
        const auto node = details.operations.at(static_cast<uint32_t>(entry - s.entries));
        if (details.operations.count != s.count || !node.known) {
            error = "operation node unavailable"; return false;
        }
        if (node.node != UINT16_MAX) { error = "hire has an operation node"; return false; }
    }
    const auto send = [&](const companions::Request& req) -> const char* {
        if (world_epoch.load() != epoch || !world_ready.load()) return "world changed";
        if (!requirements.request_companion(requirements.user, req, error)) return "companion request refused";
        return nullptr;
    };
    if (const auto* why = companion_session.submit(s, *entry, command, requester, epoch, GetTickCount64(),
                                                   requirements.companion_orders, send)) {
        if (error.empty()) error = why;
        return false;
    }
    ticket = companion_session.ticket;
    return true;
}

bool Runtime::companion_result(uint64_t requester, uint32_t ticket, uint32_t& status, std::string& error) {
    status = 0;
    companions::Snapshot s{};
    if (!companion_snapshot(0, s, error)) return false;
    if (!ticket || ticket != companion_session.ticket || companion_session.last.requester != requester) {
        error = "unknown companion ticket"; return false;
    }
    status = companion_session.status;
    return true;
}

static bsx_companions_service_v1 make_companions_api(Runtime* r) {
    bsx_companions_service_v1 api{};
    api.struct_size = sizeof api;
    api.api_version = 1;
    api.context = r;
    api.snapshot = [](void* ctx, uint32_t selected, companions::Snapshot* out, char* err, size_t cap) -> bsx_result {
        clear_err(err, cap);
        if (!ctx || !out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
        const auto size = out->struct_size;
        *out = {};
        out->struct_size = size;
        try {
            std::string why;
            companions::Snapshot temp{};
            if (!runtime_from(ctx)->companion_snapshot(selected, temp, why)) {
                write_err(err, cap, why); return BSX_E_UNAVAILABLE;
            }
            *out = temp;
            out->struct_size = size;
            return BSX_OK;
        } catch (...) { write_err(err, cap, "companion snapshot failed"); return BSX_E_UNAVAILABLE; }
    };
    api.request = [](void* ctx, uint32_t caller, uint32_t command, uint32_t key, uint64_t number,
                     uint32_t* ticket, char* err, size_t cap) -> bsx_result {
        clear_err(err, cap);
        if (ticket) *ticket = 0;
        if (!ctx || !caller || !ticket || !companions::valid_number(number) ||
            command < BSX_COMPANION_JOIN || command > BSX_COMPANION_RELEASE) return BSX_E_ARGS;
        try {
            std::string why;
            if (!runtime_from(ctx)->companion_request((UINT64_C(1) << 63) | caller, command, key, number, *ticket, why)) {
                write_err(err, cap, why); return BSX_E_UNAVAILABLE;
            }
            return BSX_OK;
        } catch (...) { write_err(err, cap, "companion command failed"); return BSX_E_UNAVAILABLE; }
    };
    api.result = [](void* ctx, uint32_t caller, uint32_t ticket, uint32_t* status, char* err, size_t cap) -> bsx_result {
        clear_err(err, cap);
        if (status) *status = 0;
        if (!ctx || !caller || !status || !ticket) return BSX_E_ARGS;
        try {
            std::string why;
            if (!runtime_from(ctx)->companion_result((UINT64_C(1) << 63) | caller, ticket, *status, why)) {
                write_err(err, cap, why); return BSX_E_UNAVAILABLE;
            }
            return BSX_OK;
        } catch (...) { write_err(err, cap, "companion receipt failed"); return BSX_E_UNAVAILABLE; }
    };
    return api;
}

// Read-only. Shares the snapshot gates above and never reaches the command gate.
static bsx_companions_service_v2 make_companions_v2_api(Runtime* r) {
    bsx_companions_service_v2 api{};
    api.struct_size = sizeof api;
    api.api_version = 2;
    api.context = r;
    api.status = [](void* ctx, uint32_t owner, uint32_t key, uint64_t number, companions::HireStatus* out,
                    char* err, size_t cap) -> bsx_result {
        clear_err(err, cap);
        if (!ctx || !out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
        const auto size = out->struct_size;
        *out = {};
        out->struct_size = size;
        try {
            std::string why;
            companions::HireStatus temp{};
            const auto result = runtime_from(ctx)->companion_status(key, number, owner, temp, why);
            if (result == BSX_OK || result == BSX_E_NOT_FOUND) {
                *out = temp;
                out->struct_size = size;
            }
            if (result != BSX_OK) write_err(err, cap, why);
            return result;
        } catch (...) { write_err(err, cap, "companion status failed"); return BSX_E_UNAVAILABLE; }
    };
    return api;
}

static bsx_companions_service_v3 make_companions_v3_api(Runtime* r) {
    bsx_companions_service_v3 api{};
    api.struct_size = sizeof api;
    api.api_version = 3;
    api.context = r;
    api.inspect = [](void* ctx, uint32_t owner, uint32_t key, uint64_t number, bsx_companion_inspection_v3* out,
                     char* err, size_t cap) -> bsx_result {
        clear_err(err, cap);
        if (!out || out->struct_size < sizeof(*out)) return BSX_E_ARGS;
        const auto size = out->struct_size;
        *out = {};
        out->struct_size = size;
        if (!ctx) return BSX_E_ARGS;
        try {
            std::string why;
            bsx_companion_inspection_v3 sample{};
            const auto rc = runtime_from(ctx)->companion_inspect(key, number, owner, sample, why);
            if (rc == BSX_OK) { *out = sample; out->struct_size = size; }
            else write_err(err, cap, why);
            return rc;
        } catch (...) { write_err(err, cap, "companion inspection failed"); return BSX_E_UNAVAILABLE; }
    };
    return api;
}
