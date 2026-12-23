// Standalone executable. The production hooks only see test functions in this process.
#include "CapsuleSweepProbe.cpp"
#include <limits>
#include <cstdlib>

namespace {
int checks{};
#define CHECK(cond)                                                                                          \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(cond)) {                                                                                       \
            std::fprintf(stderr, "FAILED %s:%d %s\n", __FILE__, __LINE__, #cond);                            \
            std::exit(1);                                                                                    \
        }                                                                                                    \
    } while (false)
bool closeTo(float a, float b) {
    return std::fabs(a - b) < 0.0002f;
}
void geometryTests() {
    Config c{};
    const V pos = {10, 0, 20}, dueNorth = {0, 0, 1};
    V dir{};
    CHECK(heading(pos, {10, 1, 16}, {0, 0, 1}, dir) && closeTo(dir.z, 1));
    CHECK(heading(pos, {10, 1, 16}, {0, 0, -1}, dir) && closeTo(dir.z, 1));
    CHECK(!heading(pos, {10, 1, 16}, {0, 1, 0}, dir));
    CHECK(!heading(pos, {10, 1, 16}, {1, 0, 0}, dir));
    CHECK(!heading(pos, {10, 1, 16}, {NAN, 0, 0}, dir));
    CHECK(!heading(pos, {10, 1, 116}, {0, 0, -1}, dir));
    CHECK(c.valid());
    Descriptor custom{};
    CHECK(!segment(custom, pos, pos, dueNorth, .1f, 1.f, terrain));
    CHECK(!segment(custom, pos, pos + dueNorth, {}, .1f, 1.f, terrain));
    CHECK(!segment(custom, pos, pos + dueNorth, dueNorth, .1f, 1.f, 0));
    CHECK(!segment(custom, pos, pos + dueNorth, dueNorth, .1f, .1f, terrain));
    CHECK(segment(custom, pos, pos + dueNorth, {1, 1, 1}, .2f, 1.f, terrain));
    CHECK(closeTo(len(custom.b - custom.a), .6f));
    Hit inside{};
    inside.distance = -.12f;
    inside.normal = up;
    inside.point = pos + custom.a - up * .08f;
    CHECK(residual(custom, inside) < .001f);
    CHECK(closeTo(contactCorrection(inside).y, .145f));
    CHECK(layerFor(Kind::Down, 0) == terrain && layerFor(Kind::Down, 1) == barriers);
    CHECK(layerFor(Kind::Forward, 0) == terrain && layerFor(Kind::Forward, 1) == characters);
    CHECK(layerFor(Kind::Vehicle, 0) == vehicle && layerFor(Kind::Vehicle, 1) == pushable);
    auto d = make(Kind::Down, pos, {}, c, terrain);
    CHECK(moving(d) && d.kind == 2 && d.enabled == 1 && d.shape == 1 && d.quat[3] == 1);
    CHECK(d.layer == terrain && d.initial && d.option && !d.packedCoords);
    CHECK(closeTo(d.start.y + d.a.y - d.radius, 2.f));
    CHECK(closeTo(d.end.y + d.a.y - d.radius, -4.f));
    CHECK(closeTo(d.start.z, d.end.z) && closeTo(d.start.x, d.end.x));
    for (float angle : {0.f, 30.f, 45.f, 60.f, 90.f}) {
        c.tilt = angle;
        d = make(Kind::Forward, pos, dueNorth, c, characters);
        CHECK(moving(d) && d.layer == characters);
        CHECK(closeTo(len(d.b - d.a) + 2 * d.radius, c.height));
        CHECK(closeTo(d.start.y - std::fabs(d.b.y) - d.radius, c.lift));
        CHECK(closeTo(d.start.z - pos.z, c.lead) && closeTo(d.end.z - d.start.z, c.reach));
        CHECK(closeTo(d.start.y, d.end.y) && closeTo(d.start.x, d.end.x));
    }
    CHECK(closeTo(d.b.y, 0) && d.b.z > 0.5f);
    d.end = d.start;
    CHECK(!moving(d));
    c.tilt = -1;
    CHECK(!c.valid());
    c.tilt = 90;
    c.height = 0.72f;
    CHECK(!c.valid());
    c.height = 4;
    c.radius = 1.2f;
    CHECK(c.valid());
    c.lead = 0;
    CHECK(!c.valid());
    c.lead = 1;
    c.reach = std::numeric_limits<float>::infinity();
    CHECK(!c.valid());
    c.reach = 6;
    c.lift = NAN;
    CHECK(!c.valid());
    Config baseline;
    CHECK(config(L".\\probe-missing-defaults.ini", baseline));
    CHECK(closeTo(baseline.radius, 0.36f));
    wchar_t cwd[MAX_PATH]{}, temp[MAX_PATH]{};
    const DWORD n = GetCurrentDirectoryW(MAX_PATH, cwd);
    CHECK(n > 0 && n < MAX_PATH && GetTempFileNameW(cwd, L"csp", 0, temp));
    CHECK(WritePrivateProfileStringW(L"Forward", L"Radius", L"0.65", temp));
    CHECK(WritePrivateProfileStringW(L"Forward", L"TiltDegrees", L"90", temp));
    CHECK(config(temp, baseline) && closeTo(baseline.radius, 0.65f) && closeTo(baseline.tilt, 90));
    CHECK(WritePrivateProfileStringW(L"Forward", L"Height", L"1.0", temp));
    CHECK(!config(temp, baseline));
    CHECK(WritePrivateProfileStringW(L"Forward", L"Height", L"2.8m", temp));
    CHECK(!config(temp, baseline));
    CHECK(WritePrivateProfileStringW(L"Forward", L"Height", L"2.8", temp));
    CHECK(config(temp, baseline) && closeTo(baseline.height, 2.8f));
    CHECK(DeleteFileW(temp));
}
void outputTests() {
    Output out;
    out.slot.normal.y = 1;
    auto read = [&](unsigned returned, unsigned dispatch = 1, U32 type = 2) {
        return classify(out, returned, dispatch, 6, type);
    };
    CHECK(read(0) == Result::Miss);
    CHECK(read(0, 0) == Result::Unconfirmed && read(0, 2) == Result::Unconfirmed);
    CHECK(read(1) == Result::Invalid);
    out.array.count = 1;
    CHECK(read(0) == Result::Invalid);
    out.slot.distance = 3;
    out.slot.fraction = .5f;
    CHECK(read(1) == Result::Hit);
    out.slot.distance = 0;
    out.slot.fraction = 0;
    CHECK(read(1) == Result::Contact);
    CHECK(read(1, 1, 5) == Result::Contact && blocked(Result::Contact));
    CHECK(!std::strcmp(label(Result::Contact), "CONTACT"));
    out.slot.distance = -0.02f;
    out.slot.fraction = -.02f;
    CHECK(read(1, 1, 0) == Result::Contact && read(1) == Result::Contact);
    CHECK(read(1, 1, 5) == Result::Overlap && blocked(Result::Overlap));
    CHECK(!std::strcmp(label(Result::Overlap), "OVERLAP"));
    out.slot.distance = 0;
    out.slot.fraction = -.0001f;
    CHECK(read(1, 1, 5) == Result::Invalid);
    out.slot.distance = -1.5f;
    out.slot.fraction = -1.5f;
    CHECK(read(1, 1, 5) == Result::Overlap);
    out.slot.fraction = -.25f;
    CHECK(read(1) == Result::Invalid);
    out.slot.distance = 3;
    out.slot.fraction = .1f;
    CHECK(read(1) == Result::Invalid);
    out.slot.distance = 7;
    CHECK(read(1) == Result::Invalid);
    out.slot.distance = 3;
    out.slot.fraction = 1.1f;
    CHECK(read(1) == Result::Invalid);
    out.slot.fraction = .5f;
    out.slot.normal.z = NAN;
    CHECK(read(1) == Result::Invalid);
    out.slot.normal.z = 1;
    out.handle.owned = &out.array;
    CHECK(read(1) == Result::Invalid);
    out.handle.owned = nullptr;
    out.array.count = 2;
    CHECK(read(1) == Result::Invalid);
    out.array.count = 1;
    out.array.data = nullptr;
    CHECK(read(1) == Result::Invalid);
    out.array.data = &out.slot;
    out.guard = 0;
    CHECK(read(1) == Result::Invalid);
}
void listTests() {
    HitList list;
    CHECK(reinterpret_cast<Ptr>(list.data) == reinterpret_cast<Ptr>(&list) + 0x10 && list.intact());
    list.count = HitList::limit;
    CHECK(list.intact());
    ++list.count;
    CHECK(!list.intact());
    list.count = 0;
    list.guard = 0;
    CHECK(!list.intact() && !list.grown());
    list.guard = HitList::mark;
    list.capacity *= 2;
    CHECK(list.grown() && !list.intact());
    list.capacity = HitList::limit;
    list.data = nullptr;
    CHECK(list.grown() && !list.intact());
    Sweep s;
    using Want = Sweep::Want;
    CHECK(!s.first(Want::Anything) && !s.has(0) && !s.has(5));
    s.kept = 2;
    s.bodies[1].actorKey = 7;
    s.keys[0] = 5;
    CHECK(s.first(Want::Anything) == &s.bodies[0] && s.first(Want::Unnamed) == &s.bodies[0]);
    CHECK(s.first(Want::Actor) == &s.bodies[1] && s.has(5) && !s.has(0));
    s.bodies[0].actorKey = 7;
    CHECK(!s.first(Want::Unnamed) && s.first(Want::Actor) == &s.bodies[0]);
}

void spanTests() {
    Record a{}, b{};
    a.result = b.result = Result::Hit;
    a.actorKey = b.actorKey = 71;
    a.hit.point = {.55f, 1, 2};
    b.hit.point = {-.55f, 1, 2};
    CHECK(!surfaceSpan(a, b, 71, east));
    a.bodyGroup = 1;
    b.bodyGroup = 2;
    CHECK(!surfaceSpan(a, b, 71, east));
    b.bodyGroup = 1;
    CHECK(closeTo(surfaceSpan(a, b, 71, east), 1.1f));
    CHECK(!surfaceSpan(b, a, 71, east) && !surfaceSpan(a, b, 71, north));
    CHECK(!surfaceSpan(a, b, 72, east));
    b.actorKey = 72;
    CHECK(!surfaceSpan(a, b, 71, east));
    b.actorKey = 71;
    for (const auto status : {Result::Miss, Result::Contact, Result::Overlap, Result::Invalid}) {
        b.result = status;
        CHECK(!surfaceSpan(a, b, 71, east));
    }
}

struct alignas(16) Block {
    unsigned char mem[1024]{};
    Ptr addr() { return reinterpret_cast<Ptr>(mem); }
    template <class T> void put(Ptr i, const T& v) {
        CHECK(i + sizeof(v) <= sizeof(mem));
        std::memcpy(&mem[i], &v, sizeof(v));
    }
    void set(Ptr i, Block& b) { put(i, b.addr()); }
};
Block worldRoot, world, actors, player, secondary, phys, ctx, managerRoot, manager, live, reader, vtbl;
Block rendererRoot, renderer, eye, source, link;
Block horse, playerSource, playerLink, horseSource, horseLink;
Player playerSnapshot{};
World service{};
unsigned calls{}, casts{}, mode{};
constexpr U32 playerKey = 381, npcKey = 977, horseKey = 512;
bool staleActor = false, street = false, horseBelow = true;
double horseAhead = .2, personAside = 0;
unsigned extraHits = 0;
enum class Street { Busy, Grown, Twice, Empty, PersonGone } scene = Street::Busy;
__declspec(noinline) void mockWorld(unsigned id) {
    casts += id;
    if (id > 1) casts = 0;
}
using WorldCall = void (*)(unsigned);
volatile WorldCall worldCall = &mockWorld;
// The game appends to the caller's list, closest first, and only this slot order proves the owner lookup.
std::uint8_t mockStreet(const Descriptor* d, Handle* h) {
    auto& list = *reinterpret_cast<HitList*>(h->borrowed);
    CHECK(!h->owned && list.count == 0 && list.capacity == HitList::limit && list.data == list.records);
    CHECK(d->radius > 0 && d->shape == 1 && (d->layer == allObjects || d->layer == onlyCharacter));
    worldCall(1);
    if (scene == Street::Grown) {
        list.capacity *= 2;
        return 1;
    }
    if (scene == Street::Twice) worldCall(1);
    if (scene == Street::Empty) return 0;
    const float travel = len(d->end - d->start);
    const auto add = [&](float distance, Ptr from) {
        Hit& hit = list.records[list.count];
        hit.distance = distance;
        hit.fraction = distance < 0 ? distance : distance / travel;
        hit.normal = {0, 1, 0};
        hit.point = d->start;
        hit.source = from;
        hit.bodyToken = 100 + list.count;
        Block raw{};
        raw.put(off::hitType, distance < 0 ? U32{5} : U32{2});
        cdal_context regs{};
        regs.rdx = raw.addr();
        regs.r8 = reinterpret_cast<Ptr>(&hit);
        recordEntry(regs);
        regs.r8 += 4; // not the start of a record
        recordEntry(regs);
        regs.r8 = reinterpret_cast<Ptr>(&list.records[HitList::limit]);
        recordEntry(regs);
        ++list.count;
    };
    add(-.3f, playerSource.addr());
    add(-.2f, horseSource.addr());
    for (unsigned i = 0; i < extraHits; ++i)
        add(1.f, horseSource.addr());
    if (scene != Street::PersonGone) add(3.f, source.addr());
    if (d->layer == allObjects) add(4.f, 0);
    return 1;
}
__declspec(noinline) std::uint8_t mockQuery(void* context, const Descriptor* d, std::uint8_t collector,
                                            Handle* h, float arg) {
    ++calls;
    CHECK(context == ctx.mem && arg == 1.f);
    if (collector == 3) return mockStreet(d, h);
    CHECK(collector == 0);
    CHECK(h && h->borrowed && h->borrowed->count == 0 && h->borrowed->capacity == 1 && !h->owned);
    CHECK(d->radius > 0 && d->kind == 2 && d->shape == 1 && d->initial <= 1 && d->option);
    if (mode == 1) return 0;
    worldCall(1);
    if (mode == 2) {
        h->borrowed->capacity = 2;
        return 0;
    }
    if (mode == 3) {
        worldCall(1);
        return 0;
    }
    if (mode == 4) return 0;
    if (mode == 5) player.put(api.key, U32{13});
    if (mode == 6 && d->ignoreSource == source.addr()) return 0;
    if (d->layer != terrain && mode != 6) return 0;
    h->borrowed->count = 1;
    Hit& hit = *h->borrowed->data;
    hit.fraction = .25f;
    hit.distance = len(d->end - d->start) * .25f;
    hit.normal = {0, 1, 0};
    hit.point = d->start + (d->end - d->start) * .25f;
    hit.source = source.addr();
    hit.bodyToken = 42;
    hit.querySide[0] = 123;
    hit.packed[0] = 123;
    if (mode >= 7 && calls == 5) {
        // Study step 1 makes the short inward cast after the ground and three test paths.
        hit.distance = hit.fraction = mode == 7 ? 0.f : -.12f;
        Block raw{};
        raw.put(off::hitType, mode == 7 ? U32{2} : U32{5});
        cdal_context regs{};
        regs.rdx = raw.addr();
        regs.r8 = reinterpret_cast<Ptr>(&hit);
        if (mode == 9) ++regs.r8; // A different slot must not authorize recovery.
        recordEntry(regs);
    }
    return 1;
}
std::uint8_t faultQuery(void*, const Descriptor*, std::uint8_t, Handle*, float) {
    RaiseException(0xe0001234, 0, 0, nullptr);
    return 0;
}
void fixture() {
    api.world = worldRoot.addr();
    api.manager = managerRoot.addr();
    api.reader = reader.addr();
    api.actors = 16;
    api.controlled = 24;
    api.key = 48;
    api.cast = reinterpret_cast<Ptr>(&mockWorld);
    api.query = &mockQuery;
    worldRoot.set(0, world);
    world.set(api.actors, actors);
    actors.set(api.controlled, player);
    player.put(api.key, playerKey);
    secondary.put(api.key, npcKey);
    world.set(off::physicsManager, phys);
    phys.set(off::physicsContext, ctx);
    managerRoot.set(0, manager);
    manager.set(off::liveWorld, live);
    reader.set(0, vtbl);
    live.set(off::worldQueryBase, vtbl);
    vtbl.put(off::castSlot, api.cast);
    source.set(off::sourceLink, link);
    link.put(off::sceneReference, secondary.addr() + off::sceneBase);
    api.view = rendererRoot.addr();
    api.camera = 16;
    api.eye = 32;
    api.axis = 48;
    rendererRoot.set(0, renderer);
    renderer.set(api.camera, eye);
    renderer.put(api.eye, V{1, 2, -1});
    renderer.put(api.axis, V{0, 0, -1});
    playerSnapshot.struct_size = sizeof(Player);
    playerSnapshot.controlled_actor = player.addr();
    playerSnapshot.controlled_key = playerKey;
    playerSnapshot.world_ready = playerSnapshot.has_position = 1;
    playerSnapshot.position[0] = 1;
    playerSnapshot.position[1] = 0;
    playerSnapshot.position[2] = 3;
    service.api_version = 1;
    service.struct_size = offsetof(World, raycast); // BSX before the raycast was added
    service.snapshot_player_state = [](void*, Player* p, char*, size_t) {
        *p = playerSnapshot;
        return BSX_OK;
    };
    service.snapshot_actors = [](void*, bsx_world_actor_v1* rows, size_t limit, size_t* n, size_t* total,
                                 char*, size_t) {
        CHECK(limit >= 1);
        rows[0].actor = secondary.addr();
        rows[0].has_position = 1;
        rows[0].position[0] = 4;
        rows[0].position[2] = 5;
        rows[0].has_character_row = 1;
        rows[0].character_row = 99;
        rows[0].key = staleActor ? 2 : npcKey;
        *n = *total = 1;
        if (street) {
            CHECK(limit >= 2);
            rows[0].position[0] = 1.1;
            rows[1] = rows[0];
            rows[1].actor = horse.addr();
            rows[1].key = horseKey;
            rows[1].position[0] = 1.1;
            rows[1].position[1] = horseBelow ? -1.47 : 0;
            rows[1].position[2] = 3 + horseAhead;
            rows[0].position[1] = rows[1].position[1]; // the person stands on the horse's ground
            if (personAside > 0) {
                rows[0].position[0] = 1 + personAside;
                rows[0].position[2] = 3;
            }
            *n = *total = 2;
        }
        return BSX_OK;
    };
}
__declspec(noinline) int mockFrame(int k) {
    return 7 * k + 3;
}
using FrameCall = int (*)(int);
volatile FrameCall frameCall = &mockFrame;
void runGuardedFrame(cdal_context&) {
    guarded(job);
}
void integrationTests() {
    CHECK(!in_game_process());
    fixture();
    CHECK(validAddress(api.cast));
    CHECK(contextFor(playerSnapshot) == ctx.addr());
    CHECK(!pointerAt(0) && !pointerAt(65536));
    std::string err;
    auto cast = cdal::hooks::MidHook::create_at(api.cast, castEntry, {owner, 0}, &err);
    CHECK(cast);
    auto trace =
        cdal::hooks::MidHook::create_at(reinterpret_cast<Ptr>(api.query), nativeSample, {owner, 0}, &err);
    CHECK(trace);
    auto frame =
        cdal::hooks::MidHook::create_at(reinterpret_cast<Ptr>(&mockFrame), runGuardedFrame, {owner, 0}, &err);
    CHECK(frame);
    auto run = [](Kind kind = Kind::Down) {
        job = Request{};
        job.kind = kind;
        job.service = &service;
        calls = casts = 0;
        CHECK(frameCall(5) == 38 && !issuing);
        CHECK(!job.service && !job.layers[0].hit.source);
    };
    run();
    CHECK(calls == 2 && casts == 2 && !job.stop && !job.error[0]);
    CHECK(job.layers[0].result == Result::Hit && job.layers[1].result == Result::Miss);
    CHECK(job.layers[0].actorKey == npcKey && !job.layers[0].self && samplesTaken == 0);
    CHECK(!job.layers[0].hit.querySide[0] && !job.layers[0].hit.packed[0]);
    run(Kind::Forward);
    CHECK(!job.stop && calls == 2 && closeTo(job.direction.z, 1.f));
    CHECK(job.layers[0].desc.layer == terrain && job.layers[1].desc.layer == characters);
    run(Kind::Vehicle);
    CHECK(!job.stop && calls == 2 && !job.error[0]);
    CHECK(job.layers[0].desc.layer == vehicle && job.layers[1].desc.layer == pushable);
    CHECK(job.layers[0].result == Result::Miss && job.layers[1].result == Result::Miss);
    Block node{}, parts{}, binding{}, holder{}, parent{}, plink{};
    link.put(off::sceneReference, node.addr() + off::sceneBase);
    node.set(off::sceneParts, parts);
    parts.set(off::actorBinding, binding);
    binding.set(off::bindingScope, holder);
    holder.put(off::scopeValid, std::uint8_t{1});
    holder.set(off::scopePointer, secondary);
    run();
    CHECK(job.layers[0].actorKey == npcKey && job.layers[0].sceneDepth == 1);
    holder.put(off::scopeValid, std::uint8_t{0});
    run();
    CHECK(!job.layers[0].actorKey);
    holder.put(off::scopeValid, std::uint8_t{1});
    node.put(off::sceneParts, Ptr{0});
    node.set(off::parent, plink);
    plink.put(off::sceneReference, parent.addr() + off::sceneBase);
    parent.set(off::sceneParts, parts);
    run();
    CHECK(job.layers[0].actorKey == npcKey && job.layers[0].sceneDepth == 2);
    parent.put(off::sceneParts, Ptr{0});
    parent.set(off::parent, plink);
    run();
    CHECK(!job.layers[0].actorKey);
    link.put(off::sceneReference, secondary.addr() + off::sceneBase);
    staleActor = true;
    run();
    CHECK(!job.layers[0].actorKey);
    staleActor = false;
    link.put(off::sceneReference, player.addr() + off::sceneBase);
    run();
    CHECK(job.layers[0].actorKey == playerKey && job.layers[0].self);
    playerSnapshot.in_cutscene = 1;
    run();
    CHECK(!calls && job.error[0]);
    playerSnapshot.in_cutscene = 0;
    playerSnapshot.world_ready = 0;
    run();
    CHECK(!calls && job.error[0]);
    playerSnapshot.world_ready = 1;
    playerSnapshot.has_position = 0;
    run();
    CHECK(!calls && job.error[0]);
    playerSnapshot.has_position = 1;
    playerSnapshot.controlled_key++;
    run();
    CHECK(!calls && job.error[0]);
    playerSnapshot.controlled_key--;
    renderer.put(api.axis, V{0, 1, 0});
    run(Kind::Forward);
    CHECK(!calls && job.error[0]);
    run();
    CHECK(calls == 2);
    vtbl.set(off::castSlot, eye);
    run();
    CHECK(!calls && job.error[0]);
    vtbl.put(off::castSlot, api.cast);
    mode = 1;
    run();
    CHECK(job.stop && calls == 1 && job.layers[0].result == Result::Unconfirmed);
    mode = 2;
    run();
    CHECK(job.stop && calls == 1 && job.layers[0].result == Result::Invalid);
    mode = 3;
    run();
    CHECK(job.stop && casts == 2 && job.layers[0].result == Result::Unconfirmed);
    mode = 4;
    run();
    CHECK(calls == 2 && !job.stop && job.layers[0].result == Result::Miss);
    mode = 5;
    run();
    CHECK(calls == 1 && job.error[0] && !job.stop);
    player.put(api.key, playerKey);
    mode = 0;
    mode = 6;
    link.put(off::sceneReference, secondary.addr() + off::sceneBase);
    unsigned total = 0;
    for (unsigned step = 0; step < stageCount; ++step) {
        job = Request{};
        job.kind = Kind::Study;
        job.stage = step;
        job.service = &service;
        calls = casts = 0;
        CHECK(frameCall(5) == 38 && !issuing);
        CHECK(!job.error[0] && !job.stop && job.used == calls && calls <= 8 && calls == casts);
        if (step == 0) CHECK(calls == 8 && closeTo(job.layers[5].desc.b.y, 0.f));
        if (step == 1) CHECK(calls == 5);
        if (step == 6) CHECK(calls == 1);
        if (step == 7) CHECK(calls == 4);
        if (step == 8) CHECK(calls == 8);
        if (step == actorStart) CHECK(calls == 8 && job.targetKey == npcKey && job.targetRow == 99);
        if (step == actorStart + 1) CHECK(calls == 8 && job.layers[7].result == Result::Miss);
        for (const Record& r : job.layers)
            CHECK(!r.hit.source && !r.desc.ignoreSource && !r.hit.bodyToken);
        total += calls;
    }
    CHECK(total > 180);
    for (mode = 7; mode <= 9; ++mode) {
        job = Request{};
        job.kind = Kind::Study;
        job.stage = 1;
        job.service = &service;
        calls = casts = 0;
        CHECK(frameCall(5) == 38 && !issuing);
        CHECK(!job.error[0] && !job.stop && job.used == calls && calls == casts);
        CHECK(job.layers[4].bodyGroup == 1 && !job.layers[4].hit.bodyToken);
        if (mode == 8) {
            CHECK(calls == 8 && job.layers[4].result == Result::Overlap);
            CHECK(closeTo(job.layers[5].desc.start.y - job.layers[4].desc.start.y, .145f));
            CHECK(!job.layers[7].desc.initial);
        } else
            CHECK(calls == 5 && job.layers[4].result == Result::Contact);
    }
    mode = 0;
    // The rider at (1, 0, 3) looks along +z. The horse is under them, one person stands two metres ahead.
    street = true;
    horse.put(api.key, horseKey);
    playerSource.set(off::sourceLink, playerLink);
    playerLink.put(off::sceneReference, player.addr() + off::sceneBase);
    horseSource.set(off::sourceLink, horseLink);
    horseLink.put(off::sceneReference, horse.addr() + off::sceneBase);
    renderer.put(api.axis, V{0, 0, -1});
    const auto walk = [&] {
        run(Kind::Crowd);
        for (const Sweep& s : job.sweeps)
            CHECK(!s.invalid && !s.unsorted && s.dispatches <= 1);
    };
    walk();
    const Sweep &all = job.sweeps[0], &people = job.sweeps[1];
    CHECK(!job.error[0] && !job.stop && calls == 4 && casts == 4);
    CHECK(job.layers[0].desc.layer == allObjects && job.layers[1].desc.layer == terrain);
    CHECK(job.mountKey == horseKey && closeTo(job.mountBelow, 1.47f));
    CHECK(closeTo(all.bodies[0].point.z, 3.f));
    CHECK(closeTo(job.layers[0].desc.start.y - job.cfg.lift - .5f * job.cfg.height, -1.47f));
    CHECK(all.done && all.layer == allObjects && all.count == 4 && all.mine == 2 && all.actors == 1 &&
          all.unknown == 1);
    CHECK(all.keys[0] == playerKey && all.keys[1] == horseKey && all.keys[2] == npcKey && !all.keys[3]);
    using Want = Sweep::Want;
    CHECK(all.kept == 2 && all.first(Want::Anything) == &all.bodies[0] && all.bodies[0].actorKey == npcKey);
    CHECK(all.bodies[0].result == Result::Hit && closeTo(all.bodies[0].distance, 3.f));
    CHECK(closeTo(all.first(Want::Unnamed)->distance, 4.f));
    CHECK(people.layer == onlyCharacter && people.count == 3 && people.first(Want::Actor)->row == 99);
    CHECK(job.expected == 1 && job.found == 1 && !job.missedCount && job.nearby == 1);
    personAside = .5; // next to your horse and listed first
    walk();
    CHECK(job.mountKey == horseKey && all.mine == 2 && all.actors == 1);
    horseAhead = .9; // it trots ahead of its last known place
    walk();
    CHECK(job.mountKey == horseKey && all.mine == 2);
    horseAhead = 2; // you got off, or it was never yours
    walk();
    CHECK(job.mountKey == npcKey);
    horseAhead = .2;
    personAside = 0;
    walk();
    CHECK(job.mountKey == horseKey);
    horseBelow = false; // as high as you are: somebody else, however close
    walk();
    CHECK(!job.mountKey && all.mine == 1 && all.actors == 2 && all.bodies[0].actorKey == horseKey);
    CHECK(all.bodies[0].result == Result::Overlap && job.expected == 2 && job.found == 2 && job.nearby == 2);
    horseBelow = true;
    scene = Street::PersonGone; // from the sweep, but not from the actor list
    walk();
    CHECK(job.expected == 1 && !job.found && job.missedCount == 1 && job.missed[0] == 99 && !job.missedOnAll);
    CHECK(!all.first(Want::Actor) && all.first(Want::Anything) && !all.first(Want::Anything)->actorKey);
    scene = Street::Busy;
    extraHits = 100; // your own hits never push out the others
    walk();
    CHECK(all.count == 104 && all.kept == 2 && all.mine == 102 && all.actors == 1 && job.found == 1);
    CHECK(all.first(Want::Actor)->actorKey == npcKey && all.first(Want::Unnamed));
    extraHits = 0;
    scene = Street::Empty;
    walk();
    CHECK(!job.error[0] && all.done && !all.count && !all.first(Want::Anything) && job.expected == 1 &&
          !job.found);
    for (const Street broken : {Street::Grown, Street::Twice}) {
        scene = broken;
        run(Kind::Crowd);
        CHECK(job.stop && job.error[0] && !job.sweeps[1].done);
    }
    street = false;
    CHECK(samplesTaken == 0);
    Descriptor d = make(Kind::Down, {1, 2, 3}, {}, {}, terrain);
    Output o;
    CHECK(api.query(ctx.mem, &d, 0, &o.handle, 1.f) == 1 && samplesTaken == 1 && samples[0].ready);
    CHECK(samples[0].layer == terrain && samples[0].kind == 2 && !issuing);
    api.query = &faultQuery;
    job = Request{};
    job.service = &service;
    guarded(job);
    CHECK(job.stop && job.exception == 0xe0001234 && !issuing && job.layers[0].result == Result::Fault);
    job = Request{};
    guarded(job);
    CHECK(job.error[0] && !job.stop);
    cdal_context regs{};
    job = Request{};
    job.time = GetTickCount64() - maxAge - 1;
    phase = State::Pending;
    onFrame(regs);
    CHECK(phase == State::Done && job.error[0] && !job.stop);
    phase = State::Running;
    onFrame(regs);
    CHECK(phase == State::Running);
}
} // namespace
int main() {
    geometryTests();
    outputTests();
    listTests();
    spanTests();
    integrationTests();
    std::printf("%d checks passed with synthetic world, game frame and native collector\n", checks);
}
