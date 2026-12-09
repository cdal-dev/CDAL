/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
// Offline unit tests for PhotoPoseBridge core menu, state, selection, transform,
// pose control, sync bounds, and overlay limits. No game executable or cdal.dll required.
#include "photo_pose_core.h"
#include "photo_pose_service.h"

#include <bsx/ui.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

std::vector<std::string> g_calls;
int g_fails = 0;
uintptr_t g_row_index = 0;
uintptr_t g_set_count_arg = 0;
uintptr_t g_visible_at_open = 0;
unsigned long g_cur_thread = 11;
void* g_screen_at_open = nullptr;
float g_slider_val_seen = 0.0f;
std::string g_last_label;
void* g_last_label_ctl = nullptr;
uintptr_t g_last_label_args[2] = {};
bool g_stock_fail = false;
float g_last_turn = -999.0f;
int g_turn_calls = 0;
int g_sessions = 0;
float g_last_right = -9.0f;
float g_last_fwd = -9.0f;
int g_move_calls = 0;
int g_state_notifies = 0;
int g_pose_ctrl_notifies = 0;
std::string g_last_notify_reason;

#define CHECK(c)                                                         \
    do {                                                                 \
        const bool ok_ = static_cast<bool>(c);                           \
        if (!ok_) {                                                      \
            std::printf("FAIL line %d: %s\n", __LINE__, #c);             \
            ++g_fails;                                                   \
        }                                                                \
    } while (false)

struct MockList {
    uintptr_t* vt;
    uint8_t body[0x200];
};

struct MockScreen {
    uintptr_t* vt;
    uint8_t body[0x200 - sizeof(uintptr_t*)];
    void* list;
};

uint32_t& ListField(MockList& l, size_t off) {
    return *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(&l) + off);
}

uintptr_t MockOpen(void* s) {
    g_calls.push_back("open");
    g_screen_at_open = pg::g.screen;
    auto* l = static_cast<MockList*>(static_cast<MockScreen*>(s)->list);
    if (l) g_visible_at_open = ListField(*l, pg::kListVisible);
    return 0x1234;
}

uintptr_t MockClose(void*) {
    g_calls.push_back("close");
    return 0x4321;
}

uintptr_t MockRow(void*, void*, uintptr_t, void*, uintptr_t e) {
    g_calls.push_back("row");
    g_row_index = e;
    return 0x77;
}

uintptr_t MockValue(void*, void*, uintptr_t, uintptr_t) {
    g_calls.push_back("value");
    return 0x55;
}

uintptr_t MockSlider(void*, void*, uintptr_t, float v) {
    g_calls.push_back("slider");
    g_slider_val_seen = v;
    return 0x66;
}

uintptr_t MockHandler(void*, void*, void*, uintptr_t, uintptr_t, uintptr_t f, uintptr_t g7, uintptr_t h8) {
    g_calls.push_back((f == 6 && g7 == 7 && h8 == 8) ? "handler" : "handler-args-lost");
    return 0x99;
}

void MockBuild(void*) { g_calls.push_back("build"); }

void MockSetCount(void* L, uint32_t n) {
    g_calls.push_back("setcount");
    g_set_count_arg = n;
    *reinterpret_cast<uint32_t*>(reinterpret_cast<char*>(L) + pg::kListCount) = n;
}

void MockBar(void*) { g_calls.push_back("bar"); }
void MockThumb(void*) { g_calls.push_back("thumb"); }
uintptr_t MockRefresh(void*) { g_calls.push_back("refresh"); return 1; }
unsigned long MockThread() { return g_cur_thread; }
void MockNote(const char*, long, long, long) {}

uintptr_t MockLabel(void* c, const char* t, uintptr_t z, uintptr_t s) {
    g_calls.push_back("label");
    g_last_label = t ? t : "";
    g_last_label_ctl = c;
    g_last_label_args[0] = z;
    g_last_label_args[1] = s;
    return 0;
}

const char* MockStock(uint32_t row) {
    static const char* const kStock[7] = {"Zoom", "Roll", "Depth", "Blur", "Exposure", "Contrast", "Hide UI"};
    return (g_stock_fail || row > 6) ? nullptr : kStock[row];
}

void MockTurn(float d) {
    g_last_turn = d;
    ++g_turn_calls;
}

void MockSession() { ++g_sessions; }

void MockMove(float r, float f) {
    g_last_right = r;
    g_last_fwd = f;
    ++g_move_calls;
}

void MockStateNotify(const char* reason) {
    ++g_state_notifies;
    g_last_notify_reason = reason ? reason : "";
}

void MockPoseCtrlNotify() {
    ++g_pose_ctrl_notifies;
}

std::string Joined() {
    std::string s;
    for (const auto& c : g_calls) s += c + ",";
    return s;
}

bool Near(float a, float b) {
    const float d = a - b;
    return d < 0.01f && d > -0.01f;
}

}  // namespace

int main() {
    // 1. Verify C ABI service struct invariants.
    CHECK(sizeof(photo_pose_state_v1) >= offsetof(photo_pose_state_v1, pose_stop_seq) + sizeof(uint32_t));
    CHECK(sizeof(photo_pose_tick_stats_v1) >= sizeof(uint32_t) * 2 + sizeof(uint64_t) * 6);
    CHECK(sizeof(photo_pose_bridge_service_v1) >= offsetof(photo_pose_bridge_service_v1, set_pose_control) + sizeof(void*));
    CHECK(PHOTO_POSE_BRIDGE_API_VERSION == 1u);

    // 2. Verify inline pose / emotion / look-at table integrity and overlay combo bounds.
    CHECK(pt::kFamilyCount == 11);
    CHECK(pg::kEmotionCount == 23);
    CHECK(pg::kLookCount == 4);
    for (int i = 0; i < pt::kFamilyCount; ++i) {
        CHECK(pt::kFamilies[i] != nullptr && pt::kFamilies[i][0] != '\0');
        CHECK(pt::kFamilyFirst[i] < pt::kFamilyFirst[i + 1]);
    }
    const int total_poses = pt::kFamilyFirst[pt::kFamilyCount];
    CHECK(total_poses == static_cast<int>(sizeof(pt::kPoses) / sizeof(pt::kPoses[0])));
    CHECK(total_poses == 66);
    for (int i = 0; i < total_poses; ++i) {
        CHECK(pt::kPoses[i].label != nullptr && pt::kPoses[i].clip_path != nullptr);
        CHECK(std::strncmp(pt::kPoses[i].clip_path, "character/motion/", 17) == 0);
    }
    CHECK(std::strcmp(pt::kPoses[pt::kFamilyFirst[0]].clip_path,
                      "character/motion/1_pc/1_phm/cd_phm_basic_00_00_sit_stand_idle_00.paa") == 0);
    CHECK(std::strcmp(pt::kPoses[pt::kFamilyFirst[2]].clip_path,
                      "character/motion/1_pc/1_phm/cd_phm_basic_00_00_normal_stand_idle_004.paa") == 0);

    // Verify Overlay UI combo buffers fit strictly within BSX_OVERLAY_UI_MAX_ITEMS (256 bytes).
    size_t cat_bytes = 1;
    for (int i = 0; i < pt::kFamilyCount; ++i) cat_bytes += std::strlen(pt::kFamilies[i]) + 1;
    CHECK(cat_bytes <= BSX_OVERLAY_UI_MAX_ITEMS);

    size_t expr_bytes = 1;
    for (int i = 0; i < pg::kEmotionCount; ++i) expr_bytes += std::strlen(pg::kEmotions[i]) + 1;
    CHECK(expr_bytes <= BSX_OVERLAY_UI_MAX_ITEMS);

    size_t look_bytes = 1;
    for (int i = 0; i < pg::kLookCount; ++i) look_bytes += std::strlen(pg::kLooks[i]) + 1;
    CHECK(look_bytes <= BSX_OVERLAY_UI_MAX_ITEMS);

    // 3. Setup mock list, screen, and shared-vtable foreign screen.
    static uintptr_t vt_list[0x5B0 / 8] = {};
    static uintptr_t vt_list_other[0x5B0 / 8] = {};
    static uintptr_t vt_photo[4] = {0x1111, 0x2222, 0x3333, 0x4444};
    static uintptr_t vt_foreign[4] = {0x9999, 0xAAAA, 0xBBBB, 0xCCCC};

    vt_list[pg::kSlotBuild / 8] = reinterpret_cast<uintptr_t>(&MockBuild);
    vt_list[pg::kSlotSetCount / 8] = reinterpret_cast<uintptr_t>(&MockSetCount);
    vt_list[pg::kSlotBarSize / 8] = reinterpret_cast<uintptr_t>(&MockBar);
    vt_list[pg::kSlotThumbPos / 8] = reinterpret_cast<uintptr_t>(&MockThumb);
    std::memcpy(vt_list_other, vt_list, sizeof(vt_list));

    pg::g = {};
    pg::g.origOpen = &MockOpen;
    pg::g.origClose = &MockClose;
    pg::g.origRow = &MockRow;
    pg::g.origValue = &MockValue;
    pg::g.origSlider = &MockSlider;
    pg::g.origHandler = &MockHandler;
    pg::g.refresh = &MockRefresh;
    pg::g.thread = &MockThread;
    pg::g.note = &MockNote;
    pg::g.photoVtable = reinterpret_cast<uintptr_t>(vt_photo);
    pg::g.listVtable = reinterpret_cast<uintptr_t>(vt_list);
    pg::g.fnBuild = reinterpret_cast<uintptr_t>(&MockBuild);
    pg::g.fnSetCount = reinterpret_cast<uintptr_t>(&MockSetCount);
    pg::g.fnBarSize = reinterpret_cast<uintptr_t>(&MockBar);
    pg::g.fnThumbPos = reinterpret_cast<uintptr_t>(&MockThumb);
    pg::g.setLabel = &MockLabel;
    pg::g.stockLabel = &MockStock;
    pg::g.turn = &MockTurn;
    pg::g.sessionStart = &MockSession;
    pg::g.move = &MockMove;
    pg::g.onStateChanged = &MockStateNotify;
    pg::g.onPoseControlChanged = &MockPoseCtrlNotify;

    MockList L = {};
    L.vt = vt_list;
    MockScreen S = {};
    S.vt = vt_photo;
    S.list = &L;
    MockScreen Foreign = {};
    Foreign.vt = vt_foreign;
    Foreign.list = &L;
    int ctl = 0;

    static uint8_t item[0x100] = {}, script[0x100] = {}, slider[0x200] = {};
    static int text_ctl = 0;
    *reinterpret_cast<void**>(item + pg::kItemScript) = script;
    *reinterpret_cast<void**>(script + pg::kScriptContent) = slider;
    *reinterpret_cast<void**>(slider + pg::kSliderText) = &text_ctl;
    *reinterpret_cast<float*>(slider + pg::kSliderValue) = 0.25f;
    *reinterpret_cast<float*>(slider + pg::kSliderMin) = 0.0f;
    *reinterpret_cast<float*>(slider + pg::kSliderMax) = 1.0f;

    static uint8_t item_c[0x100] = {}, script_c[0x100] = {}, check_c[0x100] = {};
    static int text_ctl_c = 0;
    *reinterpret_cast<void**>(item_c + pg::kItemScript) = script_c;
    script_c[pg::kScriptKind] = 1;
    *reinterpret_cast<void**>(script_c + pg::kScriptContent) = check_c;
    *reinterpret_cast<void**>(check_c + pg::kCheckText) = &text_ctl_c;

    ListField(L, pg::kListVisible) = 7;
    ListField(L, pg::kListCount) = 7;

    // Key before open: ignored.
    g_calls.clear();
    CHECK(!pg::KeyPress());
    CHECK(Joined().empty());
    CHECK(pg::g.keysWhileClosed == 1);

    // Foreign screen with different vtable passes directly to origOpen without touching pg::g.
    g_calls.clear();
    CHECK(pg::OpenWrapper(&Foreign) == 0x1234);
    CHECK(Joined() == "open,");
    CHECK(!pg::g.open);
    CHECK(pg::g.opens == 0);

    // Real photo screen open.
    g_calls.clear();
    CHECK(pg::OpenWrapper(&S) == 0x1234);
    CHECK(Joined() == "open,");
    CHECK(pg::g.page == 0);
    CHECK(pg::g.open);
    CHECK(pg::g.uiThread == 11);
    CHECK(g_screen_at_open == &S);
    CHECK(g_sessions == 1);
    CHECK(g_last_notify_reason == "open");

    // Foreign screen on shared UI slots must not alter pg::g even while photo mode is open.
    g_calls.clear();
    CHECK(pg::ValueWrapper(&Foreign, &item, 0, 0) == 0x55);
    CHECK(Joined() == "value,");
    g_calls.clear();
    CHECK(pg::SliderWrapper(&Foreign, slider, 2, 0.5f) == 0x66);
    CHECK(Joined() == "slider,");

    // Handler forwards all args on page 0.
    g_calls.clear();
    CHECK(pg::HandlerWrapper(&S, nullptr, &ctl, 0, 5, 6, 7, 8) == 0x99);
    CHECK(Joined() == "handler,");
    CHECK(pg::g.page == 0);

    // Page 0 fill & focus markers.
    g_calls.clear();
    pg::RowWrapper(&S, &L, 0, &item, 2);
    CHECK(g_row_index == 2);
    CHECK(Joined() == "row,");
    g_calls.clear();
    pg::RowWrapper(&S, &L, 0, &item, 0);
    CHECK(g_row_index == 0);
    CHECK(Joined() == "row,label,");
    CHECK(g_last_label == "> Zoom");
    CHECK(g_last_label_ctl == &text_ctl);
    CHECK(g_last_label_args[0] == 0 && g_last_label_args[1] == 6);

    g_calls.clear();
    pg::RowWrapper(&S, &L, 1, &item, 3);
    CHECK(g_last_label == "> Blur");
    pg::RowWrapper(&S, &L, 2, &item, 3);
    CHECK(g_last_label == "Blur");
    pg::RowWrapper(&S, &L, 1, &item_c, 6);
    CHECK(g_last_label == "> Hide UI");
    CHECK(g_last_label_ctl == &text_ctl_c);

    // Stock name failure leaves label untouched.
    g_stock_fail = true;
    g_calls.clear();
    pg::RowWrapper(&S, &L, 1, &item, 1);
    CHECK(Joined() == "row,");
    g_stock_fail = false;

    // Key on another thread is ignored.
    g_cur_thread = 22;
    g_calls.clear();
    CHECK(!pg::KeyPress());
    CHECK(pg::g.keysOtherThread == 1);
    g_cur_thread = 11;

    // Key on UI thread switches to Page 1 (Pose).
    ListField(L, pg::kListFocus) = 5;
    ListField(L, pg::kListSavedFocus) = 5;
    ListField(L, pg::kListScroll) = 1;
    g_calls.clear();
    CHECK(pg::KeyPress());
    CHECK(Joined() == "build,setcount,bar,thumb,refresh,");
    CHECK(pg::g.page == 1);
    CHECK(g_set_count_arg == 7);
    CHECK(ListField(L, pg::kListVisible) == 7);
    CHECK(ListField(L, pg::kListFocus) == 0);

    // Fill all 7 rows on Page 1.
    static uint8_t it[7][0x100] = {}, sc[7][0x100] = {}, sl[7][0x200] = {};
    static int tx[7] = {};
    for (int i = 0; i < 7; ++i) {
        *reinterpret_cast<void**>(it[i] + pg::kItemScript) = sc[i];
        *reinterpret_cast<void**>(sc[i] + pg::kScriptContent) = sl[i];
        *reinterpret_cast<void**>(sl[i] + pg::kSliderText) = &tx[i];
        *reinterpret_cast<float*>(sl[i] + pg::kSliderValue) = (i == 6) ? 0.0f : 0.25f;
        *reinterpret_cast<float*>(sl[i] + pg::kSliderMax) = 1.0f;
    }
    static const uintptr_t kExpectedRecipe[7] = {3, 3, 3, 3, 3, 4, 4};
    static const char* const kExpectedLabels[7] = {
        "Category: Sitting (1/11)",
        "Pose: Sitting crouch idle 1 (1/6)",
        "Expression: normal (1/23)",
        "Look At Camera: Off",
        "Rotate",
        "Left / Right",
        "Close / Far"
    };
    for (int i = 0; i < 7; ++i) {
        g_calls.clear();
        pg::RowWrapper(&S, &L, 0, it[i], i);
        CHECK(g_row_index == kExpectedRecipe[i]);
        CHECK(Joined() == "row,label,");
        CHECK(g_last_label == (i == 0 ? std::string("> ") + kExpectedLabels[0] : std::string(kExpectedLabels[i])));
        CHECK(g_last_label_ctl == &tx[i]);
    }

    // Category / Pose / Expression / Look-At stepping (activates pose on cat/pose change).
    g_calls.clear();
    CHECK(!pg::g.poseActive);
    CHECK(pg::SliderWrapper(&S, sl[0], 2, 0.2525f) == 0);
    CHECK(pg::g.cat == 1 && pg::g.pose == 0 && pg::g.poseActive);
    CHECK(Joined() == "label,label,");
    CHECK(g_last_label == "Pose: Supine ground rest 1 (1/6)");

    pg::SliderWrapper(&S, sl[0], 2, 0.25f);
    CHECK(pg::g.cat == 0);
    pg::SliderWrapper(&S, sl[0], 2, 0.20f);
    CHECK(pg::g.cat == 10);
    pg::SliderWrapper(&S, sl[0], 2, 0.90f);
    CHECK(pg::g.cat == 0);

    pg::SliderWrapper(&S, sl[1], 2, 0.20f);
    CHECK(pg::g.pose == 5);
    pg::SliderWrapper(&S, sl[1], 2, 0.30f);
    CHECK(pg::g.pose == 0);
    pg::SliderWrapper(&S, sl[1], 2, 0.40f);
    CHECK(pg::g.pose == 1);
    CHECK(g_last_label == "> Pose: Meditation cross-legged (2/6)");

    pg::SliderWrapper(&S, sl[2], 2, 0.30f);
    CHECK(pg::g.expr == 1);
    CHECK(g_last_label == "> Expression: happy (2/23)");

    pg::SliderWrapper(&S, sl[3], 2, 0.20f);
    CHECK(pg::g.look == 3);
    CHECK(g_last_label == "> Look At Camera: All");

    // Rotate & Move sliders.
    g_calls.clear();
    CHECK(pg::SliderWrapper(&S, sl[4], 2, 0.50f) == 0);
    CHECK(g_turn_calls == 1 && Near(g_last_turn, 90.0f));
    pg::SliderWrapper(&S, sl[6], 2, 0.90f);
    CHECK(g_move_calls == 1 && Near(g_last_fwd, 3.6f) && Near(g_last_right, 0.0f));

    // Programmatic selection, pose control, and transform helpers.
    g_calls.clear();
    CHECK(pg::apply_selection_state(2, 1, 10, 2, true));
    CHECK(pg::g.cat == 2 && pg::g.pose == 1 && pg::g.expr == 10 && pg::g.look == 2);
    CHECK(std::string(pg::CurrentCategoryName()) == "Standing");
    CHECK(std::string(pg::CurrentEmotionName()) == "arrogant");
    CHECK(std::string(pg::CurrentLookName()) == "Head");
    CHECK(Joined() == "label,label,label,label,");

    // Pose control state (active, paused, stop_now).
    CHECK(pg::apply_pose_control_state(true, true, false));
    CHECK(pg::g.poseActive && pg::g.posePaused);
    const uint32_t stop_before = pg::g.poseStopSeq;
    CHECK(pg::apply_pose_control_state(false, false, true));
    CHECK(!pg::g.poseActive && !pg::g.posePaused && pg::g.poseStopSeq == stop_before + 1);

    // Out-of-range clamping on apply_selection_state & apply_transform_state.
    CHECK(pg::apply_selection_state(999, 999, -5, 99, false));
    CHECK(pg::g.cat == 10);
    CHECK(pg::g.pose == pg::PoseCountIn(10) - 1);
    CHECK(pg::g.expr == 0);
    CHECK(pg::g.look == 3);

    CHECK(pg::apply_transform_state(500.0f, -10.0f, 10.0f));
    CHECK(Near(pg::g.turnDeg, 360.0f));
    CHECK(Near(pg::g.moveRight, -pg::kMoveSpan));
    CHECK(Near(pg::g.moveFwd, pg::kMoveSpan));
    CHECK(g_turn_calls == 2 && g_move_calls == 2);

    // Reset restores zeroed state and triggers turn(0) & move(0,0).
    pg::apply_pose_control_state(true, true, false);
    pg::reset_pose_state();
    CHECK(pg::g.cat == 0 && pg::g.pose == 0 && pg::g.expr == 0 && pg::g.look == 0);
    CHECK(!pg::g.poseActive && !pg::g.posePaused);
    CHECK(Near(pg::g.turnDeg, 0.0f) && Near(pg::g.moveRight, 0.0f) && Near(pg::g.moveFwd, 0.0f));
    CHECK(g_turn_calls == 3 && Near(g_last_turn, 0.0f));
    CHECK(g_move_calls == 3 && Near(g_last_right, 0.0f) && Near(g_last_fwd, 0.0f));

    // Close on Page 1 restores visible=7, page=0, open=false, and stops active pose/pause.
    pg::apply_pose_control_state(true, true, false);
    pg::apply_transform_state(45.0f, 1.0f, -1.0f);
    CHECK(pg::CloseWrapper(&S) == 0x4321);
    CHECK(!pg::g.open && pg::g.page == 0 && ListField(L, pg::kListVisible) == 7);
    CHECK(!pg::g.poseActive && !pg::g.posePaused);
    CHECK(Near(pg::g.turnDeg, 0.0f) && Near(pg::g.moveRight, 0.0f) && Near(pg::g.moveFwd, 0.0f));
    CHECK(g_last_notify_reason == "close");

    // Standalone transforms work while Photo Mode is closed when allowStandaloneTransform is true.
    pg::g.allowStandaloneTransform = true;
    const long turns_before = g_turn_calls;
    const long moves_before = g_move_calls;
    CHECK(pg::apply_transform_state(30.0f, 0.5f, -0.25f));
    CHECK(g_turn_calls == turns_before + 1 && Near(g_last_turn, 30.0f));
    CHECK(g_move_calls == moves_before + 1 && Near(g_last_right, 0.5f) && Near(g_last_fwd, -0.25f));
    pg::reset_pose_state();
    CHECK(g_turn_calls == turns_before + 2 && Near(g_last_turn, 0.0f));
    CHECK(g_move_calls == moves_before + 2 && Near(g_last_right, 0.0f) && Near(g_last_fwd, 0.0f));
    CHECK(Near(pg::g.turnDeg, 0.0f) && Near(pg::g.moveRight, 0.0f) && Near(pg::g.moveFwd, 0.0f));

    // Phase 4: pose restart guard never restarts Layer 1 when only expr/lookat/yaw/speed changes.
    CHECK(!pb4::should_restart_pose_playback(true, true, false, true));
    CHECK(pb4::should_restart_pose_playback(false, true, false, false));
    CHECK(pb4::should_restart_pose_playback(true, true, true, true));
    CHECK(pb4::should_restart_pose_playback(true, true, false, false));
    CHECK(!pb4::should_restart_pose_playback(true, false, true, true));

    // Phase 4: timeline scrub clamping.
    CHECK(Near(pb4::clamp_scrub_time(-0.5f, 3.0f), 0.0f));
    CHECK(Near(pb4::clamp_scrub_time(0.25f, 4.0f), 1.0f));
    CHECK(Near(pb4::clamp_scrub_time(1.5f, 2.5f), 2.5f));
    CHECK(Near(pb4::clamp_scrub_time(0.5f, 0.0f), 0.0f));

    // Phase 4: row-major 4x4 matrix multiply, FromToRotation, Euler, and world-to-local delta conversion.
    pb4::Mat44 parent_w = pb4::mat44_identity();
    parent_w.m[3][0] = 10.0f;
    parent_w.m[3][1] = 2.0f;
    parent_w.m[3][2] = -5.0f;
    float rot_y90[3][3]{};
    pb4::euler_deg_to_mat3x3(0.0f, 90.0f, 0.0f, rot_y90);
    pb4::Mat44 local_bone = pb4::mat44_identity();
    local_bone.m[3][0] = 1.0f;
    local_bone.m[3][1] = 0.5f;
    local_bone.m[3][2] = 0.0f;
    pb4::apply_local_prerot_3x3(local_bone, rot_y90);
    CHECK(Near(local_bone.m[3][0], 1.0f) && Near(local_bone.m[3][1], 0.5f) && Near(local_bone.m[3][2], 0.0f));
    pb4::Mat44 combined_w = pb4::mat44_mul(local_bone, parent_w);
    CHECK(Near(combined_w.m[3][0], 11.0f) && Near(combined_w.m[3][1], 2.5f) && Near(combined_w.m[3][2], -5.0f));

    // Quaternion FromToRotation mapped into row-vector 3x3 matrix rotates u exactly onto v.
    const pb4::Vec3 u = pb4::vec3_normalize({0.2f, 1.0f, -0.4f});
    const pb4::Vec3 v = pb4::vec3_normalize({-0.7f, 0.3f, 0.65f});
    const pb4::Quat q_uv = pb4::quat_from_to(u, v);
    float r_uv[3][3]{};
    pb4::quat_to_mat3x3(q_uv, r_uv);
    pb4::Mat44 m_uv = pb4::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m_uv.m[i][j] = r_uv[i][j];
    const pb4::Vec3 u_rot = pb4::mat44_transform_dir(m_uv, u);
    CHECK(Near(u_rot.x, v.x) && Near(u_rot.y, v.y) && Near(u_rot.z, v.z));

    // Antiparallel 180-degree FromToRotation produces valid unit quaternion flipping u -> -u.
    const pb4::Vec3 z_neg = {0.0f, 0.0f, -1.0f};
    const pb4::Vec3 z_pos = {0.0f, 0.0f, 1.0f};
    float r_180[3][3]{};
    pb4::quat_to_mat3x3(pb4::quat_from_to(z_neg, z_pos), r_180);
    pb4::Mat44 m_180 = pb4::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            m_180.m[i][j] = r_180[i][j];
    const pb4::Vec3 z_flipped = pb4::mat44_transform_dir(m_180, z_neg);
    CHECK(Near(z_flipped.x, 0.0f) && Near(z_flipped.y, 0.0f) && Near(z_flipped.z, 1.0f));

    // World-space delta rotation applied to local bone via R_bw * R_w * R_bw^T yields desired world rotation.
    float rot_x45[3][3]{};
    pb4::euler_deg_to_mat3x3(45.0f, 30.0f, -15.0f, rot_x45);
    pb4::Mat44 bw = pb4::mat44_identity();
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            bw.m[i][j] = rot_x45[i][j];
    pb4::Mat44 loc = bw;
    pb4::apply_world_delta_to_local(loc, bw, r_uv);
    const pb4::Vec3 world_out = pb4::mat44_transform_dir(loc, {0.2f / pb4::vec3_len({0.2f, 1.0f, -0.4f}), 0.0f, 0.0f});
    CHECK(std::isfinite(world_out.x));
    const pb4::Vec3 orig_test_dir = pb4::mat44_transform_dir(bw, {0.0f, 0.0f, -1.0f});
    const pb4::Quat q_test = pb4::quat_from_to(orig_test_dir, v);
    float r_test[3][3]{};
    pb4::quat_to_mat3x3(q_test, r_test);
    pb4::Mat44 loc2 = bw;
    pb4::apply_world_delta_to_local(loc2, bw, r_test);
    const pb4::Vec3 after_dir = pb4::mat44_transform_dir(loc2, {0.0f, 0.0f, -1.0f});
    CHECK(Near(after_dir.x, v.x) && Near(after_dir.y, v.y) && Near(after_dir.z, v.z));

    // Phase 4: lua_bones.ini parser and bridge_bones.ini formatter.
    const char* bones_ini =
        "[BoneGizmo]\n"
        "GizmoActive=1\n"
        "SelectedSlot=4\n"
        "RootOffX=0.250\n"
        "RootOffY=9.000\n"
        "RootOffZ=-0.100\n"
        "B0=10.5,-20.25,30.0\n"
        "B4=-250.0,45.0,300.0\n"
        "Seq=42\n";
    pb4::LuaBonesState bs{};
    pb4::parse_lua_bones_ini(bones_ini, std::strlen(bones_ini), bs);
    CHECK(bs.gizmo_active);
    CHECK(bs.selected_slot == 4);
    CHECK(Near(bs.root_off[0], 0.25f) && Near(bs.root_off[1], 1.5f) && Near(bs.root_off[2], -0.10f));
    CHECK(Near(bs.pyr_deg[0][0], 10.5f) && Near(bs.pyr_deg[0][1], -20.25f) && Near(bs.pyr_deg[0][2], 30.0f));
    CHECK(Near(bs.pyr_deg[4][0], -180.0f) && Near(bs.pyr_deg[4][1], 45.0f) && Near(bs.pyr_deg[4][2], 180.0f));
    CHECK(bs.seq == 42u);
    CHECK(bs.has_any_override());

    const char* reset_ini = "[BoneGizmo]\nResetAll=1\nSeq=43\n";
    pb4::parse_lua_bones_ini(reset_ini, std::strlen(reset_ini), bs);
    CHECK(!bs.has_any_override());
    CHECK(bs.seq == 43u);

    pb4::Vec3 pos[pb4::kBoneSlotCount]{};
    for (int i = 0; i < pb4::kBoneSlotCount; ++i) {
        pos[i] = {static_cast<float>(i), 1.5f, -2.0f};
    }
    char out_ini[2048]{};
    const int out_len = pb4::format_bridge_bones_ini(
        out_ini, sizeof(out_ini), 19u, 4, pos,
        {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, 99u);
    CHECK(out_len > 0);
    CHECK(std::strstr(out_ini, "[BoneWorld]") != nullptr);
    CHECK(std::strstr(out_ini, "ResolvedCount=19") != nullptr);
    CHECK(std::strstr(out_ini, "SelectedSlot=4") != nullptr);
    CHECK(std::strstr(out_ini, "P18=18.0000,1.5000,-2.0000") != nullptr);
    CHECK(std::strstr(out_ini, "SelAxisZ=0.00000,0.00000,1.00000") != nullptr);
    CHECK(std::strstr(out_ini, "Seq=99") != nullptr);

    // Phase 4.1: Lua sync session & stale-sequence handling.
    {
        uint64_t ack_seq = 153;
        std::string last_sid;
        bool new_sess = false;
        // Zero seq rejected.
        CHECK(!pb4::should_accept_lua_sync(0, "100_1", ack_seq, last_sid, new_sess));
        CHECK(!new_sess && ack_seq == 153);
        // Stale 153 -> new Lua process starts at Seq=1 with SessionId.
        CHECK(pb4::should_accept_lua_sync(1, "100_1", ack_seq, last_sid, new_sess));
        CHECK(new_sess && last_sid == "100_1" && ack_seq == 0);
        ack_seq = 1;
        // Duplicate Seq=1 in same session rejected.
        CHECK(!pb4::should_accept_lua_sync(1, "100_1", ack_seq, last_sid, new_sess));
        CHECK(!new_sess);
        // Next Seq=2 in same session accepted (not new session).
        CHECK(pb4::should_accept_lua_sync(2, "100_1", ack_seq, last_sid, new_sess));
        CHECK(!new_sess);
        ack_seq = 2;
        // DevMode reload with new SessionId (even if seq >= ack_seq) accepted as new session.
        CHECK(pb4::should_accept_lua_sync(10, "100_99", ack_seq, last_sid, new_sess));
        CHECK(new_sess && last_sid == "100_99" && ack_seq == 0);
        ack_seq = 10;
        // Seq decrease without SessionId also triggers new session reset.
        CHECK(pb4::should_accept_lua_sync(1, "", ack_seq, last_sid, new_sess));
        CHECK(new_sess && last_sid.empty() && ack_seq == 0);
    }

    // Phase 5: LuaBonesState.has_seq partial-read guard, scrub end limit, morph track payload, wind vector math.
    {
        pb4::LuaBonesState partial{};
        const char* partial_ini = "[BoneGizmo]\nGizmoActive=1\nSelectedSlot=2\n";
        pb4::parse_lua_bones_ini(partial_ini, std::strlen(partial_ini), partial);
        CHECK(!partial.has_seq);
        pb4::parse_lua_bones_ini("[BoneGizmo]\nSeq=7\n", 18, partial);
        CHECK(partial.has_seq && partial.seq == 7u);

        CHECK(Near(pb4::scrub_end_limit(2.0f), 1.998f));
        CHECK(pb4::clamp_scrub_time(1.0f, pb4::scrub_end_limit(2.0f)) < 2.0f);
        CHECK(Near(pb4::scrub_end_limit(0.0f), 0.0f));

        CHECK(!pb4::is_valid_anim_track_payload(0, 0));
        CHECK(pb4::is_valid_anim_track_payload(0, 256));
        CHECK(pb4::is_valid_anim_track_payload(4, 0));

        const pb4::Vec3 w0 = pb4::wind_dir_to_vec3(0.0f, 10.0f, 2.5f);
        CHECK(Near(w0.x, 10.0f) && Near(w0.y, 2.5f) && Near(w0.z, 0.0f));
        const pb4::Vec3 w90 = pb4::wind_dir_to_vec3(90.0f, 45.0f, -20.0f);
        CHECK(Near(w90.x, 0.0f) && Near(w90.y, -20.0f) && Near(w90.z, 45.0f));
        const pb4::Vec3 wclamp = pb4::wind_dir_to_vec3(0.0f, 80.0f, 35.0f);
        CHECK(Near(wclamp.x, 50.0f) && Near(wclamp.y, 20.0f) && Near(wclamp.z, 0.0f));

        CHECK(Near(pb4::clampf(5.0f, 0.0f, 3.0f), 3.0f));
        CHECK(Near(pb4::clampf(-1.0f, 0.0f, 3.0f), 0.0f));
        CHECK(Near(pb4::clampf(7.5f, -5.0f, 5.0f), 5.0f));
        CHECK(Near(pb4::clampf(-7.5f, -5.0f, 5.0f), -5.0f));
    }

    // Phase 5.2: bone_world_changed deduplication for zero-disk contention.
    {
        pb4::BoneWorldData bw1{};
        bw1.resolved_count = 19;
        bw1.selected_slot = 4;
        bw1.positions[4] = {1.0f, 2.0f, 3.0f};
        pb4::BoneWorldData bw2 = bw1;
        CHECK(!pb4::bone_world_changed(bw1, bw2, 0.001f));
        bw2.positions[4].x += 0.0005f;
        CHECK(!pb4::bone_world_changed(bw1, bw2, 0.001f));
        bw2.positions[4].x += 0.002f;
        CHECK(pb4::bone_world_changed(bw1, bw2, 0.001f));
        bw2 = bw1;
        bw2.selected_slot = 5;
        CHECK(pb4::bone_world_changed(bw1, bw2, 0.001f));
        bw2 = bw1;
        bw2.sel_x.y += 0.01f;
        CHECK(pb4::bone_world_changed(bw1, bw2, 0.001f));
    }

    // Phase 5.3: RAM Timeline scrub heuristics & pose fade helpers.
    {
        CHECK(pb4::is_pose_effectively_paused(true, 1.0f));
        CHECK(pb4::is_pose_effectively_paused(false, 0.0f));
        CHECK(pb4::is_pose_effectively_paused(false, 0.00005f));
        CHECK(!pb4::is_pose_effectively_paused(false, 0.5f));
        CHECK(pb4::is_pose_effectively_paused(false, std::numeric_limits<float>::quiet_NaN()));

        // Tiny jitter <= 0.0005f ignored.
        CHECK(!pb4::should_trigger_ram_timeline_scrub(0.50f, 0.5004f, true, 1.0f, true, 2.5f, 5.0f));
        // Paused or zero-speed scrub accepts small deltas.
        CHECK(pb4::should_trigger_ram_timeline_scrub(0.50f, 0.502f, true, 1.0f, true, 2.5f, 5.0f));
        CHECK(pb4::should_trigger_ram_timeline_scrub(0.50f, 0.502f, false, 0.0f, true, 2.5f, 5.0f));
        // Playing normally tracking pose_time_sec / pose_dur_sec does not falsely scrub.
        CHECK(!pb4::should_trigger_ram_timeline_scrub(0.18f, 0.205f, false, 1.0f, true, 1.0f, 5.0f));
        // Loop wraparound 0.99 -> 0.01 when pose_time_sec = 0.05 / 5.0 does not falsely scrub.
        CHECK(!pb4::should_trigger_ram_timeline_scrub(0.99f, 0.01f, false, 1.0f, true, 0.05f, 5.0f));
        // Sudden drag jump while playing triggers scrub.
        CHECK(pb4::should_trigger_ram_timeline_scrub(0.20f, 0.65f, false, 1.0f, true, 1.0f, 5.0f));

        CHECK(Near(pb4::pose_play_fade_time(true, 1.0f, 0.05f), 0.0f));
        CHECK(Near(pb4::pose_play_fade_time(false, 0.0f, 0.05f), 0.0f));
        CHECK(Near(pb4::pose_play_fade_time(false, 0.00005f, 0.10f), 0.0f));
        CHECK(Near(pb4::pose_play_fade_time(false, 0.5f, 0.05f), 0.05f));
    }

    // Phase 6: RAM scrub token parser, IK command parser, anatomical limits, 2-bone IK solver, LuaBonesState IK INI.
    {
        uint32_t seq = 0;
        CHECK(pb4::parse_ram_scrub_seq("Time: 1.25s / 5.00s | Yaw: 0.0 | XZ: 0.00, 0.00 [s42]", &seq) && seq == 42u);
        CHECK(!pb4::parse_ram_scrub_seq("Time: 1.25s / 5.00s [s-5]", &seq));
        CHECK(!pb4::parse_ram_scrub_seq("Time: 1.25s / 5.00s", &seq));

        float pyr[3] = {175.0f, -170.0f, 95.0f};
        pb4::clamp_bone_pyr_anatomical(3, pyr);  // Neck +/-45, +/-60, +/-35
        CHECK(Near(pyr[0], 45.0f) && Near(pyr[1], -60.0f) && Near(pyr[2], 35.0f));

        pb4::IkCommand cmd{};
        CHECK(pb4::parse_ram_ik_command("IK:SET:0:1.250,-0.500,2.750 [i17]", &cmd));
        CHECK(cmd.kind == pb4::IkCommand::Set && cmd.chain == 0 && cmd.seq == 17u);
        CHECK(Near(cmd.pos.x, 1.25f) && Near(cmd.pos.y, -0.5f) && Near(cmd.pos.z, 2.75f));

        CHECK(pb4::parse_ram_ik_command("IK:CLR:2 [i18]", &cmd));
        CHECK(cmd.kind == pb4::IkCommand::ClearOne && cmd.chain == 2 && cmd.seq == 18u);

        CHECK(pb4::parse_ram_ik_command("IK:CLR:ALL [i19]", &cmd));
        CHECK(cmd.kind == pb4::IkCommand::ClearAll && cmd.seq == 19u);

        CHECK(!pb4::parse_ram_ik_command("IK: off", &cmd) && cmd.kind == pb4::IkCommand::None);
        CHECK(!pb4::parse_ram_ik_command("IK:SET:9:0,0,0 [i1]", &cmd));

        pb4::Vec3 mid_des{}, end_clamped{};
        const pb4::Vec3 p_root{0.0f, 1.0f, 0.0f};
        const pb4::Vec3 p_mid{0.3f, 1.0f, 0.0f};
        const pb4::Vec3 p_end{0.6f, 1.0f, 0.0f};
        const pb4::Vec3 target{0.4f, 1.0f, 0.25f};
        CHECK(pb4::solve_two_bone_ik_world(p_root, p_mid, p_end, target, {0.0f, 0.0f, -1.0f}, true, &mid_des, &end_clamped));
        const float l1_out = pb4::vec3_len({mid_des.x - p_root.x, mid_des.y - p_root.y, mid_des.z - p_root.z});
        const float l2_out = pb4::vec3_len({end_clamped.x - mid_des.x, end_clamped.y - mid_des.y, end_clamped.z - mid_des.z});
        CHECK(std::fabs(l1_out - 0.3f) < 0.002f && std::fabs(l2_out - 0.3f) < 0.002f);
        CHECK(std::fabs(end_clamped.x - target.x) < 0.002f && std::fabs(end_clamped.z - target.z) < 0.002f);

        // Over-extended target clamped below L1+L2.
        CHECK(pb4::solve_two_bone_ik_world(p_root, p_mid, p_end, {5.0f, 1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, true, &mid_des, &end_clamped));
        const float reach = pb4::vec3_len({end_clamped.x - p_root.x, end_clamped.y - p_root.y, end_clamped.z - p_root.z});
        CHECK(reach < 0.6f && reach > 0.58f);

        pb4::LuaBonesState ik_bs{};
        const char* ik_ini = "[BoneGizmo]\nAnatomicalLimits=0\nIK1=1,1.0,2.0,-3.0\nSeq=50\n";
        pb4::parse_lua_bones_ini(ik_ini, std::strlen(ik_ini), ik_bs);
        CHECK(!ik_bs.anatomical_limits && ik_bs.ik[1].active && ik_bs.has_any_override());
        CHECK(Near(ik_bs.ik[1].world_pos.x, 1.0f) && Near(ik_bs.ik[1].world_pos.z, -3.0f));
        pb4::parse_lua_bones_ini("[BoneGizmo]\nResetAll=1\nSeq=51\n", 26, ik_bs);
        CHECK(!ik_bs.anatomical_limits && !ik_bs.ik[1].active && !ik_bs.has_any_override());

        // Phase 7: Idle prop prefab path matcher.
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_boardpaper_0131.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_notepad_0001.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_feather_pen_0002.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_abacus_0001.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools/cd_t0000_gray_mane_token_0001.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/prefab/6_object/tools_background/cd_t0000_books_0005.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/character/SequencePrefab/01_Tool/cd_ani_cd_t0000_hammer_0003.prefab"));
        CHECK(pb4::is_idle_prop_prefab_path("/object/cd_gimmick/00_common/attach/gimmick_attach_pigeon_letter_01.prefab"));
        CHECK(!pb4::is_idle_prop_prefab_path("/character/prefab/1_pc/01_phm/armor/19_cloak/cd_phm_00_cloak_wolf_0001.prefab"));
        CHECK(!pb4::is_idle_prop_prefab_path(nullptr));
        CHECK(!pb4::is_idle_prop_prefab_path(""));
    }

    // Phase 7: Independent Studio Lights (sRGB, light quat, RAM parser, struct builder).
    {
        CHECK(std::fabs(pb4::srgb_u8_to_linear(0) - 0.0f) < 1e-6f);
        CHECK(std::fabs(pb4::srgb_u8_to_linear(255) - 1.0f) < 1e-6f);
        CHECK(std::fabs(pb4::srgb_u8_to_linear(128) - 0.2158605f) < 0.002f);

        float q0[4]{};
        pb4::yaw_pitch_to_light_quat(0.0f, 0.0f, q0);
        CHECK(std::fabs(q0[0]) < 1e-5f && std::fabs(q0[1]) < 1e-5f &&
              std::fabs(q0[2]) < 1e-5f && std::fabs(q0[3] - 1.0f) < 1e-5f);

        auto rot_z = [](const float q[4]) -> pb4::Vec3 {
            float m[3][3]{};
            pb4::quat_to_mat3x3({q[0], q[1], q[2], q[3]}, m);
            return {m[2][0], m[2][1], m[2][2]};
        };

        float qy[4]{};
        pb4::yaw_pitch_to_light_quat(90.0f, 0.0f, qy);
        const pb4::Vec3 fwd_y = rot_z(qy);
        CHECK(std::fabs(fwd_y.x - 1.0f) < 1e-4f && std::fabs(fwd_y.y) < 1e-4f && std::fabs(fwd_y.z) < 1e-4f);

        float q180[4]{};
        pb4::yaw_pitch_to_light_quat(180.0f, 0.0f, q180);
        const pb4::Vec3 fwd_180 = rot_z(q180);
        CHECK(std::fabs(fwd_180.x) < 1e-4f && std::fabs(fwd_180.y) < 1e-4f && std::fabs(fwd_180.z + 1.0f) < 1e-4f);

        float qp[4]{};
        pb4::yaw_pitch_to_light_quat(0.0f, 45.0f, qp);
        const pb4::Vec3 fwd_p = rot_z(qp);
        CHECK(std::fabs(fwd_p.x) < 1e-4f &&
              std::fabs(fwd_p.y - 0.7071068f) < 1e-4f &&
              std::fabs(fwd_p.z - 0.7071068f) < 1e-4f);

        int slot = -1;
        pb4::StudioLightState st{};
        CHECK(pb4::parse_ram_studio_light(
            "L1:1,1,1.5,2.25,-3.0,255,214,170,25.0,15.0,0.2,1.6,0.9,45,-15,1",
            &slot, &st));
        CHECK(slot == 0 && st.enabled && st.kind == 1);
        CHECK(std::fabs(st.pos[0] - 1.5f) < 1e-4f &&
              std::fabs(st.pos[1] - 2.25f) < 1e-4f &&
              std::fabs(st.pos[2] + 3.0f) < 1e-4f);
        CHECK(st.r == 255 && st.g == 214 && st.b == 170);
        CHECK(std::fabs(st.intensity - 25.0f) < 1e-4f &&
              std::fabs(st.range - 15.0f) < 1e-4f &&
              std::fabs(st.softness - 0.2f) < 1e-4f);
        CHECK(std::fabs(st.width - 1.6f) < 1e-4f &&
              std::fabs(st.height - 0.9f) < 1e-4f &&
              std::fabs(st.yaw_deg - 45.0f) < 1e-4f &&
              std::fabs(st.pitch_deg + 15.0f) < 1e-4f &&
              st.two_side);

        CHECK(pb4::parse_ram_studio_light("L2: OFF", &slot, &st) && slot == 1 && !st.enabled);
        CHECK(pb4::parse_ram_studio_light("L3: 0", &slot, &st) && slot == 2 && !st.enabled);
        CHECK(pb4::parse_ram_studio_light(
                  "L1:0,2,0,0,0,128,64,32,5,8,0.1,1,1,0,0,0", &slot, &st) &&
              slot == 0 && !st.enabled && st.kind == 2 && !st.two_side);
        CHECK(pb4::parse_ram_studio_light(
                  "L3:1,99,0,1,2,300,-5,10,999,0.01,99,0.01,99,-400,200,1", &slot, &st) &&
              slot == 2 && st.enabled && st.kind == 4 &&
              st.r == 255 && st.g == 0 && st.b == 10 &&
              std::fabs(st.intensity - 200.0f) < 1e-4f &&
              std::fabs(st.range - 0.5f) < 1e-4f &&
              std::fabs(st.softness - 3.0f) < 1e-4f &&
              std::fabs(st.width - 0.1f) < 1e-4f &&
              std::fabs(st.height - 10.0f) < 1e-4f &&
              std::fabs(st.yaw_deg + 180.0f) < 1e-4f &&
              std::fabs(st.pitch_deg - 89.0f) < 1e-4f);

        CHECK(!pb4::parse_ram_studio_light(nullptr, &slot, &st));
        CHECK(!pb4::parse_ram_studio_light("L4: OFF", &slot, &st));
        CHECK(!pb4::parse_ram_studio_light("L1:1,2,3", &slot, &st));
        CHECK(!pb4::parse_ram_studio_light("Time: 0.00 / 1.00s [s1]", &slot, &st));

        auto rd_u32 = [](const uint8_t* p, size_t off) {
            uint32_t v = 0;
            std::memcpy(&v, p + off, sizeof(v));
            return v;
        };
        auto rd_f32 = [](const uint8_t* p, size_t off) {
            float v = 0.0f;
            std::memcpy(&v, p + off, sizeof(v));
            return v;
        };
        auto rd_ptr = [](const uint8_t* p, size_t off) {
            const void* v = nullptr;
            std::memcpy(&v, p + off, sizeof(v));
            return v;
        };

        uint8_t desc[0x78]{};
        uint8_t entry[0xB8]{};

        pb4::StudioLightState pt{};
        pt.enabled = true;
        pt.kind = 0;
        pt.pos[0] = 3.0f; pt.pos[1] = 4.0f; pt.pos[2] = -5.0f;
        pt.r = 255; pt.g = 0; pt.b = 128;
        pt.intensity = 18.0f; pt.range = 12.0f; pt.softness = 0.25f;
        pt.width = 2.0f; pt.height = 1.5f; pt.two_side = false;
        pb4::build_studio_light_structs(pt, desc, entry);
        CHECK(rd_u32(desc, 0x28) == 0u);
        CHECK(rd_u32(desc, 0x2C) == 0u);
        CHECK(std::fabs(rd_f32(desc, 0x30) - 0.25f) < 1e-5f);
        CHECK(std::fabs(rd_f32(desc, 0x34) - 12.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(desc, 0x38) - 18.0f) < 1e-5f);
        CHECK(rd_u32(desc, 0x44) == 0xFFFFFFFFu);
        CHECK(std::fabs(rd_f32(desc, 0x4C) - 108.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(desc, 0x50) - 0.1f) < 1e-5f);
        CHECK(desc[0x5C] == 1u && desc[0x5D] == 0u);
        CHECK(rd_ptr(entry, 0x00) == desc);
        CHECK(rd_ptr(entry, 0x08) == nullptr);
        CHECK(std::fabs(rd_f32(entry, 0x14) - 1.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x18) - 1.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x1C) - 1.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(entry, 0x2C) - 1.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(entry, 0x3C) - 1.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x40) - 0.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x48) - 1.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(entry, 0x50) - 1.0f) < 1e-5f);
        CHECK(std::fabs(rd_f32(entry, 0x54) + 1.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x58) + 1.0f) < 1e-5f);
        CHECK(rd_u32(entry, 0x5C) == 0xFFFFFFFFu);
        CHECK(entry[0x60] == 0u && entry[0x61] == 0u && entry[0x62] == 0u &&
              entry[0x63] == 1u && entry[0x64] == 1u && entry[0x65] == 1u);

        pb4::StudioLightState area = pt;
        area.kind = 1;
        area.two_side = true;
        pb4::build_studio_light_structs(area, desc, entry);
        CHECK(rd_u32(desc, 0x28) == 1u && rd_u32(desc, 0x58) == 0u && desc[0x5D] == 1u);
        CHECK(std::fabs(rd_f32(entry, 0x14) - 2.0f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x18) - 1.5f) < 1e-5f &&
              std::fabs(rd_f32(entry, 0x50) - 3.0f) < 1e-5f);

        area.kind = 2;
        pb4::build_studio_light_structs(area, desc, entry);
        CHECK(rd_u32(desc, 0x28) == 1u && rd_u32(desc, 0x58) == 1u);
        CHECK(std::fabs(rd_f32(entry, 0x50) - (3.14159265f * 0.25f * 3.0f)) < 1e-4f);

        area.kind = 3;
        pb4::build_studio_light_structs(area, desc, entry);
        CHECK(rd_u32(desc, 0x28) == 1u && rd_u32(desc, 0x58) == 2u &&
              std::fabs(rd_f32(entry, 0x50) - 1.0f) < 1e-5f);

        area.kind = 4;
        pb4::build_studio_light_structs(area, desc, entry);
        CHECK(rd_u32(desc, 0x28) == 1u && rd_u32(desc, 0x58) == 3u &&
              std::fabs(rd_f32(entry, 0x50) - 1.0f) < 1e-5f);

        // Virtual ManyLights area-light synthesis tests: basis, all 5 kinds, intensity conservation, struct builder.
        pb4::Vec3 b_r{}, b_u{}, b_f{};
        pb4::compute_studio_light_basis(0.0f, 0.0f, &b_r, &b_u, &b_f);
        CHECK(std::fabs(pb4::vec3_len(b_r) - 1.0f) < 1e-4f);
        CHECK(std::fabs(pb4::vec3_len(b_u) - 1.0f) < 1e-4f);
        CHECK(std::fabs(pb4::vec3_len(b_f) - 1.0f) < 1e-4f);
        CHECK(std::fabs(pb4::vec3_dot(b_r, b_u)) < 1e-4f);
        CHECK(std::fabs(pb4::vec3_dot(b_r, b_f)) < 1e-4f);
        CHECK(std::fabs(pb4::vec3_dot(b_u, b_f)) < 1e-4f);

        pb4::compute_studio_light_basis(45.0f, 89.0f, &b_r, &b_u, &b_f);
        CHECK(std::isfinite(b_r.x) && std::isfinite(b_u.y) && std::isfinite(b_f.z));
        CHECK(std::fabs(pb4::vec3_len(b_r) - 1.0f) < 1e-4f && std::fabs(pb4::vec3_dot(b_r, b_f)) < 1e-4f);
        pb4::compute_studio_light_basis(-45.0f, -89.0f, &b_r, &b_u, &b_f);
        CHECK(std::isfinite(b_r.x) && std::isfinite(b_u.y) && std::isfinite(b_f.z));
        CHECK(std::fabs(pb4::vec3_len(b_u) - 1.0f) < 1e-4f && std::fabs(pb4::vec3_dot(b_u, b_f)) < 1e-4f);

        pb4::StudioLightEmitter emitters[pb4::kMaxEmittersPerStudioLight]{};
        pb4::StudioLightState dis = area;
        dis.enabled = false;
        CHECK(pb4::expand_studio_light_emitters(dis, emitters) == 0);

        const int expected_counts[5] = {1, 9, 7, 7, 7};
        for (int k = 0; k < 5; ++k) {
            pb4::StudioLightState s{};
            s.enabled = true;
            s.kind = k;
            s.pos[0] = 10.0f; s.pos[1] = 2.5f; s.pos[2] = -4.0f;
            s.r = 255; s.g = 128; s.b = 64;
            s.intensity = 21.0f;
            s.range = 10.0f;
            s.softness = 0.25f;
            s.width = 2.0f;
            s.height = 1.0f;
            s.yaw_deg = 30.0f;
            s.pitch_deg = -15.0f;
            const int n = pb4::expand_studio_light_emitters(s, emitters);
            CHECK(n == expected_counts[k]);
            float sum_int = 0.0f;
            for (int e = 0; e < n; ++e) {
                CHECK(std::isfinite(emitters[e].pos[0]) &&
                      std::isfinite(emitters[e].pos[1]) &&
                      std::isfinite(emitters[e].pos[2]));
                CHECK(emitters[e].inner_radius > 0.0f);
                CHECK(emitters[e].range >= s.range - 1e-4f);
                CHECK(emitters[e].r == s.r && emitters[e].g == s.g && emitters[e].b == s.b);
                sum_int += emitters[e].intensity;

                uint8_t edesc[0x78]{};
                uint8_t eentry[0xB8]{};
                pb4::build_studio_light_emitter_structs(emitters[e], edesc, eentry);
                CHECK(rd_u32(edesc, 0x28) == 0u);
                CHECK(std::fabs(rd_f32(edesc, 0x30) - emitters[e].inner_radius) < 1e-4f);
                CHECK(std::fabs(rd_f32(edesc, 0x34) - emitters[e].range) < 1e-4f);
                CHECK(std::fabs(rd_f32(edesc, 0x38) - emitters[e].intensity) < 1e-4f);
                CHECK(std::fabs(rd_f32(eentry, 0x3C) - 1.0f) < 1e-4f);
                CHECK(eentry[0x63] == 1u && eentry[0x64] == 1u && eentry[0x65] == 1u);
            }
            CHECK(std::fabs(sum_int - s.intensity) < 1e-3f);
        }

        // Tube vertical vs horizontal orientation check (yaw=0 -> right=(1,0,0), up=(0,1,0)).
        pb4::StudioLightState tube_h{};
        tube_h.enabled = true; tube_h.kind = 3; tube_h.yaw_deg = 0.0f; tube_h.pitch_deg = 0.0f;
        tube_h.width = 3.0f; tube_h.height = 0.5f; tube_h.intensity = 14.0f;
        CHECK(pb4::expand_studio_light_emitters(tube_h, emitters) == 7);
        CHECK(std::fabs(emitters[0].pos[0] - emitters[6].pos[0]) > 1.5f);
        CHECK(std::fabs(emitters[0].pos[1] - emitters[6].pos[1]) < 1e-4f);

        pb4::StudioLightState tube_v = tube_h;
        tube_v.width = 0.5f; tube_v.height = 3.0f;
        CHECK(pb4::expand_studio_light_emitters(tube_v, emitters) == 7);
        CHECK(std::fabs(emitters[0].pos[0] - emitters[6].pos[0]) < 1e-4f);
        CHECK(std::fabs(emitters[0].pos[1] - emitters[6].pos[1]) > 1.5f);

        // Lantern light spatial suppression checks.
        const float kw[3] = {10.0f, 2.0f, -4.0f};
        const float lp_inside[3] = {10.3f, 2.2f, -3.7f};
        const float lp_exact[3] = {10.0f + pb4::kLanternSuppressRadius, 2.0f, -4.0f};
        const float lp_outside[3] = {10.0f + pb4::kLanternSuppressRadius + 0.05f, 2.0f, -4.0f};
        const float lp_nan[3] = {10.0f, std::numeric_limits<float>::quiet_NaN(), -4.0f};
        CHECK(pb4::should_suppress_lantern_light(lp_inside, kw));
        CHECK(pb4::should_suppress_lantern_light(lp_exact, kw));
        CHECK(!pb4::should_suppress_lantern_light(lp_outside, kw));
        CHECK(!pb4::should_suppress_lantern_light(lp_nan, kw));
        CHECK(!pb4::should_suppress_lantern_light(nullptr, kw));
        CHECK(!pb4::should_suppress_lantern_light(lp_inside, nullptr));
        CHECK(!pb4::should_suppress_lantern_light(lp_inside, kw, 0.0f));
        CHECK(!pb4::should_suppress_lantern_light(lp_inside, kw, -1.0f));

        // Authoritative wall-clock pose timeline helpers.
        const float nanf = std::numeric_limits<float>::quiet_NaN();
        CHECK(std::fabs(pb4::wrap_pose_clock(1.25f, 4.0f) - 1.25f) < 1e-5f);
        CHECK(std::fabs(pb4::wrap_pose_clock(4.50f, 4.0f) - 0.50f) < 1e-5f);
        CHECK(std::fabs(pb4::wrap_pose_clock(-0.25f, 4.0f) - 3.75f) < 1e-5f);
        CHECK(pb4::wrap_pose_clock(3.9999f, 4.0f) <= pb4::scrub_end_limit(4.0f) + 1e-6f);
        CHECK(pb4::wrap_pose_clock(nanf, 4.0f) == 0.0f);
        CHECK(pb4::wrap_pose_clock(1.0f, 0.0f) == 0.0f);
        CHECK(pb4::wrap_pose_clock(1.0f, nanf) == 0.0f);

        CHECK(std::fabs(pb4::advance_pose_clock(1.0f, 4.0f, 0.02f, false, 1.0f) - 1.02f) < 1e-5f);
        CHECK(std::fabs(pb4::advance_pose_clock(1.0f, 4.0f, 0.02f, false, 0.5f) - 1.01f) < 1e-5f);
        CHECK(std::fabs(pb4::advance_pose_clock(1.0f, 4.0f, 0.02f, false, 2.0f) - 1.04f) < 1e-5f);
        CHECK(std::fabs(pb4::advance_pose_clock(3.98f, 4.0f, 0.05f, false, 1.0f) - 0.03f) < 1e-4f);
        CHECK(pb4::advance_pose_clock(3.9999f, 4.0f, 0.0f, true, 1.0f) <= pb4::scrub_end_limit(4.0f) + 1e-6f);
        CHECK(std::fabs(pb4::advance_pose_clock(2.5f, 4.0f, 0.05f, true, 1.0f) - 2.5f) < 1e-5f);
        CHECK(std::fabs(pb4::advance_pose_clock(2.5f, 4.0f, 0.05f, false, 0.0f) - 2.5f) < 1e-5f);
        CHECK(std::fabs(pb4::advance_pose_clock(1.0f, 4.0f, 1.0f, false, 1.0f) - 1.05f) < 1e-5f);  // dt clamped to 0.05s
        CHECK(pb4::advance_pose_clock(nanf, 4.0f, nanf, false, 1.0f) == 0.0f);
        CHECK(pb4::advance_pose_clock(1.0f, 0.0f, 0.016f, false, 1.0f) == 0.0f);

        // TitleResetGate edge-triggered world exit tests.
        pb4::TitleResetGate gate{};
        CHECK(!gate.on_title_screen_tick());
        CHECK(!gate.on_title_screen_tick());
        gate.on_save_load();
        CHECK(!gate.on_title_screen_tick());
        gate.on_world_ready();
        CHECK(gate.on_title_screen_tick());   // leaving world -> title resets once
        CHECK(!gate.on_title_screen_tick());  // subsequent title ticks ignored
        gate.on_world_ready();
        gate.on_save_load();
        CHECK(!gate.on_title_screen_tick());  // trailing title tick after save_load ignored

        // Pure-RAM PoseCommand wire parser tests.
        pb4::PoseCommand pcmd{};
        CHECK(pb4::parse_ram_pose_command("P:0:IDLE", &pcmd) &&
              pcmd.kind == pb4::PoseCommand::Idle && pcmd.seq == 0);
        CHECK(pb4::parse_ram_pose_command("  P:7:STOP  ", &pcmd) &&
              pcmd.kind == pb4::PoseCommand::Stop && pcmd.seq == 7);
        CHECK(pb4::parse_ram_pose_command("P:12:cd_phm_adult_00_00_sit045_armchair_std_idle_ing_00.paa", &pcmd) &&
              pcmd.kind == pb4::PoseCommand::Play && pcmd.seq == 12 &&
              std::strcmp(pcmd.clip_path,
                          "character/motion/1_pc/1_phm/cd_phm_adult_00_00_sit045_armchair_std_idle_ing_00.paa") == 0);
        // Longest archive relative clip path (116 chars) with P:999: prefix fits BSX_LUA_UI_MAX_TEXT (127 chars).
        const char* max_rel_wire =
            "P:999:cd_phm_basic_00_00_normal_move_idle_cd_r0002_horse_basic_00_00_normal_move_idle_interaction_004_care_hoof_fr_000.paa";
        CHECK(std::strlen(max_rel_wire) <= 127);
        CHECK(pb4::parse_ram_pose_command(max_rel_wire, &pcmd) &&
              pcmd.kind == pb4::PoseCommand::Play && pcmd.seq == 999);
        CHECK(pb4::parse_ram_pose_command("P:3:character/motion/1_pc/1_phm/test.paa", &pcmd) &&
              pcmd.kind == pb4::PoseCommand::Play &&
              std::strcmp(pcmd.clip_path, "character/motion/1_pc/1_phm/test.paa") == 0);
        CHECK(!pb4::parse_ram_pose_command(nullptr, &pcmd));
        CHECK(!pb4::parse_ram_pose_command("P:1:../bad.paa", &pcmd));
        CHECK(!pb4::parse_ram_pose_command("P:1:bad\\clip.paa", &pcmd));
        CHECK(!pb4::parse_ram_pose_command("P:1:missing_ext", &pcmd));
        CHECK(!pb4::parse_ram_pose_command("X:1:IDLE", &pcmd));
        CHECK(!pb4::parse_ram_pose_command("P:abc:IDLE", &pcmd));

        // Wall-clock pose load LOD0 wait and timeout helpers.
        CHECK(pb4::pose_load_wait_lod0(0.0f));
        CHECK(pb4::pose_load_wait_lod0(0.24f));
        CHECK(!pb4::pose_load_wait_lod0(0.25f));
        CHECK(!pb4::pose_load_wait_lod0(nanf));
        CHECK(!pb4::pose_load_timed_out(0.0f));
        CHECK(!pb4::pose_load_timed_out(5.9f));
        CHECK(pb4::pose_load_timed_out(6.1f));
        CHECK(pb4::pose_load_timed_out(nanf));

        // Suppressed body layer mask (Layers 0, 2, 3, 4 suppressed; Layer 1 pose; Layers 5/6 face).
        CHECK(pb4::is_suppressed_body_layer(0));
        CHECK(!pb4::is_suppressed_body_layer(1));
        CHECK(pb4::is_suppressed_body_layer(2));
        CHECK(pb4::is_suppressed_body_layer(3));
        CHECK(pb4::is_suppressed_body_layer(4));
        CHECK(!pb4::is_suppressed_body_layer(5));
        CHECK(!pb4::is_suppressed_body_layer(6));
        CHECK(!pb4::is_suppressed_body_layer(7));
        CHECK(!pb4::is_suppressed_body_layer(-1));

        // Synchronized RAM / INI scrub sequence deduplication.
        uint32_t ini_seq = 0, ram_seq = 0;
        CHECK(pb4::accept_scrub_seq_synced(3, ram_seq, ini_seq));
        CHECK(ram_seq == 3 && ini_seq == 3);
        CHECK(!pb4::accept_scrub_seq_synced(3, ini_seq, ram_seq));  // same seq ignored by INI path
        CHECK(pb4::accept_scrub_seq_synced(5, ini_seq, ram_seq));
        CHECK(ini_seq == 5 && ram_seq == 5);
        CHECK(!pb4::accept_scrub_seq_synced(4, ram_seq, ini_seq));  // older seq ignored by RAM path
        CHECK(pb4::accept_scrub_seq_synced(6, ram_seq, ini_seq));
        CHECK(ram_seq == 6 && ini_seq == 6);

        // Consolidated + legacy panel role classifier tests.
        const auto r_cam = pb4::classify_lua_panel_roles("General & Camera");
        CHECK(r_cam.camera_world && !r_cam.pose && !r_cam.gizmo && !r_cam.cloth && !r_cam.lights);
        const auto r_cp = pb4::classify_lua_panel_roles("Character & Pose");
        CHECK(!r_cp.camera_world && r_cp.pose && r_cp.gizmo && !r_cp.cloth && !r_cp.lights);
        const auto r_lw = pb4::classify_lua_panel_roles("Lights & World");
        CHECK(!r_lw.camera_world && !r_lw.pose && !r_lw.gizmo && r_lw.cloth && r_lw.lights);
        const auto r_pr = pb4::classify_lua_panel_roles("Presets");
        CHECK(!r_pr.any());

        // Legacy 7-tab titles keep working.
        CHECK(pb4::classify_lua_panel_roles("Photo Studio Pose").camera_world);
        CHECK(pb4::classify_lua_panel_roles("Photo Studio: Character & Pose").pose);
        CHECK(!pb4::classify_lua_panel_roles("Photo Studio: Character & Pose").gizmo);
        CHECK(pb4::classify_lua_panel_roles("Photo Studio: Bone Gizmo").gizmo);
        CHECK(pb4::classify_lua_panel_roles("Photo Studio: Wind & Cloth").cloth);
        CHECK(pb4::classify_lua_panel_roles("Photo Studio: Studio Lights").lights);
        CHECK(!pb4::classify_lua_panel_roles(nullptr).any());
        CHECK(!pb4::classify_lua_panel_roles("").any());

        // BSX.Lua.Bus/1 JSON unquote and locale-agnostic RAM parsers.
        char uq[64]{};
        CHECK(pb4::unquote_json_string("  \"hello \\\"world\\\"\\\\slash\"  ", uq, sizeof(uq)));
        CHECK(std::strcmp(uq, "hello \"world\"\\slash") == 0);
        CHECK(!pb4::unquote_json_string("unquoted", uq, sizeof(uq)));
        CHECK(!pb4::unquote_json_string("\"abc\" trailing", uq, sizeof(uq)));
        char tiny[4]{};
        CHECK(!pb4::unquote_json_string("\"toolong\"", tiny, sizeof(tiny)));

        bool w_fz = false;
        float w_spd = 0.0f;
        CHECK(pb4::parse_ram_world("1, 0.25", &w_fz, &w_spd) && w_fz && std::fabs(w_spd - 0.25f) < 1e-4f);
        CHECK(pb4::parse_ram_world("0, 9.0", &w_fz, &w_spd) && !w_fz && std::fabs(w_spd - 3.0f) < 1e-4f);
        CHECK(!pb4::parse_ram_world("1, nan", &w_fz, &w_spd));

        pb4::RamPoseState rps{};
        CHECK(!rps.hide_props);
        CHECK(pb4::parse_ram_pose_state("1.25,0.45,1,5,2,80,1,-45.5,19", &rps));
        CHECK(rps.hide_props);
        CHECK(pb4::parse_ram_pose_state("1.25,0.45,1,5,2,80,0,-45.5,19", &rps));
        CHECK(std::fabs(rps.pose_speed - 1.25f) < 1e-4f && std::fabs(rps.timeline - 0.45f) < 1e-4f);
        CHECK(rps.pose_paused && rps.expr == 5 && rps.look == 2 && std::fabs(rps.look_str - 80.0f) < 1e-3f);
        CHECK(!rps.hide_props && std::fabs(rps.char_yaw + 45.5f) < 1e-3f && rps.scrub_seq == 19u);
        CHECK(!pb4::parse_ram_pose_state("1.0,0.5", &rps));

        pb4::RamGizmoState rgs{};
        CHECK(pb4::parse_ram_gizmo_state("1,0,12,15.5,-30,45,0.2,-0.3,0.4", &rgs));
        CHECK(rgs.show_gizmo && !rgs.anat_limits && rgs.bone == 12);
        CHECK(std::fabs(rgs.pitch - 15.5f) < 1e-3f && std::fabs(rgs.yaw + 30.0f) < 1e-3f && std::fabs(rgs.roll - 45.0f) < 1e-3f);
        CHECK(std::fabs(rgs.rx - 0.2f) < 1e-3f && std::fabs(rgs.ry + 0.3f) < 1e-3f && std::fabs(rgs.rz - 0.4f) < 1e-3f);
        CHECK(!pb4::parse_ram_gizmo_state("1,1,1", &rgs));

        pb4::RamClothState rcs{};
        CHECK(pb4::parse_ram_cloth_state("1,1,180,22.5,-4.5,1,0.5", &rcs));
        CHECK(rcs.freeze && rcs.wind_ov && std::fabs(rcs.dir - 180.0f) < 1e-3f &&
              std::fabs(rcs.speed - 22.5f) < 1e-3f && std::fabs(rcs.lift + 4.5f) < 1e-3f &&
              rcs.grav_ov && std::fabs(rcs.grav_scale - 0.5f) < 1e-3f);
        CHECK(!pb4::parse_ram_cloth_state("0,0", &rcs));

        // 15-language BSX.Locale/1 table completeness and byte-budget checks.
        const char* codes[15] = {
            "ENG", "GER", "FRE", "SPA-ES", "SPA-MX",
            "ITA", "POL", "POR-BR", "RUS", "TUR",
            "JPN", "KOR", "ZHO-CN", "ZHO-TW", "ARA"
        };
        for (const char* code : codes) {
            const pb4::BridgeStrings* loc_bs = pb4::bridge_strings_for_code(code);
            CHECK(loc_bs != nullptr && std::strcmp(loc_bs->code, code) == 0);
            const char* fields[] = {
                loc_bs->title, loc_bs->category, loc_bs->prev_pose, loc_bs->next_pose, loc_bs->stop_pose,
                loc_bs->freeze_pose, loc_bs->expression, loc_bs->look_at, loc_bs->look_off, loc_bs->look_eyes,
                loc_bs->look_head, loc_bs->look_all, loc_bs->yaw_deg, loc_bs->left_right, loc_bs->close_far,
                loc_bs->reset_pose, loc_bs->toggle_page, loc_bs->photo_open, loc_bs->photo_closed,
                loc_bs->page_camera, loc_bs->page_poses, loc_bs->pose_idle, loc_bs->pose_active, loc_bs->pose_paused
            };
            for (const char* f : fields) {
                CHECK(f != nullptr && f[0] != '\0' && std::strlen(f) <= 127);
                CHECK(std::strstr(f, "\xE2\x80\x94") == nullptr);
            }
        }
        CHECK(std::strcmp(pb4::bridge_strings_for_code(nullptr)->code, "ENG") == 0);
        CHECK(std::strcmp(pb4::bridge_strings_for_code("UNKNOWN")->code, "ENG") == 0);
    }

    std::printf(g_fails ? "%d CHECKS FAILED\n" : "PASS test_photo_pose_bridge: all checks passed\n", g_fails);
    return g_fails ? 1 : 0;
}
