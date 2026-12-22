/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 *
 * "BSX.ResourceProvider/1" (experimental): a plugin replaces or adds game files in memory.
 * Several plugins can register. BSX decides which one supplies each file and reports the rest
 * (bsx/resource_report.h). Get the service inside bsx_plugin_load of a BSX_PLUGIN_EARLY plugin.
 * Guide: docs/guides/BSX_RESOURCE_PROVIDER.md
 *
 * Append-only: fields are added at the end of a struct, and struct_size says how many are there.
 */
#ifndef BSX_RESOURCE_PROVIDER_H
#define BSX_RESOURCE_PROVIDER_H

#include <bsx/bsx.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_RESOURCE_PROVIDER_SERVICE_V1 "BSX.ResourceProvider/1"
#define BSX_RESOURCE_PROVIDER_API_VERSION 1u

/* Capability bits. Ask for every one your files need. */
#define BSX_RES_CAP_REPLACE_EXISTING     (1u << 0) /* Existing archive path override */
#define BSX_RES_CAP_ADD_NEW_PATH         (1u << 1) /* New virtual path discovery */
#define BSX_RES_CAP_OFFSET_READ          (1u << 2) /* Arbitrary offset & short reads + stat */
#define BSX_RES_CAP_ASYNC_READ           (1u << 3) /* Async read completion & cancellation */
#define BSX_RES_CAP_ENUMERATE            (1u << 4) /* Directory / prefix enumeration */
#define BSX_RES_CAP_ATOMIC_GROUPS        (1u << 5) /* Atomic multi-file group fault isolation */
#define BSX_RES_CAP_EARLY_LOAD_GUARANTEE (1u << 6) /* Proven InitializeASI early phase */

/* Host state flags reported by query_caps(). */
#define BSX_RES_HOST_FLAG_EARLY_GUARANTEED       (1u << 0) /* Running in InitializeASI before archive init */
#define BSX_RES_HOST_FLAG_SAFE_MODE              (1u << 1) /* BSX SafeMode active */
#define BSX_RES_HOST_FLAG_EXACT_BUILD_MATCH      (1u << 2) /* Exact CDAL build database matched */
#define BSX_RES_HOST_FLAG_CHECKED_RESOURCE_IDS   (1u << 3) /* Resource hook IDs audited in checked_ids */
#define BSX_RES_HOST_FLAG_COMPETING_HOOK         (1u << 4) /* Another mod already changes the same game functions */
#define BSX_RES_HOST_FLAG_SHARED                 (1u << 5) /* Several providers can register; see bsx/resource_report.h */

/* Entry metadata flags returned by stat(). */
#define BSX_RES_ENTRY_FLAG_REPLACE (1u << 0)
#define BSX_RES_ENTRY_FLAG_ADD     (1u << 1)
#define BSX_RES_ENTRY_FLAG_ATOMIC  (1u << 2)

typedef uint64_t bsx_resource_handle;
typedef uint64_t bsx_resource_file_handle;

typedef enum bsx_resource_result {
    BSX_RES_HIT = 0,                  /* Provider served the request */
    BSX_RES_MISS = 1,                 /* Path not owned; host falls back to original provider ONCE */
    BSX_RES_CANCELLED = 2,            /* Caller cancelled before completion; session remains valid */
    BSX_RES_ERROR = 3,                /* Provider hit failed; MUST NOT silently fall back to vanilla */
    BSX_RES_E_ARGS = 4,               /* Invalid arguments / struct_size / ABI mismatch */
    BSX_RES_E_LATE_PHASE = 5,         /* Host did not run in guaranteed early phase */
    BSX_RES_E_SAFE_MODE = 6,          /* SafeMode active */
    BSX_RES_E_COMPETING_PROVIDER = 7, /* Another provider or mod is in the way; bsx.log names it */
    BSX_RES_E_UNSUPPORTED_CAPS = 8,   /* Required capability bit not provided by host */
    BSX_RES_E_NOT_FOUND = 9           /* Unknown registration handle on unregister */
} bsx_resource_result;

typedef struct bsx_resource_host_caps_v1 {
    uint32_t struct_size;       /* Caller sets sizeof(bsx_resource_host_caps_v1) */
    uint32_t api_version;       /* BSX_RESOURCE_PROVIDER_API_VERSION (1) */
    uint32_t capability_mask;   /* Bitwise OR of BSX_RES_CAP_* supported on this build */
    uint32_t host_flags;        /* Bitwise OR of BSX_RES_HOST_FLAG_* */
    uint32_t active_providers;  /* Number of currently registered resource providers */
    uint32_t reserved;          /* Zero */
    char game_build[64];        /* Game build CDAL matched, e.g. "1.0.0.4090" */
    char cdal_data_version[64]; /* Build name of the CDAL database in use */
    char layout_error[160];     /* Populated when core resource layout is unavailable */
} bsx_resource_host_caps_v1;

typedef struct bsx_resource_stat_v1 {
    uint32_t struct_size;     /* Caller sets sizeof(bsx_resource_stat_v1) */
    uint32_t entry_flags;     /* BSX_RES_ENTRY_FLAG_* */
    uint64_t byte_length;     /* Exact uncompressed virtual file size */
    uint32_t atomic_group_id; /* 0 = none; 1-based group identifier */
    uint32_t reserved;        /* Zero */
} bsx_resource_stat_v1;

typedef struct bsx_resource_enum_entry_v1 {
    uint32_t struct_size;     /* sizeof(bsx_resource_enum_entry_v1) */
    uint32_t entry_flags;     /* BSX_RES_ENTRY_FLAG_* */
    const char* path_utf8;    /* Borrowed NUL-terminated canonical virtual path (callback lifetime only) */
    size_t path_len;          /* Byte length excluding NUL */
    uint64_t byte_length;     /* Exact uncompressed virtual file size */
} bsx_resource_enum_entry_v1;

/* Return nonzero to continue enumeration, 0 to stop early. */
typedef int (*bsx_resource_enum_cb_v1)(const bsx_resource_enum_entry_v1* entry, void* user);

typedef void (*bsx_resource_async_done_cb_v1)(void* user, bsx_resource_result status, size_t bytes_read);

typedef struct bsx_resource_async_req_v1 {
    uint32_t struct_size;                   /* sizeof(bsx_resource_async_req_v1) */
    uint32_t reserved;                      /* Zero */
    bsx_resource_file_handle file;          /* Handle returned by open() */
    uint64_t offset;                        /* Byte offset inside virtual resource */
    uint8_t* out_buf;                       /* Caller-owned buffer */
    size_t out_cap;                         /* Bytes requested */
    const volatile uint32_t* cancel_flag;   /* Optional non-zero cancellation flag */
    bsx_resource_async_done_cb_v1 on_done;  /* Completion callback (invoked once if accepted) */
    void* on_done_user;                     /* Borrowed context for on_done */
    /* Usable only until read_async returns. Work that finishes later uses cancel_flag. */
    int32_t (*poll_inline)(const void* user);
    const void* poll_user;                    /* Borrowed context for poll_inline */
} bsx_resource_async_req_v1;

/*
 * Provider callback table supplied to host->register_provider().
 *
 * Threading & performance contract:
 *   - All callbacks must be safe to call concurrently from arbitrary engine/IO
 *     threads after register_provider() succeeds and until unregister_provider()
 *     returns (host drains in-flight callbacks before unregister returns).
 *   - On miss (BSX_RES_MISS): zero heap allocations, zero file opens, zero
 *     global writer locks, zero disk logging.
 *   - On hit failure (BSX_RES_ERROR): host MUST surface failure to the engine
 *     and MUST NOT fall back to vanilla bytes or substitute mismatched halves
 *     of an atomic table pair.
 *   - No C++ exceptions or unwinding may cross any callback boundary.
 */
typedef struct bsx_resource_provider_v1 {
    uint32_t struct_size;       /* sizeof(bsx_resource_provider_v1) */
    uint32_t api_version;       /* BSX_RESOURCE_PROVIDER_API_VERSION (1) */
    const char* provider_name;  /* Static UTF-8 name, e.g. "Better Swords" */
    uint32_t required_caps;     /* Bitmask of BSX_RES_CAP_* required by active map */
    uint32_t reg_flags;         /* Zero */
    void* context;              /* Borrowed provider state pointer */

    /* Metadata query. Returns BSX_RES_HIT, BSX_RES_MISS, or BSX_RES_ERROR. */
    bsx_resource_result (*stat)(void* context, const char* path_utf8, size_t path_len,
                                bsx_resource_stat_v1* out_stat);

    /* Open immutable read handle. Returns BSX_RES_HIT (writes *out_handle and optional *out_stat),
     * BSX_RES_MISS, or BSX_RES_ERROR. Zero heap allocation on miss. */
    bsx_resource_result (*open)(void* context, const char* path_utf8, size_t path_len,
                                bsx_resource_file_handle* out_handle,
                                bsx_resource_stat_v1* out_stat);

    /* Independent offset read into caller-owned out_buf[0..out_cap]. Short reads allowed.
     * EOF sets *out_bytes_read = 0 and returns BSX_RES_HIT. Checks cancel_flag if non-null. */
    bsx_resource_result (*read_at)(void* context, bsx_resource_file_handle file, uint64_t offset,
                                   uint8_t* out_buf, size_t out_cap,
                                   const volatile uint32_t* cancel_flag, size_t* out_bytes_read);

    /* Close handle returned by open(). Safe on 0 handle (no-op). */
    void (*close)(void* context, bsx_resource_file_handle file);

    /* Optional async read. If accepted, returns BSX_RES_HIT and invokes req->on_done exactly once
     * (synchronously or on an IO thread) with final status and bytes_read. */
    bsx_resource_result (*read_async)(void* context, const bsx_resource_async_req_v1* req);

    /* Optional directory/prefix enumeration over virtual paths under prefix_utf8.
     * cursor=0 starts from beginning; writes *out_next_cursor (0 when finished). */
    bsx_resource_result (*enumerate)(void* context, const char* prefix_utf8, size_t prefix_len,
                                     uint32_t cursor, bsx_resource_enum_cb_v1 cb, void* user,
                                     uint32_t* out_next_cursor);

    /* Optional. Called after the engine accepts a complete nonempty transfer. */
    void (*accepted)(void* context, const char* path, size_t length, size_t bytes);
} bsx_resource_provider_v1;

/*
 * Host service table acquired via bsx->get_service("BSX.ResourceProvider/1").
 * Owned by BSX.asi for the process lifetime.
 */
typedef struct bsx_resource_host_v1 {
    uint32_t struct_size;   /* sizeof(bsx_resource_host_v1) */
    uint32_t api_version;   /* BSX_RESOURCE_PROVIDER_API_VERSION (1) */
    void* context;          /* Opaque host context */

    bsx_resource_result (*query_caps)(void* context, bsx_resource_host_caps_v1* out_caps);

    /* One registration per plugin, all files or none. A provider without enumerate() can't be
     * ordered against others, so it only registers alone. */
    bsx_resource_result (*register_provider)(void* context, bsx_plugin* owner,
                                             const bsx_resource_provider_v1* provider,
                                             bsx_resource_handle* out_handle);

    /* Unregisters and drains all active provider callbacks before returning. */
    bsx_resource_result (*unregister_provider)(void* context, bsx_plugin* owner,
                                               bsx_resource_handle handle);
} bsx_resource_host_v1;

#ifdef __cplusplus
}
#endif

#endif /* BSX_RESOURCE_PROVIDER_H */
