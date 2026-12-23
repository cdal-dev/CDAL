// Standalone x64 example. The worker queues requests and only Game::Update issues casts.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <share.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include <bsx/world.h>
#include "probe.hpp"
#include <algorithm>

namespace {
using namespace sweep;
namespace ids = cdal::ids;
constexpr char owner[] = "CapsuleSweepProbe";
constexpr char layoutBuild[] = "1.0.0.4090";
constexpr ULONGLONG maxAge = 1000;
using World = bsx_world_service_v1;
using Player = bsx_world_player_state_v1;
using Query = std::uint8_t (*)(void*, const Descriptor*, std::uint8_t, Handle*, float);

// Layout fields without CDAL offset IDs. Only the 4090 layout has been traced.
namespace off {
constexpr Ptr physicsManager = 0xd8, physicsContext = 0x10, liveWorld = 0x60;
constexpr Ptr worldQueryBase = 0x20, castSlot = 0x1f0;
constexpr Ptr hitType = 0x88;
constexpr Ptr sourceLink = 0x20, sceneReference = 0x08, sceneBase = 0x28;
constexpr Ptr parent = 0x88, sceneParts = 0x180, actorBinding = 0xb0, bindingScope = 0x28;
constexpr Ptr scopeValid = 0x10, scopePointer = 0x08;
} // namespace off
struct Addresses {
    Ptr world{}, actors{}, controlled{}, key{}, manager{}, reader{}, cast{};
    Ptr view{}, camera{}, eye{}, axis{};
    Ptr normalVt{}, childVt{}, findScope{}, releaseScope{};
    Query query{};
} api;

struct Record {
    Descriptor desc{};
    Result result = Result::Skipped;
    Hit hit{};
    unsigned dispatches{}, returned{}, count{};
    long long ticks{};
    U32 actorKey{}, row{}, hitType{}, ownerStage{}, ownerRoute{};
    unsigned bodyGroup{};
    const char* test = "manual";
    bool self{};
    unsigned sceneDepth{};
};
struct Request {
    Kind kind{};
    Config cfg{};
    ULONGLONG time{};
    const World* service{};
    unsigned sequence{};
    U32 playerKey{};
    V player{}, direction{};
    static constexpr unsigned capacity = 8;
    Record layers[capacity]{};
    unsigned stage{}, used{}, actorCount{}, nearby{};
    U32 targetKey{}, targetRow{};
    V target{};
    long long groupTicks{};
    Sweep sweeps[2]{};
    U32 mountKey{};
    unsigned expected{}, found{}, missedCount{}, missedOnAll{};
    U32 missed[8]{};
    float mountBelow{};
    char error[192]{};
    DWORD exception{};
    bool stop{};
};
Request job;
std::atomic<State> phase{State::Idle};
thread_local Record* issuing = nullptr;
thread_local Ptr outRecord = 0;
thread_local HitList* outList = nullptr;
thread_local U32* outTypes = nullptr;
bool scopedOwner = false;
FILE* stream = nullptr;

template <typename... T> void logLine(const char* fmt, T... values) {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    std::fprintf(stream, "%04d-%02d-%02d %02d:%02d:%02d.%03d  ", t.wYear, t.wMonth, t.wDay, t.wHour,
                 t.wMinute, t.wSecond, t.wMilliseconds);
    std::fprintf(stream, fmt, values...);
    std::fputc('\n', stream);
    std::fflush(stream);
}
bool validAddress(Ptr p) {
    return p >= 65536 && p < 0x00007fffffff0000ULL && (p & 7) == 0;
}
template <typename T> bool readAt(Ptr base, Ptr field, T& out) noexcept {
    if (!validAddress(base) || field > 65535) return false;
    __try {
        std::memcpy(&out, reinterpret_cast<const void*>(base + field), sizeof(T));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
Ptr pointerAt(Ptr base, Ptr field = 0) noexcept {
    Ptr out{};
    return readAt(base, field, out) && validAddress(out) ? out : 0;
}
bool foreground() {
    DWORD pid = 0;
    HWND w = GetForegroundWindow();
    return w && GetWindowThreadProcessId(w, &pid) && pid == GetCurrentProcessId();
}
bool playerOK(const Player& p) {
    return p.world_ready && p.has_position && p.controlled_key && validAddress(p.controlled_actor) &&
           !p.controlled_dead && !p.in_movie && !p.in_cutscene;
}
Ptr contextFor(const Player& p) {
    const Ptr world = pointerAt(api.world);
    const Ptr who = pointerAt(pointerAt(world, api.actors), api.controlled);
    U32 key = 0;
    if (!world || who != p.controlled_actor || !readAt(who, api.key, key) || key != p.controlled_key)
        return 0;
    const Ptr mgr = pointerAt(api.manager), live = pointerAt(mgr, off::liveWorld);
    if (!live || !pointerAt(pointerAt(api.reader), off::castSlot)) return 0;
    // The live world's secondary interface must still point at the CDAL query site.
    const Ptr vt = pointerAt(live, off::worldQueryBase);
    Ptr fn{};
    if (!readAt(vt, off::castSlot, fn) || !fn || fn != api.cast) return 0;
    const Ptr context = pointerAt(pointerAt(world, off::physicsManager), off::physicsContext);
    return pointerAt(api.world) == world && pointerAt(mgr, off::liveWorld) == live ? context : 0;
}
bool viewDirection(V pos, V& direction) {
    const Ptr view = pointerAt(api.view), active = pointerAt(view, api.camera);
    V a{}, b{}, u{}, v{};
    return active && readAt(view, api.eye, a) && readAt(view, api.axis, u) && readAt(view, api.eye, b) &&
           readAt(view, api.axis, v) && pointerAt(view, api.camera) == active &&
           pointerAt(api.view) == view && len(a - b) < 0.01f && len(u - v) < 0.001f &&
           heading(pos, b, v, direction);
}

// Capture just the first few native moving capsules for comparison. No game pointers
// leave this callback. The native call and its registers are never modified.
struct Sample {
    V a{}, b{}, start{}, end{};
    float radius{};
    unsigned layer{}, mode{}, initial{}, option{}, kind{}, filter{};
    std::atomic<bool> ready{false};
} samples[3];
std::atomic<unsigned> samplesTaken{0};
void nativeSample(cdal_context& c) {
    if (issuing || samplesTaken.load(std::memory_order_relaxed) >= 3) return;
    Descriptor d{};
    if (!readAt(c.rdx, 0, d) || !moving(d)) return;
    const unsigned i = samplesTaken.fetch_add(1, std::memory_order_relaxed);
    if (i >= 3) return;
    Sample& s = samples[i];
    s.a = d.a;
    s.b = d.b;
    s.start = d.start;
    s.end = d.end;
    s.radius = d.radius;
    s.layer = d.layer;
    s.mode = static_cast<unsigned>(c.r8 & 255);
    s.initial = d.initial;
    s.option = d.option;
    s.kind = d.kind;
    s.filter = d.flags;
    s.ready.store(true, std::memory_order_release);
}
void castEntry(cdal_context&) {
    if (issuing) ++issuing->dispatches;
}
void recordEntry(cdal_context& c) {
    if (!issuing) return;
    U32 type{};
    if (outList) {
        const Ptr at = c.r8 - reinterpret_cast<Ptr>(outList->records);
        if (at < sizeof(outList->records) && at % sizeof(Hit) == 0)
            outTypes[at / sizeof(Hit)] = readAt(c.rdx, off::hitType, type) ? type : 0;
        return;
    }
    if (c.r8 != outRecord) return;
    issuing->hitType = readAt(c.rdx, off::hitType, type) ? type : 0;
}
void nativeCast(Ptr context, Record& r) {
    Output out;
    alignas(16) Descriptor local = r.desc;
    LARGE_INTEGER before{}, after{};
    QueryPerformanceCounter(&before);
    issuing = &r;
    outRecord = reinterpret_cast<Ptr>(&out.slot);
    r.returned = api.query(reinterpret_cast<void*>(context), &local, 0, &out.handle, 1.0f);
    issuing = nullptr;
    outRecord = 0;
    QueryPerformanceCounter(&after);
    r.ticks = after.QuadPart - before.QuadPart;
    r.count = out.array.count;
    r.result = classify(out, r.returned, r.dispatches, len(local.end - local.start), r.hitType);
    // Copy only fields the probe understands. A replacement pointer must never be dereferenced.
    r.hit.fraction = out.slot.fraction;
    r.hit.distance = out.slot.distance;
    r.hit.point = out.slot.point;
    r.hit.normal = out.slot.normal;
    // The following two are cleared by guarded() before the worker sees the result.
    r.hit.bodyToken = out.slot.bodyToken;
    r.hit.source = out.slot.source;
}

// One world query for everything on the path. types has a place for every record of the list.
void nativeSweep(Ptr context, const Descriptor& desc, HitList& list, U32* types, Sweep& s) {
    alignas(16) Descriptor local = desc;
    Handle handle{reinterpret_cast<Array*>(&list), nullptr};
    Record counter;
    LARGE_INTEGER before{}, after{};
    QueryPerformanceCounter(&before);
    outList = &list;
    outTypes = types;
    issuing = &counter;
    s.returned = api.query(reinterpret_cast<void*>(context), &local,
                           static_cast<std::uint8_t>(Collect::EveryBody), &handle, 1.0f);
    issuing = nullptr;
    outList = nullptr;
    outTypes = nullptr;
    QueryPerformanceCounter(&after);
    s.ticks = after.QuadPart - before.QuadPart;
    s.layer = desc.layer;
    s.dispatches = counter.dispatches;
    s.count = list.count;
    s.grown = list.grown() || handle.owned;
}

// All correlations are confined to the same Game::Update invocation.
struct Actors {
    bsx_world_actor_v1 rows[256]{};
    size_t count{};
    bool loaded{};
    void snapshot(const World* svc) {
        if (loaded) return;
        loaded = true;
        size_t total = 0;
        if (!svc->snapshot_actors ||
            svc->snapshot_actors(svc->context, rows, 256, &count, &total, nullptr, 0) != BSX_OK ||
            count > 256)
            count = 0;
    }
    const bsx_world_actor_v1* get(Ptr p) const {
        for (size_t j = 0; j < count; ++j)
            if (rows[j].actor == p && rows[j].key) return &rows[j];
        return nullptr;
    }
};
bool scopeMatches(Ptr actor, U32 key) {
    // Same size and lifetime as the BSX raycast lookup. Never keep the borrowed actor.
    if (!scopedOwner || !key || !validAddress(actor)) return false;
    const Ptr vt = pointerAt(actor);
    if (!vt || (vt != api.normalVt && vt != api.childVt)) return false;
    const Ptr manager = pointerAt(pointerAt(api.world), api.actors);
    if (!manager) return false;
    using Find = void* (*)(void*, std::uint64_t*, U32);
    using Release = void (*)(std::uint64_t*);
    std::uint64_t scope[4]{};
    bool valid = false;
    reinterpret_cast<Find>(api.findScope)(reinterpret_cast<void*>(manager), scope, key);
    __try {
        U32 check{};
        valid = (scope[2] & 0xff) != 0 && scope[1] == actor && readAt(actor, api.key, check) && check == key;
    } __finally {
        reinterpret_cast<Release>(api.releaseScope)(scope);
    }
    return valid;
}
// The first reference resolves a scene node on 4090. A native shape
// consumer follows the node's actor binding to a CommonActor scope.
// Never assign ownership just from a nearby position or a borrowed pointer.
Ptr sceneObject(Ptr slot) {
    const Ptr ref = pointerAt(slot, off::sceneReference);
    return ref && validAddress(ref - off::sceneBase) ? ref - off::sceneBase : 0;
}
bool confirm(Record& r, Ptr candidate, const Player& p, const World* svc, Actors& a) {
    if (!validAddress(candidate)) return false;
    if (candidate == p.controlled_actor) {
        U32 key{};
        if (!readAt(candidate, api.key, key) || !key || key != p.controlled_key) return false;
        r.actorKey = key;
        r.self = true;
        r.ownerRoute = 1;
        return true;
    }
    a.snapshot(svc);
    const auto* row = a.get(candidate);
    if (!row &&
        (!scopedOwner || (pointerAt(candidate) != api.normalVt && pointerAt(candidate) != api.childVt)))
        return false;
    U32 key{};
    if (!readAt(candidate, api.key, key) || !key) return false;
    if (row && row->key == key) {
        r.actorKey = key;
        r.row = row->has_character_row ? row->character_row : 0;
        r.ownerRoute = 2;
        return true;
    }
    if (!row && scopeMatches(candidate, key)) {
        r.actorKey = key;
        r.ownerRoute = 3;
        return true;
    }
    return false;
}
void identify(Record& r, const Player& p, const World* svc, Actors& a) {
    if (!blocked(r.result)) return;
    if (!validAddress(r.hit.source)) return;
    r.ownerStage = 1;
    const Ptr link = pointerAt(r.hit.source, off::sourceLink);
    if (!link) return;
    r.ownerStage = 2;
    Ptr node = sceneObject(link);
    if (!node) return;
    r.ownerStage = 3;
    if (confirm(r, node, p, svc, a)) return;
    Ptr seen[5]{};
    for (unsigned i = 0; i < 5 && node; ++i) {
        for (unsigned j = 0; j < i; ++j)
            if (seen[j] == node) return;
        seen[i] = node;
        const Ptr parts = pointerAt(node, off::sceneParts);
        const Ptr binding = pointerAt(parts, off::actorBinding);
        const Ptr scope = pointerAt(binding, off::bindingScope);
        std::uint8_t live = 0;
        r.ownerStage = (std::max)(r.ownerStage, scope ? 6u : binding ? 5u : parts ? 4u : 3u);
        if (scope && readAt(scope, off::scopeValid, live) && live) {
            const Ptr actor = pointerAt(scope, off::scopePointer);
            r.ownerStage = 7;
            if (actor && confirm(r, actor, p, svc, a)) {
                if (pointerAt(scope, off::scopePointer) != actor || !readAt(scope, off::scopeValid, live) ||
                    !live || pointerAt(binding, off::bindingScope) != scope ||
                    pointerAt(parts, off::actorBinding) != binding ||
                    pointerAt(node, off::sceneParts) != parts ||
                    pointerAt(r.hit.source, off::sourceLink) != link) {
                    r.actorKey = r.row = r.ownerRoute = 0;
                    r.self = false;
                    return;
                }
                r.sceneDepth = i + 1;
                return;
            }
            // Do not attribute an unresolved child's collision to its parent.
            return;
        }
        node = sceneObject(pointerAt(node, off::parent));
    }
}
void reason(Request& q, const char* why) {
    strcpy_s(q.error, why);
}
#include "study.inl"
#include "crowd.inl"
void perform(Request& q) {
    const World* service = q.service;
    if (!BSX_WORLD_HAS(service, snapshot_player_state) || !BSX_WORLD_HAS(service, snapshot_actors))
        return reason(q, "BSX.World/1 unavailable");
    Player p{};
    p.struct_size = sizeof(p);
    if (service->snapshot_player_state(service->context, &p, q.error, sizeof(q.error)) != BSX_OK) {
        q.error[sizeof(q.error) - 1] = 0;
        if (!q.error[0]) reason(q, "snapshot failed");
        return;
    }
    if (!playerOK(p)) return reason(q, "world/player not ready, dead, movie or cutscene");
    q.playerKey = p.controlled_key;
    q.player = {float(p.position[0]), float(p.position[1]), float(p.position[2])};
    if (!sane(q.player)) return reason(q, "bad player coordinates");
    if (q.kind == Kind::Forward || q.kind == Kind::Vehicle || q.kind == Kind::Crowd) {
        if (!q.cfg.valid()) return reason(q, "invalid capsule configuration");
        if (!viewDirection(q.player, q.direction))
            return reason(q, "camera unstable or steep, aim level in third person");
    }
    const Ptr context = contextFor(p);
    if (!context) return reason(q, "player, physics context or cast slot not ready");
    Frame frame{q, p, context};
    LARGE_INTEGER before{}, after{};
    QueryPerformanceCounter(&before);
    if (q.kind == Kind::Study)
        frame.study();
    else if (q.kind == Kind::Crowd)
        crowd(frame);
    else
        for (unsigned i = 0; i < 2; ++i) {
            if (!frame.query("manual", make(q.kind, q.player, q.direction, q.cfg, layerFor(q.kind, i))))
                break;
        }
    QueryPerformanceCounter(&after);
    q.groupTicks = after.QuadPart - before.QuadPart;
}
void guarded(Request& q) noexcept {
    __try {
        perform(q);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        q.exception = GetExceptionCode();
        if (issuing) issuing->result = Result::Fault;
        issuing = nullptr;
        outRecord = 0;
        outList = nullptr;
        outTypes = nullptr;
        q.stop = true;
        reason(q, "exception on frame");
    }
    for (auto& r : q.layers) {
        r.hit.source = r.desc.ignoreOwner = r.desc.ignoreSource = 0;
        r.hit.bodyToken = 0;
    }
    q.service = nullptr;
}
void onFrame(cdal_context&) {
    if (phase.load(std::memory_order_acquire) != State::Pending) return;
    State expected = State::Pending;
    if (!phase.compare_exchange_strong(expected, State::Running, std::memory_order_acq_rel)) return;
    if (GetTickCount64() - job.time > maxAge || !foreground()) {
        reason(job, "stale request or game lost focus");
        job.service = nullptr;
    } else
        guarded(job);
    phase.store(State::Done, std::memory_order_release);
}

// Outside callbacks the worker owns the log, key polling and the next request.
bool option(const wchar_t* file, const wchar_t* name, float& target) {
    wchar_t buffer[64]{};
    const DWORD n = GetPrivateProfileStringW(L"Forward", name, L"unset", buffer, 64, file);
    if (!wcscmp(buffer, L"unset")) return true;
    if (!n || n >= 63) return false;
    wchar_t* end = nullptr;
    const float v = std::wcstof(buffer, &end);
    if (end == buffer || *end || !std::isfinite(v)) return false;
    target = v;
    return true;
}
bool config(const wchar_t* path, Config& c) {
    c = Config{};
    return option(path, L"Radius", c.radius) && option(path, L"Height", c.height) &&
           option(path, L"TiltDegrees", c.tilt) && option(path, L"Reach", c.reach) &&
           option(path, L"Lead", c.lead) && option(path, L"Lift", c.lift) && c.valid();
}
const World* getWorld(HMODULE mod) {
    if (!mod) return nullptr;
    auto raw = GetProcAddress(mod, "bsx_get_service");
    bsx_get_service_fn get{};
    static_assert(sizeof(get) == sizeof(raw));
    std::memcpy(&get, &raw, sizeof(raw));
    return get ? static_cast<const World*>(get(BSX_WORLD_SERVICE_V1)) : nullptr;
}
void sound(bool hit, bool error) {
    if (error) {
        Beep(425, 65);
        Sleep(50);
        Beep(425, 65);
    } else
        Beep(hit ? 1050 : 510, 105);
}
const char* keyName(Kind k) {
    return k == Kind::Study     ? "Study"
           : k == Kind::Crowd   ? "Crowd"
           : k == Kind::Down    ? "PgDn"
           : k == Kind::Vehicle ? "Ctrl+PgUp"
                                : "PgUp";
}
void report(const Request& q, long long freq) {
    if (q.playerKey)
        logLine("#%u %s actor=%u xyz=(%.3f %.3f %.3f) dir=(%.3f %.3f %.3f)", q.sequence, keyName(q.kind),
                q.playerKey, q.player.x, q.player.y, q.player.z, q.direction.x, q.direction.y, q.direction.z);
    if (q.kind == Kind::Crowd) reportCrowd(q, freq);
    if (q.kind == Kind::Study)
        logLine("STUDY step=%u calls=%u group_us=%.2f pos=%.3f,%.3f,%.3f rows=%u nearby=%u target=%u row=%u "
                "targetPos=%.3f,%.3f,%.3f",
                q.stage, q.used, freq ? 1e6 * q.groupTicks / static_cast<double>(freq) : 0., q.player.x,
                q.player.y, q.player.z, q.actorCount, q.nearby, q.targetKey, q.targetRow, q.target.x,
                q.target.y, q.target.z);
    bool hit = false;
    for (const Record& r : q.layers) {
        if (!r.desc.shape) continue;
        const auto& d = r.desc;
        const auto& h = r.hit;
        const double us = freq ? r.ticks * 1000000.0 / static_cast<double>(freq) : -1;
        logLine("#%u layer=0x%02X %s %s worldCalls=%u return=%u count=%u native_us=%.1f "
                "from=(%.3f %.3f %.3f) to=(%.3f %.3f %.3f)",
                q.sequence, d.layer, layerName(d.layer), label(r.result), r.dispatches, r.returned, r.count,
                us, d.start.x, d.start.y, d.start.z, d.end.x, d.end.y, d.end.z);
        logLine("#%u test=%s step=%u radius=%.3f height=%.3f initial=%u rawType=%u body=%u ownerStage=%u "
                "route=%u depth=%u row=%u geomError=%.5f",
                q.sequence, r.test, q.stage, d.radius, 2.f * (len(d.b) + d.radius), d.initial, r.hitType,
                r.bodyGroup, r.ownerStage, r.ownerRoute, r.sceneDepth, r.row, r.count ? residual(d, h) : 0.f);
        if (r.count || r.returned)
            logLine("#%u layer=0x%02X fraction=%.6f distance=%.4f travelled=%.4f "
                    "point=(%.3f %.3f %.3f) normal=(%.3f %.3f %.3f) actorKey=%u self=%d",
                    q.sequence, d.layer, h.fraction, h.distance,
                    r.result == Result::Hit ? h.fraction * len(d.end - d.start) : 0.f, h.point.x, h.point.y,
                    h.point.z, h.normal.x, h.normal.y, h.normal.z, r.actorKey, r.self ? 1 : 0);
        if (blocked(r.result)) hit = true;
    }
    if (q.error[0])
        logLine("#%u %s reason=%s exception=0x%08lX", q.sequence, q.stop ? "DISABLED" : "SKIP", q.error,
                q.exception);
    if (q.kind != Kind::Study && q.kind != Kind::Crowd) sound(hit, !!q.error[0]);
}
#include "monitor.inl"

bool disable(cdal::Feature& f, const std::string& err) {
    logLine("%s off on %s - %s", f.name().c_str(), cdal::build().c_str(), err.c_str());
    f.off(err);
    return false;
}
bool missing(cdal::Feature& f, const std::string& error) {
    logLine("%s off on %s - missing %s", f.name().c_str(), cdal::build().c_str(), error.c_str());
    return false;
}
bool setupOwner(cdal::Feature& feature) {
    std::string err;
    if (!feature.require({ids::ClientActorManager::FindActorScope, ids::ClientActorScope::Release,
                          ids::pa::ClientNormalInGameActor::vftable,
                          ids::pa::ClientChildOnlyInGameActor::vftable, ids::WorldSystem::sInstance,
                          ids::WorldSystem::ActorManager, ids::Actor::Key},
                         &err))
        return missing(feature, err);
    api.normalVt = cdal::address(ids::pa::ClientNormalInGameActor::vftable);
    api.childVt = cdal::address(ids::pa::ClientChildOnlyInGameActor::vftable);
    api.findScope = cdal::address(ids::ClientActorManager::FindActorScope);
    api.releaseScope = cdal::address(ids::ClientActorScope::Release);
    return (api.normalVt && api.childVt && api.findScope && api.releaseScope) ||
           disable(feature, "invalid scope lookup address");
}
bool setupType(cdal::Feature& feature, cdal::hooks::MidHook& trace) {
    std::string err;
    if (!feature.require({ids::PhysicsQuery::HitToRecord}, &err)) return missing(feature, err);
    trace = cdal::hooks::MidHook::create(ids::PhysicsQuery::HitToRecord, recordEntry, {owner, 0}, &err);
    return trace || disable(feature, err);
}
bool setupCamera(cdal::Feature& feature) {
    std::string err;
    if (!feature.require({ids::ViewRenderer::sInstance, ids::ViewRenderer::ActiveCameraReference,
                          ids::ViewRenderer::CameraPosition, ids::ViewRenderer::CameraDirection},
                         &err))
        return missing(feature, err);
    api.view = cdal::address(ids::ViewRenderer::sInstance);
    api.camera = cdal::value(ids::ViewRenderer::ActiveCameraReference).value_or(0);
    api.eye = cdal::value(ids::ViewRenderer::CameraPosition).value_or(0);
    api.axis = cdal::value(ids::ViewRenderer::CameraDirection).value_or(0);
    if (!api.view || !api.camera || !api.eye || !api.axis) return disable(feature, "invalid view fields");
    return true;
}
bool setupSample(cdal::Feature& feature, cdal::hooks::MidHook& trace) {
    std::string err;
    if (!feature.require({ids::PhysicsQuery::ShapeBufferQuery}, &err)) return missing(feature, err);
    if (cdal::build() != layoutBuild) return disable(feature, "no checked shape layout on this build");
    trace = cdal::hooks::MidHook::create(ids::PhysicsQuery::ShapeBufferQuery, nativeSample, {owner, 0}, &err);
    return trace || disable(feature, err);
}
bool setup(cdal::Feature& feature, cdal::hooks::MidHook& frame, cdal::hooks::MidHook& cast) {
    std::string err;
    if (!feature.require({ids::Game::Update, ids::PhysicsQuery::ShapeBufferQuery,
                          ids::PhysicsQuery::WorldCastShape, ids::WorldSystem::sInstance,
                          ids::WorldSystem::ActorManager, ids::ClientActorManager::ControlledActor,
                          ids::Actor::Key, ids::PhysicsWorld::Manager, ids::PhysicsWorld::ReaderInstance},
                         &err))
        return missing(feature, err);
    // The address IDs alone cannot validate a new build's unnumbered descriptor ABI.
    if (cdal::build() != layoutBuild) return disable(feature, "no checked shape layout on this build");
    api.world = cdal::address(ids::WorldSystem::sInstance);
    api.actors = cdal::value(ids::WorldSystem::ActorManager).value_or(0);
    api.controlled = cdal::value(ids::ClientActorManager::ControlledActor).value_or(0);
    api.key = cdal::value(ids::Actor::Key).value_or(0);
    api.manager = cdal::address(ids::PhysicsWorld::Manager);
    api.reader = cdal::address(ids::PhysicsWorld::ReaderInstance);
    api.cast = cdal::address(ids::PhysicsQuery::WorldCastShape);
    api.query = reinterpret_cast<Query>(cdal::address(ids::PhysicsQuery::ShapeBufferQuery));
    if (!api.world || !api.actors || !api.controlled || !api.key || !api.manager || !api.reader ||
        !api.cast || !api.query)
        return disable(feature, "invalid query address or field");
    cast = cdal::hooks::MidHook::create(ids::PhysicsQuery::WorldCastShape, castEntry, {owner, 0}, &err);
    if (!cast) return disable(feature, err);
    frame = cdal::hooks::MidHook::create(ids::Game::Update, onFrame, {owner, 0}, &err);
    if (!frame) {
        cast.reset();
        return disable(feature, err);
    }
    return true;
}

bool in_game_process() {
    wchar_t path[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 4);
    if (!n || n >= MAX_PATH * 4) return false;
    const wchar_t* name = path + n;
    while (name > path && name[-1] != L'\\' && name[-1] != L'/')
        --name;
    return CompareStringOrdinal(name, -1, L"CrimsonDesert.exe", -1, TRUE) == CSTR_EQUAL;
}
DWORD WINAPI start(LPVOID module) {
    wchar_t path[MAX_PATH * 4]{};
    const DWORD n = GetModuleFileNameW(static_cast<HMODULE>(module), path, MAX_PATH * 4);
    if (!n || n >= MAX_PATH * 4) return 1;
    const auto base = std::wstring(path, n).substr(0, std::wstring(path, n).find_last_of(L"\\/") + 1) +
                      L"CapsuleSweepProbe";
    stream = _wfsopen((base + L".log").c_str(), L"a", _SH_DENYWR);
    if (!stream) return 1;
    logLine("CapsuleSweepProbe example pid=%lu waiting for game startup", GetCurrentProcessId());
    Sleep(12000);
    if (!cdal::init()) {
        logLine("cdal::init failed - %s", cdal::last_error().c_str());
        std::fclose(stream);
        return 1;
    }
    logLine("CDAL build=%s", cdal::build().c_str());
    cdal::Feature active{owner, "Manual capsule queries"}, view{owner, "Forward camera"},
        passive{owner, "Native capsule examples"};
    cdal::Feature actors{owner, "Scoped actor lookup"}, types{owner, "Hit type witness"};
    cdal::hooks::MidHook cast, frame, trace, record;
    if (setup(active, frame, cast)) {
        const bool camera = setupCamera(view);
        const bool observed = setupSample(passive, trace);
        logLine("Native sample capture=%s", observed ? "on" : "off");
        scopedOwner = setupOwner(actors);
        const bool typed = setupType(types, record);
        logLine("Scoped lookup=%d hitType=%d", scopedOwner ? 1 : 0, typed ? 1 : 0);
        monitor(active, camera, base);
        if (scopedOwner) actors.off("manual test stopped");
        if (typed) types.off("manual test stopped");
        if (observed) passive.off("manual test stopped");
        if (camera) view.off("manual test stopped");
    }
    std::fclose(stream);
    return 0;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH && in_game_process()) {
        if (HANDLE t = CreateThread(nullptr, 0, start, module, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
