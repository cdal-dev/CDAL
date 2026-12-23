# Native capsule sweeps for local clearance

A capsule sweep moves a shape along a straight segment and reports the first
accepted contact. Use it to compare short paths along a route. The
[standalone C++ example](../../examples/capsule_sweep_probe/README.md)
measures clearance without steering or moving an actor.

This is an experimental call into the game. CDAL resolves the functions. The
probe still has the field offsets and layer numbers of the builds it was tried
on in its code, so it checks `cdal::build()` before using them. In your own
mod take them from CDAL: `ShapeQuery::`, `QueryShape::` and `QueryHit::` in
[ids.md](../reference/ids.md) are the fields, `PhysicsLayer::QueryTerrain`
and its neighbours the layers. See [the tested layout and observations](../pitfalls/README.md#pf-194-a-capsule-hit-led-to-a-scene-node)
before adapting it to another build. Resolving the same IDs alone is insufficient.

## Try a path

Start with the downward control in the example. For a route segment, use
[`Frame::path`](../../examples/capsule_sweep_probe/study.inl) inside
`perform` after the world, player and physics checks. Supply the start and
end of the **capsule center** in world metres. Y points up. The axis stays
fixed while the shape moves.

```cpp
// Inside Frame. Return true only if both sampled layers miss.
// The caller supplies centers at the intended height above the road.
bool missesBoth(V start, V end, V forward) {
    for (U32 layer : {terrain, onlyCharacter}) {
        const Record* r = path("look-ahead", start, end, layer, 0.55f, 2.8f, forward);
        if (!r || r->result != Result::Miss) return false;
    }
    return true;
}
```

These dimensions illustrate a horizontal capsule when `forward` is level.
Pass `up` for an upright capsule. [`segment`](../../examples/capsule_sweep_probe/probe.hpp)
normalizes the axis. The sphere centers are local offsets of
`±axis × (height / 2 − radius)`. Height includes both caps. Use a fresh
measurement of the road or mount to set the center. A rider's origin can
sit well above the road. Sample turns in sections and account for the
space between them. One straight sweep cannot cover a rotating wagon.

## Keep the call on the game thread

1. Use [the setup and frame callback](../../examples/capsule_sweep_probe/CapsuleSweepProbe.cpp).
   The worker queues a request. At `Game::Update` (33), take a fresh
   [`BSX.World/1` snapshot](../../bsx/README.md#world-reads-and-bsxworld1) and match the
   controlled actor and key. Skip stale requests, loading and cutscenes.
2. Check `contextFor` before each call. `PhysicsWorld::Manager` (6199)
   holds a pointer. `ReaderInstance` (6243) is a static object. Confirm the
   live world's cast slot matches `PhysicsQuery::WorldCastShape` (1200).
3. Call `PhysicsQuery::ShapeBufferQuery` (2299) with the context, aligned
   descriptor, mode 0, borrowed output handle and `1.0f`. Use one fresh
   `Output` per call. The other modes can return more than one hit: use
   the list from [the next section](#every-body-on-the-path) for them.
4. Require one same-thread world dispatch, an intact buffer and a return
   value matching the count. The optional `PhysicsQuery::HitToRecord` (5915)
   hook reads the type only for this output slot. Drop the whole batch on
   error. Never keep a borrowed pointer or body token across frames.

## Every body on the path

The closest hit on `All` is nearly always your own body, horse or team. The
game's query can leave out bodies, but its list has eight places and a rider
with a horse already takes most of them. Two sweeps along the same path need
no such list:

- **Walls, ground and fixed things:** the closest hit on `Terrain`. That
  layer doesn't hit you or your horse.
- **People and animals:** mode 3 on `Character`. It returns every body on the
  path in one call, closest first, so you skip your own in your code.

```cpp
// Inside Frame, on the game thread. crowd.inl has the whole test.
Descriptor solid = path, people = path;
solid.layer = terrain;
people.layer = onlyCharacter;
const Record* wall = query("solid", solid);
Sweep s;
if (wall && everyBody(*this, people, s)) {
    if (blocked(wall->result)) slowDownBefore(wall->hit.distance);
    if (const Body* next = s.first(Sweep::Want::Actor)) slowDownBefore(next->distance);
}
```

In a [busy town](../pitfalls/entries/PF-834b-eight-places-are-not-enough-in-a-city.md)
the pair nearly always found the same first obstacle as mode 3 on `All`, in
less than half the time. It can miss a slight overlap with something fixed, or
a small object. Use `All` when you need those too, but expect many hits: your
own body alone can give 28 of them, and a wall adds dozens.

- The list has room for 256 hits. Its records must start right behind its
  16-byte header, as in [`HitList`](../../examples/capsule_sweep_probe/probe.hpp).
  When a list is too short, the game moves it to its own heap and frees any
  records that are not in that place.
- Set the count to 0 before every call, because the game appends.
- One body can come back twice, when two parts of it are on the path.
- Compare actor keys to find your own bodies. A hit without a key still
  blocks the path: that is the ground, a wall or something `identify` can't
  name.
- When you ride, your origin is about 1.5 m above your horse's. Start the path
  at the horse's origin, or it passes above the people.

For people who walk across the road, `snapshot_actors` from
[`BSX.World/1`](../../bsx/README.md#world-reads-and-bsxworld1) says who is near
and which way they face, closest first. Take their speed from two frames.

## Interpret the result

| Result | What to use |
|---|---|
| `HIT` | Positive travel in metres, fraction of the segment, world point and normal. The point lies on the surface. The center at impact is `start + (end − start) × fraction`. |
| `CONTACT` | Blocked at the start. Zero distance or an unconfirmed type gives no usable penetration depth. |
| `OVERLAP` | Type 5 with matching negative fields. Depth is `−distance` in metres. Never multiply it by travel. |
| `MISS` | Only this direction and layer missed. A sweep away from a surface can miss an embedded start. |
| Missing result, error or cancellation | Clearance is unknown. Discard partial results. |

For a known surface, test a short inward cast. After a confirmed overlap,
move only the proposed center by `normal × (depth + margin)` and recheck
in both directions. The example uses a 0.025 m margin. Other surfaces may
still overlap.

## Separate collisions from actor identity

Try `Terrain` (`0x56`) and `Character` (`0x46`) separately. Compare `All`
(`0x3F`) on the same line. These are individual query values, and they
belong to the game build the example accepts. A game update can move them
all. An old number then hits something else, without an error.

A horse was missed by `TerrainAndOtherCharacter` (`0x59`) while mounted. Even
`All_excludeCharacter` (`0x42`) returned a player-owned collision.
Layer names alone cannot separate all static and dynamic obstacles.

Use `identify` to follow the scene binding and verify the actor pointer
and transient key. An unknown owner can still block the path. For a
confirmed hit, `Frame::spans` repeats one line immediately with one
source omitted. Other bodies can belong to the same actor. Treat a
surface span as a cross-section at the sampled height. A round collision
body can underestimate an animal's length.

## Budget repeated calls

Keep native locking inside each call. No shared external read lock has
been verified. Start with a few short sweeps and measure the whole frame,
including snapshots and owner checks. The example caps each group at
eight queries. [Measured timings and remaining road tests](https://github.com/cdal-dev/CDAL/issues/50)
cover warm ground and nearby actors. Dense traffic still needs testing.
