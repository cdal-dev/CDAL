// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct ReadFixture : InventoryFixture {
    unsigned char read_world[0xE8]{}, render[0xF78]{}, weather[0x68]{}, resource[0x28]{}, climate[0x1B0]{};
    unsigned char item_table[0x60]{}, stat_table[0x60]{}, item_row[0x410]{}, stat_row[0xA0]{};
    unsigned char text_pool_mgr[0x70]{}, item_provider[0x28]{}, item_provider2[0x28]{};
    std::uintptr_t item_global = 0, stat_global = 0, empty_row = 0, item_vtable[1] = {0x9999}, text_pool_global = 0;
    std::uintptr_t item_rows[1981]{}, stat_rows[2]{}, item_holder = 0, stat_holder = 0;
    char item_text[258] = "Money_Copper", stat_text[258] = "Hp";
    char text_pool[128] = "\0Copper Coin\0Gold Coin";
    uint32_t field_time[8] = {8,12,34,56,789,1 | (25u << 16),0,0};
    explicit ReadFixture(uint32_t version = 3460) {
        build = version;
        global = at(read_world); set(read_world, 0x30, at(manager)); set(read_world, 0xE0, at(render));
        set(render, build == 2976 ? 0xF68 : 0xF70, at(weather)); set(weather, 0x60, at(resource));
        set(resource, build == 2976 ? 0x18 : 0x20, at(climate));
        set(climate, build == 2976 ? 0x16C : 0x170, 0.25f);
        set(climate, build == 2976 ? 0x168 : 0x16C, 0.5f);
        set(climate, 0x138, 2.5f); set(climate, build == 2976 ? 0x1A4 : 0x1AC, 0.75f);
        item_global = at(item_table); stat_global = at(stat_table);
        set(item_table, 0, at(item_vtable)); set(item_table, 8, uint32_t(1981)); set(item_table, 0x58, at(item_rows));
        set(stat_table, 8, uint32_t(2)); set(stat_table, 0x58, at(stat_rows));
        item_rows[1980] = at(item_row); stat_rows[0] = at(stat_row);
        item_holder = at(item_text); stat_holder = at(stat_text);
        set(item_row, build == 2976 ? 0 : 8, uint32_t(90001));
        // Native lookup uses the compact ordinal, not this serialized definition key.
        // The former equality check failed for the 3460 smoke run's stat_name(0).
        set(stat_row, build == 2976 ? 0 : 8, uint32_t(90001));
        set(item_row, build == 2976 ? 8 : 0, at(&item_holder));
        set(stat_row, build == 2976 ? 8 : 0, at(&stat_holder));
        const auto stack = build == 2976 ? 0x18 : 0x10;
        const auto durability = build == 2976 ? 0x400 : 0x0E;
        const auto category = build == 2976 ? 0xF4 : 0x5A;
        const auto type = build == 2976 ? 0xA3 : 0x37;
        const auto display = build == 2976 ? 0x20 : 0x90;
        set(item_row, stack, int64_t(9007199254740993LL)); set(item_row, durability, uint16_t(65535));
        set(item_row, category, uint16_t(7)); set(item_row, type, uint8_t(4));
        set(item_provider, 0x18, uint32_t(1));
        set(item_provider2, 0x18, uint32_t(13));
        set(item_row, display, at(item_provider));
        text_pool_global = at(text_pool_mgr);
        set(text_pool_mgr, 0x58, at(text_pool));
        set(text_pool_mgr, 0x60, uint32_t(sizeof text_pool));
        for (const auto& [name, offset] : std::map<std::string,uint64_t>{
            {"WorldSystem::RenderManager",0xE0}, {"RenderManager::WeatherState",build == 2976 ? 0xF68u : 0xF70u},
            {"DefinitionTable::Capacity",8}, {"DefinitionTable::CachedRows",0x58},
            {"DefinitionRow::Key",build == 2976 ? 0u : 8u}, {"WeatherState::Resource",0x60},
            {"DefinitionRow::InternalName",build == 2976 ? 8u : 0u},
            {"WeatherResource::Climate",build == 2976 ? 0x18u : 0x20u},
            {"Climate::RainBase",build == 2976 ? 0x16Cu : 0x170u},
            {"Climate::SnowBase",build == 2976 ? 0x168u : 0x16Cu},
            {"Climate::DustTermA",0x138}, {"Climate::DustTermB",build == 2976 ? 0x1A4u : 0x1ACu},
            {"ItemInfo::MaxStackCount",stack}, {"ItemInfo::MaxDurability",durability},
            {"ItemInfo::CategoryRow",category}, {"ItemInfo::ItemType",type},
            {"ItemInfo::DisplayName",display}}) values[name] = {true,offset,"resolved"};
        addresses["ItemInfoManager::sInstance"] = {at(&item_global),"resolved"};
        addresses["pa::ItemInfoManager::vftable"] = {at(item_vtable),"resolved"};
        addresses["ItemInfoManager::sEmptyRow"] = {at(&empty_row),"resolved"};
        addresses["StatusInfo::sTable"] = {at(&stat_global),"resolved"};
        addresses["FieldTime::sClientTime"] = {at(field_time),"resolved"};
        addresses["Localization::sTextPoolManager"] = {at(&text_pool_global),"resolved"};
        // Intentionally non-callable/unreadable: refusing helpers must never touch these.
        for (const char* name : {"ClientActorManager::FindActorScope","ClientActorScope::Release",
                                "ReadLockScope::Acquire","ClientActor::GetCutsceneHandle"})
            addresses[name] = {1,"resolved"};
    }
    std::string manifest() const {
        std::string names;
        for (const auto& entry : addresses) names += (names.empty() ? "" : ",") + std::string("\"") + entry.first + "\"";
        for (const auto& entry : values) names += ",\"" + entry.first + "\"";
        return "{\"name\":\"Reads\",\"version\":\"1\",\"lua_api\":3,\"needs_ids\":[" + names + "]}";
    }
};

// Deterministically mutate after term A has been copied and before term B is
// read. The fake query regions are disjoint; guarded copies remain production.
struct DustReadMutation {
    static thread_local DustReadMutation* current;
    ReadFixture& data;
    bool change_root, changed = false;
    explicit DustReadMutation(ReadFixture& d, bool root) : data(d), change_root(root) { current = this; }
    ~DustReadMutation() { current = nullptr; }
    static bool query(std::uintptr_t address, ReadRegion& out) noexcept {
        auto& t = *current; auto& d = t.data;
        const auto b = d.at(d.climate) + 0x1AC;
        if (!t.changed && address == b) {
            t.changed = true;
            if (t.change_root) d.global = 1;
            else d.set(d.climate, 0x138, 9.0f);
        }
        const auto region = [&](std::uintptr_t base, std::size_t size) {
            if (address < base || address - base >= size) return false;
            out = {base, size, MEM_COMMIT, PAGE_READWRITE}; return true;
        };
        return region(d.at(&d.global), sizeof d.global) || region(d.at(d.read_world), sizeof d.read_world) ||
            region(d.at(d.render), sizeof d.render) || region(d.at(d.weather), sizeof d.weather) ||
            region(d.at(d.resource), sizeof d.resource) || region(d.at(d.climate) + 0x138, sizeof(float)) ||
            region(b, sizeof(float));
    }
};
thread_local DustReadMutation* DustReadMutation::current = nullptr;

void reads(const fs::path& root) {
    unsigned serial = 0;
    const std::string prelude = R"lua(
        local function fails(fn, expected)
            local result, why = fn()
            assert(result == nil and type(why) == 'string' and string.find(why, expected, 1, true), tostring(why))
        end
    )lua";
    auto run = [&](ReadFixture& data, const std::string& source, const std::string& json = "") {
        const auto dir = root / std::to_string(++serial);
        script(dir, "reads", prelude + source, json.empty() ? data.manifest() : json);
        Fake fake; Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame();
        try { on(host); } catch (...) {
            for (const auto& log : fake.logs) std::cerr << log << '\n';
            throw;
        }
    };
    for (uint32_t build : {2976,3392,3424,3446,3460,3462,9999}) {
        ReadFixture data(build);
        run(data, R"lua(
            assert(game.item_name(1980) == 'Money_Copper')
            assert(game.item_display_name(1980) == 'Copper Coin')
            local item = assert(game.item_info(1980))
            assert(item.row == 1980 and item.key == 90001 and item.name == 'Money_Copper' and item.display_name == 'Copper Coin')
            assert(item.max_stack == '9007199254740993' and item.max_durability == 65535)
            assert(item.category_row == 7 and item.item_type == 4)
            assert(game.stat_name(0) == 'Hp')
            local time = assert(game.time())
            assert(time.day == 8 and time.hour == 12 and time.minute == 34 and time.second == 56 and time.millisecond == 789)
            local weather = assert(game.weather())
            assert(weather.rain_base == 0.25 and weather.snow_base == 0.5)
            assert(type(game.stats) == 'table' and game.stats.add == nil and game.stats(game.player()))
            fails(function() return game.actors(1) end, 'requires [Lua] SnapshotProvider=1')
            fails(game.actors, 'requires [Lua] SnapshotProvider=1')
            fails(function() return game.position(1) end, 'requires [Lua] SnapshotProvider=1')
            fails(function() return game.stats.read(1,0) end, 'require [Lua] SnapshotProvider=1')
            fails(game.in_cutscene, 'requires [Lua] SnapshotProvider=1')
            for _, bad in ipairs({-1,65535,1.5,'0',math.huge,0/0}) do
                fails(function() return game.item_name(bad) end,'row/id')
                fails(function() return game.item_info(bad) end,'row/id')
                fails(function() return game.stat_name(bad) end,'row/id')
                fails(function() return game.stats.read(1,bad) end,'stat_id')
            end
            for _, bad in ipairs({0,-1,257,1.5,'1',math.huge,0/0}) do
                fails(function() return game.actors(bad) end,'max must')
            end
            for _, bad in ipairs({0,-1,1.5,'1',math.huge,0/0,9007199254740992}) do
                fails(function() return game.position(bad) end,'actor must')
                fails(function() return game.stats.read(bad,0) end,'actor must')
            end
        )lua");
        // Poison both original name locations and relocate the member on every
        // supported build: a build-selected literal must fail these assertions.
        data.values["DefinitionRow::InternalName"].value = 0x80;
        data.set(data.item_row,build == 2976 ? 8 : 0,std::uintptr_t(1));
        data.set(data.stat_row,build == 2976 ? 8 : 0,std::uintptr_t(1));
        data.set(data.item_row,0x80,data.at(&data.item_holder));
        data.set(data.stat_row,0x80,data.at(&data.stat_holder));
        run(data,"assert(game.item_name(1980) == 'Money_Copper'); "
                 "assert(game.item_info(1980).name == 'Money_Copper'); assert(game.stat_name(0) == 'Hp')");
    }
    // Each new offset is a manifest requirement, including valid zero offsets.
    for (const auto& [id, expression] : std::vector<std::pair<std::string,std::string>>{
        {"DefinitionTable::Capacity","game.stat_name(0)"},
        {"DefinitionTable::CachedRows","game.item_name(1980)"},
        {"DefinitionRow::Key","game.item_info(1980)"},
        {"DefinitionRow::InternalName","game.item_name(1980)"},
        {"DefinitionRow::InternalName","game.item_info(1980)"},
        {"DefinitionRow::InternalName","game.stat_name(0)"},
        {"WeatherState::Resource","game.weather()"}, {"WeatherResource::Climate","game.weather()"},
        {"Climate::RainBase","game.weather()"}, {"Climate::SnowBase","game.weather()"}}) {
        ReadFixture data;
        const auto saved = data.values.at(id), unavailable = Value{false,0,"unresolved"};
        const auto declared = data.manifest();
        data.values.erase(id); const auto unlisted = data.manifest(); data.values[id] = saved;
        run(data,"fails(function() return " + expression + " end,'not listed')",unlisted);
        data.values[id] = unavailable;
        run(data,"fails(function() return " + expression + " end,'unresolved')");
        data.values[id] = saved; data.values[id].status = "scanned";
        run(data,"fails(function() return " + expression + " end,'scanned')");
        data.values.erase(id);
        const auto dir = root / std::to_string(++serial);
        script(dir,"missing","error('must not run')",declared);
        Fake fake; Host host(fake.api,dir,data.requirements()); CHECK(host.start()); fake.frame(); off(host,"needs " + id);
    }
    // Deliberately relocate every new member so literals cannot satisfy the test.
    {
        ReadFixture d;
        d.values["DefinitionTable::Capacity"].value = 0x10;
        d.values["DefinitionTable::CachedRows"].value = 0x48;
        d.values["DefinitionRow::Key"].value = 0x90;
        d.set(d.item_table,8,uint32_t(0)); d.set(d.stat_table,8,uint32_t(0));
        d.set(d.item_table,0x58,std::uintptr_t(0)); d.set(d.stat_table,0x58,std::uintptr_t(0));
        d.set(d.item_table,0x10,uint32_t(1981)); d.set(d.stat_table,0x10,uint32_t(2));
        d.set(d.item_table,0x48,d.at(d.item_rows)); d.set(d.stat_table,0x48,d.at(d.stat_rows));
        d.set(d.item_row,0x90,uint32_t(17)); d.set(d.stat_row,0x90,uint32_t(12345));
        d.values["WeatherState::Resource"].value = 0x48;
        d.values["WeatherResource::Climate"].value = 0x10;
        d.values["Climate::RainBase"].value = 0x150; d.values["Climate::SnowBase"].value = 0x154;
        d.set(d.weather,0x60,std::uintptr_t(0)); d.set(d.resource,0x20,std::uintptr_t(0));
        d.set(d.weather,0x48,d.at(d.resource)); d.set(d.resource,0x10,d.at(d.climate));
        d.set(d.climate,0x170,INFINITY); d.set(d.climate,0x16C,INFINITY);
        d.set(d.climate,0x150,0.75f); d.set(d.climate,0x154,0.125f);
        run(d,"assert(game.item_info(1980).key == 17 and game.stat_name(0) == 'Hp'); "
              "local w=assert(game.weather()); assert(w.rain_base == 0.75 and w.snow_base == 0.125)");
    }
    // Every public helper enforces needs_ids and handles a declared unresolved ID.
    for (const auto& [expression, id] : std::vector<std::pair<std::string,std::string>>{
        {"game.item_name(1980)","ItemInfoManager::sInstance"}, {"game.item_info(1980)","ItemInfoManager::sInstance"},
        {"game.stat_name(0)","StatusInfo::sTable"}, {"game.time()","FieldTime::sClientTime"},
        {"game.weather()","WorldSystem::sInstance"}, {"game.actors(1)","ClientActorManager::FindActorScope"},
        {"game.position(1)","ClientActorManager::FindActorScope"}, {"game.stats.read(1,0)","ClientActorManager::FindActorScope"},
        {"game.in_cutscene()","ClientActor::GetCutsceneHandle"}}) {
        ReadFixture data;
        run(data,"fails(function() return " + expression + " end,'not listed')",R"({"name":"Reads","version":"1","lua_api":3})");
        data.addresses[id] = {0,"unresolved"};
        run(data,"fails(function() return " + expression + " end,'unresolved')");
        const auto json = data.manifest(); data.addresses.erase(id);
        const auto dir = root / std::to_string(++serial);
        script(dir,"missing","error('must not run')",json);
        Fake fake; Host host(fake.api,dir,data.requirements()); CHECK(host.start()); fake.frame(); off(host,"needs " + id);
    }
    {
        // From game build 1.0.0.3999 ClientActor::GetCutsceneHandle (334) has no value. A script that lists it
        // still starts and reads through the stage-reference path ending in
        // ClientSequencerStageManager::GetCutsceneHandle (6324); with any part of that path missing it reports
        // 334 as before.
        ReadFixture data;
        const auto json = data.manifest();
        data.addresses.erase("ClientActor::GetCutsceneHandle");
        for (const char* name : {"ClientSequencerStageManager::GetCutsceneHandle","Actor::CallTransformSyncSlot40",
                                "ClientTransformSyncActorComponent::StageRef_Release"})
            data.addresses[name] = {1,"resolved"};
        run(data,"local r, why = game.in_cutscene(); "
                 "assert(r ~= nil or not (string.find(why,'not listed',1,true) or string.find(why,'GetCutsceneHandle',1,true)), tostring(why))",
            json);
        data.addresses.erase("ClientTransformSyncActorComponent::StageRef_Release");
        const auto dir = root / std::to_string(++serial);
        script(dir,"missing","error('must not run')",json);
        Fake fake; Host host(fake.api,dir,data.requirements()); CHECK(host.start()); fake.frame();
        off(host,"needs ClientActor::GetCutsceneHandle");
    }
    {
        ReadFixture data;
        for (const char* name : {"InventoryItem::Row","InventoryItem::Amount"}) {
            const auto saved = data.values.at(name); data.values.erase(name);
            const auto dir = root / std::to_string(++serial); script(dir,"missing","error('must not run')",inventory_manifest);
            Fake fake; Host host(fake.api,dir,data.requirements()); CHECK(host.start()); fake.frame(); off(host,std::string("needs ")+name);
            data.values[name] = saved;
        }
    }
    const std::string item_fail = "fails(function() return game.item_name(1980) end,'unreadable'); fails(function() return game.item_info(1980) end,'unreadable')";
    { ReadFixture d; d.item_global=1; run(d,item_fail); }
    { ReadFixture d; d.item_rows[1980]=1; run(d,item_fail); }
    { ReadFixture d; d.item_holder=1; run(d,item_fail); }
    { ReadFixture d; d.stat_global=1; run(d,"fails(function() return game.stat_name(0) end,'unreadable')"); }
    { ReadFixture d; d.stat_rows[0]=1; run(d,"fails(function() return game.stat_name(0) end,'unreadable')"); }
    { ReadFixture d; d.stat_holder=1; run(d,"fails(function() return game.stat_name(0) end,'unreadable')"); }
    { ReadFixture d; d.addresses["FieldTime::sClientTime"].value=1; run(d,"fails(game.time,'unreadable')"); }
    { ReadFixture d; d.global=1; run(d,"fails(game.weather,'unreadable')"); }
    { ReadFixture d; d.set(d.weather,0x60,std::uintptr_t(1)); run(d,"fails(game.weather,'unreadable')"); }
    { ReadFixture d; d.set(d.resource,0x20,std::uintptr_t(1)); run(d,"fails(game.weather,'unreadable')"); }
    { ReadFixture d; d.set(d.item_table,8,uint32_t(65536)); d.set(d.stat_table,8,uint32_t(65536));
      run(d,"fails(function() return game.item_name(1980) end,'capacity limit'); fails(function() return game.item_info(1980) end,'capacity limit'); fails(function() return game.stat_name(0) end,'capacity limit')"); }
    { ReadFixture d; run(d,"fails(function() return game.item_info(1981) end,'outside'); fails(function() return game.stat_name(2) end,'outside')"); }
    { ReadFixture d; d.item_rows[1980]=0; d.stat_rows[0]=0;
      run(d,"fails(function() return game.item_name(1980) end,'not loaded'); fails(function() return game.stat_name(0) end,'not loaded')"); }
    { ReadFixture d; d.empty_row=d.at(d.item_row); run(d,"fails(function() return game.item_info(1980) end,'fallback item row')"); }
    { ReadFixture d; d.set(d.item_table,0,d.at(d.equipment_vtable)); run(d,"fails(function() return game.item_name(1980) end,'vtable differs')"); }
    { ReadFixture d; d.set(d.stat_row,8,uint32_t(1)); run(d,"assert(game.stat_name(0) == 'Hp')"); }
    { ReadFixture d; std::memset(d.item_text,'x',257); std::memset(d.stat_text,'x',257);
      run(d,"fails(function() return game.item_name(1980) end,'length limit'); fails(function() return game.item_info(1980) end,'length limit'); fails(function() return game.stat_name(0) end,'length limit')"); }
    for (const auto& [field,value] : std::vector<std::pair<unsigned,uint32_t>>{{1,24},{2,60},{3,60},{4,1000},{5,7}}) {
        ReadFixture d; d.field_time[field]=value; run(d,"fails(game.time,'invalid field time fields')");
    }
    { ReadFixture d; d.set(d.climate,0x170,INFINITY); run(d,"fails(game.weather,'invalid weather fields')"); }
    for (uint32_t build : {0u}) {
        ReadFixture d; d.build=build;
        run(d,"fails(game.time,'exact checked'); fails(game.weather,'exact checked'); fails(function() return game.item_info(1980) end,'exact checked'); fails(function() return game.stat_name(0) end,'exact checked')");
    }
    // 2.05 (1.0.0.3663, 1.0.0.3732): count at +0x28, an array of 0x18-byte entries at +0x20
    // with the row pointer at +8. A script that lists DefinitionTable::CachedRows still works.
    {
        ReadFixture d(3732);
        std::vector<unsigned char> items(1981 * 0x18), stats(2 * 0x18);
        std::memcpy(items.data() + 1980 * 0x18 + 8, &d.item_rows[1980], sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 8, &d.stat_rows[0], sizeof(std::uintptr_t));
        std::memset(d.item_table + 8, 0, 0x58); std::memset(d.stat_table + 8, 0, 0x58);
        d.set(d.item_table, 0x28, uint32_t(1981)); d.set(d.item_table, 0x20, d.at(items.data()));
        d.set(d.stat_table, 0x28, uint32_t(2)); d.set(d.stat_table, 0x20, d.at(stats.data()));
        const auto json = d.manifest();
        d.values.erase("DefinitionTable::CachedRows");
        d.values["DefinitionTable::Capacity"] = {true,0x28,"resolved"};
        d.values["DefinitionTable::RowEntries"] = {true,0x20,"resolved"};
        d.values["DefinitionEntry::Row"] = {true,8,"resolved"};
        run(d,"assert(game.item_name(1980) == 'Money_Copper'); assert(game.stat_name(0) == 'Hp');"
              "fails(function() return game.item_info(1981) end,'outside')", json);
    }
    // 2.06 (1.0.0.3840+): count at +0x28, 0x30-byte entries at +0x20 with DefinitionEntry::InternalName
    // at +0x08 and DefinitionEntry::Row at +0x20 (row's _key is at +0x0).
    {
        ReadFixture d(3840);
        std::vector<unsigned char> items(1981 * 0x30), stats(2 * 0x30);
        const auto ih = d.at(&d.item_holder), sh = d.at(&d.stat_holder);
        std::memcpy(items.data() + 1980 * 0x30 + 0x08, &ih, sizeof(std::uintptr_t));
        std::memcpy(items.data() + 1980 * 0x30 + 0x20, &d.item_rows[1980], sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 0x08, &sh, sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 0x20, &d.stat_rows[0], sizeof(std::uintptr_t));
        d.set(d.item_row, 0, uint32_t(1980));
        d.set(d.stat_row, 0, uint32_t(90001));
        std::memset(d.item_table + 8, 0, 0x58); std::memset(d.stat_table + 8, 0, 0x58);
        d.set(d.item_table, 0x28, uint32_t(1981)); d.set(d.item_table, 0x20, d.at(items.data()));
        d.set(d.stat_table, 0x28, uint32_t(2)); d.set(d.stat_table, 0x20, d.at(stats.data()));
        const auto json = d.manifest();
        d.values.erase("DefinitionTable::CachedRows");
        d.values.erase("DefinitionRow::InternalName");
        d.values["DefinitionTable::Capacity"] = {true, 0x28, "resolved"};
        d.values["DefinitionTable::RowEntries"] = {true, 0x20, "resolved"};
        d.values["DefinitionEntry::Row"] = {true, 0x20, "resolved"};
        d.values["DefinitionEntry::InternalName"] = {true, 0x08, "resolved"};
        d.values["DefinitionRow::Key"] = {true, 0, "resolved"};
        run(d,"assert(game.item_name(1980) == 'Money_Copper'); assert(game.item_info(1980).key == 1980);"
              "assert(game.stat_name(0) == 'Hp');"
              "fails(function() return game.item_info(1981) end,'outside')", json);
    }
    // String copying succeeds with a NUL at a page edge, refuses a crossing read.
    SYSTEM_INFO info{}; GetSystemInfo(&info);
    auto* pages=static_cast<char*>(VirtualAlloc(nullptr,info.dwPageSize*2,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    CHECK(pages); DWORD old=0;
    pages[info.dwPageSize-2]='x'; pages[info.dwPageSize-1]=0;
    CHECK(VirtualProtect(pages+info.dwPageSize,info.dwPageSize,PAGE_NOACCESS,&old));
    { ReadFixture d; d.item_holder=d.at(pages+info.dwPageSize-2); d.stat_holder=d.item_holder;
      run(d,"assert(game.item_name(1980)=='x' and game.stat_name(0)=='x')");
      pages[info.dwPageSize-1]='y'; run(d,item_fail+"; fails(function() return game.stat_name(0) end,'unreadable')"); }
    CHECK(VirtualFree(pages,0,MEM_RELEASE));

    // CharacterInfoManager lookup via game.character_name(row).
    {
        ReadFixture d(3732);
        unsigned char char_table[0x60]{}, char_row[0x40]{}, char_empty[8]{};
        std::uintptr_t char_vtable[1] = {0x7777}, char_holder = 0, char_global = d.at(char_table), char_empty_global = d.at(char_empty);
        char char_text[64] = "TownGuard";
        std::vector<unsigned char> char_entries(10 * 0x18);
        std::uintptr_t row_ptr = d.at(char_row);
        std::memcpy(char_entries.data() + 7 * 0x18 + 8, &row_ptr, sizeof(row_ptr));
        std::uintptr_t fallback_ptr = char_empty_global;
        std::memcpy(char_entries.data() + 8 * 0x18 + 8, &fallback_ptr, sizeof(fallback_ptr));
        d.set(char_table, 0, d.at(char_vtable));
        d.set(char_table, 0x28, uint32_t(10));
        d.set(char_table, 0x20, d.at(char_entries.data()));
        char_holder = d.at(char_text);
        d.set(char_row, 8, uint32_t(4242));
        d.set(char_row, 0, d.at(&char_holder));
        d.addresses["CharacterInfoManager::sInstance"] = {d.at(&char_global), "resolved"};
        d.addresses["pa::CharacterInfoManager::vftable"] = {d.at(char_vtable), "resolved"};
        d.addresses["CharacterInfoManager::sEmptyRow"] = {d.at(&char_empty_global), "resolved"};
        d.values["DefinitionTable::Capacity"] = {true, 0x28, "resolved"};
        d.values["DefinitionTable::RowEntries"] = {true, 0x20, "resolved"};
        d.values["DefinitionEntry::Row"] = {true, 8, "resolved"};
        auto json = d.manifest();
        run(d, "assert(game.character_name(7) == 'TownGuard'); fails(function() return game.character_name(8) end, 'fallback character row'); fails(function() return game.character_name(10) end, 'outside')", json);
        d.set(char_table, 0, d.at(d.equipment_vtable));
        run(d, "fails(function() return game.character_name(7) end, 'character manager vtable differs')", json);
    }
    // Localized display name error/optional contracts and relocation checks.
    {
        ReadFixture d(3732);
        d.values.erase("ItemInfo::DisplayName");
        run(d, "assert(game.item_info(1980).display_name == nil); fails(function() return game.item_display_name(1980) end, 'not listed')");
    }
    {
        ReadFixture d(3732);
        d.addresses["Localization::sTextPoolManager"].status = "scanned";
        run(d, "assert(game.item_info(1980).display_name == nil); fails(function() return game.item_display_name(1980) end, 'scanned')");
        d.addresses["Localization::sTextPoolManager"].status = "resolved";
        d.text_pool_global = 0;
        run(d, "assert(game.item_info(1980).display_name == nil); fails(function() return game.item_display_name(1980) end, 'text pool manager not loaded')");
        d.text_pool_global = d.at(d.text_pool_mgr);
        d.set(d.item_row, 0x90, std::uintptr_t(0));
        run(d, "assert(game.item_info(1980).display_name == nil); fails(function() return game.item_display_name(1980) end, 'empty display name')");
        d.set(d.item_row, 0x90, d.at(d.item_provider));
        d.set(d.item_provider, 0x18, uint32_t(999));
        run(d, "assert(game.item_info(1980).display_name == nil); fails(function() return game.item_display_name(1980) end, 'empty display name')");
    }
    {
        ReadFixture d(3732);
        d.values["ItemInfo::DisplayName"].value = 0x100;
        d.set(d.item_row, 0x100, d.at(d.item_provider2));
        run(d, "assert(game.item_display_name(1980) == 'Gold Coin' and game.item_info(1980).display_name == 'Gold Coin')");
    }
}
