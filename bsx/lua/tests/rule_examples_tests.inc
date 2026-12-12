// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included by host_tests.cpp after rules_tests.inc. Runs the shipped native
// rule examples unchanged against a fake rule adapter: each ID gets the bytes
// a checked build has there, and installed rules are applied to synthetic
// register contexts.
void native_on(const Host& host) {
    const auto statuses = host.status(); CHECK(statuses.size() == 1);
    if (statuses[0].state != "on (native: safety promises off)") std::cerr << statuses[0].folder << ": " << statuses[0].state << '\n';
    CHECK(statuses[0].state == "on (native: safety promises off)");
}
struct RuleExampleHost {
    struct Installed { std::shared_ptr<rules::Rule> rule; std::string name, owner; bool removed = false; };
    std::vector<Installed> installed;
    std::vector<std::string> removed_order;  // hook cleanup order for multi-site examples
    struct Patched { std::string name, bytes, owner; bool removed = false; };
    std::vector<Patched> patches;
    std::map<std::string, std::vector<std::uint8_t>, std::less<>> bytes;  // original bytes per code ID
    std::map<std::string, std::uintptr_t, std::less<>> data;               // data/vtable ID addresses
    std::map<std::string, std::uint64_t, std::less<>> offsets;             // offset ID values
    Requirements requirements() {
        Requirements r{this, [](void*, const auto&) { return std::string{}; },
            [](void* user, std::string_view name) -> Address {
                auto& self = *static_cast<RuleExampleHost*>(user);
                if (const auto d = self.data.find(name); d != self.data.end()) return {d->second, "verified"};
                // A code ID's address is its byte copy, so mem.read_u8 sees the game's bytes.
                const auto b = self.bytes.find(name);
                if (b == self.bytes.end()) return {0, "unresolved"};
                return {reinterpret_cast<std::uintptr_t>(b->second.data()), "verified"};
            }};
        r.patch = [](void* user, std::string_view name, std::string_view bytes, std::string_view owner,
                     std::string& error) -> std::shared_ptr<void> {
            auto& self = *static_cast<RuleExampleHost*>(user);
            const auto at = self.bytes.find(name);
            if (at == self.bytes.end() || bytes.size() > at->second.size()) { error = "no address on this build"; return {}; }
            auto original = std::make_shared<std::vector<std::uint8_t>>(at->second.begin(), at->second.begin() + bytes.size());
            std::copy(bytes.begin(), bytes.end(), at->second.begin());
            const auto i = self.patches.size();
            self.patches.push_back({std::string(name), std::string(bytes), std::string(owner)});
            return std::shared_ptr<void>(new int(0), [&self, i, original, key = std::string(name)](int* p) {
                delete p; std::copy(original->begin(), original->end(), self.bytes.find(key)->second.begin());
                self.patches[i].removed = true;
            });
        };
        r.value = [](void* user, std::string_view name) -> Value {
            auto& self = *static_cast<RuleExampleHost*>(user);
            const auto o = self.offsets.find(name);
            if (o == self.offsets.end()) return {false, 0, "unresolved"};
            return {true, o->second, "verified"};
        };
        r.rule = [](void* user, std::string_view name, const std::shared_ptr<rules::Rule>& rule,
                    std::string_view owner, std::string& error) -> std::shared_ptr<void> {
            auto& self = *static_cast<RuleExampleHost*>(user);
            const auto at = self.bytes.find(name);
            if (at == self.bytes.end()) { error = "no address on this build"; return {}; }
            if (rule->expect_size) {
                if (rule->expect_size > at->second.size()) { error = "cannot read the game's bytes for `expect`"; return {}; }
                error = rules::check_expect(*rule, at->second.data());
                if (!error.empty()) return {};
            }
            if (rule->returns) rule->return_target = 0x1234;
            const auto i = self.installed.size();
            self.installed.push_back({rule, std::string(name), std::string(owner)});
            return std::shared_ptr<void>(new int(0), [&self, i](int* p) { delete p; self.installed[i].removed = true; self.removed_order.push_back(self.installed[i].name); });
        };
        return r;
    }
    std::size_t live() const {
        return static_cast<std::size_t>(std::count_if(installed.begin(), installed.end(), [](const auto& i) { return !i.removed; }));
    }
    rules::Rule& live_rule(std::string_view name) {
        for (auto& i : installed) if (!i.removed && i.name == name) return *i.rule;
        CHECK(!"no live rule"); return *installed.front().rule;
    }
};

void instant_interact_example(const fs::path& root) {
    const std::vector<std::uint8_t> later{0xC5, 0xFA, 0x11, 0x83, 0xC8, 0x01, 0, 0};  // vmovss [rbx+0x1C8],xmm0
    const char* setup = "KeyGuideButton::InteractionHoldStore";
    const char* refresh = "InteractionUi::RefreshHoldStore";
    {   // Installs both rules, sets the stored float, toggles and tears down.
        const auto dir = root / "on"; copy_example(dir, "instant_interact");
        RuleExampleHost game; game.bytes[setup] = later; game.bytes[refresh] = later;
        Fake fake; ExampleHotkeys keys; keys.attach(fake); approve_native(fake, dir, "instant_interact");
        {
            Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
            CHECK(fake.logged("instant_interact: on: hold time 0 s; Ctrl+Shift+F3 toggles"));
            CHECK(game.installed.size() == 2 && game.live() == 2);
            CHECK(game.installed[0].name == setup && game.installed[1].name == refresh);
            CHECK(game.installed[0].owner == "Instant Interact");
            auto& rule = game.live_rule(setup);
            CHECK(rule.expect_size == 8 && rule.action_count == 1 && rule.condition_count == 0);
            rules::Context c{}; c.xmm[0].f32[0] = 0.5f; c.xmm[0].f32[1] = 7;
            rules::apply(rule, c); CHECK(c.xmm[0].f32[0] == 0 && c.xmm[0].f32[1] == 7 && rule.hits == 1);
            CHECK(keys.key == VK_F3 && keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
            keys.press(); fake.frame(2); native_on(host);
            CHECK(fake.logged("instant_interact: off (prompts already shown"));
            c.xmm[0].f32[0] = 0.5f; rules::apply(rule, c); CHECK(c.xmm[0].f32[0] == 0.5f && rule.hits == 1);
            keys.press(); fake.frame(3); native_on(host);
            rules::apply(game.live_rule(refresh), c); CHECK(c.xmm[0].f32[0] == 0);
        }
        CHECK(game.live() == 0);  // stopping the host removes every rule
    }
    {   // A fixed time from settings.ini.
        const auto dir = root / "fixed"; copy_example(dir, "instant_interact");
        put(dir / "instant_interact/settings.ini", "[InstantInteract]\nDuration=0.25\n");
        RuleExampleHost game; game.bytes[setup] = later; game.bytes[refresh] = later;
        Fake fake; approve_native(fake, dir, "instant_interact");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("instant_interact: on: hold time 0.25 s"));
        CHECK(fake.logged("instant_interact: no toggle key:"));  // this fake host has no hotkeys
        rules::Context c{}; c.xmm[0].f32[0] = 0.5f; rules::apply(game.live_rule(refresh), c); CHECK(c.xmm[0].f32[0] == 0.25f);
    }
    {   // A changed instruction at the second site switches both off.
        const auto dir = root / "moved"; copy_example(dir, "instant_interact");
        RuleExampleHost game; game.bytes[setup] = later;
        game.bytes[refresh] = {0xC5, 0xFA, 0x11, 0x8B, 0xC8, 0x01, 0, 0};
        Fake fake; approve_native(fake, dir, "instant_interact");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("instant_interact: off: InteractionUi::RefreshHoldStore: the game's bytes differ from `expect`"));
        CHECK(game.installed.size() == 1 && game.live() == 0);
    }
    {   // A negative time is refused before any rule.
        const auto dir = root / "negative"; copy_example(dir, "instant_interact");
        put(dir / "instant_interact/settings.ini", "[InstantInteract]\nDuration=-1\n");
        RuleExampleHost game; game.bytes[setup] = later; game.bytes[refresh] = later;
        Fake fake; approve_native(fake, dir, "instant_interact");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("instant_interact: off: Duration must be 0 or more") && game.installed.empty());
    }
}

void gather_rates_example(const fs::path& root) {
    const std::vector<std::uint8_t> site{0x48, 0x8D, 0x95, 0xD0, 0x01, 0, 0, 0x48, 0x8D, 0x8D, 0xB0, 0, 0, 0};
    const char* name = "LootCatch::QuantityReady";
    std::uint8_t creature[0x60]{};
    auto catch_count = [&](rules::Rule& r1, rules::Rule& r2, rules::Rule& r3, std::uint8_t cls) {
        creature[0x5A] = cls;
        rules::Context c{}; c.rax = reinterpret_cast<std::uintptr_t>(creature); c.r8 = 0xFFFFFFFF00000001ull;
        rules::apply(r1, c); rules::apply(r2, c); rules::apply(r3, c);
        return c.r8;
    };
    {
        const auto dir = root / "on"; copy_example(dir, "gather_rates");
        put(dir / "gather_rates/settings.ini", "[Catch]\nBugs=3\nFish=5\n");
        RuleExampleHost game; game.bytes[name] = site;
        Fake fake; ExampleHotkeys keys; keys.attach(fake); approve_native(fake, dir, "gather_rates");
        {
            Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
            CHECK(fake.logged("gather rates: on (bugs x3, fish x5); ctrl+shift+f4 toggles"));
            CHECK(game.installed.size() == 3 && game.live() == 3 && game.installed[0].owner == "Gather catch rates");
            auto& a = *game.installed[0].rule; auto& b = *game.installed[1].rule; auto& c = *game.installed[2].rule;
            // A 32-bit write clears the top half, as the CPU's mov r8d does.
            CHECK(catch_count(a, b, c, 0x80) == 3 && catch_count(a, b, c, 0x23) == 5 && catch_count(a, b, c, 0x83) == 5);
            CHECK(catch_count(a, b, c, 0x10) == 0xFFFFFFFF00000001ull);  // other classes unchanged
            CHECK(a.hits == 1 && b.hits == 1 && c.hits == 1);
            CHECK(keys.key == VK_F4 && keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
            keys.press(); fake.frame(2); native_on(host);
            CHECK(fake.logged("gather rates: off") && catch_count(a, b, c, 0x80) == 0xFFFFFFFF00000001ull);
            keys.press(); fake.frame(3); native_on(host);
            CHECK(catch_count(a, b, c, 0x80) == 3);
        }
        CHECK(game.live() == 0);
    }
    {   // A moved instruction or an out-of-range factor leaves it off.
        const auto dir = root / "moved"; copy_example(dir, "gather_rates");
        RuleExampleHost game; game.bytes[name] = site; game.bytes[name][3] = 0xC0;
        Fake fake; approve_native(fake, dir, "gather_rates");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("gather rates: off: the game's bytes differ from `expect`") && game.installed.empty());
    }
    {
        const auto dir = root / "range"; copy_example(dir, "gather_rates");
        put(dir / "gather_rates/settings.ini", "[Catch]\nBugs=101\n");
        RuleExampleHost game; game.bytes[name] = site;
        Fake fake; approve_native(fake, dir, "gather_rates");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("gather rates: off: Bugs and Fish must be whole numbers from 1 to 100") && game.installed.empty());
    }
}

void infinite_items_example(const fs::path& root) {
    const char* name = "ItemValue::SubtractAmountChecked";
    const std::vector<std::uint8_t> site{0x4C, 0x29, 0xCA, 0xEB, 0x2C};  // sub rdx,r9; jmp
    const auto dir = root / "modes"; copy_example(dir, "infinite_items");
    RuleExampleHost game; game.bytes[name] = site;
    Fake fake; ExampleHotkeys keys; keys.attach(fake); approve_native(fake, dir, "infinite_items");
    auto decrease = [&](rules::Rule& r, std::int64_t old_amount, std::uint64_t by) {
        rules::Context c{}; c.rdx = static_cast<std::uint64_t>(old_amount); c.r9 = by;
        rules::apply(r, c); return c.r9;
    };
    {
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("infinite_items: mode 1 (keep amounts above one); ctrl+f2 cycles modes"));
        CHECK(game.live() == 1 && game.installed[0].owner == "Infinite items");
        auto& r = *game.installed[0].rule;
        CHECK(r.expect_size == 4 && r.enabled);
        CHECK(decrease(r, 5, 1) == 0 && decrease(r, 2, 2) == 0 && decrease(r, 1, 1) == 1);  // the last one goes
        CHECK(keys.key == VK_F2 && keys.modifiers == BSX_KEY_MOD_CTRL);
        keys.press(); fake.frame(2); native_on(host);
        CHECK(fake.logged("infinite_items: mode 2 (never lose any)"));
        CHECK(decrease(r, 1, 1) == 0 && decrease(r, 0, 1) == 1);
        keys.press(); fake.frame(3); native_on(host);
        CHECK(fake.logged("infinite_items: mode 0 (off)") && decrease(r, 5, 1) == 1);
        keys.press(); fake.frame(4); native_on(host);
        CHECK(decrease(r, 5, 1) == 0 && decrease(r, 1, 1) == 1);
    }
    CHECK(game.live() == 0);
    const auto bad = root / "mode"; copy_example(bad, "infinite_items");
    put(bad / "infinite_items/settings.ini", "[InfiniteItems]\nMode=3\n");
    Fake other; approve_native(other, bad, "infinite_items");
    Host host(other.api, bad, game.requirements()); CHECK(host.start()); other.frame(); native_on(host);
    CHECK(other.logged("infinite_items: off: Mode must be 0, 1 or 2"));
}

// Item definitions as the game caches them: manager -> row array -> rows.
struct DefinitionTables {
    struct Row { std::uint64_t pad; std::uint32_t key; std::uint32_t pad2; std::uint64_t max; std::uint64_t rest[4]; };
    struct Manager { std::uintptr_t vtable; std::uint32_t count; std::uint32_t pad; std::uint8_t gap[0x48]; std::uintptr_t* cache; };
    static_assert(offsetof(Row, key) == 8 && offsetof(Row, max) == 0x10, "row layout");
    static_assert(offsetof(Manager, count) == 8 && offsetof(Manager, cache) == 0x58, "manager layout");
    Row rows[4]{}, empty{};
    std::uintptr_t cache[4]{};
    Manager manager{};
    std::uintptr_t slot = 0, empty_slot = 0;
    static constexpr std::uintptr_t vtable = 0x7FF600001000;
    DefinitionTables() {
        manager.vtable = vtable; manager.count = 4; manager.cache = cache;
        for (int i = 0; i < 4; ++i) cache[i] = reinterpret_cast<std::uintptr_t>(&rows[i]);
        cache[3] = reinterpret_cast<std::uintptr_t>(&empty);
        rows[0] = {0, 0x100, 0, 1};       // not stackable: never changed
        rows[1] = {0, 0x101, 0, 50};
        rows[2] = {0, 0xF4C3D, 0, 20};   // Stack Master's excluded ammunition key
        empty_slot = reinterpret_cast<std::uintptr_t>(&empty);
        slot = reinterpret_cast<std::uintptr_t>(&manager);
    }
    void attach(RuleExampleHost& game) {
        game.data["ItemInfoManager::sInstance"] = reinterpret_cast<std::uintptr_t>(&slot);
        game.data["pa::ItemInfoManager::vftable"] = vtable;
        game.data["ItemInfoManager::sEmptyRow"] = reinterpret_cast<std::uintptr_t>(&empty_slot);
        game.offsets["DefinitionTable::Capacity"] = 8; game.offsets["DefinitionTable::CachedRows"] = 0x58;
        game.offsets["DefinitionRow::Key"] = 8; game.offsets["ItemInfo::MaxStackCount"] = 0x10;
    }
};

void stack_limits_example(const fs::path& root) {
    {   // Unlimited: every stackable definition goes to 999,999.
        const auto dir = root / "unlimited"; copy_example(dir, "stack_limits");
        DefinitionTables tables; RuleExampleHost game; tables.attach(game);
        Fake fake; ExampleHotkeys keys; keys.attach(fake); approve_native(fake, dir, "stack_limits");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("stack_limits: mode=unlimited"));
        fake.frame(2); native_on(host);
        CHECK(tables.rows[0].max == 1 && tables.rows[1].max == 999999 && tables.rows[2].max == 999999);
        CHECK(keys.key == VK_F1 && keys.modifiers == BSX_KEY_MOD_CTRL);
    }
    {   // Multiply by 5, skipping the excluded key; a second start in the same game refuses.
        const auto dir = root / "multiply"; copy_example(dir, "stack_limits");
        put(dir / "stack_limits/settings.ini", "[StackLimits]\nMode=multiply\nFactor=5\n");
        DefinitionTables tables; RuleExampleHost game; tables.attach(game);
        Fake fake; approve_native(fake, dir, "stack_limits");
        {
            Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
            fake.frame(2); native_on(host); fake.frame(3); native_on(host);
            CHECK(tables.rows[0].max == 1 && tables.rows[1].max == 250 && tables.rows[2].max == 20);
        }
        CHECK(GetEnvironmentVariableA("BSX_LUA_STACK_LIMITS_MULTIPLIED", nullptr, 0) != 0);
        Fake again; approve_native(again, dir, "stack_limits");
        Host host(again.api, dir, game.requirements()); CHECK(host.start()); again.frame(); native_on(host);
        if (!again.logged("stack_limits: off: multiplier already started in this game"))
            for (const auto& line : again.logs) std::cerr << "second start logged: " << line << '\n';
        CHECK(again.logged("stack_limits: off: multiplier already started in this game"));
        CHECK(tables.rows[1].max == 250);
    }
    {   // Manifest substitution cannot make a native flat-array scan layout-aware.
        const auto dir = root / "entries"; copy_example(dir, "stack_limits");
        DefinitionTables tables; RuleExampleHost game; tables.attach(game);
        game.offsets.erase("DefinitionTable::CachedRows");
        game.offsets["DefinitionTable::RowEntries"] = 0x58;
        Fake fake; approve_native(fake, dir, "stack_limits");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("requires flat DefinitionTable::CachedRows") && tables.rows[1].max == 50);
    }
    {   // No stored address: off with the reason.
        const auto dir = root / "missing"; copy_example(dir, "stack_limits");
        DefinitionTables tables; RuleExampleHost game; tables.attach(game); game.data.erase("ItemInfoManager::sEmptyRow");
        Fake fake; approve_native(fake, dir, "stack_limits");
        Host host(fake.api, dir, game.requirements()); CHECK(host.start()); fake.frame(); native_on(host);
        CHECK(fake.logged("stack_limits: off: ItemInfoManager::sEmptyRow: unresolved") && tables.rows[1].max == 50);
    }
}
