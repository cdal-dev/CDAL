// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// The number form always means an actor key. Hire numbers are exact decimal strings.
bool companion_key(lua_State* L, int index, uint32_t& key) {
    if (lua_type(L, index) != LUA_TNUMBER) return false;
    const auto value = lua_tonumber(L, index);
    if (!(value >= 1 && value <= UINT32_MAX && value == std::floor(value))) return false;
    key = static_cast<uint32_t>(value);
    return true;
}

bool companion_selector(lua_State* L, uint32_t& key, uint64_t& number) {
    if (lua_gettop(L) != 1) return false;
    if (lua_type(L, 1) == LUA_TSTRING)
        return parse_u64_id_arg(L, 1, number) && companions::valid_number(number);
    return companion_key(L, 1, key);
}

void push_hire_number(lua_State* L, uint64_t number) {
    char digits[24]{};
    std::snprintf(digits, sizeof digits, "%llu", static_cast<unsigned long long>(number));
    lua_pushstring(L, digits);
}

void companion_number(lua_State* L, uint64_t number) {
    if (!companions::valid_number(number)) return;
    push_hire_number(L, number);
    lua_setfield(L, -2, "mercenary_no");
}

// BSX.Companions/2 status plus the optional operation observation from the
// same snapshot. Keep the public C status structure unchanged.
void push_companion(lua_State* L, const companions::HireStatus& st, bool single, companions::OperationNode operation) {
    lua_createtable(L, 0, 24);
    companion_number(L, st.mercenary_no);
    number_field(L, "owner_key", st.owner_key);
    number_field(L, "character_row", st.character_row);
    if (st.character_key) number_field(L, "character_key", st.character_key);
    number_field(L, "actor_key", st.actor_key);
    number_field(L, "active_actor_key", st.active_actor_key);
    number_field(L, "summon_tag", st.summon_tag);
    number_field(L, "occupation_mask", st.occupation_mask);
    lua_pushboolean(L, (st.occupation_mask & 8u) != 0); lua_setfield(L, -2, "operation_flag");
    lua_pushstring(L, !operation.known ? "unknown" : operation.node == UINT16_MAX ? "unset" : "recorded");
    lua_setfield(L, -2, "operation_node_state");
    if (operation.known && operation.node != UINT16_MAX) number_field(L, "operation_node_row", operation.node);
    const bool verified = st.actor_state == BSX_COMPANION_ACTOR_VERIFIED;
    lua_pushboolean(L, verified); lua_setfield(L, -2, "actor_verified");
    lua_pushstring(L, verified ? "verified" :
        st.actor_state == BSX_COMPANION_ACTOR_UNLOADED ? "unloaded" : "unverified");
    lua_setfield(L, -2, "actor_state");
    const bool member = st.membership == BSX_COMPANION_ACCOMPANYING;
    lua_pushstring(L, member ? "accompanying" :
        st.membership == BSX_COMPANION_NOT_ACCOMPANYING ? "not_accompanying" : "unknown");
    lua_setfield(L, -2, "membership");
    if (st.membership != BSX_COMPANION_MEMBERSHIP_UNKNOWN) {
        lua_pushboolean(L, member); lua_setfield(L, -2, "accompanying");
        if (member) {
            number_field(L, "accompany_type", st.accompany_type);
            lua_pushboolean(L, st.fixed); lua_setfield(L, -2, "fixed");
        }
    }
    lua_pushboolean(L, st.support_known); lua_setfield(L, -2, "support_known");
    if (st.support_known) {
        lua_pushboolean(L, st.support_registered); lua_setfield(L, -2, "support_registered");
    }
    lua_pushboolean(L, st.assignment_known); lua_setfield(L, -2, "assignment_known");
    if (st.assignment_known) {
        number_field(L, "assignment", st.assignment);
        lua_pushboolean(L, st.eligible); lua_setfield(L, -2, "eligible");
    }
    if (single) {
        number_field(L, "called_count", st.called_count);
        number_field(L, "sequence", static_cast<double>(st.sequence));
    }
}

int companion_one(lua_State* L, bool membership_only) {
    auto& s = script(L);
    uint32_t key = 0;
    uint64_t number = 0;
    if (!companion_selector(L, key, number)) return failure(L, "expected actor key or decimal hire number");
    std::string error;
    if (membership_only) {
        companions::Snapshot snap{};
        const companions::Entry* entry = nullptr;
        bsx_result result;
        {
            Watchdog::HostPause pause(s.owner.watchdog);
            result = s.owner.companion_select(key, number, 0, snap, nullptr, entry, error);
        }
        if (result != BSX_OK || !entry) return failure(L, error.c_str());
        if (!entry->membership_known) return failure(L, "companion membership unknown");
        lua_pushboolean(L, entry->accompanying);
        return 1;
    }
    companions::HireStatus st{};
    companions::OperationNode operation{};
    bsx_result result;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        result = s.owner.companion_status(key, number, 0, st, error, &operation);
    }
    if (result != BSX_OK) return failure(L, error.c_str());
    push_companion(L, st, true, operation);
    return 1;
}

const char* companion_activity(uint8_t kind) noexcept {
    switch (kind) {
    case BSX_COMPANION_ACTIVITY_WAIT: return "wait";
    case BSX_COMPANION_ACTIVITY_PATH_CHECK: return "path_check";
    case BSX_COMPANION_ACTIVITY_PATH_START: return "path_start";
    case BSX_COMPANION_ACTIVITY_PATH_MOVE: return "path_move";
    case BSX_COMPANION_ACTIVITY_PATH_FAILURE: return "path_failure";
    case BSX_COMPANION_ACTIVITY_GREETING: return "greeting";
    case BSX_COMPANION_ACTIVITY_DIALOGUE: return "dialogue";
    case BSX_COMPANION_ACTIVITY_OTHER: return "other";
    default: return nullptr;
    }
}

int companion_inspect(lua_State* L) {
    auto& s = script(L);
    uint32_t key = 0, owner = 0;
    uint64_t number = 0;
    if (lua_gettop(L) != 3 || !companion_key(L, 1, key) || lua_type(L, 2) != LUA_TSTRING ||
        !parse_u64_id_arg(L, 2, number) || !companions::valid_number(number) || !companion_key(L, 3, owner))
        return failure(L, "expected actor key, decimal hire number and owner key");
    bsx_companion_inspection_v3 sample{};
    std::string error;
    bsx_result result;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        result = s.owner.companion_inspect(key, number, owner, sample, error);
    }
    if (result != BSX_OK) return failure(L, error.c_str());
    push_companion(L, sample.status, true, {sample.operation_node, sample.operation_known != 0});
    const auto& ai = sample.ai;
    if (ai.profile_key) {
        lua_createtable(L, 0, 8);
        number_field(L, "profile_key", ai.profile_key);
        number_field(L, "package_key", ai.package_key);
        number_field(L, "state_key", ai.state_key);
        if (const char* label = companion_activity(ai.activity)) {
            lua_pushstring(L, label); lua_setfield(L, -2, "activity");
        }
        lua_pushboolean(L, ai.fallback); lua_setfield(L, -2, "fallback");
        if (ai.previous_package_key && ai.previous_state_key) {
            number_field(L, "previous_package_key", ai.previous_package_key);
            number_field(L, "previous_state_key", ai.previous_state_key);
            if (const char* label = companion_activity(ai.previous_activity)) {
                lua_pushstring(L, label); lua_setfield(L, -2, "previous_activity");
            }
        }
        lua_setfield(L, -2, "ai");
    }
    const auto& f = sample.formation;
    if (f.known) {
        lua_createtable(L, 0, 3);
        number_field(L, "occupied_mask", f.occupied_mask);
        if (f.target_key) {
            number_field(L, "target_key", f.target_key);
            lua_pushboolean(L, f.target_key == owner); lua_setfield(L, -2, "matches_owner");
        }
        lua_setfield(L, -2, "formation");
    }
    return 1;
}

int companion_list(lua_State* L) {
    auto& s = script(L);
    if (lua_gettop(L)) return failure(L, "list takes no arguments");
    companions::Snapshot snap{};
    companions::RosterDetails details{};
    std::string error;
    bool ok;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        ok = s.owner.companion_snapshot(0, snap, error, &details);
    }
    if (!ok) return failure(L, error.c_str());
    lua_createtable(L, static_cast<int>(snap.count), 6);
    number_field(L, "owner_key", snap.owner_key);
    number_field(L, "called_count", snap.called_count);
    const auto& support = details.support;
    const bool support_known = companions::support_verified(snap, support);
    if (support_known) {
        lua_createtable(L, static_cast<int>(support.count), 0);
        for (uint32_t i = 0; i < support.count; ++i) {
            push_hire_number(L, support.numbers[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        lua_setfield(L, -2, "support_hires");
    }
    const auto& called = details.called;
    if (called.known && snap.called_count <= BSX_COMPANIONS_ACTIVE_MAX) {
        lua_createtable(L, static_cast<int>(snap.called_count), 0);
        for (uint32_t i = 0; i < snap.called_count; ++i) {
            lua_pushnumber(L, called.keys[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        lua_setfield(L, -2, "called_keys");
    }
    number_field(L, "sequence", static_cast<double>(snap.sequence));
    for (uint32_t i = 0; i < snap.count; ++i) {
        companions::HireStatus st{};
        companions::describe_hire(snap, snap.entries[i], support_known ? &support : nullptr, 0, st);
        push_companion(L, st, false, details.operations.count == snap.count ?
                       details.operations.at(i) : companions::OperationNode{});
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_createtable(L, static_cast<int>(snap.active_count), 0);
    for (uint32_t i = 0; i < snap.active_count; ++i) {
        const auto& m = snap.active[i];
        lua_createtable(L, 0, 5);
        companion_number(L, m.mercenary_no);
        number_field(L, "actor_key", m.actor_key);
        number_field(L, "character_row", m.character_row);
        number_field(L, "accompany_type", m.accompany_type);
        lua_pushboolean(L, m.fixed); lua_setfield(L, -2, "fixed");
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_setfield(L, -2, "active");
    return 1;
}

enum class CompanionRead { List, Get, Membership };
template<CompanionRead op>
int companion_read(lua_State* L) {
    if constexpr (op == CompanionRead::List) return companion_list(L);
    else return companion_one(L, op == CompanionRead::Membership);
}

template<uint32_t command>
int companion_command(lua_State* L) {
    auto& s = script(L);
    uint32_t key = 0, ticket = 0;
    uint64_t number = 0;
    if (!companion_selector(L, key, number) || (!key && command != BSX_COMPANION_RELEASE))
        return failure(L, "expected a live actor key or, for release, a decimal hire number");
    if (s.console || !s.spawn_owner) return failure(L, "requires a loaded Changes script");
    if (const auto why = server_command_gate(s, "companion commands require ServerCommands=1")) return failure(L, why);
    std::string error;
    bool ok;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        ok = s.owner.companion_request(s.spawn_owner, command, key, number, ticket, error);
    }
    if (!ok) return failure(L, error.c_str());
    lua_pushnumber(L, ticket);
    return 1;
}

int companion_result(lua_State* L) {
    auto& s = script(L);
    uint32_t ticket = 0, state = 0;
    uint64_t unused = 0;
    if (!companion_selector(L, ticket, unused) || !ticket) return failure(L, "expected a companion ticket");
    std::string error;
    bool ok;
    {
        Watchdog::HostPause pause(s.owner.watchdog);
        ok = s.owner.companion_result(s.spawn_owner, ticket, state, error);
    }
    if (!ok) return failure(L, error.c_str());
    switch (state) {
    case BSX_COMPANION_PENDING: lua_pushliteral(L, "pending"); break;
    case BSX_COMPANION_OBSERVED: lua_pushliteral(L, "observed"); break;
    case BSX_COMPANION_EXPIRED: lua_pushliteral(L, "expired"); break;
    case BSX_COMPANION_RELEASED_UNCONFIRMED: lua_pushliteral(L, "released_unconfirmed"); break;
    default: lua_pushliteral(L, "rejected"); break;
    }
    return 1;
}

int companion_trace(lua_State* L) {
    auto& r = script(L).owner;
    if (lua_gettop(L) > 1 || (lua_gettop(L) && !lua_isboolean(L, 1)))
        return failure(L, "trace accepts an optional diagnostic logging flag");
    const bool diagnostics = lua_toboolean(L, 1) != 0;
    // Before anything else: no observer is installed on the game unless the player asked for it.
    if (!r.limits.companion_trace)
        return failure(L, "companion trace is off; set CompanionTrace=1 under [Lua] in BSX.Lua.dll.ini and restart the game");
    if (!r.limits.snapshot_provider || (r.requirements.install_snapshot && !r.snapshot_hook_ready) || !r.world_ready.load() ||
        !r.requirements.exact_build || !r.requirements.exact_build(r.requirements.user) ||
        std::this_thread::get_id() != r.game_thread || !r.requirements.companion_trace)
        return failure(L, "companion trace requires live snapshots on FRAME");
    const auto epoch = r.world_epoch.load();
    companions::Trace trace{};
    std::string error;
    bool ok;
    {
        Watchdog::HostPause pause(r.watchdog);
        ok = r.requirements.companion_trace(r.requirements.user, diagnostics, trace, error);
    }
    if (!ok) return failure(L, error.c_str());
    if (epoch != r.world_epoch.load() || !r.world_ready.load()) return failure(L, "world changed");
    const auto push = [&](const char* name, const companions::Observation& event) {
        if (!event.sequence || event.count > BSX_COMPANIONS_ACTIVE_MAX) return;
        lua_createtable(L, static_cast<int>(event.count), 5);
        number_field(L, "sequence", event.sequence);
        number_field(L, "owner_key", event.owner);
        number_field(L, "thread", event.thread);
        number_field(L, "mode", event.mode);
        lua_pushboolean(L, event.server); lua_setfield(L, -2, "server");
        for (uint32_t i = 0; i < event.count; ++i) {
            lua_createtable(L, 0, 2);
            number_field(L, "character_row", event.rows[i]);
            number_field(L, "raw_type", event.types[i]);
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        lua_setfield(L, -2, name);
    };
    lua_newtable(L);
    push("add", trace.add);
    push("remove", trace.remove);
    return 1;
}

void bind_companions(lua_State* L) {
    lua_newtable(L);
    lua_pushcfunction(L, companion_read<CompanionRead::List>); lua_setfield(L, -2, "list");
    lua_pushcfunction(L, companion_inspect); lua_setfield(L, -2, "inspect");
    lua_pushcfunction(L, companion_trace); lua_setfield(L, -2, "trace");
    lua_pushcfunction(L, companion_read<CompanionRead::Get>); lua_setfield(L, -2, "get");
    lua_pushcfunction(L, companion_read<CompanionRead::Membership>); lua_setfield(L, -2, "is_accompanying");
    if (script(L).changes_allowed) {
        lua_pushcfunction(L, companion_command<BSX_COMPANION_JOIN>); lua_setfield(L, -2, "join");
        lua_pushcfunction(L, companion_command<BSX_COMPANION_STANDBY>); lua_setfield(L, -2, "standby");
        lua_pushcfunction(L, companion_command<BSX_COMPANION_FOLLOW>); lua_setfield(L, -2, "follow");
        lua_pushcfunction(L, companion_command<BSX_COMPANION_RELEASE>); lua_setfield(L, -2, "release");
        lua_pushcfunction(L, companion_result); lua_setfield(L, -2, "result");
    }
    lua_setfield(L, -2, "companions");
}
