// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
void action_reader_tests() {
    using namespace action_reader;
    // Synthetic memory with a nonzero span offset and distinct second layer.
    Bytes memory(2048);
    auto put = [&](size_t at, auto value) {
        CHECK(at + sizeof value <= memory.size());
        std::memcpy(&memory[at], &value, sizeof value);
    };
    auto read = [&](std::uintptr_t at, auto& value) {
        if (at >= memory.size() || memory.size() - at < sizeof value) return false;
        std::memcpy(&value, &memory[at], sizeof value);
        return true;
    };
    put(64+0x90, uintptr_t{320});
    put(320+0x18, uintptr_t{448});
    put(320+0x24, 0.6f);
    put(448+0x28, uintptr_t{640});
    put(448+0x38, uintptr_t{960});
    put(640+4, 1.0f);
    put(640+0x70, uint16_t{40});
    put(640+0x72, uint8_t{2});
    put(1000, Span{0.1f, 0.3f, 0x13, {}});
    put(1012, Span{0.5f, 0.7f, 0x0a, {}});
    ActionSample out{};
    CHECK(!sample(64, 0, out, read) && !sample(64, 2, out, read));
    CHECK(sample(64, 1, out, read) && out.attack && out.recovery && out.elapsed == 0.6f);
    CHECK(out.count == 2 && out.windows[0].tag == 0x13 && out.windows[1].start == 0.5f);
    int time_reads = 0;
    CHECK(!sample(64, 1, out, [&](uintptr_t at, auto& value) {
        if (at == 320+0x24 && ++time_reads == 2) put(at, 0.8f);
        return read(at, value);
    }));
    put(320+0x24, 0.4f);
    CHECK(sample(64, 1, out, read) && out.attack && !out.recovery);
    put(640+0x72, uint8_t{65});
    CHECK(!sample(64, 1, out, read));
    put(640+0x72, uint8_t{2});
    put(1012, Span{0.7f, 0.5f, 0x0a, {}});
    CHECK(!sample(64, 1, out, read));
    put(640+0x72, uint8_t{0});
    CHECK(sample(64, 1, out, read) && !out.attack && !out.recovery);
    put(320+0x24, std::numeric_limits<float>::quiet_NaN());
    CHECK(!sample(64, 1, out, read));
    CHECK(!verify(64, 32, 24, [](uintptr_t, size_t) { return Bytes{}; }));
    CHECK(direct_call(64, Bytes{0xe8, 0xfb, 0xff, 0xff, 0xff}, 0) == 64);
    CHECK(!direct_call(64, Bytes{0xe8, 0xfb}, 0));
}

void aggro_reader_tests() {
    using namespace aggro_reader;
    alignas(8) unsigned char comp[0x200]{};
    unsigned char list[3 * 0x14]{};
    const auto put_at = [](unsigned char* at, auto v) { std::memcpy(at, &v, sizeof v); };
    const auto base = reinterpret_cast<std::uintptr_t>(comp);
    const auto entries = reinterpret_cast<std::uintptr_t>(list);
    const auto after = [&](std::uintptr_t current, Keys who) {
        return is_after(base, current, who, [](std::uintptr_t addr, auto& out) noexcept {
            std::memcpy(&out, reinterpret_cast<const void*>(addr), sizeof out);
            return true;
        });
    };
    const Keys player{{77, 78}};
    // Empty lists, as for an actor that the server simulates: only the current target answers. Key 0 is nobody.
    CHECK(!after(0x178, player) && !after(0x178, {}));
    put_at(comp + 0x178, uint32_t{77});
    CHECK(after(0x178, player) && after(0x178, {{77, 0}}) && !after(0x178, {{88, 0}}) && !after(0, player));
    put_at(comp + 0x178, uint32_t{78}); // the character in focus, not the one in ControlledActor
    CHECK(after(0x178, player) && !after(0x178, {{77, 0}}));
    put_at(comp + 0x178, uint32_t{88}); // busy with someone else
    CHECK(!after(0x178, player));
    // An actor that this machine simulates has lists, also while it targets someone else.
    for (const std::size_t at : {std::size_t{0x120}, std::size_t{0x130}}) {
        put_at(comp + at, entries);
        put_at(comp + at + 8, uint32_t{3});
        put_at(list + 2 * 0x14, uint32_t{77});
        CHECK(after(0x178, player) && after(0, player) && !after(0, {{90, 0}}));
        put_at(comp + at + 8, uint32_t{2}); // the entry is past the end
        CHECK(!after(0x178, player));
        put_at(comp + at, std::uintptr_t{0});
    }
    put_at(comp + 0x108, entries);
    put_at(comp + 0x110, uint32_t{2});
    put_at(list + 0x0C + 8, uint32_t{78});
    CHECK(!after(0x178, player)); // counts only while +0x118 is -1
    put_at(comp + 0x118, int64_t{-1});
    CHECK(after(0x178, player));
}

void script_light_tests() {
    using namespace script_lights;
    const auto near_to = [](float a, float b) { return std::abs(a - b) < 0.001f; };
    Pool pool;
    Spec spec{};
    spec.intensity = 10.0f;
    spec.duration = 2.0f;
    spec.fade_in = 0.5f;
    spec.fade_out = 1.0f;
    uint64_t a = 0, b = 0;
    CHECK(!pool.shown(100.0).any && pool.add(1, spec, 100.0, a) == Pool::Add::Ok && a);
    CHECK(pool.shown(100.0).any && pool.shown(100.0).count == 0); // on, but still black
    CHECK(near_to(pool.shown(100.25).lights[0].intensity, 5.0f) && near_to(pool.shown(100.75).lights[0].intensity, 10.0f));
    CHECK(near_to(pool.shown(101.5).lights[0].intensity, 5.0f));
    // Only its own script can touch a light.
    Change change{};
    change.has_r = change.has_pos = true;
    change.r = 7;
    change.pos[1] = 3.0f;
    CHECK(!pool.change(2, a, change, 101.0) && !pool.stop(2, a, 0, 101.0) && !pool.alive(2, a, 101.0));
    CHECK(pool.change(1, a, change, 101.0) && pool.alive(1, a, 101.0));
    const auto shown = pool.shown(101.0);
    CHECK(shown.lights[0].r == 7 && shown.lights[0].g == 255 && shown.lights[0].pos[1] == 3.0f);
    CHECK(!pool.shown(102.0).any && !pool.alive(1, a, 101.0)); // ended lights are dropped for good
    // stop() fades from the present strength and never makes a light last longer.
    CHECK(pool.add(1, spec, 200.0, a) == Pool::Add::Ok && pool.stop(1, a, 1.0f, 200.25));
    CHECK(near_to(pool.shown(200.25).lights[0].intensity, 5.0f) && near_to(pool.shown(200.75).lights[0].intensity, 2.5f));
    CHECK(pool.stop(1, a, 30.0f, 200.75) && !pool.shown(201.25).any);
    CHECK(pool.add(1, spec, 300.0, a) == Pool::Add::Ok && pool.stop(1, a, 0.0f, 300.1) && !pool.shown(300.1).any);
    // Limits: 8 for one script, 24 in all; an ended light makes room.
    for (unsigned i = 0; i < max_per_script; ++i) CHECK(pool.add(1, spec, 400.0, a) == Pool::Add::Ok);
    CHECK(pool.add(1, spec, 400.0, b) == Pool::Add::ScriptFull && pool.add(2, spec, 400.0, b) == Pool::Add::Ok);
    for (unsigned i = 1; i < max_per_script; ++i) CHECK(pool.add(2, spec, 400.0, b) == Pool::Add::Ok);
    for (unsigned i = 0; i < max_per_script; ++i) CHECK(pool.add(3, spec, 400.0, b) == Pool::Add::Ok);
    CHECK(pool.add(4, spec, 400.0, b) == Pool::Add::Full && pool.shown(401.0).count == max_total);
    CHECK(pool.stop_owner(1, 0.0f, 401.0) == max_per_script && pool.shown(401.0).count == max_total - max_per_script);
    CHECK(pool.add(1, spec, 402.5, b) == Pool::Add::Ok && pool.shown(403.0).count == 1);
    pool.clear();
    CHECK(!pool.shown(403.0).any && pool.stop_owner(1, 0.0f, 403.0) == 0);
}

// game.object inside the real sandbox: guarded reads, widths and signs, needs_ids and both tiers.
void game_object_tests(const fs::path& root) {
    static struct Memory {
        alignas(8) unsigned char world[64]{}, manager[64]{}, actor[64]{}, entry[64]{}, view[64]{};
        void* world_slot = world; void* view_slot = view;
    } m;
    const auto put = [](unsigned char* at, auto v) { std::memcpy(at, &v, sizeof v); };
    put(m.world + 8, static_cast<void*>(m.manager));
    put(m.manager + 16, static_cast<void*>(m.actor));
    put(m.actor + 4, uint32_t{0xFFFFFFFF});
    put(m.actor + 8, UINT64_MAX);
    put(m.entry, int64_t{-2500});
    put(m.entry + 8, INT64_MAX);
    put(m.entry + 16, int8_t{-1});
    put(m.view, std::array<float, 3>{1.5f, -2.0f, 3.0f});
    Requirements req{nullptr, [](void*, const auto&) { return std::string{}; },
        [](void*, std::string_view name) -> Address {
            if (name == "WorldSystem::sInstance") return {reinterpret_cast<std::uintptr_t>(&m.world_slot), "verified"};
            if (name == "ViewRenderer::sInstance") return {reinterpret_cast<std::uintptr_t>(&m.view_slot), "verified"};
            return {0, "unresolved"};
        }};
    req.value = [](void*, std::string_view name) -> Value {
        for (const auto& [id, v] : std::initializer_list<std::pair<std::string_view, uint64_t>>{
                 {"WorldSystem::ActorManager", 8}, {"ClientActorManager::ControlledActor", 16}, {"Actor::Key", 4},
                 {"Actor::ControlToken", 8}, {"Actor::Components", 1 << 20}, {"StatEntry::Current", 0}, {"StatEntry::RegenRate", 8},
                 {"StatEntry::RegenHoldCount", 16}, {"ViewRenderer::CameraPosition", 0}})
            if (id == name) return {true, v, "verified"};
        return {false, 0, "unresolved"};
    };
    std::ostringstream entry; entry << reinterpret_cast<std::uintptr_t>(m.entry);
    const std::string code = R"lua(
        local actor = assert(assert(game.object("WorldSystem")):read("actor_manager.controlled_actor"))
        assert(actor:read("key") == 4294967295 and actor:read("control_token") == "18446744073709551615")
        local stat = assert(game.object("StatEntry", )lua" + entry.str() + R"lua())
        assert(stat:read("current") == -2500 and stat:read("regen_hold_count") == -1)
        local big, why = stat:read("regen_rate")
        assert(big == nil and why:find("exact numeric range", 1, true))
        local p = assert(game.object("ViewRenderer")):read("camera_position")
        assert(p.x == 1.5 and p.y == -2 and p.z == 3)
        local none, reason = game.object("Actor", 16):read("key")
        assert(none == nil and reason == "key: unreadable address")
        none, reason = actor:read("components.status")
        assert(none == nil and reason == "not listed in script.json needs_ids: ActorComponents::Status, pa::ClientStatusActorComponent::vftable")
        assert(getmetatable(actor) == false)
        bsx.log("game objects ok")
    )lua";
    const std::string ids = R"("needs_ids":["WorldSystem::sInstance","WorldSystem::ActorManager","ClientActorManager::ControlledActor",
        "Actor::Key","Actor::ControlToken","Actor::Components","StatEntry::Current","StatEntry::RegenRate","StatEntry::RegenHoldCount",
        "ViewRenderer::sInstance","ViewRenderer::CameraPosition"])";
    const auto dir = root / "game_objects";
    script(dir, "safe", code, R"({"name":"Safe","version":"1","lua_api":10,)" + ids + "}");
    script(dir, "native", code + "assert(type(cdal.address('WorldSystem::sInstance')) == 'userdata') bsx.log('native objects ok')",
           R"({"name":"Native","version":"1","lua_api":10,"native":true,)" + ids + "}");
    script(dir, "old", "assert(game.object == nil) bsx.log('api 9 unchanged')", R"({"name":"Old","version":"1","lua_api":9})");
    Fake fake;
    approve_native(fake, dir, "native");
    Host host(fake.api, dir, req, configured_limits(fake.api));
    CHECK(host.start());
    fake.send(BSX_EVENT_PLUGINS_LOADED);
    fake.frame(1);
    if (!fake.logged("native objects ok")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    CHECK(fake.logged("game objects ok") && fake.logged("native objects ok") && fake.logged("api 9 unchanged"));
}

void api10_tests(const fs::path& root) {
    action_reader_tests();
    script_light_tests();
    aggro_reader_tests();
    game_object_tests(root);
    fs::remove_all(root / "game_objects");  // the scripts below use root itself
    {
        using namespace audio_banks;
        using Request = BankCache::Request;
        CHECK(sfx_name("sfx_test_2") && !sfx_name("sfx_") && !sfx_name("sfx_../foo"));
        CHECK(!sfx_name("sfx_Foo") && !sfx_name(std::string_view("sfx_a\0b", 7)));
        CHECK(!sfx_name("sfx_" + std::string(124, 'a')));
        CHECK(permitted("env_oneshot_thunder_2d_common", "env_oneshot_thunder_2d"));
        CHECK(!permitted("env_lightning_rate", "env_oneshot_thunder_2d"));
        CHECK(!permitted("env_oneshot_thunder_2d_common", "sfx_other"));
        CHECK(!permitted("sfx_other", "env_oneshot_thunder_2d"));
        BankCache cache;
        uint64_t epoch = 0;
        CHECK(cache.begin(1, 0, epoch) == Request::Load);
        CHECK(cache.begin(1, 100, epoch) == Request::Pending);
        CHECK(cache.complete(1, epoch, false));
        CHECK(cache.begin(1, 14999, epoch) == Request::Cooling);
        CHECK(cache.begin(1, 15000, epoch) == Request::Load);
        CHECK(cache.complete(1, epoch, true) && !cache.complete(1, epoch, false));
        CHECK(cache.begin(1, 32000, epoch) == Request::Owned);
        for (uint32_t i = 2; i <= 8; ++i) CHECK(cache.begin(i, 32000, epoch) == Request::Load);
        CHECK(cache.begin(9, 32000, epoch) == Request::Full);
        const auto old = cache.reset();
        CHECK(old[0].owned && !old[1].owned && old[1].pending);
        const auto prior = epoch;
        CHECK(cache.begin(2, 32001, epoch) == Request::Load);
        CHECK(!cache.complete(2, prior, true) && cache.complete(2, epoch, false));
        CHECK(!cache.reset()[0].owned);
    }
    {
        using namespace server_commands;
        // A genuine server pass owns its record. Reject nested, reused,
        // unrelated and incomplete frames without touching HP.
        DamagePass pass{900, 1000};
        std::array<uint8_t, 2048> bytes{};
        auto put = [&](size_t at, auto v) { std::memcpy(bytes.data()+at, &v, sizeof v); };
        auto read = [&](std::uintptr_t at, auto& v) {
            if (at > bytes.size() - sizeof v) return false;
            std::memcpy(&v, bytes.data()+at, sizeof v);
            return true;
        };
        constexpr uintptr_t sp=64, bp=sp+0x100, status=1200, record=bp-0x60;
        uintptr_t actor = 0;
        put(bp+0x68,pass.worker_return);
        put(status,pass.status_vt); put(record,uintptr_t{1350}); put(record+0x10,status);
        CHECK(!pass.match(sp,bp,status,actor,read));
        put(record+0x4c,uint8_t{1});
        CHECK(pass.match(sp,bp,status,actor,read) && actor==1350);
        CHECK(!pass.match(sp+8,bp,status,actor,read) && !pass.match(sp,bp,status+8,actor,read));
        put(record+0x18,uint64_t{1}); CHECK(!pass.match(sp,bp,status,actor,read));
        put(record+0x18,uint64_t{0}); put(bp+0x68,uintptr_t{901});
        CHECK(!pass.match(sp,bp,status,actor,read));
        RequestedPass request{1350, status, 123456};
        const auto probe = +[](uintptr_t who, uint32_t* out, uint64_t now, uint64_t elapsed) {
            *out = (who == 1200 && now == 123456 && elapsed == 0) ? 0u : 1u;
            return out;
        };
        CHECK(bsx_lua_damage_pass(status, &request.out, request.now, reinterpret_cast<uintptr_t>(probe)) ==
              &request.out && request.out == 0);
        put(bp+0x78,reinterpret_cast<uintptr_t>(&request.out));
        put(bp+0x80,request.now);
        CHECK(!pass.match(sp,bp,status,actor,read,&request));
        put(bp+0x68,reinterpret_cast<uintptr_t>(&bsx_lua_damage_resume));
        CHECK(!pass.match(sp,bp,status,actor,read));
        CHECK(pass.match(sp,bp,status,actor,read,&request));
        auto other = request;
        CHECK(!pass.match(sp,bp,status,actor,read,&other)); // different out slot
        put(bp+0x88,uint64_t{1}); CHECK(!pass.match(sp,bp,status,actor,read,&request));
        put(bp+0x88,uint64_t{0}); ++request.now;
        CHECK(!pass.match(sp,bp,status,actor,read,&request));
        --request.now; ++request.actor;
        CHECK(!pass.match(sp,bp,status,actor,read,&request));
        --request.actor; put(record+0x4c,uint8_t{0});
        CHECK(!pass.match(sp,bp,status,actor,read,&request));
        put(record+0x4c,uint8_t{1});
        put(bp+0x68,pass.worker_return);
        CHECK(!DamagePass{}.match(sp,bp,status,actor,read) && pass.match(sp,bp,status,actor,read));
        CHECK(damage_delta(-25000, 30000) == -25000);
        CHECK(damage_delta(-25000, 5000) == -5000);
        CHECK(damage_delta(-25000, 25000) == -25000);
        CHECK(damage_delta(-25000, 0) == 0 && damage_delta(25, 1000) == 0);
        CHECK(hp_loss_without_record(25, 1000) == 25 && hp_loss_without_record(25, 0) == 25);
        CHECK(hp_loss_without_record(-25000, 30000) == -25000);
        CHECK(hp_loss_without_record(-25000, 25000) == -24999);
        CHECK(hp_loss_without_record(INT64_MIN, INT64_MAX) == 1 - INT64_MAX);
        CHECK(hp_loss_without_record(-25000, 1) == 0 && hp_loss_without_record(-25000, 0) == 0);
        CHECK(hp_loss_without_record(-1, -5) == 0);
        DamageHistory history;
        Command cmd{};
        cmd.source_key = 77; cmd.target_key = 88; cmd.delta = -25000; cmd.queued_ms = 25;
        cmd.damage_ticket = history.next(); cmd.damage_owner = 2;
        CHECK(timely_damage(cmd, 1525) && !timely_damage(cmd, 1526));
        history.start(cmd);
        CHECK(history.pending(cmd));
        DamageResult receipt{};
        CHECK(history.read(2, 1, receipt) && receipt.target == 88 && receipt.state == DamageResult::State::Pending);
        CHECK(!history.read(1, 1, receipt));
        Command claimed{};
        CHECK(!history.take(88, 30, claimed));
        history.arm(cmd, 35);
        CHECK(!history.pending(cmd));
        CHECK(history.has_waiters() && !history.take(77, 50, claimed));
        CHECK(history.take(88, 100, claimed) && !history.has_waiters());
        CHECK(claimed.target_key == 88 && claimed.source_key == 77 && claimed.delta == -25000);
        CHECK(!history.take(88, 100, claimed));
        receipt.state = DamageResult::State::Applied;
        receipt.before = 5000; receipt.after = 0;
        CHECK(history.finish(cmd, receipt));
        CHECK(!history.finish(cmd, receipt));
        CHECK(history.read(2, 1, receipt) && receipt.state == DamageResult::State::Applied);
        history.reset();
        CHECK(!history.finish(cmd, receipt));
        CHECK(!history.read(2, 1, receipt) && history.next() == 2);
        history.arm(cmd, 50);
        CHECK(!history.has_waiters());
        cmd.damage_ticket = history.next();
        history.start(cmd); history.arm(cmd, 50); history.expire(1526);
        CHECK(!history.has_waiters() && !history.take(88, 1527, claimed));
        CHECK(history.read(2, cmd.damage_ticket, receipt) && receipt.state == DamageResult::State::NoScope);
        CHECK(receipt.before == -1 && receipt.after == -1);
        // A requested pass finishes at admission. A later timer or duplicate
        // completion cannot deliver a second event, even with a valid ticket.
        cmd.damage_ticket = history.next();
        history.start(cmd);
        receipt = {DamageResult::State::Applied, 88, 5000, 0, false};
        auto wrong = cmd; ++wrong.source_key;
        CHECK(!history.finish(wrong, receipt));
        CHECK(history.finish(cmd, receipt) && !history.finish(cmd, receipt));
        history.arm(cmd, 35);
        CHECK(!history.has_waiters() && !history.take(88, 500, claimed));
        Wave21EventRecord event{};
        CHECK(ability_damage_event(cmd, receipt, event));
        CHECK(event.kind == Wave21EventKind::CombatDamage && event.u32_a == 88 && event.u32_b == 77);
        CHECK(event.u32_c == (2u|8u|ability_damage_flag) && event.i32_a == 5 &&
              static_cast<int64_t>(event.u64_a) == -5000 && event.b1 == 0x13);
        receipt.before = 499; CHECK(!ability_damage_event(cmd, receipt, event));
        receipt.before = 500; CHECK(ability_damage_event(cmd, receipt, event) && event.i32_a == 1);
        receipt.after = 1000; CHECK(!ability_damage_event(cmd, receipt, event));
        receipt.after = -1; CHECK(!ability_damage_event(cmd, receipt, event));
        receipt = {DamageResult::State::Fault, 88, 8000, 0, false};
        CHECK(!ability_damage_event(cmd, receipt, event));
        receipt.state = DamageResult::State::Rejected; CHECK(!ability_damage_event(cmd, receipt, event));
        receipt.state = DamageResult::State::Applied; ++receipt.target;
        CHECK(!ability_damage_event(cmd, receipt, event));
    }
    script(root, "legacy", R"lua(
        assert(not game.audio["post_banked"])
        assert(not game.combat.action and not game.combat.watch_actions and not game.equipment.has_item)
        assert(not game.combat["damage_actor"] and not game.combat["damage_result"])
        assert(not game.abilities and not game.targeting and not game.projectiles and not game.lights)
        bsx.log("legacy unchanged")
    )lua", R"({"name":"Legacy","version":"1","lua_api":9})");
    script(root, "reader", R"lua(
        assert(not game.audio["post_banked"])
        assert(game.projectiles == nil and not game.vfx.spawn)
        assert(game.lights.available() == true and not game.lights.spawn and not game.lights.stop_all)
        assert(not game.combat["damage_actor"] and not game.combat["damage_result"])
        assert(game.combat.action(2) == nil and game.equipment.has_item(0) == nil)
        local cast = assert(game.abilities.new{})
        assert(not cast:begin())
        local checks = 0
        bsx.on("frame", function()
            local sample = game.combat.action()
            if not sample then return end
            assert(sample.actor_key == 77 and sample.layer == 0 and sample.progress == 0.5)
            assert(sample.attack and not sample.recovery and not sample.actor and not sample.windows)
            assert(game.combat.action(0, 1) == nil)
            local spans = assert(game.combat.action(0, true)).windows
            assert(#spans == 2 and spans[1].tag == 0x13 and spans[1].active and not spans[2].active)
            spans[1].tag = 0
            assert(game.combat.action(0, true).windows[1].tag == 0x13)
            local bad, why = game.combat.action(1)
            assert(not bad and why == "layer unavailable")
            local other = assert(game.combat.action(0, false, 88))
            assert(other.actor_key == 88 and other.attack and not other.windows)
            assert(game.combat.action(nil, nil, {key=88}).actor_key == 88 and game.combat.action(0, nil, 77) == nil)
            bad, why = game.combat.action(0, nil, 99)
            assert(not bad and why == "actor not in the actor snapshot")
            assert(not game.combat.action(0, nil, 0) and not game.combat.action(0, nil, "88") and not game.combat.action(0, nil, 88, 1))
            local near = assert(game.targeting.around{x=12, y=0, z=0, radius=2, line_of_sight=true})
            assert(#near == 1 and near[1].key == 88 and near[1].distance == 0 and near.source_key == 77)
            assert(#assert(game.targeting.around{x=30, y=0, z=0, radius=2}) == 0)
            assert(game.actors().age_ms == 25)
            local target = assert(game.targeting.acquire{max_distance=15})
            assert(target.key == 88 and target.source_key == 77 and target.distance == 12)
            assert(game.targeting.acquire{actor_key=88, max_distance=10} == nil)
            assert(game.equipment.has_item(90001, 3))
            assert(game.equipment.has_item(42, 3) == false)
            assert(game.equipment.has_item(90001, 5) == false)
            assert(game.equipment.has_item(90001, 4) == nil)
            checks = checks+1
            if checks == 1 then
                assert(cast:begin())
            else
                assert(not cast:release(function() error("stale cast") end))
                assert(cast:begin())
            end
            bsx.log("action checks "..checks)
        end)
    )lua", R"({"name":"Reader","version":"1","lua_api":10,"uses":["snapshots","inventory","definitions"]})");
    script(root, "visual", R"lua(
        assert(type(game.projectiles.launch_vfx) == "function")
        assert(type(game.vfx.spawn) == "function" and type(game.equipment.has_item) == "function")
        assert(game.projectiles.launch_vfx{} == nil)
        bsx.log("visual available")
        local spawn, first = game.lights.spawn
        assert(not spawn{x=1, y=2, z=3}) -- no world yet
        bsx.on("frame", function()
            local bad, why = spawn{x=1, y=2, z=3, colour=4}
            if why == "world is not ready" then return end
            assert(not bad and why == "unknown light option colour")
            assert(not spawn() and not spawn{x=1, y=2} and not spawn{x=0/0, y=0, z=0} and not spawn{x=1, y=2, z=3, r=256})
            assert(not spawn{x=1, y=2, z=3, duration=0} and not spawn{x=1, y=2, z=3, duration=1, fade_out=2})
            if first then assert(not first:alive() and not first:stop() and not first:set{r=1}) end
            first = assert(spawn{x=1, y=2, z=3, r=255, g=0, b=10, intensity=20, range=6, duration=5, fade_in=1})
            assert(first:alive() and first:set{x=4, y=5, z=6} and not first:set{x=4} and not first:set{duration=2})
            local second = assert(spawn{x=0, y=0, z=0})
            assert(second:stop() == true and second:stop() == false and not second:alive())
            assert(not first:stop(31) and first:stop(0.5) and first:alive() and game.lights.stop_all() == 1)
            first = assert(spawn{x=7, y=8, z=9, duration=60})
            bsx.log("light checks ok")
        end)
    )lua", R"({"name":"Visual","version":"1","lua_api":10,"changes":true})");
    script(root, "damage", R"lua(
        local damage, result = game.combat.damage_actor, game.combat.damage_result
        local sound = game.audio.post_banked
        assert(not sound("sfx_test", "sfx_bank"))
        assert(damage(88, 25, 77) == nil)
        bsx.on("frame", function()
            if not game.combat.action() then return end
            assert(not sound("sfx_test", "../sfx_bank") and not sound(1, "sfx_bank"))
            assert(not sound("sfx_test", "sfx_bank", 5))
            local pid, detail = sound("sfx_test", "sfx_bank")
            assert(pid == 42 and detail == "resident")
            local missing, why = sound("sfx_missing", "sfx_bank")
            assert(not missing and why == "load failed")
            local fault = assert(result(103))
            assert(fault.state == "fault" and fault.fault_stage == "apply" and not fault.after_hp)
            assert(not damage(88, 1, 88) and not damage(88, 0, 77) and not damage(88, 1.5, 77))
            assert(not damage(88, 100001, 77) and not damage(-1, 1, 77) and not damage(88, 1))
            local ticket = assert(damage(88, 25, 77))
            assert(ticket == 101 and not result(102) and not result(0))
            local row = assert(result(ticket))
            assert(row.actor_key == 88 and row.state == "applied" and row.before_hp == 5 and row.after_hp == 0 and row.dead_flag)
            assert(row.pass == "requested" and row.wait_ms == 16 and not fault.pass and not fault.wait_ms)
            bsx.log("damage receipt ok")
        end)
    )lua", R"({"name":"Damage","version":"1","lua_api":10,"uses":["snapshots","server_commands"],"changes":true})");
    SnapshotFixture data;
    ReadFixture definitions;
    data.addresses.insert(definitions.addresses.begin(), definitions.addresses.end());
    data.values.insert(definitions.values.begin(), definitions.values.end());
    definitions.item_rows[42] = definitions.item_rows[1980];
    Fake fake;
    fake.settings["HotReload"] = 0;
    fake.settings["SnapshotProvider"] = 1;
    fake.settings["ServerCommands"] = 1;
    fake.settings["Changes/visual"] = 1;
    fake.settings["Changes/damage"] = 1;
    fake.strings["Changes.SHA256/damage"] = changes_fingerprint(Directory(root / "damage").changes_snapshot());
    fake.strings["Changes.SHA256/visual"] = changes_fingerprint(Directory(root / "visual").changes_snapshot());
    auto req = data.requirements();
    req.exact_build = [](void*) -> uint32_t { return 4014; };
    req.install_server_queue = [](void*, std::string&) { return true; };
    req.audio_post_banked = [](void*, std::string_view event, std::string_view bank,
                               uint32_t& pid, std::string& detail) {
        CHECK(bank == "sfx_bank");
        if (event == "sfx_missing") { detail = "load failed"; return false; }
        CHECK(event == "sfx_test");
        pid = 42; detail = "resident"; return true;
    };
    req.queue_damage = [](void*, uint64_t owner, uint32_t source, uint32_t target, uint32_t hp,
                          uint32_t& ticket, std::string&) {
        CHECK(owner && source == 77 && target == 88 && hp == 25);
        ticket = 101;
        return true;
    };
    req.damage_result = [](void*, uint64_t owner, uint32_t ticket, DamageResult& out) {
        if (owner && ticket == 103) {
            out = {DamageResult::State::Fault, 88, 5000, -1, false, "apply"};
            return true;
        }
        if (!owner || ticket != 101) return false;
        out = {DamageResult::State::Applied, 88, 5000, 0, true, nullptr, 16, true};
        return true;
    };
    req.require_ids = [](void*, const std::vector<std::string>&) { return std::string{}; };
    req.install_snapshot = [](void*, std::string&) { return true; };
    req.snapshot_world = [](void*, uint32_t, WorldSnapshot& out, std::string&) {
        out.age_ms = 25;
        SnapshotActor actor{};
        actor.key = 77;
        actor.address = 0x1000;
        actor.controlled = actor.has_position = actor.has_dead = actor.has_faction = true;
        actor.kind = 1;
        actor.faction = 7;
        out.actors.push_back(actor);
        actor.key = 88;
        actor.address = 0x2000;
        actor.controlled = false;
        actor.position[0] = 12;
        actor.faction = 8;
        out.actors.push_back(actor);
        return true;
    };
    req.read_faction_agreement = [](void*, uint16_t, uint16_t, uint8_t& agreement, std::string&) {
        agreement = 1;
        return true;
    };
    req.query_raycast_segment = [](void*, float, float, float, float, float, float,
                                   uint32_t, RaycastSegmentResult& ray, std::string&) {
        ray = {};
        return true;
    };
    req.read_action = [](void*, uint8_t layer, uint32_t actor, ActionSample& out, std::string& reason) {
        if (layer) { reason = "layer unavailable"; return false; }
        if (actor && actor != 88) { reason = "actor not in the actor snapshot"; return false; }
        out = {actor ? actor : 77, 0.5f, 1.0f, true, false};
        out.count = 2;
        out.windows[0] = {0.25f, 0.6f, 0x13, {}};
        out.windows[1] = {0.75f, 1.0f, 0x0a, {}};
        return true;
    };
    static script_lights::Pool lights;
    static uint64_t light_owner = 0;
    lights.clear();
    req.lights_available = [](void*) { return true; };
    req.light_spawn = [](void*, uint64_t owner, const script_lights::Spec& spec, uint64_t& id, std::string&) {
        CHECK(owner);
        light_owner = owner;
        if (spec.duration == 5.0f) CHECK(spec.g == 0 && spec.b == 10 && spec.fade_in == 1.0f && spec.fade_out == 0.25f);
        return lights.add(owner, spec, 0.0, id) == script_lights::Pool::Add::Ok;
    };
    req.light_change = [](void*, uint64_t owner, uint64_t id, const script_lights::Change& c) {
        const bool changed = lights.change(owner, id, c, 0.0);
        if (changed) CHECK(c.has_pos && !c.has_r && !c.has_intensity && c.pos[2] == 6.0f);
        else CHECK(c.has_r && !c.has_pos); // the light from the frame before, ended by stop_all
        return changed;
    };
    req.light_stop = [](void*, uint64_t owner, uint64_t id, float fade) { return lights.stop(owner, id, fade, 0.0); };
    req.light_alive = [](void*, uint64_t owner, uint64_t id) { return lights.alive(owner, id, 0.0); };
    req.light_stop_owner = [](void*, uint64_t owner, float fade) { return lights.stop_owner(owner, fade, 0.0); };
    req.reset_world_observers = [](void*) { lights.clear(); };
    Host host(fake.api, root, req, configured_limits(fake.api));
    CHECK(host.start());
    fake.send(BSX_EVENT_PLUGINS_LOADED);
    fake.frame(1);
    on(host, 4);
    CHECK(fake.logged("legacy unchanged") && fake.logged("visual available"));
    bsx_world_ready_event wr{sizeof wr, 1, data.actor, 1, 0};
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(2);
    on(host, 4);
    CHECK(fake.logged("action checks 1"));
    if (!fake.logged("damage receipt ok")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    CHECK(fake.logged("damage receipt ok"));
    if (!fake.logged("light checks ok")) for (const auto& msg : fake.logs) std::cerr << msg << '\n';
    CHECK(fake.logged("light checks ok") && lights.shown(1.0).count == 1);
    fake.send(BSX_EVENT_TITLE_SCREEN);
    CHECK(!lights.shown(1.0).any); // the light went with the world
    fake.send(BSX_EVENT_WORLD_READY, &wr);
    fake.frame(3);
    CHECK(fake.logged("action checks 2"));
    auto& runtime = HostTestAccess::runtime(host);
    for (auto& s : runtime.scripts) {
        CHECK(((s->required_caps_mask & BSX_LUA_CAP_SERVER_COMMANDS) != 0) == (s->manifest.name == "Damage"));
        const bool lit = s->spawn_owner == light_owner;
        CHECK(!lit || lights.shown(1.0).any);
        runtime.set_script_paused(*s, true);
        CHECK(!lit || !lights.shown(1.0).any); // and with the script
        runtime.set_script_paused(*s, false);
    }
    fake.frame(4);
    on(host, 4);
    CHECK(fake.logged("action checks 3"));
}
