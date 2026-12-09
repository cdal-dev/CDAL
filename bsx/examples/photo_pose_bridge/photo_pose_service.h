/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef PHOTO_POSE_SERVICE_H
#define PHOTO_POSE_SERVICE_H

#include <bsx/bsx.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PHOTO_POSE_BRIDGE_SERVICE_V1 "PhotoPose.Bridge/1"
#define PHOTO_POSE_BRIDGE_API_VERSION 1u

typedef struct photo_pose_state_v1 {
    uint32_t struct_size;
    uint8_t photo_mode_active;
    uint8_t page;              /* 0 = Camera, 1 = Pose */
    uint8_t faps_available;    /* 1 if FAPS.asi is loaded and Faps_GetApi(2) succeeded */
    uint8_t faps_playing;      /* 1 if an active FAPS pose/expression was triggered */
    int32_t category_index;    /* 0..10 */
    int32_t pose_index;        /* 0..count-1 within category */
    int32_t expression_index;  /* 0..22 (emotiontable.xml) */
    int32_t look_at_mode;      /* 0 = Off, 1 = Eyes, 2 = Head, 3 = All */
    float yaw_deg;             /* relative yaw from photo session start */
    float right_m;             /* relative X (right/left) offset in metres */
    float forward_m;           /* relative Z (forward/back) offset in metres */
    char category_name[64];
    char pose_name[64];
    char expression_name[64];
    /* Phase 2 fields */
    uint8_t pose_active;       /* 1 when native .paa pose override is active */
    uint8_t pose_paused;       /* 1 when freeze-frame scrub pauses Kliff dt to 0 */
    uint8_t look_at_seen;      /* 1 if PoseModifierLookAt::Update ran on Kliff */
    uint8_t eye_at_seen;       /* 1 if PoseModifierEyeAt::Update ran on Kliff */
    uint32_t pose_stop_seq;    /* monotonic counter incremented on explicit pose stop */
} photo_pose_state_v1;

typedef struct photo_pose_tick_stats_v1 {
    uint32_t struct_size;
    uint8_t probe_enabled;
    uint8_t photo_mode_active;
    uint8_t reserved[2];
    uint64_t game_update_total;
    uint64_t game_update_dt_zero;
    uint64_t field_time_total;
    uint64_t field_time_dt_zero;
    uint64_t pose_upload_total;
    uint64_t pose_upload_dt_zero;
    float last_game_dt;
    float last_field_dt;
} photo_pose_tick_stats_v1;

/* get_service("PhotoPose.Bridge/1"): borrowed process-lifetime interface registered
 * by PhotoPoseBridge.dll. Check struct_size >= sizeof(photo_pose_bridge_service_v1)
 * and api_version >= 1 before calling. */
typedef struct photo_pose_bridge_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*get_state)(void* context, photo_pose_state_v1* out);
    bsx_result (*set_selection)(void* context, int32_t category_index, int32_t pose_index,
                                int32_t expression_index, int32_t look_at_mode);
    bsx_result (*set_transform)(void* context, float yaw_deg, float right_m, float forward_m);
    bsx_result (*reset_pose)(void* context);
    bsx_result (*read_tick_stats)(void* context, photo_pose_tick_stats_v1* out);
    bsx_result (*set_pose_control)(void* context, uint8_t active, uint8_t paused, uint8_t stop_now);
} photo_pose_bridge_service_v1;

#ifdef __cplusplus
}
#endif

#endif /* PHOTO_POSE_SERVICE_H */
