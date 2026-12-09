/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#ifndef BSX_LOCALE_H
#define BSX_LOCALE_H
#include "bsx.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_LOCALE_SERVICE_V1 "BSX.Locale/1"
#define BSX_LOCALE_VERSION 1u

/* Internal BSX-plugin-only control service (hidden from standalone .asi
 * bsx_get_service lookups, matching BSX.ExternalMenu.Host/1). */
#define BSX_LOCALE_CONTROL_SERVICE_V1 "BSX.Locale.Control/1"
#define BSX_LOCALE_CONTROL_VERSION 1u

#define BSX_LOCALE_MAX_CODE 16u
#define BSX_LOCALE_MAX_NAME 64u

enum bsx_locale_source {
    BSX_LOCALE_SOURCE_DEFAULT = 0,  /* fallback "ENG" (XML missing or unreadable) */
    BSX_LOCALE_SOURCE_GAME = 1,     /* auto-detected from user_engine_option_save.xml */
    BSX_LOCALE_SOURCE_OVERRIDE = 2  /* manual override from [BSX] Language or Overlay */
};

enum bsx_locale_flags {
    BSX_LOCALE_FLAG_RTL = 1u << 0   /* set for "ARA" */
};

typedef struct bsx_locale_info_v1 {
    uint32_t struct_size;                  /* caller sets sizeof(bsx_locale_info_v1) */
    uint32_t flags;                        /* bsx_locale_flags bitmask */
    char code[BSX_LOCALE_MAX_CODE];        /* canonical code, e.g. "ENG", "SPA-ES", "ARA" */
    char native_name[BSX_LOCALE_MAX_NAME]; /* UTF-8 native name, e.g. "Deutsch" */
} bsx_locale_info_v1;

typedef struct bsx_locale_snapshot_v1 {
    uint32_t struct_size;                       /* caller sets sizeof(bsx_locale_snapshot_v1) */
    uint32_t api_version;                       /* BSX_LOCALE_VERSION */
    uint64_t revision;                          /* monotonic, >= 1, increments on any change */
    uint32_t source;                            /* enum bsx_locale_source */
    uint32_t flags;                             /* bsx_locale_flags bitmask */
    char code[BSX_LOCALE_MAX_CODE];             /* active canonical code ("ENG".."ARA") */
    char native_name[BSX_LOCALE_MAX_NAME];      /* UTF-8 native name of active code */
    char game_code[BSX_LOCALE_MAX_CODE];        /* last detected game XML code ("ENG" if unset) */
    char override_code[BSX_LOCALE_MAX_CODE];    /* "auto" or active manual override code */
} bsx_locale_snapshot_v1;

/* Public read-only service: get_service(BSX_LOCALE_SERVICE_V1) or
 * bsx_get_service(BSX_LOCALE_SERVICE_V1). Check struct_size and api_version.
 * All functions are thread-safe and return copied NUL-terminated UTF-8 strings.
 * Append-only ABI: never remove or reorder fields; raise api_version on additions. */
typedef struct bsx_locale_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;  /* BSX_LOCALE_VERSION */
    void* context;
    uint64_t (*revision)(void* context);
    bsx_result (*snapshot)(void* context, bsx_locale_snapshot_v1* out);
    bsx_result (*refresh)(void* context);  /* force immediate XML re-check */
    uint32_t (*language_count)(void* context);
    bsx_result (*language_at)(void* context, uint32_t index, bsx_locale_info_v1* out);
} bsx_locale_service_v1;

/* Internal control service for BSX plugins (BSX.Overlay, external menu bridges).
 * code_or_auto: "auto" or any canonical code (case-insensitive).
 * persist: nonzero writes [BSX] Language=... atomically to BSX/bsx.ini. */
typedef struct bsx_locale_control_service_v1 {
    uint32_t struct_size;
    uint32_t api_version;  /* BSX_LOCALE_CONTROL_VERSION */
    void* context;
    bsx_result (*set_override)(void* context, bsx_plugin* self,
                               const char* code_or_auto, uint8_t persist,
                               char* err_out, size_t err_cap);
} bsx_locale_control_service_v1;

#ifdef __cplusplus
}
#endif
#endif /* BSX_LOCALE_H */
