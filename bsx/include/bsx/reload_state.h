/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
 * Inline session data. No allocator, borrowed strings or addresses cross DLLs. */
#ifndef BSX_RELOAD_STATE_H
#define BSX_RELOAD_STATE_H
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
#include <type_traits>
#endif

#define BSX_STATE_CAPACITY 48u
#define BSX_STATE_KEY_BYTES 48u
enum bsx_state_kind {
    BSX_STATE_EMPTY, BSX_STATE_INT, BSX_STATE_UINT, BSX_STATE_I64, BSX_STATE_U64,
    BSX_STATE_FLOAT, BSX_STATE_DOUBLE, BSX_STATE_BOOL
};

typedef union bsx_state_value {
    int32_t i;
    uint32_t u;
    int64_t i64;
    uint64_t u64;
    float f;
    double d;
#ifdef __cplusplus
    bool b;
#else
    _Bool b;
#endif
} bsx_state_value;

typedef struct bsx_state_entry {
    char key[BSX_STATE_KEY_BYTES];
    uint32_t kind;
    bsx_state_value value;
} bsx_state_entry;

typedef struct bsx_state {
    bsx_state_entry entries[BSX_STATE_CAPACITY];
    uint32_t failed;
    bsx_state_value discard;
#ifdef __cplusplus
    template<class T> T& get(const char* key, T initial);
    bool erase(const char* key);
#endif
} bsx_state;

/* Keep slot addresses stable during one update, even after erasing another key.
 * A failed lookup still returns writable scratch so the caller can finish.
 * LIVE rejects the entire update if failed is set. */
static inline bsx_state_entry* bsx_state_find(bsx_state* state, const char* key, uint32_t kind) {
    bsx_state_entry* empty = NULL;
    size_t n = 0;
    if (key) while (n < BSX_STATE_KEY_BYTES && key[n]) ++n;
    if (n && n < BSX_STATE_KEY_BYTES) {
        for (size_t i = 0; i < BSX_STATE_CAPACITY; ++i) {
            bsx_state_entry* e = &state->entries[i];
            if (!e->kind) {
                if (!empty) empty = e;
            } else if (memcmp(e->key, key, n + 1) == 0) {
                if (!kind || kind == e->kind) return e;
                state->failed = 1;
                return NULL;
            }
        }
        if (!kind) return NULL;
        if (empty) {
            memcpy(empty->key, key, n + 1);
            return empty;
        }
    }
    state->failed = 1;
    return NULL;
}

static inline int bsx_state_erase(bsx_state* state, const char* key) {
    bsx_state_entry* entry = bsx_state_find(state, key, BSX_STATE_EMPTY);
    if (!entry) return 0;
    memset(entry, 0, sizeof(*entry));
    return 1;
}

#define BSX_STATE_GETTER(Name, Tag, Type, Field) \
    static inline Type* bsx_state_##Name(bsx_state* state, const char* key, Type initial) { \
        bsx_state_entry* entry = bsx_state_find(state, key, Tag); \
        if (!entry) { state->discard.Field = initial; return &state->discard.Field; } \
        if (!entry->kind) { entry->kind = Tag; entry->value.Field = initial; } \
        return &entry->value.Field; \
    }
BSX_STATE_GETTER(int, BSX_STATE_INT, int32_t, i)
BSX_STATE_GETTER(uint, BSX_STATE_UINT, uint32_t, u)
BSX_STATE_GETTER(i64, BSX_STATE_I64, int64_t, i64)
BSX_STATE_GETTER(u64, BSX_STATE_U64, uint64_t, u64)
BSX_STATE_GETTER(float, BSX_STATE_FLOAT, float, f)
BSX_STATE_GETTER(double, BSX_STATE_DOUBLE, double, d)
#ifdef __cplusplus
BSX_STATE_GETTER(bool, BSX_STATE_BOOL, bool, b)

inline bool bsx_state::erase(const char* key) { return bsx_state_erase(this, key) != 0; }
template<class T> inline T& bsx_state::get(const char* key, T initial) {
    if constexpr (std::is_same_v<T, int32_t>) return *bsx_state_int(this, key, initial);
    else if constexpr (std::is_same_v<T, uint32_t>) return *bsx_state_uint(this, key, initial);
    else if constexpr (std::is_same_v<T, int64_t>) return *bsx_state_i64(this, key, initial);
    else if constexpr (std::is_same_v<T, uint64_t>) return *bsx_state_u64(this, key, initial);
    else if constexpr (std::is_same_v<T, float>) return *bsx_state_float(this, key, initial);
    else if constexpr (std::is_same_v<T, double>) return *bsx_state_double(this, key, initial);
    else if constexpr (std::is_same_v<T, bool>) return *bsx_state_bool(this, key, initial);
    else static_assert(!std::is_same_v<T, T>, "Choose a supported BSX state scalar");
}
#else
BSX_STATE_GETTER(bool, BSX_STATE_BOOL, _Bool, b)
#endif
#undef BSX_STATE_GETTER
#endif
