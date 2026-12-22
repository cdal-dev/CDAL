// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct RequestFixture : ChangeFixture {
    static RequestFixture* current;
    unsigned char type[2]{0, 1};
    unsigned builders = 0, send_calls = 0, installs = 0, constructs = 0, copies = 0, destroys = 0;
    bool installed = false, install_failure = false;
    std::string mode;
    std::uint16_t packet_id = 0, derived_bucket = 7;
    std::int32_t send_status = 0;
    std::array<std::uintptr_t, 7> forwarded{};
    static void* construct(void* p) { ++current->constructs; std::memset(p, 0, 0xC8); return p; }
    static void* copy(void* p, const void* src) { ++current->copies; std::memcpy(p, src, 0xC8); return p; }
    static void destroy(void*) { ++current->destroys; }
    static void* get_holder(void* actor) { CHECK(actor == current->actor); return current->holder; }
    static const void* get_item(void* holder, std::uint16_t bucket, std::int16_t index) {
        CHECK(holder == current->holder && bucket == 7 && index == 0); return current->slots0;
    }
    static std::uint16_t* item_bucket(void* holder, std::uint16_t* out, std::uint16_t row, std::uint8_t selector) {
        CHECK(holder == current->holder && row == 1980 && selector == 0); *out = current->derived_bucket; return out;
    }
    static std::int32_t* sender(void* framework, std::int32_t* out, std::uint32_t session,
                                const std::uint8_t* packet, std::uint16_t bytes, std::uint8_t flag, std::uint16_t selector,
                                std::uint64_t reserved_scratch) {
        auto& f = *current; ++f.send_calls;
        CHECK(reserved_scratch == 0);
        f.forwarded = {at(framework), at(out), session, at(packet), bytes, flag, selector};
        if (f.mode == "sender-fault") write_bad(1);
        if (f.mode == "sender-throw") throw std::runtime_error("sender throw");
        if (f.mode == "nested-send" && f.send_calls == 1) observe_send(sender, framework, out, session, packet, bytes, flag, selector);
        if (out != reinterpret_cast<std::int32_t*>(1)) *out = f.send_status;
        return f.mode == "other-result" ? reinterpret_cast<std::int32_t*>(2) : out;
    }
    static void emit() {
        auto& f = *current;
        if (f.mode == "skip") return;
        std::uint8_t packet[11]{}; std::memcpy(packet, &f.packet_id, 2);
        if (f.mode == "wrong") packet[0] ^= 1;
        std::int32_t status = -1;
        auto call = [&] { return observe_send(sender, reinterpret_cast<void*>(0x12345678), &status, 4, packet, 11, 0, 0x10); };
        if (f.mode == "cross-thread") { std::thread t([&] { CHECK(in_flight_request == nullptr); call(); }); t.join(); return; }
        CHECK(in_flight_request != nullptr);
        CHECK(call() == &status || f.mode == "other-result");
        if (f.mode == "multiple") call();
    }
    static std::int32_t* equip(void* actor, std::int32_t* out, const void* view, std::uint16_t tag) {
        auto& f = *current; ++f.builders;
        CHECK(actor == f.actor && tag == 3 && view != f.slots0);
        std::uint16_t index = 99; std::memcpy(&index, static_cast<const unsigned char*>(view) + 0xCA, 2);
        CHECK(index == 0 && std::memcmp(view, f.slots0, 0xC8) == 0);
        f.packet_id = f.build == 2976 ? 0x86D : 0x87B;
        if (f.mode == "builder-fault") write_bad(1);
        emit(); *out = 0; return out; // Deliberately discard sender status, like native 34/35.
    }
    static std::int32_t* unequip(void* actor, std::int32_t* out, std::uint16_t tag) {
        auto& f = *current; ++f.builders; CHECK(actor == f.actor && tag == 3);
        f.packet_id = f.build == 2976 ? 0x848 : 0x92F; emit(); *out = 0; return out;
    }
    RequestFixture() {
        current = this;
        for (const char* name : {"ClientRequest::EquipPacketKind", "ClientRequest::UnequipPacketKind", "ClientRequest::UseItemPacketKind"})
            values[name] = {true, 0, "resolved"};
        set(actor, 0x88, at(type)); set(holder, 8, at(actor)); set(equipment, 8, at(actor));
        set(bucket0, 0x10, std::uint16_t(7)); set(bucket1, 0x10, std::uint16_t(9));
        set(storage, 0x14, std::uint32_t(2));
        set(slots0, 0, std::uint64_t(1234567890123456789ULL));
        set(equipped, 0, std::uint64_t(1234567890123456789ULL)); set(equipped, 8, std::uint16_t(1980));
        values["EquipmentSlotRecord::Stride"] = {true, 0xD0, "resolved"};
        values["EquipmentSlotRecord::SlotTag"] = {true, 0xC8, "resolved"};
        values["Actor::Key"] = {true, 0x60, "resolved"}; set(actor, 0x60, std::uint32_t(77));
        addresses["ActorEquipment::RequestEquipItem"] = {reinterpret_cast<std::uintptr_t>(&equip), "resolved"};
        addresses["ActorEquipment::RequestUnequipItem"] = {reinterpret_cast<std::uintptr_t>(&unequip), "resolved"};
        addresses["Inventory::GetHolder"] = {reinterpret_cast<std::uintptr_t>(&get_holder), "resolved"};
        addresses["Inventory::GetItem"] = {reinterpret_cast<std::uintptr_t>(&get_item), "resolved"};
        addresses["Inventory::GetBucketForItemRow"] = {reinterpret_cast<std::uintptr_t>(&item_bucket), "resolved"};
        addresses["UsableItem::Construct"] = {reinterpret_cast<std::uintptr_t>(&construct), "resolved"};
        addresses["UsableItem::Copy"] = {reinterpret_cast<std::uintptr_t>(&copy), "resolved"};
        addresses["UsableItem::Destroy"] = {reinterpret_cast<std::uintptr_t>(&destroy), "resolved"};
        addresses["ClientRequest::SendPacket"] = {reinterpret_cast<std::uintptr_t>(&sender), "resolved"};
    }
    Requirements requirements() {
        auto r = ChangeFixture::requirements();
        r.observe_requests = [](void* p, std::string& error) {
            auto& f = *static_cast<RequestFixture*>(p);
            if (f.installed) return true;
            ++f.installs;
            if (f.install_failure) { error = "fake conflict owner"; return false; }
            f.installed = true; return true;
        };
        return r;
    }
};
RequestFixture* RequestFixture::current = nullptr;
std::string request_manifest() {
    std::ifstream in(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "equip_toggle/script.json");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
void requests(const fs::path& root) {
    for (const std::string mode : {"ok", "skip", "wrong", "multiple", "refused", "cross-thread", "install", "bucket",
                                   "builder-fault", "sender-fault", "sender-throw", "nested-send"}) {
        const auto dir = root / mode;
        RequestFixture f; f.mode = mode; f.send_status = mode == "refused" ? 81 : 0;
        f.install_failure = mode == "install"; if (mode == "bucket") f.derived_bucket = 8;
        script(dir, "request", R"lua(
            assert(game.request and type(game.request.use_item) == 'function')
            saved_request = game.request.equip
            bsx.on('frame', function(e)
                if e.frame == 1 then return end
                local ok, queued, why = pcall(game.request.equip, 7, 0, 3)
                assert(ok); bsx.log(queued and 'equip queued' or why)
            end)
        )lua", request_manifest());
        script(dir, "safe", "bsx.on('frame', function() bsx.log('safe continues') end)");
        Fake fake; approve(fake, dir, "request"); Host h(fake.api, dir, f.requirements()); CHECK(h.start()); fake.frame();
        CHECK(f.installs == 0 && f.builders == 0);
        CHECK(HostTestAccess::request_refused(h, "game thread", true));
        CHECK(HostTestAccess::request_refused(h, "permission", false, true));
        CHECK(HostTestAccess::request_refused(h, "unload", false, false, true));
        RequestObservation outer; in_flight_request = &outer;
        CHECK(HostTestAccess::request_refused(h, "already in flight"));
        CHECK(in_flight_request == &outer); in_flight_request = nullptr;
        CHECK(f.installs == 0 && f.builders == 0);
        fake.frame(2); CHECK(in_flight_request == nullptr && fake.logged("safe continues"));
        const bool fault = mode.find("fault") != std::string::npos || mode == "sender-throw";
        if (mode == "ok") CHECK(fake.logged("equip queued"));
        else if (fault) CHECK(fake.logged("native equipment request") && h.status()[0].state.find("off:") == 0);
        else {
            on(h, 2);
            const std::map<std::string, std::string> why{{"skip","did not send"},{"wrong","unexpected packet"},
                {"multiple","multiple packets"},{"refused","refused the queue"},{"cross-thread","did not send"},
                {"install","fake conflict owner"},{"bucket","different inventory bucket"},{"nested-send","multiple packets"}};
            CHECK(fake.logged(why.at(mode)));
        }
        CHECK(f.constructs == f.destroys);
        if (fault) { const auto calls = f.builders; fake.frame(3); CHECK(f.builders == calls); }
    }
    for (auto build : {2976u, 3392u, 3424u, 3446u, 3460u, 3462u, 9999u}) {
        const auto dir = root / std::to_string(build); RequestFixture f; f.build = build;
        script(dir, "request", R"lua(
            assert(game.request.equip(7,0,3)); assert(game.request.unequip(3))
            for _, v in ipairs({-1,0.5,'1',math.huge,0/0,65535}) do
                assert(game.request.equip(v,0,3)==nil)
                assert(game.request.equip(7,v,3)==nil)
                assert(game.request.unequip(v)==nil)
            end
            saved_request=game.request.equip
        )lua", request_manifest());
        Fake fake; approve(fake,dir,"request"); Host h(fake.api,dir,f.requirements()); CHECK(h.start()); fake.frame(); on(h);
        CHECK(f.builders == 2 && f.send_calls == 2 && f.installs == 1 && f.constructs == 1 && f.destroys == 1);
        f.global = 0; CHECK(HostTestAccess::request_refused(h,"no world")); f.global = f.at(f.world);
        f.set(f.holder,8,std::uintptr_t(1)); CHECK(HostTestAccess::request_refused(h,"owner differs"));
        f.set(f.holder,8,f.at(f.actor));
        f.set(f.slots0,8,std::uint16_t(0xFFFF)); CHECK(HostTestAccess::request_refused(h,"slot is empty"));
        f.set(f.slots0,8,std::uint16_t(1980));
        f.set(f.bucket0,0,std::uintptr_t(1)); CHECK(HostTestAccess::request_refused(h,"unreadable"));
        f.set(f.bucket0,0,f.at(f.slots0));
        f.values["InventoryItem::Stride"].value = 0xD0;
        CHECK(HostTestAccess::request_refused(h,"unsupported request inventory"));
        f.values["InventoryItem::Stride"].value = 0xC8;
        f.build = 0; CHECK(HostTestAccess::request_refused(h,"exact checked game build"));
        CHECK(f.builders == 2 && f.send_calls == 2);
    }
}
void request_observer_test(const fs::path&) {
    RequestFixture f; std::int32_t out = -1; std::uint8_t bytes[]{0x7B,0x08};
    // The idle path does not inspect even invalid packet/result addresses.
    auto* bad = reinterpret_cast<std::int32_t*>(1);
    CHECK(observe_send(RequestFixture::sender, nullptr, bad, 123, reinterpret_cast<const std::uint8_t*>(1), 0, 7, 999) == bad);
    CHECK(f.forwarded[2] == 123 && f.forwarded[4] == 0 && f.forwarded[5] == 7 && f.forwarded[6] == 999);
    RequestObservation token; in_flight_request = &token;
    CHECK(observe_send(RequestFixture::sender, &f, &out, 4, bytes, 2, 0, 0x10) == &out);
    CHECK(!token.failure(0x87B) && token.sends == 1 && f.forwarded[0] == f.at(&f) && f.forwarded[3] == f.at(bytes));
    in_flight_request = nullptr;
    token = {}; in_flight_request = &token;
    f.mode = "other-result";
    CHECK(observe_send(RequestFixture::sender, &f, &out, 4, bytes, 2, 0, 0x10) == reinterpret_cast<std::int32_t*>(2));
    CHECK(std::string(token.failure(0x87B)).find("unreadable") != std::string::npos);
    f.mode.clear(); token = {};
    observe_send(RequestFixture::sender, &f, bad, 4, reinterpret_cast<const std::uint8_t*>(1), 2, 0, 0x10);
    CHECK(!token.readable); in_flight_request = nullptr;
}
void equip_toggle_test(const fs::path& root) {
    for (const std::string mode : {"ok", "off", "missing-event", "timeout", "actor-change", "save-change", "unrelated", "refused", "retry"}) {
        const auto dir = root / mode; fs::create_directories(dir);
        fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR) / "equip_toggle", dir / "equip_toggle", fs::copy_options::recursive);
        put(dir / "equip_toggle/settings.ini", "[EquipToggle]\nSlotTag=3\nStartDelayFrames=10\n");
        RequestFixture data; if (mode == "refused") data.send_status = 9;
        if (mode == "retry") data.mode = "skip";
        Fake f; if (mode != "off") approve(f, dir, "equip_toggle");
        if (mode == "missing-event") f.unavailable = BSX_EVENT_UNEQUIP_APPLIED;
        Host h(f.api, dir, data.requirements()); CHECK(h.start()); f.frame(); CHECK(h.status()[0].state.find("on") == 0);
        bsx_save_loaded_event loaded{sizeof loaded,108,1,5,nullptr};
        f.send(BSX_EVENT_SAVE_LOADED,&loaded); f.frame(2); CHECK(h.status()[0].state.find("on") == 0);
        CHECK(data.builders == 0); // the request waits StartDelayFrames after SAVE_LOADED
        f.frame(20);
        if (mode == "off" || mode == "missing-event") { CHECK(data.builders == 0); continue; }
        CHECK(data.builders == 1);
        if (mode == "refused") { CHECK(f.logged("unequip refused")); f.frame(21); f.frame(400); CHECK(data.builders == 1); continue; }
        if (mode == "retry") {
            CHECK(f.logged("trying again") && !f.logged("unequip queued"));
            data.mode.clear(); f.frame(139); CHECK(data.builders == 1);
            f.frame(141); CHECK(data.builders == 2 && f.logged("unequip queued")); continue;
        }
        CHECK(f.logged("unequip queued"));
        if (mode == "actor-change") {
            data.set(data.actor,0x60,std::uint32_t(78)); f.frame(21); CHECK(f.logged("player changed")); continue;
        }
        if (mode == "save-change") {
            bsx_save_load_event requested{sizeof requested,5,108,0}; f.send(BSX_EVENT_SAVE_LOAD,&requested); f.frame(21);
            CHECK(f.logged("new save request")); continue;
        }
        bsx_equipment_applied_event applied{}; applied.struct_size=sizeof applied; applied.generation=1;
        applied.tag=3; applied.row=1980; applied.item_word0=1234567890123456789ULL; applied.count=1;
        applied.player_flags=BSX_PLAYER_KNOWN|BSX_PLAYER_CONTROLLED;
        if (mode == "unrelated") { applied.item_word0=42; f.send(BSX_EVENT_UNEQUIP_APPLIED,&applied); f.frame(21); CHECK(data.builders==1); }
        if (mode == "timeout" || mode == "unrelated") { f.frame(625); CHECK(f.logged("timeout")); CHECK(data.builders==1); continue; }
        data.set(data.equipped,8,std::uint16_t(0xFFFF));
        f.send(BSX_EVENT_UNEQUIP_APPLIED,&applied); f.frame(21); on(h);
        CHECK(data.builders==2 && f.logged("UNEQUIP_APPLIED") && f.logged("equip queued"));
        data.set(data.equipped,8,std::uint16_t(1980));
        f.send(BSX_EVENT_EQUIP_APPLIED,&applied); f.frame(22); on(h);
        CHECK(f.logged("EQUIP_APPLIED") && f.logged("complete: original item observed"));
        f.send(BSX_EVENT_SAVE_LOADED,&loaded); f.frame(23); f.frame(400); CHECK(data.builders==2);
    }
}
