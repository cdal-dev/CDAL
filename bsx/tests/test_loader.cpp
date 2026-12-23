// Runs the BSX loader over the test plugins with CDAL on the fixture image.
// Arguments: fixture folder, test plugin folder, scratch folder.
#include "../src/loader.hpp"
#include "../src/thunk.hpp"

#include <cdal/cdal.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

static int failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        if (!(cond)) {                                                 \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                \
        }                                                              \
    } while (0)

namespace {

std::string read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::uint64_t g_seen[6];
void* g_seen_user;

void BSX_MSABI notify(void* user, const std::uint64_t* args) {
    g_seen_user = user;
    for (int i = 0; i < 4; ++i) g_seen[i] = args[i];
    g_seen[4] = args[9];  // the fifth argument
    volatile double clobber = 1.5;
    g_seen[5] = static_cast<std::uint64_t>(clobber * 2.0);
}

std::uint64_t BSX_MSABI five(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d, std::uint64_t e) {
    return a * 10000 + b * 1000 + c * 100 + d * 10 + e;
}

double BSX_MSABI floats(double a, double b, double c, double d) { return a + b * 2 + c * 4 + d * 8; }

// The thunk passes the arguments to notify, then calls the original with them unchanged.
void test_thunk() {
    static void* original = reinterpret_cast<void*>(&five);
    void* t = bsx::make_notify_thunk(notify, reinterpret_cast<void*>(0x5EED), &original);
    CHECK(t != nullptr);
    if (!t) return;
    using Five = std::uint64_t(BSX_MSABI*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
    CHECK(reinterpret_cast<Five>(t)(1, 2, 3, 4, 5) == 12345);
    CHECK(g_seen_user == reinterpret_cast<void*>(0x5EED));
    CHECK(g_seen[0] == 1 && g_seen[1] == 2 && g_seen[2] == 3 && g_seen[3] == 4 && g_seen[4] == 5 && g_seen[5] == 3);

#if defined(_WIN32)
    // An observer that changes LastError doesn't change what the game function sees.
    static void* original_error = reinterpret_cast<void*>(+[]() -> std::uint64_t { return ::GetLastError(); });
    void* e = bsx::make_notify_thunk(+[](void*, const std::uint64_t*) BSX_MSABI { ::SetLastError(77); }, nullptr, &original_error);
    ::SetLastError(1234);
    CHECK(e && reinterpret_cast<std::uint64_t (*)()>(e)() == 1234);
#endif

    static void* original_floats = reinterpret_cast<void*>(&floats);
    void* f = bsx::make_notify_thunk(notify, nullptr, &original_floats);
    using Floats = double(BSX_MSABI*)(double, double, double, double);
    CHECK(f && reinterpret_cast<Floats>(f)(1.0, 2.0, 3.0, 4.0) == 1.0 + 4.0 + 12.0 + 32.0);
}

struct Row {
    std::string file, name;
    bsx_plugin_state state;
    std::string reason;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return 2;
    const std::filesystem::path fixture = argv[1], plugins = argv[2], scratch = argv[3];
    std::filesystem::create_directories(scratch);
    test_thunk();

    const std::string image = read_file(fixture / "fixture.exe");
    const std::string exact = (fixture / "exact").string();
    cdal_init_options opt{};
    opt.struct_size = sizeof opt;
    opt.directory_utf8 = exact.c_str();
    opt.module_base = image.data();
    opt.module_size = image.size();
    CHECK(cdal_init_ex(&opt) == CDAL_OK);

    bsx::Config config;
    config.plugin_dir = plugins;
    config.log_path = scratch / "bsx.log";
    config.cdal_ready = true;
    static std::vector<std::string> crash_contexts;
    crash_contexts.clear();
    config.crash_context_sink = [](const char* ctx) noexcept {
        crash_contexts.emplace_back(ctx ? ctx : "<null>");
    };
    std::vector<std::uint32_t> enabled;
    bsx::Loader* running = nullptr;
    config.enable_event = [&](std::uint32_t event) {
        enabled.push_back(event);
        // A frame while Core is still in bsx_plugin_load (it subscribed to frames just before): Core
        // must not get it until it has finished loading.
        bsx_frame_event early{sizeof(bsx_frame_event), 3};
        if (event == BSX_EVENT_EQUIP && running) running->send(BSX_EVENT_FRAME, &early);
        bsx_save_loaded_event early_save{sizeof early_save, 0, 999, 0, nullptr};
        if (event == BSX_EVENT_EQUIP_APPLIED && running) running->send(BSX_EVENT_SAVE_LOADED, &early_save);
        return event == BSX_EVENT_FRAME || event >= BSX_EVENT_SAVE_LOADED
            ? std::string() : std::string("no site on this build");
    };
    bsx::Loader loader(config);
    running = &loader;
    loader.prepare();
    CHECK(loader.plugin_count() == 0);  // nothing decided before a load phase
    loader.load_early();
    CHECK(loader.is_loaded("Early") && !loader.is_loaded("Core"));
    CHECK(loader.plugin_count() == 3);
    loader.load_rest();
    loader.run();  // each phase runs once

    std::vector<Row> rows;
    for (std::uint32_t i = 0; i < loader.plugin_count(); ++i) {
        bsx_plugin_status s{};
        s.struct_size = sizeof s;
        CHECK(loader.plugin_at(i, &s) == BSX_OK);
        rows.push_back({s.file, s.name, s.state, s.reason});
        std::printf("%-22s %-14s %d %s\n", s.file, s.name, static_cast<int>(s.state), s.reason);
    }
    bsx_plugin_status s{};
    CHECK(loader.plugin_at(0, &s) == BSX_E_ARGS);  // struct_size not set
    s.struct_size = sizeof s;
    CHECK(loader.plugin_at(99, &s) == BSX_E_NOT_FOUND);

    // Load order first (requirements, then load_after, then file order), then the plugins
    // disabled before ordering, in file order.
    const struct {
        const char* name;
        bsx_plugin_state state;
        const char* reason;  // substring
    } want[] = {
        {"Early", BSX_PLUGIN_LOADED, ""},
        {"EarlyNeedsCore", BSX_PLUGIN_DISABLED, "needs plugin Core, which is not an early plugin"},
        {"EarlyX", BSX_PLUGIN_LOADED, ""},  // load_after NormalY: the phases order them, not a cycle
        {"Core", BSX_PLUGIN_LOADED, ""},
        {"UI", BSX_PLUGIN_LOADED, ""},
        {"Late", BSX_PLUGIN_LOADED, ""},
        {"NeedsMissing", BSX_PLUGIN_DISABLED, "needs Test::Missing"},
        {"NeedsAbsent", BSX_PLUGIN_DISABLED, "needs plugin Nope, which is not installed"},
        {"NeedsOff", BSX_PLUGIN_DISABLED, "needs plugin NeedsMissing, which is not loaded"},
        {"Fails", BSX_PLUGIN_FAILED, "bsx_plugin_load returned 0"},
        {"Old", BSX_PLUGIN_LOADED, ""},
        {"Future", BSX_PLUGIN_LOADED, ""},  // the second "Future"; the first is for a newer API
        {"NeedsFuture", BSX_PLUGIN_LOADED, ""},
        {"NormalY", BSX_PLUGIN_LOADED, ""},
        {"Throws", BSX_PLUGIN_LOADED, ""},
        {"LoadThrows", BSX_PLUGIN_FAILED, "bsx_plugin_load threw a C++ exception"},
        {"CycleA", BSX_PLUGIN_DISABLED, "load order cycle: it must load after CycleB"},
        {"CycleB", BSX_PLUGIN_DISABLED, "load order cycle: it must load after CycleA"},
        {"Future", BSX_PLUGIN_DISABLED, "built for BSX API 5, this BSX has API 4: update BSX"},
        {"Core", BSX_PLUGIN_DISABLED, "another plugin is already named \"Core\""},
        {nullptr, BSX_PLUGIN_DISABLED, "not a BSX plugin"},
        {nullptr, BSX_PLUGIN_DISABLED, "the plugin chose not to load"},
        {nullptr, BSX_PLUGIN_FAILED, "bsx_plugin_query threw a C++ exception"},
    };
    CHECK(rows.size() == std::size(want));
    for (std::size_t i = 0; i < rows.size() && i < std::size(want); ++i) {
        const bool ok = (!want[i].name || rows[i].name == want[i].name) && rows[i].state == want[i].state &&
                        rows[i].reason.find(want[i].reason) != std::string::npos &&
                        (*want[i].reason || rows[i].reason.empty());
        if (!ok) std::fprintf(stderr, "row %zu: %s\n", i, rows[i].name.c_str());
        CHECK(ok);
    }
    CHECK(loader.is_loaded("Core") && loader.is_loaded("Old"));
    CHECK(!loader.is_loaded("Fails") && !loader.is_loaded("NeedsMissing") && !loader.is_loaded("Nope"));

    loader.flush_log();
    const std::string log = read_file(config.log_path);
    std::printf("%s", log.c_str());
    for (const char* line : {
             "loading early Early (m_early.",
             "[Early] loaded by BSX " BSX_VERSION_STRING ", Core loaded: 0",
             "[Core] loaded by BSX " BSX_VERSION_STRING ", Core loaded: 0",
             "[Core] Test::Direct resolved, unknown event 2",
             "[Core] event 2 (FRAME) is on",
             "[Core] event 4 (EQUIP) is unavailable: no site on this build",
             "[Core] frame event 0, equip event 4",
             "[UI] loaded by BSX " BSX_VERSION_STRING ", Core loaded: 1",
             "[Core] event 1, 23 plugins, user core",
             "[Late] event 1, 23 plugins, user late",
             "10 of 23 plugins loaded",
             "asked for are off: event 4 (EQUIP): no site on this build",
         }) {
        if (log.find(line) == std::string::npos) std::fprintf(stderr, "missing log line: %s\n", line);
        CHECK(log.find(line) != std::string::npos);
    }
    CHECK(log.find("user fails") == std::string::npos);  // a failed plugin gets no events
    CHECK(enabled.size() == 5);  // each game event is tried once, even with multiple subscribers
    CHECK(log.find("generation 999") == std::string::npos); // completion sent during plugin load
    for (const char* line : {"[Core] API 4 subscribe 6 = 0", "[Core] API 4 subscribe 7 = 0",
                             "[Core] API 4 subscribe 8 = 0", "[Late] API 4 subscribe 6 = 0"})
        CHECK(log.find(line) != std::string::npos);
    const bsx_save_loaded_event saved{sizeof saved, 4, 11, 99, reinterpret_cast<void*>(0x1234)};
    const bsx_equipment_applied_event equipped{sizeof equipped, BSX_EQUIPMENT_CAUSE_UNKNOWN, 11,
        reinterpret_cast<void*>(0x1234), reinterpret_cast<void*>(0x2345), 7, 42, 0, 123, 1};
    loader.send(BSX_EVENT_SAVE_LOADED, &saved);
    loader.send(BSX_EVENT_EQUIP_APPLIED, &equipped);
    loader.send(BSX_EVENT_UNEQUIP_APPLIED, &equipped);
    bsx_frame_event frame{sizeof(bsx_frame_event), 7};
    loader.send(BSX_EVENT_FRAME, &frame);
    loader.flush_log();
    const std::string log2 = read_file(config.log_path);
    CHECK(log2.find("[Core] frame 7") != std::string::npos);
    CHECK(log2.find("[Core] frame 3") == std::string::npos);  // sent while Core was still loading
    CHECK(log2.find("[Old] frame 7") != std::string::npos); // API 1 stays loaded with the old payload
    CHECK(log2.find("[Fails] completion") == std::string::npos);
    CHECK(log2.find("[Core] completion 6 size 32 generation 11 key 99 argument 4") != std::string::npos);
    CHECK(log2.find("[Core] completion 7 size 64 generation 11 tag 7 row 42 word 123 count 1 cause 0") != std::string::npos);
    for (const auto event : {6, 7, 8}) {
        const auto core = log2.find("[Core] completion " + std::to_string(event));
        const auto late = log2.find("[Late] completion " + std::to_string(event));
        CHECK(core != std::string::npos && late != std::string::npos && core < late);
        CHECK(late < log2.find("[Core] frame 7"));
    }
    // Throws' first frame callback threw: BSX caught it, and none of its callbacks run again.
    frame.frame = 8;
    loader.send(BSX_EVENT_FRAME, &frame);
    loader.flush_log();
    const std::string log3 = read_file(config.log_path);
    const auto threw = log3.find("[Throws] frame, throwing");
    CHECK(threw != std::string::npos && log3.find("[Throws] frame, throwing", threw + 1) == std::string::npos);
    CHECK(log3.find("[Throws] a callback for event 2 threw a C++ exception") != std::string::npos);
    CHECK(log3.find("second frame callback") == std::string::npos);
    CHECK(log3.find("[Core] frame 8") != std::string::npos);
    CHECK(log.find("[Core] event") < log.find("[Late] event"));  // subscription order

    // Per-plugin crash context transitions and cleanup.
    {
        auto has_ctx = [&](const std::string& needle) {
            return std::any_of(crash_contexts.begin(), crash_contexts.end(),
                               [&](const std::string& s) { return s.find(needle) != std::string::npos; });
        };
        CHECK(has_ctx("BSX plugin query: a_core."));
        CHECK(has_ctx("BSX plugin load: Core"));
        CHECK(has_ctx("BSX plugin: Core (PLUGINS_LOADED)"));
        CHECK(has_ctx("BSX plugin: Core (FRAME)"));
        CHECK(!crash_contexts.empty() && crash_contexts.back() == "<null>");
    }

    // Per-plugin CDAL feature attribution: loaded plugins ON, missing-ID plugin OFF with claimed require row,
    // throwing plugin transitioned OFF after callback failure.
    {
        auto find_feature = [&](const char* owner, const char* feature, cdal_feature_info& out) -> bool {
            const uint32_t n = cdal_feature_count();
            for (uint32_t i = 0; i < n; ++i) {
                cdal_feature_info info{};
                info.struct_size = sizeof info;
                if (cdal_feature_at(i, &info) == CDAL_OK &&
                    std::strcmp(info.owner, owner) == 0 &&
                    std::strcmp(info.feature, feature) == 0) {
                    out = info;
                    return true;
                }
            }
            return false;
        };
        cdal_feature_info info{};
        CHECK(find_feature("Core", "plugin", info) && info.state == CDAL_FEATURE_ON);
        CHECK(find_feature("Early", "plugin", info) && info.state == CDAL_FEATURE_ON);
        CHECK(find_feature("NeedsMissing", "plugin", info) && info.state == CDAL_FEATURE_OFF &&
              std::strstr(info.reason, "needs Test::Missing") != nullptr);
        CHECK(find_feature("Throws", "plugin", info) && info.state == CDAL_FEATURE_OFF &&
              std::strstr(info.reason, "threw a C++ exception") != nullptr);
        for (uint32_t i = 0; i < cdal_feature_count(); ++i) {
            cdal_feature_info row{};
            row.struct_size = sizeof row;
            CHECK(cdal_feature_at(i, &row) == CDAL_OK);
            CHECK(row.feature[0] != '\0');
        }
    }

    // Without CDAL, plugins that list ids stay disabled and the rest load.
    bsx::Config no_cdal = config;
    no_cdal.cdal_ready = false;
    no_cdal.cdal_error = "no database";
    no_cdal.log_path = scratch / "bsx-no-cdal.log";
    {
        bsx::Loader second(no_cdal);
        second.run();
        bsx_plugin_status core{};
        core.struct_size = sizeof core;
        for (std::uint32_t i = 0; i < second.plugin_count(); ++i)
            if (second.plugin_at(i, &core) == BSX_OK && std::strcmp(core.name, "Core") == 0) break;
        CHECK(std::strcmp(core.name, "Core") == 0 && core.state == BSX_PLUGIN_DISABLED &&
              std::strstr(core.reason, "needs CDAL, which is not ready: no database"));
        CHECK(!second.is_loaded("UI") && second.is_loaded("Old"));
    }

    // An unavailable completion source is reported once and does not disable the plugin or FRAME.
    bsx::Config unavailable = config;
    unavailable.log_path = scratch / "bsx-unavailable.log";
    std::vector<std::uint32_t> attempted;
    unavailable.enable_event = [&](std::uint32_t event) {
        attempted.push_back(event);
        return event == BSX_EVENT_FRAME ? std::string() : std::string("completion witness missing");
    };
    {
        bsx::Loader third(unavailable);
        third.run();
        CHECK(third.is_loaded("Core") && third.is_loaded("Old"));
        third.send(BSX_EVENT_SAVE_LOADED, &saved);
        third.send(BSX_EVENT_EQUIP_APPLIED, &equipped);
        third.send(BSX_EVENT_UNEQUIP_APPLIED, &equipped);
        third.send(BSX_EVENT_FRAME, &frame);
        third.flush_log();
        const auto text = read_file(unavailable.log_path);
        CHECK(attempted.size() == 5);
        CHECK(text.find("[Core] API 4 subscribe 6 = 4") != std::string::npos);
        CHECK(text.find("[Core] API 4 subscribe 7 = 4") != std::string::npos);
        CHECK(text.find("[Core] API 4 subscribe 8 = 4") != std::string::npos);
        CHECK(text.find("[Core] completion") == std::string::npos);
        CHECK(text.find("[Core] frame 8") != std::string::npos);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
