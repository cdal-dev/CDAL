// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included inside snapshot_provider. No retained native aliases or locks.
struct CompanionLayout {
    uintptr_t clan = 0, vtable = 0;
    companions::Layout fields{};
    std::string refusal;
};

// Reads the offsets an ID stands for. Call it once every ID is known to have a stored value.
struct CompanionField { uint32_t id; uintptr_t* offset; };
bool companion_offsets(std::initializer_list<CompanionField> fields) {
    for (const auto& f : fields) {
        uint64_t v = 0;
        if (cdal_value(f.id, &v) != CDAL_OK || !v || v >= 0x1000) return false;
        *f.offset = static_cast<uintptr_t>(v);
    }
    return true;
}

CompanionLayout verify_companion_layout() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{
        WorldSystem::sInstance, WorldSystem::ActorManager, ClientActorManager::ControlledActor,
        ClientActorManager::FindActorScope, ClientActorScope::Release, ReadLockScope::Acquire,
        Actor::Key, Actor::Components, ActorComponents::MercenaryClan, ActorComponents::Status,
        CommonStatusActorComponent::CharacterInfoRow, CharacterInfoManager::sInstance,
        CharacterInfoManager::sEmptyRow, pa::CharacterInfoManager::vftable,
        DefinitionTable::Capacity, DefinitionTable::RowEntries, DefinitionEntry::Row,
        DefinitionEntry::InternalName, DefinitionRow::Key, CharacterStaticStatus::Lookup,
        pa::ClientNormalInGameActor::vftable, pa::ClientChildOnlyInGameActor::vftable,
        pa::ClientMercenaryClanActorComponent::vftable, OwnedMercenaryRecord::SummonTag,
        MercenaryClan::FindMainByGroup, MercenaryAccompanyData::ReadBinary, Unclassified::WhiteCrowCompanionFunctionP,
        ConditionData_CheckAccompanyType::Evaluate, ConditionData_CheckAccompanyTypeFixed::Evaluate,
        ConditionData_CheckIsFocusActorOwnerMercenary::Evaluate,
        ConditionData_CheckMercenaryOccupationState::Evaluate,
        MercenaryClan::OwnedRecords, MercenaryClan::AccompanyRecords, MercenaryClan::PendingCalls,
        OwnedMercenaryRecord::CharacterRow, OwnedMercenaryRecord::MercenaryNo, OwnedMercenaryRecord::ActorKey,
        OwnedMercenaryRecord::OccupationFlags, ActorComponents::Mercenary, MercenaryActorComponent::OwnerKey,
        MercenaryActorComponent::MercenaryNo, MercenaryAccompanyData::ActorKey,
        MercenaryAccompanyData::AccompanyType, MercenaryAccompanyData::MercenaryNo,
        MercenaryAccompanyData::IsAccompanyTypeFixed, MercenaryAccompanyData::Stride
    };
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    const auto refuse = [&](std::string reason) {
        report_cdal_feature_ids("BSX.Lua", "CompanionRoster", false, reason.c_str(), ids, count);
        CompanionLayout off;
        off.refusal = std::move(reason);
        return off;
    };
    char missing[1024]{};
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        return refuse(std::string(cdal_build_name()) + ": " + (missing[0] ? missing : cdal_last_error()));
    for (auto id : ids) if (!cdal_build_supports(id, 0))
        return refuse("companion reads require stored IDs");
    CompanionLayout out;
    auto& f = out.fields;
    out.vtable = cdal_address(pa::ClientMercenaryClanActorComponent::vftable);
    if (!out.vtable || !state.has_char_row_off || !companion_offsets({
            {ActorComponents::MercenaryClan, &out.clan}, {MercenaryClan::OwnedRecords, &f.owned},
            {MercenaryClan::AccompanyRecords, &f.active}, {MercenaryClan::PendingCalls, &f.called},
            {OwnedMercenaryRecord::CharacterRow, &f.row}, {OwnedMercenaryRecord::MercenaryNo, &f.number},
            {OwnedMercenaryRecord::ActorKey, &f.actor_key}, {OwnedMercenaryRecord::OccupationFlags, &f.occupation},
            {OwnedMercenaryRecord::SummonTag, &f.summon_tag}, {ActorComponents::Mercenary, &f.member_component},
            {MercenaryActorComponent::OwnerKey, &f.member_owner}, {MercenaryActorComponent::MercenaryNo, &f.member_number},
            {MercenaryAccompanyData::ActorKey, &f.party_actor}, {MercenaryAccompanyData::AccompanyType, &f.party_type},
            {MercenaryAccompanyData::MercenaryNo, &f.party_number},
            {MercenaryAccompanyData::IsAccompanyTypeFixed, &f.party_fixed},
            {MercenaryAccompanyData::Stride, &f.party_stride}}) || !f.valid())
        return refuse("unrecognized clan layout");
    report_cdal_feature_ids("BSX.Lua", "CompanionRoster", true, "", ids, count);
    return out;
}

// The roster gate runs first. An unavailable operation reader must not disable
// actor, membership or support reads. Returns the field's offset, 0 when it's off.
uintptr_t verify_operation_layout() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{
        pa::ClientMercenaryClanActorComponent::Slot26, FactionNodeInfoManager::sInstance,
        OwnedMercenaryMap::FindByMercenaryNo, ConditionData_CheckMercenaryOccupationState::Evaluate,
        OwnedMercenaryRecord::OperationNode
    };
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    char missing[512]{};
    bool ok = cdal_require(ids, count, missing, sizeof missing) == CDAL_OK;
    for (auto id : ids) ok = ok && cdal_build_supports(id, 0);
    uintptr_t node = 0;
    ok = ok && companion_offsets({{OwnedMercenaryRecord::OperationNode, &node}}) && !(node & 1);
    report_cdal_feature_ids("BSX.Lua", "CompanionOperation", ok,
        ok ? "" : (missing[0] ? missing : "operation reads require stored IDs"), ids, count);
    return ok ? node : 0;
}

// The parent reader already checked the controlled clan. Gate the separate
// registration array independently of the party reader. Returns its offset, 0 when it's off.
uintptr_t verify_support_layout() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{
        ConditionData_IsHyosiMercenary::Evaluate, ConditionData_CanAddHyosi::Evaluate,
        MercenaryClan::CombatSupport
    };
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    char missing[512]{};
    bool ok = cdal_require(ids, count, missing, sizeof missing) == CDAL_OK;
    for (auto id : ids) ok = ok && cdal_build_supports(id, 0);
    uintptr_t list = 0;
    ok = ok && companion_offsets({{MercenaryClan::CombatSupport, &list}}) && !(list & 7);
    report_cdal_feature_ids("BSX.Lua", "CompanionSupport", ok,
        ok ? "" : (missing[0] ? missing : "combat support reads require stored IDs"), ids, count);
    return ok ? list : 0;
}

// Separate optional features. The parent gate already checked actor scope,
// component table and identity. Neither reader installs a hook or calls game AI.
companions::activity::AiLayout verify_companion_ai() {
    using namespace cdal::ids;
    constexpr uint32_t ids[]{ActorComponents::Ai, pa::ClientAiActorComponent::vftable,
                            ClientAiActorComponent::EnqueueEvent};
    constexpr auto count = static_cast<uint32_t>(std::size(ids));
    char why[512]{};
    const auto* name = cdal_build_name();
    bool ok = companions::client_ai_checked(name) && cdal_require(ids, count, why, sizeof why) == CDAL_OK;
    for (auto id : ids) ok = ok && cdal_build_supports(id, 0);
    uint64_t offset = 0;
    companions::activity::AiLayout spec{};
    if (ok && cdal_value(ActorComponents::Ai, &offset) == CDAL_OK && offset == 0x58)
        spec = {offset, cdal_address(pa::ClientAiActorComponent::vftable),
                cdal_address(ClientAiActorComponent::EnqueueEvent)};
    ok = spec.table && spec.enqueue;
    report_cdal_feature_ids("BSX.Lua", "CompanionClientAI", ok,
        ok ? "" : (why[0] ? why : "client AI layout unavailable for this build"), ids, count);
    return ok ? spec : companions::activity::AiLayout{};
}

bool verify_companion_formation() {
    constexpr uint32_t ids[]{cdal::ids::Actor::AcquirePartyScope};
    char why[512]{};
    const bool ok = cdal_require(ids, 1, why, sizeof why) == CDAL_OK && cdal_build_supports(ids[0], 0);
    report_cdal_feature_ids("BSX.Lua", "CompanionFormation", ok,
        ok ? "" : (why[0] ? why : "party component layout unavailable"), ids, 1);
    return ok;
}

// The add routine compares the first dword of the resolved definition.
// Read already cached rows only, after leaving the actor scope. No lazy loads.
template<class Read>
void companion_definition_keys(companions::Snapshot& out, Read read) noexcept {
    if (!state.has_char_name_lookup || !state.def_stride) return;
    uintptr_t table = 0, vt = 0, rows = 0, empty = 0;
    uint32_t cap = 0;
    if (!read(state.addr_char_table, table) || !table || !read(table, vt) || vt != state.vt_char_mgr ||
        !read(table + state.off_def_capacity, cap) || !cap || cap > UINT16_MAX ||
        !read(table + state.off_def_dir, rows) || !rows || !read(state.addr_char_empty, empty) || !empty) return;
    for (uint32_t i = 0; i < out.count; ++i) {
        auto& e = out.entries[i];
        if (e.character_row >= cap) continue;
        const auto ptr = rows + e.character_row * state.def_stride + state.off_def_row;
        uintptr_t row = 0, confirm = 0;
        uint32_t key = 0;
        if (ptr >= rows && read(ptr, row) && row && row != empty && read(row + state.off_def_row_key, key) &&
            key != UINT32_MAX && read(ptr, confirm) && confirm == row) e.character_key = key;
    }
    uintptr_t after = 0;
    if (!read(state.addr_char_table, after) || after != table || !read(table + state.off_def_dir, after) || after != rows)
        for (uint32_t i = 0; i < out.count; ++i) out.entries[i].character_key = 0;
}

bool copy_companions(uint32_t selected, companions::Snapshot& out, companions::RosterDetails* details,
                     std::string& error, bool observe, bool* fault = nullptr) {
    using namespace companions;
    const auto generation = companion_trace::probe.generation.load();
    if (!state.initialized || !cdal_build_matched()) { error = "exact snapshot build required"; return false; }
    static const CompanionLayout spec = verify_companion_layout();
    if (!spec.vtable) { error = spec.refusal; return false; }
    static const Layout fields = [] {
        auto f = spec.fields;
        f.support = verify_support_layout();
        f.operation_node = verify_operation_layout();
        return f;
    }();
    uintptr_t manager = 0, expected = 0, target = 0;
    uint64_t tick = 0;
    {
        SrwSharedGuard guard(state.lock, !observe);
        if (!guard.lock) { error = "actor snapshot busy"; return false; }
        const auto& buf = state.latest;
        manager = buf.manager;
        expected = buf.controlled;
        out.owner_key = buf.controlled_key;
        out.sequence = buf.sequence;
        tick = buf.tick_ms;
        if (selected) for (uint32_t i = 0; i < buf.copied_count; ++i)
            if (buf.actors[i].key == selected) { target = buf.actors[i].address; break; }
    }
    if (!out.owner_key || !expected || GetTickCount64() - tick > 250 || !live_manager_matches(manager)) {
        error = "companion snapshot stale or unavailable"; return false;
    }
    auto read = [](uintptr_t p, auto& v) noexcept {
        return seh_copy(&v, reinterpret_cast<const void*>(p), sizeof v);
    };
    const auto components = [&](uintptr_t a, uint32_t key, uintptr_t& comp) noexcept {
        uintptr_t vt = 0;
        uint32_t live = 0;
        return read(a, vt) && vt && (vt == state.vt_client_normal || vt == state.vt_client_child) &&
            read(a + state.off_actor_key, live) && live == key &&
            read(a + state.off_actor_components, comp) && comp;
    };
    const bool inspect = observe && selected && details && details->inspect;
    activity::AiLayout ai_layout{};
    bool formation = false;
    if (inspect) {
        static const auto ai_spec = verify_companion_ai();
        static const bool party_ok = verify_companion_formation();
        ai_layout = ai_spec;
        formation = party_ok;
    }
    Selection t{};
    if (selected) {
        t.key = selected;
        if (!target || target == expected) { error = "selected actor unavailable in this snapshot"; return false; }
        const char* stage = "selected actor unavailable";
        const auto result = seh_with_actor(manager, selected, target, [&](uintptr_t a) noexcept {
            uintptr_t c = 0, member = 0, info = 0;
            if (!components(a, selected, c)) return StatErr::ScopeUnavailable;
            stage = "selected actor has no matching mercenary component";
            if (!read(c + fields.member_component, member) || !member || !read(member + 8, info) || info != a)
                return StatErr::ScopeUnavailable;
            stage = "selected mercenary has no valid hire number";
            if (!read(member + fields.member_number, t.number) || !valid_number(t.number)) return StatErr::ScopeUnavailable;
            stage = "selected mercenary belongs to another or unknown owner";
            if (!read(member + fields.member_owner, t.owner) || t.owner != out.owner_key) return StatErr::ScopeUnavailable;
            stage = "selected character row unavailable";
            if (!read(c + state.off_comp_status, info) || !info || !read(info + state.off_status_char_row, t.row))
                return StatErr::ScopeUnavailable;
            if (inspect) {
                if (ai_layout.table) details->ai = activity::read_ai(a, c, ai_layout, read);
                if (formation) details->formation = activity::read_formation(a, c, read);
            }
            return StatErr::Ok;
        }, true);
        if (result != StatErr::Ok) {
            if (fault && result == StatErr::Fault) *fault = true;
            error = result == StatErr::LockBusy ? "selected actor busy" : stage;
            return false;
        }
    }
    const char* why = "controlled actor unavailable";
    const auto result = seh_with_actor(manager, out.owner_key, expected, [&](uintptr_t a) noexcept {
        uintptr_t c = 0, clan = 0, owner = 0, vt = 0, ctrl = 0;
        if (!components(a, out.owner_key, c) || !read(manager + state.off_mgr_controlled, ctrl) ||
            ctrl != a) return StatErr::ScopeUnavailable;
        why = "controlled clan or owner mismatch";
        if (!read(c + spec.clan, clan) || !clan || !read(clan, vt) || vt != spec.vtable ||
            !read(clan + 8, owner) || owner != a) return StatErr::ScopeUnavailable;
        if (!copy_clan(clan, fields, out, read, &why, details ? &details->called : nullptr,
                       details && fields.operation_node ? &details->operations : nullptr))
            return StatErr::ScopeUnavailable;
        if (details && fields.support) copy_support(clan, out, details->support, read, fields);
        why = "controlled actor changed";
        return read(manager + state.off_mgr_controlled, ctrl) && ctrl == a ? StatErr::Ok : StatErr::ScopeUnavailable;
    }, true);
    if (result != StatErr::Ok) {
        if (fault && result == StatErr::Fault) *fault = true;
        error = result == StatErr::LockBusy ? "clan read lock busy" : why;
        return false;
    }
    companion_definition_keys(out, read);
    if (!live_manager_matches(manager) || GetTickCount64() - tick > 250) {
        error = "companion snapshot changed"; return false;
    }
    if (selected && !select(out, t)) { error = "actor is not an unambiguous owned hire"; return false; }
    // Both actor read scopes have ended. Only copy numeric identities for diagnostics.
    if (observe) companion_trace::note_snapshot(out, details, selected, generation);
    return true;
}

bool read_companions(void*, uint32_t selected, companions::Snapshot& out, companions::RosterDetails* details,
                     std::string& error) {
    return copy_companions(selected, out, details, error, true);
}
