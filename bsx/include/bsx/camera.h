/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_CAMERA_H
#define BSX_CAMERA_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_CAMERA_SERVICE_V1 "BSX.Camera/1"
#define BSX_CAMERA_VERSION 3u /* 2 adds get_view, 3 adds set_dof and reset_dof */
#define BSX_CAMERA_MAX_OWNER 64u

/* Opaque nonzero lease token returned by acquire(); 0 is invalid. */
typedef uint64_t bsx_camera_lease;

/* Acquire and mode flags for BSX.Camera/1 leases.
 * Default (BSX_CAMERA_FLAG_NONE = 0): direct pose override; built-in Free Cam
 * keyboard movement bindings and native mouse-look deltas are disabled, and
 * set_pose() / look_at() write the camera basis directly. */
enum bsx_camera_acquire_flags {
    BSX_CAMERA_FLAG_NONE = 0u,
    /* Suppress native third-person camera rotation deltas (yaw/pitch) while owned
     * so native camera angles do not drift before release(). */
    BSX_CAMERA_FLAG_SUPPRESS_ROTATION = 1u << 0,
    /* Suppress native player movement and action input while owned. */
    BSX_CAMERA_FLAG_SUPPRESS_INPUT = 1u << 1,
    /* Opt-in built-in Free Cam keyboard flight (WASD/EQ/Space/Ctrl/C) and native
     * mouse-look aim deltas (used by BSX Lua Free Cam; off by default). */
    BSX_CAMERA_FLAG_FREE_CAM_CONTROLS = 1u << 2
};

enum bsx_camera_pose_flags {
    BSX_CAMERA_POSE_VALID = 1u << 0,
    BSX_CAMERA_POSE_HAS_PROJ = 1u << 1,
    BSX_CAMERA_POSE_OWNED = 1u << 2,
    BSX_CAMERA_POSE_HAS_FOV_OVERRIDE = 1u << 3,
    BSX_CAMERA_POSE_HAS_ROLL_OVERRIDE = 1u << 4
};

enum bsx_camera_player_flags {
    BSX_CAMERA_PLAYER_HAS_POSITION = 1u << 0,
    BSX_CAMERA_PLAYER_HAS_YAW = 1u << 1,
    BSX_CAMERA_PLAYER_HAS_FORWARD = 1u << 2
};

typedef struct bsx_camera_pose_v1 {
    uint32_t struct_size;   /* caller sets sizeof(bsx_camera_pose_v1) */
    uint32_t flags;         /* bsx_camera_pose_flags bitmask */
    float position[3];      /* world XYZ */
    float forward[3];       /* normalized viewing direction */
    float right[3];         /* normalized camera right vector */
    float up[3];            /* normalized camera up vector */
    float fov_deg;          /* live composed FOV in degrees (0 if unobserved) */
    float roll_deg;         /* active roll tilt in degrees (-180..180) */
    float proj_x;           /* |mat2[0]| from ComposeCamera when HAS_PROJ is set */
    float proj_y;           /* |mat2[5]| from ComposeCamera when HAS_PROJ is set */
    uint64_t sequence;      /* monotonic counter incremented on each observed write */
} bsx_camera_pose_v1;

enum bsx_camera_view_flags {
    BSX_CAMERA_VIEW_VALID = 1u << 0,          /* view holds the current view matrix */
    BSX_CAMERA_VIEW_HAS_PROJ = 1u << 1,       /* proj was built in the same camera update as view */
    BSX_CAMERA_VIEW_PERSPECTIVE = 1u << 2,    /* proj is a perspective matrix; near_plane is set */
    BSX_CAMERA_VIEW_REVERSED_DEPTH = 1u << 3, /* depth 1 is the near plane and 0 is far away */
    BSX_CAMERA_VIEW_INFINITE_FAR = 1u << 4    /* no far plane; far_plane is 0 */
};

/* The main camera's matrices, copied as the game wrote them (after any BSX camera override).
 * 16 floats, one row after the other, for row vectors: clip = (x, y, z, 1) * view * proj. An HLSL shader that
 * reads them from a constant buffer with mul(vector, matrix) needs them declared row_major.
 * view maps world positions to camera space. World coordinates are large, so for small details close to the
 * camera subtract bsx_camera_pose_v1.position first and use only the rotation part of view.
 * proj has the camera's field of view, aspect and near plane. BSX doesn't know whether the renderer adds its
 * sub-pixel jitter for upscaling afterwards. */
typedef struct bsx_camera_view_v1 {
    uint32_t struct_size;   /* caller sets sizeof(bsx_camera_view_v1) */
    uint32_t flags;         /* bsx_camera_view_flags bitmask */
    float view[16];
    float proj[16];
    float near_plane;       /* read out of proj, in metres; 0 without PERSPECTIVE */
    float far_plane;        /* 0 without PERSPECTIVE or with INFINITE_FAR */
    uint64_t sequence;      /* same counter as bsx_camera_pose_v1.sequence: equal means the same update */
} bsx_camera_view_v1;

typedef struct bsx_camera_player_pose_v1 {
    uint32_t struct_size;   /* caller sets sizeof(bsx_camera_player_pose_v1) */
    uint32_t flags;         /* bsx_camera_player_flags bitmask */
    double position[3];     /* controlled character world XYZ */
    double yaw_deg;         /* controlled character yaw in degrees (+Y up, +Z at 0 deg) */
    float forward[3];       /* horizontal unit facing vector {sin(yaw), 0, cos(yaw)} */
    float reserved;
} bsx_camera_player_pose_v1;

typedef struct bsx_camera_owner_v1 {
    uint32_t struct_size;             /* caller sets sizeof(bsx_camera_owner_v1) */
    uint8_t active;                   /* 1 when a lease currently owns the camera, else 0 */
    uint8_t reserved[3];
    uint32_t flags;                   /* active bsx_camera_acquire_flags */
    char owner[BSX_CAMERA_MAX_OWNER]; /* NUL-terminated UTF-8 owner label */
} bsx_camera_owner_v1;

/* Public service: get_service(BSX_CAMERA_SERVICE_V1) or
 * bsx_get_service(BSX_CAMERA_SERVICE_V1).
 * Provided directly by BSX.asi with zero dependency on BSX.Lua.dll.
 * Check struct_size >= sizeof(bsx_camera_service_v1) and
 * api_version >= BSX_CAMERA_VERSION before calling any function pointer. A mod that
 * also runs on an older BSX checks each function's own version instead, and that
 * struct_size covers the function.
 *
 * Threading and lifecycle contract:
 * - Every function is thread-safe and may be called from any thread (including
 *   FRAME, a plugin worker thread, or a D2D/DX12 UI thread).
 * - Hook installation and lifecycle observer setup are handled internally by BSX
 *   on the game thread; callers never need to marshal pose/FOV/roll calls to FRAME.
 * - Pose reads copy from a lock-free seqlock cache; pose, FOV, and roll overrides
 *   apply on the game's camera/render pass so camera control keeps working while
 *   simulation delta is paused via the fixed-step override.
 * - Exclusive ownership is shared across native plugins and BSX Lua Free Cam.
 * - Active leases are automatically released and native camera behavior restored on
 *   save loading (SAVE_LOAD), world transitions (LOAD_REQUEST, TITLE_SCREEN),
 *   plugin unload, and faults inside BSX callbacks.
 *
 * err_out / err_cap are optional; when provided, failures write a NUL-terminated
 * reason string.
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_camera_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;   /* BSX_CAMERA_VERSION */
    void* context;

    /* Returns 1 when camera manipulation is available in the current game state
     * (checked build gate open, required camera hooks ready, world ready / live
     * camera observed), else 0 with an explanation in err_out. */
    uint8_t (*is_available)(void* context, char* err_out, size_t err_cap);

    /* Reads the live composed camera pose (position, forward, right, up, FOV, roll,
     * optional projection diagonals). Safe to call without acquiring ownership. */
    bsx_result (*get_pose)(void* context, bsx_camera_pose_v1* out,
                           char* err_out, size_t err_cap);

    /* Reads the controlled character's world position, yaw, and horizontal facing
     * direction directly from core BSX (no BSX.Lua dependency). */
    bsx_result (*get_player_pose)(void* context, bsx_camera_player_pose_v1* out,
                                  char* err_out, size_t err_cap);

    /* Queries current camera lease ownership for conflict diagnostics. */
    bsx_result (*get_owner)(void* context, bsx_camera_owner_v1* out);

    /* Acquires exclusive camera control.
     * - owner_plugin: bsx->self for BSX plugins (enables automatic restoration on
     *   plugin unload or BSX callback fault); may be NULL for standalone .asi callers
     *   when owner_label is non-empty.
     * - owner_label: optional sub-label for BSX plugins (stored as "<plugin>" or
     *   "<plugin>:<label>", capped at 63 bytes), or required name if owner_plugin is NULL.
     * - flags: bsx_camera_acquire_flags bitmask (0 = direct pose override, no built-in
     *   Free Cam movement bindings).
     * Returns BSX_E_BUSY if another owner holds the camera (err_out names the owner),
     * BSX_E_UNAVAILABLE if camera control, or the suppression a flag asks for, is
     * unavailable (err_out says why; nothing is acquired). */
    bsx_result (*acquire)(void* context, bsx_plugin* owner_plugin,
                          const char* owner_label, uint32_t flags,
                          bsx_camera_lease* out_lease,
                          char* err_out, size_t err_cap);

    /* Releases ownership and restores normal game camera behavior (clears direct
     * pose, FOV, roll, depth of field, and rotation/input suppression held by this
     * lease). */
    bsx_result (*release)(void* context, bsx_camera_lease lease);

    /* Returns 1 iff lease is nonzero and currently owns camera control. */
    uint8_t (*is_active)(void* context, bsx_camera_lease lease);

    /* Updates bsx_camera_acquire_flags on an active lease without releasing it.
     * BSX_E_UNAVAILABLE, with the old flags kept, if a flag's hooks are missing. */
    bsx_result (*set_flags)(void* context, bsx_camera_lease lease, uint32_t flags,
                            char* err_out, size_t err_cap);

    /* Sets world position and viewing direction together in direct-pose mode.
     * forward must be a finite nonzero 3D vector; up_opt may be NULL (defaults to +Y). */
    bsx_result (*set_pose)(void* context, bsx_camera_lease lease,
                           const float position[3], const float forward[3],
                           const float up_opt[3],
                           char* err_out, size_t err_cap);

    /* Aims the camera at target[3]. If position_opt is non-NULL, sets position and
     * aim atomically; if NULL, aims from the lease's current position (or the live
     * camera position if set_pose has not been called yet). up_opt may be NULL. */
    bsx_result (*look_at)(void* context, bsx_camera_lease lease,
                          const float position_opt[3], const float target[3],
                          const float up_opt[3],
                          char* err_out, size_t err_cap);

    /* Overrides camera FOV in degrees (30.0..140.0) while lease is active. */
    bsx_result (*set_fov)(void* context, bsx_camera_lease lease, float fov_deg,
                          char* err_out, size_t err_cap);

    /* Restores native game FOV without releasing the lease. */
    bsx_result (*reset_fov)(void* context, bsx_camera_lease lease,
                            char* err_out, size_t err_cap);

    /* Sets camera roll tilt around the viewing axis in degrees (-180.0..180.0). */
    bsx_result (*set_roll)(void* context, bsx_camera_lease lease, float roll_deg,
                           char* err_out, size_t err_cap);

    /* Restores camera roll tilt to 0 degrees without releasing the lease. */
    bsx_result (*reset_roll)(void* context, bsx_camera_lease lease,
                             char* err_out, size_t err_cap);

    /* Projects a 3D world point using the live observed camera pose into viewport
     * pixel coordinates (out_xy_depth = {x, y, forward_depth}). Returns BSX_OK when
     * in front of the camera (depth > 0.01), BSX_E_UNAVAILABLE when pose/projection
     * is unavailable or the point is behind the camera. */
    bsx_result (*world_to_screen)(void* context, const float world_pos[3],
                                  float viewport_width, float viewport_height,
                                  float out_xy_depth[3],
                                  char* err_out, size_t err_cap);

    /* Version 2. Reads the full view and projection matrices of the main camera in one consistent copy.
     * Safe to call without acquiring ownership. BSX_E_UNAVAILABLE until the game has drawn a camera, and
     * without HAS_PROJ when only the view could be read. The game may be preparing the next frame while the
     * GPU still draws the last one, so a renderer that needs an exact match keeps the last few copies and
     * picks one by sequence. */
    bsx_result (*get_view)(void* context, bsx_camera_view_v1* out,
                           char* err_out, size_t err_cap);

    /* Version 3. Overrides the camera's depth of field while the lease is active, until
     * reset_dof or the end of the lease. enabled = 0 turns the game's blur off; the four
     * numbers must be valid either way.
     * - focus_distance 0.1..5000, focal_length 1..500, aperture 0.5..64, bokeh_size 0..32.
     * A script's own depth of field is paused while another owner holds the camera, and
     * comes back with release(). BSX_E_UNAVAILABLE, with the reason, where this game build
     * has no checked depth of field fields. */
    bsx_result (*set_dof)(void* context, bsx_camera_lease lease, uint8_t enabled,
                          float focus_distance, float focal_length,
                          float aperture, float bokeh_size,
                          char* err_out, size_t err_cap);

    /* Version 3. Gives depth of field back to the game without releasing the lease. */
    bsx_result (*reset_dof)(void* context, bsx_camera_lease lease,
                            char* err_out, size_t err_cap);
} bsx_camera_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_CAMERA_H */
