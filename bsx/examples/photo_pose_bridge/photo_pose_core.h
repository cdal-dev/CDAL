/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace pt {

struct Pose {
    const char* label;
    int variant;
    const char* clip_path;
};

inline constexpr int kFamilyCount = 11;

// Aligned 1:1 with lua_script/photo_studio_pose/pose_catalog.lua.
inline constexpr const char* kFamilies[kFamilyCount] = {
    "Sitting",
    "Lying down",
    "Standing",
    "Kneeling & Crouch",
    "Leaning & Wall",
    "Combat Ready",
    "Weapons & Guard",
    "Mount & Riding",
    "Social & Gesture",
    "Action & Jump",
    "Dance & Misc"
};

inline constexpr Pose kPoses[] = {
    // 0: Sitting (6 poses, aligned 1:1 with pose_manifest.json)
    {"Sitting crouch idle 1", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_sit_stand_idle_00.paa"},
    {"Meditation cross-legged", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_sit_std_meditation_ing_02.paa"},
    {"Armchair relaxed sit", 0, "character/motion/1_pc/1_phm/cd_phm_adult_00_00_sit045_armchair_std_idle_ing_00.paa"},
    {"Sitting ledge waiting", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_sit_so_std_idle_waiting_ing_00.paa"},
    {"High ledge sit", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_sit_so_std_idle_highplace_ing_00.paa"},
    {"Ground casual sit", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_std_idle_ing_00.paa"},

    // 1: Lying down (6 poses)
    {"Supine ground rest 1", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_00.paa"},
    {"Supine ground rest 2", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_01.paa"},
    {"Supine ground rest 3", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie000_std_idle_ing_02.paa"},
    {"Sleeping on left side", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_bed_sleep_std_idle_ing_l_00.paa"},
    {"Sleeping on right side", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_bed_sleep_std_idle_ing_r_00.paa"},
    {"Relaxed lie back", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lie_stand_idle_ing_00.paa"},

    // 2: Standing (6 poses; index 0 is verified in CrimsonDesert.exe .rdata)
    {"Normal stand idle 004", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_stand_idle_004.paa"},
    {"Kliff relaxed stand", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_ing_00.paa"},
    {"Kliff waiting stance", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_waiting_ing_00.paa"},
    {"Checking map stand", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_viewmap_ing_00.paa"},
    {"Heroic knowledge pose", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_std_knowledgeinfo_pose_00.paa"},
    {"Warmup stretch stand", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_warmup_ing_00.paa"},

    // 3: Kneeling & Crouch (6 poses)
    {"One-knee kneel idle", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_1knee_std_idle_ing_00.paa"},
    {"Two-knee prayer 1", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_2knee_antum_pray1_ing_00.paa"},
    {"Two-knee prayer 2", 0, "character/motion/1_pc/1_phm/02_mission/cd_phm_adult_00_00_2knee_antum_pray2_ing_00.paa"},
    {"Brazier kneeling pray", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_priest_sit000_stand_brazier_pray_ing_03.paa"},
    {"Sit prayer devotion", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_std_idle_prayer_ing_00.paa"},
    {"Fireside crouch rest", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_basic_00_00_nor_base_std_firepotrest_ing_00.paa"},

    // 4: Leaning & Wall (6 poses)
    {"Back lean against wall", 0, "character/motion/1_pc/1_phm/cd_phm_adult_00_00_lean170b_std_idle_ing_00.paa"},
    {"Forward lean 1", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_lean115f_std_idle_ing_00.paa"},
    {"Forward lean 2", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_lean115f_std_idle_ing_01.paa"},
    {"Handrail grip lean", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_00_00_nor_base_std_handrails_grip_ing_00.paa"},
    {"Handrail relaxed lean", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_basic_00_00_nor_base_std_handrailresting_ing_00.paa"},
    {"Seated wall lean back", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_lean170b_std_sit000_ing_00.paa"},

    // 5: Combat Ready (6 poses)
    {"Cold weather brace", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_cold_ing_00.paa"},
    {"Desert heat stance", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_desert_ing_00.paa"},
    {"High ledge lookout", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_highplace_ing_00.paa"},
    {"Night watch stance", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_so_std_idle_night_ing_00.paa"},
    {"Hostile stand glare", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_stand_idle_hostility_ing_01.paa"},
    {"Unarmed ready stance", 0, "character/motion/1_pc/1_phm/cd_kliff_basic_00_00_nor_std_idle_ing_01.paa"},

    // 6: Weapons & Guard (6 poses)
    {"Longsword ready stance", 0, "character/motion/1_pc/1_phm/cd_phm_longsword_01_00_normal_stand_idle_001.paa"},
    {"Longsword shield guard", 0, "character/motion/1_pc/1_phm/cd_phm_lswd_01_00_def_nor_guard_ing_00.paa"},
    {"Battleaxe idle stance", 0, "character/motion/1_pc/1_phm/cd_phm_battleaxe_01_01_normal_stand_idle_000.paa"},
    {"Bow drawn idle", 0, "character/motion/1_pc/1_phm/cd_phm_bow_01_01_normal_stand_idle_000.paa"},
    {"Spear gatekeeper rest", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_spear_00_00_nor_std_gatekeep_idle_00.paa"},
    {"Spear shoulder rest", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_spear_00_00_nor_stand_rest_ing_04.paa"},

    // 7: Mount & Riding (6 poses)
    {"Horse saddle idle 1", 0, "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_00.paa"},
    {"Horse saddle idle 2", 0, "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_01.paa"},
    {"Horse saddle idle 3", 0, "character/motion/1_pc/1_phm/00_riding/cd_phm_ride1_prh_basic_00_00_nor_std_idle_02.paa"},
    {"Mission ride idle 1", 0, "character/motion/1_pc/1_phm/02_mission/cd_seq_10_horserideidle01_phm1_ing_00.paa"},
    {"Battleboar mount idle", 0, "character/motion/1_pc/1_phm/00_riding/cd_phm_rd_battleboar_00_00_nor_std_idle_00.paa"},
    {"Canoe standing idle", 0, "character/motion/1_pc/1_phm/00_riding/cd_canoe_00_00_nor_stand_idle_00.paa"},

    // 8: Social & Gesture (6 poses)
    {"Cheer up salute", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_std_cheerup_00.paa"},
    {"Clapping applause", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_std_idle_clap_ing_00.paa"},
    {"Formal greeting bow", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_std_greeting_00.paa"},
    {"Drinking tankard", 0, "character/motion/1_pc/1_phm/cd_phm_01_00_item_alcoho_nor_std_000_drink_00.paa"},
    {"Kneeling grief / cry", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_sit000_stand_cry_ing_00.paa"},
    {"Shrine salute hold", 0, "character/motion/1_pc/1_phm/02_mission/cd_seq_quest_shrine_salute_phm1_sttloop_00.paa"},

    // 9: Action & Jump (6 poses)
    {"Victory fist pump 1", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_std_victory_00.paa"},
    {"Victory fist pump 2", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_std_victory_01.paa"},
    {"Mid-air leap freeze", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_norl_stand_jump_ing_00.paa"},
    {"Airborne freefall pose", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_nor_move_jump_fall_ing_00.paa"},
    {"Wall freeclimb grip", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_freeclimb_std_around_idle_1_00.paa"},
    {"Wolfhand magnetic jump", 0, "character/motion/1_pc/1_phm/cd_phm_basic_00_00_air_std_magnetic_wolfhand_pull_jump_ing_00.paa"},

    // 10: Dance & Misc (6 poses)
    {"Surreal folk dance", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_move_dance_surreal_ing_01.paa"},
    {"Festival dance 1", 0, "character/motion/1_pc/1_phm/02_mission/cd_seq_enc_demenisdance_000_act2_phm1_ing_00.paa"},
    {"Festival dance 2", 0, "character/motion/1_pc/1_phm/02_mission/cd_ss00074_12_dance_00_2act_phm1_ing_00.paa"},
    {"Playing war drum", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_item_drum_stand_idle_beat_ing_00.paa"},
    {"Playing panpipe flute", 0, "character/motion/1_pc/1_phm/cd_phm_00_00_item_panpipe_std_play_music_idle_00.paa"},
    {"Dramatic crazy pray", 0, "character/motion/1_pc/1_phm/01_npc/cd_phm_adult_00_00_nor_crazypray1_ing_00.paa"}
};

inline constexpr int kFamilyFirst[kFamilyCount + 1] = {
    0,   // Sitting: 6
    6,   // Lying down: 6
    12,  // Standing: 6
    18,  // Kneeling & Crouch: 6
    24,  // Leaning & Wall: 6
    30,  // Combat Ready: 6
    36,  // Weapons & Guard: 6
    42,  // Mount & Riding: 6
    48,  // Social & Gesture: 6
    54,  // Action & Jump: 6
    60,  // Dance & Misc: 6
    66
};

}  // namespace pt

namespace pg {

typedef uintptr_t (*OpenFn)(void* self);
typedef uintptr_t (*RowFn)(void* self, void* list, uintptr_t phase, void* item, uintptr_t index);
typedef uintptr_t (*ValueFn)(void* self, void* a, uintptr_t b, uintptr_t c);
typedef uintptr_t (*SliderFn)(void* self, void* slider, uintptr_t phase, float value);
typedef uintptr_t (*HandlerFn)(void* self, void* a, void* ctl, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g7, uintptr_t h8);
typedef void (*ListFn1)(void* list);
typedef void (*ListFn2)(void* list, uint32_t n);
typedef uintptr_t (*RefreshFn)(void* list);
typedef unsigned long (*ThreadFn)();
typedef void (*NoteFn)(const char* what, long a, long b, long c);
typedef uintptr_t (*LabelFn)(void* textControl, const char* text, uintptr_t zero, uintptr_t six);
typedef const char* (*StockLabelFn)(uint32_t row);
typedef void (*TurnFn)(float degreesFromStart);
typedef void (*MoveFn)(float rightMetres, float forwardMetres);
typedef void (*VoidFn)();
typedef void (*StateNotifyFn)(const char* reason);

inline constexpr float kMoveSpan = 4.0f;

// Row item layout offsets observed on build 1.0.0.3850.
inline constexpr size_t kItemScript = 0xE0;
inline constexpr size_t kScriptKind = 0xD0;
inline constexpr size_t kScriptContent = 0xC8;
inline constexpr size_t kSliderText = 0xD0;
inline constexpr size_t kCheckText = 0xC8;
inline constexpr size_t kSliderValue = 0x128;
inline constexpr size_t kSliderMax = 0x12C;
inline constexpr size_t kSliderMin = 0x130;

enum : uint32_t {
    kRowCategory = 0,
    kRowPose = 1,
    kRowExpression = 2,
    kRowLookAt = 3,
    kRowRotate = 4,
    kRowLeftRight = 5,
    kRowCloseFar = 6
};

inline constexpr uint32_t kRecipe[7] = {3, 3, 3, 3, 3, 4, 4};
inline constexpr int kLookCount = 4;
inline const char* const kLooks[kLookCount] = {"Off", "Eyes", "Head", "All"};

// 23 emotion names from 0009/character/descriptors/emotiontable.xml <EmotionList>.
inline constexpr int kEmotionCount = 23;
inline const char* const kEmotions[kEmotionCount] = {
    "normal", "happy", "Embarrassed", "anger", "uneasy", "injury", "sadness",
    "normal_V1", "normal_V5", "smug", "arrogant", "calm", "boring", "CloseEye",
    "Crowd", "Crowd_Anger", "Crowd_Happy", "Crowd_Sadness", "Get_Hit", "Worry",
    "Fear", "Rage", "Attack"
};

inline constexpr uint32_t kStockRows = 7;
inline constexpr uint32_t kPageRows[2] = {7, 7};
inline constexpr size_t kScreenList = 0x200;
inline constexpr size_t kCtlFirst = 0x160;
inline constexpr size_t kCtlLast = 0x1E8;
inline constexpr size_t kListCount = 0x100;
inline constexpr size_t kListFocus = 0x120;
inline constexpr size_t kListVisible = 0x138;
inline constexpr size_t kListScroll = 0x140;
inline constexpr size_t kListSavedFocus = 0x148;
inline constexpr size_t kSlotBuild = 0x538;
inline constexpr size_t kSlotThumbPos = 0x568;
inline constexpr size_t kSlotBarSize = 0x570;
inline constexpr size_t kSlotSetCount = 0x5A8;

struct RowState {
    void* slider;
    void* text;
    float v0, lo, hi, base, last;
    bool have;
};

struct Core {
    OpenFn origOpen, origClose;
    RowFn origRow;
    ValueFn origValue;
    SliderFn origSlider;
    HandlerFn origHandler;
    RefreshFn refresh;
    ThreadFn thread;
    NoteFn note;
    LabelFn setLabel;
    StockLabelFn stockLabel;
    TurnFn turn;
    VoidFn sessionStart;
    MoveFn move;
    StateNotifyFn onStateChanged;
    VoidFn onSelectionChanged;
    VoidFn onTransformChanged;
    VoidFn onPoseControlChanged;

    float moveRight, moveFwd;
    long moves;
    long labelsSet, labelsSkipped;
    uintptr_t photoVtable;
    uintptr_t listVtable, fnBuild, fnSetCount, fnBarSize, fnThumbPos;
    void* screen;
    bool open;
    unsigned long uiThread;
    int page;
    long lastCtl;
    RowState rows[7];
    float turnDeg;
    int look;
    int cat, pose, expr;
    bool poseActive;
    bool posePaused;
    bool allowStandaloneTransform;
    uint32_t poseStopSeq;
    long selects;
    long opens, switches, swallowed, placeholderFills, skipped, keysWhileClosed, keysOtherThread, turns;
};

inline Core g = {};

inline bool IsPhotoScreen(void* self) {
    if (!self) return false;
    if (g.photoVtable != 0 && *reinterpret_cast<const uintptr_t*>(self) != g.photoVtable) return false;
    return true;
}

inline uint32_t& U32(void* p, size_t off) {
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(p) + off);
}

inline float F32(void* p, size_t off) {
    return *reinterpret_cast<const float*>(reinterpret_cast<const char*>(p) + off);
}

inline void* GoodList(void* self) {
    void* L = self ? *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + kScreenList) : nullptr;
    if (!L) return nullptr;
    uintptr_t* vt = *reinterpret_cast<uintptr_t**>(L);
    if (!vt) return nullptr;
    if (g.listVtable != 0 && reinterpret_cast<uintptr_t>(vt) != g.listVtable) return nullptr;
    if (vt[kSlotBuild / 8] != g.fnBuild || vt[kSlotSetCount / 8] != g.fnSetCount ||
        vt[kSlotBarSize / 8] != g.fnBarSize || vt[kSlotThumbPos / 8] != g.fnThumbPos) {
        return nullptr;
    }
    return L;
}

inline void Rebuild(void* L, uint32_t rows) {
    uintptr_t* vt = *reinterpret_cast<uintptr_t**>(L);
    U32(L, kListFocus) = 0;
    U32(L, kListSavedFocus) = 0;
    U32(L, kListScroll) = 0;
    U32(L, kListVisible) = rows;
    reinterpret_cast<ListFn1>(vt[kSlotBuild / 8])(L);
    reinterpret_cast<ListFn2>(vt[kSlotSetCount / 8])(L, rows);
    reinterpret_cast<ListFn1>(vt[kSlotBarSize / 8])(L);
    reinterpret_cast<ListFn1>(vt[kSlotThumbPos / 8])(L);
    if (g.refresh) g.refresh(L);
}

inline int ClampInt(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

inline float ClampFloat(float v, float lo, float hi) {
    if (v != v) return 0.0f;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

inline int PoseCountIn(int cat) {
    const int c = ClampInt(cat, 0, pt::kFamilyCount - 1);
    return pt::kFamilyFirst[c + 1] - pt::kFamilyFirst[c];
}

inline const pt::Pose& CurrentPose() {
    const int c = ClampInt(g.cat, 0, pt::kFamilyCount - 1);
    const int count = PoseCountIn(c);
    const int p = ClampInt(g.pose, 0, count - 1);
    return pt::kPoses[pt::kFamilyFirst[c] + p];
}

inline const char* CurrentCategoryName() {
    return pt::kFamilies[ClampInt(g.cat, 0, pt::kFamilyCount - 1)];
}

inline const char* CurrentEmotionName() {
    return kEmotions[ClampInt(g.expr, 0, kEmotionCount - 1)];
}

inline const char* CurrentLookName() {
    return kLooks[ClampInt(g.look, 0, kLookCount - 1)];
}

inline void BuildLabel(uint32_t row, bool focused, char* buf, size_t n) {
    const char* m = focused ? "> " : "";
    switch (row) {
    case kRowCategory:
        std::snprintf(buf, n, "%sCategory: %s (%d/%d)", m, CurrentCategoryName(), g.cat + 1, pt::kFamilyCount);
        break;
    case kRowPose: {
        const pt::Pose& p = CurrentPose();
        const int c = PoseCountIn(g.cat);
        if (p.variant)
            std::snprintf(buf, n, "%sPose: %s %d (%d/%d)", m, p.label, p.variant, g.pose + 1, c);
        else
            std::snprintf(buf, n, "%sPose: %s (%d/%d)", m, p.label, g.pose + 1, c);
        break;
    }
    case kRowExpression:
        std::snprintf(buf, n, "%sExpression: %s (%d/%d)", m, CurrentEmotionName(), g.expr + 1, kEmotionCount);
        break;
    case kRowLookAt:
        std::snprintf(buf, n, "%sLook At Camera: %s", m, CurrentLookName());
        break;
    case kRowRotate:
        std::snprintf(buf, n, "%sRotate", m);
        break;
    case kRowLeftRight:
        std::snprintf(buf, n, "%sLeft / Right", m);
        break;
    default:
        std::snprintf(buf, n, "%sClose / Far", m);
        break;
    }
}

inline void* RowText(void* item, void** sliderOut) {
    void* script = item ? *reinterpret_cast<void**>(reinterpret_cast<char*>(item) + kItemScript) : nullptr;
    void* content = script ? *reinterpret_cast<void**>(reinterpret_cast<char*>(script) + kScriptContent) : nullptr;
    if (!content) return nullptr;
    const uint8_t kind = *reinterpret_cast<const uint8_t*>(reinterpret_cast<const char*>(script) + kScriptKind);
    if (kind == 0) {
        if (sliderOut) *sliderOut = content;
        return *reinterpret_cast<void**>(reinterpret_cast<char*>(content) + kSliderText);
    }
    if (kind == 1) {
        return *reinterpret_cast<void**>(reinterpret_cast<char*>(content) + kCheckText);
    }
    return nullptr;
}

inline void ApplyLabel(void* item, int page, uint32_t row, bool focused) {
    void* text = RowText(item, nullptr);
    if (!text || !g.setLabel) {
        ++g.labelsSkipped;
        return;
    }
    if (page == 1) {
        char b[200];
        BuildLabel(row, focused, b, sizeof(b));
        g.setLabel(text, b, 0, 6);
        ++g.labelsSet;
        return;
    }
    const char* s = g.stockLabel ? g.stockLabel(row) : nullptr;
    if (!s || !*s) {
        ++g.labelsSkipped;
        return;
    }
    if (!focused) {
        g.setLabel(text, s, 0, 6);
        ++g.labelsSet;
        return;
    }
    char buf[264];
    buf[0] = '>';
    buf[1] = ' ';
    size_t i = 0;
    while (s[i] && i < 256) {
        buf[2 + i] = s[i];
        ++i;
    }
    buf[2 + i] = 0;
    g.setLabel(text, buf, 0, 6);
    ++g.labelsSet;
}

inline void Relabel(uint32_t row, bool focused) {
    if (row >= 7) return;
    RowState& s = g.rows[row];
    if (!s.text || !g.setLabel) {
        ++g.labelsSkipped;
        return;
    }
    char b[200];
    BuildLabel(row, focused, b, sizeof(b));
    g.setLabel(s.text, b, 0, 6);
    ++g.labelsSet;
}

inline void RelabelPoseRows() {
    if (!g.open || g.page != 1) return;
    void* L = GoodList(g.screen);
    const uint32_t focus = L ? U32(L, kListFocus) : 0xFFFFFFFFu;
    Relabel(kRowCategory, focus == kRowCategory);
    Relabel(kRowPose, focus == kRowPose);
    Relabel(kRowExpression, focus == kRowExpression);
    Relabel(kRowLookAt, focus == kRowLookAt);
}

inline int Stepped(int cur, int dir, int n) {
    const int v = (cur + dir) % n;
    return v < 0 ? v + n : v;
}

inline bool apply_selection_state(int cat, int pose, int expr, int look, bool relabel_ui) {
    const int nc = ClampInt(cat, 0, pt::kFamilyCount - 1);
    const int np = ClampInt(pose, 0, PoseCountIn(nc) - 1);
    const int ne = ClampInt(expr, 0, kEmotionCount - 1);
    const int nl = ClampInt(look, 0, kLookCount - 1);
    const bool changed = (nc != g.cat) || (np != g.pose) || (ne != g.expr) || (nl != g.look);
    g.cat = nc;
    g.pose = np;
    g.expr = ne;
    g.look = nl;
    if (changed) ++g.selects;
    if (relabel_ui) RelabelPoseRows();
    if (changed && g.onSelectionChanged) g.onSelectionChanged();
    if (changed && g.onStateChanged) g.onStateChanged("selection");
    return changed;
}

inline bool apply_pose_control_state(bool active, bool paused, bool stop_now) {
    bool changed = false;
    if (stop_now) {
        if (g.poseActive || g.posePaused) changed = true;
        g.poseActive = false;
        g.posePaused = false;
        ++g.poseStopSeq;
    } else {
        if (g.poseActive != active || g.posePaused != paused) changed = true;
        g.poseActive = active;
        g.posePaused = paused;
    }
    if (changed || stop_now) {
        if (g.onPoseControlChanged) g.onPoseControlChanged();
        if (g.onStateChanged) g.onStateChanged(stop_now ? "pose_stop" : "pose_control");
    }
    return changed || stop_now;
}

inline bool apply_transform_state(float yaw_deg, float right_m, float forward_m) {
    const float ny = ClampFloat(yaw_deg, -360.0f, 360.0f);
    const float nr = ClampFloat(right_m, -kMoveSpan, kMoveSpan);
    const float nf = ClampFloat(forward_m, -kMoveSpan, kMoveSpan);
    const bool yaw_changed = std::fabs(ny - g.turnDeg) > 1e-4f;
    const bool move_changed = std::fabs(nr - g.moveRight) > 1e-4f || std::fabs(nf - g.moveFwd) > 1e-4f;
    g.turnDeg = ny;
    g.moveRight = nr;
    g.moveFwd = nf;
    if (g.open || g.allowStandaloneTransform) {
        if (yaw_changed && g.turn) {
            ++g.turns;
            g.turn(g.turnDeg);
        }
        if (move_changed && g.move) {
            ++g.moves;
            g.move(g.moveRight, g.moveFwd);
        }
    }
    if ((yaw_changed || move_changed) && g.onTransformChanged) g.onTransformChanged();
    if ((yaw_changed || move_changed) && g.onStateChanged) g.onStateChanged("transform");
    return yaw_changed || move_changed;
}

inline void reset_pose_state() {
    g.cat = 0;
    g.pose = 0;
    g.expr = 0;
    g.look = 0;
    const bool had_pose = g.poseActive || g.posePaused;
    g.poseActive = false;
    g.posePaused = false;
    if (had_pose) ++g.poseStopSeq;
    const bool had_turn = g.turnDeg != 0.0f;
    const bool had_move = (g.moveRight != 0.0f || g.moveFwd != 0.0f);
    g.turnDeg = 0.0f;
    g.moveRight = 0.0f;
    g.moveFwd = 0.0f;
    if (g.open || g.allowStandaloneTransform) {
        if (had_turn && g.turn) {
            ++g.turns;
            g.turn(0.0f);
        }
        if (had_move && g.move) {
            ++g.moves;
            g.move(0.0f, 0.0f);
        }
        if (g.open) RelabelPoseRows();
    }
    if (g.onPoseControlChanged) g.onPoseControlChanged();
    if (g.onSelectionChanged) g.onSelectionChanged();
    if (g.onTransformChanged) g.onTransformChanged();
    if (g.onStateChanged) g.onStateChanged("reset");
}

inline uintptr_t OpenWrapper(void* self) {
    if (!IsPhotoScreen(self)) return g.origOpen(self);
    void* L = GoodList(self);
    if (L) U32(L, kListVisible) = kStockRows;
    g.page = 0;
    g.lastCtl = -2;
    g.turnDeg = 0.0f;
    g.moveRight = 0.0f;
    g.moveFwd = 0.0f;
    for (auto& r : g.rows) r = {};
    g.screen = self;
    if (g.sessionStart) g.sessionStart();
    const uintptr_t r = g.origOpen(self);
    ++g.opens;
    g.uiThread = g.thread ? g.thread() : 0;
    g.open = true;
    if (g.note) {
        if (L)
            g.note("open", static_cast<long>(U32(L, kListCount)), static_cast<long>(U32(L, kListVisible)),
                   static_cast<long>(g.uiThread));
        else {
            ++g.skipped;
            g.note("open-other-list", 0, 0, 0);
        }
    }
    if (g.onStateChanged) g.onStateChanged("open");
    return r;
}

inline uintptr_t CloseWrapper(void* self) {
    if (!IsPhotoScreen(self)) return g.origClose(self);
    if (self == g.screen) {
        g.open = false;
        void* L = GoodList(self);
        if (L && g.page != 0) U32(L, kListVisible) = kStockRows;
        if (g.turnDeg != 0.0f && g.turn) g.turn(0.0f);
        if ((g.moveRight != 0.0f || g.moveFwd != 0.0f) && g.move) g.move(0.0f, 0.0f);
        g.turnDeg = 0.0f;
        g.moveRight = 0.0f;
        g.moveFwd = 0.0f;
        g.page = 0;
        if (g.poseActive || g.posePaused) {
            g.poseActive = false;
            g.posePaused = false;
            ++g.poseStopSeq;
        }
        for (auto& r : g.rows) r = {};
        if (g.note) g.note("close", 0, 0, 0);
        if (g.onPoseControlChanged) g.onPoseControlChanged();
        if (g.onStateChanged) g.onStateChanged("close");
    }
    return g.origClose(self);
}

inline bool KeyPress() {
    if (!g.open || !g.screen) {
        ++g.keysWhileClosed;
        return false;
    }
    if (g.thread && g.thread() != g.uiThread) {
        if (++g.keysOtherThread == 1 && g.note) {
            g.note("key-other-thread", static_cast<long>(g.thread()), static_cast<long>(g.uiThread), 0);
        }
        return false;
    }
    void* L = GoodList(g.screen);
    if (!L) {
        ++g.skipped;
        return false;
    }
    g.page ^= 1;
    for (auto& r : g.rows) r = {};
    Rebuild(L, kPageRows[g.page]);
    ++g.switches;
    if (g.note) g.note("page", g.page, static_cast<long>(U32(L, kListCount)), 0);
    if (g.onStateChanged) g.onStateChanged("page");
    return true;
}

inline uintptr_t HandlerWrapper(void* self, void* a, void* ctl, uintptr_t d, uintptr_t e, uintptr_t f, uintptr_t g7, uintptr_t h8) {
    const uintptr_t r = g.origHandler(self, a, ctl, d, e, f, g7, h8);
    if (!IsPhotoScreen(self) || self != g.screen) return r;
    long which = -1;
    if (ctl) {
        for (size_t off = kCtlFirst; off <= kCtlLast; off += 8) {
            if (*reinterpret_cast<void**>(reinterpret_cast<char*>(self) + off) == ctl) {
                which = static_cast<long>(off);
                break;
            }
        }
    }
    if (which != g.lastCtl) {
        g.lastCtl = which;
        void* L = GoodList(self);
        if (g.note) g.note("control", which, static_cast<long>(static_cast<uint8_t>(d)), L ? static_cast<long>(U32(L, kListFocus)) : -1);
    }
    return r;
}

inline uintptr_t RowWrapper(void* self, void* list, uintptr_t phase, void* item, uintptr_t index) {
    if (!IsPhotoScreen(self)) return g.origRow(self, list, phase, item, index);
    const bool ours = self && self == g.screen && list &&
                      list == *reinterpret_cast<void**>(reinterpret_cast<char*>(self) + kScreenList);
    const uint8_t ph = static_cast<uint8_t>(phase);
    const uint32_t row = static_cast<uint32_t>(index);
    if (ph != 0 && g.page == 1 && g.note) g.note("focus", static_cast<long>(ph), static_cast<long>(row), g.page);
    if (!ours || row >= kPageRows[g.page]) return g.origRow(self, list, phase, item, index);
    if (g.page == 1 && ph == 0) {
        ++g.placeholderFills;
        const uintptr_t r = g.origRow(self, list, phase, item, kRecipe[row]);
        ApplyLabel(item, 1, row, U32(list, kListFocus) == row);
        void* slider = nullptr;
        RowState& s = g.rows[row];
        s = {};
        s.text = RowText(item, &slider);
        if (slider) {
            s.slider = slider;
            s.v0 = s.last = F32(slider, kSliderValue);
            s.lo = F32(slider, kSliderMin);
            s.hi = F32(slider, kSliderMax);
            s.base = row == kRowRotate    ? g.turnDeg
                   : row == kRowLeftRight ? g.moveRight
                   : row == kRowCloseFar  ? g.moveFwd
                                          : 0.0f;
            s.have = (s.v0 == s.v0) && (s.hi - s.lo > 1e-6f) && (s.hi - s.lo < 1e9f);
            if (g.note) {
                g.note("slider", static_cast<long>(row), static_cast<long>(s.v0 * 1000.0f), s.have ? 1 : 0);
                g.note("range", static_cast<long>(row), static_cast<long>(s.lo * 1000.0f), static_cast<long>(s.hi * 1000.0f));
            }
        }
        return r;
    }
    const uintptr_t r = g.origRow(self, list, phase, item, index);
    if (ph == 0) {
        if (U32(list, kListFocus) == row) ApplyLabel(item, 0, row, true);
    } else if (ph == 1) {
        ApplyLabel(item, g.page, row, true);
    } else if (ph == 2) {
        ApplyLabel(item, g.page, row, false);
    }
    return r;
}

inline uintptr_t ValueWrapper(void* self, void* a, uintptr_t b, uintptr_t c) {
    if (!IsPhotoScreen(self)) return g.origValue(self, a, b, c);
    if (g.page == 1 && self == g.screen) {
        ++g.swallowed;
        return 0;
    }
    return g.origValue(self, a, b, c);
}

inline uintptr_t SliderWrapper(void* self, void* slider, uintptr_t phase, float value) {
    if (!IsPhotoScreen(self) || g.page != 1 || self != g.screen) {
        return g.origSlider(self, slider, phase, value);
    }
    ++g.swallowed;
    if (static_cast<uint8_t>(phase) != 2 || !slider) return 0;
    int row = -1;
    for (int i = 0; i < 7; ++i) {
        if (g.rows[i].have && g.rows[i].slider == slider) {
            row = i;
            break;
        }
    }
    if (row < 0 || value != value) return 0;
    RowState& s = g.rows[row];
    const int dir = value > s.last ? 1 : value < s.last ? -1 : 0;
    s.last = value;
    const float frac = (value - s.v0) / (s.hi - s.lo);
    if (row <= static_cast<int>(kRowLookAt) && dir == 0) return 0;

    bool sel_changed = false;
    bool xform_changed = false;
    switch (row) {
    case kRowCategory:
        g.cat = Stepped(g.cat, dir, pt::kFamilyCount);
        g.pose = 0;
        g.poseActive = true;
        ++g.selects;
        if (g.note) g.note("select", row, g.cat, 0);
        Relabel(row, true);
        Relabel(kRowPose, false);
        sel_changed = true;
        break;
    case kRowPose:
        g.pose = Stepped(g.pose, dir, PoseCountIn(g.cat));
        g.poseActive = true;
        ++g.selects;
        if (g.note) g.note("select", row, g.pose, g.cat);
        Relabel(row, true);
        sel_changed = true;
        break;
    case kRowExpression:
        g.expr = Stepped(g.expr, dir, kEmotionCount);
        ++g.selects;
        if (g.note) g.note("select", row, g.expr, 0);
        Relabel(row, true);
        sel_changed = true;
        break;
    case kRowLookAt:
        g.look = Stepped(g.look, dir, kLookCount);
        ++g.selects;
        if (g.note) g.note("select", row, g.look, 0);
        Relabel(row, true);
        sel_changed = true;
        break;
    case kRowRotate:
        if (g.turn) {
            const float deg = s.base + frac * 360.0f;
            g.turnDeg = deg;
            ++g.turns;
            g.turn(deg);
            xform_changed = true;
        }
        break;
    case kRowLeftRight:
    case kRowCloseFar:
        if (g.move) {
            (row == static_cast<int>(kRowLeftRight) ? g.moveRight : g.moveFwd) = s.base + frac * kMoveSpan;
            ++g.moves;
            g.move(g.moveRight, g.moveFwd);
            xform_changed = true;
        }
        break;
    default:
        break;
    }

    if (sel_changed && g.onSelectionChanged) g.onSelectionChanged();
    if (xform_changed && g.onTransformChanged) g.onTransformChanged();
    if ((sel_changed || xform_changed) && g.onStateChanged) g.onStateChanged("slider");
    return 0;
}

}  // namespace pg

namespace pb4 {

inline constexpr int kBoneSlotCount = 19;
inline constexpr float kDegToRad = 0.017453292519943295f;
inline constexpr float kRadToDeg = 57.29577951308232f;

struct BoneSlotSpec {
    const char* display;
    int parent_slot;
    const char* primary_name;
    const char* fallback_name;
};

inline constexpr BoneSlotSpec kBoneSlots[kBoneSlotCount] = {
    {"Pelvis",     -1, "Bip01 Pelvis",     nullptr},
    {"Spine",       0, "Bip01 Spine",      nullptr},
    {"Chest",       1, "Bip01 Spine1",     "Bip01 Spine2"},
    {"Neck",        2, "Bip01 Neck1",      "Bip01 Neck"},
    {"Head",        3, "Bip01 Head",       nullptr},
    {"L Clavicle",  2, "Bip01 L Clavicle", nullptr},
    {"L UpperArm",  5, "Bip01 L UpperArm", nullptr},
    {"L Forearm",   6, "Bip01 L Forearm",  nullptr},
    {"L Hand",      7, "Bip01 L Hand",     nullptr},
    {"R Clavicle",  2, "Bip01 R Clavicle", nullptr},
    {"R UpperArm",  9, "Bip01 R UpperArm", nullptr},
    {"R Forearm",  10, "Bip01 R Forearm",  nullptr},
    {"R Hand",     11, "Bip01 R Hand",     nullptr},
    {"L Thigh",     0, "Bip01 L Thigh",    nullptr},
    {"L Calf",     13, "Bip01 L Calf",     nullptr},
    {"L Foot",     14, "Bip01 L Foot",     nullptr},
    {"R Thigh",     0, "Bip01 R Thigh",    nullptr},
    {"R Calf",     16, "Bip01 R Calf",     nullptr},
    {"R Foot",     17, "Bip01 R Foot",     nullptr},
};

struct Vec3 {
    float x, y, z;
};

struct Quat {
    float x, y, z, w;
};

struct Mat44 {
    float m[4][4];
};

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline Vec3 vec3_add(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 vec3_sub(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vec3 vec3_scale(const Vec3& a, float s) {
    return {a.x * s, a.y * s, a.z * s};
}

inline float vec3_dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 vec3_cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline float vec3_len(const Vec3& v) {
    return std::sqrt(vec3_dot(v, v));
}

inline Vec3 vec3_normalize(const Vec3& v, const Vec3& fallback = {0.0f, 0.0f, 1.0f}) {
    const float len = vec3_len(v);
    if (!(len > 1e-6f) || !std::isfinite(len)) return fallback;
    const float inv = 1.0f / len;
    return {v.x * inv, v.y * inv, v.z * inv};
}

inline Mat44 mat44_identity() {
    Mat44 r{};
    r.m[0][0] = 1.0f;
    r.m[1][1] = 1.0f;
    r.m[2][2] = 1.0f;
    r.m[3][3] = 1.0f;
    return r;
}

// Row-major row-vector matrix product: C = A * B.
inline Mat44 mat44_mul(const Mat44& a, const Mat44& b) {
    Mat44 c{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            c.m[i][j] = a.m[i][0] * b.m[0][j] +
                        a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j] +
                        a.m[i][3] * b.m[3][j];
        }
    }
    return c;
}

// Transforms a direction by M's upper 3x3 using row-vector convention: v * M.
inline Vec3 mat44_transform_dir(const Mat44& m, const Vec3& v) {
    return {
        v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0],
        v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1],
        v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2],
    };
}

inline Quat quat_identity() {
    return {0.0f, 0.0f, 0.0f, 1.0f};
}

inline Quat quat_normalize(const Quat& q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (!(n > 1e-6f) || !std::isfinite(n)) return quat_identity();
    const float inv = 1.0f / n;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

inline Quat quat_slerp(const Quat& a_in, const Quat& b_in, float t_in) {
    const float t = clampf(t_in, 0.0f, 1.0f);
    Quat a = quat_normalize(a_in);
    Quat b = quat_normalize(b_in);
    float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0f) {
        b = {-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    if (dot > 0.9995f) {
        return quat_normalize({
            a.x + (b.x - a.x) * t,
            a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t,
            a.w + (b.w - a.w) * t,
        });
    }
    const float theta_0 = std::acos(clampf(dot, -1.0f, 1.0f));
    const float sin_0 = std::sin(theta_0);
    if (!(sin_0 > 1e-6f)) return a;
    const float theta = theta_0 * t;
    const float s0 = std::sin(theta_0 - theta) / sin_0;
    const float s1 = std::sin(theta) / sin_0;
    return {
        a.x * s0 + b.x * s1,
        a.y * s0 + b.y * s1,
        a.z * s0 + b.z * s1,
        a.w * s0 + b.w * s1,
    };
}

inline Quat quat_from_to(const Vec3& u_in, const Vec3& v_in) {
    const Vec3 u = vec3_normalize(u_in);
    const Vec3 v = vec3_normalize(v_in);
    const float d = clampf(vec3_dot(u, v), -1.0f, 1.0f);
    if (d > 0.99999f) return quat_identity();
    if (d < -0.99999f) {
        Vec3 perp = vec3_cross({1.0f, 0.0f, 0.0f}, u);
        if (vec3_len(perp) < 1e-3f) perp = vec3_cross({0.0f, 1.0f, 0.0f}, u);
        perp = vec3_normalize(perp);
        return {perp.x, perp.y, perp.z, 0.0f};
    }
    const Vec3 c = vec3_cross(u, v);
    return quat_normalize({c.x, c.y, c.z, 1.0f + d});
}

// Converts quaternion to row-vector 3x3 matrix R such that v' = v * R.
inline void quat_to_mat3x3(const Quat& q_in, float out[3][3]) {
    const Quat q = quat_normalize(q_in);
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float xw = q.x * q.w;
    const float yw = q.y * q.w;
    const float zw = q.z * q.w;

    out[0][0] = 1.0f - 2.0f * (yy + zz);
    out[0][1] = 2.0f * (xy + zw);
    out[0][2] = 2.0f * (xz - yw);

    out[1][0] = 2.0f * (xy - zw);
    out[1][1] = 1.0f - 2.0f * (xx + zz);
    out[1][2] = 2.0f * (yz + xw);

    out[2][0] = 2.0f * (xz + yw);
    out[2][1] = 2.0f * (yz - xw);
    out[2][2] = 1.0f - 2.0f * (xx + yy);
}

// Row-vector 3x3 rotation R = Rz(roll) * Ry(yaw) * Rx(pitch).
inline void euler_deg_to_mat3x3(float pitch_deg, float yaw_deg, float roll_deg, float out[3][3]) {
    const float px = pitch_deg * kDegToRad;
    const float py = yaw_deg * kDegToRad;
    const float pz = roll_deg * kDegToRad;

    const float cx = std::cos(px), sx = std::sin(px);
    const float cy = std::cos(py), sy = std::sin(py);
    const float cz = std::cos(pz), sz = std::sin(pz);

    const float rx[3][3] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, cx, sx},
        {0.0f, -sx, cx},
    };
    const float ry[3][3] = {
        {cy, 0.0f, -sy},
        {0.0f, 1.0f, 0.0f},
        {sy, 0.0f, cy},
    };
    const float rz[3][3] = {
        {cz, sz, 0.0f},
        {-sz, cz, 0.0f},
        {0.0f, 0.0f, 1.0f},
    };

    float zy[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            zy[i][j] = rz[i][0] * ry[0][j] + rz[i][1] * ry[1][j] + rz[i][2] * ry[2][j];
        }
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            out[i][j] = zy[i][0] * rx[0][j] + zy[i][1] * rx[1][j] + zy[i][2] * rx[2][j];
        }
    }
}

// Pre-multiplies local bone matrix upper 3x3 by R: M_new = R * M_old, keeping row 3 intact.
inline void apply_local_prerot_3x3(Mat44& local_mat, const float r[3][3]) {
    float orig[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) orig[i][j] = local_mat.m[i][j];
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            local_mat.m[i][j] = r[i][0] * orig[0][j] + r[i][1] * orig[1][j] + r[i][2] * orig[2][j];
        }
    }
}

// Converts a world-space delta rotation R_world_delta into bone-local space via
// R_local = R_bw * R_world_delta * transpose(R_bw), then pre-multiplies local_mat.
inline void apply_world_delta_to_local(Mat44& local_mat, const Mat44& world_mat, const float r_world[3][3]) {
    float bw[3][3]{};
    for (int i = 0; i < 3; ++i) {
        const Vec3 row = vec3_normalize({world_mat.m[i][0], world_mat.m[i][1], world_mat.m[i][2]},
                                        i == 0 ? Vec3{1.0f, 0.0f, 0.0f}
                                               : (i == 1 ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f}));
        bw[i][0] = row.x;
        bw[i][1] = row.y;
        bw[i][2] = row.z;
    }
    float tmp[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            tmp[i][j] = bw[i][0] * r_world[0][j] + bw[i][1] * r_world[1][j] + bw[i][2] * r_world[2][j];
        }
    }
    float r_local[3][3]{};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            r_local[i][j] = tmp[i][0] * bw[j][0] + tmp[i][1] * bw[j][1] + tmp[i][2] * bw[j][2];
        }
    }
    apply_local_prerot_3x3(local_mat, r_local);
}

inline bool should_restart_pose_playback(bool was_active, bool now_active, bool sel_changed, bool override_active) {
    if (!now_active) return false;
    return sel_changed || !was_active || !override_active;
}

inline float clamp_scrub_time(float norm, float duration) {
    if (!(duration > 0.0f) || !std::isfinite(duration)) return 0.0f;
    return clampf(norm, 0.0f, 1.0f) * duration;
}

inline bool should_accept_lua_sync(uint64_t seq, const char* session_id,
                                   uint64_t& ack_seq, std::string& last_session_id,
                                   bool& out_new_session) {
    out_new_session = false;
    if (seq == 0) return false;
    const std::string sid = session_id ? session_id : "";
    if ((!sid.empty() && sid != last_session_id) || (seq < ack_seq)) {
        out_new_session = true;
        last_session_id = sid;
        ack_seq = 0;
        return true;
    }
    if (seq <= ack_seq) return false;
    return true;
}

struct LuaBonesState {
    bool gizmo_active = false;
    bool anatomical_limits = true;
    int selected_slot = 4;
    float root_off[3] = {0.0f, 0.0f, 0.0f};
    float pyr_deg[kBoneSlotCount][3] = {};
    struct IkTarget {
        bool active = false;
        Vec3 world_pos{};
    };
    IkTarget ik[5] = {};
    uint64_t seq = 0;
    bool has_seq = false;

    bool has_any_override() const {
        if (std::fabs(root_off[0]) > 1e-4f || std::fabs(root_off[1]) > 1e-4f || std::fabs(root_off[2]) > 1e-4f) {
            return true;
        }
        for (int i = 0; i < kBoneSlotCount; ++i) {
            if (std::fabs(pyr_deg[i][0]) > 1e-3f ||
                std::fabs(pyr_deg[i][1]) > 1e-3f ||
                std::fabs(pyr_deg[i][2]) > 1e-3f) {
                return true;
            }
        }
        for (int c = 0; c < 5; ++c) {
            if (ik[c].active) return true;
        }
        return false;
    }
};

inline constexpr int kIkChainCount = 5;
using IkTarget = LuaBonesState::IkTarget;

struct BoneAngleLimits {
    float min_p;
    float max_p;
    float min_y;
    float max_y;
    float min_r;
    float max_r;
};

// Biological joint limits aligned to kBoneSlots[0..18].
inline constexpr BoneAngleLimits kBoneAnatomicalLimits[kBoneSlotCount] = {
    {-90.0f,  90.0f, -180.0f, 180.0f,  -90.0f,  90.0f},  // 0: Pelvis
    {-45.0f,  45.0f,  -45.0f,  45.0f,  -35.0f,  35.0f},  // 1: Spine
    {-45.0f,  45.0f,  -45.0f,  45.0f,  -35.0f,  35.0f},  // 2: Chest (Spine1)
    {-45.0f,  45.0f,  -60.0f,  60.0f,  -35.0f,  35.0f},  // 3: Neck
    {-60.0f,  60.0f,  -75.0f,  75.0f,  -40.0f,  40.0f},  // 4: Head
    {-30.0f,  30.0f,  -35.0f,  35.0f,  -25.0f,  25.0f},  // 5: L Clavicle
    {-150.0f, 150.0f, -130.0f, 130.0f, -120.0f, 120.0f}, // 6: L UpperArm
    {-135.0f, 135.0f,  -45.0f,  45.0f,  -90.0f,  90.0f}, // 7: L Forearm
    {-80.0f,  80.0f,  -45.0f,  45.0f,  -55.0f,  55.0f},  // 8: L Hand
    {-30.0f,  30.0f,  -35.0f,  35.0f,  -25.0f,  25.0f},  // 9: R Clavicle
    {-150.0f, 150.0f, -130.0f, 130.0f, -120.0f, 120.0f}, // 10: R UpperArm
    {-135.0f, 135.0f,  -45.0f,  45.0f,  -90.0f,  90.0f}, // 11: R Forearm
    {-80.0f,  80.0f,  -45.0f,  45.0f,  -55.0f,  55.0f},  // 12: R Hand
    {-120.0f, 120.0f,  -65.0f,  65.0f,  -55.0f,  55.0f}, // 13: L Thigh
    {-135.0f, 135.0f,  -20.0f,  20.0f,  -20.0f,  20.0f}, // 14: L Calf
    {-55.0f,  55.0f,  -35.0f,  35.0f,  -35.0f,  35.0f},  // 15: L Foot
    {-120.0f, 120.0f,  -65.0f,  65.0f,  -55.0f,  55.0f}, // 16: R Thigh
    {-135.0f, 135.0f,  -20.0f,  20.0f,  -20.0f,  20.0f}, // 17: R Calf
    {-55.0f,  55.0f,  -35.0f,  35.0f,  -35.0f,  35.0f},  // 18: R Foot
};

inline void clamp_bone_pyr_anatomical(int slot, float pyr[3]) {
    if (!pyr || slot < 0 || slot >= kBoneSlotCount) return;
    const auto& lim = kBoneAnatomicalLimits[slot];
    pyr[0] = clampf(pyr[0], lim.min_p, lim.max_p);
    pyr[1] = clampf(pyr[1], lim.min_y, lim.max_y);
    pyr[2] = clampf(pyr[2], lim.min_r, lim.max_r);
}

struct IkCommand {
    enum Kind { None, Set, ClearOne, ClearAll } kind = None;
    int chain = -1;
    Vec3 pos{};
    uint32_t seq = 0;
};

inline bool parse_float_triplet(const char* val, float out[3], float lo, float hi) {
    if (!val || !*val) return false;
    char* end = nullptr;
    const float a = std::strtof(val, &end);
    if (end == val) return false;
    while (*end == ' ' || *end == '\t' || *end == ',') ++end;
    char* end2 = nullptr;
    const float b = std::strtof(end, &end2);
    if (end2 == end) return false;
    while (*end2 == ' ' || *end2 == '\t' || *end2 == ',') ++end2;
    char* end3 = nullptr;
    const float c = std::strtof(end2, &end3);
    if (end3 == end2) return false;
    out[0] = clampf(std::isfinite(a) ? a : 0.0f, lo, hi);
    out[1] = clampf(std::isfinite(b) ? b : 0.0f, lo, hi);
    out[2] = clampf(std::isfinite(c) ? c : 0.0f, lo, hi);
    return true;
}

inline void parse_lua_bones_ini(const char* text, size_t len, LuaBonesState& out) {
    if (!text || len == 0) return;
    bool in_section = false;
    bool reset_all = false;
    size_t pos = 0;

    auto trim = [](const char* s, size_t n, char* dst, size_t cap) {
        size_t a = 0;
        while (a < n && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) ++a;
        size_t b = n;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
        const size_t copy_n = (std::min)(b - a, cap - 1);
        if (copy_n > 0) std::memcpy(dst, s + a, copy_n);
        dst[copy_n] = '\0';
        return copy_n;
    };

    while (pos < len) {
        size_t nl = pos;
        while (nl < len && text[nl] != '\n') ++nl;
        char line[256];
        const size_t l = trim(text + pos, nl - pos, line, sizeof(line));
        pos = nl + 1;
        if (l == 0 || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[' && line[l - 1] == ']') {
            in_section = (std::strcmp(line, "[BoneGizmo]") == 0);
            continue;
        }
        if (!in_section) continue;
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char key[64], val[192];
        trim(line, static_cast<size_t>(eq - line), key, sizeof(key));
        trim(eq + 1, std::strlen(eq + 1), val, sizeof(val));

        if (std::strcmp(key, "GizmoActive") == 0) {
            out.gizmo_active = (std::atoi(val) != 0);
        } else if (std::strcmp(key, "AnatomicalLimits") == 0) {
            out.anatomical_limits = (std::atoi(val) != 0);
        } else if (std::strcmp(key, "SelectedSlot") == 0) {
            out.selected_slot = clampi(std::atoi(val), 0, kBoneSlotCount - 1);
        } else if (std::strcmp(key, "RootOffX") == 0) {
            out.root_off[0] = clampf(std::strtof(val, nullptr), -1.5f, 1.5f);
        } else if (std::strcmp(key, "RootOffY") == 0) {
            out.root_off[1] = clampf(std::strtof(val, nullptr), -1.5f, 1.5f);
        } else if (std::strcmp(key, "RootOffZ") == 0) {
            out.root_off[2] = clampf(std::strtof(val, nullptr), -1.5f, 1.5f);
        } else if (std::strcmp(key, "ResetAll") == 0) {
            reset_all = (std::atoi(val) != 0);
        } else if (std::strcmp(key, "Seq") == 0) {
            out.seq = std::strtoull(val, nullptr, 10);
            out.has_seq = true;
        } else if (key[0] == 'I' && key[1] == 'K' && key[2] >= '0' && key[2] <= '4' && key[3] == '\0') {
            const int chain = key[2] - '0';
            char* end1 = nullptr;
            const long act = std::strtol(val, &end1, 10);
            if (end1 != val) {
                while (*end1 == ' ' || *end1 == '\t' || *end1 == ',') ++end1;
                float xyz[3]{};
                if (act != 0 && parse_float_triplet(end1, xyz, -100000.0f, 100000.0f)) {
                    out.ik[chain].active = true;
                    out.ik[chain].world_pos = {xyz[0], xyz[1], xyz[2]};
                } else if (act == 0) {
                    out.ik[chain].active = false;
                }
            }
        } else if (key[0] == 'B' && key[1] >= '0' && key[1] <= '9') {
            char* endp = nullptr;
            const long slot = std::strtol(key + 1, &endp, 10);
            if (endp != key + 1 && *endp == '\0' && slot >= 0 && slot < kBoneSlotCount) {
                float pyr[3]{};
                if (parse_float_triplet(val, pyr, -180.0f, 180.0f)) {
                    out.pyr_deg[slot][0] = pyr[0];
                    out.pyr_deg[slot][1] = pyr[1];
                    out.pyr_deg[slot][2] = pyr[2];
                }
            }
        }
    }

    if (reset_all) {
        out.root_off[0] = 0.0f;
        out.root_off[1] = 0.0f;
        out.root_off[2] = 0.0f;
        for (int i = 0; i < kBoneSlotCount; ++i) {
            out.pyr_deg[i][0] = 0.0f;
            out.pyr_deg[i][1] = 0.0f;
            out.pyr_deg[i][2] = 0.0f;
        }
        for (int c = 0; c < kIkChainCount; ++c) {
            out.ik[c].active = false;
        }
    }
}

inline int format_bridge_bones_ini(char* buf, size_t cap, uint32_t resolved_count, int selected_slot,
                                   const Vec3 positions[kBoneSlotCount], const Vec3& sel_x,
                                   const Vec3& sel_y, const Vec3& sel_z, uint64_t seq) {
    if (!buf || cap == 0) return -1;
    int off = std::snprintf(buf, cap, "[BoneWorld]\r\nResolvedCount=%u\r\nSelectedSlot=%d\r\n",
                            resolved_count, clampi(selected_slot, 0, kBoneSlotCount - 1));
    if (off <= 0 || static_cast<size_t>(off) >= cap) return -1;
    for (int i = 0; i < kBoneSlotCount; ++i) {
        const int n = std::snprintf(buf + off, cap - static_cast<size_t>(off),
                                    "P%d=%.4f,%.4f,%.4f\r\n",
                                    i, positions[i].x, positions[i].y, positions[i].z);
        if (n <= 0 || static_cast<size_t>(off + n) >= cap) return -1;
        off += n;
    }
    const int tail = std::snprintf(
        buf + off, cap - static_cast<size_t>(off),
        "SelAxisX=%.5f,%.5f,%.5f\r\nSelAxisY=%.5f,%.5f,%.5f\r\nSelAxisZ=%.5f,%.5f,%.5f\r\nSeq=%llu\r\n",
        sel_x.x, sel_x.y, sel_x.z,
        sel_y.x, sel_y.y, sel_y.z,
        sel_z.x, sel_z.y, sel_z.z,
        static_cast<unsigned long long>(seq));
    if (tail <= 0 || static_cast<size_t>(off + tail) >= cap) return -1;
    return off + tail;
}

inline float scrub_end_limit(float dur) {
    return (dur > 0.0f) ? (std::max)(0.0f, dur - 0.002f) : 0.0f;
}

inline bool is_valid_anim_track_payload(uint32_t track_count, uint32_t payload_bytes) {
    return track_count > 0 || payload_bytes > 0;
}

inline Vec3 wind_dir_to_vec3(float dir_deg, float speed, float lift) {
    const float rad = dir_deg * (3.14159265358979323846f / 180.0f);
    const float spd = clampf(std::isfinite(speed) ? speed : 0.0f, 0.0f, 50.0f);
    const float lft = clampf(std::isfinite(lift) ? lift : 0.0f, -20.0f, 20.0f);
    return Vec3{std::cos(rad) * spd, lft, std::sin(rad) * spd};
}

struct BoneWorldData {
    uint32_t resolved_count = 0;
    int selected_slot = 4;
    Vec3 positions[kBoneSlotCount]{};
    Vec3 sel_x{1.0f, 0.0f, 0.0f};
    Vec3 sel_y{0.0f, 1.0f, 0.0f};
    Vec3 sel_z{0.0f, 0.0f, 1.0f};
};

inline bool bone_world_changed(const BoneWorldData& a, const BoneWorldData& b, float eps = 0.001f) {
    if (a.resolved_count != b.resolved_count || a.selected_slot != b.selected_slot) {
        return true;
    }
    auto vec_diff = [eps](const Vec3& u, const Vec3& v) {
        return std::fabs(u.x - v.x) > eps ||
               std::fabs(u.y - v.y) > eps ||
               std::fabs(u.z - v.z) > eps;
    };
    if (vec_diff(a.sel_x, b.sel_x) || vec_diff(a.sel_y, b.sel_y) || vec_diff(a.sel_z, b.sel_z)) {
        return true;
    }
    for (int i = 0; i < kBoneSlotCount; ++i) {
        if (vec_diff(a.positions[i], b.positions[i])) {
            return true;
        }
    }
    return false;
}

inline bool is_pose_effectively_paused(bool paused, float pose_speed) {
    return paused || !(std::isfinite(pose_speed) && pose_speed > 0.0001f);
}

inline float wrap_pose_clock(float t_sec, float dur_sec) {
    if (!(dur_sec > 1e-4f) || !std::isfinite(dur_sec)) return 0.0f;
    if (!std::isfinite(t_sec)) return 0.0f;
    float w = std::fmod(t_sec, dur_sec);
    if (w < 0.0f) w += dur_sec;
    const float lim = scrub_end_limit(dur_sec);
    if (w > lim) w = lim;
    return w;
}

inline float advance_pose_clock(float cur_sec, float dur_sec, float dt_sec, bool paused, float speed) {
    if (!(dur_sec > 1e-4f) || !std::isfinite(dur_sec)) return 0.0f;
    const float lim = scrub_end_limit(dur_sec);
    const float cur = std::isfinite(cur_sec) ? clampf(cur_sec, 0.0f, lim) : 0.0f;
    if (is_pose_effectively_paused(paused, speed)) {
        return cur;
    }
    const float safe_dt = (std::isfinite(dt_sec) && dt_sec > 0.0f) ? clampf(dt_sec, 0.0f, 0.05f) : 0.0f;
    const float spd = clampf(speed, 0.0f, 2.0f);
    return wrap_pose_clock(cur + safe_dt * spd, dur_sec);
}

inline bool should_trigger_ram_timeline_scrub(float prev_tl, float cur_tl, bool paused,
                                              float pose_speed, bool pose_active,
                                              float pose_time_sec, float pose_dur_sec) {
    if (!std::isfinite(cur_tl) || std::fabs(cur_tl - prev_tl) <= 0.0005f) return false;
    if (is_pose_effectively_paused(paused, pose_speed)) return true;
    if (!pose_active) return false;
    float exp = prev_tl;
    if (pose_dur_sec > 0.01f && std::isfinite(pose_time_sec)) {
        const float mod_t = std::fmod((std::max)(0.0f, pose_time_sec), pose_dur_sec);
        exp = clampf(mod_t / pose_dur_sec, 0.0f, 1.0f);
    }
    const float diff = std::fabs(cur_tl - exp);
    const float circ = (std::min)(diff, 1.0f - diff);
    return circ > 0.04f;
}

inline float pose_play_fade_time(bool paused, float pose_speed, float normal_fade) {
    return is_pose_effectively_paused(paused, pose_speed) ? 0.0f : normal_fade;
}

inline bool accept_scrub_seq_synced(uint32_t incoming_seq, uint32_t& local_seq, uint32_t& peer_seq) {
    if (incoming_seq <= local_seq) return false;
    local_seq = incoming_seq;
    if (incoming_seq > peer_seq) {
        peer_seq = incoming_seq;
    }
    return true;
}

inline bool is_suppressed_body_layer(int layer_idx) {
    return layer_idx == 0 || (layer_idx >= 2 && layer_idx <= 4);
}

inline constexpr float kPoseWaitLod0Sec = 0.25f;
inline constexpr float kPoseLoadTimeoutSec = 6.0f;

inline bool pose_load_wait_lod0(float elapsed_sec) {
    return std::isfinite(elapsed_sec) && elapsed_sec < kPoseWaitLod0Sec;
}

inline bool pose_load_timed_out(float elapsed_sec) {
    return !std::isfinite(elapsed_sec) || elapsed_sec > kPoseLoadTimeoutSec;
}

// RootTitle::Tick (BSX_EVENT_TITLE_SCREEN) runs every frame during boot and load fade-in;
// reset world state only once on a real return to the title screen after leaving an active world.
struct TitleResetGate {
    bool in_world = false;
    bool title_reset_done = true;

    bool on_title_screen_tick() {
        if (title_reset_done && !in_world) {
            return false;
        }
        in_world = false;
        title_reset_done = true;
        return true;
    }

    void on_save_load() {
        in_world = false;
        title_reset_done = true;
    }

    void on_world_ready() {
        in_world = true;
        title_reset_done = false;
    }
};

struct PoseCommand {
    enum Kind { None, Idle, Stop, Play } kind = None;
    uint32_t seq = 0;
    char clip_path[240]{};
};

inline bool parse_ram_pose_command(const char* text, PoseCommand* out) {
    if (!out) return false;
    *out = PoseCommand{};
    if (!text) return false;
    while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n') ++text;
    if (text[0] != 'P' || text[1] != ':') return false;

    const char* d = text + 2;
    if (*d < '0' || *d > '9') return false;
    unsigned long long seq_val = 0;
    while (*d >= '0' && *d <= '9') {
        seq_val = seq_val * 10ULL + static_cast<unsigned long long>(*d - '0');
        if (seq_val > 0xFFFFFFFFULL) return false;
        ++d;
    }
    if (*d != ':') return false;
    ++d;

    while (*d == ' ' || *d == '\t') ++d;
    size_t len = std::strlen(d);
    while (len > 0 && (d[len - 1] == ' ' || d[len - 1] == '\t' || d[len - 1] == '\r' || d[len - 1] == '\n')) {
        --len;
    }
    if (len == 0) return false;

    out->seq = static_cast<uint32_t>(seq_val);
    if (len == 4 && std::strncmp(d, "IDLE", 4) == 0) {
        out->kind = PoseCommand::Idle;
        return true;
    }
    if (len == 4 && std::strncmp(d, "STOP", 4) == 0) {
        out->kind = PoseCommand::Stop;
        return true;
    }

    static constexpr const char kMotionPrefix[] = "character/motion/";
    static constexpr const char kPhmPrefix[] = "character/motion/1_pc/1_phm/";
    const bool has_motion_prefix = (len >= sizeof(kMotionPrefix) - 1 &&
                                    std::strncmp(d, kMotionPrefix, sizeof(kMotionPrefix) - 1) == 0);
    const char* prefix = has_motion_prefix ? "" : kPhmPrefix;
    const size_t prefix_len = has_motion_prefix ? 0 : (sizeof(kPhmPrefix) - 1);
    const size_t full_len = prefix_len + len;
    if (full_len >= sizeof(out->clip_path)) return false;

    if (prefix_len > 0) std::memcpy(out->clip_path, prefix, prefix_len);
    std::memcpy(out->clip_path + prefix_len, d, len);
    out->clip_path[full_len] = '\0';

    if (full_len < 4 || std::strcmp(out->clip_path + full_len - 4, ".paa") != 0) return false;
    if (std::strstr(out->clip_path, "..") != nullptr) return false;
    for (size_t i = 0; i < full_len; ++i) {
        const unsigned char ch = static_cast<unsigned char>(out->clip_path[i]);
        if (ch < 0x20 || ch > 0x7E || ch == '\\') {
            out->clip_path[0] = '\0';
            return false;
        }
    }

    out->kind = PoseCommand::Play;
    return true;
}

inline bool parse_ram_scrub_seq(const char* text, uint32_t* out_seq) {
    if (!text || !out_seq) return false;
    const char* p = text;
    while ((p = std::strstr(p, "[s")) != nullptr) {
        const char* d = p + 2;
        if (*d >= '0' && *d <= '9') {
            unsigned long long v = 0;
            bool overflow = false;
            while (*d >= '0' && *d <= '9') {
                v = v * 10ULL + static_cast<unsigned long long>(*d - '0');
                if (v > 0xFFFFFFFFULL) {
                    overflow = true;
                    break;
                }
                ++d;
            }
            if (!overflow && *d == ']') {
                *out_seq = static_cast<uint32_t>(v);
                return true;
            }
        }
        p += 2;
    }
    return false;
}

inline bool parse_ram_ik_command(const char* text, IkCommand* out) {
    if (!out) return false;
    *out = IkCommand{};
    if (!text || std::strncmp(text, "IK:", 3) != 0) return false;
    const char* p = text + 3;
    while (*p == ' ' || *p == '\t') ++p;
    if (std::strncmp(p, "off", 3) == 0) return false;

    auto parse_seq_suffix = [](const char* s, uint32_t* seq_out) -> bool {
        const char* tag = std::strstr(s, "[i");
        if (!tag) return false;
        const char* d = tag + 2;
        if (*d < '0' || *d > '9') return false;
        unsigned long long v = 0;
        while (*d >= '0' && *d <= '9') {
            v = v * 10ULL + static_cast<unsigned long long>(*d - '0');
            if (v > 0xFFFFFFFFULL) return false;
            ++d;
        }
        if (*d != ']') return false;
        *seq_out = static_cast<uint32_t>(v);
        return true;
    };

    uint32_t seq_val = 0;
    (void)parse_seq_suffix(p, &seq_val);

    if (std::strncmp(p, "CLR:ALL", 7) == 0) {
        out->kind = IkCommand::ClearAll;
        out->seq = seq_val;
        return true;
    }
    if (std::strncmp(p, "CLR:", 4) == 0) {
        char* endp = nullptr;
        const long c = std::strtol(p + 4, &endp, 10);
        if (endp == p + 4 || c < 0 || c >= kIkChainCount) return false;
        out->kind = IkCommand::ClearOne;
        out->chain = static_cast<int>(c);
        out->seq = seq_val;
        return true;
    }
    if (std::strncmp(p, "SET:", 4) == 0) {
        char* endc = nullptr;
        const long c = std::strtol(p + 4, &endc, 10);
        if (endc == p + 4 || *endc != ':' || c < 0 || c >= kIkChainCount) return false;
        const char* coords = endc + 1;
        char* endx = nullptr;
        const float x = std::strtof(coords, &endx);
        if (endx == coords || *endx != ',') return false;
        char* endy = nullptr;
        const float y = std::strtof(endx + 1, &endy);
        if (endy == endx + 1 || *endy != ',') return false;
        char* endz = nullptr;
        const float z = std::strtof(endy + 1, &endz);
        if (endz == endy + 1 || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
        out->kind = IkCommand::Set;
        out->chain = static_cast<int>(c);
        out->pos = {x, y, z};
        out->seq = seq_val;
        return true;
    }
    return false;
}

inline bool solve_two_bone_ik_world(const Vec3& p_root, const Vec3& p_mid, const Vec3& p_end,
                                    const Vec3& target, const Vec3& pole_hint,
                                    bool anatomical_limits,
                                    Vec3* out_mid_des, Vec3* out_end_clamped) {
    if (!out_mid_des || !out_end_clamped) return false;
    auto finite3 = [](const Vec3& v) {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite3(p_root) || !finite3(p_mid) || !finite3(p_end) ||
        !finite3(target) || !finite3(pole_hint)) {
        return false;
    }
    auto sub3 = [](const Vec3& a, const Vec3& b) -> Vec3 {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    };
    auto add3 = [](const Vec3& a, const Vec3& b) -> Vec3 {
        return {a.x + b.x, a.y + b.y, a.z + b.z};
    };
    auto scale3 = [](const Vec3& a, float s) -> Vec3 {
        return {a.x * s, a.y * s, a.z * s};
    };

    const float L1 = vec3_len(sub3(p_mid, p_root));
    const float L2 = vec3_len(sub3(p_end, p_mid));
    if (L1 < 0.02f || L2 < 0.02f) return false;

    const Vec3 diff_t = sub3(target, p_root);
    const float raw_d = vec3_len(diff_t);
    Vec3 dir = (raw_d > 1e-5f)
        ? scale3(diff_t, 1.0f / raw_d)
        : vec3_normalize(sub3(p_end, p_root), {0.0f, 0.0f, 1.0f});

    const float max_d = anatomical_limits
        ? std::sqrt(L1 * L1 + L2 * L2 + 2.0f * L1 * L2 * std::cos(4.0f * kDegToRad))
        : (L1 + L2) * 0.992f;
    const float raw_min = std::fabs(L1 - L2) + 0.03f;
    const float anat_min = anatomical_limits
        ? std::sqrt((std::max)(0.0f, L1 * L1 + L2 * L2 + 2.0f * L1 * L2 * std::cos(142.0f * kDegToRad)))
        : (L1 + L2) * 0.15f;
    const float min_d = (std::min)(max_d - 0.005f, (std::max)(raw_min, anat_min));
    const float d = clampf(raw_d, min_d, max_d);

    Vec3 pole_perp = sub3(pole_hint, scale3(dir, vec3_dot(pole_hint, dir)));
    if (vec3_len(pole_perp) < 1e-4f) {
        pole_perp = vec3_cross(dir, {0.0f, 1.0f, 0.0f});
        if (vec3_len(pole_perp) < 1e-4f) {
            pole_perp = vec3_cross(dir, {1.0f, 0.0f, 0.0f});
        }
    }
    const Vec3 pole_dir = vec3_normalize(pole_perp, {0.0f, 1.0f, 0.0f});

    const float cos_a = clampf((L1 * L1 + d * d - L2 * L2) / (2.0f * L1 * d), -1.0f, 1.0f);
    const float sin_a = std::sqrt((std::max)(0.0f, 1.0f - cos_a * cos_a));

    *out_mid_des = add3(add3(p_root, scale3(dir, L1 * cos_a)), scale3(pole_dir, L1 * sin_a));
    *out_end_clamped = add3(p_root, scale3(dir, d));
    return true;
}

inline bool is_idle_prop_prefab_path(const char* path) {
    if (!path || !path[0]) return false;
    char buf[264]{};
    size_t len = 0;
    while (path[len] && len < 260) {
        char c = path[len];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
        buf[len] = c;
        ++len;
    }
    buf[len] = '\0';

    if (std::strstr(buf, "/1_pc/") != nullptr) return false;
    static constexpr const char* kPropNeedles[] = {
        "/6_object/",
        "/sequenceprefab/",
        "/cd_gimmick/",
        "boardpaper",
        "notepad",
        "feather_pen",
        "abacus",
        "gray_mane_token",
        "books_",
    };
    for (const char* needle : kPropNeedles) {
        if (std::strstr(buf, needle) != nullptr) return true;
    }
    return false;
}

// Phase 7: Independent Studio Lights (Key L1, Fill L2, Rim L3).
inline constexpr int kStudioLightCount = 3;
inline constexpr int kMaxEmittersPerStudioLight = 9;
inline constexpr float kLanternSuppressRadius = 1.65f;

inline bool should_suppress_lantern_light(const float light_pos[3],
                                          const float kliff_waist[3],
                                          float radius_m = kLanternSuppressRadius) {
    if (!light_pos || !kliff_waist || !(radius_m > 0.0f) || !std::isfinite(radius_m)) return false;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(light_pos[i]) || !std::isfinite(kliff_waist[i])) return false;
    }
    const float dx = light_pos[0] - kliff_waist[0];
    const float dy = light_pos[1] - kliff_waist[1];
    const float dz = light_pos[2] - kliff_waist[2];
    return (dx * dx + dy * dy + dz * dz) <= (radius_m * radius_m);
}

struct StudioLightState {
    bool enabled = false;
    int kind = 0;  // 0=Point, 1=AreaRect, 2=AreaDisk, 3=AreaTube, 4=AreaSphere
    float pos[3] = {0.0f, 0.0f, 0.0f};
    uint8_t r = 255;
    uint8_t g = 214;
    uint8_t b = 170;
    float intensity = 12.0f;
    float range = 10.0f;
    float softness = 0.15f;
    float width = 1.2f;
    float height = 0.8f;
    float yaw_deg = 0.0f;
    float pitch_deg = 0.0f;
    bool two_side = true;
};

struct StudioLightEmitter {
    float pos[3] = {0.0f, 0.0f, 0.0f};
    uint8_t r = 255;
    uint8_t g = 214;
    uint8_t b = 170;
    float intensity = 0.0f;
    float range = 10.0f;
    float inner_radius = 0.15f;
};

inline float srgb_u8_to_linear(uint8_t c) {
    const float x = clampf(static_cast<float>(c) / 255.0f, 0.0f, 1.0f);
    if (x <= 0.04045f) return x / 12.92f;
    return clampf(std::pow((x + 0.055f) / 1.055f, 2.4f), 0.0f, 1.0f);
}

inline void compute_studio_light_basis(float yaw_deg,
                                       float pitch_deg,
                                       Vec3* out_right,
                                       Vec3* out_up,
                                       Vec3* out_fwd) {
    const float yaw = clampf(yaw_deg, -180.0f, 180.0f) * kDegToRad;
    const float pitch = clampf(pitch_deg, -89.0f, 89.0f) * kDegToRad;
    const float cp = std::cos(pitch);
    const Vec3 fwd = vec3_normalize({
        std::sin(yaw) * cp,
        std::sin(pitch),
        std::cos(yaw) * cp,
    });
    const Vec3 world_up = (std::fabs(fwd.y) > 0.99f)
        ? Vec3{0.0f, 0.0f, 1.0f}
        : Vec3{0.0f, 1.0f, 0.0f};
    const Vec3 right = vec3_normalize(vec3_cross(world_up, fwd), Vec3{1.0f, 0.0f, 0.0f});
    const Vec3 up = vec3_normalize(vec3_cross(fwd, right), Vec3{0.0f, 1.0f, 0.0f});
    if (out_right) *out_right = right;
    if (out_up) *out_up = up;
    if (out_fwd) *out_fwd = fwd;
}

inline void yaw_pitch_to_light_quat(float yaw_deg, float pitch_deg, float out_q[4]) {
    Vec3 fwd{};
    compute_studio_light_basis(yaw_deg, pitch_deg, nullptr, nullptr, &fwd);
    const Quat q = quat_normalize(quat_from_to({0.0f, 0.0f, 1.0f}, fwd));
    out_q[0] = q.x;
    out_q[1] = q.y;
    out_q[2] = q.z;
    out_q[3] = q.w;
}

// Crimson Desert's shipping ManyLights deferred surface pass injects Point (0), Spot (2), and Global (3)
// lights from LightRenderBuffers, ignoring _areaLightDataBufferForRender (type 1). Synthesize shaped softbox,
// disk, tube, and sphere emitters as oriented clusters of ManyLights point emitters so every shape lights scenes.
inline int expand_studio_light_emitters(const StudioLightState& st,
                                        StudioLightEmitter out[kMaxEmittersPerStudioLight]) {
    if (!st.enabled || !out) return 0;

    const Vec3 base_pos{
        std::isfinite(st.pos[0]) ? st.pos[0] : 0.0f,
        std::isfinite(st.pos[1]) ? st.pos[1] : 0.0f,
        std::isfinite(st.pos[2]) ? st.pos[2] : 0.0f,
    };
    const int kind = clampi(st.kind, 0, 4);
    const float intensity = clampf(st.intensity, 0.0f, 200.0f);
    const float base_range = clampf(st.range, 0.5f, 60.0f);
    const float softness = clampf(st.softness, 0.01f, 3.0f);
    const float width = clampf(st.width, 0.1f, 10.0f);
    const float height = clampf(st.height, 0.1f, 10.0f);

    Vec3 right{}, up{}, fwd{};
    compute_studio_light_basis(st.yaw_deg, st.pitch_deg, &right, &up, &fwd);

    auto push = [&](int idx, const Vec3& p, float em_intensity, float em_range, float em_inner) {
        StudioLightEmitter em{};
        em.pos[0] = p.x;
        em.pos[1] = p.y;
        em.pos[2] = p.z;
        em.r = st.r;
        em.g = st.g;
        em.b = st.b;
        em.intensity = em_intensity;
        em.range = em_range;
        em.inner_radius = em_inner;
        out[idx] = em;
    };

    if (kind == 0) {
        push(0, base_pos, intensity, base_range, softness);
        return 1;
    }

    if (kind == 1) {
        // Softbox Rect: 3x3 grid across (width x height) in oriented light plane.
        const float em_int = intensity / 9.0f;
        const float em_rng = clampf(base_range + 0.5f * std::hypot(width, height), 0.5f, 80.0f);
        const float em_in = clampf(0.22f * std::min(width, height), 0.12f, 2.0f);
        int idx = 0;
        for (int iv = -1; iv <= 1; ++iv) {
            const float v = static_cast<float>(iv) * 0.36f * height;
            for (int iu = -1; iu <= 1; ++iu) {
                const float u = static_cast<float>(iu) * 0.36f * width;
                const Vec3 p = vec3_add(base_pos, vec3_add(vec3_scale(right, u), vec3_scale(up, v)));
                push(idx++, p, em_int, em_rng, em_in);
            }
        }
        return idx;
    }

    if (kind == 2) {
        // Softbox Disk: center + 6-point hexagonal ring across (width x height).
        constexpr int kDiskCount = 7;
        constexpr float kTwoPiDiv6 = 1.0471975511965976f;
        const float em_int = intensity / static_cast<float>(kDiskCount);
        const float em_rng = clampf(base_range + 0.36f * std::max(width, height), 0.5f, 80.0f);
        const float em_in = clampf(0.24f * std::min(width, height), 0.12f, 2.0f);
        push(0, base_pos, em_int, em_rng, em_in);
        for (int k = 0; k < 6; ++k) {
            const float a = static_cast<float>(k) * kTwoPiDiv6;
            const float u = 0.36f * width * std::cos(a);
            const float v = 0.36f * height * std::sin(a);
            const Vec3 p = vec3_add(base_pos, vec3_add(vec3_scale(right, u), vec3_scale(up, v)));
            push(k + 1, p, em_int, em_rng, em_in);
        }
        return kDiskCount;
    }

    if (kind == 3) {
        // Tube Light: 7 emitters spaced along dominant axis (horizontal when width >= height, else vertical).
        constexpr int kTubeCount = 7;
        const Vec3 axis = (width >= height) ? right : up;
        const float len = std::max(width, height);
        const float thick = std::min(width, height);
        const float em_int = intensity / static_cast<float>(kTubeCount);
        const float em_rng = clampf(base_range + 0.5f * len, 0.5f, 80.0f);
        const float em_in = clampf(0.18f * thick, 0.08f, 1.5f);
        for (int k = 0; k < kTubeCount; ++k) {
            const float t = (static_cast<float>(k - 3) / 6.0f) * 0.90f * len;
            push(k, vec3_add(base_pos, vec3_scale(axis, t)), em_int, em_rng, em_in);
        }
        return kTubeCount;
    }

    // Sphere Light (kind == 4): center + 6 octahedron shell emitters.
    constexpr int kSphereCount = 7;
    const float rad = 0.35f * width;
    const float em_int = intensity / static_cast<float>(kSphereCount);
    const float em_rng = clampf(base_range + rad, 0.5f, 80.0f);
    const float em_in = clampf(rad, 0.15f, 2.5f);
    push(0, base_pos, em_int, em_rng, em_in);
    push(1, vec3_add(base_pos, vec3_scale(right, rad)), em_int, em_rng, em_in);
    push(2, vec3_add(base_pos, vec3_scale(right, -rad)), em_int, em_rng, em_in);
    push(3, vec3_add(base_pos, vec3_scale(up, rad)), em_int, em_rng, em_in);
    push(4, vec3_add(base_pos, vec3_scale(up, -rad)), em_int, em_rng, em_in);
    push(5, vec3_add(base_pos, vec3_scale(fwd, rad)), em_int, em_rng, em_in);
    push(6, vec3_add(base_pos, vec3_scale(fwd, -rad)), em_int, em_rng, em_in);
    return kSphereCount;
}

inline void build_studio_light_emitter_structs(const StudioLightEmitter& em,
                                               uint8_t out_desc_78[0x78],
                                               uint8_t out_entry_b8[0xB8]) {
    std::memset(out_desc_78, 0, 0x78);
    std::memset(out_entry_b8, 0, 0xB8);

    auto write_u32 = [](uint8_t* dst, size_t off, uint32_t v) {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_f32 = [](uint8_t* dst, size_t off, float v) {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_ptr = [](uint8_t* dst, size_t off, const void* ptr) {
        std::memcpy(dst + off, &ptr, sizeof(ptr));
    };

    const float intensity = clampf(em.intensity, 0.0f, 200.0f);
    const float range = clampf(em.range, 0.5f, 80.0f);
    const float inner_radius = clampf(em.inner_radius, 0.01f, 3.0f);

    // LightDesc (0x78 bytes) configured as native ManyLights Point Light (_lightType = 0).
    write_u32(out_desc_78, 0x28, 0u);
    write_u32(out_desc_78, 0x2C, 0u);
    write_f32(out_desc_78, 0x30, inner_radius);
    write_f32(out_desc_78, 0x34, range);
    write_f32(out_desc_78, 0x38, intensity);
    write_u32(out_desc_78, 0x44, 0xFFFFFFFFu);
    write_u32(out_desc_78, 0x48, 0u);
    write_f32(out_desc_78, 0x4C, 108.0f);
    write_f32(out_desc_78, 0x50, 0.1f);
    write_u32(out_desc_78, 0x58, 0u);
    out_desc_78[0x5C] = 1u;
    out_desc_78[0x5D] = 0u;

    // LightEntry (0xB8 bytes)
    write_ptr(out_entry_b8, 0x00, out_desc_78);
    write_u32(out_entry_b8, 0x10, 0u);

    write_f32(out_entry_b8, 0x14, 1.0f);
    write_f32(out_entry_b8, 0x18, 1.0f);
    write_f32(out_entry_b8, 0x1C, 1.0f);

    write_f32(out_entry_b8, 0x20, 0.0f);
    write_f32(out_entry_b8, 0x24, 0.0f);
    write_f32(out_entry_b8, 0x28, 0.0f);
    write_f32(out_entry_b8, 0x2C, 1.0f);

    write_f32(out_entry_b8, 0x30, std::isfinite(em.pos[0]) ? em.pos[0] : 0.0f);
    write_f32(out_entry_b8, 0x34, std::isfinite(em.pos[1]) ? em.pos[1] : 0.0f);
    write_f32(out_entry_b8, 0x38, std::isfinite(em.pos[2]) ? em.pos[2] : 0.0f);

    write_f32(out_entry_b8, 0x3C, srgb_u8_to_linear(em.r));
    write_f32(out_entry_b8, 0x40, srgb_u8_to_linear(em.g));
    write_f32(out_entry_b8, 0x44, srgb_u8_to_linear(em.b));
    write_f32(out_entry_b8, 0x48, 1.0f);

    write_f32(out_entry_b8, 0x4C, intensity);
    write_f32(out_entry_b8, 0x50, 1.0f);
    write_f32(out_entry_b8, 0x54, -1.0f);
    write_f32(out_entry_b8, 0x58, -1.0f);
    write_u32(out_entry_b8, 0x5C, 0xFFFFFFFFu);

    out_entry_b8[0x60] = 0u;
    out_entry_b8[0x61] = 0u;
    out_entry_b8[0x62] = 0u;
    out_entry_b8[0x63] = 1u;
    out_entry_b8[0x64] = 1u;
    out_entry_b8[0x65] = 1u;
    write_f32(out_entry_b8, 0x80, 0.0f);
}

inline bool parse_ram_studio_light(const char* text, int* out_slot, StudioLightState* out_state) {
    if (!text || !out_slot || !out_state) return false;
    while (*text == ' ' || *text == '\t') ++text;
    if (text[0] != 'L' || text[1] < '1' || text[1] > '3' || text[2] != ':') return false;
    const int slot = static_cast<int>(text[1] - '1');
    const char* p = text + 3;
    while (*p == ' ' || *p == '\t') ++p;
    if (!*p) return false;

    if ((p[0] == 'O' || p[0] == 'o') && (p[1] == 'F' || p[1] == 'f') && (p[2] == 'F' || p[2] == 'f') &&
        (p[3] == '\0' || p[3] == ' ' || p[3] == '\t' || p[3] == '\r' || p[3] == '\n')) {
        *out_slot = slot;
        *out_state = StudioLightState{};
        out_state->enabled = false;
        return true;
    }

    float vals[16]{};
    int count = 0;
    while (*p && count < 16) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p || *p == ',') return false;
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        if (end == p || !std::isfinite(v)) return false;
        vals[count++] = v;
        p = end;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == ',') {
            ++p;
        } else {
            break;
        }
    }
    if (count == 1 && vals[0] == 0.0f) {
        *out_slot = slot;
        *out_state = StudioLightState{};
        out_state->enabled = false;
        return true;
    }
    if (count < 16) return false;

    StudioLightState st{};
    st.enabled = (vals[0] >= 0.5f);
    st.kind = clampi(static_cast<int>(std::lround(vals[1])), 0, 4);
    st.pos[0] = vals[2];
    st.pos[1] = vals[3];
    st.pos[2] = vals[4];
    st.r = static_cast<uint8_t>(clampi(static_cast<int>(std::lround(vals[5])), 0, 255));
    st.g = static_cast<uint8_t>(clampi(static_cast<int>(std::lround(vals[6])), 0, 255));
    st.b = static_cast<uint8_t>(clampi(static_cast<int>(std::lround(vals[7])), 0, 255));
    st.intensity = clampf(vals[8], 0.0f, 200.0f);
    st.range = clampf(vals[9], 0.5f, 60.0f);
    st.softness = clampf(vals[10], 0.01f, 3.0f);
    st.width = clampf(vals[11], 0.1f, 10.0f);
    st.height = clampf(vals[12], 0.1f, 10.0f);
    st.yaw_deg = clampf(vals[13], -180.0f, 180.0f);
    st.pitch_deg = clampf(vals[14], -89.0f, 89.0f);
    st.two_side = (vals[15] >= 0.5f);

    *out_slot = slot;
    *out_state = st;
    return true;
}

inline void build_studio_light_structs(const StudioLightState& st,
                                       uint8_t out_desc_78[0x78],
                                       uint8_t out_entry_b8[0xB8]) {
    std::memset(out_desc_78, 0, 0x78);
    std::memset(out_entry_b8, 0, 0xB8);

    auto write_u32 = [](uint8_t* dst, size_t off, uint32_t v) {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_f32 = [](uint8_t* dst, size_t off, float v) {
        std::memcpy(dst + off, &v, sizeof(v));
    };
    auto write_ptr = [](uint8_t* dst, size_t off, const void* ptr) {
        std::memcpy(dst + off, &ptr, sizeof(ptr));
    };

    const int kind = clampi(st.kind, 0, 4);
    const float intensity = clampf(st.intensity, 0.0f, 200.0f);
    const float range = clampf(st.range, 0.5f, 60.0f);
    const float softness = clampf(st.softness, 0.01f, 3.0f);
    const float width = clampf(st.width, 0.1f, 10.0f);
    const float height = clampf(st.height, 0.1f, 10.0f);

    // LightDesc (0x78 bytes)
    write_u32(out_desc_78, 0x28, (kind == 0) ? 0u : 1u);
    write_u32(out_desc_78, 0x2C, 0u);
    write_f32(out_desc_78, 0x30, softness);
    write_f32(out_desc_78, 0x34, range);
    write_f32(out_desc_78, 0x38, intensity);
    write_u32(out_desc_78, 0x44, 0xFFFFFFFFu);
    write_u32(out_desc_78, 0x48, 0u);
    write_f32(out_desc_78, 0x4C, 108.0f);
    write_f32(out_desc_78, 0x50, 0.1f);
    write_u32(out_desc_78, 0x58, (kind >= 1 && kind <= 4) ? static_cast<uint32_t>(kind - 1) : 0u);
    out_desc_78[0x5C] = 1u;
    out_desc_78[0x5D] = st.two_side ? 1u : 0u;

    // LightEntry (0xB8 bytes)
    write_ptr(out_entry_b8, 0x00, out_desc_78);
    // +0x08 ownerKey = 0 (already zeroed)
    write_u32(out_entry_b8, 0x10, 0u);

    const float sx = (kind == 0) ? 1.0f : width;
    const float sy = (kind == 0) ? 1.0f : height;
    const float sz = 1.0f;
    write_f32(out_entry_b8, 0x14, sx);
    write_f32(out_entry_b8, 0x18, sy);
    write_f32(out_entry_b8, 0x1C, sz);

    float q[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    if (kind != 0) {
        yaw_pitch_to_light_quat(st.yaw_deg, st.pitch_deg, q);
    }
    write_f32(out_entry_b8, 0x20, q[0]);
    write_f32(out_entry_b8, 0x24, q[1]);
    write_f32(out_entry_b8, 0x28, q[2]);
    write_f32(out_entry_b8, 0x2C, q[3]);

    write_f32(out_entry_b8, 0x30, std::isfinite(st.pos[0]) ? st.pos[0] : 0.0f);
    write_f32(out_entry_b8, 0x34, std::isfinite(st.pos[1]) ? st.pos[1] : 0.0f);
    write_f32(out_entry_b8, 0x38, std::isfinite(st.pos[2]) ? st.pos[2] : 0.0f);

    write_f32(out_entry_b8, 0x3C, srgb_u8_to_linear(st.r));
    write_f32(out_entry_b8, 0x40, srgb_u8_to_linear(st.g));
    write_f32(out_entry_b8, 0x44, srgb_u8_to_linear(st.b));
    write_f32(out_entry_b8, 0x48, 1.0f);

    write_f32(out_entry_b8, 0x4C, intensity);
    const float area_scale = (kind == 1)
        ? (width * height)
        : ((kind == 2) ? (3.14159265f * 0.25f * width * height) : 1.0f);
    write_f32(out_entry_b8, 0x50, area_scale);
    write_f32(out_entry_b8, 0x54, -1.0f);
    write_f32(out_entry_b8, 0x58, -1.0f);
    write_u32(out_entry_b8, 0x5C, 0xFFFFFFFFu);

    out_entry_b8[0x60] = 0u;
    out_entry_b8[0x61] = 0u;
    out_entry_b8[0x62] = 0u;
    out_entry_b8[0x63] = 1u;
    out_entry_b8[0x64] = 1u;
    out_entry_b8[0x65] = 1u;
    write_f32(out_entry_b8, 0x80, 0.0f);
}

struct LuaPanelRoles {
    bool camera_world = false;
    bool pose = false;
    bool gizmo = false;
    bool cloth = false;
    bool lights = false;

    bool any() const { return camera_world || pose || gizmo || cloth || lights; }
};

inline LuaPanelRoles classify_lua_panel_roles(const char* title) {
    LuaPanelRoles r{};
    if (!title || !*title) return r;
    if (std::strcmp(title, "General & Camera") == 0 ||
        std::strcmp(title, "Photo Studio Pose") == 0) {
        r.camera_world = true;
    } else if (std::strcmp(title, "Character & Pose") == 0) {
        r.pose = true;
        r.gizmo = true;
    } else if (std::strcmp(title, "Photo Studio: Character & Pose") == 0) {
        r.pose = true;
    } else if (std::strcmp(title, "Photo Studio: Bone Gizmo") == 0 ||
               std::strcmp(title, "Bone Gizmo") == 0) {
        r.gizmo = true;
    } else if (std::strcmp(title, "Lights & World") == 0) {
        r.cloth = true;
        r.lights = true;
    } else if (std::strcmp(title, "Photo Studio: Wind & Cloth") == 0 ||
               std::strcmp(title, "Wind & Cloth") == 0) {
        r.cloth = true;
    } else if (std::strstr(title, "Studio Lights") != nullptr) {
        r.lights = true;
    }
    return r;
}

inline bool unquote_json_string(const char* json, char* out, size_t out_cap) {
    if (!json || !out || out_cap == 0) return false;
    while (*json == ' ' || *json == '\t' || *json == '\r' || *json == '\n') ++json;
    if (*json != '"') return false;
    ++json;
    size_t n = 0;
    while (*json) {
        const char ch = *json++;
        if (ch == '"') {
            while (*json == ' ' || *json == '\t' || *json == '\r' || *json == '\n') ++json;
            if (*json != '\0') return false;
            out[n] = '\0';
            return true;
        }
        char decoded = ch;
        if (ch == '\\') {
            const char esc = *json++;
            if (!esc) return false;
            switch (esc) {
            case '"': decoded = '"'; break;
            case '\\': decoded = '\\'; break;
            case '/': decoded = '/'; break;
            case 'n': decoded = '\n'; break;
            case 'r': decoded = '\r'; break;
            case 't': decoded = '\t'; break;
            default: decoded = esc; break;
            }
        }
        if (n + 1 >= out_cap) return false;
        out[n++] = decoded;
    }
    return false;
}

inline bool parse_csv_floats(const char* text, int expected_min, int expected_max, float* out_vals, int* out_count) {
    if (!text || !out_vals || expected_min <= 0 || expected_max < expected_min) return false;
    const char* p = text;
    int count = 0;
    while (*p && count < expected_max) {
        while (*p == ' ' || *p == '\t') ++p;
        if (!*p || *p == ',') return false;
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        if (end == p || !std::isfinite(v)) return false;
        out_vals[count++] = v;
        p = end;
        while (*p == ' ' || *p == '\t') ++p;
        if (*p == ',') {
            ++p;
        } else {
            break;
        }
    }
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    if (*p != '\0' || count < expected_min) return false;
    if (out_count) *out_count = count;
    return true;
}

inline bool parse_ram_world(const char* text, bool* out_frozen, float* out_speed) {
    if (!out_frozen || !out_speed) return false;
    float vals[2]{};
    int cnt = 0;
    if (!parse_csv_floats(text, 2, 2, vals, &cnt)) return false;
    *out_frozen = (vals[0] >= 0.5f);
    *out_speed = clampf(vals[1], 0.0f, 3.0f);
    return true;
}

struct RamPoseState {
    float pose_speed = 1.0f;
    float timeline = 0.0f;
    bool pose_paused = false;
    int expr = 0;
    int look = 0;
    float look_str = 100.0f;
    bool hide_props = false;
    float char_yaw = 0.0f;
    uint32_t scrub_seq = 0;
};

inline bool parse_ram_pose_state(const char* text, RamPoseState* out) {
    if (!out) return false;
    float vals[9]{};
    int cnt = 0;
    if (!parse_csv_floats(text, 9, 9, vals, &cnt)) return false;
    RamPoseState st{};
    st.pose_speed = clampf(vals[0], 0.0f, 2.0f);
    st.timeline = clampf(vals[1], 0.0f, 1.0f);
    st.pose_paused = (vals[2] >= 0.5f);
    st.expr = clampi(static_cast<int>(std::lround(vals[3])), 0, 22);
    st.look = clampi(static_cast<int>(std::lround(vals[4])), 0, 3);
    st.look_str = clampf(vals[5], 0.0f, 100.0f);
    st.hide_props = (vals[6] >= 0.5f);
    st.char_yaw = clampf(vals[7], -180.0f, 180.0f);
    st.scrub_seq = (vals[8] >= 0.0f) ? static_cast<uint32_t>(std::lround(vals[8])) : 0u;
    *out = st;
    return true;
}

struct RamGizmoState {
    bool show_gizmo = false;
    bool anat_limits = true;
    int bone = 4;
    float pitch = 0.0f;
    float yaw = 0.0f;
    float roll = 0.0f;
    float rx = 0.0f;
    float ry = 0.0f;
    float rz = 0.0f;
};

inline bool parse_ram_gizmo_state(const char* text, RamGizmoState* out) {
    if (!out) return false;
    float vals[9]{};
    int cnt = 0;
    if (!parse_csv_floats(text, 9, 9, vals, &cnt)) return false;
    RamGizmoState st{};
    st.show_gizmo = (vals[0] >= 0.5f);
    st.anat_limits = (vals[1] >= 0.5f);
    st.bone = clampi(static_cast<int>(std::lround(vals[2])), 0, kBoneSlotCount - 1);
    st.pitch = clampf(vals[3], -180.0f, 180.0f);
    st.yaw = clampf(vals[4], -180.0f, 180.0f);
    st.roll = clampf(vals[5], -180.0f, 180.0f);
    st.rx = clampf(vals[6], -1.5f, 1.5f);
    st.ry = clampf(vals[7], -1.5f, 1.5f);
    st.rz = clampf(vals[8], -1.5f, 1.5f);
    *out = st;
    return true;
}

struct RamClothState {
    bool freeze = false;
    bool wind_ov = false;
    float dir = 90.0f;
    float speed = 8.0f;
    float lift = 0.0f;
    bool grav_ov = false;
    float grav_scale = 1.0f;
};

inline bool parse_ram_cloth_state(const char* text, RamClothState* out) {
    if (!out) return false;
    float vals[7]{};
    int cnt = 0;
    if (!parse_csv_floats(text, 7, 7, vals, &cnt)) return false;
    RamClothState st{};
    st.freeze = (vals[0] >= 0.5f);
    st.wind_ov = (vals[1] >= 0.5f);
    st.dir = clampf(vals[2], -360.0f, 360.0f);
    st.speed = clampf(vals[3], 0.0f, 50.0f);
    st.lift = clampf(vals[4], -20.0f, 20.0f);
    st.grav_ov = (vals[5] >= 0.5f);
    st.grav_scale = clampf(vals[6], -5.0f, 5.0f);
    *out = st;
    return true;
}

struct BridgeStrings {
    const char* code;
    const char* title;
    const char* category;
    const char* prev_pose;
    const char* next_pose;
    const char* stop_pose;
    const char* freeze_pose;
    const char* expression;
    const char* look_at;
    const char* look_off;
    const char* look_eyes;
    const char* look_head;
    const char* look_all;
    const char* yaw_deg;
    const char* left_right;
    const char* close_far;
    const char* reset_pose;
    const char* toggle_page;
    const char* photo_open;
    const char* photo_closed;
    const char* page_camera;
    const char* page_poses;
    const char* pose_idle;
    const char* pose_active;
    const char* pose_paused;
};

inline constexpr BridgeStrings kBridgeStrings[15] = {
    {"ENG", "Photo Pose Bridge", "Category", "Prev Pose", "Next Pose", "Stop Pose", "Freeze Pose (dt=0)", "Expression", "Look At", "Off", "Eyes", "Head", "All", "Yaw (deg)", "Left / Right (m)", "Close / Far (m)", "Reset Pose", "Toggle Page", "OPEN", "Closed", "Camera", "Pose", "Idle", "PLAYING", "FROZEN"},
    {"GER", "Foto-Posen-Br\xC3\xBC" "cke", "Kategorie", "Vorherige", "N\xC3\xA4" "chste", "Pose stoppen", "Pose einfrieren (dt=0)", "Ausdruck", "Blickziel", "Aus", "Augen", "Kopf", "Alles", "Gier (Grad)", "Links / Rechts (m)", "Nah / Fern (m)", "Zur\xC3\xBC" "cksetzen", "Seite wechseln", "OFFEN", "Zu", "Kamera", "Pose", "Bereit", "AKTIV", "EINGEFR."},
    {"FRE", "Pont Photo Pose", "Cat\xC3\xA9gorie", "Pose pr\xC3\xA9" "c.", "Pose suiv.", "Arr\xC3\xAAter", "Figer pose (dt=0)", "Expression", "Regard", "Non", "Yeux", "T\xC3\xAAte", "Tout", "Lacet (deg)", "Gauche / Droite (m)", "Pr\xC3\xA8s / Loin (m)", "R\xC3\xA9initialiser", "Changer page", "OUVERT", "Ferm\xC3\xA9", "Cam\xC3\xA9ra", "Pose", "Repos", "ACTIF", "FIG\xC3\x89"},
    {"SPA-ES", "Puente Foto Pose", "Categor\xC3\xAD" "a", "Pose ant.", "Pose sig.", "Detener", "Congelar pose (dt=0)", "Expresi\xC3\xB3n", "Mirar a", "No", "Ojos", "Cabeza", "Todo", "Gui\xC3\xB1" "ada (deg)", "Izq. / Der. (m)", "Cerca / Lejos (m)", "Restablecer", "Cambiar p\xC3\xA1g.", "ABIERTO", "Cerrado", "C\xC3\xA1mara", "Pose", "Inactivo", "ACTIVO", "FIJO"},
    {"SPA-MX", "Puente Foto Pose", "Categor\xC3\xAD" "a", "Pose ant.", "Pose sig.", "Detener", "Congelar pose (dt=0)", "Expresi\xC3\xB3n", "Mirar a", "No", "Ojos", "Cabeza", "Todo", "Giro (deg)", "Izq. / Der. (m)", "Cerca / Lejos (m)", "Restablecer", "Cambiar p\xC3\xA1g.", "ABIERTO", "Cerrado", "C\xC3\xA1mara", "Pose", "Inactivo", "ACTIVO", "FIJO"},
    {"ITA", "Ponte Foto Pose", "Categoria", "Posa prec.", "Posa succ.", "Ferma", "Blocca posa (dt=0)", "Espressione", "Sguardo", "No", "Occhi", "Testa", "Tutto", "Imbardata (deg)", "Sin. / Des. (m)", "Vicino / Lontano (m)", "Ripristina", "Cambia pagina", "APERTO", "Chiuso", "Camera", "Posa", "Inattivo", "ATTIVO", "BLOCCATO"},
    {"POL", "Most Photo Pose", "Kategoria", "Poprz.", "Nast\xC4\x99pna", "Zatrzymaj", "Zamro\xC5\xBA poz\xC4\x99 (dt=0)", "Ekspresja", "Patrz na", "Wy\xC5\x82.", "Oczy", "G\xC5\x82owa", "Wszystko", "Kurs (st.)", "Lewo / Prawo (m)", "Blisko / Daleko (m)", "Resetuj", "Zmie\xC5\x84 stron\xC4\x99", "OTWARTE", "Zamk.", "Kamera", "Poza", "Bezcz.", "ODTW.", "ZAMRO\xC5\xBB."},
    {"POR-BR", "Ponte Foto Pose", "Categoria", "Pose ant.", "Pr\xC3\xB3x. pose", "Parar", "Congelar pose (dt=0)", "Express\xC3\xA3o", "Olhar", "Desl.", "Olhos", "Cabe\xC3\xA7" "a", "Tudo", "Guinada (deg)", "Esq. / Dir. (m)", "Perto / Longe (m)", "Redefinir", "Trocar p\xC3\xA1g.", "ABERTO", "Fechado", "C\xC3\xA2mera", "Pose", "Parado", "ATIVO", "FIXO"},
    {"RUS", "\xD0\x9C\xD0\xBE\xD1\x81\xD1\x82 Photo Pose", "\xD0\x9A\xD0\xB0\xD1\x82\xD0\xB5\xD0\xB3\xD0\xBE\xD1\x80\xD0\xB8\xD1\x8F", "\xD0\x9F\xD1\x80\xD0\xB5\xD0\xB4.", "\xD0\xA1\xD0\xBB\xD0\xB5\xD0\xB4.", "\xD0\xA1\xD1\x82\xD0\xBE\xD0\xBF", "\xD0\x97\xD0\xB0\xD0\xBC\xD0\xBE\xD1\x80\xD0\xBE\xD0\xB7\xD0\xB8\xD1\x82\xD1\x8C (dt=0)", "\xD0\xAD\xD0\xBC\xD0\xBE\xD1\x86\xD0\xB8\xD1\x8F", "\xD0\x92\xD0\xB7\xD0\xB3\xD0\xBB\xD1\x8F\xD0\xB4", "\xD0\x92\xD1\x8B\xD0\xBA\xD0\xBB.", "\xD0\x93\xD0\xBB\xD0\xB0\xD0\xB7\xD0\xB0", "\xD0\x93\xD0\xBE\xD0\xBB\xD0\xBE\xD0\xB2\xD0\xB0", "\xD0\x92\xD1\x81\xD1\x91", "\xD0\xA0\xD1\x8B\xD1\x81\xD0\xBA (\xD0\xB3\xD1\x80\xD0\xB0\xD0\xB4)", "\xD0\x92\xD0\xBB\xD0\xB5\xD0\xB2\xD0\xBE / \xD0\x92\xD0\xBF\xD1\x80\xD0\xB0\xD0\xB2\xD0\xBE (\xD0\xBC)", "\xD0\x91\xD0\xBB\xD0\xB8\xD0\xB6\xD0\xB5 / \xD0\x94\xD0\xB0\xD0\xBB\xD1\x8C\xD1\x88\xD0\xB5 (\xD0\xBC)", "\xD0\xA1\xD0\xB1\xD1\x80\xD0\xBE\xD1\x81", "\xD0\xA1\xD1\x82\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x86\xD0\xB0", "\xD0\x9E\xD0\xA2\xD0\x9A\xD0\xA0.", "\xD0\x97\xD0\xB0\xD0\xBA\xD1\x80.", "\xD0\x9A\xD0\xB0\xD0\xBC\xD0\xB5\xD1\x80\xD0\xB0", "\xD0\x9F\xD0\xBE\xD0\xB7\xD0\xB0", "\xD0\x9F\xD0\xBE\xD0\xBA\xD0\xBE\xD0\xB9", "\xD0\x98\xD0\x93\xD0\xA0\xD0\x90\xD0\x95\xD0\xA2", "\xD0\xA1\xD0\xA2\xD0\x9E\xD0\x9F"},
    {"TUR", "Foto Poz K\xC3\xB6pr\xC3\xBCs\xC3\xBC", "Kategori", "\xC3\x96nceki Poz", "Sonraki Poz", "Pozu Durdur", "Pozu Dondur (dt=0)", "\xC4\xB0" "fade", "Bak\xC4\xB1\xC5\x9F", "Kapal\xC4\xB1", "G\xC3\xB6zler", "Ba\xC5\x9F", "T\xC3\xBCm\xC3\xBC", "Sapma (der)", "Sol / Sa\xC4\x9F (m)", "Yak\xC4\xB1n / Uzak (m)", "Pozu S\xC4\xB1" "f\xC4\xB1rla", "Sayfa De\xC4\x9Fi\xC5\x9Ftir", "A\xC3\x87IK", "Kapal\xC4\xB1", "Kamera", "Poz", "Bo\xC5\x9F", "OYNUYOR", "DONDU"},
    {"JPN", "\xE3\x83\x95\xE3\x82\xA9\xE3\x83\x88\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA\xE3\x83\x96\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xB8", "\xE3\x82\xAB\xE3\x83\x86\xE3\x82\xB4\xE3\x83\xAA", "\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA", "\xE6\xAC\xA1\xE3\x81\xAE\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA", "\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA\xE5\x81\x9C\xE6\xAD\xA2", "\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA\xE5\x9B\xBA\xE5\xAE\x9A (dt=0)", "\xE8\xA1\xA8\xE6\x83\x85", "\xE8\xA6\x96\xE7\xB7\x9A", "\xE3\x82\xAA\xE3\x83\x95", "\xE7\x9B\xAE", "\xE9\xA0\xAD", "\xE5\x85\xA8\xE3\x81\xA6", "\xE6\x96\xB9\xE4\xBD\x8D (\xE5\xBA\xA6)", "\xE5\xB7\xA6\xE5\x8F\xB3 (m)", "\xE5\x89\x8D\xE5\xBE\x8C (m)", "\xE3\x83\xAA\xE3\x82\xBB\xE3\x83\x83\xE3\x83\x88", "\xE3\x83\x9A\xE3\x83\xBC\xE3\x82\xB8\xE5\x88\x87\xE6\x9B\xBF", "\xE9\x96\x8B", "\xE9\x96\x89", "\xE3\x82\xAB\xE3\x83\xA1\xE3\x83\xA9", "\xE3\x83\x9D\xE3\x83\xBC\xE3\x82\xBA", "\xE5\xBE\x85\xE6\xA9\x9F", "\xE5\x86\x8D\xE7\x94\x9F\xE4\xB8\xAD", "\xE5\x81\x9C\xE6\xAD\xA2"},
    {"KOR", "\xED\x8F\xAC\xED\x86\xA0 \xED\x8F\xAC\xEC\xA6\x88 \xEB\xB8\x8C\xEB\xA6\xAC\xEC\xA7\x80", "\xEC\xB9\xB4\xED\x85\x8C\xEA\xB3\xA0\xEB\xA6\xAC", "\xEC\x9D\xB4\xEC\xA0\x84 \xED\x8F\xAC\xEC\xA6\x88", "\xEB\x8B\xA4\xEC\x9D\x8C \xED\x8F\xAC\xEC\xA6\x88", "\xED\x8F\xAC\xEC\xA6\x88 \xEC\xA4\x91\xEC\xA7\x80", "\xED\x8F\xAC\xEC\xA6\x88 \xEA\xB3\xA0\xEC\xA0\x95 (dt=0)", "\xED\x91\x9C\xEC\xA0\x95", "\xEC\x8B\x9C\xEC\x84\xA0", "\xEB\x81\x84\xEA\xB8\xB0", "\xEB\x88\x88", "\xEB\xA8\xB8\xEB\xA6\xAC", "\xEB\xAA\xA8\xEB\x91\x90", "\xED\x9A\x8C\xEC\xA0\x84 (\xEB\x8F\x84)", "\xEC\xA2\x8C/\xEC\x9A\xB0 (m)", "\xEC\xA0\x84/\xED\x9B\x84 (m)", "\xEC\xB4\x88\xEA\xB8\xB0\xED\x99\x94", "\xED\x8E\x98\xEC\x9D\xB4\xEC\xA7\x80 \xEC\xA0\x84\xED\x99\x98", "\xEC\x97\xB4\xEB\xA6\xBC", "\xEB\x8B\xAB\xED\x9E\x98", "\xEC\xB9\xB4\xEB\xA9\x94\xEB\x9D\xBC", "\xED\x8F\xAC\xEC\xA6\x88", "\xEB\x8C\x80\xEA\xB8\xB0", "\xEC\x9E\xAC\xEC\x83\x9D \xEC\xA4\x91", "\xEA\xB3\xA0\xEC\xA0\x95"},
    {"ZHO-CN", "\xE6\x8B\x8D\xE7\x85\xA7\xE5\xA7\xBF\xE5\x8A\xBF\xE6\xA1\xA5\xE6\x8E\xA5", "\xE5\x88\x86\xE7\xB1\xBB", "\xE4\xB8\x8A\xE4\xB8\x80\xE4\xB8\xAA", "\xE4\xB8\x8B\xE4\xB8\x80\xE4\xB8\xAA", "\xE5\x81\x9C\xE6\xAD\xA2\xE5\xA7\xBF\xE5\x8A\xBF", "\xE5\x86\xBB\xE7\xBB\x93\xE5\xA7\xBF\xE5\x8A\xBF (dt=0)", "\xE8\xA1\xA8\xE6\x83\x85", "\xE7\x9C\x8B\xE5\x90\x91", "\xE5\x85\xB3", "\xE7\x9C\xBC\xE9\x83\xA8", "\xE5\xA4\xB4\xE9\x83\xA8", "\xE5\x85\xA8\xE9\x83\xA8", "\xE5\x81\x8F\xE8\x88\xAA (\xE5\xBA\xA6)", "\xE5\xB7\xA6 / \xE5\x8F\xB3 (m)", "\xE8\xBF\x91 / \xE8\xBF\x9C (m)", "\xE9\x87\x8D\xE7\xBD\xAE\xE5\xA7\xBF\xE5\x8A\xBF", "\xE5\x88\x87\xE6\x8D\xA2\xE9\xA1\xB5\xE9\x9D\xA2", "\xE6\x89\x93\xE5\xBC\x80", "\xE5\x85\xB3\xE9\x97\xAD", "\xE7\x9B\xB8\xE6\x9C\xBA", "\xE5\xA7\xBF\xE5\x8A\xBF", "\xE7\xA9\xBA\xE9\x97\xB2", "\xE6\x92\xAD\xE6\x94\xBE\xE4\xB8\xAD", "\xE5\xB7\xB2\xE5\x86\xBB\xE7\xBB\x93"},
    {"ZHO-TW", "\xE6\x8B\x8D\xE7\x85\xA7\xE5\xA7\xBF\xE5\x8B\xA2\xE6\xA9\x8B\xE6\x8E\xA5", "\xE5\x88\x86\xE9\xA1\x9E", "\xE4\xB8\x8A\xE4\xB8\x80\xE5\x80\x8B", "\xE4\xB8\x8B\xE4\xB8\x80\xE5\x80\x8B", "\xE5\x81\x9C\xE6\xAD\xA2\xE5\xA7\xBF\xE5\x8B\xA2", "\xE5\x87\x8D\xE7\xB5\x90\xE5\xA7\xBF\xE5\x8B\xA2 (dt=0)", "\xE8\xA1\xA8\xE6\x83\x85", "\xE7\x9C\x8B\xE5\x90\x91", "\xE9\x97\x9C", "\xE7\x9C\xBC\xE9\x83\xA8", "\xE9\xA0\xAD\xE9\x83\xA8", "\xE5\x85\xA8\xE9\x83\xA8", "\xE5\x81\x8F\xE8\x88\xAA (\xE5\xBA\xA6)", "\xE5\xB7\xA6 / \xE5\x8F\xB3 (m)", "\xE8\xBF\x91 / \xE9\x81\xA0 (m)", "\xE9\x87\x8D\xE8\xA8\xAD\xE5\xA7\xBF\xE5\x8B\xA2", "\xE5\x88\x87\xE6\x8F\x9B\xE9\xA0\x81\xE9\x9D\xA2", "\xE9\x96\x8B\xE5\x95\x9F", "\xE9\x97\x9C\xE9\x96\x89", "\xE7\x9B\xB8\xE6\xA9\x9F", "\xE5\xA7\xBF\xE5\x8B\xA2", "\xE9\x96\x92\xE7\xBD\xAE", "\xE6\x92\xAD\xE6\x94\xBE\xE4\xB8\xAD", "\xE5\xB7\xB2\xE5\x87\x8D\xE7\xB5\x90"},
    {"ARA", "\xD8\xAC\xD8\xB3\xD8\xB1 \xD9\x88\xD8\xB6\xD8\xB9\xD9\x8A\xD8\xA7\xD8\xAA \xD8\xA7\xD9\x84\xD8\xAA\xD8\xB5\xD9\x88\xD9\x8A\xD8\xB1", "\xD8\xA7\xD9\x84\xD9\x81\xD8\xA6\xD8\xA9", "\xD8\xA7\xD9\x84\xD8\xB3\xD8\xA7\xD8\xA8\xD9\x82\xD8\xA9", "\xD8\xA7\xD9\x84\xD8\xAA\xD8\xA7\xD9\x84\xD9\x8A\xD8\xA9", "\xD8\xA5\xD9\x8A\xD9\x82\xD8\xA7\xD9\x81", "\xD8\xAA\xD8\xAC\xD9\x85\xD9\x8A\xD8\xAF (dt=0)", "\xD8\xA7\xD9\x84\xD8\xAA\xD8\xB9\xD8\xA8\xD9\x8A\xD8\xB1", "\xD8\xA7\xD9\x84\xD9\x86\xD8\xB8\xD8\xB1 \xD8\xA5\xD9\x84\xD9\x89", "\xD8\xA5\xD9\x8A\xD9\x82\xD8\xA7\xD9\x81", "\xD8\xA7\xD9\x84\xD8\xB9\xD9\x8A\xD9\x88\xD9\x86", "\xD8\xA7\xD9\x84\xD8\xB1\xD8\xA3\xD8\xB3", "\xD8\xA7\xD9\x84\xD9\x83\xD9\x84", "\xD8\xA7\xD9\x84\xD8\xAF\xD9\x88\xD8\xB1\xD8\xA7\xD9\x86", "\xD9\x8A\xD8\xB3\xD8\xA7\xD8\xB1 / \xD9\x8A\xD9\x85\xD9\x8A\xD9\x86 (\xD9\x85)", "\xD9\x82\xD8\xB1\xD8\xA8 / \xD8\xA8\xD8\xB9\xD8\xAF (\xD9\x85)", "\xD8\xA5\xD8\xB9\xD8\xA7\xD8\xAF\xD8\xA9 \xD8\xB6\xD8\xA8\xD8\xB7", "\xD8\xAA\xD8\xA8\xD8\xAF\xD9\x8A\xD9\x84 \xD8\xA7\xD9\x84\xD8\xB5\xD9\x81\xD8\xAD\xD8\xA9", "\xD9\x85\xD9\x81\xD8\xAA\xD9\x88\xD8\xAD", "\xD9\x85\xD8\xBA\xD9\x84\xD9\x82", "\xD8\xA7\xD9\x84\xD9\x83\xD8\xA7\xD9\x85\xD9\x8A\xD8\xB1\xD8\xA7", "\xD8\xA7\xD9\x84\xD9\x88\xD8\xB6\xD8\xB9", "\xD8\xAE\xD8\xA7\xD9\x85\xD9\x84", "\xD9\x8A\xD8\xB9\xD9\x85\xD9\x84", "\xD9\x85\xD8\xAC\xD9\x85\xD8\xAF"},
};

inline const BridgeStrings* bridge_strings_for_code(const char* code) {
    if (code && *code) {
        for (const auto& entry : kBridgeStrings) {
            if (std::strcmp(entry.code, code) == 0) return &entry;
        }
    }
    return &kBridgeStrings[0];
}

}  // namespace pb4
