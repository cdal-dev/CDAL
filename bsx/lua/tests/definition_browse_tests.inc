// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct BrowseFixture : ReadFixture {
    unsigned char second_item[0x410]{}, second_stat[0xA0]{}, fallback[8]{}, second_item_provider[0x28]{};
    char second_item_text[32] = "Gold_Coin", second_stat_text[32] = "Stamina";
    std::uintptr_t second_item_holder = 0, second_stat_holder = 0;
    explicit BrowseFixture(uint32_t version = 3460) : ReadFixture(version) {
        second_item_holder = at(second_item_text); second_stat_holder = at(second_stat_text);
        set(second_item, build == 2976 ? 0 : 8, uint32_t(42));
        set(second_stat, build == 2976 ? 0 : 8, uint32_t(55555));
        set(second_item, build == 2976 ? 8 : 0, at(&second_item_holder));
        set(second_stat, build == 2976 ? 8 : 0, at(&second_stat_holder));
        set(second_item_provider, 0x18, uint32_t(13));
        set(second_item, build == 2976 ? 0x20 : 0x90, at(second_item_provider));
        set(item_table, 8, uint32_t(12));
        item_rows[0] = at(item_row); item_rows[2] = at(fallback); item_rows[3] = at(second_item);
        item_rows[4] = at(item_row); empty_row = at(fallback);
        stat_rows[1] = at(second_stat);
    }
};

// Trigger a mutation while the page is copying a name, after an earlier slot
// was read. Region records stay deliberately separate even when the fixture is
// adjacent on the stack, so the hook runs with the ordinary per-call cache.
static std::uintptr_t browse_trigger = 0;
static std::uintptr_t* browse_slot = nullptr;
static std::uintptr_t browse_replacement = 0;
static bool browse_pause = false;
static bool browse_query(std::uintptr_t address, ReadRegion& out) noexcept {
    if (address == browse_trigger && browse_pause) {
        browse_pause = false;
        Sleep(10);
    }
    if (address == browse_trigger && browse_slot) {
        *browse_slot = browse_replacement;
        browse_slot = nullptr;
    }
    return ReadQueries::query(address, out);
}

void definition_browse(const fs::path& root) {
    unsigned serial = 0;
    const std::string prelude = R"lua(
        local function fails(fn, expected)
            local result, why = fn()
            assert(result == nil and type(why) == 'string' and string.find(why, expected, 1, true), tostring(why))
        end
    )lua";
    auto run = [&](BrowseFixture& data, const std::string& source, const std::string& manifest_override = "",
                   ReadQuery query = nullptr, bool slow_probe = false) {
        const auto dir = root / std::to_string(++serial);
        script(dir, "browse", prelude + source, manifest_override.empty() ? data.manifest() : manifest_override);
        Fake fake; Limits limits;
        if (slow_probe) limits.callback_time = std::chrono::milliseconds(500);
        Host host(fake.api, dir, data.requirements(), limits);
        if (query) HostTestAccess::read_query(host, query);
        CHECK(host.start()); fake.frame();
        try { on(host); } catch (...) {
            std::cerr << "definition browse fixture " << serial << '\n';
            for (const auto& log : fake.logs) std::cerr << log << '\n';
            throw;
        }
    };
    for (uint32_t build : {2976,3392,3424,3446,3460,3462,3479}) {
        BrowseFixture data(build);
        run(data, R"lua(
            local first, next_row = game.items.find('Copper', 1)
            assert(#first == 1 and first[1].row == 0 and first[1].key == 90001)
            assert(first[1].name == 'Money_Copper' and first[1].display_name == 'Copper Coin' and next_row == 1)
            local gold, gold_next = game.items.find('gold coin', 1, 0, true)
            assert(#gold == 1 and gold[1].row == 3 and gold[1].name == 'Gold_Coin' and gold[1].display_name == 'Gold Coin' and gold_next == 4)
            local detail = assert(game.item_info(0))
            assert(detail.category_row == 7 and detail.item_type == 4 and detail.max_stack == '9007199254740993' and detail.display_name == 'Copper Coin')
            for _, field in ipairs({'grade','price','weight','equip_slot'}) do
                assert(first[1][field] == nil and detail[field] == nil)
            end
            first[1].name = 'changed copy'
            assert(game.item_name(0) == 'Money_Copper')
            local cursor, found, pages = 0, {}, 0
            repeat
                local page, next_cursor = game.items.find('Copper', 8, cursor)
                assert(page and #page <= 8)
                for _, entry in ipairs(page) do found[#found+1] = entry.row end
                pages = pages + 1; assert(pages <= 12)
                if next_cursor then assert(next_cursor > cursor and next_cursor <= cursor + 8) end
                cursor = next_cursor
            until not cursor
            assert(#found == 2 and found[1] == 0 and found[2] == 4)
            local none, next_cursor = game.items.find('copper', 8, 11)
            assert(#none == 0 and next_cursor == nil)
            local cs_miss = game.items.find('copper', 8, 0, false)
            assert(#cs_miss == 0)
            local ci_page, ci_next = game.items.find('copper', 8, 0, true)
            assert(#ci_page == 2 and ci_page[1].row == 0 and ci_page[2].row == 4 and ci_next == 8)
            fails(function() return game.items.find('copper', 8, 0, 'yes') end, 'ignore_case')
            local end_page, end_cursor = game.items.find('', 1, 12)
            assert(#end_page == 0 and end_cursor == nil)
            local stats, next_stat = game.stats.list(1, 0)
            assert(#stats == 1 and stats[1].row == 0 and stats[1].key == 90001 and stats[1].name == 'Hp')
            assert(stats[1].current == nil and stats[1].maximum == nil)
            assert(next_stat == 1)
            local rest, done = game.stats.list(1, next_stat)
            assert(#rest == 1 and rest[1].row == 1 and rest[1].key == 55555 and rest[1].name == 'Stamina' and done == nil)
            fails(function() return game.stats.read(1, 0) end, 'require [Lua] SnapshotProvider=1')
        )lua");
        // All layout offsets, including the zero-valued name member, come from IDs.
        data.values["DefinitionRow::InternalName"].value = 0x80;
        data.set(data.item_row, 0x80, data.at(&data.item_holder));
        data.set(data.stat_row, 0x80, data.at(&data.stat_holder));
        run(data, "assert(game.items.find('Copper',1)[1].name == 'Money_Copper'); assert(game.stats.list(1)[1].name == 'Hp')");
    }
    // 2.06 (1.0.0.3840+): 0x30-byte entries with DefinitionEntry::InternalName at +0x08 and Row at +0x20.
    {
        BrowseFixture data(3840);
        std::vector<unsigned char> items(12 * 0x30), stats(2 * 0x30);
        const auto ih = data.at(&data.item_holder), ih2 = data.at(&data.second_item_holder);
        const auto sh = data.at(&data.stat_holder), sh2 = data.at(&data.second_stat_holder);
        std::memcpy(items.data() + 0 * 0x30 + 0x08, &ih, sizeof(std::uintptr_t));
        std::memcpy(items.data() + 0 * 0x30 + 0x20, &data.item_rows[0], sizeof(std::uintptr_t));
        std::memcpy(items.data() + 2 * 0x30 + 0x20, &data.item_rows[2], sizeof(std::uintptr_t));
        std::memcpy(items.data() + 3 * 0x30 + 0x08, &ih2, sizeof(std::uintptr_t));
        std::memcpy(items.data() + 3 * 0x30 + 0x20, &data.item_rows[3], sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 0 * 0x30 + 0x08, &sh, sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 0 * 0x30 + 0x20, &data.stat_rows[0], sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 1 * 0x30 + 0x08, &sh2, sizeof(std::uintptr_t));
        std::memcpy(stats.data() + 1 * 0x30 + 0x20, &data.stat_rows[1], sizeof(std::uintptr_t));
        data.set(data.item_row, 0, uint32_t(1980));
        data.set(data.second_item, 0, uint32_t(42));
        data.set(data.stat_row, 0, uint32_t(90001));
        data.set(data.second_stat, 0, uint32_t(55555));
        std::memset(data.item_table + 8, 0, 0x58); std::memset(data.stat_table + 8, 0, 0x58);
        data.set(data.item_table, 0x28, uint32_t(12)); data.set(data.item_table, 0x20, data.at(items.data()));
        data.set(data.stat_table, 0x28, uint32_t(2)); data.set(data.stat_table, 0x20, data.at(stats.data()));
        const auto json = data.manifest();
        data.values.erase("DefinitionTable::CachedRows");
        data.values.erase("DefinitionRow::InternalName");
        data.values["DefinitionTable::Capacity"] = {true, 0x28, "resolved"};
        data.values["DefinitionTable::RowEntries"] = {true, 0x20, "resolved"};
        data.values["DefinitionEntry::Row"] = {true, 0x20, "resolved"};
        data.values["DefinitionEntry::InternalName"] = {true, 0x08, "resolved"};
        data.values["DefinitionRow::Key"] = {true, 0, "resolved"};
        run(data, "local p = game.items.find('Copper', 2); assert(#p == 1 and p[1].name == 'Money_Copper' and p[1].key == 1980);"
                  "local s = game.stats.list(2); assert(#s == 2 and s[1].name == 'Hp' and s[2].name == 'Stamina')", json);
    }
    {
        BrowseFixture data;
        run(data, R"lua(
            for _, bad in ipairs({-1,0,9,1.5,'1',math.huge,0/0}) do
                fails(function() return game.items.find('',bad) end, 'limit must')
                fails(function() return game.stats.list(bad) end, 'limit must')
            end
            for _, bad in ipairs({-1,65536,1.5,'1',math.huge,0/0}) do
                fails(function() return game.items.find('',1,bad) end, 'cursor must')
                fails(function() return game.stats.list(1,bad) end, 'cursor must')
            end
            fails(function() return game.items.find(nil) end, 'substring')
            fails(function() return game.items.find(4) end, 'substring')
            fails(function() return game.items.find(string.rep('x',257)) end, 'substring')
            fails(function() return game.items.find('x' .. string.char(0)) end, 'substring')
            fails(function() return game.items.find('',1,13) end, 'cursor outside')
            fails(function() return game.stats.list(1,3) end, 'cursor outside')
        )lua");
    }
    struct RequirementProbe { const char* name; const char* first; const char* second; };
    const RequirementProbe probes[] = {
        {"ItemInfoManager::sInstance", "game.items.find('')", nullptr},
        {"pa::ItemInfoManager::vftable", "game.items.find('')", nullptr},
        {"ItemInfoManager::sEmptyRow", "game.items.find('')", nullptr},
        {"StatusInfo::sTable", "game.stats.list()", nullptr},
        {"DefinitionTable::Capacity", "game.items.find('')", "game.stats.list()"},
        {"DefinitionTable::CachedRows", "game.items.find('')", "game.stats.list()"},
        {"DefinitionRow::Key", "game.items.find('')", "game.stats.list()"},
        {"DefinitionRow::InternalName", "game.items.find('')", "game.stats.list()"}};
    for (const auto& probe : probes) {
        const std::string name = probe.name;
        const auto checks = [&](const char* reason) {
            std::string source = "fails(function() return " + std::string(probe.first) + " end,'" + reason + "');";
            if (probe.second) source += "fails(function() return " + std::string(probe.second) + " end,'" + reason + "');";
            return source;
        };
        BrowseFixture data;
        const bool offset = data.values.count(name) != 0;
        if (offset) {
            auto saved = data.values.at(name); data.values.erase(name); auto unlisted = data.manifest(); data.values[name] = saved;
            run(data, checks("not listed"), unlisted);
            data.values[name] = {false,0,"unresolved"}; run(data, checks("unresolved"));
            data.values[name] = saved; data.values[name].status = "scanned";
            run(data, checks("scanned"));
        } else {
            auto saved = data.addresses.at(name); data.addresses.erase(name); auto unlisted = data.manifest(); data.addresses[name] = saved;
            run(data, checks("not listed"), unlisted);
            data.addresses[name] = {0,"unresolved"}; run(data, checks("unresolved"));
            data.addresses[name] = saved; data.addresses[name].status = "scanned";
            run(data, checks("scanned"));
        }
        // Every requirement refuses before the first game read: with an
        // unreadable table root the reason is still the scan-only ID.
        data.item_global = 1; data.stat_global = 1;
        run(data, checks("scanned"));
    }
    { BrowseFixture d; d.build = 0; d.item_global = 1; d.stat_global = 1;
      run(d,"fails(function() return game.items.find('') end,'exact checked'); fails(function() return game.stats.list() end,'exact checked')"); }
    { BrowseFixture d; d.item_global = 0; d.stat_global = 0;
      run(d,"fails(function() return game.items.find('') end,'not loaded'); fails(function() return game.stats.list() end,'not loaded')"); }
    { BrowseFixture d; d.set(d.item_table,0,d.at(d.equipment_vtable));
      run(d,"fails(function() return game.items.find('') end,'vtable differs')"); }
    { BrowseFixture d; d.set(d.item_table,8,uint32_t(65536)); d.set(d.stat_table,8,uint32_t(65536));
      run(d,"fails(function() return game.items.find('') end,'capacity limit'); fails(function() return game.stats.list() end,'capacity limit')"); }
    { BrowseFixture d; d.set(d.item_table,0x58,std::uintptr_t(0)); d.set(d.stat_table,0x58,std::uintptr_t(0));
      run(d,"fails(function() return game.items.find('') end,'cache not loaded'); fails(function() return game.stats.list() end,'cache not loaded')"); }
    { BrowseFixture d; d.item_rows[0] = 1; d.stat_rows[0] = 1;
      run(d,"fails(function() return game.items.find('') end,'unreadable'); fails(function() return game.stats.list() end,'unreadable')"); }
    { BrowseFixture d; d.item_holder = 1; d.stat_holder = 1;
      run(d,"fails(function() return game.items.find('') end,'unreadable'); fails(function() return game.stats.list() end,'unreadable')"); }
    { BrowseFixture d; d.item_text[0] = 0; d.stat_text[0] = 0;
      run(d,"fails(function() return game.items.find('') end,'empty internal name'); fails(function() return game.stats.list() end,'empty internal name')"); }
    { BrowseFixture d; std::memset(d.item_text,'x',257); std::memset(d.stat_text,'x',257);
      run(d,"fails(function() return game.items.find('') end,'length limit'); fails(function() return game.stats.list() end,'length limit')"); }
    { BrowseFixture d; d.set(d.item_table,8,uint32_t(0)); d.set(d.item_table,0x58,std::uintptr_t(0));
      d.set(d.stat_table,8,uint32_t(0)); d.set(d.stat_table,0x58,std::uintptr_t(0));
      run(d,"local a,n=game.items.find(''); assert(#a==0 and n==nil); local b,m=game.stats.list(); assert(#b==0 and m==nil)"); }
    {
        BrowseFixture d; ReadQueries queries;
        for (const auto& [p, n] : std::vector<std::pair<const void*,std::size_t>>{
            {&d.item_global,sizeof d.item_global}, {d.item_table,sizeof d.item_table}, {d.item_rows,sizeof d.item_rows},
            {d.item_row,sizeof d.item_row}, {&d.item_holder,sizeof d.item_holder}, {d.item_text,sizeof d.item_text},
            {&d.empty_row,sizeof d.empty_row}}) queries.add(p,n);
        browse_trigger = d.at(d.item_text); browse_slot = &d.item_rows[0]; browse_replacement = 0;
        run(d,"fails(function() return game.items.find('',1) end,'changed during read')", "", browse_query);
        CHECK(browse_slot == nullptr);
    }
    {
        BrowseFixture d; ReadQueries queries;
        for (const auto& [p, n] : std::vector<std::pair<const void*,std::size_t>>{
            {&d.item_global,sizeof d.item_global}, {d.item_table,sizeof d.item_table}, {d.item_rows,sizeof d.item_rows},
            {d.item_row,sizeof d.item_row}, {&d.item_holder,sizeof d.item_holder}, {d.item_text,sizeof d.item_text},
            {&d.empty_row,sizeof d.empty_row}}) queries.add(p,n);
        d.item_rows[1] = d.at(d.item_row);
        browse_trigger = d.at(d.item_text); browse_slot = nullptr; browse_pause = true;
        run(d,"local p,n=game.items.find('',8); assert(#p==1 and n==1)", "", browse_query, true);
        CHECK(!browse_pause);
    }
    {
        // Swap a visited row's text pointer to an equal-content buffer while a
        // later slot's name is copied; the page must see the changed storage.
        BrowseFixture d; ReadQueries queries;
        char same[32] = "Money_Copper";
        for (const auto& [p, n] : std::vector<std::pair<const void*,std::size_t>>{
            {&d.item_global,sizeof d.item_global}, {d.item_table,sizeof d.item_table}, {d.item_rows,sizeof d.item_rows},
            {d.item_row,sizeof d.item_row}, {&d.item_holder,sizeof d.item_holder}, {d.item_text,sizeof d.item_text},
            {&d.empty_row,sizeof d.empty_row}, {d.second_item,sizeof d.second_item},
            {&d.second_item_holder,sizeof d.second_item_holder}, {d.second_item_text,sizeof d.second_item_text},
            {same,sizeof same}}) queries.add(p,n);
        browse_trigger = d.at(d.second_item_text); browse_slot = &d.item_holder; browse_replacement = d.at(same);
        run(d,"fails(function() return game.items.find('',8) end,'changed during read')", "", browse_query);
        CHECK(browse_slot == nullptr);
    }
    // A declared missing root turns the script off at load for each helper.
    for (const char* id : {"ItemInfoManager::sInstance", "StatusInfo::sTable"}) {
        BrowseFixture d; const auto declared = d.manifest(); d.addresses.erase(id);
        const auto dir = root / std::to_string(++serial);
        script(dir, "missing", "error('must not run')", declared);
        Fake fake; Host host(fake.api, dir, d.requirements()); CHECK(host.start()); fake.frame();
        off(host, std::string("needs ") + id);
    }
    {
        BrowseFixture d;
        run(d,"assert(game.items == nil and type(game.stats) == 'function')", R"({"name":"Old","version":"1","lua_api":2})");
    }
}
