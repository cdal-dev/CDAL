// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct FakeCoSave {
    struct Entry { std::string name; bsx_cosave_callbacks cb; bool ready=false; };
    std::map<bsx_cosave_handle,Entry> entries;
    std::map<std::string,std::string> stored;
    bsx_cosave_handle next=0;
    static FakeCoSave* active;
    bsx_cosave_service_v1 api{sizeof(api),1,
        [](bsx_plugin*,const char* name,const bsx_cosave_callbacks* cb,bsx_cosave_handle* out) {
            *out=++active->next; active->entries.emplace(*out,Entry{name,*cb}); return BSX_OK;
        },
        [](bsx_plugin*,bsx_cosave_handle h) { active->entries.erase(h); return BSX_OK; },
        [](bsx_plugin*,bsx_cosave_handle h)->int { auto it=active->entries.find(h);return it!=active->entries.end()&&it->second.ready; }};
    FakeCoSave(){active=this;}
    ~FakeCoSave(){active=nullptr;}
    void snapshot() {
        for(auto& [id,e]:entries) {
            std::string bytes;
            bsx_cosave_writer w{sizeof(w),BSX_COSAVE_MAX_BYTES,&bytes,[](void* p,const void* data,uint32_t size) {
                CHECK(size<=BSX_COSAVE_MAX_BYTES);static_cast<std::string*>(p)->assign(static_cast<const char*>(data),size);return BSX_OK;
            }};
            CHECK(e.cb.save(e.cb.user,&w));stored[e.name]=bytes;
        }
    }
    void deliver(uint32_t status=BSX_COSAVE_PRESENT) {
        for(auto& [id,e]:entries) {
            const auto it=stored.find(e.name);
            bsx_cosave_reader r{sizeof(r),status,nullptr,0};
            if(it!=stored.end()&&status==BSX_COSAVE_PRESENT) {r.bytes=it->second.data();r.size=static_cast<uint32_t>(it->second.size());}
            else r.status=status==BSX_COSAVE_PRESENT?BSX_COSAVE_MISSING:status;
            e.cb.load(e.cb.user,&r);e.ready=status!=BSX_COSAVE_PENDING;
        }
    }
};
FakeCoSave* FakeCoSave::active=nullptr;
void cosave_test(const fs::path& root) {
    const std::string api3=R"({"name":"CoSave","version":"1","lua_api":3})";
    script(root,"a",R"(
        assert(bsx.save.get('n') == nil)
        local function observed(name)
            return function() assert(bsx.save.set(name, 1)) end
        end
        bsx.on('key', observed('key'))
        bsx.on('hit', observed('hit'))
        bsx.on('death', observed('death'))
        bsx.on('revive', observed('revive'))
        local wrote = false
        bsx.on('frame', function()
            if wrote then return end
            local ok = bsx.save.set('n', 12.5)
            if not ok then return end
            assert(bsx.save.set('s', 'one\0two'))
            assert(bsx.save.get('n') == 12.5 and bsx.save.get('s') == 'one\0two')
            assert(bsx.save.set('bad', {}) == nil)
            assert(bsx.save.set('bad', 0/0) == nil)
            assert(bsx.save.set('bad', math.huge) == nil)
            assert(bsx.save.set(string.rep('k',129), 1) == nil)
            assert(bsx.save.set('bad', string.rep('x',32769)) == nil)
            assert(bsx.save.set('large', string.rep('x',32768)))
            assert(bsx.save.set('large2', string.rep('x',32768)) == nil)
            wrote=true; bsx.log('saved-a')
        end)
    )",api3);
    script(root,"b",R"(
        bsx.on('frame',function()
            if bsx.save.set('n',99) then assert(bsx.save.get('s')==nil);bsx.log('saved-b') end
        end)
    )",api3);
    Fake fake;FakeCoSave service;fake.services[BSX_COSAVE_SERVICE]=&service.api;
    {
        Host host(fake.api,root);CHECK(host.start());fake.frame();on(host,2);
        CHECK(service.entries.size()==2);CHECK(!fake.logged("saved-a"));
        service.deliver();fake.frame(2);on(host,2);CHECK(fake.logged("saved-a"));CHECK(fake.logged("saved-b"));
        // Merged API-3 bindings can update per-save state only after FRAME delivery.
        bsx_key_event key{sizeof(key),116,63,1,0,1,1,0};
        bsx_hit_event hit{sizeof(hit),1,2,3,4,5,6};
        bsx_death_event death{sizeof(death),2,1,5,5,6};
        bsx_revive_event revive{sizeof(revive),2,6,5,6};
        std::thread producer([&] {
            fake.send(BSX_EVENT_KEY,&key);fake.send(BSX_EVENT_HIT,&hit);
            fake.send(BSX_EVENT_DEATH,&death);fake.send(BSX_EVENT_REVIVE,&revive);
        });producer.join();
        fake.frame(3);on(host,2);
        service.snapshot();CHECK(service.stored.size()==2);
        service.deliver(BSX_COSAVE_PENDING); // invalidate Lua state while loading
        for(const auto& [id,e]:service.entries) CHECK(!e.ready);
    }
    CHECK(service.entries.empty()); // stop/hot reload unregisters before state destruction
    script(root,"a",R"(
        bsx.on('frame',function()
            local n=bsx.save.get('n')
            if n then
                assert(n==12.5 and bsx.save.get('s')=='one\0two')
                for _, name in ipairs({'key','hit','death','revive'}) do
                    assert(bsx.save.get(name)==1)
                end
                bsx.log('restored-a')
            end
        end)
    )",api3);
    script(root,"b",R"(
        bsx.on('frame',function()
            local n=bsx.save.get('n')
            if n then assert(n==99 and bsx.save.get('s')==nil);bsx.log('restored-b') end
        end)
    )",api3);
    {
        Host host(fake.api,root);CHECK(host.start());fake.frame(3);service.deliver();fake.frame(4);on(host,2);
        CHECK(fake.logged("restored-a")&&fake.logged("restored-b"));
        // Malformed data resets the entire map; no partial values survive.
        for(auto& [name,bytes]:service.stored) bytes="BSXLUA01garbage";
        service.deliver();fake.frame(5);on(host,2);CHECK(fake.logged("co-save"));
    }
    CHECK(service.entries.empty());
    fake.services.erase(BSX_COSAVE_SERVICE);
    Host offhost(fake.api,root);CHECK(offhost.start());fake.frame(6);on(offhost,2);CHECK(service.entries.empty());

    // BSX_LUA_CAP_COSAVE must check BSX/bsx.ini ([BSX] CoSave=1) and live BSX_COSAVE_SERVICE
    // rather than prompting on every launch when BSX.Lua.dll.ini omits CoSave=1.
    const auto cap_root = root / "cosave_ini_cap";
    const auto cap_bsx_dir = root / "cosave_ini_bsx";
    const auto cap_plug_dir = cap_bsx_dir / "plugins";
    fs::create_directories(cap_plug_dir);
    {
        std::ofstream bini(cap_bsx_dir / "bsx.ini", std::ios::binary | std::ios::trunc);
        bini << "[BSX]\nCoSave=1\n";
    }
    const std::string cosave_user_script = R"(
        bsx.on('frame', function()
            if bsx.save.get('x') == nil then end
        end)
    )";
    script(cap_root, "uses_cosave", cosave_user_script,
           R"({"name":"UsesCoSave","version":"1","lua_api":4,"changes":true})");
    const auto cosave_snap = Directory(cap_root / "uses_cosave").changes_snapshot();
    const auto cosave_sha = changes_fingerprint(cosave_snap);
    {
        Fake cfake;
        const auto plug_utf8 = cap_plug_dir.u8string();
        cfake.api.plugin_dir_utf8 = plug_utf8.c_str();
        cfake.settings["Changes/uses_cosave"] = 1;
        cfake.strings["Changes.SHA256/uses_cosave"] = cosave_sha;
        cfake.settings["BSX/CoSave"] = 0; // Plugin INI lacks CoSave=1; parent BSX/bsx.ini has CoSave=1.
        Host chost(cfake.api, cap_root, Requirements{}, configured_limits(cfake.api));
        CHECK(chost.start());
        cfake.frame(1);
        auto* ap2 = chost.approval_v2_service();
        CHECK(ap2 != nullptr);
        bsx_lua_pending_approval_v2 pend[4]{};
        const size_t pcnt = ap2->list_pending(ap2->context, pend, 4);
        CHECK(pcnt == 0);
    }
    {
        Fake cfake_off;
        const auto plug_off = root / "cosave_ini_bsx_off" / "plugins";
        fs::create_directories(plug_off);
        {
            std::ofstream bini(plug_off.parent_path() / "bsx.ini", std::ios::binary | std::ios::trunc);
            bini << "[BSX]\nCoSave=0\n";
        }
        const auto plug_utf8 = plug_off.u8string();
        cfake_off.api.plugin_dir_utf8 = plug_utf8.c_str();
        cfake_off.settings["Changes/uses_cosave"] = 1;
        cfake_off.strings["Changes.SHA256/uses_cosave"] = cosave_sha;
        cfake_off.settings["BSX/CoSave"] = 0;
        Host chost_off(cfake_off.api, cap_root, Requirements{}, configured_limits(cfake_off.api));
        CHECK(chost_off.start());
        cfake_off.frame(1);
        auto* ap2 = chost_off.approval_v2_service();
        CHECK(ap2 != nullptr);
        bsx_lua_pending_approval_v2 pend[4]{};
        const size_t pcnt = ap2->list_pending(ap2->context, pend, 4);
        CHECK(pcnt == 1);
        CHECK((pend[0].missing_caps_mask & BSX_LUA_CAP_COSAVE) != 0);
    }
    // Both approval switches must update the first effective key in the
    // original encoding, leaving duplicate keys and unrelated sections alone.
    const auto core = cap_bsx_dir / "bsx.ini";
    const auto read_core = [&] {
        std::ifstream in(core, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    };
    for (int encoding = 0; encoding != 3; ++encoding) {
        const auto encode = [encoding](const std::string& body) {
            if (encoding == 0) return body;
            if (encoding == 1) return "\xEF\xBB\xBF" + body;
            std::string bytes = "\xFF\xFE";
            for (const char c : body) { bytes += c; bytes += '\0'; }
            return bytes;
        };
        const auto config = [&](char flag) {
            return encode(std::string("[bSx]\r\ncosave=") + flag + " ; keep\r\nCoSave=0\r\n[Other]\r\nCoSave=0\r\n"
                "[ BSX ]\r\nUNCHECKEDbuild=" + flag + "#keep\r\nUncheckedBuild=0\r\n");
        };
        put(core, config('0'));
        const auto plugins = cap_plug_dir.u8string();
        Fake f;
        f.api.plugin_dir_utf8 = plugins.c_str();
        f.settings["Changes/uses_cosave"] = 1;
        f.strings["Changes.SHA256/uses_cosave"] = cosave_sha;
        {
            Host host(f.api, cap_root);
            CHECK(host.start());
            f.frame(1);
            auto* approvals = host.approval_v2_service();
            uint8_t restart = 0;
            char err[256]{};
            CHECK(approvals->approve_and_enable_caps(approvals->context, "uses_cosave",
                BSX_LUA_CAP_COSAVE | BSX_LUA_CAP_UNCHECKED_BUILD, &restart, err, sizeof err) == BSX_OK);
            CHECK(restart == 1 && read_core() == config('1'));
        }
        Host after_restart(f.api, cap_root);
        CHECK(after_restart.start());
        f.frame(2);
        auto* approval = after_restart.approval_v2_service();
        CHECK(approval->list_pending(approval->context, nullptr, 0) == 0);
        for (const auto& invalid : {std::string("\xFF\xFE["), std::string(65536, ';')}) {
            put(core, invalid);
            uint8_t restart = 0;
            char err[256]{};
            CHECK(approval->approve_and_enable_caps(approval->context, "uses_cosave",
                BSX_LUA_CAP_COSAVE, &restart, err, sizeof err) == BSX_E_UNAVAILABLE);
            CHECK(read_core() == invalid);
        }
    }
}
