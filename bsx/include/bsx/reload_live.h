/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 * Optional UI and FRAME events for a native reload model. All data crossing
 * the DLL boundary is copied. See bsx/examples/combat_report. */
#ifndef BSX_RELOAD_LIVE_H
#define BSX_RELOAD_LIVE_H
#include "reload.h"
#include "reload_state.h"
#include "ui.h"

#define BSX_LIVE_HIT     1u
#define BSX_LIVE_DEATH   2u
#define BSX_LIVE_REVIVE  4u
#define BSX_LIVE_KEY     8u
#define BSX_LIVE_WORLD_READY  16u
#define BSX_LIVE_SAVE_LOADED  32u
#define BSX_LIVE_EQUIP        64u
#define BSX_LIVE_UNEQUIP     128u
/* A resident read permission, never an event in listen. */
#define BSX_LIVE_WORLD (1u << 24)
#define BSX_LIVE_ACTION  0u
#define BSX_LIVE_SWAP    UINT32_MAX  /* resident button for A/B or retry */
#define BSX_LIVE_CAPACITY 64u

typedef struct bsx_live_event {
    uint32_t type; /* BSX_EVENT_* or BSX_LIVE_ACTION */
    union {
        struct { uint32_t id; float value; uint32_t kind; } action;
        struct { uint64_t generation; uint32_t requested_stage, follows_save; } world;
        struct { uint64_t generation, key; uint32_t argument; } save;
        struct {
            uint64_t generation;
            int64_t count;
            uint32_t cause, player_flags;
            uint16_t tag, row;
        } equipment;
        bsx_hit_event hit;
        bsx_death_event death;
        bsx_revive_event revive;
        bsx_key_event key;
    } data;
} bsx_live_event;

typedef struct bsx_live_inbox {
    uint32_t count, dropped;
    bsx_live_event events[BSX_LIVE_CAPACITY];
} bsx_live_inbox;

typedef struct bsx_live_widget {
    uint32_t kind, id; /* a unique, nonzero id for each interactive widget */
    float value, low, high;
    char text[BSX_OVERLAY_UI_MAX_TEXT];
} bsx_live_widget;

typedef struct bsx_live_panel {
    char title[BSX_OVERLAY_UI_MAX_TEXT];
    uint32_t count;
    bsx_live_widget widgets[BSX_OVERLAY_UI_MAX_WIDGETS];
} bsx_live_panel;

/* A sampled view, never authorization to modify the player. */
typedef struct bsx_live_world {
    uint32_t ready, has_hp, has_position, has_battle, in_battle, has_dead, dead;
    int64_t hp, max_hp;
    double position[3];
    uint32_t has_stat, stat_id;
    int64_t stat, max_stat;
} bsx_live_world;

typedef struct bsx_live_command {
    uint32_t button;
    int64_t value;
} bsx_live_command;

typedef struct bsx_live_receipt {
    uint32_t button; /* zero if no request completed on the preceding FRAME */
    bsx_result result;
} bsx_live_receipt;

typedef struct bsx_live {
    /* Inputs. The first call of a new DLL gets an empty inbox. */
    bsx_live_inbox inbox;
    uint64_t generation;
    uint32_t unavailable;
    char slot;
    bsx_live_world world;
    bsx_live_receipt receipt;
    /* Read/write. Named scalar values survive accepted swaps in this session. */
    bsx_state state;
    /* Outputs. Rebuilt on each call. An empty title hides the panel. */
    uint32_t listen;
    bsx_live_panel panel;
    bsx_live_command command;
} bsx_live;

/* One request per FRAME. Requires the matching resident binding and a fresh
 * button action in the real inbox. A duplicate request rejects the update. */
static inline void bsx_live_request(bsx_live* live, uint32_t button, int64_t value) {
    live->command.button = !button || live->command.button ? BSX_LIVE_SWAP : button;
    live->command.value = value;
}

static inline void bsx_live_copy(char* dest, const char* text) {
    size_t i = 0;
    if (text) while (i < BSX_OVERLAY_UI_MAX_TEXT && text[i]) { dest[i] = text[i]; ++i; }
    /* Leave overlong fields unterminated so the resident validator rejects them. */
    if (i < BSX_OVERLAY_UI_MAX_TEXT) dest[i] = 0;
}

static inline void bsx_live_begin(bsx_live* live, const char* title, uint32_t listen) {
    live->listen = listen;
    bsx_live_copy(live->panel.title, title);
    live->panel.count = 0;
}

static inline void bsx_live_add(bsx_live* live, uint32_t kind, uint32_t id,
                                const char* text, float value, float low, float high) {
    bsx_live_panel* p = &live->panel;
    if (p->count >= BSX_OVERLAY_UI_MAX_WIDGETS) {
        p->count = BSX_OVERLAY_UI_MAX_WIDGETS + 1;
        return;
    }
    bsx_live_widget* w = &p->widgets[p->count++];
    w->kind = kind;
    w->id = id;
    w->value = value;
    w->low = low;
    w->high = high;
    bsx_live_copy(w->text, text);
}
static inline void bsx_live_text(bsx_live* live, const char* text) {
    bsx_live_add(live, BSX_OVERLAY_UI_TEXT, 0, text, 0, 0, 0);
}
static inline void bsx_live_progress(bsx_live* live, float value, const char* text) {
    bsx_live_add(live, BSX_OVERLAY_UI_PROGRESS, 0, text, value, 0, 1);
}
static inline void bsx_live_button(bsx_live* live, uint32_t id, const char* label) {
    bsx_live_add(live, BSX_OVERLAY_UI_BUTTON, id, label, 0, 0, 0);
}
static inline void bsx_live_checkbox(bsx_live* live, uint32_t id, const char* label, int checked) {
    bsx_live_add(live, BSX_OVERLAY_UI_CHECKBOX, id, label, checked ? 1.f : 0.f, 0, 1);
}
static inline void bsx_live_slider(bsx_live* live, uint32_t id, const char* label,
                                   float low, float high, float value) {
    bsx_live_add(live, BSX_OVERLAY_UI_SLIDER, id, label, value, low, high);
}
/* Kind zero is filled with the host's status after the trial. */
static inline void bsx_live_status(bsx_live* live) {
    bsx_live_add(live, 0, 0, "", 0, 0, 0);
}

#ifdef __cplusplus
extern "C" {
#endif
/* Bind once in the resident plugin before subscribing. The handler runs on
 * FRAME only after an accepted update. Validate the argument and game state. */
typedef bsx_result (*bsx_live_handler)(int64_t value, void* user);
bsx_result bsx_reload_live_bind(uint32_t button, bsx_live_handler handler, void* user);
/* Optional second stat alongside HP. Pass a known BSX.World/1 stat ID. */
bsx_result bsx_reload_live_watch_stat(uint32_t stat_id);
/* Built-in handler. Include BSX_LIVE_WORLD in the resident allowlist. */
bsx_result bsx_reload_live_bind_heal(uint32_t button);
bsx_result bsx_reload_live_subscribe_v1(const bsx_interface*, bsx_event_fn, void*,
                                        const char*, uint32_t, uint32_t, uint32_t, uint32_t);
int bsx_reload_live_update_v1(void*, uint32_t, uint32_t, uint32_t, size_t);
#ifdef __cplusplus
}
#endif

/* Embed one bsx_live field in the model. The same export works in C and C++. */
#define BSX_RELOAD_LIVE_MODEL(Type, Revision, Field) \
    BSX_RELOAD_MODEL(Type, Revision); \
    BSX_RELOAD_ASSERT(sizeof(((Type*)0)->Field) == sizeof(bsx_live), "Expected a bsx_live field"); \
    static inline bsx_result bsx_reload_live_subscribe(const bsx_interface* api, bsx_event_fn fn, \
            void* user, const char* owner, uint32_t allowed) { \
        return bsx_reload_live_subscribe_v1(api, fn, user, owner, allowed, (Revision), \
                                             sizeof(Type), BSX_RELOAD_ALIGN(Type)); \
    } \
    static inline int bsx_reload_live_update(Type* data) { \
        return bsx_reload_live_update_v1(data, (Revision), sizeof(Type), BSX_RELOAD_ALIGN(Type), \
                                         offsetof(Type, Field)); \
    } \
    typedef Type bsx_reload_live_model
#endif
