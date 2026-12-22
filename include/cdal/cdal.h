/*
 * CDAL - Crimson Desert Address Library: C ABI of the shared runtime (cdal.dll).
 *
 * Use this from C, Rust, Zig, LuaJIT FFI, or any language that can call a C
 * function. Every plugin that uses the shared runtime sees the same database
 * and the same resolved addresses, and pays for a signature scan only once.
 *
 * The ABI is append-only: functions are never removed or changed, and option
 * structs carry their own size so they can grow.
 *
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 */
#ifndef CDAL_H
#define CDAL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#if defined(CDAL_BUILDING_DLL)
#define CDAL_API __declspec(dllexport)
#else
#define CDAL_API __declspec(dllimport)
#endif
#elif defined(CDAL_BUILDING_DLL)
#define CDAL_API __attribute__((visibility("default")))
#else
#define CDAL_API
#endif

/* What cdal_api_version() returns; raised whenever functions or result codes are added.
 *   1: CDAL 0.1
 *   2: CDAL 0.2, adds the hook manager (hooks.h) and CDAL_E_CONFLICT / CDAL_E_HOOK_FAILED
 *   3: CDAL 0.3, adds cdal_vtable_by_type, cdal_class_name and cdal_demangle
 *   4: CDAL 0.4, adds site packs (cdal_pack_*)
 *   5: CDAL 0.7, adds cdal_build_supports
 *   6: CDAL 0.7.6, adds cdal_report_feature, cdal_feature_count and cdal_feature_at
 *   7: adds cdal_build_flags
 *   8: adds cdal_set_crash_context
 *   9: adds CDAL_E_FULL, cdal_feature_error, and error_code on cdal_feature_report / cdal_feature_info
 *  10: adds CDAL_STATUS_ADAPTED, CDAL_BUILD_HAS_ADAPTERS, cdal_adapter_kind,
 *      cdal_adapter_info, and cdal_lookup_adapter
 *  11: CDAL 0.11, adds CDAL_E_INTERNAL, cdal_get_crash_context and cdal_check_contract */
#define CDAL_API_VERSION 11u

typedef enum cdal_result {
    CDAL_OK = 0,
    CDAL_E_NOT_INITIALIZED = 1, /* cdal_init has not succeeded yet */
    CDAL_E_NO_DATABASE = 2,     /* no usable .cdal file was found */
    CDAL_E_UNKNOWN_ID = 3,      /* the id or name is not in the database */
    CDAL_E_UNRESOLVED = 4,      /* known id, but no value for this game build */
    CDAL_E_WRONG_KIND = 5,      /* e.g. cdal_value on a function id */
    CDAL_E_ARGS = 6,            /* bad argument */
    CDAL_E_IO = 7,              /* file could not be written */
    CDAL_E_CONFLICT = 8,        /* hooks.h: overlaps another plugin's hook or patch */
    CDAL_E_HOOK_FAILED = 9,     /* hooks.h: the hook could not be installed at that address */
    CDAL_E_FULL = 10,           /* fixed-size table (such as the feature table) is full */
    CDAL_E_INTERNAL = 11        /* out of memory, or an unexpected error inside CDAL; see cdal_last_error */
} cdal_result;

typedef enum cdal_kind {
    CDAL_KIND_UNKNOWN = 0,
    CDAL_KIND_FUNCTION = 1,
    CDAL_KIND_DATA = 2,
    CDAL_KIND_VTABLE = 3,
    CDAL_KIND_OFFSET = 4,
    CDAL_KIND_CODE = 5 /* an instruction inside a function (hook site) */
} cdal_kind;

typedef enum cdal_status {
    CDAL_STATUS_MISSING = 0,
    CDAL_STATUS_RESOLVED = 1,
    CDAL_STATUS_VERIFIED = 2,
    CDAL_STATUS_SCANNED = 3,
    CDAL_STATUS_ADAPTED = 4
} cdal_status;

typedef struct cdal_init_options {
    uint32_t struct_size;       /* sizeof(cdal_init_options) */
    const char* directory_utf8; /* NULL: <game exe dir>/CDAL */
    const void* module_base;    /* NULL: the game executable */
    size_t module_size;         /* 0: SizeOfImage from the PE header */
    int allow_scan;             /* nonzero: scan signatures for builds without stored values */
    const void* embedded_data;  /* NULL, or the bytes of a .cdal file compiled into the mod */
    size_t embedded_size;       /* size of embedded_data */
} cdal_init_options;

typedef struct cdal_entry_info {
    uint32_t struct_size; /* set by the caller to sizeof(cdal_entry_info) */
    uint32_t id;
    const char* name;     /* valid until the next cdal_init */
    cdal_kind kind;
    cdal_status status;
    int ok;               /* nonzero if value is usable */
    uint64_t value;       /* RVA for address kinds, the value for CDAL_KIND_OFFSET */
    uintptr_t address;    /* absolute address for address kinds, else 0 */
} cdal_entry_info;

CDAL_API uint32_t cdal_api_version(void);
CDAL_API const char* cdal_library_version(void);

/* The first successful call decides the folder, module and database for every mod in the process; later calls
 * return CDAL_OK and keep them (hooks.log notes a folder or module that was asked for and not used). What a
 * later call can still change: allow_scan turns scanning on, and after a failed start other options are tried
 * (API version 11). The same options are not tried again; use cdal_reinit for that. */
CDAL_API cdal_result cdal_init(void);
CDAL_API cdal_result cdal_init_ex(const cdal_init_options* options);
/* Safe while other threads look IDs up: it waits for calls in progress, and each call sees either
   the old database or the new one. Text from cdal_build_name stays valid. */
CDAL_API cdal_result cdal_reinit(const cdal_init_options* options);

/* Absolute address, or 0 if unknown or unresolved. */
CDAL_API uintptr_t cdal_address(uint32_t id);
CDAL_API uintptr_t cdal_address_by_name(const char* name);
CDAL_API cdal_result cdal_value(uint32_t id, uint64_t* out);
CDAL_API uint32_t cdal_id_by_name(const char* name); /* 0 if unknown; 0 is never a valid id */
CDAL_API cdal_result cdal_lookup(uint32_t id, cdal_entry_info* out);

/* Resolves every id. On failure writes "name: reason; ..." into msg (if given). A list that doesn't fit ends
 * with "; and N more". */
CDAL_API cdal_result cdal_require(const uint32_t* ids, uint32_t count, char* msg, size_t msg_size);

CDAL_API uint32_t cdal_entry_count(void);
CDAL_API cdal_result cdal_entry_at(uint32_t index, cdal_entry_info* out);

CDAL_API const char* cdal_build_name(void);  /* build of the loaded database, "" if none */
CDAL_API int cdal_build_matched(void);       /* nonzero if the database matches this exe */
CDAL_API const char* cdal_last_error(void);  /* per thread */
CDAL_API cdal_result cdal_write_report(const char* path_utf8);

/* Classes, through the game's MSVC RTTI (API version 3). A type name is decorated, ".?AVFoo@ns@@"
 * (".?AU" for a struct), or plain, "ns::Foo". */

/* Primary vtable of a class that has no id, or 0 if the class has no RTTI in the game or its
 * offset-0 vtable is not unique. The first call for a name scans the module (well under a second). */
CDAL_API uintptr_t cdal_vtable_by_type(const char* type_name);

/* Decorated name of the most-derived class of an object, read through its vtable, or NULL when
 * object does not start with a pointer to a vtable in the game that has RTTI. Each read is checked
 * with VirtualQuery first, so a bad pointer gives NULL. The string lives in the game's image and
 * stays valid. */
CDAL_API const char* cdal_class_name(const void* object);

/* Writes the plain name of a decorated one (".?AVFoo@ns@@" -> "ns::Foo"; templates and other encoded
 * names are copied unchanged) into out, truncated and NUL-terminated like snprintf. Returns the
 * full length without the NUL; out may be NULL when out_size is 0. Needs no cdal_init. */
CDAL_API size_t cdal_demangle(const char* type_name, char* out, size_t out_size);

/* Site packs (API version 4): a mod's own list of game addresses, built with `cdal pack` and shipped in
 * CDAL/packs/<name>/ (docs/guides/PACKS.md). A pack is a database of its own, with its own ids, opened next to
 * CDAL's; any number can be open at once. On a game build the pack has no file for, opening it scans
 * all of its signatures in one pass over the game. */
typedef struct cdal_pack cdal_pack;

/* name: 1-32 characters of a-z, 0-9, _ and -. options may be NULL; its directory_utf8 overrides the
 * default folder <game exe dir>/CDAL/packs/<name>. On success *out is a handle for cdal_pack_close. */
CDAL_API cdal_result cdal_pack_open(const char* name, const cdal_init_options* options, cdal_pack** out);
CDAL_API void cdal_pack_close(cdal_pack* pack);

/* As cdal_lookup and friends, for the pack's ids. Use info.status when the mod's code depends on a
 * function's exact instructions: CDAL_STATUS_VERIFIED means the function's code is unchanged from the
 * build the pack was made on; CDAL_STATUS_SCANNED means it was found, but nothing checked its code. */
CDAL_API cdal_result cdal_pack_lookup(cdal_pack* pack, uint32_t id, cdal_entry_info* out);
CDAL_API uintptr_t cdal_pack_address(cdal_pack* pack, uint32_t id);
CDAL_API uint32_t cdal_pack_id_by_name(cdal_pack* pack, const char* name);
CDAL_API cdal_result cdal_pack_require(cdal_pack* pack, const uint32_t* ids, uint32_t count, char* msg,
                                       size_t msg_size);
CDAL_API uint32_t cdal_pack_entry_count(cdal_pack* pack);
CDAL_API cdal_result cdal_pack_entry_at(cdal_pack* pack, uint32_t index, cdal_entry_info* out);
CDAL_API const char* cdal_pack_build_name(cdal_pack* pack); /* valid until cdal_pack_close */
CDAL_API int cdal_pack_build_matched(cdal_pack* pack);
CDAL_API cdal_result cdal_pack_write_report(cdal_pack* pack, const char* path_utf8);

/* API version 5: nonzero only for an exact database's stored value (zero offsets included).
 * Never scans. With require_checked != 0, the ID must also occur in that build's checked_ids
 * audit list. Old databases without the list return zero for that request. */
CDAL_API int cdal_build_supports(uint32_t id, int require_checked);

/* API version 7: the header flags of the database built for this exact executable, 0 when none
 * matches (a scan-only start). CDAL_BUILD_BSX_CHECKED means BSX was checked in game on this build;
 * BSX keeps its game events off without it (see bsx/README.md). Unknown bits may appear; ignore them.
 * Older cdal.dll files lack this export: find it with GetProcAddress when that matters. */
#define CDAL_BUILD_HAS_VALUES 0x1u
#define CDAL_BUILD_RUNTIME 0x2u
#define CDAL_BUILD_CHECKED_IDS 0x4u
#define CDAL_BUILD_BSX_CHECKED 0x8u
#define CDAL_BUILD_HAS_ADAPTERS 0x10u
#define CDAL_BUILD_HAS_CONTRACTS 0x20u
CDAL_API uint32_t cdal_build_flags(void);

/* Feature states (API version 6). A mod says which of its features are on or off and why;
 * cdal.dll writes it to CDAL/hooks.log, CDAL/session.json and crash notes. cdal::Feature in cdal.hpp
 * finds cdal_report_feature with GetProcAddress, so a mod that uses it still loads on an older
 * cdal.dll; call these directly only if the mod requires a cdal.dll with API version 6. Strings are copied: owner and
 * feature up to 63 bytes, reason up to 239. A failed cdal_require is recorded too, without a
 * feature name, under the module that called it. */
#define CDAL_FEATURE_ON 1u
#define CDAL_FEATURE_OFF 2u

/* Structured feature error codes (API version 9). */
typedef enum cdal_feature_error {
    CDAL_FEATURE_ERR_NONE = 0,          /* on, or no structured error code given */
    CDAL_FEATURE_ERR_MISSING_ID = 1,    /* one or more required CDAL or pack IDs did not resolve */
    CDAL_FEATURE_ERR_HOOK_CONFLICT = 2, /* hook or patch conflicted with another mod */
    CDAL_FEATURE_ERR_HOOK_FAILED = 3,   /* hook or patch could not be installed */
    CDAL_FEATURE_ERR_UNSUPPORTED = 4,   /* unsupported game build, layout, or byte check mismatch */
    CDAL_FEATURE_ERR_DISABLED = 5,      /* switched off by user config, approval, or gate */
    CDAL_FEATURE_ERR_FAULT = 6,         /* disabled after a runtime fault, exception, or limit */
    CDAL_FEATURE_ERR_DEPENDENCY = 7,    /* missing required plugin, service, or dependency */
    CDAL_FEATURE_ERR_OTHER = 8          /* other error */
} cdal_feature_error;

typedef struct cdal_feature_report {
    uint32_t struct_size; /* sizeof(cdal_feature_report) */
    const char* owner;    /* the mod's name, as in cdal_hook_options.owner */
    const char* feature;  /* the feature's name, as enrolled (db/mods/<key>.json) */
    uint32_t state;       /* CDAL_FEATURE_ON or CDAL_FEATURE_OFF */
    const char* reason;   /* why it is off; may be NULL */
    const uint32_t* ids;  /* the IDs the feature needs; may be NULL */
    uint32_t id_count;
    uint32_t error_code;  /* API 9: cdal_feature_error; 0 when CDAL_FEATURE_ON or unspecified */
} cdal_feature_report;

typedef struct cdal_feature_info {
    uint32_t struct_size; /* set before calling */
    const char* owner;    /* "" when only the module is known */
    const char* feature;  /* "" for a failed cdal_require outside a reported feature */
    const char* module;   /* file name of the module that reported it, never a path */
    uint32_t state;       /* CDAL_FEATURE_ON or CDAL_FEATURE_OFF */
    const char* reason;
    uint32_t error_code;  /* API 9: cdal_feature_error */
} cdal_feature_info;

/* Records or updates one feature (keyed by module, owner and feature). CDAL_E_ARGS without an
 * owner, a feature name, a valid state, or a non-NULL ids pointer when id_count is nonzero.
 * Zero-initialize the report. An unknown error_code in a 56-byte x64 report is treated as
 * unspecified because API 6-8 used those bytes for padding. Larger reports require a valid code.
 * CDAL_E_FULL when the 256-row feature table is full. */
CDAL_API cdal_result cdal_report_feature(const cdal_feature_report* report);
/* The feature table, in the order features were first reported. The strings stay valid. */
CDAL_API uint32_t cdal_feature_count(void);
CDAL_API cdal_result cdal_feature_at(uint32_t index, cdal_feature_info* out);

/* Sets or clears a short thread-local crash context breadcrumb (API version 8).
 * Up to 191 UTF-8 bytes are copied; NULL or empty clears it. CDAL's crash note
 * writer reads this lock-free on an unhandled exception without touching the heap. */
CDAL_API void cdal_set_crash_context(const char* context);

/* Copies this thread's crash context, so nested code can put it back afterwards (API version 11). 192 bytes
 * hold any text. Returns 1, or 0 when out is NULL or out_size is 0; out is "" when no context is set. */
CDAL_API uint32_t cdal_get_crash_context(char* out, size_t out_size);

typedef enum cdal_adapter_kind {
    CDAL_ADAPTER_NONE = 0,
    CDAL_ADAPTER_INSERT_ARG = 1,
    CDAL_ADAPTER_MOVE_ARG = 2,
    CDAL_ADAPTER_DROP_ARG = 3,
    CDAL_ADAPTER_RETURN_PTR_TO_VALUE = 4,
    CDAL_ADAPTER_REG_ALIAS = 5,
    CDAL_ADAPTER_RETURN_ADDRESS_MAP = 6
} cdal_adapter_kind;

typedef struct cdal_adapter_info {
    uint32_t struct_size;
    uint32_t id;
    uint32_t target_id;
    cdal_adapter_kind kind;
    int checked;
} cdal_adapter_info;

/* Inspect an adapted ID on an exact-matched database (API version 10).
 * Returns CDAL_E_UNRESOLVED when not adapted or target is unresolved. */
CDAL_API cdal_result cdal_lookup_adapter(uint32_t id, cdal_adapter_info* out);

/* "Is this still contract `number`?" (API version 11). subject is an ID number ("335") or "layout:<Name>". The answer
 * comes from the database of this exact game build and never from a scan. Treat CDAL_CONTRACT_UNPROVEN as "not known",
 * also before cdal_init. Older cdal.dll files lack this export: cdal::check_contract in cdal.hpp finds it with
 * GetProcAddress and says unproven without it. */
typedef enum cdal_contract_state {
    CDAL_CONTRACT_UNPROVEN = 0,
    CDAL_CONTRACT_SAME = 1,
    CDAL_CONTRACT_CHANGED = 2
} cdal_contract_state;
CDAL_API uint32_t cdal_check_contract(const char* subject, uint32_t number);
#ifdef __cplusplus
}
#endif

#endif /* CDAL_H */
