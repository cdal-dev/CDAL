// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included inside the adapter's anonymous namespace. FRAME only; no native pointer outlives a call.
namespace appearance_api {
namespace al = ::bsx::lua::appearance_live;
namespace sp = snapshot_provider;
using sp::StatErr;

const auto read_game = [](std::uintptr_t at, auto& dest) noexcept {
    return sp::seh_copy(&dest, reinterpret_cast<const void*>(at), sizeof dest);
};

struct Calls {
    al::Layout layout;
    std::uintptr_t names = 0;
    // The game's own path for a whole look, as its answer to the barber uses it.
    std::uintptr_t construct = 0, assign = 0, apply = 0, release = 0;
    std::string look_refusal;
    std::uintptr_t lookup = 0, set_raw = 0, refresh = 0;
    std::string material_refusal;
};

template<std::size_t N>
std::string require_stored(const char* feature, const uint32_t (&ids)[N]) {
    constexpr auto count = static_cast<uint32_t>(N);
    char missing[1024]{};
    std::string why;
    if (cdal_require(ids, count, missing, sizeof missing) != CDAL_OK)
        why = std::string(cdal_build_name()) + ": " + (missing[0] ? missing : cdal_last_error());
    for (auto id : ids) if (why.empty() && !cdal_build_supports(id, 0)) why = "needs stored IDs on an exact build";
    if (!why.empty()) report_cdal_feature_ids("BSX.Lua", feature, false, why.c_str(), ids, count);
    return why;
}

Calls resolve_calls() {
    using namespace cdal::ids;
    Calls c;
    const auto original = [](std::uintptr_t at, std::size_t n) { return cdal::hooks::read_original(at, n); };
    constexpr uint32_t look_ids[]{
        WorldSystem::sInstance, WorldSystem::ActorManager, ClientActorManager::ControlledActor,
        ClientActorManager::FindActorScope, ClientActorScope::Release, ReadLockScope::Acquire,
        Actor::Key, Actor::Components, ActorComponents::Status, ActorComponents::CharacterControl,
        pa::ClientNormalInGameActor::vftable, pa::ClientChildOnlyInGameActor::vftable,
        pa::ClientStatusActorComponent::vftable, pa::ClientCharacterControlActorComponent::vftable,
        pa::CharacterCustomizationController::vftable, SkinnedMeshComponentCustomGameData::vftable,
        pa::IndexedStringA::sTable, pa::ClientChildOnlyInGameActor::Slot85,
        CharacterCustomizationController::SetDecoration, CharacterCustomizationController::SetMeshPart,
        Unclassified::SetCustomizationData, CharacterCustomizationData::Construct,
        CharacterCustomizationData::AssignFromRecord, pa::CommonStatusActorComponent::ApplyCharacterCustomization,
        Unclassified::ReleaseBufferPair
    };
    constexpr auto look_count = static_cast<uint32_t>(std::size(look_ids));
    c.look_refusal = require_stored("LiveAppearance", look_ids);
    if (c.look_refusal.empty()) {
        uint64_t components = 0, status = 0, control = 0;
        auto& l = c.layout;
        if (cdal_value(Actor::Components, &components) == CDAL_OK && cdal_value(ActorComponents::Status, &status) == CDAL_OK &&
            cdal_value(ActorComponents::CharacterControl, &control) == CDAL_OK) {
            l.components = components; l.status = status; l.control = control;
        }
        l.vt.normal = cdal_address(pa::ClientNormalInGameActor::vftable);
        l.vt.child = cdal_address(pa::ClientChildOnlyInGameActor::vftable);
        l.vt.status = cdal_address(pa::ClientStatusActorComponent::vftable);
        l.vt.control = cdal_address(pa::ClientCharacterControlActorComponent::vftable);
        l.vt.controller = cdal_address(pa::CharacterCustomizationController::vftable);
        l.vt.skinned_mesh = cdal_address(SkinnedMeshComponentCustomGameData::vftable);
        c.names = cdal_address(pa::IndexedStringA::sTable);
        c.construct = cdal_address(CharacterCustomizationData::Construct);
        c.assign = cdal_address(CharacterCustomizationData::AssignFromRecord);
        c.apply = cdal_address(pa::CommonStatusActorComponent::ApplyCharacterCustomization);
        c.release = cdal_address(Unclassified::ReleaseBufferPair);
        const al::Witnesses w{cdal_address(pa::ClientChildOnlyInGameActor::Slot85),
            cdal_address(CharacterCustomizationController::SetDecoration),
            cdal_address(CharacterCustomizationController::SetMeshPart), cdal_address(Unclassified::SetCustomizationData)};
        l.choices = al::choices_cell(w, original);
        if (!l.status || !l.choices || !al::verify_look(l, w, original)) c.look_refusal = "the character look layout was not recognized on this game build";
        report_cdal_feature_ids("BSX.Lua", "LiveAppearance", c.look_refusal.empty(), c.look_refusal.c_str(), look_ids, look_count);
    }
    if (!c.look_refusal.empty()) { c.material_refusal = c.look_refusal; return c; }
    constexpr uint32_t material_ids[]{
        CharacterCustomizationController::ApplyPendingPartChanges, pa::HashMap::LookupCommon,
        Unclassified::MaterialSlotSet_SetParamRaw, Unclassified::MaterialSlotSet_RefreshSlot,
        MaterialVectorParameter::vftable
    };
    constexpr auto material_count = static_cast<uint32_t>(std::size(material_ids));
    c.material_refusal = require_stored("LiveAppearanceColors", material_ids);
    if (c.material_refusal.empty()) {
        c.layout.vt.color = cdal_address(MaterialVectorParameter::vftable);
        c.lookup = cdal_address(pa::HashMap::LookupCommon);
        c.set_raw = cdal_address(Unclassified::MaterialSlotSet_SetParamRaw);
        c.refresh = cdal_address(Unclassified::MaterialSlotSet_RefreshSlot);
        const al::MaterialWitnesses w{cdal_address(CharacterCustomizationController::ApplyPendingPartChanges), c.set_raw, c.refresh};
        if (!al::verify_materials(c.layout, w, original)) c.material_refusal = "the material layout was not recognized on this game build";
        report_cdal_feature_ids("BSX.Lua", "LiveAppearanceColors", c.material_refusal.empty(), c.material_refusal.c_str(),
                                material_ids, material_count);
    }
    return c;
}
const Calls& calls() {
    static const Calls c = resolve_calls();
    return c;
}

struct Target { std::uintptr_t manager = 0, actor = 0; uint32_t key = 0; };
bool target(Target& t, std::string& error) {
    if (!sp::state.initialized || !cdal_build_matched()) { error = "actor snapshots are not available"; return false; }
    uint64_t tick = 0;
    {
        SrwSharedGuard guard(sp::state.lock);
        t = {sp::state.latest.manager, sp::state.latest.controlled, sp::state.latest.controlled_key};
        tick = sp::state.latest.tick_ms;
    }
    if (t.key && t.actor && GetTickCount64() - tick <= 250 && sp::live_manager_matches(t.manager)) return true;
    error = "no controlled character right now";
    return false;
}
const char* text_of(StatErr e) noexcept {
    return e == StatErr::LockBusy ? "the character is in use by the game; try again" : "the controlled character could not be read";
}

// Runs read(paths) with the controlled actor retained and share-locked, then after(paths) with only the reference
// left. `why` is a literal. after() calls the game on the game thread, as the game itself does.
template<class Read, class After = std::nullptr_t>
bool with_character(const Target& t, const char*& why, Read read, After after = nullptr) {
    al::Paths paths;
    why = nullptr;
    const auto locked = [&](std::uintptr_t actor) noexcept {
        std::uintptr_t controlled = 0;
        uint32_t key = 0;
        if (!read_game(t.manager + sp::state.off_mgr_controlled, controlled) || controlled != actor ||
            !read_game(actor + sp::state.off_actor_key, key) || key != t.key) return StatErr::ScopeUnavailable;
        why = al::find(calls().layout, actor, paths, read_game);
        if (!why) why = read(paths);
        return why ? StatErr::NoEntry : StatErr::Ok;
    };
    StatErr result = StatErr::Ok;
    if constexpr (std::is_same_v<After, std::nullptr_t>) {
        result = sp::seh_with_actor(t.manager, t.key, t.actor, locked, true);
    } else {
        result = sp::seh_with_actor(t.manager, t.key, t.actor, locked, true, [&](std::uintptr_t actor) {
            why = after(paths, actor);
            return why ? StatErr::NoEntry : StatErr::Ok;
        });
    }
    if (result != StatErr::Ok && !why) why = text_of(result);
    return result == StatErr::Ok;
}

bool name_of(void*, uint32_t key, std::string& out) {
    out.clear();
    const auto& c = calls();
    std::uintptr_t table = 0;
    char buf[256]{};
    uint16_t len = 0;
    if (!c.look_refusal.empty() || !read_game(c.names, table) ||
        !server_queue::seh_try_direct_indexed_string(table, key, buf, sizeof buf, len)) return false;
    out.assign(buf, len);
    return true;
}

bool look(void*, AppearanceLook& out, std::string& error) {
    out = {};
    const auto& c = calls();
    if (!c.look_refusal.empty()) { error = c.look_refusal; return false; }
    Target t;
    if (!target(t, error)) return false;
    const char *why = nullptr, *busy = nullptr;
    if (!with_character(t, why, [&](const al::Paths& p) noexcept {
            busy = al::ready(p, read_game);
            return al::sample(calls().layout, p, out, read_game);
        })) { error = why; return false; }
    out.actor_key = t.key;
    out.actor = t.actor;
    if (busy) out.busy = busy;
    return true;
}

bool apply(void* user, const AppearanceLookChange& change, AppearanceLook& worn, std::string& error) {
    const auto& c = calls();
    if (!c.look_refusal.empty()) { error = c.look_refusal; return false; }
    Target t;
    if (!target(t, error)) return false;
    AppearanceLook now;
    if (!look(user, now, error)) return false;
    if (!now.busy.empty()) { error = now.busy; return false; }
    if (now.actor != t.actor || now.actor_key != t.key) { error = "the controlled character just changed"; return false; }
    if (al::refused(now, change, error)) return false;
    al::Record record;
    const char* why = nullptr;
    const bool ok = with_character(t, why, [&](const al::Paths& p) noexcept -> const char* {
        AppearanceLook fresh; // no strings are touched, so nothing allocates under the actor's lock
        if (const char* busy = al::ready(p, read_game)) return busy;
        if (const char* bad = al::sample(calls().layout, p, fresh, read_game)) return bad;
        record = al::record_with(fresh, change);
        return nullptr;
    }, [&](const al::Paths& p, std::uintptr_t) -> const char* {
        alignas(16) std::array<uint8_t, 0x40> data{}; // CharacterCustomizationData is 0x28 bytes
        int32_t result = 0;
        reinterpret_cast<void* (__cdecl*)(void*)>(c.construct)(data.data());
        reinterpret_cast<void* (__cdecl*)(void*, const void*)>(c.assign)(data.data(), &record);
        reinterpret_cast<int32_t* (__cdecl*)(std::uintptr_t, int32_t*, void*, uint8_t)>(c.apply)(p.status, &result, data.data(), 0);
        reinterpret_cast<void (__cdecl*)(void*)>(c.release)(data.data());
        return result ? "the game refused the change" : nullptr;
    });
    if (!ok) { error = why; return false; }
    std::string ignored;
    if (!look(user, worn, ignored)) { // the change is in; report what was sent when the character is busy with it
        worn = now;
        worn.mesh = record.mesh;
        worn.params = record.params;
    }
    return true;
}

constexpr std::size_t max_parts = 256;
struct PartList {
    std::array<al::Part, max_parts> items{};
    std::size_t count = 0;
};
const char* list_parts(const al::Paths& p, PartList& out) noexcept {
    std::uintptr_t set = 0;
    if (!al::part_set(p.control, set, read_game)) return "the character is still loading";
    const bool stable = al::each_part(calls().layout, set, read_game, [&](const al::Part& part) noexcept {
        if (out.count < out.items.size()) out.items[out.count++] = part;
    });
    return stable ? nullptr : "the character's parts are changing right now";
}

bool signature(void*, AppearanceSignature& out, std::string& error) {
    out = {};
    const auto& c = calls();
    if (!c.look_refusal.empty()) { error = c.look_refusal; return false; }
    Target t;
    if (!target(t, error)) return false;
    PartList parts;
    AppearanceLook now;
    bool busy = false;
    const char* why = nullptr;
    if (!with_character(t, why, [&](const al::Paths& p) noexcept {
            busy = al::ready(p, read_game) != nullptr;
            if (const char* bad = al::sample(calls().layout, p, now, read_game)) return bad;
            return list_parts(p, parts);
        })) { error = why; return false; }
    out.actor_key = t.key;
    out.actor = t.actor;
    out.busy = busy;
    out.look = 0xCBF29CE484222325ULL;
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i) al::mix(out.look, now.mesh[i]);
    for (uint32_t i = 0; i < now.param_count; ++i) al::mix(out.look, now.params[i]);
    out.parts.reserve(parts.count);
    for (std::size_t i = 0; i < parts.count; ++i)
        out.parts.push_back({parts.items[i].name, parts.items[i].mesh, parts.items[i].slots});
    return true;
}

// The colour a slot shows: the character's own value when it has one, else the material's.
bool own_color(const al::Part& part, uint32_t material, uint32_t param, uint32_t& argb) noexcept {
    std::uintptr_t list = 0, own = 0, values = 0;
    uint8_t deleting = 1;
    if (!al::pointer(read_game, part.slots + al::off::slots_own, list) ||
        !al::pointer(read_game, list + material * 8ULL, own) ||
        !read_game(own + al::off::payload_deleting, deleting) || deleting == 1 ||
        !al::pointer(read_game, own + al::off::own_values, values)) return false;
    std::uintptr_t bytes = 0;
    const auto record = reinterpret_cast<std::uintptr_t (__cdecl*)(std::uintptr_t, const uint32_t*)>(calls().lookup)(values, &param);
    return record && read_game(record, bytes) && bytes && read_game(bytes, argb);
}

// "_materialName" of a material, from the property list where the game looks it up. Zero when it has none.
uint32_t material_name(std::uintptr_t material) noexcept {
    static std::atomic<uint32_t> wanted{0}; // the key of that word, the same for the whole run
    struct Row { uint32_t value, pad; std::uintptr_t property; };
    constexpr std::uintptr_t name_method = 0x160;
    std::uintptr_t payload = 0, list = 0, rows = 0, table = 0;
    uint32_t count = 0;
    if (!al::pointer(read_game, material + al::off::material_ref, payload) || !al::pointer(read_game, payload - 8, list) ||
        !al::pointer(read_game, list, rows) || !read_game(list + 8, count) || count > 256 || !read_game(calls().names, table)) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        Row row{};
        std::uintptr_t vt = 0, method = 0;
        uint32_t name = 0;
        if (!read_game(rows + i * sizeof(Row), row) || !al::pointer(read_game, row.property, vt) ||
            !read_game(vt + name_method, method) || !method) continue;
        const auto at = reinterpret_cast<std::uintptr_t (__cdecl*)(std::uintptr_t)>(method)(row.property);
        if (!at || !read_game(at, name) || !name) continue;
        if (!wanted.load(std::memory_order_relaxed)) {
            char buf[32]{};
            uint16_t len = 0;
            if (server_queue::seh_try_direct_indexed_string(table, name, buf, sizeof buf, len) &&
                std::strcmp(buf, "_materialName") == 0) wanted.store(name, std::memory_order_relaxed);
        }
        if (name == wanted.load(std::memory_order_relaxed)) return row.value;
    }
    return 0;
}

bool materials(void*, std::vector<AppearancePartMaterials>& out, std::string& error) {
    out.clear();
    const auto& c = calls();
    if (!c.material_refusal.empty()) { error = c.material_refusal; return false; }
    Target t;
    if (!target(t, error)) return false;
    struct Found { uint16_t part, material; uint32_t key, argb; };
    constexpr std::size_t max_colors = 8192;
    auto parts = std::make_unique<PartList>();
    auto found = std::make_unique<std::array<Found, max_colors>>();
    struct Named { uint16_t part, material; uint32_t key; };
    auto named = std::make_unique<std::array<Named, 1024>>();
    std::size_t named_count = 0;
    std::size_t count = 0;
    const char* why = nullptr;
    if (!with_character(t, why, [&](const al::Paths& p) noexcept {
            if (const char* bad = list_parts(p, *parts)) return bad;
            for (std::size_t i = 0; i < parts->count; ++i) {
                const auto& part = parts->items[i];
                for (uint32_t m = 0; m < part.materials; ++m) {
                    std::uintptr_t material = 0;
                    if (!al::slot_material(part, m, material, read_game)) continue;
                    if (const auto key = material_name(material); key && named_count < named->size())
                        (*named)[named_count++] = {static_cast<uint16_t>(i), static_cast<uint16_t>(m), key};
                    const auto first = count;
                    al::each_color(c.layout, material, read_game, [&](uint32_t key, uint32_t argb) noexcept {
                        for (auto k = first; k < count; ++k) if ((*found)[k].key == key) return;
                        if (count >= max_colors) return;
                        (void)own_color(part, m, key, argb);
                        (*found)[count++] = {static_cast<uint16_t>(i), static_cast<uint16_t>(m), key, argb};
                    });
                }
            }
            return static_cast<const char*>(nullptr);
        })) { error = why; return false; }
    std::map<uint32_t, std::string> names;
    const auto name = [&](uint32_t key) -> const std::string& {
        auto [it, fresh] = names.try_emplace(key);
        if (fresh) (void)name_of(nullptr, key, it->second);
        return it->second;
    };
    out.resize(parts->count);
    for (std::size_t i = 0; i < parts->count; ++i) {
        out[i].key = parts->items[i].name;
        out[i].name = name(out[i].key);
        out[i].materials.resize(parts->items[i].materials);
    }
    for (std::size_t i = 0; i < named_count; ++i) {
        const auto& n = (*named)[i];
        out[n.part].materials[n.material].name = name(n.key);
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto& f = (*found)[i];
        out[f.part].materials[f.material].colors.push_back({f.key, name(f.key), f.argb});
    }
    return true;
}

// Exclusive try-lock of the actor, which the game holds while it writes materials itself.
bool lock_actor(std::uintptr_t actor, bool take) {
    std::uintptr_t lock = 0, vt = 0, fn = 0;
    if (!al::pointer(read_game, actor + 8, lock) || !al::pointer(read_game, lock, vt) ||
        !read_game(vt + (take ? 0x28 : 0x20), fn) || !fn) return false;
    if (take) return reinterpret_cast<uint8_t (__cdecl*)(std::uintptr_t, uint8_t)>(fn)(lock, 0) != 0;
    reinterpret_cast<void (__cdecl*)(std::uintptr_t, uint8_t)>(fn)(lock, 0);
    return true;
}

bool write_colors(void*, std::vector<AppearanceColorWrite>& writes, std::string& error) {
    using Result = AppearanceColorWrite::Result;
    const auto& c = calls();
    if (!c.material_refusal.empty()) { error = c.material_refusal; return false; }
    Target t;
    if (!target(t, error)) return false;
    PartList parts;
    bool pending = false;
    const char* why = nullptr;
    const auto part_of = [&](uint32_t key) noexcept -> const al::Part* {
        for (std::size_t i = 0; i < parts.count; ++i) if (parts.items[i].name == key) return &parts.items[i];
        return nullptr;
    };
    const auto look_up = [&](const al::Paths& p) noexcept -> const char* {
        if (const char* bad = list_parts(p, parts)) return bad;
        for (auto& w : writes) {
            w.result = Result::Missing;
            const auto* part = part_of(w.part);
            std::uintptr_t material = 0;
            if (!part || !al::slot_material(*part, w.material, material, read_game)) continue;
            bool has = false;
            al::each_color(c.layout, material, read_game, [&](uint32_t key, uint32_t argb) noexcept {
                if (has || key != w.param) return;
                has = true;
                w.before = argb;
            });
            if (!has) continue;
            (void)own_color(*part, w.material, w.param, w.before);
            w.result = w.before == w.argb ? Result::Same : Result::Busy;
            if (w.result == Result::Busy && !al::slot_ready(*part, w.material, read_game)) pending = true;
        }
        return nullptr;
    };
    if (!with_character(t, why, look_up)) { error = why; return false; }
    if (!pending) return true;
    parts.count = 0;
    pending = false;
    return with_character(t, why, look_up, [&](const al::Paths& p, std::uintptr_t actor) -> const char* {
        if (!pending) return nullptr;
        if (!lock_actor(actor, true)) return "the character is in use by the game; try again";
        parts.count = 0;
        const char* bad = list_parts(p, parts); // again, now that nothing can replace a part
        for (std::size_t i = 0; !bad && i < writes.size(); ++i) {
            auto& w = writes[i];
            const auto* part = part_of(w.part);
            if (w.result != Result::Busy || !part || al::slot_ready(*part, w.material, read_game)) continue;
            if (reinterpret_cast<uint8_t (__cdecl*)(std::uintptr_t, uint32_t, const uint32_t*, const void*, uint32_t)>(c.set_raw)(
                    part->slots, w.material, &w.param, &w.argb, sizeof w.argb)) w.result = Result::Written;
        }
        for (std::size_t i = 0; !bad && i < writes.size(); ++i) { // one refresh per slot, after all its colours
            if (writes[i].result != Result::Written) continue;
            bool done = false;
            for (std::size_t k = 0; k < i; ++k)
                done = done || (writes[k].result == Result::Written && writes[k].part == writes[i].part && writes[k].material == writes[i].material);
            const auto* part = part_of(writes[i].part);
            if (!done && part) reinterpret_cast<void (__cdecl*)(std::uintptr_t, uint32_t)>(c.refresh)(part->slots, writes[i].material);
        }
        (void)lock_actor(actor, false);
        return bad;
    }) || (error = why, false);
}
} // namespace appearance_api
