// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Run the shipped folders with the real sandbox and synthetic game objects.
struct JournalFixture : PositionFixture {
    ReadFixture reads;
    JournalFixture() {
        global = at(reads.read_world);
        set(reads.read_world, 0x30, at(manager));
        addresses["FieldTime::sClientTime"] = reads.addresses.at("FieldTime::sClientTime");
        for (const char* name : {"WorldSystem::RenderManager", "RenderManager::WeatherState",
                "WeatherState::Resource", "WeatherResource::Climate", "Climate::RainBase", "Climate::SnowBase"})
            values[name] = reads.values.at(name);
    }
};

void add_demo_names(InventoryFixture& target, ReadFixture& names) {
    for (const char* name : {"ItemInfoManager::sInstance", "pa::ItemInfoManager::vftable", "ItemInfoManager::sEmptyRow"})
        target.addresses[name] = names.addresses.at(name);
    for (const char* name : {"DefinitionTable::Capacity", "DefinitionTable::CachedRows", "DefinitionRow::Key", "DefinitionRow::InternalName"})
        target.values[name] = names.values.at(name);
}

std::string demo_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary); CHECK(bool(in));
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void travel_journal_demo(const fs::path& root) {
    copy_example(root, "travel_journal");
    put(root / "travel_journal/settings.ini", "[TravelJournal]\nNote=Mountain camp\n");
    JournalFixture data; ExampleHotkeys keys; Fake fake; keys.attach(fake);
    const auto path = root / "travel_journal/data/journal.txt";
    CHECK(!fs::exists(path)); // the example ships no data/ folder
    {
        Host host(fake.api, root, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        HostTestAccess::set_wall_time(host, 1709164800); // 2024-02-29 00:00:00 UTC
        CHECK(keys.key == VK_F2 && keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        keys.press(); fake.frame(2); on(host);
        HostTestAccess::finish_writes(host);
        const auto first = demo_file(path);
        CHECK(first.find("utc=2024-02-29T00:00:00Z unix=1709164800") == 0);
        CHECK(first.find(" | day=8 12:34:56 | x=1002 | y=5 | z=-997") != std::string::npos);
        CHECK(first.find(" | rain=0.25 | snow=0.5 | note=Mountain camp\n") != std::string::npos);
        CHECK(fake.logged("distance=first entry or previous position unavailable"));
        data.set(data.transform, 0xb4, 12.0f);
        HostTestAccess::set_wall_time(host, 1709251200); // 2024-03-01 00:00:00 UTC
        keys.press(); fake.frame(3); on(host);
        CHECK(fake.logged("distance=10.000 game units"));
        HostTestAccess::finish_writes(host);
        const auto two = demo_file(path);
        CHECK(std::count(two.begin(), two.end(), '\n') == 2);
        CHECK(two.find("utc=2024-03-01T00:00:00Z unix=1709251200") != std::string::npos);
        data.global = 0; keys.press(); fake.frame(4); on(host);
        HostTestAccess::finish_writes(host);
        CHECK(fake.logged("position unavailable (no world yet)") && demo_file(path) == two);
        data.global = data.at(data.reads.read_world); data.reads.field_time[1] = 24;
        keys.press(); fake.frame(5); on(host);
        HostTestAccess::finish_writes(host);
        CHECK(fake.logged("game time unavailable (invalid field time fields)") && demo_file(path) == two);
        data.reads.field_time[1] = 12; data.set(data.reads.weather, 0x60, std::uintptr_t(0));
        keys.press(); fake.frame(6); on(host);
        HostTestAccess::finish_writes(host);
        CHECK(fake.logged("weather unavailable (") && demo_file(path) == two);
        data.set(data.reads.weather, 0x60, data.at(data.reads.resource));
        HostTestAccess::set_wall_time(host, -1); keys.press(); fake.frame(7); on(host);
        HostTestAccess::finish_writes(host);
        CHECK(fake.logged("real time is outside 1970..9999") && demo_file(path) == two);
    }
    { // Reload restores the previous rounded position from the journal.
        Host host(fake.api, root, data.requirements()); CHECK(host.start()); fake.frame(7); on(host);
        data.set(data.transform, 0xb4, 22.0f); keys.press(); fake.frame(8); on(host);
        CHECK(example_log_count(fake, "distance=10.000 game units") == 2);
        std::string old;
        for (unsigned i = 0; i < 510; ++i) old += "old " + std::to_string(i) + "\n";
        HostTestAccess::finish_writes(host);
        put(path, old); keys.press(); fake.frame(9); on(host);
        HostTestAccess::finish_writes(host);
        const auto capped = demo_file(path);
        CHECK(std::count(capped.begin(), capped.end(), '\n') == 500);
        CHECK(capped.find("old 11\n") == 0 && capped.find("old 510\n") == std::string::npos);
        CHECK(capped.size() <= 65536 && capped.find("utc=") != std::string::npos);
        std::string near_limit;
        for (unsigned i = 0; i < 498; ++i) near_limit += std::string(130, 'a') + "\n";
        near_limit += std::string(290, 'b') + "\n";
        CHECK(near_limit.size() == 65529);
        HostTestAccess::finish_writes(host);
        put(path, near_limit); keys.press(); fake.frame(10); on(host);
        HostTestAccess::finish_writes(host);
        const auto bounded = demo_file(path);
        CHECK(bounded.size() <= 65536 && bounded.find("utc=") != std::string::npos);
        CHECK(std::count(bounded.begin(), bounded.end(), '\n') == 499);
        HostTestAccess::finish_writes(host);
        put(path, "partial line"); keys.press(); fake.frame(11); on(host);
        HostTestAccess::finish_writes(host);
        CHECK(fake.logged("journal has an incomplete last line") && demo_file(path) == "partial line");
    }
    { // No journal yet: the first entry creates it.
        const auto dir = root / "missing"; copy_example(dir, "travel_journal");
        const auto missing = dir / "travel_journal/data/journal.txt";
        CHECK(!fs::exists(missing)); JournalFixture d; ExampleHotkeys k; Fake f; k.attach(f);
        Host host(f.api, dir, d.requirements()); CHECK(host.start()); f.frame(); k.press(); f.frame(2); on(host);
        HostTestAccess::finish_writes(host);
        const auto journal = demo_file(missing);
        CHECK(fs::exists(missing) && std::count(journal.begin(), journal.end(), '\n') == 1);
        CHECK(f.logged("first entry or previous position unavailable"));
    }
    { // A truncated note keeps complete UTF-8 characters.
        const auto dir = root / "utf8"; copy_example(dir, "travel_journal");
        put(dir / "travel_journal/settings.ini", "[TravelJournal]\nNote=" + std::string(47, 'a') + "\xC3\xA9\n");
        JournalFixture d; ExampleHotkeys k; Fake f; k.attach(f);
        Host host(f.api, dir, d.requirements()); CHECK(host.start()); f.frame(); k.press(); f.frame(2); on(host);
        HostTestAccess::finish_writes(host);
        const auto entry = demo_file(dir / "travel_journal/data/journal.txt");
        CHECK(entry.find("note=" + std::string(47, 'a') + "\n") != std::string::npos);
        CHECK(entry.find("\xC3") == std::string::npos);
    }
}

void supply_check_demo(const fs::path& root) {
    {
        const auto dir = root / "multi"; copy_example(dir, "supply_check");
        put(dir / "supply_check/settings.ini", "[SupplyCheck]\nRows=1980, 0\nMin=8\nIntervalMinutes=2\n");
        ReadFixture data; Fake fake; Host host(fake.api, dir, data.requirements());
        CHECK(host.start()); fake.frame(); on(host);
        CHECK(HostTestAccess::timer_between(host, "supply_check", 118000, 120000));
        bsx_save_loaded_event loaded{sizeof loaded,108,1,5,nullptr};
        fake.send(BSX_EVENT_SAVE_LOADED, &loaded); fake.frame(2); fake.frame(3); fake.frame(4); on(host);
        CHECK(fake.logged("low on: Money_Copper=7, row 0 (name unavailable:"));
        data.global = 0;
        fake.send(BSX_EVENT_SAVE_LOADED, &loaded); fake.frame(5); fake.frame(6); fake.frame(7); on(host);
        CHECK(fake.logged("row 1980 count unavailable (no world yet)"));
    }
    {
        const auto dir = root / "timer"; copy_example(dir, "supply_check");
        put(dir / "supply_check/settings.ini", "[SupplyCheck]\nRows=1980\nMin=7\nIntervalMinutes=1\n");
        ReadFixture data; Fake fake; Host host(fake.api, dir, data.requirements());
        CHECK(host.start()); fake.frame(); on(host);
        bsx_save_loaded_event loaded{sizeof loaded,108,1,5,nullptr};
        fake.send(BSX_EVENT_SAVE_LOADED, &loaded); fake.frame(2); on(host);
        CHECK(example_log_count(fake, "supply check:") == 0); // exactly at the minimum is silent
        data.set(data.slots0, 0x10, INT64_MAX); data.set(data.slots1, 0x10, int64_t(0));
        fake.send(BSX_EVENT_SAVE_LOADED, &loaded); fake.frame(3); on(host);
        CHECK(example_log_count(fake, "supply check:") == 0); // no lossy 64-bit conversion
        data.set(data.slots0, 0x10, int64_t(3));
        HostTestAccess::expire_timers(host, "supply_check"); fake.frame(4); fake.frame(5); on(host);
        CHECK(fake.logged("low on: Money_Copper=3") && HostTestAccess::timers(host) == 1);
    }
    {
        const auto dir = root / "invalid"; copy_example(dir, "supply_check");
        put(dir / "supply_check/settings.ini", "[SupplyCheck]\nRows=1,,2\n");
        ReadFixture data; Fake fake; Host host(fake.api, dir, data.requirements());
        CHECK(host.start()); fake.frame(); on(host);
        CHECK(fake.logged("Rows contains an empty row") && HostTestAccess::timers(host) == 0);
    }
    {
        const auto dir = root / "unavailable"; copy_example(dir, "supply_check");
        put(dir / "supply_check/settings.ini", "[SupplyCheck]\nRows=1980\n");
        ReadFixture data; Fake fake; fake.unavailable = BSX_EVENT_SAVE_LOADED;
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(fake.logged("save_loaded unavailable") && HostTestAccess::timers(host) == 1);
    }
}

void gear_report_demo(const fs::path& root) {
    {
        const auto dir = root / "normal"; copy_example(dir, "gear_report");
        SnapshotFixture data; ReadFixture names; add_demo_names(data, names);
        names.item_rows[43] = names.at(names.item_row);
        data.set(data.slots1, 8, uint16_t(42));
        ExampleHotkeys keys; Fake fake; keys.attach(fake);
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame(); on(host);
        CHECK(keys.key == VK_F1 && keys.modifiers == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        keys.press(); fake.frame(2); fake.frame(3); fake.frame(4); on(host);
        CHECK(fake.logged("slot=3 name=Money_Copper ItemNo=333"));
        keys.press(); fake.frame(5); // A second press must not start another report.
        for (unsigned i = 0; i < 2; ++i) {
            CHECK(HostTestAccess::timer_between(host, "gear_report", 0, 250));
            HostTestAccess::expire_timers(host, "gear_report"); fake.frame(6 + i * 2); fake.frame(7 + i * 2);
        }
        on(host);
        CHECK(fake.logged("slot=4 name=Money_Copper ItemNo=444"));
        CHECK(fake.logged("2 distinct inventory rows"));
        CHECK(example_log_count(fake, "gear report:") == 3 && HostTestAccess::timers(host) == 0);
        data.global = 0; keys.press(); fake.frame(20); on(host);
        CHECK(fake.logged("equipment unavailable (no world yet)"));
    }
    {
        const auto dir = root / "limit"; copy_example(dir, "gear_report");
        SnapshotFixture data; ReadFixture names; add_demo_names(data, names);
        std::vector<unsigned char> equipped(25 * 0xD0);
        for (unsigned i = 0; i < 25; ++i) {
            data.set(equipped.data(), i * 0xD0, i == 0 ? UINT64_MAX : uint64_t(i + 1));
            data.set(equipped.data(), i * 0xD0 + 8, uint16_t(i == 0 ? 0 : 1980));
            data.set(equipped.data(), i * 0xD0 + 0x10, int64_t(1));
            data.set(equipped.data(), i * 0xD0 + 0xC8, uint16_t(i + 1));
        }
        data.set(data.storage, 8, data.at(equipped.data()));
        data.set(data.storage, 0x10, uint32_t(25)); data.set(data.storage, 0x14, uint32_t(25));
        ExampleHotkeys keys; Fake fake; keys.attach(fake);
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame();
        keys.press(); fake.frame(2); fake.frame(3); fake.frame(4); on(host);
        CHECK(fake.logged("slot=1 name=row 0 (name unavailable:") && fake.logged("ItemNo=unassigned"));
        for (unsigned i = 0; i < 21; ++i) {
            HostTestAccess::reset_log_window(host);
            HostTestAccess::expire_timers(host, "gear_report"); fake.frame(5 + i * 2); fake.frame(6 + i * 2);
        }
        on(host); CHECK(example_log_count(fake, "gear report:") == 20);
        CHECK(fake.logged("7 more equipped items omitted") && fake.logged("1 distinct inventory rows"));
        CHECK(HostTestAccess::timers(host) == 0 && data.builders == 0 && data.installs == 0);
    }
    {
        const auto dir = root / "inventory-fails"; copy_example(dir, "gear_report");
        SnapshotFixture data; ReadFixture names; add_demo_names(data, names);
        ExampleHotkeys keys; Fake fake; keys.attach(fake);
        Host host(fake.api, dir, data.requirements()); CHECK(host.start()); fake.frame();
        keys.press(); fake.frame(2); // equipment was copied
        data.set(data.holder, 8, std::uintptr_t(0)); // inventory fails independently
        fake.frame(3); fake.frame(4); on(host);
        for (unsigned i = 0; i < 3; ++i) {
            HostTestAccess::reset_log_window(host);
            HostTestAccess::expire_timers(host, "gear_report"); fake.frame(5 + i * 2); fake.frame(6 + i * 2);
        }
        on(host); CHECK(fake.logged("inventory unavailable (") && fake.logged("owner"));
    }
}

void d9_demo_examples(const fs::path& root) {
    check_example_manifest("travel_journal", {"WorldSystem::sInstance", "WorldSystem::ActorManager", "ClientActorManager::ControlledActor",
        "pa::ClientActorManager::vftable", "pa::ClientChildOnlyInGameActor::vftable", "Actor::Components", "ActorComponents::TransformSync",
        "pa::ClientTransformSyncActorComponent::vftable", "CommonTransformSyncActorComponent::TransformSnapshot", "ClientTransformSyncActorComponent::Owner",
        "TransformSnapshot::RelativeFrame", "FieldTime::sClientTime", "WorldSystem::RenderManager", "RenderManager::WeatherState",
        "WeatherState::Resource", "WeatherResource::Climate", "Climate::RainBase", "Climate::SnowBase"});
    check_example_manifest("supply_check", {"WorldSystem::sInstance", "WorldSystem::ActorManager", "ClientActorManager::ControlledActor",
        "Actor::Components", "ActorComponents::Inventory", "pa::ClientInventoryActorComponent::vftable", "InventoryHolder::Buckets",
        "InventoryHolder::BucketCount", "InventoryBucket::SlotCount", "InventoryItem::Stride", "InventoryItem::Row", "InventoryItem::Amount",
        "ItemInfoManager::sInstance", "pa::ItemInfoManager::vftable", "ItemInfoManager::sEmptyRow", "DefinitionTable::Capacity",
        "DefinitionTable::CachedRows", "DefinitionRow::Key", "DefinitionRow::InternalName"});
    check_example_manifest("gear_report", {"WorldSystem::sInstance", "WorldSystem::ActorManager", "ClientActorManager::ControlledActor",
        "pa::ClientActorManager::vftable", "pa::ClientNormalInGameActor::vftable", "pa::ClientChildOnlyInGameActor::vftable", "Actor::Key",
        "Actor::Components", "ActorComponents::Inventory", "ActorComponents::Equipment", "pa::ClientInventoryActorComponent::vftable",
        "pa::ClientEquipSlotActorComponent::vftable", "InventoryHolder::Buckets", "InventoryHolder::BucketCount", "InventoryBucket::SlotCount",
        "InventoryItem::Stride", "InventoryItem::Row", "InventoryItem::Amount", "InventoryBucket::Tag", "InventoryItem::ItemNo",
        "CommonEquipSlotActorComponent::StorageOffset", "EquipmentSlotRecord::Stride", "EquipmentSlotRecord::SlotTag",
        "ItemInfoManager::sInstance", "pa::ItemInfoManager::vftable", "ItemInfoManager::sEmptyRow", "DefinitionTable::Capacity",
        "DefinitionTable::CachedRows", "DefinitionRow::Key", "DefinitionRow::InternalName"});
    travel_journal_demo(root / "journal");
    supply_check_demo(root / "supply");
    gear_report_demo(root / "gear");
}
