// A busy street in one frame. A closest-hit sweep stops at your own horse or team, and the game's list of
// bodies to leave out has only eight places. These sweeps return every body on the path, so your own can be
// skipped here.
constexpr float sameSpot = 0.75f; // a standing rider and horse: 0.55 to 0.57 m, a little more on the move
constexpr unsigned crowdPause = 250, crowdLimit = 120000;

float across(V a, V b) {
    a.y = b.y = 0;
    return len(a - b);
}
V placeOf(const bsx_world_actor_v1& row) {
    return {float(row.position[0]), float(row.position[1]), float(row.position[2])};
}
// Your origin is about a metre and a half above your horse's when you ride. Somebody who stands next to you
// on foot is as high as you are. Next to your horse they are as low as the horse, so the nearest one counts,
// and after that the same one for as long as it stays with you. A mod that knows its own horses and wagon
// compares their actor keys instead.
const bsx_world_actor_v1* mountOf(const Request& q, const Player& p, const Actors& a) {
    static U32 last = 0; // only the game thread comes here
    const bsx_world_actor_v1* mount = nullptr;
    float nearest = sameSpot;
    for (size_t j = 0; j < a.count; ++j) {
        const auto& row = a.rows[j];
        if (!row.key || row.key == p.controlled_key || !row.has_position || !row.has_character_row) continue;
        const float below = q.player.y - placeOf(row).y, gap = across(placeOf(row), q.player);
        if (below <= 0.8f || below >= 3) continue;
        if (row.key == last && gap < 2 * sameSpot) return &row;
        if (gap < nearest) {
            nearest = gap;
            mount = &row;
        }
    }
    last = mount ? mount->key : 0;
    return mount;
}
bool isMine(const Request& q, U32 key) {
    return key && (key == q.playerKey || key == q.mountKey);
}
bool everyBody(Frame& f, const Descriptor& d, Sweep& s) {
    Request& q = f.q;
    if (q.stop || q.error[0]) return false;
    if (!moving(d) || contextFor(f.p) != f.context) {
        reason(q, "world changed or bad path");
        return false;
    }
    HitList list;
    U32 types[HitList::limit]{};
    nativeSweep(f.context, d, list, types, s);
    if (s.grown || !list.intact() || (s.returned != 0) != (s.count != 0) || s.dispatches != 1) {
        // A list that moved belongs to the game's heap now. Leave it there and stop.
        q.stop = true;
        if (s.grown)
            sprintf_s(q.error, "%u hits, more than the list can hold", s.count);
        else
            reason(q, "unexpected result of the every-body sweep");
        return false;
    }
    const float travel = len(d.end - d.start);
    for (U32 i = 0; i < list.count; ++i) {
        const Hit& h = list.records[i];
        if (i && h.distance < list.records[i - 1].distance - 0.001f) ++s.unsorted;
        Record r;
        r.hit = h;
        r.result = judge(h, travel, types[i]);
        if (r.result == Result::Invalid) ++s.invalid; // still something in the way, only not measurable
        identify(r, f.p, q.service, f.actors);
        s.keys[i] = r.actorKey;
        if (isMine(q, r.actorKey)) {
            ++s.mine;
            continue;
        }
        ++(r.actorKey ? s.actors : s.unknown);
        if (s.kept < Sweep::shown)
            s.bodies[s.kept++] = {r.result, h.distance, h.point, r.actorKey, r.row, types[i], r.ownerRoute};
    }
    s.done = true;
    return true;
}
// Everybody the actor list puts inside the path must be among the hits.
void compareWithActors(Frame& f, V feet, V dir, float reach, float radius) {
    Request& q = f.q;
    q.actorCount = static_cast<unsigned>(f.actors.count);
    for (size_t j = 0; j < f.actors.count; ++j) {
        const auto& row = f.actors.rows[j];
        if (!row.key || isMine(q, row.key) || !row.has_position || !row.has_character_row || row.dead)
            continue;
        const V pos = placeOf(row);
        if (!sane(pos)) continue;
        const float gap = across(pos, q.player);
        if (gap < 30) ++q.nearby;
        if (std::fabs(pos.y - feet.y) > 1.f) continue;
        const V rel = pos - feet;
        const float ahead = rel.x * dir.x + rel.z * dir.z;
        if (ahead < 0 || ahead > reach || across(rel, dir * ahead) > radius) continue;
        ++q.expected;
        if (q.sweeps[1].has(row.key)) {
            ++q.found;
            continue;
        }
        if (q.missedCount < 8) q.missed[q.missedCount] = row.character_row;
        ++q.missedCount;
        if (q.sweeps[0].has(row.key)) ++q.missedOnAll;
    }
}
void crowd(Frame& f) {
    Request& q = f.q;
    Config c = q.cfg;
    c.lead = 0; // starts inside the rider
    f.actors.snapshot(q.service);
    V feet = q.player; // the mount's when you ride, or the path would pass above the people
    if (const auto* mount = mountOf(q, f.p, f.actors)) {
        q.mountKey = mount->key;
        feet.y = placeOf(*mount).y;
        q.mountBelow = q.player.y - feet.y;
    }
    const Descriptor all = make(Kind::Forward, feet, q.direction, c, allObjects);
    Descriptor people = all, solid = all;
    people.layer = onlyCharacter;
    solid.layer = terrain;
    f.query("closest", all);
    f.query("solid", solid);
    if (everyBody(f, all, q.sweeps[0]) && everyBody(f, people, q.sweeps[1]))
        compareWithActors(f, feet, q.direction, c.reach, c.radius);
}

// The rest runs on the worker.
struct CrowdTotals {
    unsigned samples{}, skipped{}, hidden{}, blocked{}, expected{}, found{}, missedOnAll{};
    unsigned mostHits{}, mostMine{}, mostPeople{}, mostNearby{}, invalid{}, unsorted{};
    unsigned sameSolid{}, allSooner{}, terrainSooner{};
    double sumOne{}, sumSolid{}, sumEvery{}, sumPeople{}, sumGroup{}, worstEvery{}, worstGroup{};
    struct {
        U32 row{};
        unsigned times{};
    } missed[12]{};
} totals;
double microseconds(long long ticks, long long freq) {
    return freq ? 1e6 * static_cast<double>(ticks) / static_cast<double>(freq) : 0.;
}
void countMissed(U32 row) {
    for (auto& m : totals.missed)
        if (!m.times || m.row == row) {
            m.row = row;
            ++m.times;
            return;
        }
}
void reportCrowd(const Request& q, long long freq) {
    if (q.error[0]) {
        ++totals.skipped;
        return;
    }
    using Want = Sweep::Want;
    const Record &one = q.layers[0], &solid = q.layers[1];
    const Sweep &all = q.sweeps[0], &people = q.sweeps[1];
    const double group = microseconds(q.groupTicks, freq), every = microseconds(all.ticks, freq);
    const Body *thing = all.first(Want::Anything), *person = people.first(Want::Actor);
    // The closest-hit sweep saw only yourself or your mount although something else is in the way.
    const bool hidden = thing && isMine(q, one.actorKey);
    // Does the closest hit on Terrain agree with the first thing on All that is no actor?
    const Body* object = all.first(Want::Unnamed);
    constexpr float none = 1000;
    const float onAll = object ? object->distance : none;
    const float onTerrain = blocked(solid.result) ? solid.hit.distance : none;
    ++totals.samples;
    totals.hidden += hidden;
    totals.blocked += thing != nullptr;
    totals.expected += q.expected;
    totals.found += q.found;
    totals.missedOnAll += q.missedOnAll;
    for (unsigned i = 0; i < q.missedCount && i < 8; ++i)
        countMissed(q.missed[i]);
    if (std::fabs(onAll - onTerrain) <= 0.1f)
        totals.sameSolid += object != nullptr;
    else
        ++(onAll < onTerrain ? totals.allSooner : totals.terrainSooner);
    totals.mostHits = (std::max)(totals.mostHits, all.count);
    totals.mostMine = (std::max)(totals.mostMine, all.mine);
    totals.mostPeople = (std::max)(totals.mostPeople, people.count);
    totals.mostNearby = (std::max)(totals.mostNearby, q.nearby);
    totals.invalid += all.invalid + people.invalid;
    totals.unsorted += all.unsorted + people.unsorted;
    totals.sumOne += microseconds(one.ticks, freq);
    totals.sumSolid += microseconds(solid.ticks, freq);
    totals.sumEvery += every;
    totals.sumPeople += microseconds(people.ticks, freq);
    totals.sumGroup += group;
    totals.worstEvery = (std::max)(totals.worstEvery, every);
    totals.worstGroup = (std::max)(totals.worstGroup, group);
    logLine("CROWD actors=%u nearby=%u mount=%u below=%.2f expected=%u found=%u missedRows=%u,%u,%u "
            "missedOnAll=%u group_us=%.1f hidden=%d",
            q.actorCount, q.nearby, q.mountKey, q.mountBelow, q.expected, q.found, q.missed[0], q.missed[1],
            q.missed[2], q.missedOnAll, group, hidden ? 1 : 0);
    for (const Sweep& s : q.sweeps) {
        logLine(
            "CROWD layer=%s us=%.1f return=%u hits=%u mine=%u actors=%u unknown=%u invalid=%u unsorted=%u",
            layerName(s.layer), microseconds(s.ticks, freq), s.returned, s.count, s.mine, s.actors, s.unknown,
            s.invalid, s.unsorted);
        for (unsigned i = 0; i < s.kept; ++i) {
            const Body& b = s.bodies[i];
            logLine("  %2u %s distance=%.3f actorKey=%u row=%u type=%u route=%u", i, label(b.result),
                    b.distance, b.actorKey, b.row, b.hitType, b.route);
        }
    }
    if (thing || person)
        logLine("CROWD first thing=%.2f (actorKey=%u) first person=%.2f (row=%u)",
                thing ? thing->distance : -1.f, thing ? thing->actorKey : 0, person ? person->distance : -1.f,
                person ? person->row : 0);
}
void finishCrowd(const char* why) {
    const CrowdTotals& t = totals;
    const double n = t.samples ? t.samples : 1;
    logLine("CROWD END %s samples=%u skipped=%u blocked=%u hiddenByOwnBody=%u invalid=%u unsorted=%u", why,
            t.samples, t.skipped, t.blocked, t.hidden, t.invalid, t.unsorted);
    logLine("CROWD END expected=%u found=%u missedOnAll=%u", t.expected, t.found, t.missedOnAll);
    for (const auto& m : t.missed)
        if (m.times) logLine("CROWD END missed row=%u times=%u", m.row, m.times);
    logLine("CROWD END first object: same on Terrain=%u sooner on All=%u sooner on Terrain=%u", t.sameSolid,
            t.allSooner, t.terrainSooner);
    logLine("CROWD END most hits=%u mine=%u onCharacter=%u nearby=%u", t.mostHits, t.mostMine, t.mostPeople,
            t.mostNearby);
    logLine("CROWD END average us closest=%.1f terrain=%.1f all=%.1f people=%.1f group=%.1f, worst all=%.1f "
            "group=%.1f",
            t.sumOne / n, t.sumSolid / n, t.sumEvery / n, t.sumPeople / n, t.sumGroup / n, t.worstEvery,
            t.worstGroup);
    totals = {};
}
