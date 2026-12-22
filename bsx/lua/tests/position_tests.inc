// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct PositionFixture : InventoryFixture {
    unsigned char components[0x200]{}, transform[0x180]{}, renderer[0x300]{};
    std::uintptr_t manager_vptr[1]{1}, actor_vptr[1]{1}, transform_vptr[1]{1}, renderer_vptr[1]{1};
    std::uintptr_t renderer_global = 0;
    unsigned world_lookups = 0;
    enum class Change { none, position, camera, actor, owner, active } change = Change::none;
    PositionFixture(uint32_t version = 3460) {
        build = version;
        set(manager, 0, at(manager_vptr)); set(actor, 0, at(actor_vptr));
        set(actor, 0x68, at(components)); set(components, 0x1a0, at(transform));
        set(transform, 0, at(transform_vptr)); set(transform, 8, at(actor));
        for (auto base : {0x98u, 0xd0u}) {
            for (unsigned i = 0; i != 3; ++i) set(transform, base + i*4, 1.0f);
            set(transform, base + 0x18, 1.0f);
        }
        set(transform, 0xb4, 2.0f); set(transform, 0xb8, 5.0f); set(transform, 0xbc, 3.0f);
        set(transform, 0xc0, int16_t(1)); set(transform, 0xc2, int16_t(-1));
        renderer_global = at(renderer); set(renderer, 0, at(renderer_vptr)); set(renderer, 0x2a0, at(actor));
        set(renderer, 0xc8, 1001.0f); set(renderer, 0xcc, 7.0f); set(renderer, 0xd0, -999.0f);
        addresses["pa::ClientActorManager::vftable"] = {at(manager_vptr),"resolved"};
        addresses["pa::ClientChildOnlyInGameActor::vftable"] = {at(actor_vptr),"resolved"};
        addresses["pa::ClientTransformSyncActorComponent::vftable"] = {at(transform_vptr),"resolved"};
        addresses["ViewRenderer::sInstance"] = {at(&renderer_global),"resolved"};
        for (const auto& [name,offset] : std::map<std::string,uint64_t>{
            {"ActorComponents::TransformSync",0x1a0}, {"ClientTransformSyncActorComponent::Owner",8},
            {"CommonTransformSyncActorComponent::TransformSnapshot",0x98}, {"TransformSnapshot::RelativeFrame",0x38},
            {"ViewRenderer::CameraPosition",0xc8}, {"ViewRenderer::ActiveCameraReference",0x2a0}})
            values[name] = {true,offset,"resolved"};
    }
    std::string manifest() const {
        std::string names;
        for (const auto& [name,_] : addresses) names += (names.empty() ? "" : ",") + std::string("\"") + name + "\"";
        for (const auto& [name,_] : values) names += ",\"" + name + "\"";
        return "{\"name\":\"Positions\",\"version\":\"1\",\"lua_api\":3,\"needs_ids\":[" + names + "]}";
    }
    Requirements requirements() {
        auto r = InventoryFixture::requirements();
        r.address = [](void* p, std::string_view name) {
            auto& f = *static_cast<PositionFixture*>(p);
            if (name == "WorldSystem::sInstance" && ++f.world_lookups == 2) {
                // Deterministic change between the actual SEH-protected copies.
                if (f.change == Change::position) set(f.transform,0xb4,99.0f);
                if (f.change == Change::camera) set(f.renderer,0xc8,99.0f);
                if (f.change == Change::actor) set(f.manager,0x50,std::uintptr_t(0));
                if (f.change == Change::owner) set(f.transform,8,at(f.manager));
                if (f.change == Change::active) set(f.renderer,0x2a0,at(f.manager));
            }
            const auto i=f.addresses.find(name);
            return i==f.addresses.end() ? Address{0,"unresolved"} : i->second;
        };
        return r;
    }
};

void positions_test(const fs::path& root) {
    unsigned serial=0;
    auto run=[&](PositionFixture& data, const std::string& source, const std::string& json="") {
        const auto dir=root/std::to_string(++serial);
        script(dir,"positions",source,json.empty()?data.manifest():json);
        Fake fake; Host host(fake.api,dir,data.requirements()); CHECK(host.start()); fake.frame(); on(host);
    };
    auto refuse=[&](PositionFixture& data,const char* helper,const char* reason) {
        run(data,"local p,why=game."+std::string(helper)+"(); assert(p==nil and string.find(why,'"+reason+"',1,true),tostring(why))");
    };
    for (uint32_t build : {2976,3392,3424,3446,3460,3462,9999}) {
        PositionFixture data(build);
        run(data,R"lua(
            local p,why=game.player_position(); assert(p,why)
            assert(p.x==1002 and p.y==5 and p.z==-997 and p.yaw==nil)
            p.x=0; local again=assert(game.player_position()); assert(again.x==1002)
            local c,why=game.camera_position(); assert(c,why)
            assert(c.x==1001 and c.y==7 and c.z==-999 and c.yaw==nil)
        )lua");
        // A moving/scaled/rotated relative frame, including signed origin sectors.
        data.set(data.transform,0xd0,2.0f); data.set(data.transform,0xd4,3.0f); data.set(data.transform,0xd8,4.0f);
        data.set(data.transform,0xe0,0.70710678118f); data.set(data.transform,0xe8,0.70710678118f);
        data.set(data.transform,0xec,20.0f); data.set(data.transform,0xf0,30.0f); data.set(data.transform,0xf4,40.0f);
        data.set(data.transform,0xf8,int16_t(2)); data.set(data.transform,0xfa,int16_t(-3));
        run(data,"local p=assert(game.player_position()); assert(math.abs(p.x+1968)<0.001 and p.y==45 and math.abs(p.z+4964)<0.001)");
        // Relocate each added member, the full snapshot, and the component table slot.
        PositionFixture moved(build);
        moved.set(moved.transform,0x20,PositionFixture::at(moved.actor));
        moved.values["ClientTransformSyncActorComponent::Owner"].value=0x20; moved.set(moved.transform,8,std::uintptr_t(1));
        std::memmove(moved.transform+0xb8,moved.transform+0x98,0x78);
        moved.values["CommonTransformSyncActorComponent::TransformSnapshot"].value=0xb8;
        std::memmove(moved.transform+0xb8+0x48,moved.transform+0xb8+0x38,0x2c);
        moved.values["TransformSnapshot::RelativeFrame"].value=0x48;
        moved.set(moved.components,0x1b0,PositionFixture::at(moved.transform)); moved.set(moved.components,0x1a0,std::uintptr_t(1));
        moved.values["ActorComponents::TransformSync"].value=0x1b0;
        std::memmove(moved.renderer+0x110,moved.renderer+0xc8,12);
        moved.values["ViewRenderer::CameraPosition"].value=0x110;
        moved.set(moved.renderer,0x2b0,PositionFixture::at(moved.actor)); moved.set(moved.renderer,0x2a0,std::uintptr_t(0));
        moved.values["ViewRenderer::ActiveCameraReference"].value=0x2b0;
        run(moved,"assert(game.player_position().x==1002); assert(game.camera_position().x==1001)");
    }
    for (const char* helper : {"player_position","camera_position"}) {
        PositionFixture unknown; unknown.build=0; unknown.global=1;
        refuse(unknown,helper,"exact checked game build"); CHECK(unknown.world_lookups==0);
        PositionFixture absent; absent.set(absent.manager,0x50,std::uintptr_t(0));
        refuse(absent,helper,"ControlledActor");
        PositionFixture world; world.global=0; refuse(world,helper,"no world yet");
        PositionFixture unreadable; unreadable.global=1; refuse(unreadable,helper,"unreadable");
        PositionFixture wrong; wrong.set(wrong.actor,0,std::uintptr_t(1)); refuse(wrong,helper,"player vtable differs");
        PositionFixture missing;
        const std::string name=std::string(helper)=="player_position"?"TransformSnapshot::RelativeFrame":"ViewRenderer::CameraPosition";
        auto json=missing.manifest(); json.erase(json.find(",\""+name+"\""),name.size()+3);
        run(missing,"local p,w=game."+std::string(helper)+"(); assert(p==nil and string.find(w,'not listed',1,true))",json);
        missing.values[name].ok=false; missing.values[name].status="unresolved"; refuse(missing,helper,"unresolved");
        missing.values.erase(name);
        const auto dir=root/std::to_string(++serial); script(dir,"positions","error('must not load')",json.substr(0,json.size()-2)+",\""+name+"\"]}");
        Fake fake; Host host(fake.api,dir,missing.requirements()); CHECK(host.start()); fake.frame(); off(host,"needs");
    }
    for (auto change : {PositionFixture::Change::position,PositionFixture::Change::camera,PositionFixture::Change::active,
                        PositionFixture::Change::actor,PositionFixture::Change::owner}) {
        PositionFixture data; data.change=change;
        const bool camera=change==PositionFixture::Change::camera || change==PositionFixture::Change::active;
        const char* reason=change==PositionFixture::Change::owner?"owner differs":change==PositionFixture::Change::actor?"ControlledActor":"changed while reading";
        refuse(data,camera?"camera_position":"player_position",reason);
    }
    PositionFixture unreadable_transform; unreadable_transform.values["CommonTransformSyncActorComponent::TransformSnapshot"].value=UINT64_C(0x100000000);
    refuse(unreadable_transform,"player_position","unreadable");
    PositionFixture bad_owner; bad_owner.set(bad_owner.transform,8,PositionFixture::at(bad_owner.manager));
    refuse(bad_owner,"player_position","owner differs");
    PositionFixture bad_vptr; bad_vptr.set(bad_vptr.transform,0,std::uintptr_t(1));
    refuse(bad_vptr,"player_position","transform vtable differs");
    PositionFixture bad_relative; bad_relative.values["TransformSnapshot::RelativeFrame"].value=0x70;
    refuse(bad_relative,"player_position","invalid relative transform offset");
    PositionFixture nan; nan.set(nan.transform,0xb4,std::numeric_limits<float>::quiet_NaN());
    refuse(nan,"player_position","non-finite");
    PositionFixture rotation; rotation.set(rotation.transform,0xe8,0.0f); refuse(rotation,"player_position","not normalized");
    PositionFixture camera_null; camera_null.renderer_global=0; refuse(camera_null,"camera_position","no camera renderer");
    PositionFixture camera_unreadable; camera_unreadable.renderer_global=1; refuse(camera_unreadable,"camera_position","unreadable");
    PositionFixture no_camera; no_camera.set(no_camera.renderer,0x2a0,std::uintptr_t(0)); refuse(no_camera,"camera_position","no active camera");
    PositionFixture camera_nan; camera_nan.set(camera_nan.renderer,0xcc,std::numeric_limits<float>::infinity()); refuse(camera_nan,"camera_position","non-finite");
    PositionFixture old; run(old,"assert(game.player_position==nil and game.camera_position==nil)",R"({"name":"Old","version":"1","lua_api":2})");
}

struct WaypointKeys {
    struct Key { uint32_t vk, modifiers; bsx_event_fn callback; void* user; uint64_t token; };
    std::vector<Key> keys;
    static WaypointKeys* current;
    bsx_hotkeys_service_v1 api{sizeof api,1,
        [](bsx_plugin*,uint32_t vk,uint32_t mods,bsx_event_fn fn,void* user,const char*,uint64_t* token) {
            *token=vk|(uint64_t(mods)<<32); current->keys.push_back({vk,mods,fn,user,*token}); return BSX_OK;
        },[](bsx_plugin*,uint64_t token) {
            auto& list=current->keys; list.erase(std::remove_if(list.begin(),list.end(),[&](const auto& k){return k.token==token;}),list.end()); return BSX_OK;
        }};
    WaypointKeys() { current=this; }
    void press(uint32_t vk, uint32_t mods=BSX_KEY_MOD_CTRL) {
        for (const auto& key : keys) if (key.vk==vk && key.modifiers==mods) {
            bsx_key_event event{sizeof event,vk,0,mods,1,0,1,0};
            key.callback(BSX_EVENT_KEY,&event,key.user);
        }
    }
};
WaypointKeys* WaypointKeys::current=nullptr;

void waypoints_test(const fs::path& root) {
    fs::copy(fs::u8path(BSX_LUA_EXAMPLES_DIR)/"waypoints",root/"waypoints",fs::copy_options::recursive);
    PositionFixture data; WaypointKeys keys; Fake fake; fake.services[BSX_HOTKEYS_SERVICE]=&keys.api;
    const auto path=root/"waypoints/data/last-waypoint.txt";
    {
        Host host(fake.api,root,data.requirements()); CHECK(host.start()); fake.frame(); on(host); CHECK(keys.keys.size()==2);
        keys.press(VK_F11,BSX_KEY_MOD_CTRL|BSX_KEY_MOD_SHIFT); fake.frame(2); CHECK(fake.logged("no saved waypoint"));
        keys.press(VK_F11); CHECK(!fs::exists(path)); fake.frame(3); on(host); HostTestAccess::finish_writes(host); CHECK(fs::exists(path));
        std::ifstream in(path); std::string name; double stamp,x,y,z; std::getline(in,name); in>>stamp>>x>>y>>z;
        CHECK(name.find("Waypoint ")==0 && stamp>0 && x==1002 && y==5 && z==-997);
        data.set(data.transform,0xb4,12.0f);
        keys.press(VK_F11,BSX_KEY_MOD_CTRL|BSX_KEY_MOD_SHIFT); fake.frame(4); on(host);
        CHECK(fake.logged("distance=10.000 game units; direction XYZ=(-1.000, 0.000, 0.000)"));
        data.set(data.manager,0x50,std::uintptr_t(0));
        keys.press(VK_F11); fake.frame(5); CHECK(fake.logged("save unavailable"));
        data.set(data.manager,0x50,PositionFixture::at(data.actor));
    }
    CHECK(keys.keys.empty());
    { // Reload reads the same persisted waypoint; script files are unchanged.
        Host host(fake.api,root,data.requirements()); CHECK(host.start()); fake.frame(6); on(host);
        const auto before=fake.logs.size(); keys.press(VK_F11,BSX_KEY_MOD_CTRL|BSX_KEY_MOD_SHIFT); fake.frame(7); on(host);
        CHECK(fake.logs.size()>before && fake.logs.back().find("distance=10.000")!=std::string::npos);
    }
    CHECK(keys.keys.empty());
    put(path,"bad waypoint\n0\nnan\n2\n3\n");
    { Host host(fake.api,root,data.requirements()); CHECK(host.start()); fake.frame(8); keys.press(VK_F11,BSX_KEY_MOD_CTRL|BSX_KEY_MOD_SHIFT); fake.frame(9); on(host);
      CHECK(fake.logs.back().find("no saved waypoint")!=std::string::npos); }
}
