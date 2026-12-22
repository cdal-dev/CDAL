// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "combat_events.hpp"
#include "guarded_read.hpp"
#include "last_error.hpp"
#include "loader.hpp"
#include <cdal/ids.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#if !defined(_WIN32)
#include <sys/syscall.h>
#endif

namespace bsx {
#if defined(CDAL_HAS_HOOKS)
namespace {
std::uint32_t thread_id() noexcept {
#if defined(_WIN32)
    return GetCurrentThreadId();
#else
    return static_cast<std::uint32_t>(syscall(SYS_gettid));
#endif
}
// Named, checked layout constants without offset IDs. See COMBAT_MAPPING.md.
constexpr std::uintptr_t component_owner = 8, actor_lock = 8, read_release_slot = 0x20;
constexpr std::uintptr_t result_attacker = 0, result_skill = 0x20;
constexpr std::uint32_t boundaries[]{BSX_EVENT_FRAME, BSX_EVENT_SAVE_LOAD,
    BSX_EVENT_LOAD_REQUEST, BSX_EVENT_TITLE_SCREEN};
}
CombatEvents* CombatEvents::active_{};
CombatEvents::CombatEvents(Loader& loader, bool enabled, Support support, EventIds ids,
                         decltype(&cdal_build_matched) matched)
    : loader_(loader), enabled_(enabled), support_(support), ids_(ids), matched_(matched) {
    active_ = this;
    loader_.combat_ = this;
}
CombatEvents::~CombatEvents() { loader_.combat_ = nullptr; active_ = nullptr; }

std::string CombatEvents::enable(std::uint32_t event) {
    if (event < BSX_EVENT_HIT || event > BSX_EVENT_REVIVE) return "unknown combat event";
    auto& site = sites_[event - BSX_EVENT_HIT];
    if (site.ready.load()) return {};
    if (site.tried) return site.error;
    site.tried = true;
    if (!enabled_) return site.error = "switched off in bsx.ini ([BSX] CombatEvents=0)";
    const char* build = ids_.build();
    if (!matched_() || !build)
        return site.error = "combat contracts not checked for this exact executable";
    const std::uint32_t source = event == BSX_EVENT_HIT ? CDAL_ID_ClientAttackActorComponent_HandleTargetResult :
        CDAL_ID_ClientStatusActorComponent_HandleDeadNotification;
    const std::uint32_t needs[]{source, CDAL_ID_Actor_Key, CDAL_ID_ReadLockScope_Acquire,
        CDAL_ID_Game_Update, CDAL_ID_SaveGame_LoadSlot, CDAL_ID_LoadingManager_QueueRequest,
        CDAL_ID_RootTitle_Tick, CDAL_ID_LoadingRequest_Stage, CDAL_ID_LoadingManager_Stage,
        CDAL_ID_CommonStatusActorComponent_DeadFlag, CDAL_ID_ClientStatusActorComponent_Revive};
    std::uint32_t resolved[11]{};
    for (std::size_t i = 0; i < 11; ++i) resolved[i] = needs[i];
    if (ids_.supports && ids_.supports(CDAL_ID_LoadingManager_QueueRequestOut, 0) &&
        ids_.address(CDAL_ID_LoadingManager_QueueRequestOut))
        resolved[5] = CDAL_ID_LoadingManager_QueueRequestOut;
    char missing[1024]{};
    if (ids_.require(resolved, event == BSX_EVENT_HIT ? 9 : 11, missing, sizeof missing) != CDAL_OK)
        return site.error = std::string(build) + ": " + missing;
    for (std::uint32_t i = 0; i < (event == BSX_EVENT_HIT ? 9u : 11u); ++i)
        if (!ids_.supports(resolved[i], i == 0 || i == 2 || i == 10))
            return site.error = "combat contracts not checked for this exact executable";
    std::uint64_t key{}, dead{};
    if (ids_.value(CDAL_ID_Actor_Key, &key) != CDAL_OK || key != 0x60 ||
        (event != BSX_EVENT_HIT && (ids_.value(CDAL_ID_CommonStatusActorComponent_DeadFlag, &dead) != CDAL_OK ||
            dead > 0x10000)))
        return site.error = "combat offset does not match the checked layout";
    const auto address = ids_.address(source), acquire = ids_.address(CDAL_ID_ReadLockScope_Acquire);
    site.error = event_site_error(event, address, 0);
    if (site.error.empty()) site.error = event_site_error(event, acquire, 0);
    const auto revive_address = event == BSX_EVENT_HIT ? 0 : ids_.address(CDAL_ID_ClientStatusActorComponent_Revive);
    if (site.error.empty() && event != BSX_EVENT_HIT) site.error = event_site_error(event, revive_address, 0);
    if (!site.error.empty()) return site.error;
    // Install dependencies directly, never recurse through Loader's subscription mutex.
    for (auto dependency : boundaries) {
        site.error = support_ ? support_(dependency) : "combat FRAME/lifecycle observers unavailable";
        if (!site.error.empty()) return site.error;
    }
    // Immutable after first publication; later subscriptions verify identical values.
    if (!acquire_) {
        key_offset_ = static_cast<std::uintptr_t>(key);
        acquire_ = reinterpret_cast<ReadAcquire>(acquire);
    }
    if (event != BSX_EVENT_HIT && !dead_offset_) dead_offset_ = static_cast<std::uintptr_t>(dead);
    const cdal::hooks::Options owner{"BSX", 1000};
    bool ok = false;
    if (event == BSX_EVENT_HIT) ok = hit_.install_at(address, hit, owner, &site.error);
    else {
        // Observe both directions even with only one subscription, to rearm the
        // transition tracker. A failed pair stays installed but entirely silent.
        ok = death_.install_at(address, death, owner, &site.error) &&
            revive_.install_at(revive_address, revive, owner, &site.error);
        if (!ok) {
            const auto error = std::string(build) + ": " + site.error;
            for (std::size_t i = 1; i < sites_.size(); ++i) { sites_[i].tried = true; sites_[i].error = error; }
            return error;
        }
        sites_[1].ready.store(true, std::memory_order_release);
        sites_[2].ready.store(true, std::memory_order_release);
    }
    if (!ok) return site.error = std::string(build) + ": " + site.error;
    site.ready.store(true, std::memory_order_release);
    return {};
}

bool CombatEvents::capturing(std::uint32_t event) const {
    if (!sites_[event - BSX_EVENT_HIT].ready.load(std::memory_order_acquire) || !loader_.event_enabled(event)) return false;
    for (auto dependency : boundaries) if (!loader_.event_enabled(dependency)) return false;
    return true;
}

bool CombatEvents::sample(void* component, bool status, Sample& out) const noexcept {
    // The native caller owns the component/actor lifetime. Take and release only
    // a read scope here, before or after the chain; never carry it into native code
    // or plugin callbacks. The hook adds no reference-owning actor lookup.
    std::uintptr_t actor{}, lock{}, vtable{}, release{};
    if (!guarded_member(reinterpret_cast<std::uintptr_t>(component), component_owner, actor) ||
        !guarded_member(actor, actor_lock, lock) || !guarded_read(lock, vtable) ||
        !guarded_member(vtable, read_release_slot, release) || !release) return false;
    void* scope{};
    acquire_(&scope, reinterpret_cast<void*>(lock));
    const bool ok = guarded_member(actor, key_offset_, out.key) && out.key &&
        (!status || guarded_member(reinterpret_cast<std::uintptr_t>(component), dead_offset_, out.dead));
    reinterpret_cast<ReadRelease>(release)(scope, 1);
    return ok;
}

void CombatEvents::enqueue(Record record, const Sample* before, const Sample* after) {
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) { ++dropped_; return; }
    if (record.generation != generation_.load()) return;
    if (count_ && pending_[0].generation != record.generation) count_ = 0;
    if (count_ == pending_.size()) { ++dropped_; return; }
    if (before) {
        // Require an actual sampled edge and successful normal return. A dead
        // first sighting (e.g. HP already marked it) does not fabricate a death.
        const bool dead = record.event == BSX_EVENT_DEATH;
        if (before->key != after->key || (before->dead != 0) == dead || (after->dead != 0) != dead) return;
        ActorState* state = nullptr;
        ActorState* oldest = nullptr;
        for (std::size_t n = 0; n < actors_.size(); ++n) {
            auto& slot = actors_[(record.actor + n) % actors_.size()];
            if (slot.generation != record.generation || slot.key == record.actor) { state = &slot; break; }
            if (!oldest || slot.changed < oldest->changed) oldest = &slot;
        }
        // Full: forget the actor whose last transition is oldest, so later deaths still count.
        // The sampled edge above, not this table, is what proves a transition; the table only
        // hides a repeat, and an actor that is still dead has no new edge to repeat.
        if (!state) state = oldest;
        if (state->generation == record.generation && state->key == record.actor && state->dead == dead) return;
        *state = {record.actor, record.generation, dead, ++transitions_};
    }
    record.sequence = ++sequence_;
    pending_[count_++] = record;
}

void BSX_MSABI CombatEvents::hit(void* object, const void* result) {
    LastError last_error;
    auto& s = *active_;
    Record record{BSX_EVENT_HIT}; record.generation = s.generation_.load(); record.thread = thread_id();
    Sample before{};
    const bool enabled = s.capturing(BSX_EVENT_HIT);
    const bool capture = enabled && s.sample(object, false, before) &&
        guarded_member(reinterpret_cast<std::uintptr_t>(result), result_attacker, record.other) &&
        guarded_member(reinterpret_cast<std::uintptr_t>(result), result_skill, record.skill);
    if (enabled && !capture) ++s.dropped_;
    last_error.restore();
    s.hit_.original()(object, result);
    last_error.capture();
    if (capture) { record.actor = before.key; s.enqueue(record); }
}
std::int32_t* BSX_MSABI CombatEvents::death(void* object, std::int32_t* out, std::uint32_t source,
    std::uint8_t reason, std::uint8_t a, std::uint64_t scalar, std::uint8_t b) {
    LastError last_error;
    auto& s = *active_;
    Record record{BSX_EVENT_DEATH}; record.generation = s.generation_.load(); record.thread = thread_id(); record.other = source;
    Sample before{}, after{};
    const bool enabled = s.capturing(BSX_EVENT_DEATH);
    const bool capture = enabled && s.sample(object, true, before);
    last_error.restore();
    auto* result = s.death_.original()(object, out, source, reason, a, scalar, b);
    last_error.capture();
    std::int32_t code{};
    if (capture && guarded_read(reinterpret_cast<std::uintptr_t>(result), code)) {
        if (!code) {
            if (s.sample(object, true, after)) { record.actor = before.key; s.enqueue(record, &before, &after); }
            else if (enabled) ++s.dropped_;
        }
    } else if (enabled) ++s.dropped_;
    return result;
}
std::int32_t* BSX_MSABI CombatEvents::revive(void* object, std::int32_t* out, std::uint64_t scalar) {
    LastError last_error;
    auto& s = *active_;
    Record record{BSX_EVENT_REVIVE}; record.generation = s.generation_.load(); record.thread = thread_id();
    Sample before{}, after{};
    const bool enabled = s.capturing(BSX_EVENT_REVIVE);
    const bool capture = enabled && s.sample(object, true, before);
    last_error.restore();
    auto* result = s.revive_.original()(object, out, scalar);
    last_error.capture();
    std::int32_t code{};
    if (capture && guarded_read(reinterpret_cast<std::uintptr_t>(result), code)) {
        if (!code) {
            if (s.sample(object, true, after)) { record.actor = before.key; s.enqueue(record, &before, &after); }
            else if (enabled) ++s.dropped_;
        }
    } else if (enabled) ++s.dropped_;
    return result;
}

void CombatEvents::on_event(std::uint32_t event, const void* data) {
    if (!enabled_) return;
    if (event == BSX_EVENT_SAVE_LOAD && data &&
        static_cast<const bsx_save_load_event*>(data)->struct_size >= sizeof(bsx_save_load_event) &&
        (static_cast<const bsx_save_load_event*>(data)->flags & BSX_EVENT_FLAG_REPLAYED)) return;
    if (event == BSX_EVENT_SAVE_LOAD || event == BSX_EVENT_LOAD_REQUEST || event == BSX_EVENT_TITLE_SCREEN) {
        ++generation_; // also rejects in-flight native calls from the old epoch
    } else if (event == BSX_EVENT_FRAME) frame();
}
void CombatEvents::frame() {
    if (draining_.test_and_set()) return;
    struct Clear { std::atomic_flag& flag; ~Clear() { flag.clear(); } } clear{draining_};
    auto tid = thread_id(); std::uint32_t unset{};
    frame_thread_.compare_exchange_strong(unset, tid);
    if (frame_thread_.load() != tid) {
        for (auto event : {BSX_EVENT_HIT, BSX_EVENT_DEATH, BSX_EVENT_REVIVE})
            loader_.disable_event(event, "combat FRAME thread changed");
        return;
    }
    std::array<Record, capacity> batch;
    std::size_t count{};
    {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock()) return;
        count = count_;
        for (std::size_t i = 0; i < count; ++i) batch[i] = pending_[i];
        count_ = 0;
    }
    // The first loss is logged at once, then at most one line every five seconds.
    dropped_unlogged_ += dropped_.exchange(0);
    if (dropped_unlogged_) {
        const auto now = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
        if (!dropped_logged_ms_ || now - dropped_logged_ms_ >= 5000) {
            loader_.log(nullptr, BSX_LOG_WARN, "combat observations dropped (unreadable capture, contention or a full queue): " +
                                                   std::to_string(dropped_unlogged_));
            dropped_unlogged_ = 0;
            dropped_logged_ms_ = now;
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto& r = batch[i];
        if (r.generation != generation_.load() || !capturing(r.event)) continue;
        if (r.event == BSX_EVENT_HIT) {
            const bsx_hit_event e{sizeof e, r.other, r.actor, r.skill, r.sequence, r.generation, r.thread};
            loader_.send(r.event, &e);
        } else if (r.event == BSX_EVENT_DEATH) {
            const bsx_death_event e{sizeof e, r.actor, r.other, r.sequence, r.generation, r.thread};
            loader_.send(r.event, &e);
        } else {
            const bsx_revive_event e{sizeof e, r.actor, r.sequence, r.generation, r.thread};
            loader_.send(r.event, &e);
        }
    }
}
#endif
}
