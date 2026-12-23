// Geometry, native query layout and closest-hit validation for CapsuleSweepProbe.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace sweep {
using U32 = std::uint32_t;
using Ptr = std::uintptr_t;

struct V {
    float x, y, z;
};
inline V operator+(V a, V b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
inline V operator-(V a, V b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
inline V operator*(V a, float b) {
    return {a.x * b, a.y * b, a.z * b};
}
inline float dot(V a, V b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline float len(V a) {
    return std::sqrt(dot(a, a));
}
inline bool sane(V a) {
    return std::fabs(a.x) < 1000000 && std::fabs(a.y) < 1000000 && std::fabs(a.z) < 1000000;
}
inline bool heading(V player, V camera, V axis, V& dir) {
    if (!sane(player) || !sane(camera) || !sane(axis)) return false;
    const V delta = player - camera;
    if (len(delta) > 45 || len(axis) < 0.80f || len(axis) > 1.20f) return false;
    axis.y = 0;
    const float h = len(axis);
    if (h < 0.15f) return false;
    dir = axis * (1.f / h);
    // The renderer stores a basis vector. Orient its sign using a third-person view.
    const float facing = dot(delta, dir);
    if (std::fabs(facing) < 0.15f) return false;
    if (facing < 0) dir = dir * (-1.f);
    return true;
}

struct Config {
    float radius = 0.36f, height = 1.80f, tilt = 0, reach = 6, lead = 1.25f, lift = 0.18f;
    bool valid() const {
        return radius >= 0.1f && radius <= 1.5f && height >= 2 * radius + 0.02f && height <= 5 && tilt >= 0 &&
               tilt <= 90 && reach >= 0.5f && reach <= 20 && lead >= 0.5f && lead <= 6 && lift >= 0 &&
               lift <= 2;
    }
};
// These values are query enums from two 4090 registration paths, not bit masks.
// They move with a game update: on 1.0.0.3850 every one is lower by 1 (All is 0x3e).
// A number from another build gives no error, only other hits.
// Do not use a layer number as proof of which body was hit.
constexpr U32 terrain = 0x56, vehicle = 0x58, characters = 0x59, barriers = 0x5b, pushable = 0x61;
constexpr U32 allObjects = 0x3f, excludeCharacter = 0x42, onlyCharacter = 0x46;
enum class Kind { Down, Forward, Vehicle, Study, Crowd };
inline U32 layerFor(Kind kind, unsigned index) {
    if (kind == Kind::Vehicle) return index == 0 ? vehicle : pushable;
    if (index == 0) return terrain;
    return kind == Kind::Down ? barriers : characters;
}
inline const char* layerName(U32 id) {
    switch (id) {
    case allObjects:
        return "All";
    case excludeCharacter:
        return "All_excludeCharacter";
    case onlyCharacter:
        return "Character";
    case terrain:
        return "Terrain";
    case vehicle:
        return "TerrainForVehicle";
    case characters:
        return "TerrainAndOtherCharacter";
    case barriers:
        return "TerrainAndAllBarrier";
    case pushable:
        return "TerrainWithPushableDynamicObject";
    default:
        return "unknown";
    }
}
enum class State { Idle, Pending, Running, Done };

// 4090 layout inferred from the game's shape constructor and a moving capsule caller.
// Both sphere centers are shape-local. The segment in world space translates the shape.
struct Descriptor {
    std::uint16_t kind;
    std::uint8_t enabled, reserved3;
    U32 flags, layer;
    std::uint8_t reserved0c[4];
    Ptr ignoreOwner, reserved18, ignoreSource;
    std::uint16_t shape, reserved2a;
    V a, b;
    float radius;
    V start, end;
    std::uint8_t packed[0x20];
    float quat[4];
    std::uint8_t initial, option, packedCoords, reserved93;
    U32 tail[5];
};
static_assert(sizeof(Descriptor) == 0xa8 && offsetof(Descriptor, layer) == 8 &&
              offsetof(Descriptor, ignoreSource) == 0x20 && offsetof(Descriptor, shape) == 0x28 &&
              offsetof(Descriptor, a) == 0x2c && offsetof(Descriptor, b) == 0x38 &&
              offsetof(Descriptor, radius) == 0x44 && offsetof(Descriptor, start) == 0x48 &&
              offsetof(Descriptor, end) == 0x54 && offsetof(Descriptor, quat) == 0x80 &&
              offsetof(Descriptor, initial) == 0x90 && offsetof(Descriptor, packedCoords) == 0x92 &&
              std::is_trivially_copyable_v<Descriptor>);

inline Descriptor make(Kind kind, V pos, V forward, const Config& cfg, U32 layer) {
    Descriptor d{};
    d.kind = 2;
    d.enabled = 1;
    d.layer = layer;
    d.shape = 1;
    d.initial = d.option = 1;
    d.quat[3] = 1;
    const bool down = kind == Kind::Down;
    const Config c = down ? Config{} : cfg; // fixed baseline for comparing game sessions
    const float t = c.tilt * 0.017453292519943295f;
    const V axis = (down ? V{} : forward) * std::sin(t) + V{0, std::cos(t), 0};
    d.radius = c.radius;
    d.b = axis * (0.5f * c.height - c.radius);
    d.a = d.b * (-1.f);
    const float floorOffset = c.radius + std::fabs(d.b.y);
    d.start = pos + V{0, floorOffset + (down ? 2.f : c.lift), 0};
    if (!down) d.start = d.start + forward * c.lead;
    d.end = d.start + (down ? V{0, -6, 0} : forward * c.reach);
    return d;
}
inline bool moving(const Descriptor& d) {
    const float travel = len(d.end - d.start);
    return d.shape == 1 && !d.packedCoords && sane(d.start) && sane(d.end) && sane(d.a) && sane(d.b) &&
           d.radius > 0 && d.radius < 20 && travel > 0.001f && travel < 1000;
}

struct Hit {
    float fraction, distance;
    V point;
    std::uint8_t packed[16];
    V normal;
    std::uint8_t querySide[16];
    std::uint64_t bodyToken;
    U32 shapeKey;
    std::uint16_t material, pad;
    Ptr source;
};
struct Array {
    Hit* data;
    U32 count, capacity;
    std::uint64_t extra;
};
struct Handle {
    Array* borrowed;
    Array* owned;
};
static_assert(sizeof(Hit) == 0x58 && offsetof(Hit, fraction) == 0 && offsetof(Hit, distance) == 4 &&
              offsetof(Hit, point) == 8 && offsetof(Hit, normal) == 0x24 &&
              offsetof(Hit, bodyToken) == 0x40 && offsetof(Hit, source) == 0x50);
static_assert(sizeof(Array) == 0x18 && offsetof(Array, capacity) == 0xc && sizeof(Handle) == 16);

// Closest collector only. The others can return more than one hit: use HitList for them.
struct Output {
    alignas(16) Hit slot{};
    std::uint64_t guard = 0x1AB321FCA59E7D04ull;
    Array array{&slot, 0, 1, 0};
    Handle handle{&array, nullptr};
    Output() { slot.fraction = 1; }
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    bool intact() const {
        return guard == 0x1AB321FCA59E7D04ull && handle.borrowed == &array && !handle.owned &&
               array.data == &slot && array.count <= 1 && array.capacity == 1 && !array.extra;
    }
};
static_assert(offsetof(Output, guard) == sizeof(Hit));
enum class Result { Skipped, Miss, Hit, Contact, Overlap, Unconfirmed, Invalid, Fault };
inline bool blocked(Result r) {
    return r == Result::Hit || r == Result::Contact || r == Result::Overlap;
}
inline const char* label(Result r) {
    switch (r) {
    case Result::Miss:
        return "MISS";
    case Result::Hit:
        return "HIT";
    case Result::Contact:
        return "CONTACT";
    case Result::Overlap:
        return "OVERLAP";
    case Result::Unconfirmed:
        return "UNCONFIRMED";
    case Result::Invalid:
        return "INVALID";
    case Result::Fault:
        return "FAULT";
    default:
        return "SKIPPED";
    }
}
inline Result judge(const Hit& h, float travel, U32 hitType) {
    if (!sane(h.point) || !sane(h.normal) || !std::isfinite(h.fraction) || !std::isfinite(h.distance) ||
        !std::isfinite(travel) || travel <= 0 || h.fraction > 1.001f || h.distance > travel + 0.01f ||
        len(h.normal) < 0.95f || len(h.normal) > 1.05f)
        return Result::Invalid;
    if (h.distance <= 0 || h.fraction <= 0) {
        // The penetration arm of HitToRecord copies the same signed value twice.
        // Multiplying a negative fraction by the path length changes the depth.
        if (h.distance == 0 && h.fraction == 0) return Result::Contact;
        if (h.distance >= 0 || h.fraction >= 0 || std::fabs(h.fraction - h.distance) > 0.001f)
            return Result::Invalid;
        // A missing type witness still blocks travel, but cannot justify a correction.
        return hitType == 5 ? Result::Overlap : Result::Contact;
    }
    return std::fabs(h.distance - h.fraction * travel) <= 0.01f ? Result::Hit : Result::Invalid;
}
inline Result classify(const Output& o, unsigned returned, unsigned dispatches, float travel, U32 hitType) {
    if (!o.intact() || returned > 1 || returned != o.array.count) return Result::Invalid;
    if (dispatches != 1) return Result::Unconfirmed;
    return returned == 0 ? Result::Miss : judge(o.slot, travel, hitType);
}

// How the game collects the hits of one query. The other modes: 1 stops at the first accepted hit, 2 keeps
// every hit and 4 also merges the parts of one object.
enum class Collect : std::uint8_t { Closest = 0, EveryBody = 3 };

// Every body on a path, closest first. The game appends to the list and moves one that gets too long to its
// own heap. Before that it frees the old records, unless they start right behind these 16 bytes. So keep them
// there.
struct HitList {
    static constexpr U32 limit = 256; // your own body alone can give 28 hits on All
    static constexpr std::uint64_t mark = 0x3C71D90BE4A2586Full;
    Hit* data = records;
    U32 count = 0, capacity = limit;
    Hit records[limit]{};
    std::uint64_t guard = mark;
    HitList() = default;
    HitList(const HitList&) = delete;
    HitList& operator=(const HitList&) = delete;
    bool grown() const { return data != records || capacity != limit; }
    bool intact() const { return guard == mark && !grown() && count <= limit; }
};
static_assert(offsetof(HitList, count) == 8 && offsetof(HitList, capacity) == 0xc &&
              offsetof(HitList, records) == 0x10 &&
              offsetof(HitList, guard) == 0x10 + HitList::limit * sizeof(Hit));

// One hit after its owner is known. No game pointer stays in here.
struct Body {
    Result result = Result::Skipped;
    float distance{};
    V point{};
    U32 actorKey{}, row{}, hitType{};
    unsigned route{};
};
struct Sweep {
    static constexpr unsigned shown = 24;
    U32 layer{};
    unsigned returned{}, dispatches{}, count{}, unsorted{}, invalid{};
    unsigned mine{}, actors{},
        unknown{}; // hits on yourself or your mount, on somebody else, on anything unnamed
    long long ticks{};
    bool done{}, grown{};
    // The closest hits that aren't your own, so the game needs no list of your bodies.
    unsigned kept{};
    Body bodies[shown]{};
    U32 keys[HitList::limit]{}; // every hit, yours too
    enum class Want { Anything, Actor, Unnamed };
    const Body* first(Want want) const {
        for (unsigned i = 0; i < kept; ++i)
            if (want == Want::Anything || (want == Want::Actor) == (bodies[i].actorKey != 0))
                return &bodies[i];
        return nullptr;
    }
    bool has(U32 key) const {
        for (U32 k : keys)
            if (k == key) return key != 0;
        return false;
    }
};
// Endpoints of the path are capsule centers in world coordinates. Dimensions
// are in metres, including end caps. Rotation is fixed throughout a sweep.
inline bool segment(Descriptor& d, V start, V end, V axis, float radius, float height, U32 layer) {
    d = {};
    if (!sane(start) || !sane(end) || !sane(axis) || len(axis) < 0.001f ||
        !(radius >= 0.1f && radius <= 1.5f && height >= 2 * radius + 0.02f && height <= 5) ||
        len(end - start) > 30 || len(end - start) < 0.05f)
        return false;
    switch (layer) {
    case terrain:
    case vehicle:
    case barriers:
    case characters:
    case pushable:
    case allObjects:
    case excludeCharacter:
    case onlyCharacter:
        break;
    default:
        return false;
    }
    d = make(Kind::Down, {}, {}, Config{}, layer);
    d.radius = radius;
    d.b = axis * ((0.5f * height - radius) / len(axis));
    d.a = d.b * (-1.f);
    d.start = start;
    d.end = end;
    return true;
}
inline V contactCorrection(const Hit& h, float margin = 0.025f) {
    return h.normal * (margin - h.distance);
}
inline float residual(const Descriptor& d, const Hit& h) {
    const V delta = d.end - d.start;
    const V center = d.start + delta * (h.distance > 0 ? h.fraction : 0.f);
    const V pt = h.point + h.normal * (d.radius + (h.distance < 0 ? h.distance : 0.f));
    const V span = d.b - d.a;
    float t = dot(pt - center - d.a, span) / dot(span, span);
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return len(pt - (center + d.a + span * t));
}
} // namespace sweep
