// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include "service.h"
#include <bsx/status.h>
#include <bsx/world.h>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bsx::lua {
namespace rules { struct Rule; }
enum class PolicyId;
struct Policies;
struct Limits {
    std::size_t memory_bytes = 64 * 1024 * 1024;
    std::size_t disk_bytes = 4 * 1024 * 1024;
    std::chrono::milliseconds callback_time{50};
    bool enable_jit = true;
    bool hot_reload = true;
    bool snapshot_provider = true;
    bool server_commands = false;
    bool dev_mode = false;
};

struct Address { std::uintptr_t value = 0; std::string status; };
struct Value { bool ok = false; std::uint64_t value = 0; std::string status; };  // offset IDs
using PackResults = std::map<std::string, Address, std::less<>>;

struct SnapshotActor {
    std::uintptr_t address = 0;
    uint32_t key = 0;
    bool controlled = false;
    bool dead = false;
    bool has_dead = false;
    bool has_position = false;
    double position[3]{};
    bool has_yaw = false;
    double yaw_deg = 0.0;
    bool has_character_row = false;
    uint16_t character_row = 0;
    bool has_faction = false;
    uint16_t faction = 0;
    uint8_t kind = 0; // 0 = other, 1 = normal, 2 = child
    bool has_character_name = false;
    std::string character_name;
    bool has_display_name = false;
    std::string display_name;
};

struct TargetSnapshot {
    uint32_t actor_key = 0;
    uint64_t sequence = 0;
    uint64_t age_ms = 0;
    bool available = false;
};

struct ItemSearchHit {
    uint16_t row = 0;
    uint32_t key = 0;
    std::string internal_name;
    std::string display_name;
    int64_t max_stack = 0;
    uint16_t max_durability = 0;
    bool dyeable = false;
    bool has_cooldown = false;
    int64_t cooldown_ms = 0;
};

enum class DataTableKind : uint8_t {
    Characters = 0,
    Skills = 1,
    Buffs = 2,
    Quests = 3,
    Stores = 4,
    CraftTools = 5,
    Recipes = 6,
    Items = 7,
    Categories = 8,
};

struct TableRowHit {
    uint32_t row = 0;
    uint32_t key = 0;
    std::string internal_name;
    std::string display_name;
    bool has_is_farm_animal = false;
    bool is_farm_animal = false;
    bool has_status_group_row = false;
    uint16_t status_group_row = 0;
    bool has_apply_type = false;
    uint8_t apply_type = 0;
    bool has_use_global_timer = false;
    bool use_global_timer = false;
    bool has_min_level = false;
    int32_t min_level = 0;
    bool has_max_level = false;
    int32_t max_level = 0;
    bool has_is_blocked = false;
    bool is_blocked = false;
    bool has_fixed_price = false;
    bool fixed_price = false;
    bool has_store_type = false;
    uint8_t store_type = 0;
    bool has_reduce_price_by_looted_dead_body = false;
    bool reduce_price_by_looted_dead_body = false;
    bool has_reset_day = false;
    int32_t reset_day = 0;
    bool has_reset_hour = false;
    int32_t reset_hour = 0;
    bool has_sellable_stock_count = false;
    int32_t sellable_stock_count = 0;
    bool has_buyable_stock_count = false;
    int32_t buyable_stock_count = 0;
    bool has_sell_percents = false;
    int64_t sell_percents = 0;
    bool has_craft_tool_group_row = false;
    uint16_t craft_tool_group_row = 0;
    bool has_fail_item_row = false;
    uint16_t fail_item_row = 0;
    bool has_craft_tool_row = false;
    uint16_t craft_tool_row = 0;
    bool has_required_knowledge_row = false;
    uint16_t required_knowledge_row = 0;
    bool has_item_consume_type = false;
    uint8_t item_consume_type = 0;
    bool has_apply_enchant_level = false;
    bool apply_enchant_level = false;
    bool has_fixed_material_count = false;
    uint32_t fixed_material_count = 0;
    bool has_category_row = false;
    uint16_t category_row = 0;
    bool has_item_type = false;
    uint8_t item_type = 0;
    bool has_max_stack = false;
    int64_t max_stack = 0;
    bool has_max_durability = false;
    uint16_t max_durability = 0;
    bool has_dyeable = false;
    bool dyeable = false;
};

struct StoreTweakFields {
    bool set_sell_percents = false;
    int64_t sell_percents = 0;
    bool set_sellable_stock_count = false;
    int32_t sellable_stock_count = 0;
    bool set_buyable_stock_count = false;
    int32_t buyable_stock_count = 0;
    bool set_is_blocked = false;
    bool is_blocked = false;
    bool set_fixed_price = false;
    bool fixed_price = false;
    bool set_reset_day = false;
    int32_t reset_day = 0;
    bool set_reset_hour = false;
    int32_t reset_hour = 0;
};

struct BuffTweakFields {
    bool set_min_level = false;
    int32_t min_level = 0;
    bool set_max_level = false;
    int32_t max_level = 0;
    bool set_use_global_timer = false;
    bool use_global_timer = false;
};

struct CraftToolTweakFields {
    bool set_is_blocked = false;
    bool is_blocked = false;
    bool set_fail_item_row = false;
    uint16_t fail_item_row = 0;
};

struct RecipeTweakFields {
    bool set_craft_tool_row = false;
    uint16_t craft_tool_row = 0;
    bool set_required_knowledge_row = false;
    uint16_t required_knowledge_row = 0;
    bool set_apply_enchant_level = false;
    bool apply_enchant_level = false;
    bool set_material_count_scale = false;
    float material_count_scale = 1.0f;
    std::vector<int64_t> material_counts;
};

struct DyeColorGroupEntry {
    uint32_t row = 0;
    uint32_t key = 0;
    std::string internal_name;
    bool is_blocked = false;
    uint32_t color_count = 0;
};

struct DyeTexturePaletteEntry {
    uint32_t row = 0;
    uint16_t key = 0;
    std::string internal_name;
    bool is_blocked = false;
    uint32_t texture_set_index = 0;
    uint32_t texture_set_count = 0;
};

struct WorldSnapshot {
    uint64_t sequence = 0;
    std::uintptr_t controlled = 0;
    uint32_t controlled_key = 0;
    uint32_t total_count = 0;
    bool truncated = false;
    bool has_controlled_dead = false;
    bool controlled_dead = false;
    bool has_cutscene = false;
    bool in_cutscene = false;
    uint64_t cutscene_handle = 0;
    bool has_controlled_character_row = false;
    uint16_t controlled_character_row = 0;
    bool has_controlled_faction = false;
    uint16_t controlled_faction = 0;
    bool has_controlled_character_name = false;
    std::string controlled_character_name;
    bool has_controlled_display_name = false;
    std::string controlled_display_name;
    bool has_in_safe_zone = false;
    bool in_safe_zone = false;
    bool has_in_town = false;
    bool in_town = false;
    bool has_in_battle = false;
    bool in_battle = false;
    bool has_weapon_out = false;
    bool weapon_out = false;
    bool has_in_cc_state = false;
    bool in_cc_state = false;
    bool has_weight_level = false;
    int32_t weight_level = 0;
    bool has_wanted_level = false;
    int32_t wanted_level = 0;
    bool has_weather_mask = false;
    uint32_t weather_mask = 0;
    bool has_active_slot = false;
    uint32_t active_slot_key = 0;
    uint32_t active_slot_occurrence = 0;
    uint8_t has_weather_ctrl = 0;
    uint32_t weather_override_count = 0;
    float weather_precipitation = 0.0f;
    float weather_humidity = 0.0f;
    float weather_cloudiness = 0.0f;
    float weather_wind_direction = 0.0f;
    float weather_wind_speed = 0.0f;
    std::vector<SnapshotActor> actors;
};

struct StatSnapshot {
    uint32_t stat_id = 0;
    int64_t current = 0;
    int64_t stored = 0;
    int64_t base_max = 0;
    int64_t override_max = 0;
    int64_t max = 0;
    uint16_t remainder = 0;
};

struct MapMarkerSnapshot {
    bool valid = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint64_t sequence = 0;
    uint64_t age_ms = 0;
};

struct CameraPoseSnapshot {
    bool valid = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float fwd_x = 0.0f, fwd_y = 0.0f, fwd_z = 1.0f;
    float right_x = 1.0f, right_y = 0.0f, right_z = 0.0f;
    float up_x = 0.0f, up_y = 1.0f, up_z = 0.0f;
    float fov = 0.0f;
    float roll_deg = 0.0f;
    bool has_proj = false;
    float proj_x = 0.0f;
    float proj_y = 0.0f;
};
struct VfxAvailability {
    bool available = false;
    bool can_spawn = false;
    bool can_transform = false;
    bool can_stop = false;
    bool can_catalog = false;
    bool can_sockets = false;
    std::string reason;
    bool can_playback = false;
    bool can_restart = false;
    bool can_looping = false;
    bool can_tether = false;
    bool can_set_target = false;
    bool can_gpu_sync = false;
    bool can_params = false;
    std::string last_error;
    uint32_t failed_spawns = 0;
};
struct VfxCatalogEntry {
    uint32_t row = 0;
    std::string path;
    std::string kind;
};
struct VfxSpawnParams {
    std::string path;
    bool has_pos = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool has_rot = false;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float scale_x = 1.0f, scale_y = 1.0f, scale_z = 1.0f;
    std::uintptr_t attach_actor = 0;
    std::string bone;
    float offset_x = 0.0f, offset_y = 0.0f, offset_z = 0.0f;
    float duration = 0.0f;
    std::uintptr_t target_actor = 0;
    std::string target_bone;
    bool has_speed = false;
    float speed = 1.0f;
    bool has_looping = false;
    bool looping = false;
    bool paused = false;
    bool has_color = false;
    float color_r = 1.0f, color_g = 1.0f, color_b = 1.0f;
    bool has_emissive = false;
    float emissive_r = 1.0f, emissive_g = 1.0f, emissive_b = 1.0f;
    bool has_opacity = false;
    float opacity = 1.0f;
    bool has_spawn_count = false;
    uint32_t spawn_count = 0;
    bool has_particle_scale = false;
    float particle_scale = 1.0f;
    bool has_lifetime = false;
    float lifetime = 1.0f;
};
struct VfxTransformParams {
    bool has_pos = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    bool has_rot = false;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    bool has_scale = false;
    float scale_x = 1.0f, scale_y = 1.0f, scale_z = 1.0f;
};
struct VfxSocketTransform {
    bool valid = false;
    bool matched = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float sx = 1.0f, sy = 1.0f, sz = 1.0f;
};
struct VfxActiveInfo {
    uint64_t id = 0;
    std::string path;
    bool alive = false;
    bool pending = false;
    std::uintptr_t attach_actor = 0;
    std::string bone;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float scale = 1.0f;
    bool prepared = false;
    bool attached = false;
    bool cpu_active = false;
    bool gpu_active = false;
    float age = 0.0f;
    float duration = 0.0f;
    float rate = 1.0f;
    bool looping = false;
    bool paused = false;
    uint32_t emitter_count = 0;
    uint32_t gpu_emitter_count = 0;
    std::uintptr_t target_actor = 0;
    std::string target_bone;
    bool world_valid = false;
    float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
    float local_x = 0.0f, local_y = 0.0f, local_z = 0.0f;
    bool parent_valid = false;
    float parent_x = 0.0f, parent_y = 0.0f, parent_z = 0.0f;
    float parent_qx = 0.0f, parent_qy = 0.0f, parent_qz = 0.0f, parent_qw = 1.0f;
    float parent_sx = 1.0f, parent_sy = 1.0f, parent_sz = 1.0f;
};

struct CameraDofConfig {
    bool override_active = false;
    bool enabled = false;
    float focus_distance = 5.0f;
    float focal_length = 35.0f;
    float aperture = 2.8f;
    float bokeh_size = 4.0f;
    bool live_valid = false;
    bool live_enabled = false;
    float live_focus_distance = 0.0f;
    float live_focal_length = 0.0f;
    float live_aperture = 0.0f;
    float live_bokeh_size = 0.0f;
};

enum class Wave21EventKind : uint32_t {
    FishingResult = 1,
    LootPickup = 2,
    SkillLearned = 3,
    SkillReset = 4,
    PetSummoned = 5,
    QuestDialogue = 6,
    JournalUnlocked = 7,
    MinigameRecord = 8,
    BossRushEvent = 9,
    CombatDamage = 10,
    AttackHit = 11,
    Kill = 12,
    JustAction = 13,
    GroggyChanged = 14,
    BuffApplied = 15,
    BuffRemoved = 16,
};

struct Wave21EventRecord {
    Wave21EventKind kind = Wave21EventKind::FishingResult;
    uint32_t u32_a = 0;
    uint32_t u32_b = 0;
    uint32_t u32_c = 0;
    int32_t i32_a = 0;
    int32_t i32_b = 0;
    uint64_t u64_a = 0;
    float f32_a = 0.0f;
    uint8_t b0 = 0;
    uint8_t b1 = 0;
    char text0[64]{};
    char text1[64]{};
};

struct ObservedPetEntry {
    uint64_t mercenary_no = 0;
    uint32_t actor_key = 0;
    std::string last_action;
};

struct RaycastHit {
    bool hit = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float distance = 0.0f;
};

struct RaycastSegmentResult {
    bool hit = false;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float nx = 0.0f, ny = 0.0f, nz = 0.0f;
    float distance = 0.0f;
    float fraction = 1.0f;
    uint32_t actor_key = 0;
};

struct AppearancePartEntry {
    uint32_t key = 0;
    std::string name;
    int8_t override_mode = -1; // -1 = native, 0 = hide, 1 = show
    float last_native = -1.0f;
};

struct CustomizationRecord {
    bool valid = false;
    std::vector<std::pair<uint32_t, uint8_t>> mesh_parts;
    std::vector<std::pair<uint32_t, uint8_t>> decorations;
};

struct PlayerStateSnapshot {
    bool has_in_safe_zone = false;
    bool in_safe_zone = false;
    bool has_in_town = false;
    bool in_town = false;
    bool has_in_battle = false;
    bool in_battle = false;
    bool has_weapon_out = false;
    bool weapon_out = false;
    bool has_in_cc_state = false;
    bool in_cc_state = false;
    bool has_weight_level = false;
    int32_t weight_level = 0;
    bool has_wanted_level = false;
    int32_t wanted_level = 0;
};

struct InputBlockFlags {
    bool valid = false;
    uint8_t move_blocked = 0;
    uint8_t mode = 0;
    uint8_t expected_mode = 8;
    bool capture_keyboard = false;
    bool capture_mouse = false;
    bool capture_camera = false;
};

struct ActiveBuffEntry {
    uint16_t buff_row = 0xFFFFu;
    uint16_t skill_row = 0xFFFFu;
    uint32_t sub_index = 0;
    int32_t level = 0;
    bool is_skill = false;
    std::string name;
    uint32_t uid = 0;
};

struct StatBonusEntry {
    uint32_t stat_id = 0;
    int64_t delta = 0;
    std::string name;
};

struct AudioAvailability {
    bool available = false;
    bool initialized = false;
    bool has_post = false;
    bool has_stop = false;
    bool has_rtpc = false;
    bool has_state = false;
    bool has_switch = false;
    uint32_t observed_count = 0;
    bool has_catalog = false;
    uint32_t catalog_count = 0;
    uint32_t observed_event_count = 0;
};

struct UiStateSnapshot {
    bool available = false;
    bool world_map_open = false;
    bool main_menu_open = false;
    bool menu_open = false;
    float menu_time_scale = 1.0f;
    uint32_t active_control_count = 0;
};

struct AudioCatalogEntry {
    uint32_t event_id = 0;
    std::string name;
};

struct AudioObservedEvent {
    uint32_t event_id = 0;
    std::string name;
    uint64_t obj_id = 0;
    uint32_t count = 0;
};

struct QuestStatusEntry {
    uint32_t key = 0;
    bool has_row = false;
    uint32_t row = 0;
    uint8_t state = 0;
    bool started = false;
    bool completed = false;
    uint64_t completion_seconds = 0;
    std::string name;
    std::string display_name;
};

struct SubLevelEntry {
    uint32_t key = 0;
    int32_t level = 0;
    bool has_bounds = false;
    int32_t min_level = 0;
    int32_t max_level = 0;
};

struct EquippedDyeRecord {
    uint32_t color_id = 0;
    uint16_t sub_index = 0;
    uint8_t channel = 0;
    uint8_t params[6]{};
};

struct EquippedItemDyes {
    uint16_t slot_tag = 0;
    uint16_t item_row = 0xFFFFu;
    std::vector<EquippedDyeRecord> dyes;
};

struct VisualEquipItemRecord {
    uint16_t item_row = 0xFFFFu;
    uint16_t sub_slot = 0;
};

struct VisualEquipSlotEntry {
    uint16_t slot_tag = 0;
    std::vector<VisualEquipItemRecord> items;
};

struct WeatherAtmosphereOpts {
    float fog = -1.0f;
    float cloud_density = -1.0f;
    float cloud_alpha = -1.0f;
    float cloud_speed = -1.0f;
    float cloud_thickness = -1.0f;
    float sun_brightness = -1.0f;
    float wetness = -1.0f;
    float dust = -1.0f;
};

// Host adapters; opaque patch lifetimes stay in Script, never in Lua.
struct Requirements {
    void* user = nullptr;
    std::string (*require_ids)(void*, const std::vector<std::string>&) = nullptr;
    Address (*address)(void*, std::string_view) = nullptr;
    // The host holds the checked regular file open throughout this call. The
    // adapter must use these bytes, not reopen an unchecked path or directory.
    PackResults (*load_pack)(void*, std::string_view, const std::filesystem::path&) = nullptr;
    Value (*value)(void*, std::string_view) = nullptr;  // Lua API 2: cdal.value and the game helpers
    // Internal adapter only: exact executable/database match, or 0. Not a BSX ABI field.
    uint32_t (*exact_build)(void*) = nullptr;
    // A successful handle restores the bytes when its last owner releases it.
    std::shared_ptr<void> (*patch)(void*, std::string_view name, std::string_view bytes,
                                 std::string_view owner, std::string& error) = nullptr;
    // Native-tier hook rules: one CDAL mid hook at a named ID, owner = script
    // name. The handle unhooks when released; the rule block stays alive for
    // in-flight calls. A `returns` rule needs a function-kind ID: the adapter
    // sets its return_target.
    std::shared_ptr<void> (*rule)(void*, std::string_view name, const std::shared_ptr<rules::Rule>&,
                                std::string_view owner, std::string& error) = nullptr;
    // Native-tier `cdal.clock_rate`: the game's clock reads run `factor` times as
    // fast (0.1 to 10); hooks are installed on the first change and kept.
    bool (*clock_rate)(void*, double factor, std::string& error) = nullptr;
    // Installs the process-lifetime typed sender observer, once and lazily.
    bool (*observe_requests)(void*, std::string& error) = nullptr;
    // Fixed compiled policy adapters only; never accepts a script address/callback.
    bool (*install_policy)(void*, PolicyId, const std::shared_ptr<Policies>&, std::string& error) = nullptr;
    // Opt-in host-owned snapshot provider ([Lua] SnapshotProvider=1).
    bool (*install_snapshot)(void*, std::string& error) = nullptr;
    bool (*snapshot_world)(void*, uint32_t max_actors, WorldSnapshot& out, std::string& error) = nullptr;
    bool (*snapshot_stat)(void*, std::uintptr_t actor, uint32_t stat_id, StatSnapshot& out, std::string& error) = nullptr;
    bool (*read_map_marker)(void*, MapMarkerSnapshot& out, std::string& error) = nullptr;
    void (*reset_map_marker)(void*) = nullptr;
    bool (*read_target)(void*, TargetSnapshot& out, std::string& error) = nullptr;
    bool (*character_display_name_offset)(void*, std::uintptr_t& out) = nullptr;
    // Opt-in host-owned server-thread command queue ([Lua] ServerCommands=1).
    bool (*install_server_queue)(void*, std::string& error) = nullptr;
    bool (*queue_stat_add)(void*, uint32_t stat_id, int64_t delta, std::string& error) = nullptr;
    bool (*queue_actor_stat_add)(void*, uint32_t actor_key, uint32_t stat_id, int64_t delta, std::string& error) = nullptr;
    bool (*queue_equip)(void*, uint16_t bucket, uint16_t index, uint16_t slot_tag, std::string& error) = nullptr;
    bool (*queue_unequip)(void*, uint16_t slot_tag, std::string& error) = nullptr;
    bool (*queue_inventory_add)(void*, uint16_t row, int64_t count, std::string& error) = nullptr;
    bool (*queue_inventory_remove)(void*, uint16_t bucket, int16_t slot, int64_t count, std::string& error) = nullptr;
    bool (*queue_set_time)(void*, uint8_t hour, uint8_t minute, uint8_t second, bool same_day, std::string& error) = nullptr;
    bool (*queue_set_weather)(void*, float precip, float humidity, float cloud,
                              float wind_dir, float wind_speed, float rain, float snow,
                              std::string& error) = nullptr;
    bool (*queue_reset_weather)(void*, std::string& error) = nullptr;
    bool (*queue_teleport)(void*, float x, float y, float z, bool has_yaw, float yaw_deg,
                           bool snap_ground, std::string& error) = nullptr;
    bool (*set_time_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_time_scale)(void*) = nullptr;
    bool (*set_interact_hold)(void*, bool active, float seconds, std::string& error) = nullptr;
    bool (*get_interact_hold)(void*, float& seconds) = nullptr;
    bool (*set_durability_wear)(void*, float scale, std::string& error) = nullptr;
    float (*get_durability_wear)(void*) = nullptr;
    bool (*set_gather_multiplier)(void*, int32_t mult, std::string& error) = nullptr;
    int32_t (*get_gather_multiplier)(void*) = nullptr;
    bool (*set_damage_dealt)(void*, float scale, std::string& error) = nullptr;
    float (*get_damage_dealt)(void*) = nullptr;
    bool (*set_damage_taken)(void*, float scale, std::string& error) = nullptr;
    float (*get_damage_taken)(void*) = nullptr;
    bool (*set_skill_xp_multiplier)(void*, float mult, std::string& error) = nullptr;
    float (*get_skill_xp_multiplier)(void*) = nullptr;
    bool (*set_ammo_saving)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_ammo_saving)(void*) = nullptr;
    bool (*set_infinite_items)(void*, int32_t mode, std::string& error) = nullptr;
    int32_t (*get_infinite_items)(void*) = nullptr;
    bool (*set_stamina_cost_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_stamina_cost_scale)(void*) = nullptr;
    bool (*set_mp_cost_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_mp_cost_scale)(void*) = nullptr;
    bool (*set_flight_freedom)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_flight_freedom)(void*) = nullptr;
    bool (*set_no_timewrap_cooldown)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_no_timewrap_cooldown)(void*) = nullptr;
    bool (*set_parry_window_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_parry_window_scale)(void*) = nullptr;
    bool (*set_menu_time_scale)(void*, bool active, float scale, std::string& error) = nullptr;
    bool (*get_menu_time_scale)(void*, float& scale) = nullptr;
    bool (*set_camera_fov)(void*, bool active, float deg, std::string& error) = nullptr;
    bool (*get_camera_fov)(void*, float& deg) = nullptr;
    bool (*set_free_fly)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_free_fly)(void*) = nullptr;
    bool (*set_fly_speed)(void*, float speed, std::string& error) = nullptr;
    float (*get_fly_speed)(void*) = nullptr;
    bool (*set_move_speed)(void*, float scale, std::string& error) = nullptr;
    float (*get_move_speed)(void*) = nullptr;
    bool (*set_jump_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_jump_scale)(void*) = nullptr;
    bool (*set_game_speed)(void*, bool active, float scale, std::string& error) = nullptr;
    bool (*get_game_speed)(void*, float& scale) = nullptr;
    bool (*set_stealth)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_stealth)(void*) = nullptr;
    bool (*set_no_wanted)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_no_wanted)(void*) = nullptr;
    bool (*set_shop_price_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_shop_price_scale)(void*) = nullptr;
    bool (*get_camera_pose)(void*, CameraPoseSnapshot& out, std::string& error) = nullptr;
    bool (*set_camera_roll)(void*, float deg, std::string& error) = nullptr;
    float (*get_camera_roll)(void*) = nullptr;
    bool (*set_free_cam)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_free_cam)(void*) = nullptr;
    bool (*set_free_cam_speed)(void*, float speed, std::string& error) = nullptr;
    float (*get_free_cam_speed)(void*) = nullptr;
    bool (*set_free_cam_pos)(void*, float x, float y, float z, std::string& error) = nullptr;
    bool (*set_camera_dof)(void*, bool override_active, bool enabled, float focus_distance,
                           float focal_length, float aperture, float bokeh_size, std::string& error) = nullptr;
    bool (*get_camera_dof)(void*, CameraDofConfig& out) = nullptr;
    bool (*query_ground_height)(void*, float x, float z, float& out_y, std::string& error) = nullptr;
    bool (*query_raycast)(void*, float max_dist, RaycastHit& out, std::string& error) = nullptr;
    bool (*get_map_zoom)(void*, float& out_zoom, std::string& error) = nullptr;
    bool (*set_map_zoom_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_map_zoom_scale)(void*) = nullptr;
    bool (*set_craft_cost_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_craft_cost_scale)(void*) = nullptr;
    bool (*get_appearance_parts)(void*, std::vector<AppearancePartEntry>& out, std::string& error) = nullptr;
    bool (*set_part_visibility)(void*, uint32_t key, int8_t mode, std::string& error) = nullptr;
    bool (*clear_part_overrides)(void*, std::string& error) = nullptr;
    bool (*get_customization_state)(void*, CustomizationRecord& out, std::string& error) = nullptr;
    bool (*queue_open_ui_panel)(void*, std::string_view panel_name, std::string& error) = nullptr;
    bool (*get_observed_ui_panels)(void*, std::vector<std::string>& out) = nullptr;
    bool (*read_item_tweak)(void*, uint16_t row, int64_t& max_stack, uint16_t& max_durability, std::string& error) = nullptr;
    bool (*write_item_tweak)(void*, uint16_t row, bool set_stack, int64_t max_stack,
                             bool set_durability, uint16_t max_durability, std::string& error) = nullptr;
    bool (*read_item_cooldown)(void*, uint16_t row, int64_t out_triplet[3], int64_t& out_active_ms, std::string& error) = nullptr;
    bool (*write_item_cooldown)(void*, uint16_t row, const int64_t triplet[3], std::string& error) = nullptr;
    bool (*read_player_state)(void*, PlayerStateSnapshot& out, std::string& error) = nullptr;
    bool (*read_input_block_flags)(void*, InputBlockFlags& out, std::string& error) = nullptr;
    bool (*set_input_capture)(void*, bool keyboard, bool mouse, bool camera, std::string& error) = nullptr;
    bool (*read_item_dyeable)(void*, uint16_t row, bool& out_dyeable, std::string& error) = nullptr;
    bool (*search_items)(void*, std::string_view query, std::size_t limit,
                         std::vector<ItemSearchHit>& out, std::string& error) = nullptr;
    bool (*search_table)(void*, DataTableKind kind, std::string_view query, std::size_t limit,
                         uint32_t cursor, std::vector<TableRowHit>& out, uint32_t& next_cursor,
                         std::string& error) = nullptr;
    bool (*read_table_row)(void*, DataTableKind kind, uint32_t row, TableRowHit& out, std::string& error) = nullptr;
    bool (*read_store_tweak)(void*, uint16_t row, StoreTweakFields& out, std::string& error) = nullptr;
    bool (*write_store_tweak)(void*, uint16_t row, const StoreTweakFields& in, std::string& error) = nullptr;
    bool (*read_buff_tweak)(void*, uint16_t row, BuffTweakFields& out, std::string& error) = nullptr;
    bool (*write_buff_tweak)(void*, uint16_t row, const BuffTweakFields& in, std::string& error) = nullptr;
    bool (*read_craft_tool_tweak)(void*, uint16_t row, CraftToolTweakFields& out, std::string& error) = nullptr;
    bool (*write_craft_tool_tweak)(void*, uint16_t row, const CraftToolTweakFields& in, std::string& error) = nullptr;
    bool (*read_active_buffs)(void*, uint32_t actor_key, std::vector<ActiveBuffEntry>& out, std::string& error) = nullptr;
    bool (*read_quest_status)(void*, uint32_t id_or_key, QuestStatusEntry& out, std::string& error) = nullptr;
    bool (*read_active_quests)(void*, std::vector<QuestStatusEntry>& out, std::string& error) = nullptr;
    bool (*read_faction_agreement)(void*, uint16_t faction_a, uint16_t faction_b, uint8_t& out_agreement, std::string& error) = nullptr;
    bool (*read_sublevels)(void*, std::vector<SubLevelEntry>& out, std::string& error) = nullptr;
    bool (*read_equipped_dyes)(void*, std::vector<EquippedItemDyes>& out, std::string& error) = nullptr;
    bool (*read_visual_equip_items)(void*, std::vector<VisualEquipSlotEntry>& out, std::string& error) = nullptr;
    bool (*set_item_cooldown_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_item_cooldown_scale)(void*) = nullptr;
    bool (*set_loot_drop_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_loot_drop_scale)(void*) = nullptr;
    void (*set_crash_context)(const char* context) noexcept = nullptr;
    std::string (*server_diagnostics)(void*) = nullptr;
    void (*reset_server_queue)(void*) = nullptr;
    void (*reset_world_observers)(void*) = nullptr;
    // Lua API 7 callbacks (append-only)
    bool (*set_catch_quantity_scale)(void*, int32_t mult, std::string& error) = nullptr;
    int32_t (*get_catch_quantity_scale)(void*) = nullptr;
    bool (*set_fish_catch_multiplier)(void*, int32_t mult, std::string& error) = nullptr;
    int32_t (*get_fish_catch_multiplier)(void*) = nullptr;
    bool (*set_bug_catch_multiplier)(void*, int32_t mult, std::string& error) = nullptr;
    int32_t (*get_bug_catch_multiplier)(void*) = nullptr;
    bool (*set_trap_chance_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_trap_chance_scale)(void*) = nullptr;
    bool (*set_parry_range_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_parry_range_scale)(void*) = nullptr;
    bool (*set_wind_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_wind_scale)(void*) = nullptr;
    bool (*set_conquest_gauge_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_conquest_gauge_scale)(void*) = nullptr;
    bool (*set_boss_rush_limit_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_boss_rush_limit_scale)(void*) = nullptr;
    bool (*set_pet_loose_loot_blocked)(void*, bool blocked, std::string& error) = nullptr;
    bool (*get_pet_loose_loot_blocked)(void*) = nullptr;
    bool (*set_pet_body_loot_blocked)(void*, bool blocked, std::string& error) = nullptr;
    bool (*get_pet_body_loot_blocked)(void*) = nullptr;
    bool (*set_dragon_anywhere)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_dragon_anywhere)(void*) = nullptr;
    bool (*set_mount_display_stamina_lock)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_mount_display_stamina_lock)(void*) = nullptr;
    bool (*read_sublevel_max_level)(void*, uint16_t ordinal, int32_t& out_cap, std::string& error) = nullptr;
    bool (*write_sublevel_max_level)(void*, uint16_t ordinal, int32_t cap, std::string& error) = nullptr;
    bool (*set_ignore_wanted_surcharge)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_ignore_wanted_surcharge)(void*) = nullptr;
    bool (*set_minigame_ban_bypass)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_minigame_ban_bypass)(void*) = nullptr;
    bool (*read_minigame_ban_days)(void*, uint32_t& out_days, std::string& error) = nullptr;
    bool (*write_minigame_ban_days)(void*, uint32_t days, std::string& error) = nullptr;
    bool (*set_trails_enabled)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_trails_enabled)(void*) = nullptr;
    bool (*check_actor_has_aggro)(void*, uint32_t actor_key, uint32_t target_key, bool& out_has_aggro, std::string& error) = nullptr;
    bool (*queue_close_ui_panel)(void*, std::string_view panel_name, std::string& error) = nullptr;
    bool (*read_character_scale)(void*, uint16_t row, float& out_scale, std::string& error) = nullptr;
    bool (*write_character_scale)(void*, uint16_t row, float scale, std::string& error) = nullptr;
    bool (*read_dye_palettes)(void*, std::size_t limit, std::vector<DyeColorGroupEntry>& groups,
                              std::vector<DyeTexturePaletteEntry>& palettes, std::string& error) = nullptr;
    bool (*read_recipe_tweak)(void*, uint16_t row, RecipeTweakFields& out, std::string& error) = nullptr;
    bool (*write_recipe_tweak)(void*, uint16_t row, const RecipeTweakFields& in,
                               const std::vector<int64_t>* orig_counts, std::string& error) = nullptr;
    // Lua API 7 Wave 21 passive events and audited actions (append-only)
    bool (*enable_wave21_event)(void*, Wave21EventKind kind, std::string& error) = nullptr;
    void (*drain_wave21_events)(void*, Wave21EventRecord* out, std::size_t cap, std::size_t& out_count) = nullptr;
    bool (*get_observed_pets)(void*, std::vector<ObservedPetEntry>& out, std::string& error) = nullptr;
    bool (*pet_summon)(void*, uint64_t mercenary_no, std::string& error) = nullptr;
    bool (*pet_dismiss)(void*, uint64_t mercenary_no, std::string& error) = nullptr;
    bool (*appearance_set_decoration)(void*, uint32_t index, uint8_t value, uint8_t flag, std::string& error) = nullptr;
    bool (*appearance_rebuild)(void*, std::string& error) = nullptr;
    bool (*skill_learn)(void*, uint32_t skill_key, int32_t level, uint8_t reason, std::string& error) = nullptr;
    bool (*skill_reset)(void*, uint8_t category, std::string& error) = nullptr;
    bool (*interaction_auto_pickup)(void*, std::string& error) = nullptr;
    VfxAvailability (*vfx_availability)(void*) = nullptr;
    bool (*vfx_catalog)(void*, std::string_view filter, uint32_t limit, std::vector<VfxCatalogEntry>& out,
                        uint32_t& total, std::string& error) = nullptr;
    bool (*vfx_spawn)(void*, const VfxSpawnParams& params, uint64_t& out_id, std::string& error) = nullptr;
    bool (*vfx_set_transform)(void*, uint64_t id, const VfxTransformParams& xf, std::string& error) = nullptr;
    bool (*vfx_stop)(void*, uint64_t id, float fade_sec, std::string& error) = nullptr;
    bool (*vfx_is_alive)(void*, uint64_t id) = nullptr;
    bool (*vfx_list_active)(void*, const std::vector<uint64_t>& ids, std::vector<VfxActiveInfo>& out) = nullptr;
    void (*vfx_tick)(void*, float dt_sec) = nullptr;
    void (*vfx_stop_handles)(void*, const std::vector<uint64_t>& ids, float fade_sec) = nullptr;
    bool (*vfx_sockets)(void*, std::uintptr_t actor, std::vector<std::string>& out, std::string& error) = nullptr;
    bool (*vfx_set_playback)(void*, uint64_t id, bool has_speed, float speed,
                             bool has_paused, bool paused, std::string& error) = nullptr;
    bool (*vfx_restart)(void*, uint64_t id, std::string& error) = nullptr;
    bool (*vfx_set_looping)(void*, uint64_t id, bool looping, std::string& error) = nullptr;
    bool (*vfx_set_target)(void*, uint64_t id, std::uintptr_t target_actor,
                           std::string_view target_bone, std::string& error) = nullptr;
    void (*vfx_take_errors)(void*, std::vector<std::string>& out) = nullptr;
    bool (*query_raycast_segment)(void*, float x1, float y1, float z1, float x2, float y2, float z2,
                                  uint32_t layer_mask, RaycastSegmentResult& out, std::string& error) = nullptr;
    // Lua API 8 combat, buff, audio, world, render, and stat-lookup callbacks (append-only)
    bool (*find_stat_by_name)(void*, std::string_view name, uint32_t& out_id, std::string& out_name, std::string& error) = nullptr;
    bool (*set_attack_speed_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_attack_speed_scale)(void*) = nullptr;
    bool (*set_move_speed_stat_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_move_speed_stat_scale)(void*) = nullptr;
    bool (*set_action_speed_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_action_speed_scale)(void*) = nullptr;
    bool (*trigger_hitstop)(void*, uint32_t duration_ms, float time_scale, std::string& error) = nullptr;
    bool (*set_knockback_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_knockback_scale)(void*) = nullptr;
    bool (*set_life_steal)(void*, float ratio, std::string& error) = nullptr;
    float (*get_life_steal)(void*) = nullptr;
    bool (*set_groggy_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_groggy_scale)(void*) = nullptr;
    bool (*set_stat_bonus)(void*, uint32_t stat_id, int64_t delta, std::string& error) = nullptr;
    bool (*clear_stat_bonuses)(void*, std::string& error) = nullptr;
    bool (*get_stat_bonuses)(void*, std::vector<StatBonusEntry>& out) = nullptr;
    bool (*queue_apply_buff)(void*, uint32_t actor_key, uint16_t buff_row, uint32_t duration_ms,
                             uint16_t skill_row, uint32_t skill_level, uint32_t buff_index, std::string& error) = nullptr;
    bool (*queue_remove_buff)(void*, uint32_t actor_key, uint32_t uid, std::string& error) = nullptr;
    bool (*queue_clear_buffs)(void*, uint32_t actor_key, uint32_t& out_count, std::string& error) = nullptr;
    bool (*actor_is_groggy)(void*, uint32_t actor_key, bool& out_groggy, std::string& error) = nullptr;
    bool (*queue_add_groggy)(void*, uint32_t actor_key, int32_t amount, uint16_t selector, std::string& error) = nullptr;
    bool (*queue_apply_impulse)(void*, uint32_t actor_key, float dx, float dy, float dz, float scalar, uint32_t type, std::string& error) = nullptr;
    bool (*set_hp_regen_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_hp_regen_scale)(void*) = nullptr;
    bool (*set_stamina_regen_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_stamina_regen_scale)(void*) = nullptr;
    bool (*set_mp_regen_scale)(void*, float scale, std::string& error) = nullptr;
    float (*get_mp_regen_scale)(void*) = nullptr;
    bool (*set_no_fall_damage)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_no_fall_damage)(void*) = nullptr;
    bool (*set_day_speed)(void*, float scale, std::string& error) = nullptr;
    float (*get_day_speed)(void*) = nullptr;
    bool (*set_fast_travel_anywhere)(void*, bool enabled, std::string& error) = nullptr;
    bool (*get_fast_travel_anywhere)(void*) = nullptr;
    bool (*set_resolution_scale)(void*, bool active, float scale, std::string& error) = nullptr;
    bool (*get_resolution_scale)(void*, float& scale) = nullptr;
    bool (*audio_availability)(void*, AudioAvailability& out) = nullptr;
    bool (*audio_event_id)(void*, std::string_view name, uint32_t& out_id, std::string& error) = nullptr;
    bool (*audio_observed_objects)(void*, std::vector<uint64_t>& out) = nullptr;
    bool (*audio_post)(void*, std::string_view name, uint32_t id, bool by_name, uint64_t obj_id, uint32_t& out_playing_id, std::string& error) = nullptr;
    bool (*audio_stop)(void*, bool has_playing_id, uint32_t playing_id, std::string& error) = nullptr;
    bool (*audio_set_rtpc)(void*, std::string_view name, uint32_t id, bool by_name, float value, uint64_t obj_id, std::string& error) = nullptr;
    bool (*audio_set_state)(void*, std::string_view group, std::string_view state, std::string& error) = nullptr;
    bool (*audio_set_switch)(void*, std::string_view group, std::string_view state, uint64_t obj_id, std::string& error) = nullptr;
    // Lua API 8 UI state & Wwise catalog / observed events (append-only)
    bool (*read_ui_state)(void*, UiStateSnapshot& out, std::string& error) = nullptr;
    bool (*audio_catalog)(void*, std::string_view filter, uint32_t limit,
                          std::vector<AudioCatalogEntry>& out, uint32_t& total, std::string& error) = nullptr;
    bool (*audio_observed_events)(void*, std::vector<AudioObservedEvent>& out) = nullptr;
    bool (*vfx_socket_transform)(void*, std::uintptr_t actor, std::string_view socket_name,
                                 VfxSocketTransform& out, std::string& error) = nullptr;
    bool (*queue_set_weather_ex)(void*, float precip, float humidity, float cloud,
                                 float wind_dir, float wind_speed, float rain, float snow,
                                 const WeatherAtmosphereOpts& ex, std::string& error) = nullptr;
    void (*report_feature)(void*, const char* owner, const char* feature, bool on,
                           const char* reason, const std::vector<std::string>* id_names) noexcept = nullptr;
};

Limits configured_limits(const bsx_interface&);

struct Status {
    std::string folder, name, state;
    std::size_t peak_memory = 0;
    double last_callback_ms = 0;
    uint64_t error_count = 0;
    std::string last_error;
};

class Host {
public:
    Host(const bsx_interface&, std::filesystem::path scripts, Requirements = {}, Limits = {});
    // Disconnects subscriptions and invalidates borrowed deferred work. Destroy
    // outside callbacks; the DLL shell retains the host for process lifetime.
    ~Host();
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;
    bool start();                         // subscribe only; does not run Lua
    std::vector<Status> status() const;    // call on the FRAME thread, outside dispatch
    std::string summary() const;          // copied, thread-safe service status
    bsx_lua_console_service_v1* console_service(); // owned by this Host
    bsx_script_status_service_v1* script_status_service();
    bsx_lua_ui_service_v1* ui_service();
    bsx_lua_ui_service_v2* ui_v2_service();
    bsx_lua_ui_service_v3* ui_v3_service();
    bsx_lua_ui_service_v4* ui_v4_service();
    bsx_lua_ui_service_v5* ui_v5_service();
    bsx_lua_toast_service_v1* toast_service();
    bsx_lua_settings_service_v1* settings_service();
    bsx_world_service_v1* world_service();
    bsx_lua_draw_service_v1* draw_service();
    bsx_lua_draw_service_v2* draw_v2_service();
    bsx_lua_draw_service_v3* draw_v3_service();
    bsx_lua_draw_service_v4* draw_v4_service();
    bsx_lua_textures_service_v1* textures_service();
    bsx_lua_approval_service_v1* approval_service();
    bsx_lua_approval_service_v2* approval_v2_service();
    bsx_lua_conflicts_service_v1* conflicts_service();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    friend struct HostTestAccess;
};
} // namespace bsx::lua
