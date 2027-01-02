// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/camera.hpp"
#include "../src/camera_witness.hpp"
#include "../src/loader.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <thread>
#include <type_traits>
#include <vector>

namespace fs = std::filesystem;

#define CHECK(x)                                                                             \
    do {                                                                                     \
        if (!(x)) {                                                                          \
            std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #x);     \
            return 1;                                                                        \
        }                                                                                    \
    } while (false)

namespace {

constexpr float kEps = 1e-3f;

bool nearf(float a, float b, float eps = kEps) {
    return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
}

void make_plugin(bsx_plugin& p, const char* name) {
    p.name = name;
    p.api_version = 3;
    p.state = BSX_PLUGIN_LOADED;
    p.ready = true;
    p.decided = true;
    p.callbacks_off = false;
}

// Builds a standard affine view matrix looking along +Z (forward=(0,0,1), right=(1,0,0), up=(0,1,0))
// at world position pos, optionally rotated by yaw_rad around +Y.
void make_native_view_mat(float mat[16], const float pos[3], float yaw_rad = 0.0f) {
    const float sy = std::sin(yaw_rad), cy = std::cos(yaw_rad);
    const float fwd[3] = {sy, 0.0f, cy};
    const float right[3] = {cy, 0.0f, -sy};
    const float up[3] = {0.0f, 1.0f, 0.0f};
    std::memset(mat, 0, 16 * sizeof(float));
    for (int i = 0; i < 3; ++i) {
        mat[i * 4 + 0] = right[i];
        mat[i * 4 + 1] = up[i];
        mat[i * 4 + 2] = fwd[i];
    }
    mat[12] = -(pos[0] * mat[0] + pos[1] * mat[4] + pos[2] * mat[8]);
    mat[13] = -(pos[0] * mat[1] + pos[1] * mat[5] + pos[2] * mat[9]);
    mat[14] = -(pos[0] * mat[2] + pos[1] * mat[6] + pos[2] * mat[10]);
    mat[15] = 1.0f;
}

struct SimCameraFrame {
    float mat[16]{};
    float wpos[3]{0.0f, 2.0f, -5.0f};
    std::int32_t cell[3]{0, 0, 0};
    float clocal[3]{0.0f, 2.0f, -5.0f};
    bool update_cell_local = false;
    bool modified_mat = false;
    bsx::CameraManager::ComposePostResult post{};
};

void simulate_render_frame(bsx::CameraManager& mgr, SimCameraFrame& f,
                           float native_yaw_rad = 0.0f, float live_fov = 65.0f,
                           std::uintptr_t cam_ptr = 0x12345678ULL) {
    make_native_view_mat(f.mat, f.wpos, native_yaw_rad);
    mgr.on_compose_camera_pre(true, cam_ptr);
    mgr.on_write_camera_pose(f.mat, f.wpos, true, f.cell, true, f.clocal,
                             f.update_cell_local, f.modified_mat);
    mgr.on_compose_camera_post_begin(true, f.post);
    mgr.on_compose_camera_post_observe(live_fov, true, 1.0f, 1.7777778f,
                                       true, false, 10.0f, 35.0f, 2.8f, 4.0f);
}

void send_frame(bsx::Loader& loader, std::uint64_t n) {
    bsx_frame_event ev{sizeof ev, n};
    loader.send(BSX_EVENT_FRAME, &ev);
}

void send_world_ready(bsx::Loader& loader, std::uint64_t gen) {
    bsx_world_ready_event ev{};
    ev.struct_size = sizeof ev;
    ev.generation = gen;
    loader.send(BSX_EVENT_WORLD_READY, &ev);
}

void send_save_load(bsx::Loader& loader, std::uint32_t flags = 0) {
    bsx_save_load_event ev{sizeof ev, 1, 1, flags};
    loader.send(BSX_EVENT_SAVE_LOAD, &ev);
}

}  // namespace

// Finding the service must not place the hooks that change the camera; asking for control does.
int test_observers_first(const fs::path& root) {
    bsx::Config cfg;
    cfg.plugin_dir = root / "plugins";
    cfg.log_path = root / "observers.log";
    cfg.cdal_ready = true;
    cfg.enable_event = [](std::uint32_t) -> std::string { return {}; };
    bsx::Loader loader(cfg);
    int observers = 0, mutators = 0;
    bsx::CameraBackend backend;
    backend.install_hooks = [&](bool full) -> std::string { ++(full ? mutators : observers); return {}; };
    backend.has_pose_hook = []() { return true; };
    loader.set_camera_backend(backend);
    auto* cam = static_cast<const bsx_camera_service_v1*>(loader.get_service(BSX_CAMERA_SERVICE_V1));
    CHECK(cam != nullptr && observers == 0);
    send_frame(loader, 1);
    CHECK(observers == 1 && mutators == 0);
    char err[256]{};
    bsx_camera_pose_v1 pose{sizeof pose};
    (void)cam->get_pose(cam->context, &pose, err, sizeof err);
    send_frame(loader, 2);
    CHECK(observers == 1 && mutators == 0);
    bsx_plugin plugin{};
    make_plugin(plugin, "Tool");
    bsx_camera_lease lease = 0;
    (void)cam->acquire(cam->context, &plugin, nullptr, BSX_CAMERA_FLAG_NONE, &lease, err, sizeof err);
    CHECK(mutators == 1);
    return 0;
}

// A perspective projection for row vectors, as the game's own projection code lays it out.
void make_projection(float m[16], float x, float y, float m10, float m14, float w = 1.0f) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = x;
    m[5] = y;
    m[10] = m10;
    m[11] = w;
    m[14] = m14;
}

int test_projection_depth() {
    float m[16];
    // Depth 0 at 0.1 m, 1 at 1000 m.
    make_projection(m, 1.0f, 1.8f, 1000.0f / 999.9f, -100.0f / 999.9f);
    auto d = bsx::read_projection_depth(m);
    CHECK(d.perspective && !d.reversed && !d.infinite_far && nearf(d.near_plane, 0.1f, 1e-4f) &&
          nearf(d.far_plane, 1000.0f, 1.0f));
    // The same planes the other way round.
    make_projection(m, 1.0f, 1.8f, -0.1f / 999.9f, 100.0f / 999.9f);
    d = bsx::read_projection_depth(m);
    CHECK(d.perspective && d.reversed && !d.infinite_far && nearf(d.near_plane, 0.1f, 1e-4f) &&
          nearf(d.far_plane, 1000.0f, 1.0f));
    // Reversed without a far plane, also with a rounding error and with a camera that looks along -Z.
    for (const float rounding : {0.0f, 1e-8f}) {
        make_projection(m, 1.0f, 1.8f, rounding, 0.05f);
        d = bsx::read_projection_depth(m);
        CHECK(d.perspective && d.reversed && d.infinite_far && nearf(d.near_plane, 0.05f) && d.far_plane == 0.0f);
    }
    make_projection(m, 1.0f, 1.8f, 0.0f, 0.05f, -1.0f);
    d = bsx::read_projection_depth(m);
    CHECK(d.perspective && d.reversed && d.infinite_far && nearf(d.near_plane, 0.05f));
    // Orthographic, empty and unreadable matrices say nothing about depth.
    make_projection(m, 1.0f, 1.0f, 0.001f, 0.0f, 0.0f);
    m[15] = 1.0f;
    CHECK(!bsx::read_projection_depth(m).perspective);
    std::memset(m, 0, sizeof m);
    CHECK(!bsx::read_projection_depth(m).perspective);
    make_projection(m, 1.0f, 1.8f, NAN, 0.05f);
    CHECK(!bsx::read_projection_depth(m).perspective);
    return 0;
}

// get_view pairs the matrices of one camera update, whichever the game writes first.
int test_view_matrices() {
    bsx::CameraBackend backend;
    backend.require_world_ready = false;
    backend.install_hooks = [](bool) { return std::string{}; };
    backend.has_pose_hook = [] { return true; };
    bsx::CameraManager mgr(backend);
    const auto* cam = mgr.service();
    bsx_frame_event frame{sizeof frame, 1};
    mgr.note_service_queried();
    mgr.on_event(BSX_EVENT_FRAME, &frame);
    char err[256]{};
    bsx_camera_view_v1 v{};
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_E_ARGS);
    v.struct_size = sizeof v;
    CHECK(cam->get_view(cam->context, nullptr, err, sizeof err) == BSX_E_ARGS);
    CHECK(cam->get_view(nullptr, &v, err, sizeof err) == BSX_E_ARGS);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_E_UNAVAILABLE && std::strstr(err, "not yet observed"));

    const float pos[3] = {-12000.0f, 850.0f, 3400.0f};
    float mat[16], proj[16];
    std::int32_t cell[3]{};
    float local[3]{};
    bool moved = false, changed = false;
    bsx::CameraManager::ComposePostResult post{};
    const auto write_pose = [&](float yaw) {
        float at[3] = {pos[0], pos[1], pos[2]};
        make_native_view_mat(mat, pos, yaw);
        mgr.on_write_camera_pose(mat, at, true, cell, true, local, moved, changed);
    };

    // Compose first, then the pose write.
    make_projection(proj, 1.1f, 1.9f, 0.0f, 0.05f);
    mgr.on_compose_camera_pre(true, 0x1000);
    mgr.on_compose_camera_post_begin(true, post);
    mgr.on_main_projection(proj);
    write_pose(0.4f);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_OK && err[0] == '\0');
    CHECK(v.flags == (BSX_CAMERA_VIEW_VALID | BSX_CAMERA_VIEW_HAS_PROJ | BSX_CAMERA_VIEW_PERSPECTIVE |
                      BSX_CAMERA_VIEW_REVERSED_DEPTH | BSX_CAMERA_VIEW_INFINITE_FAR));
    CHECK(std::memcmp(v.view, mat, sizeof mat) == 0 && std::memcmp(v.proj, proj, sizeof proj) == 0);
    CHECK(nearf(v.near_plane, 0.05f) && v.far_plane == 0.0f && v.struct_size == sizeof v);
    bsx_camera_pose_v1 pose{sizeof pose};
    CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK && pose.sequence == v.sequence);
    const auto first = v.sequence;

    // A pose without a projection of its own doesn't show the old one.
    mgr.on_compose_camera_pre(true, 0x1000);
    mgr.on_compose_camera_post_begin(true, post);
    write_pose(0.5f);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_OK);
    CHECK(v.flags == BSX_CAMERA_VIEW_VALID && v.sequence == first + 1 && v.proj[0] == 0.0f && v.near_plane == 0.0f);

    // The pose write inside the compose call.
    proj[0] = 1.3f;
    mgr.on_compose_camera_pre(true, 0x1000);
    write_pose(0.6f);
    mgr.on_compose_camera_post_begin(true, post);
    mgr.on_main_projection(proj);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_OK);
    CHECK((v.flags & BSX_CAMERA_VIEW_HAS_PROJ) && nearf(v.proj[0], 1.3f) && v.sequence == first + 2);
    // The game adjusts the projection after the compose call: the matrix read just before the pose counts.
    mgr.on_compose_camera_pre(true, 0x1000);
    mgr.on_main_projection(proj);
    proj[0] = 1.4f;
    mgr.on_main_projection(proj);
    write_pose(0.65f);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_OK && nearf(v.proj[0], 1.4f));
    // An unreadable projection is not published.
    proj[3] = INFINITY;
    mgr.on_compose_camera_pre(true, 0x1000);
    mgr.on_main_projection(proj);
    write_pose(0.7f);
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_OK && !(v.flags & BSX_CAMERA_VIEW_HAS_PROJ));

    // The photo mode camera, and a world change that forgets both.
    bool photo = false;
    CHECK(!mgr.photo_mode(photo));
    mgr.on_main_camera_kind(true, true);
    CHECK(mgr.photo_mode(photo) && photo);
    mgr.on_main_camera_kind(true, false);
    CHECK(mgr.photo_mode(photo) && !photo);
    mgr.on_event(BSX_EVENT_TITLE_SCREEN, nullptr);
    CHECK(!mgr.photo_mode(photo));
    CHECK(cam->get_view(cam->context, &v, err, sizeof err) == BSX_E_UNAVAILABLE);
    return 0;
}

// The game's instructions around the fields that have no offset ID, read from 1.0.0.4090 (the same
// on 1.0.0.3999, 1.0.0.4014 and 1.0.0.4084).
int test_layout_witnesses() {
    using namespace bsx::camera_witness;
    const Bytes slot2{0x48, 0x81, 0xEC, 0xD0, 0, 0, 0, 0xC5, 0xFA, 0x10, 0x81, 0x58, 0x03, 0, 0, 0xC5, 0xF8, 0x29,
                      0x70, 0xE8, 0xC5, 0xFA, 0x10, 0x81, 0x5C, 0x03, 0, 0, 0xC5, 0xF8, 0x2E, 0xC6};
    CHECK(rotation(slot2));
    auto moved = slot2;
    moved[24] = 0x60;
    CHECK(!rotation(moved) && !rotation({}));
    const Bytes gate{0x0F, 0x85, 0x84, 0, 0, 0, 0x48, 0x8B, 0x08, 0x48, 0x89, 0x4F, 0x48, 0x48, 0x8D, 0x77, 0x50};
    CHECK(move_vector(gate));
    CHECK(!move_vector({0x48, 0x8B, 0x08, 0x48, 0x89, 0x4F, 0x50}));
    Bytes compose;
    for (std::uint8_t field : {0x9C, 0xA0, 0xA4, 0xA8, 0xAC, 0xB0}) {
        CHECK(!depth_of_field(compose));
        const Bytes store{static_cast<std::uint8_t>(field == 0xA0 ? 0x88 : 0x89), 0x83, field, 0, 0, 0, 0x48, 0x8B, 0x07};
        compose.insert(compose.end(), store.begin(), store.end());
    }
    CHECK(depth_of_field(compose));

    // The list of cameras the game blends, and the photo mode camera in it.
    Bytes list{0x8B, 0x91, 0xC0, 1, 0, 0, 0x4C, 0x8D, 0xB9, 0xB8, 1, 0, 0};
    CHECK(!camera_list(list));
    list.insert(list.end(), {0x48, 0x8D, 0x4A, 0xD8});
    CHECK(camera_list(list) && !camera_list({}));
    std::map<std::uintptr_t, std::uintptr_t> memory{
        {0x1000 + 0x1C0, 3}, {0x1000 + 0x1B8, 0x2000}, {0x2000, 0x3000}, {0x2008, 0x3100}, {0x2010, 0x3200},
        {0x3000, 0x4028},    {0x4000, 0xAAAA},         {0x3100, 0},      {0x3200, 0x5028}, {0x5000, 0xBBBB}};
    const auto read = [&](std::uintptr_t at, auto& out) {
        const auto it = memory.find(at);
        if (it == memory.end()) return false;
        out = static_cast<std::remove_reference_t<decltype(out)>>(it->second);
        return true;
    };
    bool found = false;
    CHECK(find_camera(read, 0x1000, 0xBBBB, found) && found);
    CHECK(find_camera(read, 0x1000, 0xCCCC, found) && !found);
    memory[0x1000 + 0x1C0] = 1;
    CHECK(find_camera(read, 0x1000, 0xBBBB, found) && !found);
    memory[0x1000 + 0x1C0] = 4;  // a record that can't be read
    CHECK(!find_camera(read, 0x1000, 0xBBBB, found));
    memory[0x1000 + 0x1C0] = 65;
    CHECK(!find_camera(read, 0x1000, 0xBBBB, found));
    return 0;
}

int main(int argc, char** argv) {
    try {
        CHECK(argc >= 2);
        if (test_layout_witnesses() || test_projection_depth() || test_view_matrices()) return 1;
        const fs::path root = fs::path(argv[1]);
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root / "plugins", ec);
        if (test_observers_first(root)) return 1;

        bsx::Config cfg;
        cfg.plugin_dir = root / "plugins";
        cfg.log_path = root / "bsx.log";
        cfg.cdal_ready = true;
        cfg.camera_require_world_ready = true;
        cfg.enable_event = [](std::uint32_t) -> std::string { return {}; };

        bsx::Loader loader(cfg);
        auto* mgr = loader.camera();
        CHECK(mgr != nullptr);

        std::atomic<int> install_calls{0};
        std::atomic<int> freecam_step_calls{0};
        std::string gate_error;
        bool fov_hook_present = true;
        std::string rotation_reason, input_reason, dof_reason;

        bsx::CameraBackend backend;
        backend.require_world_ready = true;
        backend.build_gate = [&]() -> std::string { return gate_error; };
        backend.install_hooks = [&](bool) -> std::string {
            install_calls.fetch_add(1, std::memory_order_relaxed);
            return {};
        };
        backend.has_pose_hook = []() { return true; };
        backend.has_compose_hook = []() { return true; };
        backend.has_fov_hook = [&]() { return fov_hook_present; };
        backend.rotation_unavailable = [&]() { return rotation_reason; };
        backend.input_unavailable = [&]() { return input_reason; };
        backend.dof_unavailable = [&]() { return dof_reason; };
        backend.read_player_pose = [](double out_pos[3], bool& has_yaw, double& yaw_deg, std::string&) {
            out_pos[0] = 100.0; out_pos[1] = 12.5; out_pos[2] = -250.0;
            has_yaw = true;
            yaw_deg = 90.0;
            return true;
        };
        backend.read_player_pos_fast = [](float& px, float& py, float& pz) {
            px = 0.0f; py = 2.0f; pz = 5.0f;
            return true;
        };
        backend.step_free_cam_keys = [&](const float fwd[3], const float*, float,
                                         float& io_x, float& io_y, float& io_z) {
            freecam_step_calls.fetch_add(1, std::memory_order_relaxed);
            io_x += fwd[0] * 1.0f;
            io_y += fwd[1] * 1.0f;
            io_z += fwd[2] * 1.0f;
        };
        loader.set_camera_backend(backend);

        // 1. Service visibility and reservation rules.
        auto* cam = static_cast<const bsx_camera_service_v1*>(loader.get_service(BSX_CAMERA_SERVICE_V1));
        auto* cam_pub = static_cast<const bsx_camera_service_v1*>(loader.get_public_service(BSX_CAMERA_SERVICE_V1));
        auto* cam_host = static_cast<const bsx_camera_host_service_v1*>(loader.get_service(BSX_CAMERA_HOST_SERVICE_V1));
        CHECK(cam != nullptr && cam == cam_pub);
        CHECK(cam->struct_size >= sizeof(bsx_camera_service_v1) && cam->api_version == BSX_CAMERA_VERSION);
        CHECK(cam_host != nullptr);
        CHECK(cam_host->struct_size >= sizeof(bsx_camera_host_service_v1) && cam_host->api_version == BSX_CAMERA_HOST_VERSION);
        CHECK(loader.get_public_service(BSX_CAMERA_HOST_SERVICE_V1) == nullptr);

        bsx_plugin editor_plugin{}, photo_plugin{}, lua_plugin{};
        make_plugin(editor_plugin, "BodyEditor");
        make_plugin(photo_plugin, "PhotoTool");
        make_plugin(lua_plugin, "BSX.Lua");

        int dummy = 0;
        CHECK(loader.register_service(&editor_plugin, BSX_CAMERA_SERVICE_V1, &dummy) == BSX_E_ARGS);
        CHECK(loader.register_service(&editor_plugin, BSX_CAMERA_HOST_SERVICE_V1, &dummy) == BSX_E_ARGS);

        // 2. Build gate refusal blocks availability and installs zero hooks.
        char err[256]{};
        gate_error = "BSX is not checked on this build";
        CHECK(cam->is_available(cam->context, err, sizeof err) == 0);
        CHECK(std::strstr(err, "not checked") != nullptr);
        CHECK(install_calls.load() == 0);
        gate_error.clear();

        // 3. Game-thread lazy hook arming via FRAME (off-thread call does not install hooks).
        // First bind the game thread by sending a FRAME while gate_error temporarily prevents install.
        gate_error = "temp";
        send_frame(loader, 1);
        gate_error.clear();
        CHECK(install_calls.load() == 0);

        {
            std::atomic<int> worker_avail{-1};
            std::string worker_err;
            std::thread worker([&]() {
                char werr[256]{};
                worker_avail.store(cam->is_available(cam->context, werr, sizeof werr));
                worker_err = werr;
            });
            worker.join();
            CHECK(worker_avail.load() == 0);
            CHECK(worker_err.find("game thread") != std::string::npos);
            CHECK(install_calls.load() == 0);
        }

        // Next FRAME arms hooks on the game thread automatically.
        send_frame(loader, 2);
        CHECK(install_calls.load() == 1);

        // 4. Before WORLD_READY: unavailable.
        CHECK(cam->is_available(cam->context, err, sizeof err) == 0);
        CHECK(std::strstr(err, "world is not ready") != nullptr);
        bsx_camera_player_pose_v1 pp{sizeof pp};
        CHECK(cam->get_player_pose(cam->context, &pp, err, sizeof err) == BSX_E_UNAVAILABLE);

        // Enter world and observe a native camera frame.
        send_world_ready(loader, 1);
        SimCameraFrame sim{};
        simulate_render_frame(*mgr, sim, 0.0f, 65.0f);

        CHECK(cam->is_available(cam->context, err, sizeof err) == 1);

        // 5. get_pose(), get_player_pose(), and world_to_screen().
        bsx_camera_pose_v1 pose{sizeof pose};
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK((pose.flags & BSX_CAMERA_POSE_VALID) != 0);
        CHECK((pose.flags & BSX_CAMERA_POSE_HAS_PROJ) != 0);
        CHECK(nearf(pose.position[0], 0.0f) && nearf(pose.position[1], 2.0f) && nearf(pose.position[2], -5.0f));
        CHECK(nearf(pose.forward[0], 0.0f) && nearf(pose.forward[1], 0.0f) && nearf(pose.forward[2], 1.0f));
        CHECK(nearf(pose.fov_deg, 65.0f));
        CHECK(pose.sequence >= 1);

        CHECK(cam->get_player_pose(cam->context, &pp, err, sizeof err) == BSX_OK);
        CHECK((pp.flags & (BSX_CAMERA_PLAYER_HAS_POSITION | BSX_CAMERA_PLAYER_HAS_YAW | BSX_CAMERA_PLAYER_HAS_FORWARD)) ==
              (BSX_CAMERA_PLAYER_HAS_POSITION | BSX_CAMERA_PLAYER_HAS_YAW | BSX_CAMERA_PLAYER_HAS_FORWARD));
        CHECK(nearf(static_cast<float>(pp.position[0]), 100.0f));
        CHECK(nearf(static_cast<float>(pp.position[1]), 12.5f));
        CHECK(nearf(static_cast<float>(pp.position[2]), -250.0f));
        CHECK(nearf(static_cast<float>(pp.yaw_deg), 90.0f));
        CHECK(nearf(pp.forward[0], 1.0f) && nearf(pp.forward[1], 0.0f) && nearf(pp.forward[2], 0.0f));

        const float target_front[3] = {0.0f, 2.0f, 5.0f};
        float screen[3]{};
        CHECK(cam->world_to_screen(cam->context, target_front, 1920.0f, 1080.0f, screen, err, sizeof err) == BSX_OK);
        CHECK(nearf(screen[0], 960.0f, 0.5f) && nearf(screen[1], 540.0f, 0.5f) && nearf(screen[2], 10.0f));
        const float target_behind[3] = {0.0f, 2.0f, -20.0f};
        CHECK(cam->world_to_screen(cam->context, target_behind, 1920.0f, 1080.0f, screen, err, sizeof err) == BSX_E_UNAVAILABLE);

        // A flag whose hooks are missing is refused with the reason, and nothing is acquired.
        bsx_camera_lease refused_lease = 0;
        rotation_reason = "another mod's hook is in the way";
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_ROTATION,
                           &refused_lease, err, sizeof err) == BSX_E_UNAVAILABLE);
        CHECK(refused_lease == 0 && std::strstr(err, "SUPPRESS_ROTATION unavailable: another mod's hook") != nullptr);
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_INPUT,
                           &refused_lease, err, sizeof err) == BSX_OK);
        CHECK(cam->set_flags(cam->context, refused_lease, BSX_CAMERA_FLAG_SUPPRESS_ROTATION, err, sizeof err) == BSX_E_UNAVAILABLE);
        CHECK(mgr->should_suppress_input() && !mgr->should_suppress_rotation()); // the lease keeps its flags
        rotation_reason.clear();
        input_reason = "no address on this build";
        CHECK(cam->set_flags(cam->context, refused_lease, BSX_CAMERA_FLAG_SUPPRESS_INPUT, err, sizeof err) == BSX_E_UNAVAILABLE);
        CHECK(cam->set_flags(cam->context, refused_lease, BSX_CAMERA_FLAG_NONE, err, sizeof err) == BSX_OK);
        input_reason.clear();
        CHECK(cam->release(cam->context, refused_lease) == BSX_OK);
        CHECK(cam->set_flags(cam->context, refused_lease, BSX_CAMERA_FLAG_NONE, err, sizeof err) == BSX_E_NOT_FOUND);
        dof_reason = "fields moved";
        CHECK(cam_host->set_dof(cam_host->context, &lua_plugin, 1, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_E_UNAVAILABLE);
        dof_reason.clear();

        // 6. Exclusive ownership, conflict detection, and direct pose override (no WASD, no drift).
        bsx_camera_lease lease_a = 0;
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr,
                           BSX_CAMERA_FLAG_SUPPRESS_ROTATION | BSX_CAMERA_FLAG_SUPPRESS_INPUT,
                           &lease_a, err, sizeof err) == BSX_OK);
        CHECK(lease_a != 0);
        CHECK(cam->is_active(cam->context, lease_a) == 1);
        CHECK(mgr->should_suppress_rotation());
        CHECK(mgr->should_suppress_input());

        bsx_camera_owner_v1 owner{sizeof owner};
        CHECK(cam->get_owner(cam->context, &owner) == BSX_OK);
        CHECK(owner.active == 1 && std::strcmp(owner.owner, "BodyEditor") == 0);
        CHECK(owner.flags == (BSX_CAMERA_FLAG_SUPPRESS_ROTATION | BSX_CAMERA_FLAG_SUPPRESS_INPUT));

        // Second plugin gets BSX_E_BUSY naming the active owner.
        bsx_camera_lease lease_b = 0;
        CHECK(cam->acquire(cam->context, &photo_plugin, nullptr, BSX_CAMERA_FLAG_NONE,
                           &lease_b, err, sizeof err) == BSX_E_BUSY);
        CHECK(lease_b == 0);
        CHECK(std::strstr(err, "BodyEditor") != nullptr);

        // Standalone .asi requires non-empty label.
        CHECK(cam->acquire(cam->context, nullptr, "", BSX_CAMERA_FLAG_NONE, &lease_b, err, sizeof err) == BSX_E_ARGS);
        CHECK(cam->acquire(cam->context, nullptr, "Standalone", BSX_CAMERA_FLAG_NONE, &lease_b, err, sizeof err) == BSX_E_BUSY);

        // Direct set_pose across a 1000-unit tile boundary, with native camera yaw wildly rotated.
        const float pos1[3] = {1520.0f, 15.0f, -2340.0f};
        const float fwd1[3] = {0.0f, 0.0f, -1.0f};
        CHECK(cam->set_pose(cam->context, lease_a, pos1, fwd1, nullptr, err, sizeof err) == BSX_OK);
        CHECK(cam->set_fov(cam->context, lease_a, 48.0f, err, sizeof err) == BSX_OK);
        CHECK(cam->set_roll(cam->context, lease_a, 20.0f, err, sizeof err) == BSX_OK);
        float eff_fov = 0.0f;
        CHECK(mgr->should_override_fov(eff_fov) && nearf(eff_fov, 48.0f));

        // Simulate render frame with no FRAME tick (fixed-step pause!) and rotated native yaw.
        freecam_step_calls.store(0);
        SimCameraFrame sim_direct{};
        sim_direct.wpos[0] = 0.0f; sim_direct.wpos[1] = 2.0f; sim_direct.wpos[2] = -5.0f;
        simulate_render_frame(*mgr, sim_direct, 1.25f, 48.0f);
        CHECK(freecam_step_calls.load() == 0);  // built-in Free Cam movement stays OFF!
        CHECK(sim_direct.modified_mat && sim_direct.update_cell_local);
        CHECK(nearf(sim_direct.wpos[0], 1520.0f) && nearf(sim_direct.wpos[1], 15.0f) && nearf(sim_direct.wpos[2], -2340.0f));
        CHECK(sim_direct.cell[0] == 2 && sim_direct.cell[2] == -2);
        CHECK(nearf(sim_direct.clocal[0], -480.0f) && nearf(sim_direct.clocal[2], -340.0f));
        CHECK(sim_direct.post.sync_mat1_full);

        float tx = 0, ty = 0, tz = 0;
        CHECK(mgr->on_get_camera_transform(0x12345678ULL, tx, ty, tz));
        CHECK(nearf(tx, 1520.0f) && nearf(ty, 15.0f) && nearf(tz, -2340.0f));

        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK((pose.flags & (BSX_CAMERA_POSE_OWNED | BSX_CAMERA_POSE_HAS_FOV_OVERRIDE | BSX_CAMERA_POSE_HAS_ROLL_OVERRIDE)) ==
              (BSX_CAMERA_POSE_OWNED | BSX_CAMERA_POSE_HAS_FOV_OVERRIDE | BSX_CAMERA_POSE_HAS_ROLL_OVERRIDE));
        CHECK(nearf(pose.position[0], 1520.0f) && nearf(pose.forward[2], -1.0f) && nearf(pose.roll_deg, 20.0f));

        // look_at() without position_opt keeps current position and aims at target.
        const float look_target[3] = {1520.0f, 15.0f, -2330.0f};
        CHECK(cam->look_at(cam->context, lease_a, nullptr, look_target, nullptr, err, sizeof err) == BSX_OK);
        CHECK(cam->reset_roll(cam->context, lease_a, err, sizeof err) == BSX_OK);
        CHECK(cam->reset_fov(cam->context, lease_a, err, sizeof err) == BSX_OK);
        CHECK(!mgr->should_override_fov(eff_fov));
        simulate_render_frame(*mgr, sim_direct, -0.8f, 65.0f);
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK(nearf(pose.position[0], 1520.0f) && nearf(pose.forward[0], 0.0f) && nearf(pose.forward[2], 1.0f));
        CHECK(nearf(pose.roll_deg, 0.0f));

        // look_at() with explicit position_opt + zenith pole check (straight up, no NaNs).
        const float pole_pos[3] = {10.0f, 0.0f, 10.0f};
        const float pole_target[3] = {10.0f, 10.0f, 10.0f};
        CHECK(cam->look_at(cam->context, lease_a, pole_pos, pole_target, nullptr, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK(nearf(pose.forward[1], 1.0f) && std::isfinite(pose.right[0]) && std::isfinite(pose.up[0]));

        // Dynamic set_flags toggles input/rotation suppression without dropping ownership.
        CHECK(cam->set_flags(cam->context, lease_a, BSX_CAMERA_FLAG_SUPPRESS_ROTATION, err, sizeof err) == BSX_OK);
        CHECK(mgr->should_suppress_rotation() && !mgr->should_suppress_input());

        // 7. BSX.Lua coexistence: ambient FOV/roll/DOF refused while BodyEditor owns the camera.
        CHECK(cam_host->set_ambient_fov(cam_host->context, &lua_plugin, 1, 80.0f, err, sizeof err) == BSX_E_BUSY);
        CHECK(std::strstr(err, "BodyEditor") != nullptr);
        CHECK(cam_host->set_ambient_roll(cam_host->context, &lua_plugin, 12.0f, err, sizeof err) == BSX_E_BUSY);
        CHECK(cam_host->set_dof(cam_host->context, &lua_plugin, 1, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_E_BUSY);

        // The lease owner sets depth of field for itself, without touching a script's values.
        CHECK(cam->set_dof(cam->context, 0, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_E_ARGS);
        CHECK(cam->set_dof(cam->context, lease_a + 1, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_E_NOT_FOUND);
        CHECK(cam->set_dof(cam->context, lease_a, 1, 8.0f, 50.0f, 0.1f, 5.0f, err, sizeof err) == BSX_E_ARGS);
        CHECK(std::strstr(err, "aperture") != nullptr);
        dof_reason = "fields moved";
        CHECK(cam->set_dof(cam->context, lease_a, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_E_UNAVAILABLE);
        dof_reason.clear();
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(!sim_direct.post.dof_override_active); // none of the refused calls left anything behind
        CHECK(cam->set_dof(cam->context, lease_a, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(sim_direct.post.dof_override_active && sim_direct.post.dof_enabled);
        CHECK(nearf(sim_direct.post.dof_focus, 8.0f) && nearf(sim_direct.post.dof_focal, 50.0f) &&
              nearf(sim_direct.post.dof_aperture, 2.0f) && nearf(sim_direct.post.dof_bokeh, 5.0f));
        CHECK(cam->set_dof(cam->context, lease_a, 0, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(sim_direct.post.dof_override_active && !sim_direct.post.dof_enabled);
        CHECK(cam->reset_dof(cam->context, lease_a, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(!sim_direct.post.dof_override_active);
        CHECK(cam->set_dof(cam->context, lease_a, 1, 8.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_OK);

        // Release BodyEditor -> normal camera resumes cleanly, and its depth of field ends with the lease.
        CHECK(cam->release(cam->context, lease_a) == BSX_OK);
        CHECK(cam->is_active(cam->context, lease_a) == 0);
        CHECK(!mgr->should_suppress_rotation() && !mgr->should_suppress_input());
        CHECK(!mgr->on_get_camera_transform(0x12345678ULL, tx, ty, tz));
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(!sim_direct.post.dof_override_active);
        CHECK(cam->reset_dof(cam->context, lease_a, err, sizeof err) == BSX_E_NOT_FOUND);
        CHECK(cam->set_pose(cam->context, lease_a, pos1, fwd1, nullptr, err, sizeof err) == BSX_E_NOT_FOUND);

        // 8. Ambient Lua FOV/roll/DOF (Crimson Frame workflow without Free Cam, then with Free Cam,
        //    then temporarily shadowed while a native plugin holds a lease).
        CHECK(cam_host->set_ambient_fov(cam_host->context, &lua_plugin, 1, 82.0f, err, sizeof err) == BSX_OK);
        CHECK(cam_host->set_ambient_roll(cam_host->context, &lua_plugin, 15.0f, err, sizeof err) == BSX_OK);
        CHECK(cam_host->set_dof(cam_host->context, &lua_plugin, 1, 1, 6.0f, 45.0f, 2.4f, 6.0f, err, sizeof err) == BSX_OK);
        CHECK(mgr->should_override_fov(eff_fov) && nearf(eff_fov, 82.0f));

        // BodyEditor acquires -> ambient Lua FOV/roll/DOF pause cleanly during BodyEditor's lease.
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_NONE,
                           &lease_a, err, sizeof err) == BSX_OK);
        CHECK(!mgr->should_override_fov(eff_fov));
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(!sim_direct.post.dof_override_active);
        CHECK(cam->set_dof(cam->context, lease_a, 1, 9.0f, 50.0f, 2.0f, 5.0f, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(nearf(sim_direct.post.dof_focus, 9.0f));
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK(nearf(pose.roll_deg, 0.0f));

        // BodyEditor releases -> ambient Lua FOV/roll/DOF restore cleanly.
        CHECK(cam->release(cam->context, lease_a) == BSX_OK);
        CHECK(mgr->should_override_fov(eff_fov) && nearf(eff_fov, 82.0f));
        simulate_render_frame(*mgr, sim_direct, 0.0f, 82.0f);
        CHECK(sim_direct.post.dof_override_active && nearf(sim_direct.post.dof_focus, 6.0f));
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK(nearf(pose.roll_deg, 15.0f));

        // Pre-seed Free Cam position (3-arg set_free_cam_pos before acquire) and verify acquire preserves it.
        CHECK(cam_host->set_free_cam_pos(cam_host->context, 0, 77.0f, 88.0f, 99.0f,
                                         0, 0.0f, 0.0f, 1.0f, err, sizeof err) == BSX_OK);
        // Lua acquires Free Cam lease (with FREE_CAM_CONTROLS) -> BodyEditor sees conflict naming BSX.Lua:crimson_frame.
        bsx_camera_lease lua_lease = 0;
        CHECK(cam->acquire(cam->context, &lua_plugin, "crimson_frame",
                           BSX_CAMERA_FLAG_SUPPRESS_INPUT | BSX_CAMERA_FLAG_FREE_CAM_CONTROLS,
                           &lua_lease, err, sizeof err) == BSX_OK);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 82.0f);
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        // Pre-seeded (77, 88, 99) plus 1 unit along +Z from mock step_free_cam_keys.
        CHECK(nearf(pose.position[0], 77.0f, 0.05f) && nearf(pose.position[1], 88.0f, 0.05f) &&
              nearf(pose.position[2], 100.0f, 0.05f));
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_NONE,
                           &lease_a, err, sizeof err) == BSX_E_BUSY);
        CHECK(std::strstr(err, "BSX.Lua:crimson_frame") != nullptr);
        // Lua's ambient FOV/roll still work while Lua holds Free Cam!
        CHECK(cam_host->set_ambient_fov(cam_host->context, &lua_plugin, 1, 52.0f, err, sizeof err) == BSX_OK);
        CHECK(mgr->should_override_fov(eff_fov) && nearf(eff_fov, 52.0f));
        // Free Cam bookmark aim restore + keyboard flight step.
        CHECK(cam_host->set_free_cam_pos(cam_host->context, lua_lease, 10.0f, 5.0f, 20.0f,
                                         1, 1.0f, 0.0f, 0.0f, err, sizeof err) == BSX_OK);
        freecam_step_calls.store(0);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 52.0f);
        CHECK(freecam_step_calls.load() == 1);
        CHECK(cam->get_pose(cam->context, &pose, err, sizeof err) == BSX_OK);
        CHECK(nearf(pose.forward[0], 1.0f));

        // host_reset_lua_state releases Lua's lease and clears ambient state.
        cam_host->reset_lua_state(cam_host->context, &lua_plugin);
        CHECK(cam->is_active(cam->context, lua_lease) == 0);
        CHECK(!mgr->should_override_fov(eff_fov));

        // 9. Automatic restoration on SAVE_LOAD (replayed ignored!), LOAD_REQUEST, TITLE_SCREEN, plugin fault.
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_ROTATION,
                           &lease_a, err, sizeof err) == BSX_OK);
        // Replayed SAVE_LOAD must NOT release the lease.
        send_save_load(loader, BSX_EVENT_FLAG_REPLAYED);
        CHECK(cam->is_active(cam->context, lease_a) == 1);

        // Real SAVE_LOAD releases immediately and clears world_ready.
        send_save_load(loader, 0);
        CHECK(cam->is_active(cam->context, lease_a) == 0);
        CHECK(!mgr->should_suppress_rotation());
        CHECK(cam->is_available(cam->context, err, sizeof err) == 0);

        // Re-enter world -> test LOAD_REQUEST release.
        send_world_ready(loader, 2);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_INPUT,
                           &lease_a, err, sizeof err) == BSX_OK);
        bsx_load_request_event lr{sizeof lr, nullptr, 1, 2};
        loader.send(BSX_EVENT_LOAD_REQUEST, &lr);
        CHECK(cam->is_active(cam->context, lease_a) == 0);
        CHECK(!mgr->should_suppress_input());

        // Re-enter world -> test TITLE_SCREEN release.
        send_world_ready(loader, 3);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_INPUT,
                           &lease_a, err, sizeof err) == BSX_OK);
        bsx_title_screen_event ts{sizeof ts, nullptr};
        loader.send(BSX_EVENT_TITLE_SCREEN, &ts);
        CHECK(cam->is_active(cam->context, lease_a) == 0);

        // Re-enter world -> test automatic restoration on plugin callback failure.
        send_world_ready(loader, 4);
        simulate_render_frame(*mgr, sim_direct, 0.0f, 65.0f);
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_SUPPRESS_ROTATION,
                           &lease_a, err, sizeof err) == BSX_OK);
        CHECK(loader.subscribe(&editor_plugin, BSX_EVENT_FRAME,
                               [](std::uint32_t, const void*, void*) { throw std::runtime_error("boom"); },
                               nullptr) == BSX_OK);
        send_frame(loader, 3);
        CHECK(cam->is_active(cam->context, lease_a) == 0);
        CHECK(!mgr->should_suppress_rotation());
        // Stopped plugin can no longer acquire.
        CHECK(cam->acquire(cam->context, &editor_plugin, nullptr, BSX_CAMERA_FLAG_NONE,
                           &lease_a, err, sizeof err) == BSX_E_ARGS);

        // 10. Multi-threaded concurrency test (UI/worker thread updating pose/FOV/roll while
        //     render thread drives ComposeCamera + WriteCameraPose).
        CHECK(cam->acquire(cam->context, &photo_plugin, "D2DEditor",
                           BSX_CAMERA_FLAG_SUPPRESS_ROTATION | BSX_CAMERA_FLAG_SUPPRESS_INPUT,
                           &lease_b, err, sizeof err) == BSX_OK);
        std::atomic<bool> stop{false};
        std::atomic<bool> bad{false};
        std::thread ui_thread([&]() {
            for (int i = 0; i < 400; ++i) {
                const float angle = static_cast<float>(i) * 0.05f;
                const float p[3] = {std::cos(angle) * 5.0f, 2.0f, std::sin(angle) * 5.0f};
                const float t[3] = {0.0f, 1.5f, 0.0f};
                if (cam->look_at(cam->context, lease_b, p, t, nullptr, nullptr, 0) != BSX_OK) bad.store(true);
                if (cam->set_fov(cam->context, lease_b, 45.0f + (i % 40), nullptr, 0) != BSX_OK) bad.store(true);
                if (cam->set_roll(cam->context, lease_b, static_cast<float>((i % 20) - 10), nullptr, 0) != BSX_OK) bad.store(true);
                bsx_camera_pose_v1 cur{sizeof cur};
                if (cam->get_pose(cam->context, &cur, nullptr, 0) == BSX_OK) {
                    if (!std::isfinite(cur.position[0]) || !std::isfinite(cur.forward[0]) ||
                        !std::isfinite(cur.right[0]) || !std::isfinite(cur.up[0])) {
                        bad.store(true);
                    }
                }
            }
            stop.store(true, std::memory_order_release);
        });
        while (!stop.load(std::memory_order_acquire)) {
            SimCameraFrame sf{};
            simulate_render_frame(*mgr, sf, 0.3f, 60.0f);
        }
        ui_thread.join();
        CHECK(!bad.load());
        CHECK(cam->release(cam->context, lease_b) == BSX_OK);

        std::puts("bsx_camera tests passed");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "UNCAUGHT EXCEPTION: %s\n", e.what());
        return 1;
    }
}
