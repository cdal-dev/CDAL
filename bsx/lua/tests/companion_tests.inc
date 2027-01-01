// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void support_distance_tests(const companions::Capture& fresh, const companions::Snapshot& roster,
                            const companions::SupportHires& registered) {
    using namespace companions;
    using K = CaptureKind;
    constexpr uintptr_t entry = 16, actor = 128, table = 384, member = 720, status = 864;
    constexpr DistanceTables vt{2304, 2688, 3200, 4096};
    constexpr uintptr_t base_actor = 3584;
    std::vector<uint8_t> bytes(4096);
    const auto put = [&](uintptr_t at, auto v) {
        CHECK(at + sizeof v <= bytes.size());
        std::memcpy(&bytes[at], &v, sizeof v);
    };
    const auto read = [&](uintptr_t at, auto& v) {
        if (at >= bytes.size() || bytes.size() - at < sizeof v) return false;
        std::memcpy(&v, &bytes[at], sizeof v);
        return true;
    };
    put(entry + 8, actor);
    put(actor, vt.normal);
    put(vt.normal + 0x110, vt.logout);
    put(vt.child + 0x110, vt.logout);
    put(base_actor + 0x110, vt.logout);
    CHECK(vt.valid(read));
    auto invalid = vt;
    invalid.child = invalid.normal;
    CHECK(!invalid.valid(read));
    invalid.child = UINTPTR_MAX;
    CHECK(!invalid.valid(read));
    put(actor + 0x60, 88u);
    put(actor + 0x68, table);
    put(table + 0x20, status);
    put(table + 0x118, member);
    put(member + 8, actor);
    put(member + 0x18, 77u);
    put(member + 0x20, registered.numbers[0]);
    put(status, vt.status);
    put(status + 8, actor);
    put(status + 0x30, uint16_t{6926});
    put(status + 0x498, 64.0f);
    constexpr uintptr_t skill = 2112, server_skill = 2048;
    put(table + 0xf0, skill);
    put(skill, server_skill);
    put(skill + 8, actor);
    Capture c = fresh;
    CaptureRecord record{};
    constexpr uint64_t origin = 904000; // distinct from client and PC times
    const auto timer = [&](K kind, uint64_t now, TimerSample timer) {
        CHECK(c.record_support(kind, 88, 44, 99, now, [&](CaptureRecord& r) {
            r.timer = timer;
            if (kind == K::TimerRequest) {
                uintptr_t server_table = 0;
                CHECK(skill_actor(skill, server_skill, read, &server_table) == 88);
                r.distance_actor = vt.classify(server_table);
                r.distance_game_ms = origin;
            }
            return true;
        }) && c.pop(record));
    };
    const TimerSample request{201268, 321268, 2147483669u, 0, 1, 88, 88, 358};
    auto receipt = request;
    receipt.row = UINT16_MAX;
    constexpr uintptr_t outside = 0xabcdef0123456701;
    auto result = outside;
    const auto distance = [&](uint64_t now = 300) {
        return check_distance(c, vt, entry, now, origin + now - 100, 41, result, read);
    };
    CHECK(!distance() && result == outside);
    timer(K::TimerRequest, 100, request);
    CHECK(!distance() && result == outside);
    auto wrong = receipt;
    ++wrong.uid;
    timer(K::TimerApply, 130, wrong);
    timer(K::TimerApply, 140, receipt);
    CHECK(!distance() && result == outside);
    c = fresh;
    timer(K::TimerApply, 150, receipt);
    CHECK(!distance() && result == outside);
    c = fresh;
    timer(K::TimerRequest, 100, request);
    CHECK(capture_line(record).find("server_type=normal") != std::string::npos);
    timer(K::TimerApply, 120, receipt);
    CHECK(c.trial.window.active(120, origin + 20));
    result = outside + 1;
    CHECK(!distance() && result == outside + 1);
    result = outside - 1;
    CHECK(distance() && result == outside - 1 && c.pop(record));
    CHECK(capture_line(record).find("radius=64.000000 decision=inside") != std::string::npos);
    result = outside;
    CHECK(distance() && result == outside - 1 && c.pop(record) && record.wheel_tick == 3);
    CHECK(capture_line(record).find("decision=deferred actor_type=normal original_result=1") != std::string::npos);
    result = outside;
    CHECK(!distance() && result == outside - 1);
    result = outside;
    // Both concrete tables are permitted, but switching between them mid-trial is not.
    put(actor, vt.child);
    CHECK(distance() && result == outside && c.pop(record));
    CHECK(record.distance_decision == DistanceDecision::Changed && c.trial.window.closed);
    c = fresh;
    timer(K::TimerRequest, 100, request);
    CHECK(capture_line(record).find("server_type=child-only") != std::string::npos);
    timer(K::TimerApply, 120, receipt);
    const auto armed = c;
    CHECK(c.trial.window.actor_type == DistanceActor::ChildOnly);
    {
        constexpr uintptr_t party = 3024, bp = 1744, lock = 3904, after = 3800;
        const FormationFrame frame{bp + 0x68 - 0x168, bp, bp - 0x78, status};
        put(bp + 0x68, after);
        put(bp + 0x48, actor);
        put(frame.scope, lock);
        put(frame.scope + 8, uint8_t{1});
        put(actor + 8, lock);
        const auto sample = [&](CaptureRecord& r) {
            return formation_sample(frame, after, vt, c.trial, r, read);
        };
        CHECK(sample(record) && !record.formation_component);
        put(table + 0x108, party);
        CHECK(!sample(record));
        put(party + 8, actor);
        for (uintptr_t offset : {0x28u, 0x58u, 0x88u}) put(party + offset, UINT16_MAX);
        CHECK(sample(record) && record.formation_component && !record.formation_slots);
        put(party + 0x58, uint16_t{5});
        put(party + 0x88, uint16_t{8});
        put(party + 0xb0, 88u);
        CHECK(sample(record) && record.formation_slots == 6 && !record.formation_key);
        put(party + 0x80, 77u);
        CHECK(c.record_support(K::SupportFormation, 88, 41, 0, 250, sample) && c.pop(record));
        CHECK(record.distance_decision == DistanceDecision::None && record.formation_slots == 6);
        CHECK(capture_line(record).find("slot_mask=6 first_target=77 target_match=owner") != std::string::npos);
        CHECK(!c.follow_verified(88, 251));
        c.trial.follow.enabled = true;
        CHECK(c.follow_verified(88, 251) && !c.follow_verified(77, 251) && !c.follow_verified(88, 2300));
        constexpr FollowSites sites{1, 2, 3, 4, 5, 6};
        constexpr uintptr_t clan = 2784;
        put(table + 0x110, clan);
        put(clan, sites.clan);
        put(clan + 8, actor);
        CHECK(!formation_sample(frame, after, vt, c.trial, record, read, &sites));
        put(actor + 0x60, 77u);
        CHECK(formation_sample(frame, after, vt, c.trial, record, read, &sites));
        CHECK(record.formation_slots == 6 && record.formation_key == 77 && !sample(record));
        put(clan + 8, actor+1);
        CHECK(!formation_sample(frame, after, vt, c.trial, record, read, &sites));
        put(actor + 0x60, 88u);
        c.trial.follow.note(FollowCheck::Role, {}, 0);
        CHECK(c.record_support(K::SupportFormation, 88, 41, 0, 255, sample) && c.pop(record));
        CHECK(capture_line(record).find("role=1/0/0") != std::string::npos);
        timer(K::TimerRemove, 260, receipt);
        CHECK(!c.follow_verified(88, 261) && capture_line(record).find("role=1/0/0") != std::string::npos);
        c = armed;
        put(party + 0x28, uint16_t{2});
        put(party + 0x50, 88u);
        CHECK(sample(record) && record.formation_key == 88 && record.formation_slots == 7);
        for (auto off : {bp + 0x68, bp + 0x48, frame.scope, frame.scope + 8, actor + 8,
                         actor + 0x60, party + 8, status + 8, member + 0x20, status + 0x293}) {
            bytes[off] ^= 1;
            CHECK(!sample(record));
            bytes[off] ^= 1;
        }
        auto wrong_frame = frame;
        ++wrong_frame.sp;
        CHECK(!formation_sample(wrong_frame, after, vt, c.trial, record, read));
        put(table + 0x108, UINTPTR_MAX);
        CHECK(!sample(record) && !c.trial.window.closed);
        put(table + 0x108, uintptr_t{0});
    }
    for (auto type : {DistanceActor::Unread, DistanceActor::Other}) {
        c = armed;
        c.trial.window.actor_type = type;
        CHECK(distance() && result == outside && c.pop(record));
        CHECK(record.distance_decision == DistanceDecision::RequestType && c.trial.window.closed);
    }
    c = armed;
    CHECK(distance() && result == outside - 1 && c.pop(record));
    CHECK(capture_line(record).find("decision=deferred actor_type=child-only original_result=1") != std::string::npos);
    CHECK(record.distance_elapsed_ms == 180);
    result = outside;
    put(vt.child + 0x110, uintptr_t{1});
    CHECK(!vt.valid(read));
    CHECK(distance() && result == outside && c.pop(record));
    CHECK(record.distance_decision == DistanceDecision::LogoutSlot);
    put(vt.child + 0x110, vt.logout);
    put(actor, base_actor);
    c = armed;
    CHECK(distance() && result == outside && c.pop(record));
    CHECK(capture_line(record).find("check=actor-type actor_type=other original_result=1") != std::string::npos);
    put(actor, vt.child);
    for (auto off : {actor, member + 0x18, member + 0x20, status + 0x30, status + 0x293}) {
        c = armed;
        unsigned reads = 0;
        const auto changing = [&](uintptr_t at, auto& v) {
            if (at == off && ++reads == 2) {
                bytes[off] ^= 1;
                const bool ok = read(at, v);
                bytes[off] ^= 1;
                return ok;
            }
            return read(at, v);
        };
        CHECK(check_distance(c, vt, entry, 301, origin + 201, 41, result, changing) && c.pop(record));
        CHECK(reads == 2 && result == outside && record.distance_decision == DistanceDecision::Changed);
    }
    // A group actor can represent the player. A matching table alone grants nothing.
    c = armed;
    c.trial.owner = c.watch_owner = c.trial.actor;
    put(member + 0x18, c.trial.owner);
    CHECK(!distance() && result == outside);
    put(member + 0x18, 77u);
    for (auto off : {actor, actor + 0x60, actor + 0x68, member + 8, member + 0x18,
                     member + 0x27, status, status + 8, status + 0x30, status + 0x293}) {
        c = armed;
        bytes[off] ^= 1;
        distance();
        CHECK(result == outside);
        bytes[off] ^= 1;
    }
    for (auto bits : {0u, 0x7f800000u, 0x7fc00000u}) {
        c = armed;
        put(status + 0x498, bits);
        CHECK(distance() && result == outside && c.pop(record) && record.distance_decision == DistanceDecision::Radius);
        CHECK(capture_line(record).find("decision=unverified check=radius") != std::string::npos);
    }
    put(status + 0x498, 64.0f);
    for (int i = 0; i < 10; ++i) {
        c = armed;
        auto changed = roster;
        auto support = registered;
        switch (i) {
        case 0: c.boundary(K::SaveLoad, 200); break;
        case 1: timer(K::TimerRemove, 200, receipt); break;
        case 2: timer(K::TimerApply, 200, receipt); break;
        case 3: changed.active_count = 1; c.roster(changed, support, 200); break;
        case 4: support.count = 2; c.roster(changed, support, 200); break;
        case 5: changed.entries[0].actor_key = 99; c.roster(changed, support, 200); break;
        case 6: changed.entries[0].actor_verified = 0; c.verify(changed, 88, 200); break;
        case 7: CHECK(c.logout(88, 25, 32, 201, 41)); break;
        case 8: c.size = Capture::capacity; break;
        case 9: c.watched[0].verified_until = 300; break;
        }
        distance();
        CHECK(result == outside);
    }
    c = armed;
    CHECK(!distance(2100) && result == outside);
    for (auto clock : {uint64_t{0}, origin - 1, origin + 199}) {
        c = armed;
        CHECK(distance() && c.pop(record) && result == outside - 1);
        result = outside;
        CHECK(check_distance(c, vt, entry, 301, clock, 41, result, read) && c.pop(record));
        CHECK(record.distance_decision == DistanceDecision::Clock && result == outside && c.trial.window.closed);
        CHECK(!distance(400) && result == outside);
    }
    c = armed;
    c.trial.window.started_game = 0;
    CHECK(distance() && c.pop(record) && result == outside && c.trial.window.closed);
    c = armed;
    c.watched[0].verified_until = 210;
    c.verify(roster, 88, 210);
    CHECK(!distance() && result == outside && c.trial.window.closed);
    c = armed;
    Trace trace{};
    for (uint64_t now = 1000; now <= 120000; now += 1000) {
        c.poll(now, true, trace);
        c.roster(roster, registered, now);
        c.verify(roster, 88, now);
        if (now == 17000 || now == 32000 || now == 62000 || now == 92000) {
            CHECK(distance(now + 210) && result == outside - 1 && c.pop(record));
            CHECK(record.distance_game_ms == now + 110 && record.distance_duration_ms == 120000);
            result = outside;
        }
    }
    // At 120s on the PC the game clock can still be paused in the previous interval.
    CHECK(!check_distance(c, vt, entry, 120120, origin + 92110, 41, result, read) && result == outside - 1);
    result = outside;
    CHECK(!check_distance(c, vt, entry, 120121, origin + 119999, 41, result, read) && result == outside - 1);
    result = outside;
    CHECK(check_distance(c, vt, entry, 120122, origin + 120000, 41, result, read) && result == outside && c.pop(record));
    CHECK(record.distance_decision == DistanceDecision::Elapsed && record.distance_game_ms == 120000);
    CHECK(capture_line(record).find("duration_ms=120000 game_elapsed_ms=120000") != std::string::npos);
    c = armed;
    CHECK(check_distance(c, vt, entry, 300, origin + 120000, 41, result, read) && result == outside && c.pop(record));
    CHECK(record.distance_decision == DistanceDecision::Elapsed && c.trial.window.closed);
    for (uint64_t ms : {30000u, 31000u, 60000u, 120000u, 299000u, 300000u}) {
        SupportWindow window;
        auto t = request;
        t.end = t.start + ms;
        window.note(K::TimerRequest, t, 88, 90, 100);
        t.row = UINT16_MAX;
        window.note(K::TimerApply, t, 88, 110, 120);
        window.started_game = window.last_game = origin;
        CHECK(window.active(120, origin + 20) && window.active(120 + ms, origin + ms - 1));
        CHECK(!window.active(120, origin + ms) && !window.active(119, origin + 19));
    }
    for (uint64_t ms : {0u, 29000u, 30001u, 119999u, 300001u, 301000u}) {
        auto t = request;
        t.end = t.start + ms;
        CHECK(!SupportWindow::duration(t));
    }
    for (int i = 0; i < 6; ++i) {
        SupportWindow window;
        auto r = request;
        if (i == 0) r.end -= 91000;
        if (i == 1) r.actor_b = 77;
        if (i == 2) r.uid = UINT32_MAX;
        if (i == 3) r.index = 1;
        window.note(K::TimerRequest, r, 88, i == 4 ? 8001 : 90, 100);
        window.note(K::TimerApply, receipt, 88, 2100, i == 5 ? 2101 : 200);
        CHECK(window.closed && !window.paired(2200));
    }
}

void companion_build_tests() {
    using namespace companions;
    // The client AI state still names its builds. The roster takes its offsets from IDs instead.
    for (const char* build : {"1.0.0.4014", "1.0.0.4090"}) CHECK(client_ai_checked(build));
    for (const char* build : {"1.0.0.3999", "1.0.0.3850", "1.0.0.4091", "1.0.0.40900", "1.0.0.409", ""})
        CHECK(!client_ai_checked(build));
    CHECK(!client_ai_checked(nullptr));

    static_assert(layout.valid());
    const auto refused = [](auto change) { Layout l; change(l); return !l.valid(); };
    CHECK(refused([](Layout& l) { l.owned = 0; }));
    CHECK(refused([](Layout& l) { l.active = 0xbc; }));          // not where a pointer can be
    CHECK(refused([](Layout& l) { l.number = 0x1000; }));
    CHECK(refused([](Layout& l) { l.summon_tag += 2; }));        // the tag follows the six flags
    CHECK(refused([](Layout& l) { l.party_stride = 0x18; }));    // a field outside its record
}

void companion_activity_tests() {
    using namespace companions::activity;
    static_assert(sizeof(bsx_companion_inspection_v3) == 104);
    constexpr uintptr_t actor = 0x10000, parts = 0x11000, party = 0x12000, ai = 0x13000, vt = 0x14000;
    constexpr uintptr_t cursor = 0x15000, chart = 0x16000, pkg = 0x17000, state = 0x18000;
    constexpr uintptr_t prev = 0x19000, old = 0x1a000;
    constexpr AiLayout spec{0x58, vt, 0x1b000};
    std::vector<uint8_t> bytes(0x1c000);
    const auto put = [&](uintptr_t at, auto v) { std::memcpy(&bytes.at(at), &v, sizeof v); };
    uintptr_t unstable = 0;
    int hits = 0;
    const auto read = [&](uintptr_t at, auto& v) {
        if (at >= bytes.size() || bytes.size() - at < sizeof v) return false;
        std::memcpy(&v, &bytes[at], sizeof v);
        if (at == unstable && ++hits > 1) reinterpret_cast<unsigned char*>(&v)[0] ^= 1;
        return true;
    };
    const auto slots = [&]() { hits = 0; return read_formation(actor, parts, read); };
    const auto inspect = [&]() { hits = 0; return read_ai(actor, parts, spec, read); };
    CHECK(!slots().known && !inspect().profile_key);
    put(parts + 0x108, party); put(party + 8, actor);
    for (unsigned i = 0; i < 3; ++i) put(party + 0x28 + 0x30*i, uint16_t{UINT16_MAX});
    CHECK(slots().known && slots().occupied_mask == 0 && !slots().target_key);
    put(party + 0x88, uint16_t{7}); put(party + 0xb0, 77u);
    CHECK(slots().known && slots().occupied_mask == 4 && slots().target_key == 77);
    put(party + 0x28, uint16_t{0});
    CHECK(slots().known && slots().occupied_mask == 5 && !slots().target_key);
    put(party + 0x50, 88u);
    CHECK(slots().target_key == 88);
    for (auto off : {party + 0x50, party + 0x88, party + 8, parts + 0x108}) {
        unstable = off;
        CHECK(!slots().known);
    }
    unstable = 0;
    put(parts + 0x58, ai); put(ai, vt); put(ai + 8, actor);
    put(vt + 51*8, spec.enqueue); put(ai + 0x48, cursor);
    put(cursor + 8, chart); put(chart, profile); put(cursor + 0x10, pkg); put(cursor + 0x18, state);
    put(pkg + 8, 0x7ab372d7u); put(state + 0x18, 0xcf2886c8u);
    CHECK(inspect().activity == BSX_COMPANION_ACTIVITY_DIALOGUE && !inspect().previous_activity);
    put(cursor + 0x20, prev); put(cursor + 0x28, old);
    put(prev + 8, 0xba7da7c7u); put(old + 0x18, 0xcc8bf58cu);
    CHECK(inspect().previous_activity == BSX_COMPANION_ACTIVITY_PATH_MOVE && !inspect().fallback);
    // A cloned chart can reuse both named pairs without giving them the same meaning.
    constexpr uint32_t custom = 0xa17a7901;
    put(chart, custom);
    const auto raw = inspect();
    CHECK(raw.profile_key == custom && !raw.fallback);
    CHECK(raw.package_key == 0x7ab372d7u && raw.state_key == 0xcf2886c8u);
    CHECK(raw.previous_package_key == 0xba7da7c7u && raw.previous_state_key == 0xcc8bf58cu);
    CHECK(raw.activity == BSX_COMPANION_ACTIVITY_UNKNOWN && raw.previous_activity == BSX_COMPANION_ACTIVITY_UNKNOWN);
    put(old + 0x18, 0u);
    const auto no_history = inspect();
    CHECK(no_history.profile_key == custom && !no_history.previous_package_key && !no_history.previous_state_key);
    put(old + 0x18, 0xcc8bf58cu);
    put(pkg + 8, 0u);
    CHECK(!inspect().profile_key && slots().known);
    put(pkg + 8, 0x7ab372d7u);
    put(cursor + 0x18, uintptr_t{0});
    CHECK(!inspect().profile_key);
    put(cursor + 0xb0, pkg); put(cursor + 0xb8, state);
    const auto fallback = inspect();
    CHECK(fallback.profile_key == custom && fallback.fallback && fallback.state_key == raw.state_key);
    CHECK(!fallback.activity && !fallback.previous_activity);
    put(chart, profile);
    CHECK(inspect().activity == BSX_COMPANION_ACTIVITY_DIALOGUE && inspect().fallback);
    for (auto key : {profile, custom}) {
        put(chart, key);
        for (auto off : {chart, cursor + 8, cursor + 0xb0, cursor + 0x94, ai + 0x48, parts + 0x58, ai + 8, vt + 51*8}) {
            unstable = off;
            CHECK(!inspect().profile_key && slots().known);
        }
    }
    unstable = 0;
    put(chart, 0u);
    CHECK(!inspect().profile_key);
    put(chart, profile); put(state + 0x58, 7u);
    CHECK(!inspect().profile_key);
    CHECK(classify(profile, 0xea57d1f4, 0x13503152) == BSX_COMPANION_ACTIVITY_GREETING);
    CHECK(classify(profile, 0x667d4d66, 0xd754be5e) == BSX_COMPANION_ACTIVITY_PATH_FAILURE);
    CHECK(classify(profile, 0x5337ed67, 0xe394fff6) == BSX_COMPANION_ACTIVITY_WAIT);
    CHECK(classify(profile, 0xba7da7c7, 0x5eaec590) == BSX_COMPANION_ACTIVITY_PATH_CHECK);
    CHECK(classify(profile, 0xba7da7c7, 0xa178304d) == BSX_COMPANION_ACTIVITY_PATH_START);
    CHECK(classify(profile, 0x5337ed67, 0x13503152) == BSX_COMPANION_ACTIVITY_OTHER);
}

// [Lua] CompanionTrace is off by default: the call returns its reason and never reaches the code that hooks the game.
void companion_trace_setting_tests(const fs::path& root) {
    const auto run = [&](const char* folder, bool on) {
        script(root / folder, "probe", R"lua(
            bsx.on("frame", function()
                local trace, why = game.companions.trace(true)
                bsx.log("trace " .. tostring(trace ~= nil) .. " " .. tostring(why))
            end)
        )lua", R"({"name":"Probe","version":"1","lua_api":10,"uses":["snapshots"]})");
        SnapshotFixture fixture;
        Fake fake;
        fake.settings["HotReload"] = 0;
        fake.settings["SnapshotProvider"] = 1;
        if (on) fake.settings["CompanionTrace"] = 1;
        auto req = fixture.requirements();
        req.require_ids = [](void*, const std::vector<std::string>&) { return std::string{}; };
        req.install_snapshot = [](void*, std::string&) { return true; };
        req.snapshot_world = [](void*, uint32_t, WorldSnapshot&, std::string&) { return true; };
        req.exact_build = [](void*) -> uint32_t { return 4014; };
        static int calls;
        calls = 0;
        req.companion_trace = [](void*, bool, companions::Trace&, std::string&) { ++calls; return true; };
        Host host(fake.api, root / folder, req, configured_limits(fake.api));
        CHECK(host.start());
        fake.send(BSX_EVENT_PLUGINS_LOADED);
        bsx_world_ready_event wr{sizeof wr, 1, fixture.actor, 1, 0};
        fake.send(BSX_EVENT_WORLD_READY, &wr);
        fake.frame(1);
        if (on) CHECK(calls > 0 && fake.logged("trace true"));
        else CHECK(calls == 0 && fake.logged("trace false companion trace is off; set CompanionTrace=1"));
    };
    run("trace_off", false);
    run("trace_on", true);
    fs::remove_all(root / "trace_off");
    fs::remove_all(root / "trace_on");
}

void companion_tests(const fs::path& root) {
    companion_trace_setting_tests(root);
    companion_build_tests();
    companion_activity_tests();
    using namespace companions;
    support_walk_tests();
    constexpr uint64_t hire = UINT64_C(18446744073709551614);
    constexpr uintptr_t clan = 64, owned = 384, record = 512, active = 1024;
    std::vector<uint8_t> memory(1800);
    auto put = [&](uintptr_t at, auto v) { CHECK(at + sizeof v <= memory.size()); std::memcpy(&memory[at], &v, sizeof v); };
    auto read = [&](uintptr_t at, auto& v) {
        if (at >= memory.size() || memory.size() - at < sizeof v) return false;
        std::memcpy(&v, &memory[at], sizeof v);
        return true;
    };
    // The game can pass an empty add span while resolving the pending
    // definition keys. It removes packed rows, including the player's zero.
    constexpr uintptr_t span = 1456, args = 1504;
    {
        constexpr uintptr_t cell = 8, table = 48, dir = 224, variable = 704;
        constexpr uintptr_t slot = dir + 3 * 0x30 + 0x20;
        put(cell, table);
        put(table + 0x18, dir);
        put(table + 0x20, uint32_t{4});
        put(slot, variable);
        put(variable, uint32_t{1000036});
        CHECK(support_variable(cell, 3, read));
        CHECK(!support_variable(cell, 2, read) && !support_variable(cell, 4, read));
        put(variable, uint32_t{1000037});
        CHECK(!support_variable(cell, 3, read));
        put(variable, uint32_t{1000036});
        int seen = 0;
        CHECK(!support_variable(cell, 3, [&](uintptr_t at, auto& v) {
            if (at == slot && ++seen == 2) put(at, uintptr_t{0});
            return read(at, v);
        }));
        CHECK(seen == 2);
        std::fill(memory.begin(), memory.end(), uint8_t{0});
        Capture checks{};
        Trace observed{};
        CaptureRecord event{};
        const auto gate = CaptureKind::SupportUnlock, hire_check = CaptureKind::SupportEligibility;
        checks.poll(10, false, observed);
        CHECK(!checks.condition(gate, {77, 0, 1}, 11));
        checks.poll(12, true, observed);
        CHECK(checks.condition(gate, {77, 0, 1}, 13));
        CHECK(!checks.condition(gate, {77, 0, 1}, 14));
        CHECK(checks.condition(gate, {77, 0, 0}, 15));
        CHECK(checks.condition(hire_check, {88, 77, 2}, 16));
        CHECK(checks.condition(hire_check, {89, 77, 2}, 17));
        CHECK(checks.pop(event) && capture_line(event).find("GameContentOpen_Hyosi subject=77 result=fail") != std::string::npos);
        CHECK(checks.pop(event) && capture_line(event).find("result=pass") != std::string::npos);
        CHECK(checks.pop(event) && capture_line(event).find("CanAddHyosi subject=88 other=77 result=unknown") != std::string::npos);
        CHECK(checks.pop(event) && !checks.size);
        checks.poll(20, true, observed);
        CHECK(!observed.add.sequence && !observed.remove.sequence);
        checks.boundary(CaptureKind::LoadRequest, 21);
        CHECK(!checks.condition(gate, {77, 0, 0}, 22));
        checks.boundary(CaptureKind::Ready, 23);
        CHECK(checks.condition(gate, {77, 0, 0}, 24));
        CHECK(!checks.condition(gate, {77, 0, 1}, 2023));
        checks.boundary(CaptureKind::Stop, 2024);
        CHECK(!checks.size);
    }
    {
        constexpr uintptr_t control = 96, vt = 77;
        put(control, vt);
        put(control + 0x180, uint16_t{65535});
        put(control + 0x1a8, uint8_t{0});
        put(control + 0x1ad, uint8_t{1});
        QuickSlot sample{};
        CHECK(copy_quick_slot(control, vt, sample, read));
        CHECK(sample.row == UINT16_MAX && !sample.support && sample.cached_open);
        CHECK(!copy_quick_slot(control, vt + 1, sample, read));
        CHECK(!copy_quick_slot(0, vt, sample, read));
        CHECK(!copy_quick_slot(UINTPTR_MAX - 5, vt, sample, read));
        put(control + 0x1a8, uint8_t{2});
        CHECK(!copy_quick_slot(control, vt, sample, read));
        put(control + 0x1a8, uint8_t{1});
        put(control + 0x1ad, uint8_t{2});
        CHECK(!copy_quick_slot(control, vt, sample, read));
        put(control + 0x1ad, uint8_t{1});
        int seen = 0;
        CHECK(!copy_quick_slot(control, vt, sample, [&](uintptr_t at, auto& v) {
            if (at == control && ++seen == 2) put(control + 0x180, uint16_t{5});
            return read(at, v);
        }));
        CHECK(seen == 2 && sample.row == UINT16_MAX && !sample.support);
        Capture slots{};
        Trace observed{};
        CaptureRecord event{};
        const auto refresh = CaptureKind::SlotRefresh, action = CaptureKind::SlotAction;
        slots.poll(10, false, observed);
        CHECK(!slots.quick_slot(refresh, sample, 11));
        slots.poll(12, true, observed);
        CHECK(slots.quick_slot(refresh, sample, 13));
        CHECK(!slots.quick_slot(refresh, sample, 14));
        CHECK(slots.pop(event) && capture_line(event).find(
            "QuickSlot refresh-entry row=none IsHyosiSlot=0 cached_open=1") != std::string::npos);
        CHECK(copy_quick_slot(control, vt, sample, read));
        CHECK(slots.quick_slot(action, sample, 15));
        CHECK(slots.pop(event) && capture_line(event).find(
            "QuickSlot action-entry row=5 IsHyosiSlot=1 cached_open=1") != std::string::npos);
        {
            const auto input = CaptureKind::SlotInput;
            constexpr uintptr_t element = 800;
            put(control + 0x17c, uint16_t{12});
            put(control + 0x17e, uint8_t{0});
            put(control + 0x1aa, uint8_t{1});
            put(control + 0x1ac, uint8_t{0});
            QuickSlot button{};
            CHECK(copy_quick_slot(control, vt, button, read, input, 3));
            CHECK(button.input == 3 && button.select_enabled && !button.self && button.group == 12);
            CHECK(slots.quick_slot(input, button, 15) && !slots.quick_slot(input, button, 15));
            CHECK(slots.pop(event) && capture_line(event).find("QuickSlot input-entry") != std::string::npos);
            CHECK(capture_line(event).find("group_row=12 self=0 select_enabled=1 skip_action=0 input=3") != std::string::npos);
            button.input = 4;
            CHECK(slots.quick_slot(input, button, 15) && slots.pop(event));
            button.support = 0;
            CHECK(!slots.quick_slot(input, button, 15));
            button.support = 1;
            button.input = 2;
            CHECK(!slots.quick_slot(input, button, 15));
            put(control + 0x1aa, uint8_t{2});
            CHECK(!copy_quick_slot(control, vt, button, read, input, 3));
            put(control + 0x1aa, uint8_t{0});
            put(control + 0x148, uintptr_t{0});
            CHECK(!copy_quick_slot(control, vt, button, read, action));
            put(control + 0x1ac, uint8_t{1});
            CHECK(copy_quick_slot(control, vt, button, read, action) && button.skip_action);
            put(control + 0x1ac, uint8_t{0});
            put(control + 0x148, element);
            put(element + 0xbc, uint8_t{1});
            CHECK(copy_quick_slot(control, vt, button, read, action));
            CHECK(button.visible && !button.skip_action && !button.select_enabled && !button.input);
            CHECK(slots.quick_slot(action, button, 15) && slots.pop(event));
            CHECK(capture_line(event).find("skip_action=0 visible=1") != std::string::npos);
            CHECK(!copy_quick_slot(control, vt, button, [&](uintptr_t at, auto& v) {
                if (at == element + 0xbc) put(control + 0x148, element + 1);
                return read(at, v);
            }, action));
            put(control + 0x148, uintptr_t{UINTPTR_MAX});
            CHECK(!copy_quick_slot(control, vt, button, read, action));
        }
        CHECK(slots.quick_slot(refresh, sample, 16));
        sample.support = 0;
        CHECK(slots.quick_slot(refresh, sample, 17));
        CHECK(!slots.quick_slot(CaptureKind::Add, sample, 18));
        slots.poll(20, true, observed);
        CHECK(!observed.add.sequence && !observed.remove.sequence);
        slots.boundary(CaptureKind::LoadRequest, 21);
        CHECK(!slots.quick_slot(refresh, sample, 22));
        slots.boundary(CaptureKind::Ready, 23);
        CHECK(slots.quick_slot(refresh, sample, 24));
        CHECK(!slots.quick_slot(refresh, sample, 2023));
        slots.poll(2024, true, observed);
        CHECK(slots.quick_slot(refresh, sample, 2025));
        slots.boundary(CaptureKind::Stop, 2026);
        CHECK(!slots.size && !slots.quick_slot(refresh, sample, 2027));
        std::fill(memory.begin(), memory.end(), uint8_t{0});
    }
    {
        Capture log{};
        Trace observed{};
        CaptureRecord event{};
        Snapshot roster{};
        roster.owner_key = 77;
        roster.count = 1;
        auto& e = roster.entries[0];
        e.mercenary_no = hire;
        e.actor_key = 88;
        SupportHires registered{};
        registered.known = true;
        registered.count = 1;
        registered.numbers[0] = hire;
        put(span, uintptr_t{132});
        CHECK(return_site(span, 100, 64, read) == 32);
        CHECK(!return_site(span, 132, 64, read) && !return_site(span, 100, 32, read));
        CHECK(!return_site(UINTPTR_MAX, 100, 64, read));
        constexpr uintptr_t stack = 512;
        // Before the function chain, [RSP] is the game caller. The former
        // +0x40 slot is unrelated and can even contain a plausible game PC.
        put(stack, uintptr_t{133});
        put(stack + 0x40, uintptr_t{155});
        put(stack + 0x1e0, uintptr_t{134});
        put(stack + 0x230, uintptr_t{135});
        put(stack + 0x280, uintptr_t{136});
        unsigned samples = 0;
        const auto hints = [&] {
            ++samples;
            return logout_hints(stack, stack, memory.size(), 100, 64, read);
        };
        const auto request = [&](uint32_t key, uint8_t reason, uint64_t now, uint32_t thread = 41) {
            return log.record_logout(CaptureKind::SupportLogoutCall, key, reason, 0, now, thread, hints);
        };
        CHECK(!logout_hints(UINTPTR_MAX - 3, 0, UINTPTR_MAX, 100, 64, read).caller);
        CHECK(!logout_hints(stack, stack + 1, memory.size(), 100, 64, read).caller);
        CHECK(!logout_hints(stack, stack, stack + 7, 100, 64, read).caller);
        const auto partial = logout_hints(stack, stack, stack + 0x280, 100, 64, read);
        CHECK(partial.caller == 33 && partial.cost == 34 && partial.dispatch == 35 && !partial.origin);
        put(stack + 0x230, uintptr_t{999});
        const auto missing = logout_hints(stack, stack, memory.size(), 100, 64, read);
        CHECK(missing.cost == 34 && !missing.dispatch && !missing.origin);
        put(stack + 0x230, uintptr_t{135});
        constexpr uintptr_t message = 32, payload = 220;
        put(message + 0x50, uint32_t{77});
        put(message + 0x68, uint16_t{11});
        put(message + 0x70, payload);
        put(payload, uint16_t{0x80f});
        put(payload + 2, uint8_t{0xff});
        put(payload + 3, hire);
        uint32_t owner = 0;
        CHECK(!unspawn_message(message, hire ^ (UINT64_C(1) << 32), owner, read));
        CHECK(!unspawn_message(UINTPTR_MAX, hire, owner, read));
        for (auto off : {message + 0x68, payload, payload + 2, payload + 10}) {
            memory[off] ^= 1;
            CHECK(!unspawn_message(message, hire, owner, read));
            memory[off] ^= 1;
        }
        put(message + 0x70, UINTPTR_MAX);
        CHECK(!unspawn_message(message, hire, owner, read) && !owner);
        put(message + 0x70, payload);
        CHECK(unspawn_message(message, hire, owner, read) && owner == 77);
        put(stack + 0x50, uintptr_t{142});
        put(stack + 0xd0, uintptr_t{143});
        put(stack + 0xf0, uintptr_t{999});
        put(stack + 0x150, uintptr_t{144});
        const auto send = CaptureKind::SupportUnspawnSend, cost = CaptureKind::SupportUnspawnCost;
        unsigned upstream = 0;
        const auto unspawn = [&](CaptureKind kind, uint32_t who, uint64_t number, uint64_t now) {
            return log.record_unspawn(kind, who, number, now, 44, [&] {
                ++upstream;
                return unspawn_hints(kind == send, stack_sites(stack, stack, memory.size(), 100, 64, read));
            });
        };
        CHECK(!unspawn(send, owner, hire, 9));
        CHECK(!logout_hints(stack, stack, memory.size(), 100, 33, read).caller);
        CHECK(!request(88, 89, 9) && !samples);
        log.poll(10, false, observed);
        log.roster(roster, registered, 11);
        e.actor_verified = 1;
        log.verify(roster, 88, 12);
        CHECK(!log.logout(88, 93, 32, 13));
        log.poll(20, true, observed);
        log.roster(roster, registered, 21);
        e.actor_verified = 0;
        log.verify(roster, 88, 22);
        CHECK(!log.logout(88, 93, 32, 23));
        CHECK(!unspawn(cost, owner, hire, 23));
        e.actor_verified = 1;
        log.verify(roster, 88, 24);
        log.roster(roster, registered, 25);
        CHECK(!unspawn(send, 99, hire, 26) && !unspawn(cost, owner, static_cast<uint32_t>(hire), 26));
        CHECK(!unspawn(CaptureKind::Add, owner, hire, 26) && upstream == 0);
        CHECK(unspawn(send, owner, hire, 26) && log.pop(event) && upstream == 1);
        CHECK(capture_line(event).find("support unspawn-send owner=77 hire=18446744073709551614 actor=88 thread=44 caller_rva=33 origin_hint=42 parent80_hint=43 member_hint=44") != std::string::npos);
        CHECK(unspawn(cost, owner, hire, 26) && log.pop(event) && upstream == 2);
        CHECK(!event.unspawn.origin && capture_line(event).find("support unspawn-cost owner=77 hire=18446744073709551614 actor=88 thread=44 caller_rva=33") != std::string::npos);
        CHECK(!log.logout(77, 93, 32, 26) && !log.logout(89, 93, 32, 26));
        CHECK(log.logout(88, 93, 32, 27) && log.pop(event));
        CHECK(event.kind == CaptureKind::SupportLogout && event.numbers[0] == hire);
        CHECK(capture_line(event).find("logout-entry owner=77 hire=18446744073709551614 actor=88 reason=93 return_rva=32") != std::string::npos);
        CHECK(!request(99, 89, 27) && !request(88, 93, 27) && !request(88, 89, 27, 0));
        CHECK(!log.record_logout(CaptureKind::Add, 88, 89, 0, 27, 41, hints) && !samples);
        CHECK(request(88, 25, 27) && log.pop(event));
        CHECK(capture_line(event).find("reason=25 caller_rva=33 thread=41") != std::string::npos);
        CHECK(samples == 1 && !event.hints.cost && !event.hints.dispatch && !event.hints.origin);
        samples = 0;
        CHECK(request(88, 89, 27) && log.logout(88, 89, 32, 27, 41));
        CHECK(samples == 1 && log.pop(event) && event.kind == CaptureKind::SupportLogoutCall);
        CHECK(capture_line(event).find("logout-call owner=77 hire=18446744073709551614 actor=88 reason=89 caller_rva=33 cost_hints=34,35,36 thread=41") != std::string::npos);
        CHECK(log.pop(event) && event.kind == CaptureKind::SupportLogout && !event.hints.caller);
        CHECK(capture_line(event).find("reason=89 return_rva=32 thread=41") != std::string::npos);
        // A non-game caller stays unknown even if the old slot looks valid.
        put(stack, uintptr_t{999});
        CHECK(request(88, 89, 27) && log.pop(event) && !log.size);
        CHECK(samples == 2 && capture_line(event).find("caller_rva=unknown thread=41") != std::string::npos);
        CHECK(log.logout(88, 89, 0, 27, 42) && log.pop(event));
        CHECK(!event.hints.caller && !event.hints.origin && samples == 2);
        CHECK(!log.live.add.sequence && !log.live.remove.sequence);
        roster.owner_key = 99;
        log.roster(roster, registered, 28);
        CHECK(!log.logout(88, 93, 32, 29));
        log.verify(roster, 88, 30);
        e.actor_key = 90;
        log.roster(roster, registered, 31);
        CHECK(!log.logout(88, 93, 32, 32) && !log.logout(90, 93, 32, 32));
        CHECK(!unspawn(send, 99, hire, 32));
        log.verify(roster, 90, 33);
        CHECK(log.logout(90, 7, 0, 34) && log.pop(event));
        CHECK(capture_line(event).find("reason=7 return_rva=unknown") != std::string::npos);
        log.roster(roster, {}, 35);
        CHECK(!log.logout(90, 7, 0, 36));
        CHECK(!unspawn(cost, 99, hire, 36));
        roster.count = 2;
        roster.entries[1].mercenary_no = 12;
        roster.entries[1].actor_key = 90;
        log.roster(roster, registered, 37);
        log.verify(roster, 90, 38);
        CHECK(!log.logout(90, 7, 0, 39));
        CHECK(!unspawn(send, 99, hire, 39));
        roster.count = 1;
        log.roster(roster, registered, 40);
        log.verify(roster, 90, 41);
        log.poll(1810, true, observed);
        CHECK(!log.logout(90, 7, 0, 2040)); // roster expired even though polling continued
        CHECK(!request(90, 89, 2040) && samples == 2);
        CHECK(!unspawn(cost, 99, hire, 2040));
        log.roster(roster, registered, 2042);
        CHECK(!log.logout(90, 7, 0, 2043));
        log.verify(roster, 90, 2044);
        log.boundary(CaptureKind::LoadRequest, 2045);
        CHECK(!unspawn(send, 99, hire, 2046) && upstream == 2);
        CHECK(!log.logout(90, 7, 0, 2046));
        CHECK(!request(90, 89, 2046) && samples == 2);
        log.boundary(CaptureKind::Ready, 2047);
        CHECK(!log.logout(90, 7, 0, 2048));
        event = {};
        event.kind = CaptureKind::Add;
        event.call.server = true;
        event.return_rva = 32;
        CHECK(capture_line(event).find("return_rva=32") != std::string::npos);
        // The mock stack and message overlap the following clan fixture.
        std::fill(memory.begin(), memory.end(), uint8_t{0});
    }
    {
        // Build independent input and acknowledgement records. The server
        // selects a compact row, the client receives the game data key.
        constexpr uintptr_t comp = 16, actor = 48, parts = 192, table = 464, manager = 480;
        constexpr uintptr_t rows = 560, skill = 720, input = 752, buffer = 800, wire = 1232;
        const TimerTables tables{88, table, 93};
        put(comp, tables.server);
        put(comp + 8, actor);
        put(actor + 0x60, uint32_t{77});
        put(actor + 0x68, parts);
        put(parts + 0xf0, comp);
        CHECK(skill_actor(comp, tables.server, read) == 77 && skill_actor(comp, 0, read) == 77);
        CHECK(!skill_actor(comp, 99, read) && !skill_actor(UINTPTR_MAX, 0, read));
        put(parts + 0xf0, comp+1);
        CHECK(!skill_actor(comp, 0, read));
        put(table, manager);
        put(manager, tables.manager_vt);
        put(manager + 0x18, rows);
        put(manager + 0x20, uint32_t{3});
        put(rows + 2*0x30 + 0x20, skill);
        put(skill, uint16_t{TimerSample::skill});
        put(input, buffer);
        put(buffer + 0xe8, uint16_t{2});
        put(buffer + 0xea, uint16_t{UINT16_MAX});
        put(buffer + 0x118, uint64_t{10000});
        put(buffer + 0x120, uint64_t{40000});
        put(buffer + 0x130, uint32_t{UINT32_MAX});
        put(buffer + 0x134, uint32_t{0});
        put(buffer + 0x138, uint32_t{77});
        put(buffer + 0x13c, uint32_t{77});
        put(buffer + 0x144, uint32_t{1});
        put(wire, TimerSample::skill);
        put(wire + 8, uint32_t{1});
        put(wire + 0xc, uint32_t{0});
        put(wire + 0x10, uint32_t{2147483669u});
        put(wire + 0x14, uint32_t{77});
        put(wire + 0x18, uint32_t{77});
        put(wire + 0x38, uint64_t{10000});
        put(wire + 0x40, uint64_t{40000});
        const auto original = memory;
        TimerSample request{}, ack{};
        CHECK(timer_request(input, tables, request, read));
        put(comp+0x58,buffer);
        put(comp+0x60,uint32_t{1});
        auto active_effect = request;
        active_effect.uid = 2147483669u;
        put(buffer+0x130,active_effect.uid);
        CHECK(walk::same_effect(comp,tables,active_effect,read));
        ++active_effect.end;
        CHECK(!walk::same_effect(comp,tables,active_effect,read));
        --active_effect.end;
        put(comp+0x60,uint32_t{2});
        put(buffer+0x150+0x130,active_effect.uid);
        CHECK(!walk::same_effect(comp,tables,active_effect,read));
        put(comp+0x60,uint32_t{257});
        CHECK(!walk::same_effect(comp,tables,active_effect,read));
        memory = original;
        CHECK(request.row == 2 && request.preview_end(77) == 70000);
        CHECK(!request.preview_end(78) && timer_ack(wire, ack, read));
        CHECK(ack.start == request.start && ack.end == request.end && ack.uid == 2147483669u);
        CHECK(!ack.preview_end(77) && memory == original);
        CHECK(!timer_request(UINTPTR_MAX, tables, request, read) && !timer_ack(UINTPTR_MAX, ack, read));
        for (int reason = 0; reason < 9; ++reason) {
            auto bad = request;
            if (reason == 0) bad.level = 2;
            if (reason == 1) bad.uid = 99;
            if (reason == 2) bad.index = 1;
            if (reason == 3) bad.actor_a = 78;
            if (reason == 4) bad.actor_b = 78;
            if (reason == 5) bad.row = UINT16_MAX;
            if (reason == 6) ++bad.end;
            if (reason == 7) bad.start = 0;
            if (reason == 8) { bad.start = INT64_MAX - 40000; bad.end = bad.start + 30000; }
            CHECK(!bad.preview_end(77));
        }
        put(manager + 0x20, uint32_t{2});
        CHECK(!timer_request(input, tables, request, read));
        put(manager + 0x20, uint32_t{3});
        put(buffer + 0xea, uint16_t{0});
        CHECK(!timer_request(input, tables, request, read));
        put(buffer + 0xea, uint16_t{UINT16_MAX});
        put(skill, uint16_t{65419}); // separate cooldown
        put(wire, uint32_t{65419});
        CHECK(!timer_request(input, tables, request, read) && !timer_ack(wire, ack, read));
        std::fill(memory.begin(), memory.end(), uint8_t{0});
    }
    {
        constexpr uintptr_t ctx = 16, handle = 176, ai = 192, vt = 240, slot = 909;
        constexpr uintptr_t actor = 300, parts = 460, frame = 640;
        put(ctx + 0x70, handle);
        put(handle, ai);
        put(ai, vt);
        put(vt + 66 * 8, slot);
        put(ai + 8, actor);
        put(actor + 0x60, uint32_t{88});
        put(actor + 0x68, parts);
        put(parts + 0x58, ai);
        CHECK(ai_actor(ctx, slot, read) == 88);
        // The condition dispatcher has a separate context handle. Resolve
        // parent groups only through an exact same-stack chain.
        CHECK(!ai_actor(ctx, slot, read, 0x68));
        put(ctx + 0x68, handle);
        CHECK(ai_actor(ctx, slot, read, 0x68) == 88);
        using F = FollowCheck;
        constexpr FollowSites sites{123, 134, 135, 136, 500, 530, 580, 590};
        using Side = FollowSide;
        // A server-side selector can have been evaluated by client AI.
        // Require independent component identity even when both share a key.
        CHECK(follow_subject(ctx, 88, sites, slot, read) == Side::Unknown);
        put(ctx, vt);
        put(ctx + 8, actor);
        put(handle, ctx);
        put(parts + 0x58, ctx);
        CHECK(follow_subject(ctx, 88, sites, slot, read) == Side::Server);
        CHECK(follow_subject(ctx, 88, sites, slot + 1, read) == Side::Unknown);
        put(ctx, sites.client_ai);
        CHECK(follow_subject(ctx, 88, sites, slot, read) == Side::Client);
        CHECK(follow_subject(ctx, 89, sites, slot, read) == Side::Unknown);
        CHECK(follow_subject(UINTPTR_MAX, 88, sites, slot, read) == Side::Unknown);
        CHECK(!ai_actor(ctx, slot, read)); // removal and action probes stay server-only
        put(parts + 0x58, ai);
        CHECK(follow_subject(ctx, 88, sites, slot, read) == Side::Unknown);
        put(handle, ai);
        constexpr uintptr_t sp = 800, entry = sp + 0x78, parent = entry + 0xc0, grand = parent + 0xd0;
        put(entry, sites.dispatch);
        put(entry + 0xa8, 1u);
        put(entry + 0x80, sites.and_return);
        put(parent, sites.dispatch);
        put(parent + 0xa8, 317u);
        put(parent + 0x80, sites.or_return);
        put(grand, sites.dispatch);
        put(grand + 0xa8, 377u);
        FollowPath path{};
        FollowStats counters{};
        CHECK(counters.text().empty());
        counters.enabled = true;
        CHECK(follow_path(sites, sp, sp, memory.size(), F::Role, path, read));
        CHECK(path.operation == 304 && path.parent == 317 && path.outer_operation == 305 && path.outer == 377);
        counters.note(F::Role, path, 0);
        put(grand, uintptr_t{1});
        CHECK(follow_path(sites, sp, sp, memory.size(), F::Role, path, read) && path.outer_operation == 0);
        counters.note(F::Role, path, 1);
        CHECK(counters.role317.pass == 1 && !counters.role317.fail);
        put(parent + 0xa8, 597u);
        CHECK(follow_path(sites, sp, sp, memory.size(), F::Role, path, read));
        counters.note(F::Role, path, 1);
        CHECK(counters.member597.fail == 1);
        put(entry + 0x80, sites.not_return);
        put(entry + 0xa8, 3u);
        put(parent + 0xa8, 235u);
        CHECK(follow_path(sites, sp, sp, memory.size(), F::Role, path, read));
        counters.note(F::Role, path, 2);
        CHECK(counters.exclude235.other == 1);
        CHECK(!follow_path(sites, sp, sp + 1, memory.size(), F::Role, path, read));
        CHECK(!follow_path(sites, sp, sp, entry + 0xab, F::Role, path, read));
        CHECK(!follow_path(sites, sp, sp, memory.size(), F::Formation, path, read));
        CHECK(!follow_path(sites, UINTPTR_MAX - 3, 0, UINTPTR_MAX, F::Order, path, read));
        put(entry + 0x80, sites.and_return);
        put(entry + 0xa8, 0u);
        put(parent + 0xa8, 597u);
        CHECK(follow_path(sites, entry - 0xa8, 0, memory.size(), F::Formation, path, read));
        counters.note(F::Formation, path, 1);
        CHECK(counters.leader597.fail == 1);
        counters.client.note(F::Formation, path, 0);
        CHECK(counters.client.leader597.pass == 1 && counters.leader597.pass == 0);
        CHECK(counters.text().find(" client_leader597=1/0/0 ") != std::string::npos);
        CHECK(follow_path(sites, entry - 0xb8, 0, memory.size(), F::Order, path, read));
        CHECK(follow_path(sites, entry - 0x28, 0, memory.size(), F::Accompany, path, read));
        put(actor, sites.user);
        uint32_t who = 0;
        bool user = false;
        put(actor, sites.client_user);
        CHECK(follow_receiver(ai, actor, sites, who, user, read, false, Side::Client) && user && who == 88);
        CHECK(follow_receiver(ai, actor, sites, who, user, read) && !user);
        put(actor, sites.user);
        CHECK(follow_receiver(ai, actor, sites, who, user, read) && user && who == 88);
        counters.receiver(who, 88, user, 0);
        counters.receiver(who, 77, user, 1);
        counters.receiver(who, 88, user, 2);
        CHECK(counters.receiver_user.fail == 1 && counters.receiver_other.pass == 1);
        CHECK(counters.text().find("owner_user_virtual=0/1/0") != std::string::npos);
        CHECK(!follow_receiver(ai, actor+1, sites, who, user, read));
        CHECK(!follow_receiver(0, actor, sites, who, user, read, true));
        put(parts + 0x58, uintptr_t{0});
        CHECK(!follow_receiver(0, actor, sites, who, user, read));
        CHECK(!follow_receiver(0, actor, FollowSites{}, who, user, read, true));
        CHECK(follow_receiver(0, actor, sites, who, user, read, true) && user && who == 88);
        counters.resolved(who, 88, user, false);
        counters.resolved(who, 88, user, true);
        counters.resolved(who, 77, user, false);
        CHECK(counters.resolved_user == 2 && counters.resolved_owner == 2 && counters.resolved_other == 1);
        CHECK(counters.user_without_ai == 1 && counters.text().find(" resolved_user=2 ") != std::string::npos);
        put(parts + 0x58, ai + 1);
        CHECK(!follow_receiver(ai, actor, sites, who, user, read));
        put(parts + 0x58, ai);
        std::fill(memory.begin()+sp, memory.end(), uint8_t{0});
        CHECK(!ai_actor(0, slot, read) && !ai_actor(UINTPTR_MAX, slot, read));
        CHECK(!ai_actor(ctx, slot + 1, read) && !ai_actor(ctx, 0, read));
        put(parts + 0x58, ai + 1);
        CHECK(!ai_actor(ctx, slot, read));
        put(parts + 0x58, ai);
        for (uint32_t j = 0; j < 5; ++j) put(frame + 0x3ac + 4*j, j + 10);
        AiAction sample{};
        CHECK(ai_action(frame, sample, read) && sample.words[0] == 10 && sample.words[4] == 14);
        CHECK(!ai_action(0, sample, read) && !ai_action(UINTPTR_MAX, sample, read));
        CHECK(!ai_action(memory.size() - 0x3bf, sample, read));
        unsigned copies = 0;
        CHECK(!ai_action(frame, sample, [&](uintptr_t p, auto& words) {
            if (!read(p, words)) return false;
            words[4] += copies++;
            return true;
        }));
        CHECK(sample.words[4] == 14);
        constexpr uintptr_t block = 840;
        for (uint32_t j = 0; j < 5; ++j) put(block + 4*j, j + 20);
        put(block + 0x120, uint32_t{88});
        CHECK(ai_selection(block, 128, memory.size(), 88, sample, read) && sample.words[4] == 24);
        CHECK(!ai_selection(block, 128, memory.size(), 89, sample, read));
        CHECK(!ai_selection(block, block+1, memory.size(), 88, sample, read));
        CHECK(!ai_selection(block, 128, block+0x123, 88, sample, read));
        Snapshot roster{};
        roster.owner_key = 77;
        roster.count = 1;
        auto& e = roster.entries[0];
        e.character_row = 6926;
        e.membership_known = 1;
        e.mercenary_no = hire;
        SupportHires registered{};
        registered.known = true;
        registered.count = 1;
        registered.numbers[0] = hire;
        Capture log{};
        Trace observed{};
        QuickSlot slot_action{};
        slot_action.support = slot_action.visible = slot_action.cached_open = slot_action.select_enabled = 1;
        CaptureRecord line{};
        unsigned samples = 0;
        const auto report = [&](uint32_t key, uint64_t now) {
            return log.record_support(CaptureKind::SupportAiLogout, key, 44, 99, now, [&](CaptureRecord& record) {
                ++samples;
                return ai_action(frame, record.action, read);
            });
        };
        log.poll(1, true, observed);
        log.roster(roster, registered, 2);
        CHECK(log.quick_slot(CaptureKind::SlotAction, slot_action, 3) && log.pop(line));
        log.roster(roster, registered, 4);
        e.actor_key = 88;
        log.roster(roster, registered, 5);
        CHECK(!report(88, 6));
        e.actor_verified = 1;
        log.verify(roster, 88, 7);
        CHECK(!report(77, 8) && !report(99, 8) && samples == 0);
        const auto fresh = log;
        support_distance_tests(fresh, roster, registered);
        const auto timer = [&](CaptureKind kind, uint64_t now) {
            return log.record_support(kind, 88, 44, 99, now, [](CaptureRecord& r) {
                r.timer = {10000, 40000, UINT32_MAX, 0, 1, 88, 88, 2};
                return true;
            });
        };
        CHECK(log.record_support(CaptureKind::SupportAiSelect, 88, 44, 99, 9,
            [&](CaptureRecord& r) { return ai_selection(block, 128, memory.size(), 88, r.action, read); }));
        CHECK(log.pop(line) && capture_line(line).find("ai-select owner=77") != std::string::npos);
        CHECK(capture_line(line).find("action_words=20,21,22,23,24") != std::string::npos);
        CHECK(timer(CaptureKind::TimerRequest, 10) && log.pop(line) && line.preview_end == 70000);
        CHECK(capture_line(line).find("preview_end_ms=70000") != std::string::npos);
        log.roster(roster, registered, 11);
        CHECK(timer(CaptureKind::TimerRequest, 12) && log.pop(line) && !line.preview_end);
        for (auto k : {CaptureKind::TimerApply, CaptureKind::TimerRemove}) {
            log = fresh;
            CHECK(timer(k, 10) && log.pop(line) && !line.preview_end);
            CHECK(timer(CaptureKind::TimerRequest, 12) && log.pop(line) && !line.preview_end);
        }
        log = fresh;
        auto entered = slot_action;
        entered.input = 3;
        CHECK(log.quick_slot(CaptureKind::SlotInput, entered, 10) && log.pop(line));
        CHECK(timer(CaptureKind::TimerRequest, 12) && log.pop(line) && !line.preview_end);
        log = fresh;
        CHECK(!timer(CaptureKind::TimerRequest, 2010));
        log = fresh;
        for (uint64_t time = 500; time <= 37000; time += 500) {
            log.poll(time, true, observed);
            log.roster(roster, registered, time);
            log.verify(roster, 88, time);
        }
        CHECK(timer(CaptureKind::TimerRequest, 37346) && log.pop(line) && !line.preview_end);
        CHECK(report(88, 37347) && log.pop(line) && samples == 1);
        CHECK(capture_line(line).find("support ai-logout owner=77 hire=18446744073709551614 actor=88 thread=44 caller_rva=99 wheel_tick=3 action_words=10,11,12,13,14") != std::string::npos);
        CHECK(!log.live.add.sequence && !log.live.remove.sequence);
        const auto save = log;
        // A registered actor can still be logged after a disqualifying
        // change, but must lose its association with the wheel trial.
        for (int reason = 0; reason < 7; ++reason) {
            log = save;
            auto next = roster;
            auto support = registered;
            if (reason == 0) ++next.owner_key;
            if (reason == 1) ++next.entries[0].actor_key;
            if (reason == 2) ++next.called_count;
            if (reason == 3) ++next.active_count;
            if (reason == 4) ++next.entries[0].character_row;
            if (reason == 5) next.entries[0].membership_known = 0;
            if (reason == 6) support.numbers[0] = next.entries[0].mercenary_no = 12;
            log.roster(next, support, 37400);
            const auto key = next.entries[0].actor_key;
            log.verify(next, key, 37401);
            CHECK(report(key, 37402) && log.pop(line) && !line.wheel_tick);
            if (key == 88) CHECK(timer(CaptureKind::TimerRequest, 37403) && log.pop(line) && !line.preview_end);
        }
        log = save;
        log.boundary(CaptureKind::LoadRequest, 37500);
        CHECK(!report(88, 37501));
        log.boundary(CaptureKind::Ready, 37502);
        log.poll(37503, true, observed);
        log.roster(roster, registered, 37504);
        log.verify(roster, 88, 37505);
        CHECK(report(88, 37506) && log.pop(line) && !line.wheel_tick);
        CHECK(!report(88, 39506));
        std::fill(memory.begin(), memory.end(), uint8_t{0});
    }
    CaptureRecord incoming{};
    incoming.kind = CaptureKind::Add;
    put(span, Span{0, 0, 0});
    CHECK(copy_arguments(incoming, span, read) && !incoming.call.count);
    put(span, Span{args, 2, 2});
    put(args + 4, uint32_t{77});
    put(args + 0x10, UINT64_MAX);
    put(args + 0x20, uint16_t{5});
    put(args + 0x24, uint32_t{88});
    put(args + 0x28, uint8_t{2});
    put(args + 0x30, hire);
    put(args + 0x38, uint8_t{1});
    CHECK(copy_arguments(incoming, span, read));
    CHECK(incoming.call.count == 2 && incoming.call.rows[1] == 5 && incoming.actors[1] == 88);
    CHECK(incoming.call.types[1] == 2 && incoming.numbers[1] == hire && incoming.fixed[1] == 1);
    CHECK(capture_line(incoming).find("hire=18446744073709551614") != std::string::npos);
    CaptureRecord removal{};
    removal.kind = CaptureKind::Remove;
    put(args, uint16_t{5}); put(args + 2, uint16_t{0});
    CHECK(copy_arguments(removal, span, read) && removal.call.rows[0] == 5 && removal.call.rows[1] == 0);
    put(span, Span{args, 33, 33}); CHECK(!copy_arguments(removal, span, read));
    put(span, Span{UINTPTR_MAX - 1, 2, 2}); CHECK(!copy_arguments(removal, span, read));
    put(span, Span{0, 2, 2}); CHECK(!copy_arguments(removal, span, read));
    CHECK(!copy_arguments(removal, UINTPTR_MAX, read));

    // Replay the observed gap between world exit and re-entry. No pre-load
    // observation is exposed to the Lua script for the next world.
    Capture history{};
    Trace live{};
    history.poll(100, false, live);
    incoming.tick = 110; history.observe(incoming);
    history.poll(120, false, live);
    CHECK(live.add.sequence && !history.size);
    history.boundary(CaptureKind::LoadRequest, 140);
    CHECK(!history.until() && !history.live.add.sequence);
    history.boundary(CaptureKind::Ready, 3500);
    history.poll(3600, true, live);
    history.boundary(CaptureKind::LoadRequest, 4100);
    incoming.call.server = true; incoming.tick = 6300; history.observe(incoming);
    incoming.call.server = false; incoming.tick = 6400; history.observe(incoming);
    history.boundary(CaptureKind::Ready, 6713);
    history.poll(6820, true, live);
    CHECK(!live.add.sequence && history.size == 4);
    CaptureRecord rec{};
    CHECK(history.pop(rec) && rec.kind == CaptureKind::LoadRequest);
    CHECK(history.pop(rec) && rec.loading && rec.call.server && rec.tick == 6300 && rec.serial == 2);
    CHECK(history.pop(rec) && rec.loading && !rec.call.server && rec.tick == 6400 && rec.serial == 3);
    CHECK(history.pop(rec) && rec.kind == CaptureKind::Ready && !history.pop(rec));
    removal.call.count = 2;
    removal.call.server = true; removal.tick = 6900; history.observe(removal);
    removal.call.server = false; removal.tick = 6910; history.observe(removal);
    history.poll(7100, true, live);
    CHECK(live.remove.sequence == 2 && !live.remove.server);
    CHECK(history.pop(rec) && rec.call.server && !rec.loading);
    CHECK(history.pop(rec) && !rec.call.server && !history.pop(rec));
    history.boundary(CaptureKind::LoadRequest, 7400);
    history.boundary(CaptureKind::SaveLoad, 20000);
    CHECK(history.until() == 37400);
    incoming.tick = 37400; history.observe(incoming);
    CHECK(history.size == 2);
    history.boundary(CaptureKind::Ready, 38000);
    CHECK(!history.until());
    history.boundary(CaptureKind::Stop, 38001);
    CHECK(!history.size && !history.until());
    history.poll(40000, true, live);
    for (unsigned i = 0; i < Capture::capacity + 2; ++i) {
        incoming.tick = 40001 + i; history.observe(incoming);
    }
    CHECK(history.size == Capture::capacity && history.overwritten == 2);
    CHECK(history.pop(rec) && rec.tick == 40003);
    history.boundary(CaptureKind::Stop, 40100);
    CHECK(!history.pop(rec) && !history.overwritten && !history.live.add.sequence);
    put(clan + 0x18, Span{owned,1,1});
    put(clan + 0xb8, Span{active,1,2});
    put(owned, record);
    put(record + 0x24, uint16_t{642});
    put(record + 0x28, hire);
    put(record + 0x50, uint32_t{88});
    put(record + 0xed, uint8_t{1});
    put(record + 0xf2, uint16_t{21});
    put(active, uint16_t{642});
    put(active + 4, uint32_t{88});
    put(active + 8, uint8_t{0}); // type zero is not a membership bit
    put(active + 0x10, hire);
    Snapshot s{};
    s.owner_key = 77;
    CalledKeys pending{};
    put(clan + 0xe8, Span{args, 2, 2});
    put(args, uint32_t{1}); put(args + 4, uint32_t{6});
    CHECK(copy_clan(clan, layout, s, read, nullptr, &pending));
    CHECK(s.called_count == 2 && pending.known && pending.keys[0] == 1 && pending.keys[1] == 6);
    put(clan + 0xe8, Span{args, 33, 33});
    CHECK(copy_clan(clan, layout, s, read, nullptr, &pending) && !pending.known && s.called_count == 33);
    put(clan + 0xe8, Span{UINTPTR_MAX - 3, 2, 2});
    CHECK(copy_clan(clan, layout, s, read, nullptr, &pending) && !pending.known);
    put(clan + 0xe8, Span{0, 0, 0});
    CHECK(copy_clan(clan, layout, s, read));
    auto& e = s.entries[0];
    CHECK(s.count == 1 && s.active_count == 1 && e.accompanying && !e.accompany_type);
    CHECK(e.occupation_mask == 2 && e.summon_tag == 21 && !e.eligible && !e.assignment_known);
    {
        OperationRows operations{};
        put(record + 0x56, uint16_t{0});
        CHECK(copy_clan(clan, layout, s, read, nullptr, nullptr, &operations));
        CHECK(operations.count == 1 && operations.at(0).known && operations.at(0).node == 0);
        CHECK(!operations.at(1).known && !operations.at(UINT32_MAX).known);
        put(record + 0x56, uint16_t{0xffff});
        CHECK(copy_clan(clan, layout, s, read, nullptr, nullptr, &operations));
        CHECK(operations.at(0).known && operations.at(0).node == UINT16_MAX);
        CHECK(copy_clan(clan, layout, s, [&](uintptr_t p, auto& v) {
            return p != record + 0x56 && read(p,v);
        }, nullptr, nullptr, &operations) && !operations.at(0).known);
        unsigned spans = 0;
        CHECK(!copy_clan(clan, layout, s, [&](uintptr_t p, auto& v) {
            return (p != clan + 0x18 || ++spans == 1) && read(p,v);
        }, nullptr, nullptr, &operations) && !operations.at(0).known);
        CHECK(copy_clan(clan, layout, s, read));
    }
    {
        SupportHires support{};
        put(clan + 0xa8, Span{0,0,0});
        copy_support(clan, s, support, read);
        CHECK(support.known && support.count == 0); // Never infer registration from a flag.
        put(clan + 0xa8, Span{args,1,2});
        put(args, hire);
        copy_support(clan, s, support, read);
        CHECK(support.known && support.count == 1 && support.numbers[0] == hire);
        int headers = 0;
        copy_support(clan, s, support, [&](uintptr_t at, auto& v) {
            if (at == clan + 0xa8 && ++headers == 2) put(at, Span{args,0,2});
            return read(at, v);
        });
        CHECK(headers == 2 && !support.known);
        for (auto bad : {Span{0,1,1}, Span{args,1,0}, Span{args+1,1,1},
                         Span{UINTPTR_MAX-7,1,1}, Span{args,33,33}, Span{1800,1,1}}) {
            put(clan + 0xa8, bad);
            copy_support(clan, s, support, read);
            CHECK(!support.known);
        }
        put(clan + 0xa8, Span{args,1,1});
        put(args, hire - 1);
        copy_support(clan, s, support, read);
        CHECK(!support.known);
        s.count = 2;
        s.entries[1].mercenary_no = hire - 1;
        put(clan + 0xa8, Span{args,2,2});
        put(args + 8, hire - 1);
        copy_support(clan, s, support, read);
        CHECK(!support.known);
        put(args, hire);
        copy_support(clan, s, support, read);
        CHECK(support.known && support.count == 2 && support.numbers[1] == hire - 1);
        s.count = 1;
    }
    {
        // The offsets come from IDs, so a later build may have every field somewhere else.
        Layout moved{};
        for (auto* offset : {&moved.owned, &moved.support, &moved.active, &moved.called}) *offset += 8;
        moved.row = 0x30; moved.number = 0x38; moved.actor_key = 0x60; moved.operation_node = 0x66;
        moved.occupation = 0xfc; moved.summon_tag = 0x102;
        moved.party_actor = 0x14; moved.party_type = 2; moved.party_number = 8; moved.party_fixed = 0x18;
        moved.party_stride = 0x28;
        CHECK(moved.valid());
        std::map<uintptr_t, uint8_t> bytes;
        const auto set = [&](uintptr_t p, auto v) {
            uint8_t raw[sizeof v];
            std::memcpy(raw, &v, sizeof v);
            for (size_t i = 0; i < sizeof v; ++i) bytes[p + i] = raw[i];
        };
        const auto peek = [&](uintptr_t p, auto& v) {
            uint8_t raw[sizeof v]{};
            for (size_t i = 0; i < sizeof v; ++i) if (const auto b = bytes.find(p + i); b != bytes.end()) raw[i] = b->second;
            std::memcpy(&v, raw, sizeof v);
            return true;
        };
        constexpr uintptr_t c = 0x10000, list = 0x20000, one = 0x30000, party = 0x40000, calls = 0x50000, helpers = 0x60000;
        set(c + moved.owned, Span{list, 1, 1}); set(list, one);
        set(c + moved.active, Span{party, 1, 1});
        set(c + moved.called, Span{calls, 1, 1}); set(calls, uint32_t{77});
        set(c + moved.support, Span{helpers, 1, 1}); set(helpers, uint64_t{hire});
        set(one + moved.row, uint16_t{642}); set(one + moved.number, uint64_t{hire});
        set(one + moved.actor_key, uint32_t{88}); set(one + moved.operation_node, uint16_t{9});
        set(one + moved.occupation + 1, uint8_t{1}); set(one + moved.summon_tag, uint16_t{21});
        set(party, uint16_t{642}); set(party + moved.party_actor, uint32_t{88});
        set(party + moved.party_type, uint8_t{3}); set(party + moved.party_number, uint64_t{hire});
        set(party + moved.party_fixed, uint8_t{1});
        Snapshot r{};
        r.owner_key = 44;
        CalledKeys keys{};
        OperationRows nodes{};
        SupportHires helpers_read{};
        CHECK(copy_clan(c, moved, r, peek, nullptr, &keys, &nodes));
        const auto& m = r.entries[0];
        CHECK(r.count == 1 && m.mercenary_no == hire && m.character_row == 642 && m.actor_key == 88);
        CHECK(m.occupation_mask == 2 && m.summon_tag == 21 && m.accompanying == 1);
        CHECK(m.active_actor_key == 88 && m.accompany_type == 3 && m.fixed == 1);
        CHECK(keys.known && keys.keys[0] == 77 && nodes.at(0).known && nodes.at(0).node == 9);
        copy_support(c, r, helpers_read, peek, moved);
        CHECK(helpers_read.known && helpers_read.count == 1 && helpers_read.numbers[0] == hire);
        // With the offsets of another build the copy refuses instead of making up a roster.
        CHECK(!copy_clan(c, layout, r, peek) || !r.count);
    }
    CHECK(!select(s, {hire,88,44,642}) && !select(s, {hire,99,77,642}));
    CHECK(!select(s, {hire,88,77,12}) && !select(s, {hire - 1,88,77,642}));
    CHECK(select(s, {hire,88,77,642}) && e.actor_verified);
    put(active + 0x10, UINT64_MAX);
    CHECK(copy_clan(clan, layout, s, read) && !e.membership_known);
    put(active + 0x10, hire);
    put(active + 4, uint32_t{100});
    CHECK(!copy_clan(clan, layout, s, read));
    put(clan + 0xb8, Span{active,33,33});
    CHECK(!copy_clan(clan, layout, s, read));
    put(clan + 0xb8, Span{active,0,1});
    put(clan + 0x18, Span{owned,2,2});
    put(owned + 8, record);
    CHECK(!copy_clan(clan, layout, s, read));
    put(clan + 0x18, Span{owned,1,1});
    int passes = 0;
    CHECK(!copy_clan(clan, layout, s, [&](uintptr_t p, auto& v) {
        if (p == clan + 0x18 && ++passes == 2) put(p, Span{owned,0,1});
        return read(p,v);
    }));
    put(clan + 0x18, Span{owned,1,1});
    CHECK(copy_clan(clan, layout, s, read) && !e.accompanying && e.membership_known);
    CHECK(select(s, {hire,88,77,642}));
    Session session;
    unsigned submitted = 0;
    auto submit = [&](uint32_t cmd, uint64_t owner = 6) {
        return session.submit(s, e, cmd, owner, 1, 200, {8,9}, [&](const Request& req) -> const char* {
            CHECK(req.number == hire && req.assignment == 55 && req.actor == 88 && req.row == 642);
            ++submitted; return nullptr;
        });
    };
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted); // unverified assignment
    e.assignment_known = e.eligible = 1;
    e.assignment = 55;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    e.occupation_mask = 0;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    e.character_key = 700;
    e.occupation_mask = 32; e.eligible = 0;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    e.eligible = 1; e.assignment_known = 0;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    e.assignment_known = 1; e.occupation_mask = 34;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    e.occupation_mask = 32;
    s.called_count = 1; CHECK(submit(BSX_COMPANION_JOIN) && !submitted); s.called_count = 0;
    s.count = 2; s.entries[1] = e; s.entries[1].mercenary_no--;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    ++s.entries[1].character_row;
    CHECK(submit(BSX_COMPANION_JOIN) && !submitted);
    s.count = 1;
    CHECK(!submit(BSX_COMPANION_JOIN) && submitted == 1);
    CHECK(submit(BSX_COMPANION_JOIN) && submitted == 1);
    e.accompanying = 1;
    session.observe(s, 1, 201);
    CHECK(session.status == BSX_COMPANION_PENDING);
    ++s.sequence;
    session.observe(s, 1, 202);
    CHECK(session.status == BSX_COMPANION_PENDING && !session.joined.number);
    e.active_actor_key = 88; e.accompany_type = 9;
    s.active_count = 1; s.active[0] = {hire, 88, 642, 9, 0};
    ++s.sequence;
    const auto test_pending = [&](auto edit, bool invalidate) {
        auto check = session;
        auto stale = s;
        edit(stale);
        check.observe(stale, 1, 202);
        CHECK(!check.joined.number);
        if (invalidate) CHECK(!check.ticket);
        else CHECK(check.status == BSX_COMPANION_PENDING);
    };
    test_pending([](Snapshot& a) { a.active_count = 0; }, false);
    test_pending([](Snapshot& a) { a.active[0].actor_key = 0; }, false);
    test_pending([](Snapshot& a) { a.active[0].accompany_type = 8; }, false);
    test_pending([](Snapshot& a) { a.active[0].fixed = 1; }, false);
    test_pending([](Snapshot& a) { a.entries[0].active_actor_key = 89; }, true);
    test_pending([](Snapshot& a) { a.entries[0].actor_key = a.entries[0].active_actor_key = a.active[0].actor_key = 89; }, true);
    test_pending([](Snapshot& a) { a.active[0].mercenary_no = static_cast<uint32_t>(a.active[0].mercenary_no); }, true);
    test_pending([](Snapshot& a) { a.active[1] = a.active[0]; a.active_count = 2; }, true);
    session.observe(s, 1, 202);
    CHECK(session.status == BSX_COMPANION_OBSERVED);
    auto other_owner = session;
    s.owner_key = 55; other_owner.observe(s, 1, 202); s.owner_key = 77;
    CHECK(!other_owner.ticket && !other_owner.joined.number);
    auto externally_released = session;
    e.accompanying = 0; e.active_actor_key = 0; s.active_count = 0;
    ++s.sequence;
    externally_released.observe(s, 1, 202);
    CHECK(!externally_released.joined.number);
    e.accompanying = 1; e.active_actor_key = 88; s.active_count = 1;
    CHECK(submit(BSX_COMPANION_RELEASE, 7));
    e.fixed = 1; CHECK(submit(BSX_COMPANION_FOLLOW)); e.fixed = 0;
    CHECK(!submit(BSX_COMPANION_RELEASE));
    ++s.sequence; s.count = 0; session.observe(s, 1, 203);
    CHECK(session.status == BSX_COMPANION_PENDING);
    s.count = 1; e.accompanying = 0; e.active_actor_key = 0; ++s.sequence; session.observe(s, 1, 204);
    CHECK(session.status == BSX_COMPANION_PENDING); // The active row still names this hire.
    s.active_count = 0; e.assignment = 12; ++s.sequence; session.observe(s, 1, 204);
    CHECK(session.status == BSX_COMPANION_RELEASED_UNCONFIRMED);
    e.assignment = 55;
    ++s.sequence; session.observe(s, 1, 205);
    CHECK(session.status == BSX_COMPANION_OBSERVED && !session.joined.number);
    CHECK(!submit(BSX_COMPANION_JOIN));
    session.observe(s, 1, 3200);
    CHECK(session.status == BSX_COMPANION_EXPIRED && !session.joined.number);
    session.observe(s, 2, 3201); CHECK(!session.ticket);

    {
        // BSX.Companions/1 stays frozen. The /2 status is a separate fixed record.
        static_assert(sizeof(bsx_companion_v1) == 40 && sizeof(bsx_companion_member_v1) == 16);
        static_assert(offsetof(bsx_companion_snapshot_v1, entries) == 32);
        static_assert(offsetof(bsx_companion_snapshot_v1, active) == 10272);
        static_assert(sizeof(bsx_companion_snapshot_v1) == 10784);
        static_assert(sizeof(bsx_companions_service_v1) == 2 * sizeof(uint32_t) + 4 * sizeof(void*));
        static_assert(sizeof(HireStatus) == 64 && offsetof(HireStatus, mercenary_no) == 16);
        static_assert(offsetof(HireStatus, owned) == 52 && offsetof(HireStatus, reserved) == 62);
        constexpr uint64_t luke = 770, silvan = 771;
        Snapshot roster{};
        roster.owner_key = 2685403137u;
        roster.sequence = 7;
        roster.count = 3;
        auto& first = roster.entries[0];
        auto& second = roster.entries[1];
        auto& third = roster.entries[2];
        first.mercenary_no = luke; first.character_row = 6926; first.occupation_mask = 34;
        second.mercenary_no = silvan; second.character_row = 6927; second.occupation_mask = 32; second.actor_key = 91;
        third.mercenary_no = hire; third.character_row = 642; third.occupation_mask = 34;
        first.membership_known = second.membership_known = third.membership_known = 1;
        const Entry* found = nullptr;
        CHECK(locate_hire(roster, 0, luke, found) == Located::Found && found == &first);
        CHECK(locate_hire(roster, 0, hire, found) == Located::Found && found == &third);
        CHECK(locate_hire(roster, 0, hire - 1, found) == Located::Absent && !found);
        CHECK(locate_hire(roster, 0, 0, found) == Located::Absent);
        CHECK(locate_hire(roster, 0, UINT64_MAX, found) == Located::Absent);
        // A recorded key selects nothing until a scoped lookup has verified it.
        CHECK(locate_hire(roster, 91, 0, found) == Located::Absent && !found);
        CHECK(locate_hire(roster, 91, silvan, found) == Located::Absent);
        second.actor_verified = 1;
        CHECK(locate_hire(roster, 91, 0, found) == Located::Found && found == &second);
        CHECK(locate_hire(roster, 91, silvan, found) == Located::Found && found == &second);
        CHECK(locate_hire(roster, 91, luke, found) == Located::Mismatch && !found);
        CHECK(locate_hire(roster, 92, silvan, found) == Located::Absent);
        first.active_actor_key = 91;
        CHECK(locate_hire(roster, 91, silvan, found) == Located::Ambiguous && !found);
        first.active_actor_key = 0; first.actor_key = 91;
        CHECK(locate_hire(roster, 91, 0, found) == Located::Ambiguous);
        first.actor_verified = 1;
        CHECK(locate_hire(roster, 91, 0, found) == Located::Ambiguous);
        first.actor_key = first.actor_verified = 0;
        third.mercenary_no = luke;
        CHECK(locate_hire(roster, 0, luke, found) == Located::Ambiguous && !found);
        CHECK(locate_hire(roster, 91, silvan, found) == Located::Found);
        third.mercenary_no = silvan;
        CHECK(locate_hire(roster, 91, silvan, found) == Located::Ambiguous);
        third.mercenary_no = hire;
        second.actor_key = roster.owner_key; // the owner is never its own hire
        CHECK(locate_hire(roster, roster.owner_key, 0, found) == Located::Absent);
        second.actor_key = 91;
        second.mercenary_no = UINT64_MAX;
        CHECK(locate_hire(roster, 91, 0, found) == Located::Absent && !found);
        second.mercenary_no = silvan;
        roster.count = BSX_COMPANIONS_MAX + 1;
        CHECK(locate_hire(roster, 0, luke, found) == Located::Absent);
        roster.count = 3;

        // An unavailable list is unknown, never empty. Mask 34 is not a registration.
        SupportHires list{};
        list.count = 1;
        list.numbers[0] = luke;
        CHECK(!support_verified(roster, list));
        list.known = true;
        CHECK(support_verified(roster, list));
        HireStatus st{};
        st.owned = st.support_registered = st.eligible = 1;
        describe_hire(roster, first, nullptr, 0, st);
        CHECK(st.struct_size == sizeof st && st.owned && st.owner_key == 2685403137u && st.sequence == 7);
        CHECK(st.mercenary_no == luke && st.character_row == 6926 && st.occupation_mask == 34);
        CHECK(!st.support_known && !st.support_registered && !st.eligible);
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.support_known && st.support_registered);
        describe_hire(roster, third, &list, 0, st);
        CHECK(st.mercenary_no == hire && st.occupation_mask == 34 && st.support_known && !st.support_registered);
        describe_hire(roster, second, &list, 0, st);
        CHECK(st.occupation_mask == 32 && st.support_known && !st.support_registered);
        list.count = 0;
        CHECK(support_verified(roster, list));
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.support_known && !st.support_registered && st.occupation_mask == 34);
        list.count = 2;
        list.numbers[1] = luke;
        CHECK(!support_verified(roster, list)); // repeated
        list.numbers[1] = 5;
        CHECK(!support_verified(roster, list)); // not owned
        list.numbers[1] = UINT64_MAX;
        CHECK(!support_verified(roster, list));
        list.numbers[1] = silvan;
        CHECK(support_verified(roster, list));
        list.numbers[2] = hire; list.numbers[3] = 5;
        list.count = 4;
        CHECK(!support_verified(roster, list)); // more registrations than owned hires
        list.count = BSX_COMPANIONS_ACTIVE_MAX + 1;
        CHECK(!support_verified(roster, list));
        list.count = 2;

        // Only the key this query verified counts. Key zero means unloaded.
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNLOADED && !st.actor_key && !st.verified_actor_key);
        describe_hire(roster, second, &list, 0, st);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && st.actor_key == 91 && !st.verified_actor_key);
        describe_hire(roster, second, &list, 92, st);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && !st.verified_actor_key);
        describe_hire(roster, second, &list, 91, st);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_VERIFIED && st.verified_actor_key == 91 && st.support_registered);
        second.actor_verified = 0;
        describe_hire(roster, second, &list, 91, st);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && !st.verified_actor_key);
        first.active_actor_key = 93;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && st.active_actor_key == 93);
        first.active_actor_key = 0;

        // Membership, order, pending keys and assignment are reported only when known.
        CHECK(st.membership == BSX_COMPANION_NOT_ACCOMPANYING && !st.called_count);
        first.membership_known = 0; first.accompanying = 1; first.accompany_type = 2; first.fixed = 1;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.membership == BSX_COMPANION_MEMBERSHIP_UNKNOWN && !st.accompany_type && !st.fixed);
        first.membership_known = 1;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.membership == BSX_COMPANION_ACCOMPANYING && st.accompany_type == 2 && st.fixed == 1);
        first.accompany_type = 0;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.membership == BSX_COMPANION_ACCOMPANYING && !st.accompany_type);
        first.accompanying = 0; first.accompany_type = 2;
        first.eligible = 1; first.assignment = 9;
        roster.called_count = 2;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.membership == BSX_COMPANION_NOT_ACCOMPANYING && !st.accompany_type && !st.fixed);
        CHECK(st.called_count == 2 && !st.assignment_known && !st.assignment && !st.eligible);
        first.assignment_known = 1;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.assignment_known && st.assignment == 9 && st.eligible == 1 && st.support_registered);
        first.eligible = 0;
        describe_hire(roster, first, &list, 0, st);
        CHECK(st.assignment_known && !st.eligible && st.owned && st.support_registered);
    }

    script(root, "legacy", "assert(game.companions == nil)", R"({"name":"Old","version":"1","lua_api":9})");
    script(root, "safe", R"lua(
        assert(game.companions and not game.companions.join and not game.companions.release)
        assert(not game.companions.get(1.5) and not game.companions.get("18446744073709551615"))
        assert(not game.companions.get("18446744073709551616"))
        assert(not game.companions.list())
        assert(game.companions.inspect and not game.companions.inspect(88, "1", 77))
        assert(not game.companions.inspect(88, 1, 77) and not game.companions.inspect(88, "1"))
        assert(not game.companions.inspect(88, "1", 0) and not game.companions.inspect(88, "1", 77, 2))
    )lua", R"({"name":"Safe","version":"1","lua_api":10})");
    script(root, "orders", R"lua(
        local c, step = game.companions, 0
        local n = "18446744073709551614"
        local lars, luke, seen = "9007199254740993", "770", {}
        -- The camp roster: 60 hires, nobody accompanying or called, only Luke registered.
        local function camp(l)
            assert(l.owner_key == 2685403137 and #l == 60 and #l.active == 0 and l.called_count == 0)
            assert(#l.support_hires == 1 and l.support_hires[1] == luke and l[1].mercenary_no == lars)
            for _, row in ipairs(l) do
                assert(row.support_known and row.support_registered == (row.mercenary_no == luke))
                assert(row.occupation_mask == ((row.mercenary_no == luke or row.mercenary_no == "772") and 34 or 32))
                assert(row.membership == "not_accompanying" and row.accompanying == false and row.fixed == nil)
                assert(row.actor_state == (row.actor_key == 0 and "unloaded" or "unverified") and not row.actor_verified)
                assert(row.assignment_known == false and row.assignment == nil and row.eligible == nil)
                assert(row.sequence == nil and row.called_count == nil)
            end
            local row = assert(c.get(luke))
            assert(row.owner_key == l.owner_key and row.sequence == 900 and row.called_count == 0)
            assert(row.operation_flag == false and row.operation_node_state == "recorded" and row.operation_node_row == 0)
            assert(l[30].operation_node_row == 0 and not l[30].assignment_known and not l[30].eligible)
            assert(l[31].operation_node_state == "unknown" and l[31].operation_node_row == nil)
            assert(row.actor_state == "unverified" and row.actor_key == 4242 and not row.actor_verified)
            assert(row.support_known and row.support_registered and row.eligible == nil)
            local live = assert(c.get(row.actor_key))
            assert(live.operation_node_state == "recorded" and live.operation_node_row == 0)
            assert(live.mercenary_no == luke and live.actor_state == "verified" and live.actor_verified)
            assert(live.support_registered and live.membership == "not_accompanying")
            local unloaded = assert(c.get(lars))
            assert(unloaded.operation_node_state == "unset" and unloaded.operation_node_row == nil)
            assert(unloaded.mercenary_no == lars and unloaded.character_key == 642)
            assert(unloaded.actor_state == "unloaded" and unloaded.support_registered == false)
            assert(c.is_accompanying(luke) == false and c.is_accompanying(4242) == false)
            local missing, why = c.get("12345")
            assert(missing == nil and why == "hire not found in controlled clan")
            assert(not c.get("9007199254740992") and not c.get(5030) and not c.is_accompanying(5030))
        end
        -- The same hire with an unread registration list and conflicting party rows.
        local function unknown(l)
            assert(#l == 60 and l.support_hires == nil)
            local row = assert(c.get(luke))
            assert(row.sequence == 901 and row.support_known == false and row.support_registered == nil)
            assert(row.membership == "unknown" and row.accompanying == nil)
            assert(row.accompany_type == nil and row.fixed == nil and row.occupation_mask == 34)
            assert(l[30].mercenary_no == luke and l[30].support_known == false and l[30].membership == "unknown")
            assert(l[31].membership == "not_accompanying" and l[31].support_registered == nil)
            local member, why = c.is_accompanying(luke)
            assert(member == nil and why == "companion membership unknown")
        end
        bsx.on("frame",function()
            local l = c.list()
            if not l then return end
            if step >= 4 then
                if l.owner_key == 77 or seen[l.sequence] then return end
                seen[l.sequence] = true
                if l.sequence == 900 then camp(l) else unknown(l) end
                bsx.log(l.sequence == 900 and "companion camp status checked" or "companion unknown status checked")
                return
            end
            assert(l.owner_key == 77 and #l == 1 and l[1].mercenary_no == n and #l.called_keys == 0)
            if step == 0 then
                assert(#l.support_hires == 0 and not l[1].accompanying)
            elseif step == 1 then
                assert(#l.support_hires == 0 and l[1].accompanying)
            else
                assert(l.support_hires == nil)
            end
            assert(c.get(88).actor_verified and c.get(n).character_row == 642)
            local row, live = c.get(n), c.get(88)
            assert(not live.ai and not live.formation)
            local pin = assert(c.inspect(88, n, 77))
            assert(pin.mercenary_no == n and pin.actor_verified and pin.sequence == row.sequence)
            assert(not c.inspect(88, "770", 77) and not c.inspect(88, n, 78))
            assert(not c.inspect(88, 770, 77) and not c.inspect(88.5, n, 77))
            if step == 0 then
                assert(pin.ai.activity == "dialogue" and pin.ai.previous_activity == "path_move")
                assert(pin.ai.state_key == 3475539656 and pin.ai.fallback == false)
                assert(pin.formation.occupied_mask == 4 and pin.formation.target_key == 77)
                assert(pin.formation.matches_owner and not pin.accompanying and pin.leader_key == nil)
            elseif step == 1 then
                assert(pin.ai == nil and pin.formation.occupied_mask == 0)
                assert(pin.formation.target_key == nil and pin.formation.matches_owner == nil)
            elseif step == 2 then
                local ai = assert(pin.ai)
                assert(ai.profile_key == 0xa17a7901 and ai.fallback == false)
                assert(ai.package_key == 0x7ab372d7 and ai.state_key == 0xcf2886c8)
                assert(ai.previous_package_key == 0xba7da7c7 and ai.previous_state_key == 0xcc8bf58c)
                assert(ai.activity == nil and ai.previous_activity == nil and pin.formation == nil)
            else
                assert(pin.ai == nil and pin.formation == nil)
            end
            assert(row.mercenary_no == n and row.sequence == step + 1 and row.called_count == 0)
            assert(row.actor_state == "unverified" and not row.actor_verified and live.actor_state == "verified")
            assert(row.membership == (step == 0 and "not_accompanying" or "accompanying"))
            assert(row.assignment_known and row.assignment == 55 and row.eligible)
            if step < 2 then
                assert(row.support_known and row.support_registered == false)
            else
                assert(row.support_known == false and row.support_registered == nil)
            end
            assert(l[1].support_known == row.support_known and l[1].support_registered == row.support_registered)
            assert(l[1].membership == row.membership and l[1].sequence == nil)
            local ev = assert(c.trace()).add
            assert(ev.server and ev[1].character_row == 642 and ev[1].raw_type == 7)
            assert(not c.trace(1) and not c.trace(true, true) and c.trace(true))
            assert(not c.get(642) and not c.join(n))
            assert(c.is_accompanying(n) == (step ~= 0))
            local t = assert(({c.join,c.standby,c.follow,c.release})[step+1](step==3 and n or 88))
            assert(c.result(t) == "observed" and not c.result(t+1))
            step = step+1
            if step==4 then bsx.log("companion cycle complete") end
        end)
    )lua", R"({"name":"Orders","version":"1","lua_api":10,"uses":["snapshots","server_commands"],"changes":true})");
    SnapshotFixture fixture;
    Fake fake;
    fake.settings["HotReload"] = 0;
    fake.settings["SnapshotProvider"] = 1;
    fake.settings["ServerCommands"] = 1;
    fake.settings["CompanionTrace"] = 1;
    fake.settings["Changes/orders"] = 1;
    fake.strings["Changes.SHA256/orders"] = changes_fingerprint(Directory(root / "orders").changes_snapshot());
    auto req = fixture.requirements();
    req.require_ids = [](void*, const std::vector<std::string>&) { return std::string{}; };
    req.install_snapshot = [](void*, std::string&) { return true; };
    req.snapshot_world = [](void*, uint32_t, WorldSnapshot&, std::string&) { return true; };
    static uint32_t exact;
    exact = 4014;
    req.exact_build = [](void*) -> uint32_t { return exact; };
    req.install_server_queue = [](void*, std::string&) { return true; };
    static uint32_t step;
    step = 0;
    // The observed camp roster: 60 hires, nobody accompanying or called. Luke
    // (770) is the only registration and has mask 34. Hire 772 has the same
    // mask without a registration. Lars is unloaded and numbered beyond 2^53.
    struct Camp {
        uint32_t owner = 2685403137u, luke_actor = 0, sequence = 900, called = 0;
        uint8_t support = 1;    // 0 unread, 1 Luke, 2 adds an unowned number, 3 repeats Luke, 4 empty
        uint8_t membership = 1; // Luke: 0 unknown, 1 not accompanying, 2 accompanying
        bool twice = false, busy = false, assigned = false;
    };
    static bool evidence;
    static Camp camp;
    evidence = false;
    camp = Camp{};
    static const auto camp_read = [](uint32_t key, Snapshot& snap, RosterDetails* details, std::string& err) {
        constexpr uint64_t luke = 770;
        if (camp.busy) { err = "clan read lock busy"; return false; }
        if (key && key != camp.luke_actor) { err = "selected actor unavailable in this snapshot"; return false; }
        snap.owner_key = camp.owner;
        snap.sequence = camp.sequence;
        snap.called_count = camp.called;
        snap.count = 60;
        for (uint32_t i = 0; i < snap.count; ++i) {
            auto& other = snap.entries[i];
            other.mercenary_no = 741 + i;
            other.character_row = static_cast<uint16_t>(6900 + i);
            other.actor_key = 5000 + i;
            other.occupation_mask = 32;
            other.membership_known = 1;
        }
        auto& lars = snap.entries[0];
        lars.mercenary_no = UINT64_C(9007199254740993);
        lars.character_key = 642;
        lars.actor_key = 0;
        auto& m = snap.entries[29];
        m.character_key = 661;
        m.occupation_mask = 34;
        m.actor_key = camp.luke_actor;
        m.actor_verified = key != 0;
        m.membership_known = camp.membership != 0;
        m.accompanying = camp.membership == 2;
        m.active_actor_key = m.accompanying ? camp.luke_actor : 0;
        m.accompany_type = 2; m.fixed = 1; // raw values, reported only while accompanying
        m.assignment = 9; m.eligible = 1;  // likewise only with a known assignment
        m.assignment_known = camp.assigned;
        if (m.accompanying) {
            snap.active_count = 1;
            snap.active[0] = {luke, camp.luke_actor, m.character_row, 2, 1};
        }
        snap.entries[31].occupation_mask = 34;
        if (camp.twice) snap.entries[30].mercenary_no = luke;
        if (details) {
            details->operations.count = snap.count;
            details->operations.rows[0] = {UINT16_MAX, true};
            details->operations.rows[29] = {0, true};
            details->called.known = true;
            auto& support = details->support;
            support.known = camp.support != 0;
            support.count = camp.support == 4 ? 0u : camp.support > 1 ? 2u : 1u;
            support.numbers[0] = luke;
            support.numbers[1] = camp.support == 3 ? luke : 12345;
        }
        return true;
    };
    req.companion_orders = {8,9};
    static Capture diagnostics;
    diagnostics = {};
    static uint64_t now;
    now = 100;
    req.companion_boundary = [](void*, CaptureKind kind) noexcept { diagnostics.boundary(kind, now); };
    req.drain_companion_trace = [](void*, CaptureBatch& batch) noexcept {
        batch.count = 0;
        while (batch.count < 4 && diagnostics.pop(batch.records[batch.count])) ++batch.count;
        return batch.count != 0;
    };
    req.companion_trace = [](void*, bool detailed, Trace& trace, std::string&) {
        diagnostics.poll(now, detailed, trace);
        trace.add.sequence = trace.add.count = 1;
        trace.add.rows[0] = 642; trace.add.types[0] = 7; trace.add.server = true;
        return true;
    };
    static int blocker;
    blocker = 0;
    req.read_companions = [](void*, uint32_t key, Snapshot& snap, RosterDetails* details, std::string& err) {
        if (evidence) return camp_read(key, snap, details, err);
        if (key && key != 88) { err = "wrong actor"; return false; }
        if (details) {
            details->called.known = true;
            details->support.known = step < 2 && blocker != 2;
            if (details->inspect && (step == 0 || step == 4)) {
                details->ai = {2709163838u, 2058580695u, 3475539656u, 3128797127u, 3431724428u,
                               BSX_COMPANION_ACTIVITY_DIALOGUE, BSX_COMPANION_ACTIVITY_PATH_MOVE};
                details->formation = {77, 1, 4};
            } else if (details->inspect && step == 1) details->formation.known = 1;
            else if (details->inspect && step == 2)
                details->ai = {0xa17a7901u, 0x7ab372d7u, 0xcf2886c8u, 0xba7da7c7u, 0xcc8bf58cu};
            details->operations.count = 1;
            details->operations.rows[0] = {static_cast<uint16_t>(blocker == 3 ? 0 : UINT16_MAX), blocker != 4};
            if (blocker == 1) {
                details->support.count = 1;
                details->support.numbers[0] = UINT64_MAX - 1;
            }
        }
        snap.count = 1;
        snap.sequence = step+1;
        snap.owner_key = 77;
        auto& m = snap.entries[0];
        m.character_row = 642; m.character_key = 700; m.actor_key = 88; m.actor_verified = key == 88;
        m.mercenary_no = UINT64_MAX - 1;
        m.membership_known = m.assignment_known = m.eligible = 1;
        m.assignment = 55;
        m.accompanying = step > 0 && step < 4;
        m.accompany_type = step == 2 ? 8 : 9;
        if (m.accompanying) {
            m.active_actor_key = m.actor_key;
            snap.active_count = 1;
            snap.active[0] = {m.mercenary_no, m.actor_key, m.character_row, m.accompany_type, 0};
        }
        return true;
    };
    req.request_companion = [](void*, const Request& r, std::string&) {
        CHECK(r.command == step+1 && r.number == UINT64_MAX - 1 && r.assignment == 55);
        ++step; return true;
    };
    Host host(fake.api, root, req, configured_limits(fake.api));
    CHECK(host.start());
    fake.send(BSX_EVENT_PLUGINS_LOADED);
    fake.frame(1);
    auto* api = host.companions_service();
    CHECK(api && api->api_version == 1);
    char err[160]{};
    CHECK(api->snapshot(api->context,0,&s,err,sizeof err) == BSX_E_ARGS);
    s.struct_size = sizeof s;
    CHECK(api->snapshot(api->context,0,&s,err,sizeof err) == BSX_E_UNAVAILABLE && !s.count);
    auto* api3 = host.companions_v3_service();
    bsx_companion_inspection_v3 sample{};
    CHECK(api3 && api3->api_version == 3 && api3->struct_size == sizeof(*api3));
    CHECK(api3->inspect(api3->context,77,88,hire,&sample,err,sizeof err) == BSX_E_ARGS);
    sample.struct_size = sizeof sample + 8;
    const auto inspect = [&](uint32_t owner, uint32_t key, uint64_t no) {
        return api3->inspect(api3->context,owner,key,no,&sample,err,sizeof err);
    };
    CHECK(inspect(77,88,hire) == BSX_E_UNAVAILABLE && !sample.status.owned && err[0]);
    auto* api2 = host.companions_v2_service();
    CHECK(api2 && api2->api_version == 2 && api2->struct_size == sizeof(*api2) && api2->context == api->context);
    HireStatus early{};
    CHECK(api2->status(api2->context,0,0,hire,&early,err,sizeof err) == BSX_E_ARGS);
    early.struct_size = sizeof early;
    early.owned = early.support_registered = 1;
    CHECK(api2->status(api2->context,0,0,hire,&early,err,sizeof err) == BSX_E_UNAVAILABLE && err[0]);
    CHECK(!early.owned && !early.support_registered && early.struct_size == sizeof early);
    bsx_world_ready_event wr{sizeof wr, 1, fixture.actor, 1, 0};
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    for (unsigned i = 2; i < 6; ++i) fake.frame(i);
    if (!fake.logged("companion cycle complete")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    on(host, 3);
    CHECK(fake.logged("companion cycle complete") && step == 4);
    CHECK(inspect(77,88,hire) == BSX_OK && !err[0] && sample.struct_size == sizeof sample + 8);
    CHECK(sample.status.verified_actor_key == 88 && sample.status.mercenary_no == hire && sample.status.sequence == 5);
    CHECK(sample.ai.activity == BSX_COMPANION_ACTIVITY_DIALOGUE && sample.formation.target_key == 77);
    CHECK(sample.operation_known && sample.operation_node == UINT16_MAX);
    CHECK(inspect(77,88,hire - 1) == BSX_E_UNAVAILABLE && !sample.status.owned && !sample.ai.profile_key);
    CHECK(!sample.formation.known && !sample.operation_known && sample.struct_size == sizeof sample + 8);
    CHECK(inspect(78,88,hire) == BSX_E_UNAVAILABLE && inspect(77,89,hire) == BSX_E_UNAVAILABLE);
    CHECK(inspect(0,88,hire) == BSX_E_ARGS && inspect(77,0,hire) == BSX_E_ARGS);
    CHECK(inspect(77,88,UINT64_MAX) == BSX_E_ARGS && inspect(77,88,0) == BSX_E_ARGS);
    bsx_result wrong_thread = BSX_OK;
    std::thread inspection_worker([&] { wrong_thread = inspect(77,88,hire); });
    inspection_worker.join();
    CHECK(wrong_thread == BSX_E_UNAVAILABLE && !sample.status.owned && !sample.formation.known);
    CHECK(api->snapshot(api->context,88,&s,err,sizeof err) == BSX_OK && s.entries[0].actor_verified);
    {
        // BSX.Companions/2 reads one snapshot per query. Owned, accompanying,
        // actor and registration are separate facts about one full hire number.
        constexpr uint64_t luke = 770, lars = UINT64_C(9007199254740993);
        HireStatus st{};
        const auto query = [&](uint32_t owner, uint32_t key, uint64_t number) {
            st = {};
            st.struct_size = sizeof st;
            return api2->status(api2->context, owner, key, number, &st, err, sizeof err);
        };
        evidence = true;
        bsx_result off_thread = BSX_OK;
        std::thread worker([&] { off_thread = query(0, 0, luke); });
        worker.join();
        CHECK(off_thread == BSX_E_UNAVAILABLE && !st.owned && !st.support_known && err[0]);
        CHECK(query(0, 0, luke) == BSX_OK && st.struct_size == sizeof st && st.owned && !err[0]);
        CHECK(st.owner_key == 2685403137u && st.sequence == 900 && st.mercenary_no == luke);
        CHECK(st.character_key == 661 && st.character_row == 6929 && st.occupation_mask == 34);
        CHECK(st.membership == BSX_COMPANION_NOT_ACCOMPANYING && !st.accompany_type && !st.fixed);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNLOADED && !st.actor_key && !st.verified_actor_key);
        CHECK(st.support_known && st.support_registered && !st.called_count);
        CHECK(!st.assignment_known && !st.assignment && !st.eligible);
        // The same mask without a registration, and the mask the other hires had.
        CHECK(query(0, 0, 772) == BSX_OK && st.occupation_mask == 34 && st.support_known && !st.support_registered);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && st.actor_key == 5031 && !st.verified_actor_key);
        CHECK(query(0, 0, 771) == BSX_OK && st.occupation_mask == 32 && st.support_known && !st.support_registered);
        CHECK(query(0, 0, lars) == BSX_OK && st.mercenary_no == lars && st.character_key == 642);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNLOADED && st.support_known && !st.support_registered);
        // A valid roster without the record is distinct from an unavailable one.
        CHECK(query(0, 0, hire) == BSX_E_NOT_FOUND && !st.owned && !st.support_known && err[0]);
        CHECK(st.owner_key == 2685403137u && st.sequence == 900 && st.mercenary_no == hire);
        CHECK(st.struct_size == sizeof st && query(0, 0, lars - 1) == BSX_E_NOT_FOUND);
        // An unread, padded or repeated list leaves registration unknown, never empty.
        for (int mode : {0, 2, 3}) {
            camp.support = static_cast<uint8_t>(mode);
            CHECK(query(0, 0, luke) == BSX_OK && st.owned && !st.support_known && !st.support_registered);
            CHECK(st.occupation_mask == 34 && st.membership == BSX_COMPANION_NOT_ACCOMPANYING);
        }
        camp.support = 4;
        CHECK(query(0, 0, luke) == BSX_OK && st.support_known && !st.support_registered && st.occupation_mask == 34);
        camp.support = 1;
        // Reappearance: a recorded key is a candidate until a scoped query matches it.
        camp.luke_actor = 4242;
        camp.sequence = 901;
        CHECK(query(0, 0, luke) == BSX_OK && st.sequence == 901 && st.actor_key == 4242);
        CHECK(st.actor_state == BSX_COMPANION_ACTOR_UNVERIFIED && !st.verified_actor_key);
        const auto owner = st.owner_key;
        CHECK(query(owner, 4242, luke) == BSX_OK && st.actor_state == BSX_COMPANION_ACTOR_VERIFIED);
        CHECK(st.verified_actor_key == 4242 && st.actor_key == 4242 && st.support_registered);
        CHECK(st.membership == BSX_COMPANION_NOT_ACCOMPANYING && !st.eligible);
        CHECK(query(0, 4242, 0) == BSX_OK && st.mercenary_no == luke && st.verified_actor_key == 4242);
        CHECK(query(0, 4242, 771) == BSX_E_UNAVAILABLE && !st.owned && !st.owner_key && !st.mercenary_no && err[0]);
        CHECK(query(0, 5030, luke) == BSX_E_UNAVAILABLE && !st.owned);
        camp.luke_actor = 4343;
        CHECK(query(owner, 4242, luke) == BSX_E_UNAVAILABLE && !st.owned && !st.verified_actor_key);
        CHECK(query(owner, 0, luke) == BSX_OK && st.actor_key == 4343 && !st.verified_actor_key);
        CHECK(query(owner, 4343, luke) == BSX_OK && st.verified_actor_key == 4343);
        camp.luke_actor = 0;
        CHECK(query(owner, 4343, luke) == BSX_E_UNAVAILABLE && !st.owned);
        CHECK(query(owner, 0, luke) == BSX_OK && st.actor_state == BSX_COMPANION_ACTOR_UNLOADED && st.support_registered);
        camp.luke_actor = 4343;
        // A status kept across a character switch names another owner.
        CHECK(query(77, 0, luke) == BSX_E_UNAVAILABLE && !st.owned && !st.owner_key && err[0]);
        CHECK(query(owner + 1, 4343, 0) == BSX_E_UNAVAILABLE && !st.owned);
        camp.twice = true;
        CHECK(query(0, 0, luke) == BSX_E_UNAVAILABLE && !st.owned && !st.owner_key);
        CHECK(query(0, 4343, luke) == BSX_E_UNAVAILABLE && query(0, 4343, 0) == BSX_E_UNAVAILABLE);
        camp.twice = false;
        camp.membership = 0;
        CHECK(query(0, 0, luke) == BSX_OK && st.membership == BSX_COMPANION_MEMBERSHIP_UNKNOWN);
        CHECK(!st.accompany_type && !st.fixed && !st.active_actor_key && st.support_registered);
        camp.membership = 2;
        CHECK(query(0, 0, luke) == BSX_OK && st.membership == BSX_COMPANION_ACCOMPANYING);
        CHECK(st.accompany_type == 2 && st.fixed == 1 && st.active_actor_key == 4343 && st.support_registered);
        CHECK(!st.assignment_known && !st.eligible && !st.verified_actor_key);
        camp.membership = 1;
        camp.assigned = true;
        camp.called = 2;
        CHECK(query(0, 0, luke) == BSX_OK && st.assignment_known && st.assignment == 9 && st.eligible == 1);
        CHECK(st.called_count == 2 && st.membership == BSX_COMPANION_NOT_ACCOMPANYING);
        camp.assigned = false;
        camp.called = 0;
        // A refused reader, another build or a bad selector establishes nothing.
        camp.busy = true;
        CHECK(query(0, 0, luke) == BSX_E_UNAVAILABLE && std::string(err) == "clan read lock busy");
        CHECK(!st.owned && !st.owner_key && !st.sequence && st.struct_size == sizeof st);
        camp.busy = false;
        exact = 0;
        CHECK(query(0, 0, luke) == BSX_E_UNAVAILABLE && !st.owned && err[0]);
        exact = 4014;
        CHECK(query(0, 0, 0) == BSX_E_ARGS && !st.owned && query(0, 0, UINT64_MAX) == BSX_E_ARGS);
        CHECK(query(0, 4343, UINT64_MAX) == BSX_E_ARGS && !st.owned && !st.mercenary_no);
        st.struct_size = sizeof st - 1;
        CHECK(api2->status(api2->context, 0, 0, luke, &st, err, sizeof err) == BSX_E_ARGS && !st.owned);
        CHECK(api2->status(api2->context, 0, 0, luke, nullptr, err, sizeof err) == BSX_E_ARGS);
        st.struct_size = sizeof st;
        CHECK(api2->status(nullptr, 0, 0, luke, &st, err, sizeof err) == BSX_E_ARGS && !st.owned);
        CHECK(api2->status(api2->context, 0, 0, hire, &st, nullptr, 0) == BSX_E_NOT_FOUND && st.mercenary_no == hire);
        struct Wide { HireStatus st; uint64_t tail; } wide{};
        wide.st.struct_size = sizeof wide;
        wide.tail = 7;
        CHECK(api2->status(api2->context, 0, 4343, luke, &wide.st, err, sizeof err) == BSX_OK);
        CHECK(wide.st.struct_size == sizeof wide && wide.st.verified_actor_key == 4343 && wide.tail == 7);
        // BSX.Companions/1 still returns its whole snapshot for the same roster.
        s.struct_size = sizeof s;
        CHECK(api->snapshot(api->context,0,&s,err,sizeof err) == BSX_OK && s.count == 60 && s.owner_key == owner);
        CHECK(s.entries[29].mercenary_no == luke && s.entries[29].occupation_mask == 34 && !s.entries[29].actor_verified);
        CHECK(api->snapshot(api->context,4343,&s,err,sizeof err) == BSX_OK && s.entries[29].actor_verified);
        // Lua get and list rows carry the same status.
        camp = Camp{};
        camp.luke_actor = 4242;
        fake.frame(6);
        camp.sequence = 901;
        camp.support = camp.membership = 0;
        fake.frame(7);
        evidence = false;
        if (!fake.logged("companion unknown status checked")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
        CHECK(fake.logged("companion camp status checked") && fake.logged("companion unknown status checked"));
    }
    uint32_t ticket = 0, status = 0;
    step = 0;
    CHECK(api->request(api->context,1,BSX_COMPANION_JOIN,88,hire-1,&ticket,err,sizeof err) == BSX_E_UNAVAILABLE);
    for (blocker = 1; blocker <= 4; ++blocker) {
        CHECK(api->request(api->context,1,BSX_COMPANION_JOIN,88,hire,&ticket,err,sizeof err) == BSX_E_UNAVAILABLE);
        CHECK(step == 0 && !ticket && std::strstr(err, blocker <= 2 ? "combat support" : "operation node"));
    }
    blocker = 0;
    CHECK(api->request(api->context,1,BSX_COMPANION_JOIN,88,hire,&ticket,err,sizeof err) == BSX_OK);
    CHECK(api->result(api->context,2,ticket,&status,err,sizeof err) == BSX_E_UNAVAILABLE);
    CHECK(api->result(api->context,1,ticket,&status,err,sizeof err) == BSX_OK && status == BSX_COMPANION_OBSERVED);
    bsx_load_request_event loading{sizeof loading, nullptr, 8, 6};
    fake.send(BSX_EVENT_LOAD_REQUEST, &loading);
    CHECK(diagnostics.loading && diagnostics.log_until > 3000);
    now = 2600;
    incoming.tick = now; incoming.call.server = true; diagnostics.observe(incoming);
    incoming.call.server = false; diagnostics.observe(incoming);
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(8);
    CHECK(fake.logged("LOAD_REQUEST") && fake.logged("add server during_load") &&
          fake.logged("add client during_load") && fake.logged("WORLD_READY") && !diagnostics.size);
    CHECK(api->result(api->context,1,ticket,&status,err,sizeof err) == BSX_E_UNAVAILABLE);
    fake.send(BSX_EVENT_TITLE_SCREEN);
    CHECK(!diagnostics.until());
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    CHECK(api->result(api->context,1,ticket,&status,err,sizeof err) == BSX_E_UNAVAILABLE);
}
