/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 * SDK-only native logic reload. The BSX plugin, its data and all registrations
 * remain resident. See bsx/examples/reload_starter/README.md. */
#ifndef BSX_RELOAD_H
#define BSX_RELOAD_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
#include <type_traits>
#define BSX_RELOAD_EXTERN extern "C"
#define BSX_RELOAD_ASSERT static_assert
#define BSX_RELOAD_ALIGN(T) alignof(T)
#define BSX_RELOAD_CHECK(T) static_assert(std::is_trivially_copyable<T>::value && \
    std::is_standard_layout<T>::value, "Use a plain data model")
#else
#define BSX_RELOAD_EXTERN
#define BSX_RELOAD_ASSERT _Static_assert
#define BSX_RELOAD_ALIGN(T) _Alignof(T)
#define BSX_RELOAD_CHECK(T) _Static_assert(sizeof(T) > 0, "Use a complete model type")
#endif

/* Private contract between the resident helper and a companion built from
 * the same model header. Independent of BSX_API_VERSION. */
typedef struct bsx_reload_api_v1 {
    uint32_t size, version, revision, bytes, alignment;
    char owner[64];
    int (*update)(void* data);
} bsx_reload_api_v1;

typedef struct bsx_reload_info {
    uint64_t generation;  /* zero before first accepted update */
    char slot;            /* A, B, 1 or 2 (developer slots), or '-' */
    int busy;
    int stopped;          /* an uncertain release requires restart */
    const char* message;  /* borrowed until the next reload operation */
} bsx_reload_info;

#ifdef __cplusplus
extern "C" {
#endif
/* Implemented once in the resident target by bsx_enable_reload(). */
bsx_result bsx_reload_subscribe_v1(const bsx_interface*, bsx_event_fn, void*,
                                   uint32_t revision, uint32_t bytes, uint32_t alignment);
int bsx_reload_update_v1(void* data, uint32_t revision, uint32_t bytes, uint32_t alignment);
/* Queue an A/B switch from any resident callback. Repeated requests coalesce. */
void bsx_reload_request(void);
/* Call only inside the resident frame handler. */
bsx_reload_info bsx_reload_status(void);
#ifdef __cplusplus
}
#endif

/* Declare once in the common header. Use values and fixed arrays only.
 * Bump revision when layout OR meaning changes, even for equal-size edits. */
#define BSX_RELOAD_MODEL(Type, Revision) \
    typedef Type bsx_reload_model; \
    BSX_RELOAD_CHECK(Type); \
    BSX_RELOAD_ASSERT(sizeof(Type) <= 65536 && (Revision) > 0 && (Revision) <= INT32_MAX, \
                      "Use a positive int32_t revision and at most 64 KiB"); \
    static inline bsx_result bsx_reload_subscribe(const bsx_interface* api, bsx_event_fn fn, void* user) { \
        return bsx_reload_subscribe_v1(api, fn, user, (Revision), sizeof(Type), BSX_RELOAD_ALIGN(Type)); \
    } \
    static inline int bsx_reload_update(Type* data) { \
        return bsx_reload_update_v1(data, (Revision), sizeof(Type), BSX_RELOAD_ALIGN(Type)); \
    } \
    enum { bsx_reload_model_revision = (Revision) }

/* Function must be a synchronous int function(Type*). It may change only
 * its local copy. Return zero to discard the changes. Never retain a pointer,
 * publish callbacks, spawn work, throw or call game/BSX APIs from this DLL. */
#define BSX_RELOAD_EXPORT(Function) \
    static int bsx_reload_apply(void* bytes) { \
        bsx_reload_model copy; \
        memcpy(&copy, bytes, sizeof(copy)); \
        if (!(Function)(&copy)) return 0; \
        memcpy(bytes, &copy, sizeof(copy)); \
        return 1; \
    } \
    BSX_RELOAD_EXTERN BSX_EXPORT const bsx_reload_api_v1* bsx_reload_query_v1(void) { \
        static const bsx_reload_api_v1 api = { sizeof(bsx_reload_api_v1), 1u, \
            bsx_reload_model_revision, sizeof(bsx_reload_model), BSX_RELOAD_ALIGN(bsx_reload_model), \
            BSX_RELOAD_OWNER, bsx_reload_apply }; \
        return &api; \
    }
#endif
