/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_COMPANIONS_H
#define BSX_COMPANIONS_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_COMPANIONS_SERVICE_V1 "BSX.Companions/1"
#define BSX_COMPANIONS_MAX 256u
#define BSX_COMPANIONS_ACTIVE_MAX 32u

enum bsx_companion_command {
    BSX_COMPANION_JOIN = 1, BSX_COMPANION_STANDBY, BSX_COMPANION_FOLLOW, BSX_COMPANION_RELEASE
};

enum bsx_companion_state {
    BSX_COMPANION_PENDING = 1, BSX_COMPANION_OBSERVED, BSX_COMPANION_EXPIRED,
    BSX_COMPANION_REJECTED, BSX_COMPANION_RELEASED_UNCONFIRMED
};

/* A copied row in the controlled clan. Owned rows can also describe pets,
 * mounts or playable characters. A row is never evidence of eligibility. */
typedef struct bsx_companion_v1 {
    uint64_t mercenary_no;
    uint32_t actor_key;        /* Last recorded key, zero if absent. */
    uint32_t active_actor_key;
    uint16_t character_row;
    uint16_t summon_tag;
    uint8_t occupation_mask;  /* Six native flags. Zero does not establish idle. */
    uint8_t membership_known;
    uint8_t accompanying;
    uint8_t accompany_type;   /* Raw, meaningful only while accompanying. */
    uint8_t fixed;
    uint8_t actor_verified;   /* Only set by a scoped lookup of that actor. */
    uint8_t assignment_known;
    uint8_t eligible;
    uint32_t assignment;
    uint32_t character_key;    /* Cached definition key, zero if unavailable. */
} bsx_companion_v1;

typedef struct bsx_companion_member_v1 {
    uint64_t mercenary_no;    /* UINT64_MAX if the native entry has no number. */
    uint32_t actor_key;
    uint16_t character_row;
    uint8_t accompany_type;
    uint8_t fixed;
} bsx_companion_member_v1;

typedef struct bsx_companion_snapshot_v1 {
    uint32_t struct_size;
    uint32_t owner_key;
    uint64_t sequence;
    uint32_t count;
    uint32_t active_count;
    uint32_t called_count;     /* A separate list the add path can clear. */
    bsx_companion_v1 entries[BSX_COMPANIONS_MAX];
    bsx_companion_member_v1 active[BSX_COMPANIONS_ACTIVE_MAX];
} bsx_companion_snapshot_v1;

/* FRAME thread, WORLD_READY, SnapshotProvider. Pass zero for an unselected
 * snapshot. A nonzero selection must match one live, owned instance.
 * Requests are mock-only while live eligibility and restoration are unknown.
 * They require ServerCommands, a stable nonzero caller ID and the selected
 * hire number. Only release accepts an unloaded actor (key zero).
 * A ticket only acknowledges admission. Query the latest ticket on FRAME.
 * Receipts describe a fresh observation, never causation or save persistence. */
typedef struct bsx_companions_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*snapshot)(void*, uint32_t selected_actor, bsx_companion_snapshot_v1*,
                           char* error, size_t capacity);
    bsx_result (*request)(void*, uint32_t caller, uint32_t command, uint32_t actor_key, uint64_t mercenary_no,
                          uint32_t* ticket, char* error, size_t capacity);
    bsx_result (*result)(void*, uint32_t caller, uint32_t ticket, uint32_t* state, char* error, size_t capacity);
} bsx_companions_service_v1;

/* BSX.Companions/2: experimental read-only status of one owned hire, taken
 * from a single snapshot. It is registered beside BSX.Companions/1, which is
 * unchanged. It issues no requests and needs no ServerCommands. */
#define BSX_COMPANIONS_SERVICE_V2 "BSX.Companions/2"

enum bsx_companion_membership {
    BSX_COMPANION_MEMBERSHIP_UNKNOWN = 0, /* Party rows conflict or lack a hire number. */
    BSX_COMPANION_NOT_ACCOMPANYING,
    BSX_COMPANION_ACCOMPANYING
};

enum bsx_companion_actor_state {
    BSX_COMPANION_ACTOR_UNVERIFIED = 0, /* A key is recorded. This query did not check it. */
    BSX_COMPANION_ACTOR_UNLOADED,       /* No key is recorded. Keep following the hire number. */
    BSX_COMPANION_ACTOR_VERIFIED        /* This query's scoped lookup matched actor, owner, row and hire. */
};

/* One owned record. A zero state or *_known flag means unknown, never "no".
 * Owned, loaded, registered, a roster match, occupation bits and a v1 receipt
 * establish neither eligibility nor a camp job, quest or dispatch state. */
typedef struct bsx_companion_status_v2 {
    uint32_t struct_size;
    uint32_t owner_key;          /* Controlled owner of this snapshot. */
    uint64_t sequence;           /* Provider snapshot every field came from. */
    uint64_t mercenary_no;       /* Stable identity across unload and reappearance. */
    uint32_t actor_key;          /* Last recorded key, zero if absent. Unverified by itself. */
    uint32_t active_actor_key;   /* Key in the accompanying row, zero if none. */
    uint32_t verified_actor_key; /* Nonzero only with BSX_COMPANION_ACTOR_VERIFIED. */
    uint32_t character_key;      /* Cached definition key, zero if unavailable. */
    uint32_t called_count;       /* The clan's pending definition keys, not this hire's. */
    uint32_t assignment;         /* Only with assignment_known. */
    uint16_t character_row;
    uint16_t summon_tag;
    uint8_t owned;               /* 1 on BSX_OK. */
    uint8_t membership;          /* bsx_companion_membership */
    uint8_t accompany_type;      /* Raw native order, can be zero. Only while accompanying. */
    uint8_t fixed;               /* Order lock. Only while accompanying. */
    uint8_t actor_state;         /* bsx_companion_actor_state */
    uint8_t support_known;       /* The whole registration list was copied and checked. */
    uint8_t support_registered;  /* That list holds this exact number. Only with support_known. */
    uint8_t assignment_known;
    uint8_t eligible;            /* Only with assignment_known. */
    uint8_t occupation_mask;     /* Six native flags. Never registration or availability. */
    uint8_t reserved[2];
} bsx_companion_status_v2;

/* FRAME thread, WORLD_READY, SnapshotProvider and an exact build, as for v1
 * snapshot. Set out->struct_size first.
 * Select with actor_key (a live actor, checked in its own scope), with
 * mercenary_no (the owned record, loaded or not) or with both (the actor must
 * be that hire). Zero leaves a selector out. owner_key is optional: a nonzero
 * value must equal the controlled owner, which refuses a selection kept from
 * another owner.
 *   BSX_OK            One owned record matched. Fields that are not known stay zero.
 *   BSX_E_NOT_FOUND   Selection by mercenary_no alone: a valid roster holds no
 *                     such record. owner_key, sequence and mercenary_no are set.
 *   BSX_E_UNAVAILABLE Nothing was established: a closed gate, a busy or refused
 *                     reader, a stale or foreign actor, another owner or an
 *                     ambiguous roster. out is cleared and error says why.
 *   BSX_E_ARGS        No selector, the UINT64_MAX sentinel or a short struct.
 * For BSX_COMPANION_ACTOR_UNVERIFIED, repeat the query with that actor_key (or
 * active_actor_key when the record has none) and the same mercenary_no. */
typedef struct bsx_companions_service_v2 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*status)(void*, uint32_t owner_key, uint32_t actor_key, uint64_t mercenary_no,
                         bsx_companion_status_v2* out, char* error, size_t capacity);
} bsx_companions_service_v2;

/* Experimental, read-only. V1 and V2 stay registered with their original ABI.
 * These are observations of the selected client actor, never commands, server
 * acknowledgements or a reason for a change of state. */
#define BSX_COMPANIONS_SERVICE_V3 "BSX.Companions/3"

enum bsx_companion_activity {
    BSX_COMPANION_ACTIVITY_UNKNOWN = 0,
    BSX_COMPANION_ACTIVITY_OTHER,
    BSX_COMPANION_ACTIVITY_WAIT,
    BSX_COMPANION_ACTIVITY_PATH_CHECK,
    BSX_COMPANION_ACTIVITY_PATH_START,
    BSX_COMPANION_ACTIVITY_PATH_MOVE,
    BSX_COMPANION_ACTIVITY_PATH_FAILURE,
    BSX_COMPANION_ACTIVITY_GREETING,
    BSX_COMPANION_ACTIVITY_DIALOGUE
};

typedef struct bsx_companion_ai_v3 {
    uint32_t profile_key;       /* Zero if unavailable. Custom profiles supply raw keys too. */
    uint32_t package_key;
    uint32_t state_key;
    uint32_t previous_package_key; /* Zero pair if unavailable. Native history,
                                      not the previous inspection or its cause. */
    uint32_t previous_state_key;
    uint8_t activity;           /* bsx_companion_activity. Both activities are UNKNOWN on
                                   unverified profiles, even for familiar package and state keys. */
    uint8_t previous_activity;
    uint8_t fallback;           /* Current pair came from the fallback slot. */
    uint8_t reserved;
} bsx_companion_ai_v3;

typedef struct bsx_companion_formation_v3 {
    uint32_t target_key;        /* First occupied slot, even if its key is zero.
                                   A lookup candidate, not an established leader. */
    uint8_t known;              /* All three slots were read consistently. */
    uint8_t occupied_mask;      /* Bits 0..2 in lookup order. */
    uint8_t reserved[2];
} bsx_companion_formation_v3;

typedef struct bsx_companion_inspection_v3 {
    uint32_t struct_size;
    uint16_t operation_node;    /* UINT16_MAX means unset when known. Not a job ID. */
    uint8_t operation_known;
    uint8_t reserved;
    bsx_companion_status_v2 status;
    bsx_companion_ai_v3 ai;
    bsx_companion_formation_v3 formation;
} bsx_companion_inspection_v3;

/* As for v2, call on FRAME in WORLD_READY with SnapshotProvider. Set the
 * outer struct_size. Supply ALL THREE identities from one controlled roster.
 * Bad arguments return BSX_E_ARGS. A changed owner, recycled or unloaded actor,
 * ambiguous selection or closed gate returns BSX_E_UNAVAILABLE. On failure a
 * sufficiently sized output is cleared except for struct_size. BSX_OK verifies
 * the hire, not every optional field. No diagnostic capture is required. */
typedef struct bsx_companions_service_v3 {
    uint32_t struct_size;
    uint32_t api_version;
    void* context;
    bsx_result (*inspect)(void*, uint32_t owner_key, uint32_t actor_key, uint64_t mercenary_no,
                          bsx_companion_inspection_v3* out, char* error, size_t capacity);
} bsx_companions_service_v3;

#ifdef __cplusplus
}
#endif
#endif
