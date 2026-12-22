/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 *
 * "BSX.ResourceReport/1" (experimental): which plugins change game files, in which order, and
 * where two of them want the same file. Read only, any thread. BSX plugins get it with
 * bsx->get_service, other .asi mods with bsx_get_service.
 * Guide: docs/guides/BSX_RESOURCE_PROVIDER.md
 */
#ifndef BSX_RESOURCE_REPORT_H
#define BSX_RESOURCE_REPORT_H

#include <bsx/bsx.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BSX_RESOURCE_REPORT_SERVICE_V1 "BSX.ResourceReport/1"

/* Why the losing plugin's file isn't used. */
#define BSX_RES_CONFLICT_SAME_FILE 1u /* Both plugins supply this file */
#define BSX_RES_CONFLICT_GROUP     2u /* It only works together with another file that lost */
#define BSX_RES_CONFLICT_PAIR      3u /* The winner supplies the other half of this game table */

typedef struct bsx_resource_provider_row_v1 {
    uint32_t struct_size; /* Set by the caller to sizeof(bsx_resource_provider_row_v1) */
    uint32_t files;       /* Files the plugin registered. 0: it gave no list */
    uint32_t used;        /* Files the game gets from it */
    uint32_t faulted;     /* 1: a read failed, and its files now fail to load */
    char plugin[256];
} bsx_resource_provider_row_v1;

typedef struct bsx_resource_conflict_v1 {
    uint32_t struct_size;  /* Set by the caller to sizeof(bsx_resource_conflict_v1) */
    uint32_t reason;       /* BSX_RES_CONFLICT_* */
    uint64_t winner_bytes; /* Size of the winner's file that caused it */
    uint64_t loser_bytes;  /* Size of the file that isn't used */
    char winner[256];
    char loser[256];
    char path[1025];        /* The loser's file */
    char winner_path[1025]; /* The winner's file that caused it: the same path for SAME_FILE */
} bsx_resource_conflict_v1;

/* Rows can change while early plugins load. revision() goes up with every change: read it before
 * and after a pass over the rows, and start again if it moved. Returns BSX_E_ARGS past the end. */
typedef struct bsx_resource_report_v1 {
    uint32_t struct_size, api_version;
    uint32_t (*revision)(void);
    uint32_t (*provider_count)(void);
    bsx_result (*provider_at)(uint32_t index, bsx_resource_provider_row_v1* out); /* Last one wins */
    uint32_t (*conflict_count)(void);
    bsx_result (*conflict_at)(uint32_t index, bsx_resource_conflict_v1* out); /* Sorted by path */
} bsx_resource_report_v1;

#ifdef __cplusplus
}
#endif

#endif /* BSX_RESOURCE_REPORT_H */
