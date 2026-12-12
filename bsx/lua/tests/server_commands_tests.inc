// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
struct ServerCommandsFixture {
    struct InvAdd { uint16_t row; int64_t count; };
    struct InvRem { uint16_t bucket; int16_t slot; int64_t count; };
    struct TimeReq { uint8_t h, m, s; bool same_day; };
    struct WeatherReq { float p, h, c, d, sp, rain, snow; WeatherAtmosphereOpts ex{}; };
    struct TpReq { float x, y, z; bool has_yaw; float yaw; bool snap_ground; };
    struct ActorStatReq { uint32_t actor_key, stat_id; int64_t delta; };
    struct EquipReq { uint16_t bucket, index, slot_tag; };

    unsigned install_calls = 0, queue_calls = 0, reset_calls = 0, reset_weather_calls = 0;
    bool install_ok = true, queue_ok = true;
    uint32_t build = 3732;
    float time_scale = 1.0f;
    bool interact_hold_active = false;
    float interact_hold_seconds = 0.0f;
    float durability_wear = 1.0f;
    int32_t gather_mult = 1;
    float damage_dealt = 1.0f;
    float damage_taken = 1.0f;
    float skill_xp_mult = 1.0f;
    bool ammo_saving = false;
    int32_t infinite_items = 0;
    float stamina_cost_scale = 1.0f;
    float mp_cost_scale = 1.0f;
    bool flight_freedom = false;
    bool no_timewrap_cooldown = false;
    float parry_window_scale = 1.0f;
    bool menu_time_scale_active = false;
    float menu_time_scale = 0.3f;
    bool camera_fov_active = false;
    float camera_fov = 70.0f;
    bool free_fly = false;
    float fly_speed = 25.0f;
    float move_speed = 1.0f;
    float jump_scale = 1.0f;
    bool game_speed_active = false;
    float game_speed = 1.0f;
    bool stealth = false;
    bool no_wanted = false;
    float shop_price_scale = 1.0f;
    float camera_roll_deg = 0.0f;
    bool free_cam = false;
    float free_cam_speed = 20.0f;
    float free_cam_x = 0.0f, free_cam_y = 0.0f, free_cam_z = 0.0f;
    bool free_cam_pos_set = false;
    FreeCamDirection free_cam_direction{};
    CameraDofConfig dof{};
    float map_zoom = 1.25f;
    float map_zoom_scale = 1.0f;
    float craft_cost_scale = 1.0f;
    std::vector<AppearancePartEntry> parts{{101u, "hat_01", -1, 1.0f}, {202u, "cape_01", -1, 1.0f}};
    CustomizationRecord customization{true, {{1u, 3u}}, {{7u, 2u}}};
    std::vector<std::string> observed_panels{"InventoryEquipmentPanel", "WorldMapView"};
    std::vector<std::string> opened_panels;
    std::string install_error = "hook install failed";
    std::string queue_error = "no controlled actor";
    std::vector<std::pair<uint32_t, int64_t>> queued;
    std::vector<ActorStatReq> actor_stats;
    std::vector<EquipReq> equips;
    std::vector<uint16_t> unequips;
    std::vector<InvAdd> inv_adds;
    std::vector<InvRem> inv_removes;
    std::vector<TimeReq> times;
    std::vector<WeatherReq> weathers;
    std::vector<TpReq> teleports;

    Requirements requirements() {
        Requirements r;
        r.user = this;
        r.require_ids = [](void*, const std::vector<std::string>&) -> std::string { return {}; };
        r.exact_build = [](void* p) -> uint32_t {
            return static_cast<ServerCommandsFixture*>(p)->build;
        };
        r.install_server_queue = [](void* p, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.install_calls;
            if (!f.install_ok) { err = f.install_error; return false; }
            return true;
        };
        r.queue_stat_add = [](void* p, uint32_t stat_id, int64_t delta, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.queued.emplace_back(stat_id, delta);
            return true;
        };
        r.queue_inventory_add = [](void* p, uint16_t row, int64_t count, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.inv_adds.push_back({row, count});
            return true;
        };
        r.queue_inventory_remove = [](void* p, uint16_t bucket, int16_t slot, int64_t count, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.inv_removes.push_back({bucket, slot, count});
            return true;
        };
        r.queue_set_time = [](void* p, uint8_t h, uint8_t m, uint8_t s, bool same_day, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.times.push_back({h, m, s, same_day});
            return true;
        };
        r.queue_set_weather = [](void* p, float pr, float hu, float cl, float wd, float ws, float rn, float sn, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.weathers.push_back({pr, hu, cl, wd, ws, rn, sn, WeatherAtmosphereOpts{}});
            return true;
        };
        r.queue_set_weather_ex = [](void* p, float pr, float hu, float cl, float wd, float ws, float rn, float sn,
                                    const WeatherAtmosphereOpts& ex, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.weathers.push_back({pr, hu, cl, wd, ws, rn, sn, ex});
            return true;
        };
        r.queue_reset_weather = [](void* p, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            ++f.reset_weather_calls;
            return true;
        };
        r.queue_teleport = [](void* p, float x, float y, float z, bool has_yaw, float yaw, bool snap, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.teleports.push_back({x, y, z, has_yaw, yaw, snap});
            return true;
        };
        r.set_time_scale = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.time_scale = scale;
            return true;
        };
        r.get_time_scale = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->time_scale;
        };
        r.set_interact_hold = [](void* p, bool active, float seconds, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.interact_hold_active = active;
            f.interact_hold_seconds = active ? seconds : 0.0f;
            return true;
        };
        r.get_interact_hold = [](void* p, float& seconds) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.interact_hold_active) return false;
            seconds = f.interact_hold_seconds;
            return true;
        };
        r.set_durability_wear = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.durability_wear = scale;
            return true;
        };
        r.get_durability_wear = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->durability_wear;
        };
        r.set_gather_multiplier = [](void* p, int32_t mult, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.gather_mult = mult;
            return true;
        };
        r.get_gather_multiplier = [](void* p) -> int32_t {
            return static_cast<ServerCommandsFixture*>(p)->gather_mult;
        };
        r.queue_actor_stat_add = [](void* p, uint32_t actor_key, uint32_t stat_id, int64_t delta, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.actor_stats.push_back({actor_key, stat_id, delta});
            return true;
        };
        r.queue_equip = [](void* p, uint16_t bucket, uint16_t index, uint16_t slot_tag, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.equips.push_back({bucket, index, slot_tag});
            return true;
        };
        r.queue_unequip = [](void* p, uint16_t slot_tag, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.unequips.push_back(slot_tag);
            return true;
        };
        r.set_damage_dealt = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.damage_dealt = scale;
            return true;
        };
        r.get_damage_dealt = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->damage_dealt;
        };
        r.set_damage_taken = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.damage_taken = scale;
            return true;
        };
        r.get_damage_taken = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->damage_taken;
        };
        r.set_skill_xp_multiplier = [](void* p, float mult, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.skill_xp_mult = mult;
            return true;
        };
        r.get_skill_xp_multiplier = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->skill_xp_mult;
        };
        r.set_ammo_saving = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.ammo_saving = en;
            return true;
        };
        r.get_ammo_saving = [](void* p) -> bool {
            return static_cast<ServerCommandsFixture*>(p)->ammo_saving;
        };
        r.set_infinite_items = [](void* p, int32_t mode, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.infinite_items = mode;
            return true;
        };
        r.get_infinite_items = [](void* p) -> int32_t {
            return static_cast<ServerCommandsFixture*>(p)->infinite_items;
        };
        r.set_stamina_cost_scale = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.stamina_cost_scale = scale;
            return true;
        };
        r.get_stamina_cost_scale = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->stamina_cost_scale;
        };
        r.set_mp_cost_scale = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.mp_cost_scale = scale;
            return true;
        };
        r.get_mp_cost_scale = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->mp_cost_scale;
        };
        r.set_flight_freedom = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.flight_freedom = en;
            return true;
        };
        r.get_flight_freedom = [](void* p) -> bool {
            return static_cast<ServerCommandsFixture*>(p)->flight_freedom;
        };
        r.set_no_timewrap_cooldown = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.no_timewrap_cooldown = en;
            return true;
        };
        r.get_no_timewrap_cooldown = [](void* p) -> bool {
            return static_cast<ServerCommandsFixture*>(p)->no_timewrap_cooldown;
        };
        r.set_parry_window_scale = [](void* p, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.parry_window_scale = scale;
            return true;
        };
        r.get_parry_window_scale = [](void* p) -> float {
            return static_cast<ServerCommandsFixture*>(p)->parry_window_scale;
        };
        r.set_menu_time_scale = [](void* p, bool active, float scale, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.menu_time_scale_active = active;
            f.menu_time_scale = active ? scale : 0.3f;
            return true;
        };
        r.get_menu_time_scale = [](void* p, float& scale) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.menu_time_scale_active) return false;
            scale = f.menu_time_scale;
            return true;
        };
        r.set_camera_fov = [](void* p, bool active, float deg, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.camera_fov_active = active;
            f.camera_fov = active ? deg : 70.0f;
            return true;
        };
        r.get_camera_fov = [](void* p, float& deg) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.camera_fov_active) return false;
            deg = f.camera_fov;
            return true;
        };
        r.set_free_fly = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.free_fly = en;
            return true;
        };
        r.get_free_fly = [](void* p) -> bool { return static_cast<ServerCommandsFixture*>(p)->free_fly; };
        r.set_fly_speed = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.fly_speed = s;
            return true;
        };
        r.get_fly_speed = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->fly_speed; };
        r.set_move_speed = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.move_speed = s;
            return true;
        };
        r.get_move_speed = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->move_speed; };
        r.set_jump_scale = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.jump_scale = s;
            return true;
        };
        r.get_jump_scale = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->jump_scale; };
        r.set_game_speed = [](void* p, bool active, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.game_speed_active = active;
            f.game_speed = active ? s : 1.0f;
            return true;
        };
        r.get_game_speed = [](void* p, float& s) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.game_speed_active) return false;
            s = f.game_speed;
            return true;
        };
        r.set_stealth = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.stealth = en;
            return true;
        };
        r.get_stealth = [](void* p) -> bool { return static_cast<ServerCommandsFixture*>(p)->stealth; };
        r.set_no_wanted = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.no_wanted = en;
            return true;
        };
        r.get_no_wanted = [](void* p) -> bool { return static_cast<ServerCommandsFixture*>(p)->no_wanted; };
        r.set_shop_price_scale = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.shop_price_scale = s;
            return true;
        };
        r.get_shop_price_scale = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->shop_price_scale; };
        r.get_camera_pose = [](void* p, CameraPoseSnapshot& out, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out = CameraPoseSnapshot{true, 10.0f, 32.0f, -5.0f, 0.0f, -0.5f, 0.866f, 1.0f, 0.0f, 0.0f, 0.0f, 0.866f, 0.5f, f.camera_fov, f.camera_roll_deg};
            return true;
        };
        r.set_camera_roll = [](void* p, float deg, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.camera_roll_deg = deg;
            return true;
        };
        r.get_camera_roll = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->camera_roll_deg; };
        r.set_free_cam = [](void* p, bool en, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.free_cam = en;
            return true;
        };
        r.get_free_cam = [](void* p) -> bool { return static_cast<ServerCommandsFixture*>(p)->free_cam; };
        r.set_free_cam_speed = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.free_cam_speed = s;
            return true;
        };
        r.get_free_cam_speed = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->free_cam_speed; };
        r.set_free_cam_pos = [](void* p, float x, float y, float z, const FreeCamDirection* direction, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.free_cam_x = x; f.free_cam_y = y; f.free_cam_z = z; f.free_cam_pos_set = true;
            if (direction) f.free_cam_direction = *direction;
            return true;
        };
        r.set_camera_dof = [](void* p, bool ov, bool en, float focus, float focal, float ap, float bokeh, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.dof.override_active = ov;
            if (ov) {
                f.dof.enabled = en; f.dof.focus_distance = focus; f.dof.focal_length = focal;
                f.dof.aperture = ap; f.dof.bokeh_size = bokeh;
            }
            return true;
        };
        r.get_camera_dof = [](void* p, CameraDofConfig& out) -> bool {
            out = static_cast<ServerCommandsFixture*>(p)->dof;
            return true;
        };
        r.query_ground_height = [](void* p, float x, float z, float& out_y, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out_y = 20.0f + 0.01f * (x - z);
            return true;
        };
        r.query_raycast = [](void* p, float max_dist, RaycastHit& out, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out = RaycastHit{true, 10.0f, 20.0f, 15.0f, std::min(max_dist, 24.0f)};
            return true;
        };
        r.get_map_zoom = [](void* p, float& out_zoom, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out_zoom = f.map_zoom * f.map_zoom_scale;
            return true;
        };
        r.set_map_zoom_scale = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.map_zoom_scale = s;
            return true;
        };
        r.get_map_zoom_scale = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->map_zoom_scale; };
        r.set_craft_cost_scale = [](void* p, float s, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.craft_cost_scale = s;
            return true;
        };
        r.get_craft_cost_scale = [](void* p) -> float { return static_cast<ServerCommandsFixture*>(p)->craft_cost_scale; };
        r.get_appearance_parts = [](void* p, std::vector<AppearancePartEntry>& out, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out = f.parts;
            return true;
        };
        r.set_part_visibility = [](void* p, uint32_t key, int8_t mode, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            for (auto& pt : f.parts) {
                if (pt.key == key) { pt.override_mode = mode; return true; }
            }
            f.parts.push_back({key, {}, mode, -1.0f});
            return true;
        };
        r.clear_part_overrides = [](void* p, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            for (auto& pt : f.parts) pt.override_mode = -1;
            return true;
        };
        r.get_customization_state = [](void* p, CustomizationRecord& out, std::string& err) -> bool {
            const auto& f = *static_cast<ServerCommandsFixture*>(p);
            if (!f.queue_ok) { err = f.queue_error; return false; }
            out = f.customization;
            return true;
        };
        r.queue_open_ui_panel = [](void* p, std::string_view name, std::string& err) -> bool {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.queue_calls;
            if (!f.queue_ok) { err = f.queue_error; return false; }
            f.opened_panels.emplace_back(name);
            return true;
        };
        r.get_observed_ui_panels = [](void* p, std::vector<std::string>& out) -> bool {
            out = static_cast<ServerCommandsFixture*>(p)->observed_panels;
            return true;
        };
        r.reset_server_queue = [](void* p) {
            auto& f = *static_cast<ServerCommandsFixture*>(p);
            ++f.reset_calls;
            f.time_scale = 1.0f;
            f.interact_hold_active = false;
            f.interact_hold_seconds = 0.0f;
            f.durability_wear = 1.0f;
            f.gather_mult = 1;
            f.damage_dealt = 1.0f;
            f.damage_taken = 1.0f;
            f.skill_xp_mult = 1.0f;
            f.ammo_saving = false;
            f.infinite_items = 0;
            f.stamina_cost_scale = 1.0f;
            f.mp_cost_scale = 1.0f;
            f.flight_freedom = false;
            f.no_timewrap_cooldown = false;
            f.parry_window_scale = 1.0f;
            f.menu_time_scale_active = false;
            f.menu_time_scale = 0.3f;
            f.camera_fov_active = false;
            f.camera_fov = 70.0f;
            f.free_fly = false;
            f.fly_speed = 25.0f;
            f.move_speed = 1.0f;
            f.jump_scale = 1.0f;
            f.game_speed_active = false;
            f.game_speed = 1.0f;
            f.stealth = false;
            f.no_wanted = false;
            f.shop_price_scale = 1.0f;
            f.camera_roll_deg = 0.0f;
            f.free_cam = false;
            f.free_cam_speed = 20.0f;
            f.free_cam_pos_set = false;
            f.dof = CameraDofConfig{};
            f.map_zoom_scale = 1.0f;
            f.craft_cost_scale = 1.0f;
            for (auto& pt : f.parts) pt.override_mode = -1;
            f.opened_panels.clear();
            f.queued.clear();
            f.actor_stats.clear();
            f.equips.clear();
            f.unequips.clear();
            f.inv_adds.clear();
            f.inv_removes.clear();
            f.times.clear();
            f.weathers.clear();
            f.teleports.clear();
        };
        return r;
    }
};

void server_commands_test(const fs::path& root) {
    // Default config keeps ServerCommands off.
    {
        Fake cfg_fake;
        CHECK(!configured_limits(cfg_fake.api).server_commands);
        cfg_fake.settings["ServerCommands"] = 1;
        CHECK(configured_limits(cfg_fake.api).server_commands);
    }
    // ServerCommands=0 retains legacy refusal and never calls install/queue.
    {
        ServerCommandsFixture fix;
        const auto dir = root / "default_off";
        script(dir, "srv", R"lua(
            bsx.on('frame', function()
                local ok, why = game.stats.add(0, 5000)
                assert(ok == nil and why == 'stat request semantics and FRAME calling context are not verified')
                local ok2, why2 = game.camera.set_roll(10.0)
                assert(ok2 == nil and string.find(why2, 'ServerCommands=1', 1, true))
                local ok3, why3 = game.gameplay.set_craft_cost_scale(0.0)
                assert(ok3 == nil and string.find(why3, 'ServerCommands=1', 1, true))
                local ok4, why4 = game.ui.open_panel('WorldMapView')
                assert(ok4 == nil and string.find(why4, 'ServerCommands=1', 1, true))
                bsx.log('default_off_ok')
            end)
        )lua", R"({"name":"SrvDefaultOff","version":"1","lua_api":4,"changes":true,"needs_ids":[]})");
        Fake f; approve(f, dir, "srv");
        Host h(f.api, dir, fix.requirements());
        CHECK(h.start()); f.send(BSX_EVENT_WORLD_READY, nullptr); f.frame(); on(h);
        CHECK(f.logged("default_off_ok") && fix.install_calls == 0 && fix.queue_calls == 0);
    }
    // ServerCommands=1 waits for world_ready, enforces exact build & bounds, queues on world_ready, and resets on save_load.
    {
        ServerCommandsFixture fix;
        const auto dir = root / "enabled";
        script(dir, "srv", R"lua(
            bsx.on('frame', function(e)
                if e.frame == 1 then
                    local ok, why = game.stats.add(0, -50000)
                    assert(ok == nil and why == 'world is not ready')
                    bsx.log('frame1_not_ready')
                elseif e.frame == 2 then
                    assert(game.stats.add(0, -50000) == true)
                    assert(game.stats.add(25, 25000) == true)
                    assert(game.inventory.add(2075, 5) == true)
                    assert(game.inventory.add(2075, 10000000) == true)
                    assert(game.inventory.remove(0, 3, 2) == true)
                    assert(game.world.time_scale() == 1.0)
                    assert(game.world.set_time_scale(0.5) == true)
                    assert(game.world.time_scale() == 0.5)
                    assert(game.gameplay.set_interact_hold(0.0) == true)
                    assert(game.gameplay.interact_hold() == 0.0)
                    assert(game.gameplay.set_interact_hold(nil) == true)
                    assert(game.gameplay.interact_hold() == nil)
                    assert(game.gameplay.set_interact_hold(0.25) == true)
                    assert(game.gameplay.interact_hold() == 0.25)
                    assert(game.gameplay.set_durability_wear(0.0) == true)
                    assert(game.gameplay.durability_wear() == 0.0)
                    assert(game.gameplay.set_gather_multiplier(4) == true)
                    assert(game.gameplay.gather_multiplier() == 4)
                    assert(game.world.set_time(14, 30, 15, true) == true)
                    assert(game.world.set_weather({precipitation=80, humidity=70, cloudiness=90, wind_direction=45, wind_speed=12, fog=0.4, cloud_density=0.85, cloud_alpha=0.95, cloud_speed=1.5, cloud_thickness=1.8, sun_brightness=0.5, wetness=0.75, dust=0.25}) == true)
                    assert(game.world.reset_weather() == true)
                    assert(game.world.teleport(-100.5, 25.0, 420.25, 90.0) == true)
                    assert(game.world.teleport(10.0, 20.0, 30.0, nil, true) == true)
                    assert(game.stats.add_actor(0xA0100002, 0, -2500) == true)
                    assert(game.equipment.equip(0, 4) == true)
                    assert(game.equipment.equip(1, 2, 7) == true)
                    assert(game.equipment.unequip(7) == true)
                    assert(game.gameplay.damage_dealt() == 1.0)
                    assert(game.gameplay.set_damage_dealt(3.5) == true)
                    assert(game.gameplay.damage_dealt() == 3.5)
                    assert(game.gameplay.damage_taken() == 1.0)
                    assert(game.gameplay.set_damage_taken(0.0) == true)
                    assert(game.gameplay.damage_taken() == 0.0)
                    assert(game.gameplay.skill_xp_multiplier() == 1.0)
                    assert(game.gameplay.set_skill_xp_multiplier(4.0) == true)
                    assert(game.gameplay.skill_xp_multiplier() == 4.0)
                    assert(game.gameplay.ammo_saving() == false)
                    assert(game.gameplay.set_ammo_saving(true) == true)
                    assert(game.gameplay.ammo_saving() == true)
                    assert(game.gameplay.infinite_items() == 0)
                    assert(game.gameplay.set_infinite_items(2) == true)
                    assert(game.gameplay.infinite_items() == 2)
                    assert(game.gameplay.stamina_cost_scale() == 1.0)
                    assert(game.gameplay.set_stamina_cost_scale(0.0) == true)
                    assert(game.gameplay.stamina_cost_scale() == 0.0)
                    assert(game.gameplay.mp_cost_scale() == 1.0)
                    assert(game.gameplay.set_mp_cost_scale(0.5) == true)
                    assert(game.gameplay.mp_cost_scale() == 0.5)
                    assert(game.gameplay.flight_freedom() == false)
                    assert(game.gameplay.set_flight_freedom(true) == true)
                    assert(game.gameplay.flight_freedom() == true)
                    assert(game.gameplay.no_timewrap_cooldown() == false)
                    assert(game.gameplay.set_no_timewrap_cooldown(true) == true)
                    assert(game.gameplay.no_timewrap_cooldown() == true)
                    assert(game.gameplay.parry_window_scale() == 1.0)
                    assert(game.gameplay.set_parry_window_scale(2.5) == true)
                    assert(game.gameplay.parry_window_scale() == 2.5)
                    assert(game.gameplay.menu_time_scale() == nil)
                    assert(game.gameplay.set_menu_time_scale(0.0) == true)
                    assert(game.gameplay.menu_time_scale() == 0.0)
                    assert(game.gameplay.set_menu_time_scale(nil) == true)
                    assert(game.gameplay.menu_time_scale() == nil)
                    assert(game.gameplay.set_menu_time_scale(0.0) == true)
                    assert(game.camera.fov() == nil)
                    assert(game.camera.set_fov(95.0) == true)
                    assert(game.camera.fov() == 95.0)
                    assert(game.camera.set_fov(nil) == true)
                    assert(game.camera.fov() == nil)
                    assert(game.camera.set_fov(100.0) == true)
                    assert(game.movement.free_fly() == false)
                    assert(game.movement.set_free_fly(true) == true)
                    assert(game.movement.free_fly() == true)
                    assert(game.movement.fly_speed() == 25.0)
                    assert(game.movement.set_fly_speed(60.0) == true)
                    assert(game.movement.fly_speed() == 60.0)
                    assert(game.movement.speed() == 1.0)
                    assert(game.movement.set_speed(2.0) == true)
                    assert(game.movement.speed() == 2.0)
                    assert(game.movement.jump_scale() == 1.0)
                    assert(game.movement.set_jump_scale(1.5) == true)
                    assert(game.movement.jump_scale() == 1.5)
                    assert(game.world.game_speed() == nil)
                    assert(game.world.set_game_speed(0.25) == true)
                    assert(game.world.game_speed() == 0.25)
                    assert(game.gameplay.stealth() == false)
                    assert(game.gameplay.set_stealth(true) == true)
                    assert(game.gameplay.stealth() == true)
                    assert(game.gameplay.no_wanted() == false)
                    assert(game.gameplay.set_no_wanted(true) == true)
                    assert(game.gameplay.no_wanted() == true)
                    assert(game.gameplay.shop_price_scale() == 1.0)
                    assert(game.gameplay.set_shop_price_scale(0.0) == true)
                    assert(game.gameplay.shop_price_scale() == 0.0)
                    local bad1, w1 = game.stats.add(-1, 1000)
                    assert(bad1 == nil and w1 == 'stat_id must be an integer from 0 through 65534')
                    local bad2, w2 = game.stats.add(0, 0)
                    assert(bad2 == nil and string.find(w2, 'delta', 1, true))
                    local bad2b, _ = game.stats.add_actor(0, 0, 1)
                    assert(bad2b == nil)
                    local bad2c, _ = game.equipment.equip(0, -1)
                    assert(bad2c == nil)
                    local bad2d, _ = game.equipment.unequip(-1)
                    assert(bad2d == nil)
                    local bad3, _ = game.inventory.add(2075, 0)
                    assert(bad3 == nil)
                    local bad3b, _ = game.inventory.add(2075, 10000001)
                    assert(bad3b == nil)
                    local bad4, _ = game.inventory.remove(0, -1, 1)
                    assert(bad4 == nil)
                    local bad5, _ = game.world.set_time(24, 0)
                    assert(bad5 == nil)
                    local bad6, _ = game.world.set_weather({precipitation=1/0})
                    assert(bad6 == nil)
                    local bad6b, _ = game.world.set_weather({fog=-0.1})
                    assert(bad6b == nil)
                    local bad6c, _ = game.world.set_weather({sun_brightness=2.5})
                    assert(bad6c == nil)
                    local bad7, _ = game.world.teleport(0, 0, 0/0)
                    assert(bad7 == nil)
                    local bad7b, _ = game.world.teleport(0, 0, 0, nil, 'yes')
                    assert(bad7b == nil)
                    local bad8, _ = game.world.set_time_scale(0.05)
                    assert(bad8 == nil)
                    local bad9, _ = game.world.set_time_scale(3.5)
                    assert(bad9 == nil)
                    local bad10, _ = game.gameplay.set_interact_hold(-0.1)
                    assert(bad10 == nil)
                    local bad11, _ = game.gameplay.set_interact_hold(5.5)
                    assert(bad11 == nil)
                    local bad12, _ = game.gameplay.set_durability_wear(-0.1)
                    assert(bad12 == nil)
                    local bad13, _ = game.gameplay.set_durability_wear(1.5)
                    assert(bad13 == nil)
                    local bad14, _ = game.gameplay.set_gather_multiplier(0)
                    assert(bad14 == nil)
                    local bad15, _ = game.gameplay.set_gather_multiplier(2.5)
                    assert(bad15 == nil)
                    local bad16, _ = game.gameplay.set_gather_multiplier(11)
                    assert(bad16 == nil)
                    local bad17, _ = game.gameplay.set_damage_dealt(-0.1)
                    assert(bad17 == nil)
                    local bad18, _ = game.gameplay.set_damage_dealt(20.5)
                    assert(bad18 == nil)
                    local bad19, _ = game.gameplay.set_damage_taken(-0.1)
                    assert(bad19 == nil)
                    local bad20, _ = game.gameplay.set_damage_taken(5.5)
                    assert(bad20 == nil)
                    local bad21, _ = game.gameplay.set_skill_xp_multiplier(-0.1)
                    assert(bad21 == nil)
                    local bad22, _ = game.gameplay.set_skill_xp_multiplier(105.0)
                    assert(bad22 == nil)
                    local bad23, _ = game.gameplay.set_infinite_items(3)
                    assert(bad23 == nil)
                    local bad24, _ = game.gameplay.set_stamina_cost_scale(-0.1)
                    assert(bad24 == nil)
                    local bad25, _ = game.gameplay.set_mp_cost_scale(6.0)
                    assert(bad25 == nil)
                    local bad26, _ = game.gameplay.set_parry_window_scale(0.1)
                    assert(bad26 == nil)
                    local bad27, _ = game.gameplay.set_menu_time_scale(1.5)
                    assert(bad27 == nil)
                    local bad28, _ = game.camera.set_fov(15.0)
                    assert(bad28 == nil)
                    local bad29, _ = game.camera.set_fov(150.0)
                    assert(bad29 == nil)
                    local bad30, _ = game.movement.set_fly_speed(2.0)
                    assert(bad30 == nil)
                    local bad31, _ = game.movement.set_speed(15.0)
                    assert(bad31 == nil)
                    local bad32, _ = game.movement.set_jump_scale(6.0)
                    assert(bad32 == nil)
                    local bad33, _ = game.world.set_game_speed(10.0)
                    assert(bad33 == nil)
                    local bad34, _ = game.gameplay.set_shop_price_scale(-0.5)
                    assert(bad34 == nil)
                    bsx.log('frame2_queued')
                elseif e.frame == 3 then
                    local ok, why = game.stats.add(0, 1000)
                    assert(ok == nil and why == 'world is not ready')
                    assert(game.world.time_scale() == 1.0)
                    assert(game.world.game_speed() == nil)
                    assert(game.gameplay.interact_hold() == nil)
                    assert(game.gameplay.durability_wear() == 1.0)
                    assert(game.gameplay.gather_multiplier() == 1)
                    assert(game.gameplay.damage_dealt() == 1.0)
                    assert(game.gameplay.damage_taken() == 1.0)
                    assert(game.gameplay.skill_xp_multiplier() == 1.0)
                    assert(game.gameplay.ammo_saving() == false)
                    assert(game.gameplay.infinite_items() == 0)
                    assert(game.gameplay.stamina_cost_scale() == 1.0)
                    assert(game.gameplay.mp_cost_scale() == 1.0)
                    assert(game.gameplay.flight_freedom() == false)
                    assert(game.gameplay.no_timewrap_cooldown() == false)
                    assert(game.gameplay.parry_window_scale() == 1.0)
                    assert(game.gameplay.menu_time_scale() == nil)
                    assert(game.gameplay.stealth() == false)
                    assert(game.gameplay.no_wanted() == false)
                    assert(game.gameplay.shop_price_scale() == 1.0)
                    assert(game.movement.free_fly() == false)
                    assert(game.movement.fly_speed() == 25.0)
                    assert(game.movement.speed() == 1.0)
                    assert(game.movement.jump_scale() == 1.0)
                    assert(game.camera.fov() == nil)
                    bsx.log('frame3_reset')
                end
            end)
        )lua", R"({"name":"SrvEnabled","version":"1","lua_api":4,"changes":true,"uses":["server_commands"]})");
        Fake f; approve(f, dir, "srv");
        Limits lim; lim.server_commands = true;
        Host h(f.api, dir, fix.requirements(), lim);
        CHECK(h.start());
        f.frame(1); on(h);
        CHECK(f.logged("frame1_not_ready") && fix.install_calls == 1 && fix.queue_calls == 0);
        f.send(BSX_EVENT_WORLD_READY, nullptr);
        f.frame(2); on(h);
        CHECK(f.logged("frame2_queued") && fix.queue_calls == 14 && fix.queued.size() == 2 &&
              fix.queued[0].first == 0 && fix.queued[0].second == -50000 &&
              fix.queued[1].first == 25 && fix.queued[1].second == 25000 &&
              fix.actor_stats.size() == 1 && fix.actor_stats[0].actor_key == 0xA0100002u && fix.actor_stats[0].stat_id == 0 && fix.actor_stats[0].delta == -2500 &&
              fix.equips.size() == 2 && fix.equips[0].bucket == 0 && fix.equips[0].index == 4 && fix.equips[0].slot_tag == 0xFFFFu &&
              fix.equips[1].bucket == 1 && fix.equips[1].index == 2 && fix.equips[1].slot_tag == 7 &&
              fix.unequips.size() == 1 && fix.unequips[0] == 7 &&
              fix.inv_adds.size() == 2 && fix.inv_adds[0].row == 2075 && fix.inv_adds[0].count == 5 &&
              fix.inv_adds[1].count == 10000000 &&
              fix.inv_removes.size() == 1 && fix.inv_removes[0].slot == 3 && fix.inv_removes[0].count == 2 &&
              fix.times.size() == 1 && fix.times[0].h == 14 && fix.times[0].m == 30 && fix.times[0].s == 15 && fix.times[0].same_day &&
              fix.weathers.size() == 1 && fix.weathers[0].p == 80.0f &&
              fix.weathers[0].ex.fog == 0.4f && fix.weathers[0].ex.cloud_density == 0.85f &&
              fix.weathers[0].ex.cloud_alpha == 0.95f && fix.weathers[0].ex.cloud_speed == 1.5f &&
              fix.weathers[0].ex.cloud_thickness == 1.8f && fix.weathers[0].ex.sun_brightness == 0.5f &&
              fix.weathers[0].ex.wetness == 0.75f && fix.weathers[0].ex.dust == 0.25f &&
              fix.reset_weather_calls == 1 &&
              fix.teleports.size() == 2 && fix.teleports[0].has_yaw && fix.teleports[0].yaw == 90.0f &&
              !fix.teleports[0].snap_ground && !fix.teleports[1].has_yaw && fix.teleports[1].snap_ground);
        f.send(BSX_EVENT_SAVE_LOAD, nullptr);
        CHECK(fix.reset_calls == 1 && fix.queued.empty() && fix.actor_stats.empty() && fix.equips.empty() &&
              fix.unequips.empty() && fix.inv_adds.empty() && fix.time_scale == 1.0f &&
              !fix.interact_hold_active && fix.durability_wear == 1.0f && fix.gather_mult == 1 &&
              fix.damage_dealt == 1.0f && fix.damage_taken == 1.0f);
        f.frame(3); on(h);
        CHECK(f.logged("frame3_reset") && fix.queue_calls == 14);
    }
    // Unapproved script still cannot call game.stats.add even with ServerCommands=1.
    {
        ServerCommandsFixture fix;
        const auto dir = root / "unapproved";
        script(dir, "srv", R"lua(
            bsx.on('frame', function()
                assert(game.stats.add == nil and game.stats.add_actor == nil)
                assert(game.equipment.equip == nil and game.equipment.unequip == nil)
                assert(game.gameplay ~= nil and game.gameplay.interact_hold() == nil and game.gameplay.durability_wear() == 1.0 and game.gameplay.gather_multiplier() == 1)
                assert(game.gameplay.damage_dealt() == 1.0 and game.gameplay.damage_taken() == 1.0)
                assert(game.gameplay.skill_xp_multiplier() == 1.0 and game.gameplay.ammo_saving() == false and game.camera.fov() == nil)
                assert(game.gameplay.stealth() == false and game.gameplay.no_wanted() == false and game.gameplay.shop_price_scale() == 1.0)
                assert(game.gameplay.craft_cost_scale() == 1.0 and game.world.map_zoom_scale() == 1.0)
                assert(game.camera.roll() == 0.0 and game.camera.free_cam() == false and game.camera.dof() ~= nil)
                assert(game.movement.free_fly() == false and game.movement.speed() == 1.0 and game.world.game_speed() == nil)
                assert(game.gameplay.set_interact_hold == nil and game.gameplay.set_durability_wear == nil and game.gameplay.set_gather_multiplier == nil)
                assert(game.gameplay.set_damage_dealt == nil and game.gameplay.set_damage_taken == nil and game.camera.set_fov == nil)
                assert(game.gameplay.set_craft_cost_scale == nil and game.world.set_map_zoom_scale == nil)
                assert(game.camera.set_roll == nil and game.camera.set_free_cam == nil and game.camera.set_dof == nil)
                assert(game.appearance.parts ~= nil and game.appearance.set_part_visibility == nil and game.appearance.clear_part_overrides == nil)
                assert(game.ui.observed_panels ~= nil and game.ui.open_panel == nil)
                assert(game.movement.set_free_fly == nil and game.world.set_game_speed == nil and game.gameplay.set_stealth == nil)
                bsx.log('unapproved_ok')
            end)
        )lua", R"({"name":"SrvUnapproved","version":"1","lua_api":4,"changes":true,"needs_ids":[]})");
        Fake f; Limits lim; lim.server_commands = true;
        Host h(f.api, dir, fix.requirements(), lim);
        CHECK(h.start()); f.send(BSX_EVENT_WORLD_READY, nullptr); f.frame();
        CHECK(h.status().size() == 1 && h.status()[0].state.find("on (read-only") == 0);
        CHECK(f.logged("unapproved_ok") && fix.queue_calls == 0);
    }
    // Non-exact build and install failure fail closed cleanly.
    {
        ServerCommandsFixture fix;
        fix.install_ok = false;
        const auto dir = root / "failures";
        script(dir, "srv", R"lua(
            bsx.on('frame', function(e)
                local ok, why = game.stats.add(0, 1000)
                if e.frame == 1 then
                    assert(ok == nil and why == 'hook install failed')
                else
                    assert(ok == nil and why == 'server stat queue requires exact game build match')
                end
                bsx.log('failure_' .. tostring(e.frame))
            end)
        )lua", R"({"name":"SrvFailures","version":"1","lua_api":3,"changes":true,"needs_ids":[]})");
        Fake f; approve(f, dir, "srv");
        Limits lim; lim.server_commands = true;
        Host h(f.api, dir, fix.requirements(), lim);
        CHECK(h.start()); f.send(BSX_EVENT_WORLD_READY, nullptr);
        f.frame(1); on(h);
        CHECK(f.logged("Lua server commands disabled: hook install failed") && f.logged("failure_1"));
        fix.build = 0;
        f.frame(2); on(h);
        CHECK(f.logged("failure_2") && fix.queue_calls == 0);
    }
    // API 9 bookmarks accept a complete direction and preserve it on position-only moves.
    {
        ServerCommandsFixture fix;
        const auto dir = root / "free_cam_shot";
        script(dir, "shot", R"lua(
            bsx.on('world_ready', function()
                assert(game.photo.availability().server_commands == true)
                assert(game.camera.set_free_cam_pos(1, 2, 3, 0, 0, 1) == nil)
                assert(game.camera.set_free_cam(true))
                assert(game.camera.set_free_cam_pos(1, 2, 3, 6, 8, 0))
                assert(game.camera.set_free_cam_pos(4, 5, 6))
                assert(game.camera.set_free_cam_pos(7, 8, 9, 1, 0) == nil)
                assert(game.camera.set_free_cam_pos(7, 8, 9, 0, 0, 0) == nil)
                assert(game.camera.set_free_cam_pos(7, 8, 9, 0, 0, math.huge) == nil)
                bsx.log('shot_ok')
            end)
        )lua", R"({"name":"FreeCamShot","version":"1","lua_api":9,"changes":true,"uses":["photo","camera","server_commands"]})");
        auto req = fix.requirements();
        req.photo_availability = [](void*) { return PhotoAvailabilityConfig{}; };
        Fake f; approve(f, dir, "shot");
        Limits lim; lim.server_commands = true;
        Host h(f.api, dir, req, lim);
        CHECK(h.start());
        f.frame(0);
        bsx_world_ready_event wr{sizeof wr, 1, nullptr, 0, 0};
        f.send(BSX_EVENT_WORLD_READY, &wr); f.frame(1); on(h);
        CHECK(f.logged("shot_ok") && fix.free_cam_x == 4 && fix.free_cam_y == 5 && fix.free_cam_z == 6);
        // Simulate a renderer with a negative view axis. Restore first, then
        // rotate the native view by 90 degrees and check mouse look still works.
        FreeCamAim aim{};
        aim.restore(fix.free_cam_direction);
        float mat[16]{}, forward[3]{0, 0, 1}, right[3]{1, 0, 0}, up[3]{0, 1, 0};
        mat[0] = -1; mat[5] = 1; mat[10] = -1;
        aim.apply(mat, -1, forward, right, up);
        CHECK(std::abs(forward[0] - 0.6f) < 1e-5f && std::abs(forward[1] - 0.8f) < 1e-5f);
        CHECK(std::abs(mat[2] + 0.6f) < 1e-5f && std::abs(mat[6] + 0.8f) < 1e-5f);
        CHECK(std::abs(mat[8] - 1.0f) < 1e-5f && std::abs(mat[5] - 0.6f) < 1e-5f);
        FreeCamDirection turned{};
        CHECK(FreeCamDirection::from_vector(1, 0, 0, turned));
        turned.basis(forward, right, up);
        aim.apply(mat, -1, forward, right, up);
        CHECK(std::abs(forward[2] + 0.6f) < 1e-5f && std::abs(forward[1] - 0.8f) < 1e-5f);
        FreeCamDirection vertical{};
        CHECK(FreeCamDirection::from_vector(0, 1, 0, vertical));
        aim.restore(vertical);
        turned.basis(forward, right, up);
        aim.apply(mat, -1, forward, right, up);
        CHECK(std::abs(forward[1] - 1.0f) < 1e-5f && std::abs(right[0] - 1.0f) < 1e-5f);
    }
    // Wave B: camera pose/roll/free_cam/dof, ground_height/raycast/map_zoom, craft_cost_scale, appearance, ui.
    {
        ServerCommandsFixture fix;
        const auto dir = root / "wave_b_srv";
        script(dir, "wb", R"lua(
            bsx.on('frame', function(e)
                if e.frame == 1 then
                    local pose = game.camera.pose()
                    assert(pose and pose.valid and pose.x == 10.0 and pose.y == 32.0 and pose.z == -5.0)
                    assert(game.camera.roll() == 0.0)
                    assert(game.camera.set_roll(22.5) == true and game.camera.roll() == 22.5)
                    assert(game.camera.free_cam() == false)
                    assert(game.camera.set_free_cam(true) == true and game.camera.free_cam() == true)
                    assert(game.camera.free_cam_speed() == 20.0)
                    assert(game.camera.set_free_cam_speed(45.0) == true and game.camera.free_cam_speed() == 45.0)
                    assert(game.camera.set_free_cam_pos(1.0, 2.0, 3.0) == true)
                    local dof0 = game.camera.dof()
                    assert(dof0 and dof0.override_active == false)
                    assert(game.camera.set_dof({enabled=true, focus_distance=4.0, focal_length=85.0, aperture=1.8, bokeh_size=7.0}) == true)
                    local dof1 = game.camera.dof()
                    assert(dof1 and dof1.override_active == true and dof1.enabled == true and dof1.focal_length == 85.0)
                    assert(game.camera.set_dof(nil) == true and game.camera.dof().override_active == false)
                    assert(game.camera.set_dof({enabled=true, focus_distance=12.0}) == true)
                    assert(game.world.ground_height(100.0, 0.0) == 21.0)
                    local hit = game.world.raycast(120.0)
                    assert(hit and hit.hit == true and hit.distance == 24.0)
                    assert(game.world.map_zoom_scale() == 1.0)
                    assert(game.world.set_map_zoom_scale(2.0) == true and game.world.map_zoom_scale() == 2.0)
                    assert(game.world.map_zoom() == 2.5)
                    assert(game.gameplay.craft_cost_scale() == 1.0)
                    assert(game.gameplay.set_craft_cost_scale(0.0) == true and game.gameplay.craft_cost_scale() == 0.0)
                    local pts = game.appearance.parts()
                    assert(pts and #pts == 2 and pts[1].name == 'hat_01')
                    assert(game.appearance.set_part_visibility(101, 0) == true)
                    assert(game.appearance.parts()[1].override_mode == 0)
                    assert(game.appearance.clear_part_overrides() == true)
                    assert(game.appearance.parts()[1].override_mode == -1)
                    assert(game.appearance.set_part_visibility(101, 0) == true)
                    local cust = game.appearance.customization()
                    assert(cust and cust.valid and #cust.mesh_parts == 1 and #cust.decorations == 1)
                    local panels = game.ui.observed_panels()
                    assert(panels and #panels == 2 and panels[1] == 'InventoryEquipmentPanel')
                    assert(game.ui.open_panel('WorldMapView') == true)
                    assert((game.camera.set_roll(200.0)) == nil)
                    assert((game.camera.set_free_cam_speed(0.5)) == nil)
                    assert((game.camera.set_dof({aperture=0.1})) == nil)
                    assert((game.world.set_map_zoom_scale(5.0)) == nil)
                    assert((game.gameplay.set_craft_cost_scale(1.5)) == nil)
                    assert((game.appearance.set_part_visibility(0, 0)) == nil)
                    assert((game.appearance.set_part_visibility(101, 2)) == nil)
                    assert((game.ui.open_panel('')) == nil)
                    bsx.log('wb_frame1_ok')
                elseif e.frame == 2 then
                    assert(game.camera.roll() == 0.0 and game.camera.free_cam() == false)
                    assert(game.camera.free_cam_speed() == 20.0 and game.camera.dof().override_active == false)
                    assert(game.world.map_zoom_scale() == 1.0 and game.gameplay.craft_cost_scale() == 1.0)
                    assert(game.appearance.parts()[1].override_mode == -1)
                    bsx.log('wb_frame2_reset_ok')
                end
            end)
        )lua", R"({"name":"WaveBSrv","version":"1","lua_api":4,"changes":true,"uses":["ui","positions","world","server_commands"]})");
        Fake f; approve(f, dir, "wb");
        Limits lim; lim.server_commands = true;
        Host h(f.api, dir, fix.requirements(), lim);
        CHECK(h.start()); f.send(BSX_EVENT_WORLD_READY, nullptr);
        f.frame(1); on(h);
        CHECK(f.logged("wb_frame1_ok") && fix.free_cam && fix.free_cam_pos_set &&
              fix.camera_roll_deg == 22.5f && fix.map_zoom_scale == 2.0f &&
              fix.craft_cost_scale == 0.0f && fix.opened_panels.size() == 1 &&
              fix.opened_panels[0] == "WorldMapView" && fix.parts[0].override_mode == 0);
        f.send(BSX_EVENT_SAVE_LOAD, nullptr);
        CHECK(fix.camera_roll_deg == 0.0f && !fix.free_cam && fix.map_zoom_scale == 1.0f &&
              fix.craft_cost_scale == 1.0f && !fix.dof.override_active &&
              fix.parts[0].override_mode == -1 && fix.opened_panels.empty());
        f.send(BSX_EVENT_WORLD_READY, nullptr);
        f.frame(2); on(h);
        CHECK(f.logged("wb_frame2_reset_ok"));
    }
}
