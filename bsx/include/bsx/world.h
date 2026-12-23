/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_WORLD_H
#define BSX_WORLD_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_WORLD_SERVICE_V1 "BSX.World/1"
#define BSX_WORLD_VERSION 2u /* 2 adds raycast and read_ui_state */

/* Whether this service is there and long enough to hold a function. Works with every BSX. */
#define BSX_WORLD_HAS(service, member) \
    ((service) != NULL && \
     (service)->struct_size >= offsetof(bsx_world_service_v1, member) + sizeof((service)->member) && \
     (service)->member != NULL)

enum bsx_world_actor_kind {
    BSX_WORLD_ACTOR_OTHER = 0,
    BSX_WORLD_ACTOR_NORMAL = 1,
    BSX_WORLD_ACTOR_CHILD = 2
};

typedef struct bsx_world_player_state_v1 {
    uint32_t struct_size;
    uint8_t world_ready;
    uint8_t in_movie;
    uint8_t has_battle;
    uint8_t in_battle;
    uint8_t has_controlled_dead;
    uint8_t controlled_dead;
    uint8_t has_cutscene;
    uint8_t in_cutscene;
    uint8_t has_in_safe_zone;
    uint8_t in_safe_zone;
    uint8_t has_in_town;
    uint8_t in_town;
    uint8_t has_character_row;
    uint8_t has_faction;
    uint8_t has_weather_mask;
    uint8_t has_active_slot;
    uint8_t has_position;
    uint8_t has_yaw;
    uint8_t reserved[2];
    uint32_t controlled_key;
    uint32_t character_row;
    int32_t faction;
    uint32_t weather_mask;
    uint32_t active_slot_key;
    uint32_t actor_total_count;
    uint64_t active_slot_occurrence;
    uint64_t sequence;
    uint64_t controlled_actor;
    double position[3];
    double yaw_deg;
} bsx_world_player_state_v1;

typedef struct bsx_world_actor_v1 {
    uint32_t struct_size;
    uint32_t key;
    uint64_t actor;
    uint8_t controlled;
    uint8_t kind; /* enum bsx_world_actor_kind */
    uint8_t has_dead;
    uint8_t dead;
    uint8_t has_position;
    uint8_t has_yaw;
    uint8_t has_character_row;
    uint8_t has_faction;
    uint32_t character_row;
    int32_t faction;
    double position[3];
    double yaw_deg;
} bsx_world_actor_v1;

typedef struct bsx_world_weather_v1 {
    uint32_t struct_size;
    uint8_t has_weather_ctrl;
    uint8_t has_weather_mask;
    uint8_t reserved[2];
    uint32_t override_count;
    uint32_t weather_mask;
    float precipitation;
    float humidity;
    float cloudiness;
    float wind_direction;
    float wind_speed;
} bsx_world_weather_v1;

typedef struct bsx_world_stat_v1 {
    uint32_t struct_size;
    uint32_t stat_id;
    int64_t current;
    int64_t stored;
    int64_t base_max;
    int64_t override_max;
    int64_t max;
    int64_t remainder;
} bsx_world_stat_v1;

/* The game's physics layer for a ray. 0 picks BSX's default, the game's Query_Terrain, which hits the ground, rocks,
 * houses and smaller objects and skips characters. BSX takes its number from CDAL. Others are the game's own layer
 * numbers, below 0x200. A game update can move those numbers: the same number then hits something else, without an
 * error. */
#define BSX_WORLD_RAY_LAYER_DEFAULT 0u
#define BSX_WORLD_RAY_MAX_LENGTH 1000.0f

typedef struct bsx_world_ray_hit_v1 {
    uint32_t struct_size;
    uint8_t hit;          /* 0: nothing between start and end, and the rest is 0 */
    uint8_t reserved[3];
    float position[3];
    float normal[3];      /* the surface's direction at that point */
    float distance;       /* from start, in metres */
    float fraction;       /* distance as a part of the ray, 0..1 */
} bsx_world_ray_hit_v1;

typedef struct bsx_world_ui_state_v1 {
    uint32_t struct_size;
    uint8_t has_ui;           /* the four fields below were read since the last load */
    uint8_t menu_open;        /* any screen that slows or stops the game, the map and the main menu included */
    uint8_t world_map_open;
    uint8_t main_menu_open;
    uint8_t world_ready;
    uint8_t in_movie;         /* a pre-rendered movie is playing */
    uint8_t has_cutscene;
    uint8_t in_cutscene;
    uint8_t has_photo_mode;
    uint8_t photo_mode;       /* the photo mode camera is in use */
    uint8_t has_hud;
    uint8_t hud_hidden;       /* the minimap and the health bar are both hidden, by the game or by a mod */
    float menu_time_scale;    /* the speed the open screens ask for; 1 without one */
    uint32_t active_control_count;
} bsx_world_ui_state_v1;

/* get_service(BSX_WORLD_SERVICE_V1), built into BSX.asi. In BSX 0.8.0 and older BSX.Lua registers it,
 * so there the snapshot getters also need BSX.Lua with [Lua] SnapshotProvider=1.
 * Before you call a function, check it with BSX_WORLD_HAS(service, function). A check of
 * struct_size >= sizeof(bsx_world_service_v1) refuses every BSX older than the header you build with.
 * All functions but read_ui_state require the game thread (FRAME) and WORLD_READY.
 * - Snapshot getters need no other plugin. [BSX] WorldReads=0 or WorldReady=0 in bsx.ini keeps them off.
 *   Ask for the service when your plugin loads: BSX hooks the game's actor list on the next FRAME.
 * - snapshot_actors writes the controlled actor first, then the others closest first, in a straight line from it.
 *   It holds 256 actors at most and leaves out the ones farthest away; out_total says how many BSX found.
 *   Actors without a position come last. Without a position for the controlled actor the order means nothing.
 * - queue_* mutators require BSX.Lua with [Lua] ServerCommands=1 and an exact game build match.
 * err_out / err_cap are optional; when provided, any failure writes a NUL-terminated reason.
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_world_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*snapshot_player_state)(void* context, bsx_world_player_state_v1* out,
                                        char* err_out, size_t err_cap);
    bsx_result (*snapshot_actors)(void* context, bsx_world_actor_v1* out, size_t capacity,
                                  size_t* out_count, size_t* out_total,
                                  char* err_out, size_t err_cap);
    bsx_result (*snapshot_weather)(void* context, bsx_world_weather_v1* out,
                                   char* err_out, size_t err_cap);
    bsx_result (*read_stat)(void* context, uint64_t actor, uint32_t stat_id,
                            bsx_world_stat_v1* out, char* err_out, size_t err_cap);
    bsx_result (*queue_stat_add)(void* context, uint32_t stat_id, int64_t delta,
                                 char* err_out, size_t err_cap);
    bsx_result (*queue_inventory_add)(void* context, uint16_t item_row, int64_t count,
                                      char* err_out, size_t err_cap);
    bsx_result (*queue_inventory_remove)(void* context, uint16_t bucket, int16_t slot, int64_t count,
                                         char* err_out, size_t err_cap);
    bsx_result (*queue_set_time)(void* context, uint8_t hour, uint8_t minute, uint8_t second,
                                 uint8_t same_day, char* err_out, size_t err_cap);
    bsx_result (*queue_set_weather)(void* context, float precip, float humidity, float cloudiness,
                                    float wind_dir, float wind_speed, float rain, float snow,
                                    char* err_out, size_t err_cap);
    bsx_result (*queue_reset_weather)(void* context, char* err_out, size_t err_cap);
    bsx_result (*queue_teleport)(void* context, float x, float y, float z,
                                 uint8_t has_yaw, float yaw_deg, char* err_out, size_t err_cap);

    /* Version 2. The first thing the game's physics finds between two world positions, 1e-4 to
     * BSX_WORLD_RAY_MAX_LENGTH metres apart. BSX_OK with hit = 0 means nothing is in the way.
     * A ray doesn't say which character or object it hit. Same rules and switches as the snapshot getters. */
    bsx_result (*raycast)(void* context, const float start[3], const float end[3], uint32_t layer,
                          bsx_world_ray_hit_v1* out, char* err_out, size_t err_cap);

    /* Version 2. Which screens are open, and whether a cutscene, photo mode or a hidden HUD is on. Any thread,
     * also before WORLD_READY and with [BSX] WorldReads=0; the cutscene field needs both. The first call only
     * asks BSX to watch the game's UI and camera, from the next FRAME. A field whose has_ flag is 0 isn't
     * known yet, or can't be read on this game build. */
    bsx_result (*read_ui_state)(void* context, bsx_world_ui_state_v1* out, char* err_out, size_t err_cap);
} bsx_world_service_v1;

#ifdef __cplusplus
}
#endif
#endif
