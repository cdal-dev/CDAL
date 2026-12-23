// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included by host_tests.cpp after rule_examples_more_tests.inc: the examples
// from the COVERAGE.md gap pass, run unchanged against RuleExampleHost. Each
// code ID holds bytes that satisfy the example's `expect`.
namespace gap {
// Starts one example with native approval and the example hotkey service.
struct Run {
    RuleExampleHost game;
    Fake fake;
    ExampleHotkeys keys;
    fs::path dir;
    std::unique_ptr<Host> host;
    Run(const fs::path& root, const char* example, const std::string& settings = {}) : dir(root) {
        copy_example(dir, example);
        if (!settings.empty()) put(dir / example / "settings.ini", settings);
        keys.attach(fake);
        approve_native(fake, dir, example);
    }
    void start(bool check_manifest = false, bool expect_on = true) {
        auto requirements = game.requirements();
        if (check_manifest) requirements.require_ids = [](void* user, const std::vector<std::string>& names) {
            const auto& g = *static_cast<RuleExampleHost*>(user);
            for (const auto& name : names)
                if (g.bytes.find(name) == g.bytes.end() && g.data.find(name) == g.data.end() &&
                    g.offsets.find(name) == g.offsets.end()) return name;
            return std::string{};
        };
        host = std::make_unique<Host>(fake.api, dir, requirements); CHECK(host->start()); fake.frame();
        if (expect_on) native_on(*host);
    }
    rules::Rule& rule(std::size_t i) { CHECK(i < game.installed.size()); return *game.installed[i].rule; }
};
}  // namespace gap

// The examples run in the real Lua host; this seam records the native clock
// adapter's requests without installing Windows hooks or loading the game.
struct GapClock {
    std::vector<double> calls;
    double factor = 1;
    bool fail_next = false;
    Requirements requirements(bool available = true) {
        Requirements r{this, [](void*, const auto&) { return std::string{}; },
            [](void*, std::string_view) -> Address { return {0, "unresolved"}; }};
        if (available) r.clock_rate = [](void* user, double value, std::string& error) {
            auto& self = *static_cast<GapClock*>(user);
            self.calls.push_back(value);
            if (self.fail_next) { self.fail_next = false; error = "synthetic clock failure"; return false; }
            self.factor = value;
            return true;
        };
        return r;
    }
};

struct GapClockRun {
    GapClock clock;
    Fake fake;
    ExampleHotkeys keys;
    fs::path dir;
    std::string name;
    std::unique_ptr<Host> host;
    GapClockRun(const fs::path& root, const char* example, const std::string& settings = {})
        : dir(root), name(example) {
        copy_example(dir, example);
        if (!settings.empty()) put(dir / example / "settings.ini", settings);
        keys.attach(fake); approve_native(fake, dir, example);
    }
    void start(bool available = true) {
        host = std::make_unique<Host>(fake.api, dir, clock.requirements(available));
        CHECK(host->start()); fake.frame();
    }
    void key_up(uint32_t key, uint32_t modifiers, uint32_t flags = 0) {
        bsx_key_event e{sizeof e, key, 0, 0, 0, modifiers, 0, flags};
        fake.send(BSX_EVENT_KEY, &e);
    }
};

void clock_fast_forward_example(const fs::path& root) {
    {   // Paused startup, all presets, bounded logging and teardown reset.
        GapClockRun run(root / "cycle", "clock_fast_forward"); run.start(); native_on(*run.host);
        CHECK(run.clock.calls.empty());
        CHECK(run.keys.key == VK_F1 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        for (uint64_t frame = 2; frame != 6; ++frame) { run.keys.press(); run.fake.frame(frame); }
        CHECK(run.clock.calls == std::vector<double>({1.2, 2.0, 4.0, 1.0}));
        CHECK(run.clock.factor == 1 && example_log_count(run.fake, "clock_fast_forward:") == 0);
        CHECK(HostTestAccess::timer_between(*run.host, "clock_fast_forward", 8000, 10000));
        HostTestAccess::expire_timers(*run.host, "clock_fast_forward"); run.fake.frame(6); run.fake.frame(7);
        CHECK(run.fake.logged("clock_fast_forward: normal rate; clock ownership released"));
        CHECK(example_log_count(run.fake, "clock_fast_forward:") == 1);
        run.keys.press(); run.fake.frame(8); CHECK(run.clock.factor == 1.2);
        CHECK(example_log_count(run.fake, "clock_fast_forward:") == 1);
        run.host.reset(); CHECK(run.clock.factor == 1 && run.keys.removed == 1);
        CHECK(run.clock.calls.back() == 1);
    }
    {   // A hold ends on key-up, focus/reset, or its frame-delivered safety timer.
        GapClockRun run(root / "hold", "clock_fast_forward",
                        "[ClockFastForward]\nHold=1\nBurstSpeed=8\nMaxHoldSeconds=120\n");
        run.start(); native_on(*run.host);
        run.keys.press(); run.fake.frame(2); CHECK(run.clock.factor == 8);
        run.key_up(VK_F1, BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT); run.fake.frame(3);
        CHECK(run.clock.factor == 1);
        run.keys.press(); run.fake.frame(4); CHECK(run.clock.factor == 8);
        run.key_up(0, 0, BSX_KEY_RESET); run.fake.frame(5); CHECK(run.clock.factor == 1);
        run.keys.press(); run.fake.frame(6); CHECK(run.clock.factor == 8);
        HostTestAccess::expire_timers(*run.host, "clock_fast_forward"); run.fake.frame(7); run.fake.frame(8);
        CHECK(run.clock.factor == 1);
        CHECK(run.clock.calls == std::vector<double>({8, 1, 8, 1, 8, 1}));
    }
    {   // A complete press/release in one queued batch and queue loss both release.
        GapClockRun run(root / "queued_release", "clock_fast_forward", "[ClockFastForward]\nHold=1\n");
        run.start(); native_on(*run.host);
        run.keys.press(); run.key_up(VK_F1, BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT); run.fake.frame(2);
        CHECK(run.clock.calls == std::vector<double>({8, 1}) && run.clock.factor == 1);
        run.keys.press(); run.fake.frame(3); CHECK(run.clock.factor == 8);
        bsx_key_event e{sizeof e, 'A', 0, 1, 0, BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT, 1, 0};
        for (int i = 0; i < 300; ++i) run.fake.send(BSX_EVENT_KEY, &e);
        run.fake.frame(4); CHECK(run.fake.logged("Lua key queue overflow") && run.clock.factor == 1);
    }
    {   // A failed change resets the already-owned rate and shuts the script off.
        GapClockRun run(root / "failure", "clock_fast_forward"); run.start(); native_on(*run.host);
        run.keys.press(); run.fake.frame(2); CHECK(run.clock.factor == 1.2);
        run.clock.fail_next = true; run.keys.press(); run.fake.frame(3);
        off(*run.host, "synthetic clock failure");
        CHECK(run.clock.calls == std::vector<double>({1.2, 2.0, 1.0}));
        CHECK(run.clock.factor == 1 && run.keys.removed == 1);
    }
    {   // A second native owner is never reset by a refused request.
        GapClockRun run(root / "owner", "clock_fast_forward");
        script(run.dir, "other_clock", "assert(cdal.clock_rate(0.6))",
            R"({"name":"Other clock","version":"1","lua_api":3,"native":true,"needs_ids":[]})");
        approve_native(run.fake, run.dir, "other_clock");
        run.start(); CHECK(run.clock.calls == std::vector<double>({0.6}));
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("clock rate is owned by Other clock"));
        CHECK(run.clock.calls == std::vector<double>({0.6}) && run.clock.factor == 0.6);
        run.host.reset(); CHECK(run.clock.calls == std::vector<double>({0.6, 1.0}));
    }
    {   // Missing service and a bad setting never acquire a rate.
        GapClockRun run(root / "no_hotkey", "clock_fast_forward");
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        off(*run.host, "hotkey unavailable"); CHECK(run.clock.calls.empty());
    }
    {
        GapClockRun run(root / "bad", "clock_fast_forward", "[ClockFastForward]\nSpeed2=11\n");
        run.start(); off(*run.host, "speeds must be"); CHECK(run.clock.calls.empty() && !run.keys.fn);
    }
    {
        GapClockRun run(root / "no_clock", "clock_fast_forward"); run.start(false); native_on(*run.host);
        run.keys.press(); run.fake.frame(2); off(*run.host, "clock rate unavailable in this host");
        CHECK(run.clock.calls.empty() && run.keys.removed == 1);
    }
}

void clock_slow_preview_example(const fs::path& root) {
    {
        GapClockRun run(root / "toggle", "clock_slow_preview"); run.start(); native_on(*run.host);
        CHECK(run.clock.calls.empty());
        CHECK(run.keys.key == VK_F2 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        run.keys.press(); run.fake.frame(2); CHECK(run.clock.factor == 0.3);
        run.keys.press(); run.fake.frame(3); CHECK(run.clock.factor == 1);
        CHECK(run.clock.calls == std::vector<double>({0.3, 1.0}));
        CHECK(example_log_count(run.fake, "clock_slow_preview:") == 0);
        HostTestAccess::expire_timers(*run.host, "clock_slow_preview"); run.fake.frame(4); run.fake.frame(5);
        CHECK(run.fake.logged("clock_slow_preview: normal rate; clock ownership released"));
        CHECK(example_log_count(run.fake, "clock_slow_preview:") == 1);
        run.keys.press(); run.fake.frame(6); CHECK(run.clock.factor == 0.3);
        run.host.reset(); CHECK(run.clock.factor == 1 && run.keys.removed == 1);
    }
    {   // Even a failed first reset gets an immediate retry before host cleanup.
        GapClockRun run(root / "reset_failure", "clock_slow_preview"); run.start(); native_on(*run.host);
        run.keys.press(); run.fake.frame(2); run.clock.fail_next = true;
        run.keys.press(); run.fake.frame(3); off(*run.host, "synthetic clock failure");
        CHECK(run.clock.calls == std::vector<double>({0.3, 1.0, 1.0}));
        CHECK(run.clock.factor == 1 && run.keys.removed == 1);
    }
    {   // A reporting failure while active removes the hotkey and resets the rate.
        GapClockRun run(root / "timer_failure", "clock_slow_preview");
        const auto source = run.dir / run.name / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(source, "local real_after, n = bsx.after, 0\n"
                    "bsx.after = function(...) n = n + 1; if n >= 2 then error('synthetic timer failure') end; "
                    "return real_after(...) end\n" + text);
        approve_native(run.fake, run.dir, run.name); run.start(); native_on(*run.host);
        run.keys.press(); run.fake.frame(2); CHECK(run.clock.factor == 0.3);
        HostTestAccess::expire_timers(*run.host, run.name); run.fake.frame(3); run.fake.frame(4);
        off(*run.host, "synthetic timer failure"); CHECK(run.clock.factor == 1 && run.keys.removed == 1);
    }
    {
        GapClockRun run(root / "bad", "clock_slow_preview", "[ClockSlowPreview]\nSpeed=0.05\n");
        run.start(); off(*run.host, "Speed must be"); CHECK(run.clock.calls.empty() && !run.keys.fn);
    }
    {
        GapClockRun run(root / "no_hotkey", "clock_slow_preview");
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        off(*run.host, "hotkey unavailable"); CHECK(run.clock.calls.empty());
    }
}

// p2-g3: the original quantity-store example, run through the real rule
// interpreter with synthetic registers and memory. The fake adapter supplies
// the destination that the real CDAL adapter calculates from the site.
void infinite_items_exact_example(const fs::path& root) {
    const char* site = "ItemValue::AdjustAmountStore";
    const auto bytes = hex_bytes("48 89 53 10 4C 89 D8 41 C7 03 00 00 00 00");
    {
        gap::Run run(root / "modes", "infinite_items_exact");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Infinite items exact");
        CHECK(run.keys.key == VK_F6 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        auto& rule = run.rule(0);
        CHECK(!rule.enabled && rule.jumps && rule.jump_offset == 7 && rule.expect_size == 7);
        rule.jump_target = 0x2007;  // synthetic continuation after both displaced instructions
        std::uint64_t object[3]{};
        auto apply = [&](std::uint64_t old, std::uint64_t proposed) {
            object[2] = old;
            rules::Context c{}; c.rbx = reinterpret_cast<std::uintptr_t>(object);
            c.rdx = proposed; c.r11 = 0x3456; c.rax = 0x7654; c.rip = 0x2000; c.rflags = 0x246;
            rules::apply(rule, c);
            CHECK(object[2] == old && c.rdx == proposed && c.rflags == 0x246);
            return c;
        };
        CHECK(apply(2, 1).rip == 0x2000); // paused
        run.keys.press(); run.fake.frame(2); CHECK(rule.enabled);
        auto c = apply(2, 1); CHECK(c.rip == 0x2007 && c.rax == 0x3456);
        CHECK(apply(1, 0).rip == 0x2000); // mode one excludes one
        CHECK(apply(2, UINT64_MAX).rip == 0x2000); // unsigned cross-zero increase
        CHECK(apply(UINT64_MAX, UINT64_MAX - 1).rip == 0x2000); // negative old value
        run.keys.press(); run.fake.frame(3); CHECK(rule.enabled);
        c = apply(1, 0); CHECK(c.rip == 0x2007 && c.rax == 0x3456);
        CHECK(apply(UINT64_MAX, UINT64_MAX - 1).rip == 0x2007);
        CHECK(apply(2, UINT64_MAX).rip == 0x2000);
        rules::Context bad{}; bad.rbx = 0; bad.rip = 0x2000;
        rules::apply(rule, bad); CHECK(bad.rip == 0x2000); // unreadable old value
        CHECK(rule.hits == 3);
        run.keys.press(); run.fake.frame(4); CHECK(!rule.enabled && apply(2, 1).rip == 0x2000);
        CHECK(example_log_count(run.fake, "infinite_items_exact:") == 1); // rapid changes are coalesced
        CHECK(HostTestAccess::timer_between(*run.host, "infinite_items_exact", 8000, 10000));
        HostTestAccess::expire_timers(*run.host, "infinite_items_exact");
        run.fake.frame(5); run.fake.frame(6);
        CHECK(run.fake.logged("skipped stores so far: 3"));
        CHECK(example_log_count(run.fake, "infinite_items_exact:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    {
        gap::Run run(root / "moved", "infinite_items_exact");
        run.game.bytes[site] = bytes; run.game.bytes[site][0] = 0x90; run.start();
        CHECK(run.fake.logged("infinite_items_exact: off: the game's bytes differ from `expect`"));
        CHECK(run.game.live() == 0);
    }
    {
        // 1.0.0.3850: the protector hides the status store after the two displaced instructions (PF-084)
        gap::Run run(root / "protected_tail", "infinite_items_exact");
        run.game.bytes[site] = hex_bytes("48 89 53 10 4C 89 D8 BB E4 DB B2 CE 03 1D AE 1C 64 02 41 89 1B");
        run.start();
        CHECK(run.game.live() == 1);
    }
    {
        gap::Run run(root / "missing_key", "infinite_items_exact");
        run.game.bytes[site] = bytes; run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.fake.logged("infinite_items_exact: off: hotkey:"));
        CHECK(run.game.installed.size() == 1 && run.game.live() == 0);
    }
    {
        gap::Run run(root / "invalid_mode", "infinite_items_exact", "[InfiniteItemsExact]\nMode=3\n");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("infinite_items_exact: off: Mode must be 0, 1 or 2"));
        CHECK(run.game.installed.empty());
    }
    for (bool at_start : {true, false}) {
        gap::Run run(root / (at_start ? "initial_timer" : "later_timer"), "infinite_items_exact");
        run.game.bytes[site] = bytes;
        const auto source = run.dir / "infinite_items_exact" / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string shim = std::string("local real_after, timer_calls = bsx.after, 0\n") +
            "bsx.after = function(...) timer_calls = timer_calls + 1; if timer_calls >= " +
            (at_start ? "1" : "2") +
            " then error('synthetic timer failure') end; return real_after(...) end\n";
        put(source, shim + script); approve_native(run.fake, run.dir, "infinite_items_exact");
        run.start();
        if (!at_start) {
            CHECK(run.game.live() == 1);
            HostTestAccess::expire_timers(*run.host, "infinite_items_exact");
            run.fake.frame(2); run.fake.frame(3);
        }
        CHECK(run.fake.logged(at_start ? "off: hit report unavailable:" : "off: hit report stopped:"));
        CHECK(run.game.installed.size() == 1 && run.game.live() == 0);
    }
}

// Owned stand-ins for the two checked item-definition layouts. The scripts
// and their real guarded memory operations run in the host. Only ffi.load's
// CDAL build API is shimmed because the fake host does not load cdal.dll.
struct GapItemDefinitions {
    alignas(8) std::array<std::uint8_t, 0x70> manager{};
    alignas(8) std::array<std::array<std::uint8_t, 0x400>, 3> row{};
    std::array<std::uintptr_t, 3> cache{};
    alignas(8) std::array<std::uint64_t, 3> timing{};
    std::uint8_t vtable_token{};
    std::uintptr_t slot{}, empty{}, vtable{};
    std::size_t key_off{}, stack_off{}, charge_off{}, timing_off{};

    template<class T> static void store(void* at, T value) { std::memcpy(at, &value, sizeof value); }
    template<class T> static T load(const void* at) { T value{}; std::memcpy(&value, at, sizeof value); return value; }

    GapItemDefinitions(bool old, std::size_t later_timing = 0x1d8) {
        key_off = old ? 0 : 8; stack_off = old ? 0x18 : 0x10;
        charge_off = old ? 0x330 : 0x80; timing_off = old ? 0x2c8 : later_timing;
        vtable = reinterpret_cast<std::uintptr_t>(&vtable_token);
        slot = reinterpret_cast<std::uintptr_t>(manager.data());
        for (std::size_t i = 0; i < row.size(); ++i) {
            cache[i] = reinterpret_cast<std::uintptr_t>(row[i].data());
            store(row[i].data() + key_off, static_cast<std::uint32_t>(i + 1));
        }
        store(manager.data(), vtable);
        store(manager.data() + 8, static_cast<std::uint32_t>(row.size()));
        store(manager.data() + 0x58, reinterpret_cast<std::uintptr_t>(cache.data()));
        store(row[0].data() + stack_off, std::uint64_t{1});
        store(row[1].data() + stack_off, std::uint64_t{10});
        store(row[2].data() + stack_off, std::uint64_t{2000000});
        store(row[0].data() + charge_off, std::uint32_t{1});
        store(row[0].data() + charge_off + 4, std::uint32_t{50});
        store(row[0].data() + charge_off + 8, std::uint32_t{120});
        timing = {5000, 500, 0};
        if (old) {
            for (std::size_t i = 0; i < timing.size(); ++i)
                store(row[0].data() + timing_off + 8 * i, timing[i]);
        } else store(row[0].data() + timing_off, reinterpret_cast<std::uintptr_t>(timing.data()));
    }
    std::uint64_t stack(std::size_t i) const { return load<std::uint64_t>(row[i].data() + stack_off); }
    std::uint32_t charge(std::size_t i) const { return load<std::uint32_t>(row[0].data() + charge_off + 4 * i); }
    std::uint64_t cooldown(std::size_t i, bool old) const {
        return old ? load<std::uint64_t>(row[0].data() + timing_off + 8 * i) : timing[i];
    }
    void attach(gap::Run& run, const char* example, bool matched = true, bool stored = true) {
        run.game.data["ItemInfoManager::sInstance"] = reinterpret_cast<std::uintptr_t>(&slot);
        run.game.data["pa::ItemInfoManager::vftable"] = vtable;
        run.game.data["ItemInfoManager::sEmptyRow"] = reinterpret_cast<std::uintptr_t>(&empty);
        run.game.offsets["DefinitionTable::Capacity"] = 8;
        run.game.offsets["DefinitionTable::CachedRows"] = 0x58;
        run.game.offsets["DefinitionRow::Key"] = key_off;
        run.game.offsets["ItemInfo::MaxStackCount"] = stack_off;
        run.game.offsets["ItemInfo::ChargeLimits"] = charge_off;
        run.game.offsets["ItemInfo::CooldownTripletStorage"] = timing_off;
        const auto source = run.dir / example / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string shim = std::string(R"lua(
local test_ffi = require("ffi")
local real_load = test_ffi.load
test_ffi.load = function(name)
    if name ~= "cdal.dll" then return real_load(name) end
    return {
        cdal_build_matched = function() return )lua") + (matched ? "1" : "0") + R"lua( end,
        cdal_id_by_name = function() return 1 end,
        cdal_build_supports = function() return )lua" + (stored ? "1" : "0") + R"lua( end,
    }
end
)lua";
        put(source, shim + script); approve_native(run.fake, run.dir, example);
    }
};

void blackstar_stays_example(const fs::path& root) {
    const char* site = "FlightFreedom::StartAiAction";
    const auto prologue = hex_bytes("48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 50 49 8B 41 08 49 8B D9 49 8B F0 48 8B F9");
    {
        gap::Run run(root / "on", "blackstar_stays");
        run.game.bytes[site] = prologue; run.start();
        CHECK(run.fake.logged("blackstar_stays: ready; ctrl+shift+numpad1 toggles"));
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Blackstar Stays");
        auto& r = run.rule(0);
        CHECK(!r.enabled && r.returns && r.expect_size == 28);
        CHECK(run.keys.key == VK_NUMPAD1 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        run.keys.press(); run.fake.frame(2); CHECK(run.fake.logged("blackstar_stays: on") && r.enabled);
        std::uint64_t blackstar = 0x513043A8, other = 0x51304300;
        rules::Context c{}; c.r9 = reinterpret_cast<std::uintptr_t>(&blackstar); c.rax = 7;
        rules::apply(r, c); CHECK(static_cast<std::uint32_t>(c.rax) == 0 && c.rip == 0x1234);
        rules::Context d{}; d.r9 = reinterpret_cast<std::uintptr_t>(&other); d.rax = 7;
        rules::apply(r, d); CHECK(d.rax == 7 && d.rip == 0);
        run.keys.press(); run.fake.frame(3); CHECK(run.fake.logged("blackstar_stays: off") && !r.enabled);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {   // Another instruction at the entry: no rule, one reason.
        gap::Run run(root / "moved", "blackstar_stays");
        run.game.bytes[site] = prologue; run.game.bytes[site][11] = 0x90; run.start();
        CHECK(run.fake.logged("blackstar_stays: off: the game's bytes differ from `expect`"));
        CHECK(run.game.live() == 0);
    }
}

void wind_tuning_example(const fs::path& root) {
    auto attach = [](RuleExampleHost& game) {
        game.bytes["Weather::DustClampedInput"] = hex_bytes("C5 F8 57 C0 74 05 C5 FA 5F C1 C3 C5 FA 5F D1");
        game.bytes["Weather::DustSecondPathMaximum"] = hex_bytes("C5 EA 5F C1 C3 CC CC CC CC");
    };
    {
        gap::Run run(root / "on", "wind_tuning");
        attach(run.game); run.start();
        CHECK(run.fake.logged("wind_tuning: on: factor 0.1; ctrl+alt+numpad2 toggles"));
        CHECK(run.game.live() == 2 && run.game.installed[1].owner == "Wind Tuning");
        CHECK(run.keys.key == VK_NUMPAD2 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        for (std::size_t i = 0; i < 2; ++i) {
            rules::Context c{}; c.xmm[1].f32[0] = 5; rules::apply(run.rule(i), c); CHECK(c.xmm[1].f32[0] == 0.5f);
            c.xmm[1].f32[0] = -1; rules::apply(run.rule(i), c); CHECK(c.xmm[1].f32[0] == -1);  // negative input unchanged
        }
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("wind_tuning: off") && !run.rule(0).enabled && !run.rule(1).enabled);
    }
    {
        gap::Run run(root / "range", "wind_tuning", "[WindTuning]\nMultiplier=1.5\n");
        attach(run.game); run.start();
        CHECK(run.fake.logged("wind_tuning: off: Multiplier must be 0 to 1") && run.game.installed.empty());
    }
    {   // The second site differs: the first rule is removed again.
        gap::Run run(root / "moved", "wind_tuning");
        attach(run.game); run.game.bytes["Weather::DustSecondPathMaximum"][0] = 0x90; run.start();
        CHECK(run.fake.logged("wind_tuning: off: second path:"));
        CHECK(run.game.installed.size() == 1 && run.game.live() == 0);
    }
}

void gear_transition_example(const fs::path& root) {
    auto attach = [](RuleExampleHost& game) {
        game.bytes["PartInOutSocket::TransitionCheck"] = hex_bytes("45 0F B6 58 20 41 80 FB 02");
        game.offsets["PartInOut::Visibility"] = 0x20;
    };
    {
        gap::Run run(root / "default", "gear_transition");
        attach(run.game); run.start();
        CHECK(run.fake.logged("gear_transition: off: PartKey must be an already-known unsigned 32-bit part key"));
        CHECK(run.game.installed.empty());
    }
    {
        gap::Run run(root / "on", "gear_transition", "[GearTransition]\nPartKey=77\nEnabled=1\n");
        attach(run.game); run.start();
        CHECK(run.fake.logged("gear_transition: on: one key, all actors; ctrl+alt+numpad3 toggles"));
        auto& r = run.rule(0);
        CHECK(r.enabled && run.game.installed[0].owner == "Gear Transition");
        std::uint32_t key = 77, other = 78;
        std::uint8_t part[0x40]{}; part[0x20] = 1;
        rules::Context c{}; c.rdx = reinterpret_cast<std::uintptr_t>(&key); c.r8 = reinterpret_cast<std::uintptr_t>(part);
        rules::apply(r, c); CHECK(part[0x20] == 2);
        part[0x20] = 1; c.rdx = reinterpret_cast<std::uintptr_t>(&other);
        rules::apply(r, c); CHECK(part[0x20] == 1);
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("gear_transition: off; cached parts may stay hidden") && !r.enabled);
    }
    {   // Another visibility member: refuse rather than write the wrong byte.
        gap::Run run(root / "offset", "gear_transition", "[GearTransition]\nPartKey=77\n");
        attach(run.game); run.game.offsets["PartInOut::Visibility"] = 0x28; run.start();
        CHECK(run.fake.logged("gear_transition: off: visibility offset differs from the checked instruction"));
        CHECK(run.game.installed.empty());
    }
}

namespace gap {
std::uintptr_t marker_failing_address = 0;
unsigned marker_address_reads = 0;
// Fail the third read of Y: the two initial condition reads succeeded, but
// the later copy cannot read it. All other test addresses point to local data.
bool marker_read_failure(std::uintptr_t address, void* out, std::size_t size) noexcept {
    if (address == marker_failing_address && ++marker_address_reads == 3) return false;
    std::memcpy(out, reinterpret_cast<const void*>(address), size);
    return true;
}
}  // namespace gap

void marker_observer_example(const fs::path& root) {
    gap::Run run(root / "on", "marker_observer");
    run.game.bytes["Map::SetDestinationMarker_Changed"] = hex_bytes("48 83 79 28 00 C5 FB 10 02");
    run.start();
    CHECK(run.fake.logged("marker_observer: ready: ctrl+alt+numpad7 starts sampling; no character will move"));
    auto& r = run.rule(0);
    CHECK(!r.enabled && r.condition_count == 3 && r.action_count == 8 && r.stop_on_failure && r.cells);
    run.keys.press(); run.fake.frame(2);
    CHECK(run.fake.logged("marker_observer: sampling changed markers") && r.enabled);
    float marker[3]{1.5f, -2.25f, 300};
    rules::Context c{}; c.rdx = reinterpret_cast<std::uintptr_t>(marker);
    rules::apply(r, c); CHECK(r.hits == 1);
    CHECK(c.rdx == reinterpret_cast<std::uintptr_t>(marker) && marker[0] == 1.5f);  // the game's values stay
    HostTestAccess::expire_timers(*run.host, "marker_observer"); run.fake.frame(3); run.fake.frame(4);  // queue, then run
    CHECK(run.fake.logged("marker_observer: sample XYZ=(1.500, -2.250, 300.000); hits=1"));
    // The original checks pass, then the source becomes unreadable while the
    // rule copies it. Nothing may publish, and an old sample is not a new one.
    const auto old_x = r.cells->v[0].load(), old_y = r.cells->v[1].load();
    const auto old_z = r.cells->v[2].load(), old_generation = r.cells->v[4].load();
    marker[0] = 100; marker[1] = 200; marker[2] = 300;
    gap::marker_failing_address = reinterpret_cast<std::uintptr_t>(&marker[1]); gap::marker_address_reads = 0;
    rules::set_guarded_read(&gap::marker_read_failure);
    rules::apply(r, c);
    rules::set_guarded_read(nullptr);
    CHECK(gap::marker_address_reads == 3 && r.hits == 2);
    CHECK(r.cells->v[0].load() == old_x && r.cells->v[1].load() == old_y &&
          r.cells->v[2].load() == old_z && r.cells->v[4].load() == old_generation);
    HostTestAccess::expire_timers(*run.host, "marker_observer"); run.fake.frame(5); run.fake.frame(6);
    CHECK(run.fake.logged("marker_observer: sample skipped: no new complete copy; hits=2"));
    // A subsequent complete copy is reported normally.
    rules::apply(r, c); CHECK(r.hits == 3);
    HostTestAccess::expire_timers(*run.host, "marker_observer"); run.fake.frame(7); run.fake.frame(8);
    CHECK(run.fake.logged("marker_observer: sample XYZ=(100.000, 200.000, 300.000); hits=3"));
    // A copy that has started but not finished is skipped, not reported half-written.
    rules::apply(r, c); r.cells->v[3].fetch_add(1);
    HostTestAccess::expire_timers(*run.host, "marker_observer"); run.fake.frame(9); run.fake.frame(10);
    CHECK(run.fake.logged("marker_observer: sample skipped: the marker was changing; hits=4"));
    // A NaN coordinate fails the rule's checks, so nothing is copied.
    marker[1] = std::numeric_limits<float>::quiet_NaN(); rules::apply(r, c); CHECK(r.hits == 4);
    run.keys.press(); run.fake.frame(11); CHECK(run.fake.logged("marker_observer: paused") && !r.enabled);
}

namespace gap {
std::uint64_t combat_probe_tick = 0;
std::uint64_t combat_probe_clock() noexcept { return combat_probe_tick; }
}  // namespace gap

void combat_hold_probe_example(const fs::path& root) {
    const char* site = "ClientCharacterControlActorComponent::CheckConditionExtend";
    const auto bytes = hex_bytes("48 89 5C 24 10 48 89 6C 24 18");
    {
        gap::Run run(root / "on", "combat_hold_probe");
        run.game.bytes[site] = bytes;
        rules::set_tick_source(&gap::combat_probe_clock);
        gap::combat_probe_tick = 1000;
        run.start();
        auto& r = run.rule(0);
        CHECK(!r.enabled && run.game.installed[0].owner == "Combat Hold Probe");
        CHECK(run.keys.key == VK_NUMPAD5 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        rules::Context c{}; c.rcx = 0x1234; c.rax = 0x5678;
        rules::apply(r, c); CHECK(r.hits == 0 && c.rcx == 0x1234 && c.rax == 0x5678);
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        bsx_key_event key{sizeof key, VK_SPACE, 0, 1, 0, 0, 1, 0};
        run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(3);
        gap::combat_probe_tick = 1399; rules::apply(r, c); CHECK(r.hits == 0);
        gap::combat_probe_tick = 1400; rules::apply(r, c); CHECK(r.hits == 1 && c.rcx == 0x1234 && c.rax == 0x5678);
        key.down = 0; run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(4);
        gap::combat_probe_tick = 1800; rules::apply(r, c); CHECK(r.hits == 1);
        // A repeat does not restart the hold, and a reset clears held state.
        key.down = 1; run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(5);
        gap::combat_probe_tick = 2000; key.repeat = 1; run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(6);
        gap::combat_probe_tick = 2200; rules::apply(r, c); CHECK(r.hits == 2);
        key.virtual_key = 0; key.down = 0; key.flags = BSX_KEY_RESET; run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(7);
        gap::combat_probe_tick = 2500; rules::apply(r, c); CHECK(r.hits == 2);
        run.keys.press(); run.fake.frame(8); CHECK(!r.enabled);
        run.keys.press(); run.fake.frame(9); CHECK(r.enabled);
        rules::apply(r, c); CHECK(r.hits == 2);  // re-enable does not resurrect a held key
        HostTestAccess::expire_timers(*run.host, "combat_hold_probe"); run.fake.frame(10); run.fake.frame(11);
        CHECK(run.fake.logged("combat_hold_probe: on; held-key condition entries=2"));
        CHECK(example_log_count(run.fake, "combat_hold_probe:") == 2);
        rules::set_tick_source(nullptr);
    }
    {   // A changed instruction or missing hotkey leaves no live rule.
        gap::Run run(root / "changed", "combat_hold_probe");
        run.game.bytes[site] = hex_bytes("90 89 5C 24 10 48 89 6C 24 18"); run.start();
        CHECK(run.game.live() == 0 && run.fake.logged("combat_hold_probe: off: the game's bytes differ"));
    }
    {
        gap::Run run(root / "no_key", "combat_hold_probe");
        run.game.bytes[site] = bytes; run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.game.live() == 0 && run.fake.logged("combat_hold_probe: off: hotkey unavailable"));
    }
    {
        gap::Run run(root / "bad", "combat_hold_probe", "[CombatHoldProbe]\nHoldMs=0\n");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.game.installed.empty() && run.fake.logged("combat_hold_probe: off: HoldMs must be"));
    }
    {   // A clock failure on a delivered KEY removes the installed rule.
        gap::Run run(root / "clock_failure", "combat_hold_probe");
        const auto path = run.dir / "combat_hold_probe" / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(path, "cdal.tick = function() return nil, 'synthetic clock failure' end\n" + source);
        approve_native(run.fake, run.dir, "combat_hold_probe");
        run.game.bytes[site] = bytes; run.start();
        run.keys.press(); run.fake.frame(2);
        bsx_key_event key{sizeof key, VK_SPACE, 0, 1, 0, 0, 1, 0};
        run.fake.send(BSX_EVENT_KEY, &key); run.fake.frame(3);
        CHECK(run.game.live() == 0);
        HostTestAccess::expire_timers(*run.host, "combat_hold_probe"); run.fake.frame(4); run.fake.frame(5);
        CHECK(run.fake.logged("combat_hold_probe: off: clock unavailable: synthetic clock failure"));
    }
    {   // If status reporting cannot be scheduled, setup removes the rule.
        gap::Run run(root / "timer_failure", "combat_hold_probe");
        const auto path = run.dir / "combat_hold_probe" / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(path, "bsx.after = function() error('synthetic timer failure') end\n" + source);
        approve_native(run.fake, run.dir, "combat_hold_probe");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.game.live() == 0 && run.fake.logged("combat_hold_probe: off: timer unavailable"));
    }
}

// Deterministic scheduling of the individual field accesses made by two
// writers. The real interpreter releases the table try-lock after each field,
// so this is a legal interleaving of two three-field rules on the same key.
void keyed_row_atomicity_test() {
    using namespace rule_tests;
    auto cells = std::make_shared<rules::Cells>();
    rules::Rule ax, ay, az, bx, by, bz, read;
    compile(ax, {{"#0[rcx].0.u64", rules::Op::set, 1}});
    compile(ay, {{"#0[rcx].1.u64", rules::Op::set, 2}});
    compile(az, {{"#0[rcx].2.u64", rules::Op::set, 3}});
    compile(bx, {{"#0[rcx].0.u64", rules::Op::set, 10}});
    compile(by, {{"#0[rcx].1.u64", rules::Op::set, 20}});
    compile(bz, {{"#0[rcx].2.u64", rules::Op::set, 30}});
    compile(read, {{"rax", rules::Op::set, 0}, {"rdx", rules::Op::set, 0}, {"r8", rules::Op::set, 0}});
    from(read.actions[0], "#0[rcx].0.u64");
    from(read.actions[1], "#0[rcx].1.u64");
    from(read.actions[2], "#0[rcx].2.u64");
    for (auto* rule : {&ax, &ay, &az, &bx, &by, &bz, &read}) rule->cells = cells;
    rules::Context c{}; c.rcx = 42;
    apply(ax, c); apply(bx, c); apply(by, c); apply(bz, c); apply(ay, c); apply(az, c);
    apply(read, c);
    CHECK(c.rax == 10 && c.rdx == 2 && c.r8 == 3);  // neither writer's tuple
}

// Pass-5 feasibility checks. These synthetic objects are not game contracts:
// exercise what a claim and a scoped buffer actually guarantee before a recipe
// is allowed to mutate a game's component or part list.
void pass5_claim_and_buffer_limits_test() {
    using namespace rule_tests;
    auto cells = std::make_shared<rules::Cells>();
    rules::Rule claim;
    compile(claim, {{"#0[rcx].0.u32", rules::Op::set, 1}, {"eax", rules::Op::set, 1}});
    claim.cells = cells;
    auto& absent = claim.conditions[claim.condition_count++];
    CHECK(rules::parse_operand("#0[rcx].0", true, absent.operand).empty());
    CHECK(rules::parse_cmp("absent", absent.cmp).empty());
    std::atomic<unsigned> winners{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 16; ++i) threads.emplace_back([&] {
        rules::Context c{}; c.rcx = 1; apply(claim, c);
        if (c.rax == 1) winners.fetch_add(1);
    });
    for (auto& thread : threads) thread.join();
    CHECK(winners.load() == 1); // busy or present callers do not claim it
    rules::Context c{}; c.rcx = 1; apply(claim, c); CHECK(c.rax == 0);
    for (std::uint64_t key = 2; key <= 65; ++key) {
        c = {}; c.rcx = key; apply(claim, c); CHECK(c.rax == 1);
    }
    c = {}; c.rcx = 1; apply(claim, c); CHECK(c.rax == 1); // LRU evicted it

    // A top-level each precedes set. If a walk stops after changing its first
    // row, a trailing claim is never stored and a retry changes that row again.
    std::uint32_t first = 10, last = 20;
    std::uintptr_t walk[] = {reinterpret_cast<std::uintptr_t>(&first), 0,
                             reinterpret_cast<std::uintptr_t>(&last)};
    rules::Rule trailing;
    compile(trailing, {{"[[@+0]+0].u32", rules::Op::add, 1}, {"#0[rcx].0.u32", rules::Op::set, 1}});
    trailing.cells = std::make_shared<rules::Cells>(); trailing.stop_on_failure = true;
    trailing.each_count = 1; trailing.each_stride = 8; trailing.each_max = 3;
    CHECK(rules::parse_operand("rdx", true, trailing.each_list).empty());
    CHECK(rules::parse_operand("r8", true, trailing.each_size).empty());
    auto& missing = trailing.conditions[trailing.condition_count++];
    CHECK(rules::parse_operand("#0[rcx].0", true, missing.operand).empty());
    CHECK(rules::parse_cmp("absent", missing.cmp).empty());
    rules::Context retry{}; retry.rcx = 77; retry.rdx = reinterpret_cast<std::uintptr_t>(walk); retry.r8 = 3;
    apply(trailing, retry); CHECK(first == 11 && last == 20);
    apply(trailing, retry); CHECK(first == 12 && last == 20);

    // An after rule's each walk is a return-phase walk, not a before walk.
    std::uint32_t list[] = {1, 2};
    rules::Rule timing;
    compile(timing, {{"%0.u32", rules::Op::set, 0}, {"[@+0].u32", rules::Op::add, 10}});
    timing.after = true; timing.before_count = 1; timing.each_count = 1;
    timing.each_stride = 4; timing.each_max = 2;
    CHECK(rules::parse_operand("rcx", true, timing.each_list).empty());
    CHECK(rules::parse_operand("rdx", true, timing.each_size).empty());
    rules::AfterFrame tf{}; tf.rcx = reinterpret_cast<std::uintptr_t>(list); tf.rdx = 2;
    rules::bsx_rules_after_entry(&timing, &tf, 0);
    CHECK(list[0] == 1 && list[1] == 2);
    rules::bsx_rules_after_return(&timing, &tf, 0);
    CHECK(list[0] == 11 && list[1] == 12);

    // One pointer (8) plus one saved dword and padding (8) uses 16 bytes.
    // Thus all 128 records fit exactly; a middle-site walk can populate them.
    struct Part { std::uint32_t value; } parts[128]{};
    std::uintptr_t pointers[128]{};
    for (unsigned i = 0; i < 128; ++i) { parts[i].value = i + 100; pointers[i] = reinterpret_cast<std::uintptr_t>(&parts[i]); }
    alignas(8) std::uint8_t buffer[rules::call_buffer_size]{};
    auto scoped_cells = std::make_shared<rules::Cells>();
    rules::Rule outer;
    compile(outer, {{"%0.u64", rules::Op::set, 0},
                    {"%7.u64", rules::Op::set, 0}, {"rax:u", rules::Op::set, 0},
                    {"rax:u", rules::Op::set, 0}, {"[rax+0].u32", rules::Op::cas, 0},
                    {"rax:u", rules::Op::set, 0}});
    outer.after = outer.context = outer.buffer = true; outer.before_count = 1;
    outer.each_count = 5; outer.each_stride = 16; outer.each_max = 128; outer.cells = scoped_cells;
    CHECK(rules::parse_operand("buf", true, outer.each_list).empty());
    CHECK(rules::parse_operand("%1.u64", true, outer.each_size).empty());
    from(outer.actions[1], "rax:u"); from(outer.actions[3], "[@+0].u64");
    from(outer.actions[4], "[@+8].u32"); outer.actions[4].expected.value = 33;
    from(outer.actions[5], "%7.u64");
    rules::Rule mid;
    compile(mid, {{"buf[%%0].u64", rules::Op::set, 0}, {"buf[%%0+8].u32", rules::Op::set, 0},
                  {"[[@+0]+0].u32", rules::Op::cas, 33}, {"%%0.u64", rules::Op::add, 16},
                  {"%%1.u64", rules::Op::add, 1}});
    mid.cells = scoped_cells; mid.each_count = 5; mid.each_stride = 8; mid.each_max = 128; mid.stop_on_failure = true;
    from(mid.actions[0], "[@+0].u64"); from(mid.actions[1], "[[@+0]+0].u32");
    CHECK(rules::parse_operand("buf[%%0+8].u32", true, mid.actions[2].expected.source).empty());
    mid.actions[2].expected.from_operand = true;
    CHECK(rules::parse_operand("rcx", true, mid.each_list).empty());
    CHECK(rules::parse_operand("rdx", true, mid.each_size).empty());
    rules::AfterFrame frame{}; frame.buffer = reinterpret_cast<std::uintptr_t>(buffer);
    rules::bsx_rules_after_entry(&outer, &frame, 0);
    rules::Context m{}; m.rcx = reinterpret_cast<std::uintptr_t>(pointers); m.rdx = 128;
    apply(mid, m);
    CHECK(frame.temps[0] == 2048 && frame.temps[1] == 128 && parts[127].value == 33);
    parts[37].value = 999; // another writer won; the conditional restore leaves it alone
    frame.rax = 0x123456789abcdef0ULL;
    rules::bsx_rules_after_return(&outer, &frame, 0);
    CHECK(frame.rax == 0x123456789abcdef0ULL && parts[0].value == 100 && parts[127].value == 227);
    CHECK(parts[37].value == 999 && rules::live_calls(scoped_cells.get()) == 0);

    // A failed second read stops the entry walk. Only the first successful
    // write was recorded and is restored on an ordinary return.
    const auto saved_pointer = pointers[1]; pointers[1] = 0;
    rules::AfterFrame partial{}; partial.buffer = reinterpret_cast<std::uintptr_t>(buffer);
    rules::bsx_rules_after_entry(&outer, &partial, 0);
    m.rdx = 3; apply(mid, m);
    CHECK(partial.temps[1] == 1 && parts[0].value == 33 && parts[2].value == 102);
    rules::bsx_rules_after_return(&outer, &partial, 0);
    CHECK(parts[0].value == 100 && parts[2].value == 102);
    pointers[1] = saved_pointer;

    rules::AfterFrame exceptional{}; exceptional.buffer = reinterpret_cast<std::uintptr_t>(buffer);
    rules::bsx_rules_after_entry(&outer, &exceptional, 0);
    m.rdx = 1; apply(mid, m); CHECK(parts[0].value == 33);
    struct Record { std::uint32_t code, flags; } unwind{0, 2};
    void* slot[2] = {&exceptional, nullptr};
    rules::bsx_rules_after_unwind(&unwind, &slot[1], nullptr, nullptr);
    CHECK(rules::live_calls(scoped_cells.get()) == 0 && parts[0].value == 33); // no restore on unwind
}

void mobility_elapsed_wrap_test() {
    using namespace rule_tests;
    rules::Rule r;
    compile(r, {{"%0.i64", rules::Op::set, 0}, {"%0.i64", rules::Op::bit_and, 4294967295.0},
                {"%0.i64", rules::Op::sub, 0}, {"%0.i64", rules::Op::bit_and, 4294967295.0},
                {"rax", rules::Op::set, 0}});
    from(r.actions[0], "tick"); from(r.actions[2], "edx:u"); from(r.actions[4], "%0.i64");
    rules::set_tick_source(&gap::combat_probe_clock);
    gap::combat_probe_tick = 0x100000010ULL;
    rules::Context c{}; c.rdx = 0xfffffff0u;
    apply(r, c);
    rules::set_tick_source(nullptr);
    CHECK(c.rax == 32);  // 32-bit 0x10 - 0xfffffff0 modulo 2^32
}

void reload_predicate_limits_test(const fs::path& root) {
    using namespace rule_tests;
    // `contains` stops at the first match, so a match near the start holds even
    // when no NUL appears in the 256-byte window (as the mod's own search does).
    char name[rules::max_scan]{}; std::memset(name, 'x', sizeof name);
    std::memcpy(name + 3, "_reload_", 8);
    rules::Rule r; compile(r, {{"eax", rules::Op::set, 1}});
    auto& condition = r.conditions[r.condition_count++];
    CHECK(rules::parse_operand("[rcx].str", true, condition.operand).empty());
    condition.cmp = rules::Cmp::contains;
    std::memcpy(condition.text.data(), "_reload_", 8); condition.text_size = 8;
    rules::Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(name);
    apply(r, c); CHECK(c.rax == 1);
    name[191] = 0; c.rax = 0; apply(r, c); CHECK(c.rax == 1);
    // `.str8` reads at most 8 bytes: the match ending at byte 11 is outside it.
    CHECK(rules::parse_operand("[rcx].str8", true, condition.operand).empty() && condition.operand.scan == 8);
    c.rax = 0; apply(r, c); CHECK(c.rax == 0);
    CHECK(rules::parse_operand("[rcx].str11", true, condition.operand).empty());
    c.rax = 0; apply(r, c); CHECK(c.rax == 1);
    rules::Operand bad; CHECK(!rules::parse_operand("[rcx].str300", true, bad).empty() && !rules::parse_operand("[rcx].str0", true, bad).empty());

    // Check steps and when conditions use the same pool, not 32 each.
    script(root, "predicate_limit", R"lua(
        local when, steps = {}, {}
        for i = 1, 20 do when[i] = {'eax', '==', 0} end
        for i = 1, 13 do steps[i] = {'eax', '==', 0} end
        local r, why = cdal.rule('Test::Code', {when = when, set = steps})
        assert(r == nil and string.find(why, 'at most 32 conditions', 1, true), tostring(why))
        bsx.log('predicate limit checked')
    )lua", R"json({"name":"Predicate Limit","version":"1","lua_api":3,"native":true,"needs_ids":["Test::Code"]})json");
    Fake fake; RuleExampleHost game; game.bytes["Test::Code"] = {0x90, 0x90, 0x90, 0x90, 0x90};
    approve_native(fake, root, "predicate_limit");
    Host host(fake.api, root, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
    CHECK(fake.logged("predicate limit checked") && game.installed.empty());
}

void menu_instant_smoothing_example(const fs::path& root) {
    gap::Run run(root / "on", "menu_instant_smoothing", "[MenuInstantSmoothing]\nEnabled=1\n");
    run.game.bytes["FrameTimer::MenuTimeScaleSample"] = hex_bytes("C5 78 28 C0 C5 FA 10 B3 A4 03 03 00 C5 F8 2E C6");
    run.game.offsets["UiControlManager::SmoothedMenuTimeScale"] = 0x3A4;
    run.start();
    CHECK(run.fake.logged("menu_instant_smoothing: on"));
    auto& r = run.rule(0);
    CHECK(r.enabled && run.game.installed[0].owner == "Menu Instant Smoothing");
    std::vector<std::uint8_t> manager(0x400);
    const float old_value = 0.25f; std::memcpy(manager.data() + 0x3A4, &old_value, 4);
    rules::Context c{}; c.rbx = reinterpret_cast<std::uintptr_t>(manager.data()); c.xmm[0].f32[0] = 1;
    rules::apply(r, c);
    float now = 0; std::memcpy(&now, manager.data() + 0x3A4, 4); CHECK(now == 1 && c.xmm[0].f32[0] == 1);
    CHECK(run.keys.key == VK_NUMPAD4 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
    run.keys.press(); run.fake.frame(2); CHECK(run.fake.logged("menu_instant_smoothing: off") && !r.enabled);
    gap::Run missing(root / "missing", "menu_instant_smoothing");
    missing.game.bytes["FrameTimer::MenuTimeScaleSample"] = run.game.bytes["FrameTimer::MenuTimeScaleSample"];
    missing.start();
    CHECK(missing.fake.logged("menu_instant_smoothing: off: unresolved") && missing.game.installed.empty());
    gap::Run latest(root / "latest_206", "menu_instant_smoothing", "[MenuInstantSmoothing]\nEnabled=1\n");
    latest.game.bytes["FrameTimer::MenuTimeScaleSample"] =
        hex_bytes("C5 F8 28 F8 C5 FA 10 B3 A4 03 03 00 C4 41 18 57 E4 C5 F8 2E C6");
    latest.game.offsets["UiControlManager::SmoothedMenuTimeScale"] = 0x3A4;
    latest.start();
    CHECK(latest.fake.logged("menu_instant_smoothing: on") && latest.game.live() == 1);
    // From game 2.07 (1.0.0.3999) on the place has a new ID, and the old one has no value.
    gap::Run moved(root / "game_207", "menu_instant_smoothing", "[MenuInstantSmoothing]\nEnabled=1\n");
    moved.game.bytes["FrameTimer::MenuTimeScaleReturn"] =
        hex_bytes("C5 78 28 C0 C5 FA 10 B3 80 13 03 00 C4 41 18 57 E4 C5 F8 2E C6");
    moved.game.offsets["UiControlManager::SmoothedMenuTimeScale"] = 0x31380;
    moved.start(true);
    CHECK(moved.fake.logged("menu_instant_smoothing: on") && moved.game.live() == 1);
    CHECK(moved.game.installed[0].name == "FrameTimer::MenuTimeScaleReturn");
    // A build with neither names the new ID, the one to look for.
    gap::Run neither(root / "neither", "menu_instant_smoothing");
    neither.game.offsets["UiControlManager::SmoothedMenuTimeScale"] = 0x31380;
    neither.start(true, false);
    CHECK(neither.fake.logged("needs FrameTimer::MenuTimeScaleReturn") && neither.game.installed.empty());
}

void slow_motion_ramp_example(const fs::path& root) {
    const auto store = hex_bytes("C5 FA 11 83 2C 0C 00 00 C5 F8 28 D6");
    {   // Zero easing: the cap changes at once in both directions.
        gap::Run run(root / "instant", "slow_motion_ramp", "[SlowMotionRamp]\nScale=0.4\nEaseInMs=0\nEaseOutMs=0\nEnabled=1\n");
        run.game.bytes["FrameTimer::PrimaryScaleStore"] = store; run.start();
        CHECK(run.fake.logged("slow_motion_ramp: ready: Ctrl+Shift+Numpad5 toggles"));
        auto& r = run.rule(0);
        CHECK(r.enabled && run.game.installed[0].owner == "Slow Motion Ramp");
        rules::Context c{}; c.xmm[0].f32[0] = 1; rules::apply(r, c); CHECK(c.xmm[0].f32[0] == 0.4f);
        c.xmm[0].f32[0] = 0.25f; rules::apply(r, c); CHECK(c.xmm[0].f32[0] == 0.25f);  // a lower game value stays
        CHECK(run.keys.key == VK_NUMPAD5 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("slow_motion_ramp: easing out") && !r.enabled);
        run.keys.press(); run.fake.frame(3);
        CHECK(run.fake.logged("slow_motion_ramp: easing in") && r.enabled);
    }
    {   // Default: paused until the hotkey, no game value changed.
        gap::Run run(root / "default", "slow_motion_ramp");
        run.game.bytes["FrameTimer::PrimaryScaleStore"] = store; run.start();
        CHECK(run.game.live() == 1 && !run.rule(0).enabled);
    }
    {
        gap::Run run(root / "range", "slow_motion_ramp", "[SlowMotionRamp]\nScale=1\n");
        run.game.bytes["FrameTimer::PrimaryScaleStore"] = store; run.start();
        CHECK(run.fake.logged("slow_motion_ramp: off: Scale must be 0.05 to 0.98") && run.game.installed.empty());
    }
}

void skill_cap_rule_example(const fs::path& root) {
    const char* site = "SubLevelDefinition::MaximumComparison";
    {
        gap::Run run(root / "later", "skill_cap_rule", "[SkillCap]\nEnabled=1\nMaximum=999\n");
        run.game.bytes[site] = hex_bytes("3B 70 28 0F 8D C0 00 00 00");
        run.game.offsets["SubLevelDefinition::MaximumLevel"] = 0x28;
        run.start();
        CHECK(run.fake.logged("skill_cap_rule: on: shared skill definitions may be changed"));
        auto& r = run.rule(0);
        std::int32_t row[16]{}; row[10] = 500;  // +0x28
        rules::Context c{}; c.rax = reinterpret_cast<std::uintptr_t>(row); c.rbx = 21;
        rules::apply(r, c); CHECK(row[10] == 999);
        row[10] = 500; c.rbx = 19; rules::apply(r, c); CHECK(row[10] == 500);  // another kind of level
        c.rbx = 20; row[10] = 600; rules::apply(r, c); CHECK(row[10] == 600);  // already above the vanilla cap
        CHECK(run.keys.key == VK_NUMPAD8);
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("skill_cap_rule: off: previously changed definitions remain") && !r.enabled);
    }
    {   // 2976 keeps the maximum at +0x18 behind another jump.
        gap::Run run(root / "2976", "skill_cap_rule");
        run.game.bytes[site] = hex_bytes("3B 70 18 0F 8D CD 00 00 00");
        run.game.offsets["SubLevelDefinition::MaximumLevel"] = 0x18;
        run.start();
        CHECK(run.fake.logged("skill_cap_rule: off: ctrl+shift+numpad8 enables the skill cap rule"));
        CHECK(run.game.live() == 1 && !run.rule(0).enabled);
    }
    {   // 2.06 moves MaximumLevel to +0x24 via rcx and ordinal in r14d.
        gap::Run run(root / "206", "skill_cap_rule", "[SkillCap]\nEnabled=1\nMaximum=999\n");
        run.game.bytes[site] = hex_bytes("3B 71 24 0F 8D E1 00 00 00");
        run.game.offsets["SubLevelDefinition::MaximumLevel"] = 0x24;
        run.start();
        CHECK(run.fake.logged("skill_cap_rule: on: shared skill definitions may be changed"));
        auto& r = run.rule(0);
        std::int32_t row[16]{}; row[9] = 500;  // +0x24
        rules::Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(row); c.r14 = 21;
        rules::apply(r, c); CHECK(row[9] == 999);
    }
    {
        gap::Run run(root / "offset", "skill_cap_rule");
        run.game.bytes[site] = hex_bytes("3B 70 28 0F 8D C0 00 00 00");
        run.game.offsets["SubLevelDefinition::MaximumLevel"] = 0x30;
        run.start();
        CHECK(run.fake.logged("skill_cap_rule: off: unexpected maximum offset 48") && run.game.installed.empty());
    }
}

void catch_types_example(const fs::path& root) {
    const auto site = hex_bytes("48 8D 95 D0 01 00 00 48 8D 8D B0 00 00 00");
    gap::Run run(root / "on", "catch_types", "[Catch]\nBugs=5\nFish=9\nEnabled=true\n");
    run.game.bytes["LootCatch::QuantityReady"] = site; run.start();
    CHECK(run.fake.logged("catch types: on"));
    CHECK(run.game.live() == 6 && run.game.installed[0].owner == "Catch type rates");
    CHECK(run.keys.key == VK_F4 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
    std::uint8_t kind[4]{}; std::uint8_t actor[0x90]{}; std::uint8_t klass[0x60]{};
    const auto kind_at = reinterpret_cast<std::uintptr_t>(kind); std::memcpy(actor + 0x88, &kind_at, sizeof kind_at);
    auto catch_amount = [&](std::uint8_t type, std::uint8_t cls) {
        kind[1] = type; klass[0x5a] = cls;
        rules::Context c{}; c.r15 = reinterpret_cast<std::uintptr_t>(actor); c.rax = reinterpret_cast<std::uintptr_t>(klass); c.r8 = 1;
        for (auto& i : run.game.installed) rules::apply(*i.rule, c);
        return c.r8;
    };
    CHECK(catch_amount(3, 0x80) == 5 && catch_amount(6, 0x80) == 5);   // bugs
    CHECK(catch_amount(6, 0x23) == 9 && catch_amount(6, 0x83) == 9);   // fish
    CHECK(catch_amount(6, 0x24) == 1 && catch_amount(2, 0x80) == 1);   // anything else
    std::memset(actor + 0x88, 0, 8); CHECK(catch_amount(3, 0x80) == 1);  // no type record: unchanged
    run.keys.press(); run.fake.frame(2); CHECK(run.fake.logged("catch types: off"));
    gap::Run bad(root / "range", "catch_types", "[Catch]\nBugs=0\n");
    bad.game.bytes["LootCatch::QuantityReady"] = site; bad.start();
    CHECK(bad.fake.logged("catch types: off: Bugs and Fish must be whole numbers from 1 to 100") && bad.game.installed.empty());
}

void pet_loose_toggle_example(const fs::path& root) {
    gap::Run run(root / "on", "pet_loose_toggle");
    run.game.bytes["ConditionData_IsPetLooting::Evaluate"] = hex_bytes("48 89 5C 24 08 48 89 74 24 18 48 89 7C 24 20");
    run.start();
    CHECK(run.fake.logged("pet loose loot: off; ctrl+alt+f5 toggles the loose-item condition"));
    auto& r = run.rule(0);
    CHECK(!r.enabled && r.returns && run.game.installed[0].owner == "Pet loose loot toggle");
    run.keys.press(); run.fake.frame(2);
    CHECK(run.fake.logged("pet loose loot: on: the loose-item condition returns 1 globally") && r.enabled);
    rules::Context c{}; c.rax = 0xFFFF'FFFF'0000'0002ull; rules::apply(r, c);
    CHECK(static_cast<std::uint32_t>(c.rax) == 1 && c.rip == 0x1234);
    run.keys.press(); run.fake.frame(3); CHECK(example_log_count(run.fake, "pet loose loot: off") == 2 && !r.enabled);
    run.host.reset(); CHECK(run.game.live() == 0);
}

// p2-g2 (gap pass 2)
// A small, owned stand-in for the game's cached interaction table. Pointers
// and strings remain live for the whole test; there are no game calls.
struct PetBodyTable {
    std::array<std::uint8_t, 0x70> manager{};
    std::array<std::uint8_t, 0x20> first{}, second{};
    std::array<std::uintptr_t, 2> rows{};
    std::uintptr_t type = 0, root = 0, first_name = 0, second_name = 0;
    std::uint8_t type_token{};
    std::uint32_t clock = 1000;
    void attach(gap::Run& run, bool old, bool stored = true, bool matched = true) {
        // The host tests do not load cdal.dll. Replace only ffi.load in this
        // copied script to model the CDAL build API; all rule/memory work
        // below still runs through the real host and rule interpreter.
        const auto source = run.dir / "pet_body_toggle" / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        const std::string shim = std::string(R"lua(
local test_ffi = require("ffi")
local real_load = test_ffi.load
test_ffi.load = function(name)
    if name ~= "cdal.dll" then return real_load(name) end
    return {
        cdal_build_matched = function() return )lua") + (matched ? "1" : "0") + R"lua( end,
        cdal_id_by_name = function(name)
            return name == "DefinitionRow::InternalName" and 2 or 1
        end,
        cdal_build_supports = function(id, checked)
            return id == 2 and )lua" + (stored ? "1" : "0") + R"lua( or 1
        end,
    }
end
)lua";
        // Give the copied script a controllable clock so rate limiting can be
        // exercised without delaying the test or changing the example source.
        const std::string clock_shim =
            "local test_clock = require('ffi').cast('const unsigned int*', " +
            std::to_string(reinterpret_cast<std::uintptr_t>(&clock)) + ")\n" +
            "os.time = function() return tonumber(test_clock[0]) end\n";
        put(source, clock_shim + shim + script);
        approve_native(run.fake, run.dir, "pet_body_toggle");
        const std::size_t name_offset = old ? 8 : 0;
        type = reinterpret_cast<std::uintptr_t>(&type_token);
        root = reinterpret_cast<std::uintptr_t>(manager.data());
        first_name = reinterpret_cast<std::uintptr_t>("Dead_Loot_Pet_extra");
        second_name = reinterpret_cast<std::uintptr_t>("Dead_Loot_Pet");
        auto first_holder = reinterpret_cast<std::uintptr_t>(&first_name);
        auto second_holder = reinterpret_cast<std::uintptr_t>(&second_name);
        std::memcpy(first.data() + name_offset, &first_holder, 8);
        std::memcpy(second.data() + name_offset, &second_holder, 8);
        rows[0] = reinterpret_cast<std::uintptr_t>(first.data());
        rows[1] = reinterpret_cast<std::uintptr_t>(second.data());
        const auto cache = reinterpret_cast<std::uintptr_t>(rows.data());
        const std::uint32_t capacity = 2;
        std::memcpy(manager.data(), &type, 8);
        std::memcpy(manager.data() + 8, &capacity, 4);
        std::memcpy(manager.data() + 0x58, &cache, 8);
        run.game.data["InteractionInfoManager::sInstance"] = reinterpret_cast<std::uintptr_t>(&root);
        run.game.data["pa::InteractionInfoManager::vftable"] = type;
        run.game.offsets["DefinitionTable::Capacity"] = 8;
        run.game.offsets["DefinitionTable::CachedRows"] = 0x58;
        run.game.offsets["DefinitionRow::InternalName"] = name_offset;
        run.game.bytes["ConditionData_HasInteraction::Evaluate"] = hex_bytes(old
            ? "48 89 5C 24 08 48 89 74 24 18 57 48 81 EC D0 05 00 00"
            : "48 89 5C 24 08 57 48 81 EC C0 06 00 00 48 8B F9");
    }
};

void pet_body_toggle_example(const fs::path& root) {
    for (bool old : {false, true}) {
        gap::Run run(root / (old ? "old" : "later"), "pet_body_toggle",
                     "[PetBodyLoot]\nRowsPerFrame=1\n");
        PetBodyTable table; table.attach(run, old); run.start();
        CHECK(run.game.live() == 1 && !run.rule(0).enabled);
        CHECK(run.keys.key == VK_F8 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        CHECK(run.fake.logged("pet body loot: off; ctrl+alt+f8 enables the body-loot switch"));
        run.keys.press(); run.fake.frame(2);
        CHECK(!run.rule(0).enabled); // a name with an extra suffix must not match
        run.fake.frame(3);
        CHECK(run.rule(0).enabled && !run.fake.logged("pet body loot: on: the named body condition returns 1 globally"));
        CHECK(example_log_count(run.fake, "pet body loot:") == 1); // state logs are coalesced
        table.clock += 11; run.fake.frame(4);
        CHECK(run.fake.logged("pet body loot: on: the named body condition returns 1 globally"));
        std::array<std::uint8_t, 0x20> condition{};
        auto apply = [&](std::uint16_t ordinal) {
            std::memcpy(condition.data() + 0x18, &ordinal, 2);
            rules::Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(condition.data()); c.rax = 77;
            rules::apply(run.rule(0), c);
            return std::pair{c.rax, c.rip};
        };
        CHECK(apply(1).first == 1 && apply(1).second == 0x1234);
        CHECK(apply(0).first == 77 && apply(0).second == 0);
        // A changed name must suspend the rule; a newly valid row is found again.
        table.second_name = reinterpret_cast<std::uintptr_t>("Dead_Loot_Pet_suffix");
        run.fake.frame(5); CHECK(!run.rule(0).enabled);
        table.first_name = reinterpret_cast<std::uintptr_t>("Dead_Loot_Pet");
        run.fake.frame(6); run.fake.frame(7);
        CHECK(run.rule(0).enabled && apply(0).first == 1 && apply(1).first == 77);
        const std::uintptr_t wrong_type = 0;
        std::memcpy(table.manager.data(), &wrong_type, 8);
        run.fake.frame(8); CHECK(!run.rule(0).enabled);
        std::memcpy(table.manager.data(), &table.type, 8);
        run.fake.frame(9); run.fake.frame(10); CHECK(run.rule(0).enabled);
        run.keys.press(); run.fake.frame(11); CHECK(!run.rule(0).enabled);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "changed", "pet_body_toggle");
        PetBodyTable table; table.attach(run, false);
        run.game.bytes["ConditionData_HasInteraction::Evaluate"][0] = 0x90;
        run.start();
        CHECK(run.fake.logged("pet body loot: off: ConditionData_HasInteraction::Evaluate:"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "badread", "pet_body_toggle");
        PetBodyTable table; table.attach(run, false); run.start();
        table.root = 1; // unreadable manager; the installed rule must be removed
        run.keys.press(); run.fake.frame(2);
        CHECK(run.game.live() == 0);
        table.clock += 11; run.fake.frame(3); // the queued error is still reported
        CHECK(run.fake.logged("pet body loot: off: manager vtable:"));
    }
    {
        gap::Run run(root / "invalid", "pet_body_toggle", "[PetBodyLoot]\nRowsPerFrame=65\n");
        PetBodyTable table; table.attach(run, false); run.start();
        CHECK(run.fake.logged("pet body loot: off: RowsPerFrame must be 1 to 64"));
        CHECK(run.game.installed.empty());
    }
    {
        gap::Run run(root / "hotkey", "pet_body_toggle");
        PetBodyTable table; table.attach(run, false);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE);
        run.start();
        CHECK(run.fake.logged("pet body loot: off: hotkey unavailable:"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "scanned_offset", "pet_body_toggle");
        PetBodyTable table; table.attach(run, false, false); run.start();
        CHECK(run.fake.logged("no stored build value for DefinitionRow::InternalName"));
        CHECK(run.fake.logged("requires flat cached rows"));
        CHECK(run.game.installed.empty());
    }
    {
        gap::Run run(root / "unmatched", "pet_body_toggle");
        PetBodyTable table; table.attach(run, false, true, false); run.start();
        CHECK(run.fake.logged("no exact game build match"));
        CHECK(run.game.installed.empty());
    }
}

// p2-g4 (gap pass 2)
void item_gain_factor_example(const fs::path& root) {
    const char* site = "ItemValue::AdjustAmount";
    const auto entry = hex_bytes("40 53 48 83 EC 50 48 B8 00 00 00 00 00 00 00 80");
    {
        gap::Run run(root / "normal", "item_gain_factor", "[ItemGainFactor]\nFactor=2.5\n");
        run.game.bytes[site] = entry;
        run.start();
        CHECK(run.fake.logged("item_gain_factor: off; ctrl+alt+f11"));
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Item Gain Factor");
        auto& rule = run.rule(0);
        CHECK(!rule.enabled && rule.condition_count == 2 && rule.action_count == 1);
        CHECK(run.keys.key == VK_F11 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        rules::Context c{}; c.r8 = 4;
        rules::apply(rule, c); CHECK(c.r8 == 4 && rule.hits == 0);
        run.keys.press(); run.fake.frame(2); CHECK(rule.enabled);
        rules::apply(rule, c); CHECK(c.r8 == 10 && rule.hits == 1);
        c.r8 = static_cast<std::uintptr_t>(static_cast<std::int64_t>(-3));
        rules::apply(rule, c); CHECK(static_cast<std::int64_t>(c.r8) == -3 && rule.hits == 1);
        c.r8 = 0; rules::apply(rule, c); CHECK(c.r8 == 0 && rule.hits == 1);
        c.r8 = 1'000'000'001; rules::apply(rule, c); CHECK(c.r8 == 1'000'000'001 && rule.hits == 1);
        HostTestAccess::expire_timers(*run.host, "item_gain_factor"); run.fake.frame(3); run.fake.frame(4);
        CHECK(example_log_count(run.fake, "item_gain_factor: rule hits: 1") == 1);
        run.keys.press(); run.fake.frame(5); CHECK(!rule.enabled);
        c.r8 = 4; rules::apply(rule, c); CHECK(c.r8 == 4 && rule.hits == 1);
        HostTestAccess::expire_timers(*run.host, "item_gain_factor"); run.fake.frame(6); run.fake.frame(7);
        CHECK(example_log_count(run.fake, "item_gain_factor: rule hits: 1") == 1);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "changed", "item_gain_factor");
        run.game.bytes[site] = entry; run.game.bytes[site][0] = 0x90;
        run.start();
        CHECK(run.fake.logged("item_gain_factor: off: ItemValue::AdjustAmount:"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "missing", "item_gain_factor");
        run.start();
        CHECK(run.fake.logged("item_gain_factor: off: ItemValue::AdjustAmount: unresolved"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "bad_factor", "item_gain_factor", "[ItemGainFactor]\nFactor=101\n");
        run.game.bytes[site] = entry; run.start();
        CHECK(run.fake.logged("item_gain_factor: off: Factor must be between 0 and 100"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "bad_hotkey", "item_gain_factor", "[ItemGainFactor]\nHotkey=not-a-hotkey\n");
        run.game.bytes[site] = entry; run.start();
        CHECK(run.fake.logged("item_gain_factor: off: hotkey unavailable:"));
        CHECK(run.game.installed.size() == 1 && run.game.live() == 0);
    }
}

// p2-g5 (gap pass 2)
namespace gap {
std::uint64_t palm_us = 1'000'000;
std::uint64_t palm_ms = 0;
std::uint64_t palm_microseconds() noexcept { return palm_us; }
std::uint64_t palm_milliseconds() noexcept { return palm_ms; }
}

void palm_boost_example(const fs::path& root) {
    const char* site = "PhysicsBody::IntegratePosition_Delta";
    const auto original = hex_bytes("41 0F 58 45 00 41 0F 11 45 00");
    {
        gap::Run run(root / "on", "palm_boost", "[PalmBoost]\nWindowMs=5000\nTriggerCooldownMs=0\n");
        run.game.bytes[site] = original; run.start();
        CHECK(run.fake.logged("palm_boost: paused; ctrl+shift+numpad3 starts a boost window"));
        CHECK(run.game.live() == 2 && run.game.installed[0].owner == "Palm Boost");
        auto& change = run.rule(0); auto& clock = run.rule(1);
        CHECK(!change.enabled && !clock.enabled && change.cells == clock.cells);
        CHECK(run.keys.key == VK_NUMPAD3 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        run.keys.press(); run.fake.frame(2);
        CHECK(run.fake.logged("palm_boost: boost window started") && change.enabled && clock.enabled);
        gap::palm_ms = GetTickCount64(); gap::palm_us = 1'000'000;
        rules::set_tick_source(&gap::palm_milliseconds);
        rules::set_microsecond_source(&gap::palm_microseconds);
        rules::Context c{}; c.r13 = 0x100000; c.xmm[0].f32[1] = -3; c.xmm[0].f32[2] = 7;
        auto step = [&] { rules::apply(change, c); rules::apply(clock, c); };
        c.r13 = 0; step(); CHECK(clock.hits == 0 && c.xmm[0].f32[1] == -3);
        c.r13 = 0x100000;
        step(); CHECK(c.xmm[0].f32[1] == -3 && change.hits == 0); // first call records time
        gap::palm_us += 5; step(); CHECK(c.xmm[0].f32[1] == -3 && change.hits == 0); // under 10 us
        gap::palm_us += 20'000; step(); CHECK(std::abs(c.xmm[0].f32[1] - 0.7f) < 0.00001f);
        CHECK(c.xmm[0].f32[2] == 7 && change.hits == 1);
        gap::palm_us += 100'000; step(); CHECK(std::abs(c.xmm[0].f32[1] - 1.75f) < 0.00001f); // cap 50 ms
        const auto deadline = clock.cells->v[1].load();
        gap::palm_ms = deadline + 1; c.xmm[0].f32[1] = 4; step(); CHECK(c.xmm[0].f32[1] == 4);
        rules::set_tick_source(nullptr); rules::set_microsecond_source(nullptr);
        HostTestAccess::expire_timers(*run.host, "palm_boost"); run.fake.frame(3); run.fake.frame(4);
        CHECK(!change.enabled && !clock.enabled);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "moved", "palm_boost");
        run.game.bytes[site] = original; run.game.bytes[site][1] = 0x90; run.start();
        CHECK(run.fake.logged("palm_boost: off: boost rule: the game's bytes differ from `expect`"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "range", "palm_boost", "[PalmBoost]\nWindowMs=0\n");
        run.game.bytes[site] = original; run.start();
        CHECK(run.fake.logged("palm_boost: off: boost must be") && run.game.live() == 0);
    }
    {   // A second press inside the configured cooldown is ignored.
        gap::Run run(root / "cooldown", "palm_boost", "[PalmBoost]\nTriggerCooldownMs=60000\n");
        run.game.bytes[site] = original; run.start();
        run.keys.press(); run.fake.frame(2); run.keys.press(); run.fake.frame(3);
        CHECK(example_log_count(run.fake, "palm_boost: boost window started") == 1);
    }
    {   // A failed second install must remove the first.
        const auto dir = root / "second"; copy_example(dir, "palm_boost");
        RuleExampleHost game; game.bytes[site] = original;
        Fake fake; ExampleHotkeys keys; keys.attach(fake); approve_native(fake, dir, "palm_boost");
        auto req = game.requirements();
        req.rule = [](void* user, std::string_view name, const std::shared_ptr<rules::Rule>& rule,
                      std::string_view owner, std::string& error) -> std::shared_ptr<void> {
            auto& g = *static_cast<RuleExampleHost*>(user);
            if (!g.installed.empty()) { error = "second hook refused"; return {}; }
            return g.requirements().rule(user, name, rule, owner, error);
        };
        Host host(fake.api, dir, req); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("palm_boost: off: clock rule: second hook refused"));
        CHECK(game.installed.size() == 1 && game.live() == 0);
    }
}

// p2-g6 (gap pass 2)
void legacy_motion_compensation_example(const fs::path& root) {
    const char* site = "PhysicsBody::IntegratePosition_Delta";
    const auto bytes = hex_bytes("41 0F 58 45 00 41 0F 11 45 00");
    {
        gap::Run run(root / "normal", "legacy_motion_compensation");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("legacy_motion_compensation: ready: paused; Ctrl+Shift+Numpad6 toggles x2.500 for all bodies"));
        CHECK(HostTestAccess::timer_between(*run.host, "legacy_motion_compensation", 8000, 10000));
        auto& r = run.rule(0);
        CHECK(!r.enabled && r.action_count == 2 && run.game.installed[0].owner == "Legacy Motion Compensation");
        CHECK(run.keys.key == VK_NUMPAD6 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        rules::Context c{};
        c.xmm[0].f32[0] = 2; c.xmm[0].f32[1] = 3; c.xmm[0].f32[2] = -4; c.xmm[0].f32[3] = 7;
        rules::apply(r, c); CHECK(c.xmm[0].f32[0] == 2 && c.xmm[0].f32[2] == -4 && r.hits == 0);
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        rules::apply(r, c);
        CHECK(c.xmm[0].f32[0] == 5 && c.xmm[0].f32[1] == 3 && c.xmm[0].f32[2] == -10 && c.xmm[0].f32[3] == 7);
        CHECK(r.hits == 1 && !run.fake.logged("legacy_motion_compensation: on;"));
        HostTestAccess::expire_timers(*run.host, "legacy_motion_compensation"); run.fake.frame(3); run.fake.frame(4);
        CHECK(run.fake.logged("legacy_motion_compensation: on; all bodies; executions=1"));
        CHECK(HostTestAccess::timer_between(*run.host, "legacy_motion_compensation", 8000, 10000));
        run.keys.press(); run.fake.frame(5); CHECK(!r.enabled);
        c.xmm[0].f32[0] = 2; c.xmm[0].f32[2] = -4; rules::apply(r, c);
        CHECK(c.xmm[0].f32[0] == 2 && c.xmm[0].f32[2] == -4 && r.hits == 1);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {   // The same formula honors both the configurable strength and cap.
        gap::Run run(root / "cap", "legacy_motion_compensation",
                     "[LegacyMotionCompensation]\nTimeScale=0.1\nStrength=2\nMaxFactor=3\n");
        run.game.bytes[site] = bytes; run.start(); run.keys.press(); run.fake.frame(2);
        rules::Context c{}; c.xmm[0].f32[0] = 2; c.xmm[0].f32[2] = -2;
        rules::apply(run.rule(0), c); CHECK(c.xmm[0].f32[0] == 6 && c.xmm[0].f32[2] == -6);
        c.xmm[0].f32[0] = std::numeric_limits<float>::quiet_NaN(); c.xmm[0].f32[2] = 2;
        rules::apply(run.rule(0), c); CHECK(std::isnan(c.xmm[0].f32[0]) && c.xmm[0].f32[2] == 6);
    }
    {   // Changed bytes or invalid configuration leave no hook installed.
        gap::Run run(root / "moved", "legacy_motion_compensation");
        run.game.bytes[site] = bytes; run.game.bytes[site][0] = 0x90; run.start();
        CHECK(run.fake.logged("legacy_motion_compensation: off: the game's bytes differ from `expect`") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "bad", "legacy_motion_compensation", "[LegacyMotionCompensation]\nTimeScale=0\n");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("legacy_motion_compensation: off: TimeScale must be 0.05 to 1") && run.game.installed.empty());
    }
    {   // If the hotkey service is missing, an installed paused rule is removed.
        const auto dir = root / "no_key"; copy_example(dir, "legacy_motion_compensation");
        RuleExampleHost game; game.bytes[site] = bytes; Fake fake; approve_native(fake, dir, "legacy_motion_compensation");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("legacy_motion_compensation: off: hotkey unavailable:") && game.installed.size() == 1 && game.live() == 0);
    }
}

// p3-c: exercise the example through the host's real rule interpreter. These
// contexts are synthetic and establish no player identity or gameplay result.
void motion_direction_step_example(const fs::path& root) {
    const char* site = "PhysicsBody::IntegratePosition_Delta";
    const auto bytes = hex_bytes("41 0F 58 45 00 41 0F 11 45 00");
    {
        gap::Run run(root / "normal", "motion_direction_step");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("motion_direction_step: ready: paused; Ctrl+Alt+Numpad8"));
        CHECK(run.keys.key == VK_NUMPAD8 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Motion Direction Step");
        auto& r = run.rule(0);
        CHECK(!r.enabled && r.stop_on_failure && r.action_count == 15 && r.check_count == 1);
        rules::Context c{};
        c.xmm[0].f32[0] = 3; c.xmm[0].f32[1] = 9; c.xmm[0].f32[2] = -4; c.xmm[0].f32[3] = 7;
        rules::apply(r, c); CHECK(c.xmm[0].f32[0] == 3 && c.xmm[0].f32[2] == -4 && r.hits == 0);
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        rules::apply(r, c);
        CHECK(std::fabs(c.xmm[0].f32[0] - 0.042f) < 1e-6f);
        CHECK(std::fabs(c.xmm[0].f32[2] + 0.056f) < 1e-6f);
        CHECK(c.xmm[0].f32[1] == 9 && c.xmm[0].f32[3] == 7);
        // Zero, the configured threshold and a non-finite input must not
        // change either lane, including the other finite lane.
        c.xmm[0].f32[0] = 0; c.xmm[0].f32[2] = 0; rules::apply(r, c);
        CHECK(c.xmm[0].f32[0] == 0 && c.xmm[0].f32[2] == 0);
        c.xmm[0].f32[0] = 0.00005f; c.xmm[0].f32[2] = 0; rules::apply(r, c);
        CHECK(c.xmm[0].f32[0] == 0.00005f && c.xmm[0].f32[2] == 0);
        c.xmm[0].f32[0] = 1; c.xmm[0].f32[2] = std::numeric_limits<float>::quiet_NaN(); rules::apply(r, c);
        CHECK(c.xmm[0].f32[0] == 1 && std::isnan(c.xmm[0].f32[2]));
        c.xmm[0].f32[0] = std::numeric_limits<float>::infinity(); c.xmm[0].f32[2] = 2; rules::apply(r, c);
        CHECK(std::isinf(c.xmm[0].f32[0]) && c.xmm[0].f32[2] == 2);
        // An independent call has independent temporary values.
        rules::Context other{}; other.xmm[0].f32[0] = -2; other.xmm[0].f32[2] = 0;
        rules::apply(r, other); CHECK(std::fabs(other.xmm[0].f32[0] + 0.07f) < 1e-6f && other.xmm[0].f32[2] == 0);
        CHECK(r.hits == 6); // counts entries, including failed checks/changes
        CHECK(example_log_count(run.fake, "motion_direction_step:") == 1);
        HostTestAccess::expire_timers(*run.host, "motion_direction_step"); run.fake.frame(3); run.fake.frame(4);
        CHECK(run.fake.logged("motion_direction_step: on; all bodies; rule entries=6"));
        run.keys.press(); run.fake.frame(5); CHECK(!r.enabled);
        other.xmm[0].f32[0] = 3; rules::apply(r, other); CHECK(other.xmm[0].f32[0] == 3 && r.hits == 6);
        run.host.reset(); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    {
        gap::Run run(root / "changed", "motion_direction_step");
        run.game.bytes[site] = bytes; run.game.bytes[site][0] = 0x90; run.start();
        CHECK(run.fake.logged("motion_direction_step: off: the game's bytes differ from `expect`") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "missing", "motion_direction_step"); run.start();
        CHECK(run.fake.logged("motion_direction_step: off: PhysicsBody::IntegratePosition_Delta: unresolved") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "invalid", "motion_direction_step", "[MotionDirectionStep]\nStep=0\n");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("motion_direction_step: off: Step must be greater than 0") && run.game.installed.empty());
    }
    {
        gap::Run run(root / "invalid_minimum", "motion_direction_step", "[MotionDirectionStep]\nMinDelta=0\n");
        run.game.bytes[site] = bytes; run.start();
        CHECK(run.fake.logged("motion_direction_step: off: MinDelta must be") && run.game.installed.empty());
    }
    {
        gap::Run run(root / "no_key", "motion_direction_step");
        run.game.bytes[site] = bytes; run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.fake.logged("motion_direction_step: off: hotkey unavailable:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_timer", "motion_direction_step");
        run.game.bytes[site] = bytes;
        const auto source = run.dir / "motion_direction_step" / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(source, "bsx.after = function(...) error('synthetic timer failure') end\n" + script);
        approve_native(run.fake, run.dir, "motion_direction_step"); run.start();
        CHECK(run.fake.logged("motion_direction_step: off: timer unavailable:") && run.game.live() == 0);
    }
}

// p3-c: the display record and context here are synthetic. In particular,
// these checks do not identify a horse or prove an in-game stamina effect.
void horse_display_limit_example(const fs::path& root) {
    const char* site = "MountDisplay::CurrentComparison";
    const auto older = hex_bytes("4D 8B 96 30 02 00 00 49 3B D2 75 09 49 3B 8E 38 02 00 00 74 7B");
    const auto later = hex_bytes("4D 8B 96 30 02 00 00 49 3B CA 75 0D 4D 3B AE 38 02 00 00 0F 84 80 00 00 00");
    auto fill = [](std::uint8_t* base, std::uint8_t type = 15) {
        auto* record = base + 0x230;
        GapItemDefinitions::store(record, std::uint64_t{200});
        GapItemDefinitions::store(record + 8, std::uint64_t{5000});
        GapItemDefinitions::store(record + 0x10, std::uint64_t{0});
        GapItemDefinitions::store(record + 0x18, std::uint64_t{1000});
        GapItemDefinitions::store(record + 0x25, std::uint8_t{3});
        GapItemDefinitions::store(record + 0x26, type);
        GapItemDefinitions::store(record + 0x28, static_cast<std::uint16_t>(type + 32));
    };
    auto context = [](std::uint8_t* base, bool old) {
        rules::Context c{}; c.r14 = reinterpret_cast<std::uintptr_t>(base);
        if (old) c.r12 = c.r14 + 0x230; else c.r15 = c.r14 + 0x230;
        c.rdx = 123; c.rcx = 456;
        return c;
    };
    for (bool old : {true, false}) {
        gap::Run run(root / (old ? "old" : "later"), "horse_display_limit");
        run.game.bytes[site] = old ? older : later; run.start();
        CHECK(run.fake.logged("horse_display_limit: ready: paused; Ctrl+Numpad9"));
        CHECK(run.keys.key == VK_NUMPAD9 && run.keys.modifiers == BSX_KEY_MOD_CTRL);
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Horse Display Limit");
        auto& r = run.rule(0); CHECK(!r.enabled && r.stop_on_failure && r.check_count == 5);
        alignas(16) std::array<std::uint8_t, 0x300> data{}; fill(data.data(), 17);
        auto c = context(data.data(), old);
        rules::apply(r, c); CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200);
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        rules::apply(r, c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 5000);
        CHECK((old ? c.rdx : c.rcx) == 5000 && (old ? c.rcx : c.rdx) == (old ? 456 : 123));
        // A bad key reaches the computed check but must make no write.
        fill(data.data()); GapItemDefinitions::store(data.data() + 0x258, std::uint16_t{99});
        c = context(data.data(), old); rules::apply(r, c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200);
        CHECK((old ? c.rdx : c.rcx) == (old ? 123 : 456));
        // Wrong record relationship and wrong fingerprint are rejected.
        fill(data.data()); c = context(data.data(), old); if (old) ++c.r12; else ++c.r15;
        rules::apply(r, c); CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200);
        fill(data.data()); GapItemDefinitions::store(data.data() + 0x255, std::uint8_t{2});
        c = context(data.data(), old); rules::apply(r, c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200);
        for (int mismatch = 0; mismatch < 5; ++mismatch) {
            fill(data.data());
            if (mismatch == 0) GapItemDefinitions::store(data.data() + 0x238, std::uint64_t{4999});
            if (mismatch == 1) GapItemDefinitions::store(data.data() + 0x240, std::uint64_t{1});
            if (mismatch == 2) GapItemDefinitions::store(data.data() + 0x248, std::uint64_t{999});
            if (mismatch == 3) GapItemDefinitions::store(data.data() + 0x256, std::uint8_t{14});
            if (mismatch == 4) GapItemDefinitions::store(data.data() + 0x230, std::uint64_t{5001});
            const auto before = GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230);
            c = context(data.data(), old); rules::apply(r, c);
            CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == before);
            CHECK((old ? c.rdx : c.rcx) == (old ? 123 : 456));
        }
        CHECK(example_log_count(run.fake, "horse_display_limit:") == 1);
        HostTestAccess::expire_timers(*run.host, "horse_display_limit"); run.fake.frame(3); run.fake.frame(4);
        CHECK(run.fake.logged("horse_display_limit: on; matching display entries=2"));
        run.keys.press(); run.fake.frame(5); CHECK(!r.enabled);
        fill(data.data()); c = context(data.data(), old); rules::apply(r, c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200);
        run.host.reset(); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    {   // A readable but nonwritable record must not change the register.
        gap::Run run(root / "readonly", "horse_display_limit");
        run.game.bytes[site] = later; run.start(); run.keys.press(); run.fake.frame(2);
        auto* page = static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        CHECK(page); fill(page); DWORD before = 0; CHECK(VirtualProtect(page, 4096, PAGE_READONLY, &before));
        auto c = context(page, false); rules::apply(run.rule(0), c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(page + 0x230) == 200 && c.rcx == 456);
        run.host.reset(); CHECK(VirtualFree(page, 0, MEM_RELEASE));
    }
    {   // The speed-only variant accepts type 15/key 47, but not type 16.
        gap::Run run(root / "speed", "horse_display_limit", "[HorseDisplayLimit]\nSpeedOnly=true\n");
        run.game.bytes[site] = older; run.start(); run.keys.press(); run.fake.frame(2);
        alignas(16) std::array<std::uint8_t, 0x300> data{}; fill(data.data(), 16);
        auto c = context(data.data(), true); rules::apply(run.rule(0), c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 200 && c.rdx == 123);
        fill(data.data(), 15); c = context(data.data(), true); rules::apply(run.rule(0), c);
        CHECK(GapItemDefinitions::load<std::uint64_t>(data.data() + 0x230) == 5000 && c.rdx == 5000);
    }
    {
        gap::Run run(root / "changed", "horse_display_limit");
        run.game.bytes[site] = later; run.game.bytes[site][7] = 0x90; run.start();
        CHECK(run.fake.logged("horse_display_limit: off: the game's bytes differ from `expect`") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_key", "horse_display_limit");
        run.game.bytes[site] = older; run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.fake.logged("horse_display_limit: off: hotkey unavailable:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "missing", "horse_display_limit"); run.start();
        CHECK(run.fake.logged("horse_display_limit: off: MountDisplay::CurrentComparison: unresolved") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_timer", "horse_display_limit");
        run.game.bytes[site] = later;
        const auto source = run.dir / "horse_display_limit" / "main.lua";
        std::ifstream in(source, std::ios::binary); CHECK(bool(in));
        std::string script((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(source, "bsx.after = function(...) error('synthetic timer failure') end\n" + script);
        approve_native(run.fake, run.dir, "horse_display_limit"); run.start();
        CHECK(run.fake.logged("horse_display_limit: off: timer unavailable:") && run.game.live() == 0);
    }
}

// p2-g8 (gap pass 2)
namespace gap {
struct WindReturn { float value; int calls = 0; };
extern "C" float BSX_RULES_MSABI wind_target(WindReturn* state) {
    ++state->calls;
    return state->value;
}
}  // namespace gap

void wind_result_example(const fs::path& root) {
    const char* site = "Weather::GetDustIntensity";
    const auto early = hex_bytes("48 8B 41 60 41 B8 40 00 00 00 48 85 C0 41 B9 60 01 00 00");
    auto later = early; later[6] = 0x48;
    {
        gap::Run run(root / "on", "wind_result");
        run.game.bytes[site] = later; run.start();
        CHECK(run.fake.logged("wind_result: ready: paused; ctrl+alt+numpad6 toggles; status at least 10 seconds apart"));
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Wind Result");
        auto& r = run.rule(0);
        CHECK(r.after && !r.enabled && r.expect_size == 19);
        CHECK(run.keys.key == VK_NUMPAD6 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
#if defined(_M_X64) || defined(__x86_64__)
        // Execute the actual generated after thunk with a fake chain target.
        auto* page = rule_tests::executable_page(); CHECK(page);
        static void* next = reinterpret_cast<void*>(&gap::wind_target);
        CHECK(rules::build_after_thunk(page, reinterpret_cast<std::uintptr_t>(&next), &r) <= rules::after_thunk_size);
        using WindFn = float (BSX_RULES_MSABI*)(gap::WindReturn*);
        auto call = reinterpret_cast<WindFn>(page);
        gap::WindReturn value{5.0f};
        CHECK(call(&value) == 5.0f && value.calls == 1 && r.hits == 0);  // installed but paused
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        CHECK(call(&value) == 0.5f && value.calls == 2 && r.hits == 1);
        value.value = -2.0f; CHECK(call(&value) == -2.0f && r.hits == 1);
        value.value = std::numeric_limits<float>::quiet_NaN(); CHECK(std::isnan(call(&value)) && r.hits == 1);
        value.value = std::numeric_limits<float>::infinity(); CHECK(std::isinf(call(&value)));
        run.keys.press(); run.fake.frame(3); CHECK(!r.enabled);
        value.value = 5.0f; CHECK(call(&value) == 5.0f && value.calls == 6);
#if defined(_WIN32)
        CHECK(VirtualFree(page, 0, MEM_RELEASE));
#endif
#else
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        run.keys.press(); run.fake.frame(3); CHECK(!r.enabled);
#endif
        CHECK(example_log_count(run.fake, "wind_result:") == 1);  // rapid toggles do not log
        CHECK(HostTestAccess::timer_between(*run.host, "wind_result", 0, 11000));
        HostTestAccess::expire_timers(*run.host, "wind_result"); run.fake.frame(4);
        CHECK(example_log_count(run.fake, "wind_result:") == 1);  // defer waits for another frame
        run.fake.frame(5);
        CHECK(run.fake.logged("wind_result: paused; matching returns="));
        CHECK(example_log_count(run.fake, "wind_result:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "2976", "wind_result");
        run.game.bytes[site] = early; run.start(); CHECK(run.game.live() == 1 && !run.rule(0).enabled);
    }
    {
        gap::Run run(root / "range", "wind_result", "[WindResult]\nMultiplier=1.5\n");
        run.game.bytes[site] = later; run.start();
        CHECK(run.fake.logged("wind_result: off: Multiplier must be 0 to 1") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "moved", "wind_result");
        run.game.bytes[site] = later; run.game.bytes[site][3] = 0x68; run.start();
        CHECK(run.fake.logged("wind_result: off: the game's bytes differ from `expect`"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "unknown_immediate", "wind_result");
        run.game.bytes[site] = later; run.game.bytes[site][6] = 0x49; run.start();
        CHECK(run.fake.logged("wind_result: off: the game's bytes differ from `expect`"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "missing", "wind_result");
        run.start();
        CHECK(run.fake.logged("wind_result: off: Weather::GetDustIntensity: unresolved") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_hotkeys", "wind_result");
        run.game.bytes[site] = later; run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.fake.logged("wind_result: off: hotkey unavailable:"));
        CHECK(run.game.installed.size() == 1 && run.game.live() == 0);
    }
}

// p2-g9 (gap pass 2)
static std::uint64_t marker_guard_fake_tick = 0;
void marker_guard_window_example(const fs::path& root) {
    const char* site = "StatEntry::ApplyDelta_PostWrite";
    {
        gap::Run run(root / "on", "marker_guard_window");
        run.game.bytes[site] = hex_bytes("48 8B 46 08 48 39 46 28");
        run.start();
        CHECK(run.fake.logged("marker_guard_window: ready: ctrl+alt+numpad9"));
        CHECK(run.keys.key == VK_NUMPAD9 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT));
        auto& r = run.rule(0);
        CHECK(run.game.live() == 1 && run.game.installed[0].owner == "Marker Guard Window");
        CHECK(!r.enabled && r.expect_size == 4 && r.condition_count == 2 && r.action_count == 1);
        CHECK(HostTestAccess::timer_between(*run.host, "marker_guard_window", 8000, 10000));
        alignas(8) std::uint8_t entry[0x30]{};
        auto set64 = [&](std::size_t offset, std::uint64_t value) { std::memcpy(entry + offset, &value, 8); };
        auto get64 = [&](std::size_t offset) { std::uint64_t v = 0; std::memcpy(&v, entry + offset, 8); return v; };
        set64(8, 7); set64(0x18, 42);
        rules::Context c{}; c.rsi = reinterpret_cast<std::uintptr_t>(entry);
        rules::apply(r, c); CHECK(get64(8) == 7);  // default-off
        run.keys.press(); run.fake.frame(2); CHECK(r.enabled);
        const auto deadline = r.cells->v[0].load(); CHECK(deadline > 0);
        rules::set_tick_source([]() noexcept -> std::uint64_t { return marker_guard_fake_tick; });
        marker_guard_fake_tick = deadline - 1;
        rules::apply(r, c); CHECK(get64(8) == 42 && r.hits == 1);
        entry[0] = 1; set64(8, 11);
        rules::apply(r, c); CHECK(get64(8) == 11 && r.hits == 1);  // nonmatching selector
        entry[0] = 0; marker_guard_fake_tick = deadline;
        rules::apply(r, c); CHECK(get64(8) == 11 && r.hits == 1);  // expires even without FRAME
        rules::set_tick_source(nullptr);
        run.keys.press(); run.fake.frame(3); CHECK(!r.enabled);
        rules::apply(r, c); CHECK(get64(8) == 11);
        HostTestAccess::expire_timers(*run.host, "marker_guard_window");
        run.fake.frame(4); run.fake.frame(5);
        CHECK(run.fake.logged("marker_guard_window: window closed; hits=1"));
        run.host.reset(); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    {   // An unexpected instruction must not install the rule.
        gap::Run run(root / "moved", "marker_guard_window");
        run.game.bytes[site] = hex_bytes("90 8B 46 08 48 39 46 28"); run.start();
        CHECK(run.fake.logged("marker_guard_window: off: stat-entry rule:"));
        CHECK(run.game.live() == 0);
    }
    {   // A missing hotkey service removes the already installed rule.
        gap::Run run(root / "no_hotkey", "marker_guard_window");
        run.game.bytes[site] = hex_bytes("48 8B 46 08 48 39 46 28");
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start();
        CHECK(run.fake.logged("marker_guard_window: off: hotkey unavailable:"));
        CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "range", "marker_guard_window", "[MarkerGuardWindow]\nWindowSeconds=31\n");
        run.game.bytes[site] = hex_bytes("48 8B 46 08 48 39 46 28"); run.start();
        CHECK(run.fake.logged("marker_guard_window: off: WindowSeconds must be 0.5 to 30"));
        CHECK(run.game.live() == 0);
    }
}

// Pass 3: exercise the shipped examples' compiled entry/return actions with
// separate invocation frames and with the generated machine-code thunk. The
// targets and source records below are synthetic, not a CDAL game hook.

// The fake host has no cdal.dll. Shim only CDAL's metadata functions; the
// shipped Lua, rule interpreter, guarded memory and generated thunk remain real.
void p3_build_shim(gap::Run& run, const char* folder, bool exact = true, bool stored = true, bool missing_pet = false) {
    const auto path = run.dir / folder / "main.lua";
    std::ifstream in(path, std::ios::binary); CHECK(bool(in));
    const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
    const std::string shim = std::string(R"lua(
local test_ffi = require("ffi")
local real_load = test_ffi.load
test_ffi.load = function(name)
    if name ~= "cdal.dll" then return real_load(name) end
    return {
        cdal_build_matched = function() return )lua") + (exact ? "1" : "0") + R"lua( end,
        cdal_id_by_name = function(name) return string.find(name, "SetPet", 1, true) and 2 or 1 end,
        cdal_build_supports = function(id) if id == 2 and )lua" + (missing_pet ? "true" : "false") + R"lua( then return 0 end; return )lua" + (stored ? "1" : "0") + R"lua( end,
    }
end
)lua";
    put(path, shim + source); approve_native(run.fake, run.dir, folder);
}

namespace gap {
float menu_return = 0.3f;
extern "C" float BSX_RULES_MSABI menu_target(void*) { return menu_return; }

struct MenuItem {
    alignas(8) std::uint8_t control[0xA8]{};
    alignas(8) std::uint8_t link[0x30]{};
    alignas(8) std::uint8_t descriptor[0x290]{};
    void init(std::size_t link_offset, std::size_t state_offset, std::size_t speed_offset,
              std::uint8_t phase, float speed) {
        void* p = link; std::memcpy(control + 0xA0, &p, sizeof p);
        p = descriptor; std::memcpy(link + link_offset, &p, sizeof p);
        descriptor[state_offset] = phase; std::memcpy(descriptor + speed_offset, &speed, sizeof speed);
    }
};
struct MenuList {
    alignas(8) std::uint8_t owner[0x40]{};
    alignas(8) std::uint8_t header[0x10]{};
    std::vector<void*> controls;
    void sync() {
        void* p = header; std::memcpy(owner + 0x38, &p, sizeof p);
        p = controls.data(); std::memcpy(header, &p, sizeof p);
        const auto count = static_cast<std::uint32_t>(controls.size());
        std::memcpy(header + 8, &count, sizeof count);
    }
};
} // namespace gap

void menu_first_descriptor_example(const fs::path& root) {
    constexpr auto folder = "menu_first_descriptor";
    constexpr auto site = "UiControlManager::GetMenuTimeScale";
    const auto entry = hex_bytes("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 48 89 7C 24 20");
    const auto attach = [&](gap::Run& run, bool old, bool shim = true) {
        run.game.bytes[site] = entry;
        run.game.offsets["UIGamePlayControl::Phase"] = old ? 0x26F : 0x281;
        run.game.offsets["UiControlDescriptor::RequestedTimeScale"] = old ? 0x23C : 0x24C;
        run.game.offsets["UiControl::DescriptorLink"] = old ? 0x10 : 0x28;
        if (shim) p3_build_shim(run, folder);
    };
    for (bool old : {true, false}) {
        gap::Run run(root / (old ? "old" : "later"), folder); attach(run, old); run.start();
        CHECK(run.game.live() == 2 && run.keys.key == VK_NUMPAD1);
        CHECK(run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        auto& outer = run.rule(0); auto& inner = run.rule(1);
        CHECK(outer.after && inner.after && !outer.enabled && !inner.enabled && outer.before_count == 2);
        CHECK(inner.each_max == 1024 && inner.each_stride == 8 && !inner.stop_on_failure);
        const auto lo = old ? 0x10u : 0x28u, so = old ? 0x26Fu : 0x281u, vo = old ? 0x23Cu : 0x24Cu;
        gap::MenuItem a, b; a.init(lo, so, vo, 0, 1.0f); b.init(lo, so, vo, 1, 0.3f);
        gap::MenuList list; list.controls = {a.control, b.control}; list.sync();
        auto evaluate = [&](float result) {
            rules::AfterFrame wrap{}, scan{};
            const auto address = reinterpret_cast<std::uintptr_t>(list.owner);
            wrap.rcx = scan.rcx = address;
            rules::bsx_rules_after_entry(&outer, &wrap, 0);
            scan.rax = 0xFEDCBA9876543210ull;
            scan.result_xmm0.f32[0] = result;
            rules::bsx_rules_after_return(&inner, &scan, 0);
            CHECK(scan.rax == 0xFEDCBA9876543210ull);
            wrap.result_xmm0 = scan.result_xmm0; wrap.rax = scan.rax;
            rules::bsx_rules_after_return(&outer, &wrap, 0);
            CHECK(wrap.rax == 0xFEDCBA9876543210ull);
            return wrap.result_xmm0.f32[0];
        };
        CHECK(evaluate(0.3f) == 0.3f); // both start paused
        run.keys.press(); run.fake.frame(2); CHECK(outer.enabled && inner.enabled);
        CHECK(evaluate(0.3f) == 0.0f);
        a.init(lo, so, vo, 0, 0.6f); CHECK(evaluate(0.3f) == 0.3f); // first match wins
        a.init(lo, so, vo, 3, 0.6f); CHECK(evaluate(0.3f) == 0.0f); // ineligible row
        a.init(lo, so, vo, 0, 1.0000005f); CHECK(evaluate(0.3f) == 0.0f);
        a.init(lo, so, vo, 0, 1.000002f); CHECK(evaluate(0.3f) == 0.3f);
        a.init(lo, so, vo, 0, 1.0f); b.init(lo, so, vo, 1, 0.30009f);
        CHECK(evaluate(0.3f) == 0.0f); b.init(lo, so, vo, 1, 0.3002f);
        CHECK(evaluate(0.3f) == 0.3f);
        b.init(lo, so, vo, 1, 0.3f); CHECK(evaluate(0.4f) == 0.4f);
        list.controls = {nullptr, b.control}; list.sync(); CHECK(evaluate(0.3f) == 0.0f);
        list.controls.assign(1024, nullptr); list.controls[1023] = b.control; list.sync();
        CHECK(evaluate(0.3f) == 0.0f);
        list.controls.assign(1025, nullptr); list.controls[1024] = b.control; list.sync();
        CHECK(evaluate(0.3f) == 0.3f);
        // Nested invocations restore the prior thread cell before returning.
        list.controls = {b.control}; list.sync();
        rules::AfterFrame first{}, second{}, scan{};
        first.rcx = second.rcx = scan.rcx = reinterpret_cast<std::uintptr_t>(list.owner);
        rules::bsx_rules_after_entry(&outer, &first, 0);
        rules::bsx_rules_after_entry(&outer, &second, 0);
        scan.result_xmm0.f32[0] = 0.3f; rules::bsx_rules_after_return(&inner, &scan, 0);
        second.result_xmm0 = scan.result_xmm0; rules::bsx_rules_after_return(&outer, &second, 0);
        CHECK(second.result_xmm0.f32[0] == 0);
        scan.result_xmm0.f32[0] = 0.3f; rules::bsx_rules_after_return(&inner, &scan, 0);
        first.result_xmm0 = scan.result_xmm0; rules::bsx_rules_after_return(&outer, &first, 0);
        CHECK(first.result_xmm0.f32[0] == 0);
#if defined(_M_X64) || defined(__x86_64__)
        // Execute the actual two generated thunks in the CDAL chain order.
        auto* page = rule_tests::executable_page(); CHECK(page);
        static void* inner_next = reinterpret_cast<void*>(&gap::menu_target);
        static void* outer_next = nullptr;
        outer_next = page + 1024;
        CHECK(rules::build_after_thunk(page + 1024, reinterpret_cast<std::uintptr_t>(&inner_next), &inner) <= rules::after_thunk_size);
        CHECK(rules::build_after_thunk(page, reinterpret_cast<std::uintptr_t>(&outer_next), &outer) <= rules::after_thunk_size);
        using Fn = float (BSX_RULES_MSABI*)(void*);
        gap::menu_return = 0.3f; CHECK(reinterpret_cast<Fn>(page)(list.owner) == 0);
        gap::menu_return = 0.4f; CHECK(reinterpret_cast<Fn>(page)(list.owner) == 0.4f);
#if defined(_WIN32)
        CHECK(VirtualFree(page, 0, MEM_RELEASE));
#endif
#endif
        run.keys.press(); run.fake.frame(3); CHECK(!outer.enabled && !inner.enabled);
        CHECK(evaluate(0.3f) == 0.3f);
        CHECK(example_log_count(run.fake, "menu_first_descriptor:") == 1);
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(4); run.fake.frame(5);
        CHECK(example_log_count(run.fake, "menu_first_descriptor:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "bad_layout", folder); attach(run, false);
        run.game.offsets["UiControl::DescriptorLink"] = 0x20; run.start();
        CHECK(run.fake.logged("unrecognized control layout") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "changed_entry", folder); attach(run, false);
        run.game.bytes[site][0] = 0x90; run.start(); CHECK(run.game.live() == 0);
        CHECK(run.fake.logged("menu_first_descriptor: off: wrapper:"));
    }
    {
        gap::Run run(root / "no_key", folder); attach(run, false);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE);
        run.host = std::make_unique<Host>(run.fake.api, run.dir, run.game.requirements());
        CHECK(run.host->start()); run.fake.frame(); off(*run.host, "hotkey:");
        CHECK(run.game.live() == 0);
    }
    for (bool second_rule : {true, false}) {
        gap::Run run(root / (second_rule ? "second_rule" : "no_timer"), folder); attach(run, false);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string prefix = second_rule
            ? "local rr, n = cdal.rule, 0\ncdal.rule = function(...) n=n+1; if n==2 then return nil, 'synthetic second-rule failure' end; return rr(...) end\n"
            : "bsx.after = function() error('synthetic timer failure') end\n";
        put(path, prefix + source); approve_native(run.fake, run.dir, folder);
        if (second_rule) run.start();
        else {
            run.host = std::make_unique<Host>(run.fake.api, run.dir, run.game.requirements());
            CHECK(run.host->start()); run.fake.frame(); off(*run.host, "synthetic timer failure");
            CHECK(run.keys.removed == 1);
        }
        CHECK(run.game.live() == 0);
        CHECK(run.fake.logged(second_rule ? "synthetic second-rule failure" : "synthetic timer failure"));
    }
    {   // A toggle failure stops the script, so the host removes its hotkey too.
        gap::Run run(root / "toggle_failure", folder); attach(run, false);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string prefix = R"lua(
local real_rule, n = cdal.rule, 0
cdal.rule = function(...)
    n = n + 1
    local r, why = real_rule(...)
    if not r or n ~= 1 then return r, why end
    return {
        enable = function(_, on) if on then return nil, 'synthetic toggle failure' end return r:enable(on) end,
        remove = function() return r:remove() end,
    }
end
)lua";
        put(path, prefix + source); approve_native(run.fake, run.dir, folder); run.start();
        run.keys.press(); run.fake.frame(2); off(*run.host, "synthetic toggle failure");
        CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    for (bool exact : {true, false}) {
        gap::Run run(root / (exact ? "unstored" : "unmatched"), folder);
        attach(run, false, false); p3_build_shim(run, folder, exact, false); run.start();
        CHECK(run.fake.logged("menu_first_descriptor: off: CDAL build requirements:") && run.game.live() == 0);
    }
}

void flight_cooldown_preview_example(const fs::path& root) {
    constexpr auto folder = "flight_cooldown_preview";
    constexpr auto entry = "MercenaryClan::CheckMemberTimedStatus";
    constexpr auto site = "MercenaryClan::TimedStatusRowMemberLoad";
    const auto attach = [&](gap::Run& run, bool old) {
        run.game.bytes[entry] = hex_bytes("48 89 5C 24 08 48 89 6C 24 10 48 89 74 24 18 57");
        run.game.bytes[site] = hex_bytes(old ? "0F B7 50 20 4D 8B C6" : "0F B7 50 24 4D 8B C6");
    };
    for (bool old : {true, false}) {
        gap::Run run(root / (old ? "old" : "later"), folder,
                     "[FlightCooldownPreview]\nRowKey=42\nStatusCode=9\nReportSeconds=10\n");
        attach(run, old); p3_build_shim(run, folder); run.start(true);
        auto& outer = run.rule(0); auto& inner = run.rule(1);
        CHECK(run.game.live() == 2 && outer.context && outer.after && !outer.enabled && !inner.enabled);
        CHECK(run.keys.key == VK_F5 && run.keys.modifiers == BSX_KEY_MOD_CTRL);
        CHECK(run.game.installed[0].owner == "Flight Cooldown Preview" && run.game.installed[1].owner == "Flight Cooldown Preview");
        std::uint8_t row[0x40]{};
        const auto offset = old ? 0x20u : 0x24u;
        auto sample = [&](std::uint16_t value) {
            std::memcpy(row + offset, &value, sizeof value);
            rules::Context c{}; c.rax = reinterpret_cast<std::uintptr_t>(row); rules::apply(inner, c);
            CHECK(c.rax == reinterpret_cast<std::uintptr_t>(row));
        };
        auto run_call = [&](bool capture, std::uint16_t key, std::uint32_t status) {
            rules::AfterFrame call{}; call.rax = reinterpret_cast<std::uintptr_t>(&status);
            rules::bsx_rules_after_entry(&outer, &call, 0);
            if (capture) sample(key);
            rules::bsx_rules_after_return(&outer, &call, 0);
            CHECK(call.rax == reinterpret_cast<std::uintptr_t>(&status));
            return status;
        };
        CHECK(run_call(true, 42, 9) == 9); // paused
        run.keys.press(); run.fake.frame(2); CHECK(outer.enabled && inner.enabled);
        CHECK(run_call(false, 42, 9) == 9); // no sample
        CHECK(run_call(true, 41, 9) == 9); // wrong row
        CHECK(run_call(true, 42, 7) == 7); // wrong status / failed CAS
        CHECK(run_call(true, 42, 9) == 0);
        {   // An unreadable row fails before the present flag is written.
            std::uint32_t value = 9; rules::AfterFrame call{};
            call.rax = reinterpret_cast<std::uintptr_t>(&value);
            rules::bsx_rules_after_entry(&outer, &call, 0);
            rules::Context bad{}; bad.rax = 0; rules::apply(inner, bad);
            rules::bsx_rules_after_return(&outer, &call, 0); CHECK(value == 9);
        }
        // Nested calls own separate samples; an unmarked inner call cannot
        // reach or overwrite the older marked frame.
        rules::AfterFrame frames[2]{};
        std::uint32_t top = 9, nested = 9;
        frames[1].rax = reinterpret_cast<std::uintptr_t>(&top);
        frames[0].rax = reinterpret_cast<std::uintptr_t>(&nested);
        rules::bsx_rules_after_entry(&outer, &frames[1], 0); sample(42);
        rules::bsx_rules_after_entry(&outer, &frames[0], 0); sample(41);
        rules::bsx_rules_after_return(&outer, &frames[0], 0); CHECK(nested == 9);
        rules::bsx_rules_after_return(&outer, &frames[1], 0); CHECK(top == 0);
        top = 9; nested = 9;
        rules::bsx_rules_after_entry(&outer, &frames[1], 0); sample(42);
        outer.enabled = false;
        rules::bsx_rules_after_entry(&outer, &frames[0], 0); sample(41);
        rules::bsx_rules_after_return(&outer, &frames[0], 0); CHECK(nested == 9);
        outer.enabled = true;
        rules::bsx_rules_after_return(&outer, &frames[1], 0); CHECK(top == 0);
        CHECK(rules::live_calls(outer.cells.get()) == 0);
        CHECK(example_log_count(run.fake, "flight_cooldown_preview:") == 1);
        CHECK(HostTestAccess::timer_between(*run.host, folder, 8000, 10000));
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(3); run.fake.frame(4);
        CHECK(run.fake.logged("successful clears about 3"));
        CHECK(example_log_count(run.fake, "flight_cooldown_preview:") == 2);
        // A call matched before pausing still finishes its normal return phase.
        top = 9; rules::bsx_rules_after_entry(&outer, &frames[1], 0); sample(42);
        run.keys.press(); run.fake.frame(5); CHECK(!outer.enabled && !inner.enabled);
        rules::bsx_rules_after_return(&outer, &frames[1], 0); CHECK(top == 0);
        CHECK(run_call(true, 42, 9) == 9);
        run.host.reset(); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
    {   // Defaults cannot match any u16 row, even if a player enables it.
        gap::Run run(root / "unset", folder); attach(run, false); p3_build_shim(run, folder); run.start();
        CHECK(run.fake.logged("configure RowKey and StatusCode"));
        auto& outer = run.rule(0); auto& inner = run.rule(1);
        run.keys.press(); run.fake.frame(2);
        std::uint8_t row[0x40]{}; std::uint32_t value = 1;
        rules::AfterFrame call{}; call.rax = reinterpret_cast<std::uintptr_t>(&value);
        rules::bsx_rules_after_entry(&outer, &call, 0);
        rules::Context c{}; c.rax = reinterpret_cast<std::uintptr_t>(row); rules::apply(inner, c);
        rules::bsx_rules_after_return(&outer, &call, 0); CHECK(value == 1);
    }
    for (int mode = 0; mode < 4; ++mode) {
        gap::Run run(root / ("failure" + std::to_string(mode)), folder);
        attach(run, false); p3_build_shim(run, folder, mode != 0, mode != 1);
        if (mode == 2) run.game.bytes[site][0] = 0x90;
        if (mode == 3) run.fake.services.erase(BSX_HOTKEYS_SERVICE);
        if (mode == 3) {
            run.host = std::make_unique<Host>(run.fake.api, run.dir, run.game.requirements());
            CHECK(run.host->start()); run.fake.frame(); off(*run.host, "hotkey:");
        } else run.start();
        CHECK(run.game.live() == 0);
        CHECK(run.fake.logged(mode < 2 ? "CDAL build requirements" : mode == 2 ? "row capture:" : "hotkey:"));
    }
    {
        gap::Run run(root / "bad_setting", folder, "[FlightCooldownPreview]\nStatusCode=0\n");
        attach(run, false); p3_build_shim(run, folder); run.start();
        CHECK(run.fake.logged("StatusCode -1 or positive") && run.game.live() == 0);
    }
}

void onfoot_reload_predicate_example(const fs::path& root) {
    constexpr auto folder = "onfoot_reload_predicate";
    constexpr auto site = "FirearmAnimation::UpdateCall";
    const auto attach = [&](gap::Run& run, bool old, bool shim = true) {
        run.game.bytes[site] = hex_bytes(old ? "E8 A8 DF FF FF" : "E8 88 DF FF FF");
        run.game.offsets["FirearmAnimation::UpdateUpperFloat"] = old ? 0xF0 : 0xF8;
        run.game.offsets["FirearmAnimation::UpdatePositionFloat"] = old ? 0x100 : 0x108;
        run.game.offsets["FirearmAnimation::UpdateScaleFloat"] = old ? 0x108 : 0x110;
        run.game.offsets["FirearmAnimation::UpdateStateLink"] = old ? 0x118 : 0x120;
        if (shim) p3_build_shim(run, folder);
    };
    for (bool old : {true, false}) {
        gap::Run run(root / (old ? "old" : "later"), folder); attach(run, old); run.start();
        CHECK(run.game.live() == 1 && run.keys.key == VK_NUMPAD7);
        CHECK(run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        auto& rule = run.rule(0);
        CHECK(!rule.enabled && rule.each_max == 1 && rule.condition_count + rule.check_count == 24);
        alignas(8) std::uint8_t obj[0x140]{}, first[0x40]{}, second[8]{};
        char name[224];
        auto ptr = [](void* dst, const void* v) { std::memcpy(dst, &v, sizeof v); };
        auto flt = [&](std::size_t at, float v) { std::memcpy(obj + at, &v, sizeof v); };
        ptr(obj + 0x68, first); ptr(first + 0x18, second); ptr(second, name);
        const auto up = old ? 0xF0 : 0xF8, pos = old ? 0x100 : 0x108, scale = old ? 0x108 : 0x110;
        flt(up, 2.0f); flt(pos, 0.5f); flt(scale, 2.0f);
        std::memset(name, 'x', sizeof name);
        std::memcpy(name + 3, "/1_pc/", 6); std::memcpy(name + 184, "_reload_", 8);
        auto invoke = [&](std::uint64_t flag = 1, float delta = 0.1f) {
            rules::Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(obj); c.r9 = flag;
            c.rax = 0x12345678; c.xmm[1].f32[0] = delta; c.xmm[1].f32[1] = 99;
            c.xmm[2].f32[0] = 17; rules::apply(rule, c);
            CHECK(c.rcx == reinterpret_cast<std::uintptr_t>(obj) && c.r9 == flag && c.rax == 0x12345678);
            CHECK(c.xmm[1].f32[1] == 99 && c.xmm[2].f32[0] == 17);
            return c.xmm[1].f32[0];
        };
        CHECK(invoke() == 0.1f); // paused
        run.keys.press(); run.fake.frame(2); CHECK(rule.enabled);
        CHECK(std::abs(invoke() - 0.75005f) < 0.00001f);
        CHECK(std::abs(invoke(0x80) - 0.75005f) < 0.00001f); // any nonzero low byte
        CHECK(invoke(0) == 0.1f);
        name[184] = 'x'; std::memcpy(name + 185, "_reload_", 8);
        CHECK(invoke() == 0.1f); // match would end outside the 192-byte bound
        std::memcpy(name + 184, "_reload_", 8);
        obj[0x50] = 1; CHECK(invoke() == 0.1f); obj[0x50] = 0;
        obj[0x91] = 1; CHECK(invoke() == 0.1f); obj[0x91] = 0;
        obj[0x94] = 1; CHECK(invoke() == 0.1f); obj[0x94] = 0;
        void* nonnull = obj; ptr(obj + (old ? 0x118 : 0x120), nonnull);
        CHECK(invoke() == 0.1f); ptr(obj + (old ? 0x118 : 0x120), nullptr);
        flt(pos, 2.0f); CHECK(invoke() == 0.1f); flt(pos, 0.5f);
        flt(scale, 0); CHECK(invoke() == 0.1f); flt(scale, 2.0f);
        flt(up, std::numeric_limits<float>::quiet_NaN()); CHECK(invoke() == 0.1f); flt(up, 2.0f);
        CHECK(invoke(1, 0.0f) == 0 && invoke(1, 0.3f) == 0.3f);
        ptr(first + 0x18, nullptr); CHECK(invoke() == 0.1f); ptr(first + 0x18, second);
#if defined(_WIN32)
        // Both matches end before an inaccessible page. A text check must not
        // look for a trailing NUL or read beyond a completed match.
        SYSTEM_INFO info{}; GetSystemInfo(&info);
        auto* pages = static_cast<char*>(VirtualAlloc(nullptr, 2 * info.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        CHECK(pages); DWORD previous = 0;
        CHECK(VirtualProtect(pages + info.dwPageSize, info.dwPageSize, PAGE_NOACCESS, &previous));
        char* boundary = pages + info.dwPageSize - 14;
        std::memcpy(boundary, "/1_pc/_reload_", 14); ptr(second, boundary);
        CHECK(std::abs(invoke() - 0.75005f) < 0.00001f);
        ptr(second, name); CHECK(VirtualFree(pages, 0, MEM_RELEASE));
#endif
        run.keys.press(); run.fake.frame(3); CHECK(!rule.enabled && invoke() == 0.1f);
        CHECK(example_log_count(run.fake, "onfoot_reload_predicate:") == 1);
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(4); run.fake.frame(5);
        CHECK(example_log_count(run.fake, "onfoot_reload_predicate:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "layout", folder); attach(run, false);
        run.game.offsets["FirearmAnimation::UpdateScaleFloat"] = 0x120; run.start();
        CHECK(run.fake.logged("unrecognized animation layout") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "link_layout", folder); attach(run, true);
        run.game.offsets["FirearmAnimation::UpdateStateLink"] = 0x120; run.start();
        CHECK(run.fake.logged("unrecognized animation layout") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "report_setting", folder, "[OnfootReloadPredicate]\nReportSeconds=5\n");
        attach(run, false); run.start();
        CHECK(run.fake.logged("ReportSeconds must be") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "bytes", folder); attach(run, false);
        run.game.bytes[site][0] = 0x90; run.start(); CHECK(run.game.live() == 0);
        CHECK(run.fake.logged("onfoot_reload_predicate: off:"));
    }
    for (bool exact : {true, false}) {
        gap::Run run(root / (exact ? "unstored" : "unmatched"), folder);
        attach(run, false, false); p3_build_shim(run, folder, exact, false); run.start();
        CHECK(run.fake.logged("CDAL build requirements:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_key", folder); attach(run, false);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start(false, false);
        off(*run.host, "hotkey:"); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_offset", folder); attach(run, false);
        run.game.offsets.erase("FirearmAnimation::UpdateScaleFloat"); run.start();
        CHECK(run.fake.logged("offset unavailable:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_link", folder); attach(run, false);
        run.game.offsets.erase("FirearmAnimation::UpdateStateLink"); run.start();
        CHECK(run.fake.logged("offset unavailable:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "timer", folder); attach(run, false);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(path, "bsx.after = function() error('synthetic timer failure') end\n" + source);
        approve_native(run.fake, run.dir, folder); run.start(false, false);
        off(*run.host, "synthetic timer failure"); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
}

void mounted_reload_predicate_example(const fs::path& root) {
    constexpr auto folder = "mounted_reload_predicate";
    constexpr auto site = "FirearmAnimation::Update";
    constexpr auto table_name = "FirearmAnimation::UpdateDispatchVtable_B";
    const auto attach = [&](gap::Run& run, std::uintptr_t* table, bool old, bool valid_slot = true, bool shim = true) {
        run.game.bytes[site] = hex_bytes("48 89 5C 24 10 56 48 83 EC 40");
        run.game.offsets["FirearmAnimation::UpdateUpperFloat"] = old ? 0xF0 : 0xF8;
        run.game.offsets["FirearmAnimation::UpdatePositionFloat"] = old ? 0x100 : 0x108;
        run.game.offsets["FirearmAnimation::UpdateScaleFloat"] = old ? 0x108 : 0x110;
        run.game.offsets["FirearmAnimation::UpdateStateLink"] = old ? 0x118 : 0x120;
        run.game.data[table_name] = reinterpret_cast<std::uintptr_t>(table);
        table[3] = valid_slot
            ? reinterpret_cast<std::uintptr_t>(run.game.bytes[site].data()) : 1;
        if (shim) p3_build_shim(run, folder);
    };
    for (bool old : {true, false}) {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / (old ? "old" : "later"), folder); attach(run, table, old); run.start();
        CHECK(run.game.live() == 1 && run.keys.key == VK_NUMPAD2 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        auto& rule = run.rule(0);
        CHECK(!rule.enabled && rule.each_max == 1 && rule.condition_count + rule.check_count == 25);
        alignas(8) std::uint8_t obj[0x140]{}, first[0x40]{}, second[8]{};
        char name[] = "/1_pc/weapon_reload_anim";
        auto ptr = [](void* dst, const void* value) { std::memcpy(dst, &value, sizeof value); };
        auto flt = [&](std::size_t at, float value) { std::memcpy(obj + at, &value, sizeof value); };
        ptr(obj, table); ptr(obj + 0x68, first); ptr(first + 0x18, second); ptr(second, name);
        flt(old ? 0xF0 : 0xF8, 2.0f); flt(old ? 0x100 : 0x108, 0.5f);
        flt(old ? 0x108 : 0x110, 2.0f);
        auto invoke = [&] {
            rules::Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(obj); c.r9 = 1;
            c.xmm[1].f32[0] = 0.1f; c.xmm[1].f32[1] = 19;
            rules::apply(rule, c); CHECK(c.xmm[1].f32[1] == 19); return c.xmm[1].f32[0];
        };
        CHECK(invoke() == 0.1f); // initially paused
        run.keys.press(); run.fake.frame(2); CHECK(rule.enabled);
        CHECK(std::abs(invoke() - 0.75005f) < 0.00001f);
        std::uintptr_t foreign[24]{}; ptr(obj, foreign); CHECK(invoke() == 0.1f);
        ptr(obj, table); name[1] = 'x'; CHECK(invoke() == 0.1f); name[1] = '1';
        ptr(obj + (old ? 0x118 : 0x120), obj); CHECK(invoke() == 0.1f);
        ptr(obj + (old ? 0x118 : 0x120), nullptr);
        run.keys.press(); run.fake.frame(3); CHECK(!rule.enabled && invoke() == 0.1f);
        CHECK(example_log_count(run.fake, "mounted_reload_predicate:") == 1);
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(4); run.fake.frame(5);
        CHECK(example_log_count(run.fake, "mounted_reload_predicate:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / "changed_slot", folder); attach(run, table, false, false); run.start();
        CHECK(run.fake.logged("dispatch slot changed") && run.game.live() == 0);
    }
    {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / "removed_slot", folder); attach(run, table, false); run.start();
        run.keys.press(); run.fake.frame(2); CHECK(run.rule(0).enabled);
        table[3] = 1;
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(3); run.fake.frame(4);
        off(*run.host, "dispatch slot changed"); CHECK(run.game.live() == 0);
    }
    {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / "bytes", folder); attach(run, table, false);
        run.game.bytes[site][0] = 0x90; run.start();
        CHECK(run.fake.logged("mounted_reload_predicate: off:") && run.game.live() == 0);
    }
    {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / "no_key", folder); attach(run, table, false);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start(false, false);
        off(*run.host, "hotkey:"); CHECK(run.game.live() == 0);
    }
    for (bool exact : {true, false}) {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / (exact ? "unstored" : "unmatched"), folder);
        attach(run, table, false, true, false);
        p3_build_shim(run, folder, exact, false); run.start();
        CHECK(run.fake.logged("CDAL build requirements:") && run.game.installed.empty());
    }
    {
        alignas(8) std::uintptr_t table[24]{};
        gap::Run run(root / "no_timer", folder); attach(run, table, false);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(path, "bsx.after = function() error('timer unavailable') end\n" + source);
        approve_native(run.fake, run.dir, folder);
        run.start(false, false);
        off(*run.host, "timer:"); CHECK(run.game.live() == 0 && run.keys.removed == 1);
    }
}

void mobility_jitter_guard_example(const fs::path& root) {
    constexpr auto folder = "mobility_jitter_guard";
    constexpr auto site = "PhysicsBody::IntegratePosition_Write";
    const auto attach = [&](gap::Run& run, bool shim = true) {
        run.game.bytes[site] = hex_bytes("41 0F 11 45 00");
        if (shim) p3_build_shim(run, folder);
    };
    {
        gap::Run run(root / "behavior", folder); attach(run); run.start();
        CHECK(run.game.live() == 3 && run.keys.key == VK_NUMPAD6);
        CHECK(run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        for (auto& entry : run.game.installed) CHECK(!entry.rule->enabled);
        alignas(16) float body[4]{};
        rules::set_tick_source(&gap::combat_probe_clock);
        auto step = [&](float x, float z, std::uint64_t time) {
            gap::combat_probe_tick = time;
            rules::Context c{}; c.r13 = reinterpret_cast<std::uintptr_t>(body);
            c.xmm[0].f32[0] = body[0] + x; c.xmm[0].f32[1] = 7;
            c.xmm[0].f32[2] = body[2] + z; c.xmm[0].f32[3] = 9;
            for (auto& entry : run.game.installed) rules::apply(*entry.rule, c);
            CHECK(c.xmm[0].f32[1] == 7 && c.xmm[0].f32[3] == 9);
            body[0] = c.xmm[0].f32[0]; body[2] = c.xmm[0].f32[2];
            return body[0];
        };
        CHECK(step(1, 0, 1000) == 1); // starts paused
        body[0] = 0; run.keys.press(); run.fake.frame(2);
        CHECK(step(1, 0, 1000) == 1.5f); // new row
        CHECK(step(-1, 0, 1020) == 0.5f); // recent reversal: no scaling
        CHECK(step(-1, 0, 1040) == -1.0f); // same direction: scaling
        auto& table = run.rule(0).cells->tables[0];
        CHECK(!table.busy.test_and_set());
        CHECK(step(-1, 0, 1050) == -2.0f); // busy table forwards the native step
        table.busy.clear();
        CHECK(step(1, 0, 1290) == -0.5f); // exactly 250 ms: expired
        const float before = body[0]; CHECK(std::abs(step(0.001f, 0, 1300) - before - 0.001f) < 0.00001f);
        run.keys.press(); run.fake.frame(3); CHECK(step(1, 0, 1310) == before + 0.001f + 1);
        CHECK(example_log_count(run.fake, "mobility_jitter_guard:") == 1);
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(4); run.fake.frame(5);
        CHECK(example_log_count(run.fake, "mobility_jitter_guard:") == 2);
        rules::set_tick_source(nullptr); run.host.reset(); CHECK(run.game.live() == 0);
    }
    for (int keys : {16, 17, 65}) {
        gap::Run run(root / ("keys" + std::to_string(keys)), folder); attach(run); run.start();
        run.keys.press(); run.fake.frame(2);
        rules::set_tick_source(&gap::combat_probe_clock);
        alignas(16) float body[65][4]{};
        auto step = [&](int key, float dx, std::uint64_t time) {
            gap::combat_probe_tick = time;
            rules::Context c{}; c.r13 = reinterpret_cast<std::uintptr_t>(body[key]);
            c.xmm[0].f32[0] = body[key][0] + dx;
            for (auto& entry : run.game.installed) rules::apply(*entry.rule, c);
            body[key][0] = c.xmm[0].f32[0]; return body[key][0];
        };
        for (int i = 0; i < keys; ++i) CHECK(step(i, 1, 1000 + i) == 1.5f);
        // The 17th key replaces the least recently used of the 16 rows.
        CHECK(step(0, -1, 1100) == (keys <= 16 ? 0.5f : 0.0f));
        rules::set_tick_source(nullptr);
    }
    {
        gap::Run run(root / "lru_probe", folder); attach(run); run.start();
        run.keys.press(); run.fake.frame(2);
        rules::set_tick_source(&gap::combat_probe_clock);
        alignas(16) float body[17][4]{};
        auto step = [&](int key, float dx, std::uint64_t time) {
            gap::combat_probe_tick = time;
            rules::Context c{}; c.r13 = reinterpret_cast<std::uintptr_t>(body[key]);
            c.xmm[0].f32[0] = body[key][0] + dx;
            for (auto& entry : run.game.installed) rules::apply(*entry.rule, c);
            body[key][0] = c.xmm[0].f32[0]; return body[key][0];
        };
        for (int i = 0; i < 16; ++i) CHECK(step(i, 1, 1000 + i) == 1.5f);
        // A present probe refreshes access LRU even when the tiny movement
        // fails the action check; this need not match the ASI's timestamp.
        CHECK(std::abs(step(0, 0.001f, 1050) - 1.501f) < 0.00001f);
        CHECK(step(16, 1, 1060) == 1.5f);
        CHECK(std::abs(step(0, -1, 1070) - 0.501f) < 0.00001f);
        CHECK(step(1, -1, 1071) == 0.0f); // row 1 was evicted
        rules::set_tick_source(nullptr);
    }
    {
        gap::Run run(root / "factor", folder, "[MobilityJitterGuard]\nFactor=0\n");
        attach(run); run.start(); CHECK(run.fake.logged("Factor must be") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "bytes", folder); attach(run); run.game.bytes[site][0] = 0x90;
        run.start(); CHECK(run.game.live() == 0 && run.fake.logged("mobility_jitter_guard: off:"));
    }
    for (bool exact : {true, false}) {
        gap::Run run(root / (exact ? "unstored" : "unmatched"), folder);
        attach(run, false); p3_build_shim(run, folder, exact, false); run.start();
        CHECK(run.fake.logged("CDAL build requirements:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "table_setup", folder); attach(run);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        put(path, "cdal.table_rows = function() return nil, 'synthetic table failure' end\n" + source);
        approve_native(run.fake, run.dir, folder); run.start(false, false);
        CHECK(run.fake.logged("table setup: synthetic table failure") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_key", folder); attach(run);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start(false, false);
        off(*run.host, "hotkey:"); CHECK(run.game.live() == 0);
    }
    for (bool second : {true, false}) {
        gap::Run run(root / (second ? "second_rule" : "timer"), folder); attach(run);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string prefix = second
            ? "local real, n = cdal.rule, 0\ncdal.rule = function(...) n=n+1; if n==2 then return nil, 'synthetic second rule failure' end; return real(...) end\n"
            : "bsx.after = function() error('synthetic timer failure') end\n";
        put(path, prefix + source); approve_native(run.fake, run.dir, folder);
        run.start(false, second);
        if (!second) off(*run.host, "synthetic timer failure");
        CHECK(run.game.live() == 0);
        CHECK(run.fake.logged(second ? "synthetic second rule failure" : "synthetic timer failure"));
    }
}

void motion_smooth_history_example(const fs::path& root) {
    constexpr auto folder = "motion_smooth_history";
    constexpr auto site = "PhysicsBody::IntegratePosition_Delta";
    const auto attach = [&](gap::Run& run, bool shim = true) {
        run.game.bytes[site] = hex_bytes("41 0F 58 45 00 41 0F 11 45 00");
        if (shim) p3_build_shim(run, folder);
    };
    {
        gap::Run run(root / "behavior", folder, "[MotionSmoothHistory]\nStep=0.1\nDirectionWeight=0.5\n");
        attach(run); run.start(); CHECK(run.game.live() == 2);
        CHECK(run.keys.key == VK_NUMPAD8 && run.keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_ALT | BSX_KEY_MOD_SHIFT));
        CHECK(run.rule(0).action_count == 32 && !run.rule(0).enabled && !run.rule(1).enabled);
        alignas(16) float bodies[3][4]{};
        auto apply = [&](int key, float x, float z) {
            rules::Context c{}; c.r13 = reinterpret_cast<std::uintptr_t>(bodies[key]);
            c.xmm[0].f32[0] = x; c.xmm[0].f32[1] = 9; c.xmm[0].f32[2] = z; c.xmm[0].f32[3] = 7;
            for (auto& entry : run.game.installed) rules::apply(*entry.rule, c);
            CHECK(c.xmm[0].f32[1] == 9 && c.xmm[0].f32[3] == 7);
            return std::pair<float, float>{c.xmm[0].f32[0], c.xmm[0].f32[2]};
        };
        CHECK((apply(0, 3, 0) == std::pair<float, float>{3.0f, 0.0f})); // paused
        run.keys.press(); run.fake.frame(2);
        auto p = apply(0, 3, 0); CHECK(std::abs(p.first - 0.1f) < 0.000001f && p.second == 0);
        p = apply(0, 0, 4); CHECK(std::abs(p.first - 0.0707107f) < 0.000001f && std::abs(p.second - 0.0707107f) < 0.000001f);
        p = apply(1, 0, -2); CHECK(p.first == 0 && std::abs(p.second + 0.1f) < 0.000001f);
        p = apply(2, 1, 0); CHECK(std::abs(p.first - 0.1f) < 0.000001f);
        p = apply(2, -1, 0); CHECK(p.first == -1 && p.second == 0); // zero blended direction forwards unchanged
        p = apply(2, 1, 0); CHECK(std::abs(p.first - 0.1f) < 0.000001f); // prior direction survived
        p = apply(0, 0, 0); CHECK(p.first == 0 && p.second == 0);
        p = apply(0, std::numeric_limits<float>::quiet_NaN(), 1); CHECK(std::isnan(p.first) && p.second == 1);
        auto& table = run.rule(0).cells->tables[0]; CHECK(!table.busy.test_and_set());
        p = apply(0, 3, 4); CHECK(p.first == 3 && p.second == 4); table.busy.clear();
        run.keys.press(); run.fake.frame(3); p = apply(0, 3, 4); CHECK(p.first == 3 && p.second == 4);
        CHECK(example_log_count(run.fake, "motion_smooth_history:") == 1);
        HostTestAccess::expire_timers(*run.host, folder); run.fake.frame(4); run.fake.frame(5);
        CHECK(example_log_count(run.fake, "motion_smooth_history:") == 2);
        run.host.reset(); CHECK(run.game.live() == 0);
    }
    {
        gap::Run run(root / "setting", folder, "[MotionSmoothHistory]\nDirectionWeight=2\n");
        attach(run); run.start(); CHECK(run.fake.logged("DirectionWeight must be") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "bytes", folder); attach(run); run.game.bytes[site][0] = 0x90;
        run.start(); CHECK(run.game.live() == 0 && run.fake.logged("motion_smooth_history: off:"));
    }
    for (bool exact : {true, false}) {
        gap::Run run(root / (exact ? "unstored" : "unmatched"), folder);
        attach(run, false); p3_build_shim(run, folder, exact, false); run.start();
        CHECK(run.fake.logged("CDAL build requirements:") && run.game.live() == 0);
    }
    {
        gap::Run run(root / "no_key", folder); attach(run);
        run.fake.services.erase(BSX_HOTKEYS_SERVICE); run.start(false, false);
        off(*run.host, "hotkey:"); CHECK(run.game.live() == 0);
    }
    for (bool second : {true, false}) {
        gap::Run run(root / (second ? "second_rule" : "timer"), folder); attach(run);
        const auto path = run.dir / folder / "main.lua";
        std::ifstream in(path, std::ios::binary); CHECK(bool(in));
        const std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()); in.close();
        const std::string prefix = second
            ? "local real, n = cdal.rule, 0\ncdal.rule = function(...) n=n+1; if n==2 then return nil, 'synthetic second rule failure' end; return real(...) end\n"
            : "bsx.after = function() error('synthetic timer failure') end\n";
        put(path, prefix + source); approve_native(run.fake, run.dir, folder);
        run.start(false, second);
        if (!second) off(*run.host, "synthetic timer failure");
        CHECK(run.game.live() == 0);
        CHECK(run.fake.logged(second ? "synthetic second rule failure" : "synthetic timer failure"));
    }
}
