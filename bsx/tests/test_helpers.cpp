// Offline ABI, lifetime and helper tests. No game image or hooks are used.
#include "../src/loader.hpp"
#include "plugins/bsx_api1.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <future>
#include <iterator>
#include <stdexcept>
#include <thread>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { \
    std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

static_assert(BSX_API_VERSION >= 3);
static_assert(offsetof(bsx_interface, unsubscribe) == sizeof(bsx_v1_interface));
#define SAME_OFFSET(type, old, field) static_assert(offsetof(type, field) == offsetof(old, field))
SAME_OFFSET(bsx_plugin_info, bsx_v1_plugin_info, flags);
SAME_OFFSET(bsx_plugin_info, bsx_v1_plugin_info, load_after);
SAME_OFFSET(bsx_interface, bsx_v1_interface, subscribe);
SAME_OFFSET(bsx_interface, bsx_v1_interface, is_loaded);
static_assert(sizeof(bsx_frame_event) == sizeof(bsx_v1_frame_event));

namespace {
using namespace std::chrono_literals;
std::string read_file(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void count_event(std::uint32_t, const void*, void* user) { ++*static_cast<int*>(user); }
void count_deferred(void* user) { ++*static_cast<int*>(user); }

struct SelfRemoval {
    const bsx_interface* api;
    int calls = 0;
    bsx_result result = BSX_E_ARGS;
};
void remove_self(std::uint32_t event, const void*, void* user) {
    auto& s = *static_cast<SelfRemoval*>(user);
    ++s.calls;
    s.result = s.api->unsubscribe(s.api->self, event, remove_self);
    s.api->unsubscribe(s.api->self, event, count_event); // also cancel a later snapshot entry
}

struct Blocking {
    std::promise<void> entered, release;
    std::shared_future<void> released = release.get_future().share();
    std::atomic<int> calls{0};
    std::atomic<bool> finished{false};
};
void blocking(std::uint32_t, const void*, void* user) {
    auto& b = *static_cast<Blocking*>(user);
    if (++b.calls == 1) b.entered.set_value();
    b.released.wait();
    b.finished = true;
}

void test_unsubscribe(bsx::Loader& loader, const bsx_interface& api) {
    CHECK(api.unsubscribe(nullptr, BSX_EVENT_EQUIP, count_event) == BSX_E_ARGS);
    CHECK(api.unsubscribe(api.self, BSX_EVENT_EQUIP, nullptr) == BSX_E_ARGS);
    CHECK(api.unsubscribe(api.self, 999, count_event) == BSX_E_UNKNOWN_EVENT);
    CHECK(api.unsubscribe(api.self, BSX_EVENT_EQUIP, count_event) == BSX_E_NOT_FOUND);

    SelfRemoval first{&api}, duplicate{&api};
    int pending = 0;
    CHECK(api.subscribe(api.self, BSX_EVENT_EQUIP, remove_self, &first) == BSX_OK);
    CHECK(api.subscribe(api.self, BSX_EVENT_EQUIP, remove_self, &duplicate) == BSX_OK);
    CHECK(api.subscribe(api.self, BSX_EVENT_EQUIP, count_event, &pending) == BSX_OK);
    loader.send(BSX_EVENT_EQUIP, nullptr);
    loader.send(BSX_EVENT_EQUIP, nullptr);
    CHECK(first.calls == 1 && first.result == BSX_OK && duplicate.calls == 0 && pending == 0);

    // Two threads: unsubscribe cannot return while the removed callback uses its data.
    Blocking b;
    CHECK(api.subscribe(api.self, BSX_EVENT_EQUIP, blocking, &b) == BSX_OK);
    auto dispatch = std::async(std::launch::async, [&] { loader.send(BSX_EVENT_EQUIP, nullptr); });
    CHECK(b.entered.get_future().wait_for(5s) == std::future_status::ready);
    std::promise<void> removing;
    auto removed = std::async(std::launch::async, [&] {
        removing.set_value();
        const auto result = api.unsubscribe(api.self, BSX_EVENT_EQUIP, blocking);
        return std::make_pair(result, b.finished.load());
    });
    removing.get_future().wait();
    CHECK(removed.wait_for(50ms) == std::future_status::timeout);
    b.release.set_value();
    const auto result = removed.get();
    dispatch.get();
    CHECK(result.first == BSX_OK && result.second);
    loader.send(BSX_EVENT_EQUIP, nullptr);
    CHECK(b.calls == 1);

    // Removal is scoped to plugin + event + callback; a fresh subscription works again.
    int calls = 0;
    CHECK(api.subscribe(api.self, BSX_EVENT_EQUIP, count_event, &calls) == BSX_OK);
    loader.send(BSX_EVENT_EQUIP, nullptr);
    CHECK(calls == 1);
    CHECK(api.unsubscribe(api.self, BSX_EVENT_EQUIP, count_event) == BSX_OK);
}

struct Ordered {
    const bsx_interface* api;
    std::vector<int> seen;
    std::thread::id ran_on;
};
void third(void* user) { static_cast<Ordered*>(user)->seen.push_back(3); }
void fourth(void* user) { static_cast<Ordered*>(user)->seen.push_back(4); }
void first(void* user) {
    auto& o = *static_cast<Ordered*>(user);
    o.seen.push_back(1);
    o.ran_on = std::this_thread::get_id();
    CHECK(o.api->defer(o.api->self, third, user) == BSX_OK);
}
void second(void* user) { static_cast<Ordered*>(user)->seen.push_back(2); }
void ordered_frame(std::uint32_t event, const void*, void* user) {
    auto& o = *static_cast<Ordered*>(user);
    o.seen.push_back(10);
    CHECK(o.api->defer(o.api->self, fourth, user) == BSX_OK);
    CHECK(o.api->unsubscribe(o.api->self, event, ordered_frame) == BSX_OK);
}
void test_defer(bsx::Loader& loader, const bsx_interface& api, const bsx_interface& other,
                const bsx_frame_event& frame) {
    CHECK(api.defer(nullptr, first, nullptr) == BSX_E_ARGS);
    CHECK(api.defer(api.self, nullptr, nullptr) == BSX_E_ARGS);
    Ordered o{&api, {}, {}};
    bsx_result queued = BSX_E_ARGS;
    std::thread worker([&] { queued = api.defer(api.self, first, &o); });
    worker.join();
    CHECK(queued == BSX_OK && o.seen.empty());
    CHECK(other.defer(other.self, second, &o) == BSX_OK); // FIFO across providers
    CHECK(api.subscribe(api.self, BSX_EVENT_FRAME, ordered_frame, &o) == BSX_OK);
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(o.seen == std::vector<int>({1, 2, 10}));
    CHECK(o.ran_on == std::this_thread::get_id());
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(o.seen == std::vector<int>({1, 2, 10, 3, 4}));
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(o.seen.size() == 5); // every accepted call runs once
}

void test_settings(const bsx_interface& api, const bsx_interface& other, const bsx_interface& missing) {
    CHECK(api.config_int(api.self, "Main", "Number", 7) == 42);
    CHECK(other.config_int(other.self, "Main", "Number", 7) == -9);
    CHECK(missing.config_int(missing.self, "Main", "Number", 7) == 7);
    CHECK(api.config_int(api.self, nullptr, "Root", 0) == 5);
    CHECK(api.config_int(api.self, "Main", "Positive", 0) == 12);
    CHECK(api.config_int(api.self, "Main", "Min", 0) == INT32_MIN);
    CHECK(api.config_int(api.self, "Main", "Max", 0) == INT32_MAX);
    for (const char* key : {"Absent", "Bad", "Overflow", "Empty", "MixedSigns", "Quoted"})
        CHECK(api.config_int(api.self, "Main", key, 71) == 71);
    CHECK(api.config_int(api.self, "main", "Number", 7) == 7);
    CHECK(api.config_int(nullptr, "Main", "Number", 7) == 7);
    CHECK(api.config_int(api.self, "Main", nullptr, 7) == 7);

    char buffer[6] = {'x', 'x', 'x', 'x', 'x', '!'};
    CHECK(api.config_string(api.self, "Main", "Text", "fallback", buffer, 5) == 7);
    CHECK(std::strcmp(buffer, "hell") == 0 && buffer[5] == '!');
    CHECK(api.config_string(api.self, "Main", "Text", nullptr, nullptr, 0) == 7);
    CHECK(api.config_string(api.self, "Main", "Text", nullptr, buffer, 0) == 7 && buffer[0] == 'h');
    CHECK(api.config_string(api.self, "Main", "Text", nullptr, buffer, 1) == 7 && buffer[0] == '\0');
    CHECK(api.config_string(api.self, "Main", "Absent", "yes", buffer, sizeof buffer) == 4);
    CHECK(std::strcmp(buffer, "yes") == 0);
    CHECK(api.config_string(api.self, "Main", "Empty", "yes", buffer, sizeof buffer) == 1 && !buffer[0]);
    CHECK(api.config_string(nullptr, nullptr, nullptr, nullptr, buffer, sizeof buffer) == 1 && !buffer[0]);
    char utf8[16]{};
    CHECK(api.config_string(api.self, "Main", "Utf8", "", utf8, sizeof utf8) == 3);
    CHECK(std::strcmp(utf8, "\xC3\xA5") == 0);
}

void throwing_event(std::uint32_t, const void*, void*) { throw std::runtime_error("fixture"); }

struct ExternalMenuFixture {
    std::atomic<int> calls{0};
    std::atomic<bool> open{true};
    std::promise<void>* entered = nullptr;
    std::shared_future<void> release;
    const bsx_external_menu_host_service_v1* reenter_host = nullptr;
    bsx_plugin* reenter_plugin = nullptr;
    std::atomic<int> reenter_result{BSX_OK};
    const bsx_overlay_state_service_v1* recurse_svc = nullptr;
    uint8_t recurse_result = 1u;
    bool should_throw = false;
};

uint8_t external_menu_is_open(void* user) {
    auto& f = *static_cast<ExternalMenuFixture*>(user);
    const int n = ++f.calls;
    if (f.should_throw) throw std::runtime_error("external menu boom");
    if (f.recurse_svc) {
        f.recurse_result = f.recurse_svc->is_open(f.recurse_svc->context);
    }
    if (f.reenter_host && f.reenter_plugin) {
        f.reenter_result.store(f.reenter_host->unregister_external_menu(f.reenter_plugin));
    }
    if (f.entered && n == 1) f.entered->set_value();
    if (f.release.valid()) f.release.wait();
    return f.open.load() ? 1u : 0u;
}

uint8_t raw_fallback_is_open(void*) { return 1u; }

void test_external_menu(bsx::Loader& loader, const bsx_interface& api,
                        const bsx_interface& other, const bsx_interface& load_owner) {
    const auto* host = static_cast<const bsx_external_menu_host_service_v1*>(
        api.get_service(BSX_EXTERNAL_MENU_HOST_SERVICE));
    CHECK(host && host->struct_size >= sizeof(*host) &&
          host->api_version == BSX_EXTERNAL_MENU_HOST_VERSION &&
          host->register_external_menu && host->unregister_external_menu);
    CHECK(loader.get_public_service(BSX_EXTERNAL_MENU_HOST_SERVICE) == nullptr);
    int dummy = 0;
    CHECK(api.register_service(api.self, BSX_EXTERNAL_MENU_HOST_SERVICE, &dummy) == BSX_E_ARGS);
    if (!host) return;

    // NeedsFutureHeaders registered during bsx_plugin_load and succeeded; FailsHelpers also registered
    // during bsx_plugin_load but failed and was cleared automatically.
    const auto* load_svc = static_cast<const bsx_overlay_state_service_v1*>(
        api.get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1));
    CHECK(load_svc && load_svc->struct_size == sizeof(*load_svc) &&
          load_svc->api_version == BSX_OVERLAY_STATE_VERSION && load_svc->is_open);
    CHECK(loader.get_public_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == load_svc);
    CHECK(load_svc && load_svc->is_open(load_svc->context) == 1u);
    CHECK(host->unregister_external_menu(api.self) == BSX_E_ARGS);
    CHECK(host->unregister_external_menu(load_owner.self) == BSX_OK);
    CHECK(api.get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == nullptr);
    CHECK(load_svc && load_svc->is_open(load_svc->context) == 0u);

    // Backward compatibility: raw register_service works as fallback when no managed registration is active.
    bsx_overlay_state_service_v1 raw_svc{sizeof raw_svc, BSX_OVERLAY_STATE_VERSION, nullptr, &raw_fallback_is_open};
    CHECK(api.register_service(api.self, BSX_EXTERNAL_MENU_STATE_SERVICE_V1, &raw_svc) == BSX_OK);
    CHECK(api.get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == &raw_svc);
    CHECK(loader.get_public_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == &raw_svc);

    // Argument and struct_size validation (including forward-compatible larger struct_size).
    ExternalMenuFixture fixture;
    bsx_external_menu_registration reg{sizeof reg, BSX_EXTERNAL_MENU_REGISTRATION_VERSION,
                                       &fixture, &external_menu_is_open};
    CHECK(host->register_external_menu(nullptr, &reg) == BSX_E_ARGS);
    CHECK(host->register_external_menu(api.self, nullptr) == BSX_E_ARGS);
    auto bad = reg; bad.is_open = nullptr;
    CHECK(host->register_external_menu(api.self, &bad) == BSX_E_ARGS);
    bad = reg; bad.api_version = 99u;
    CHECK(host->register_external_menu(api.self, &bad) == BSX_E_ARGS);
    bad = reg; bad.struct_size = offsetof(bsx_external_menu_registration, is_open);
    CHECK(host->register_external_menu(api.self, &bad) == BSX_E_ARGS);
    struct ExtendedReg { bsx_external_menu_registration base; uint64_t extra; };
    ExtendedReg ext{reg, 0x1234u};
    ext.base.struct_size = sizeof(ext);
    CHECK(host->register_external_menu(api.self, &ext.base) == BSX_OK);

    // Managed registration takes precedence over raw fallback; double-register rejected.
    const auto* managed_svc = static_cast<const bsx_overlay_state_service_v1*>(
        api.get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1));
    CHECK(managed_svc == load_svc);
    CHECK(loader.get_public_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == managed_svc);
    CHECK(managed_svc->is_open(managed_svc->context) == 1u && fixture.calls == 1);
    CHECK(host->register_external_menu(api.self, &reg) == BSX_E_ARGS);
    CHECK(host->register_external_menu(other.self, &reg) == BSX_E_ARGS);
    fixture.open = false;
    CHECK(managed_svc->is_open(managed_svc->context) == 0u && fixture.calls == 2);

    // Re-entrant unregister and recursive is_open from inside is_open do not deadlock.
    fixture.calls = 0;
    fixture.open = true;
    fixture.reenter_host = host;
    fixture.reenter_plugin = api.self;
    fixture.recurse_svc = managed_svc;
    CHECK(managed_svc->is_open(managed_svc->context) == 1u);
    CHECK(fixture.reenter_result.load() == BSX_E_ARGS);
    CHECK(fixture.recurse_result == 0u);
    CHECK(fixture.calls == 1);
    fixture.reenter_host = nullptr;
    fixture.reenter_plugin = nullptr;
    fixture.recurse_svc = nullptr;

    // Cross-thread drain + concurrent same-plugin unregister + foreign-plugin unregister during drain.
    std::promise<void> entered, release;
    fixture.calls = 0;
    fixture.entered = &entered;
    fixture.release = release.get_future().share();
    auto caller = std::async(std::launch::async, [&] {
        return managed_svc->is_open(managed_svc->context);
    });
    CHECK(entered.get_future().wait_for(5s) == std::future_status::ready);
    auto unreg1 = std::async(std::launch::async, [&] { return host->unregister_external_menu(api.self); });
    auto unreg2 = std::async(std::launch::async, [&] { return host->unregister_external_menu(api.self); });
    CHECK(unreg1.wait_for(25ms) == std::future_status::timeout);
    CHECK(unreg2.wait_for(25ms) == std::future_status::timeout);
    CHECK(host->unregister_external_menu(other.self) == BSX_E_ARGS);
    CHECK(host->register_external_menu(other.self, &reg) == BSX_E_ARGS);
    release.set_value();
    CHECK(caller.get() == 1u);
    const bsx_result r1 = unreg1.get();
    const bsx_result r2 = unreg2.get();
    CHECK((r1 == BSX_OK && r2 == BSX_E_NOT_FOUND) || (r1 == BSX_E_NOT_FOUND && r2 == BSX_OK));
    CHECK(managed_svc->is_open(managed_svc->context) == 0u);
    // Slot must be fully cleared before either concurrent drainer returns, so immediate re-register succeeds.
    fixture.entered = nullptr;
    fixture.release = {};
    CHECK(host->register_external_menu(api.self, &reg) == BSX_OK);
    CHECK(host->unregister_external_menu(api.self) == BSX_OK);
    // Raw fallback resumes once managed registration is unregistered.
    CHECK(api.get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == &raw_svc);
    CHECK(host->unregister_external_menu(api.self) == BSX_E_NOT_FOUND);

    // Re-registration by same plugin, then by another plugin.
    fixture.entered = nullptr;
    fixture.release = {};
    fixture.calls = 0;
    CHECK(host->register_external_menu(api.self, &reg) == BSX_OK);
    CHECK(managed_svc->is_open(managed_svc->context) == 1u && fixture.calls == 1);
    CHECK(host->unregister_external_menu(api.self) == BSX_OK);
    CHECK(host->register_external_menu(other.self, &reg) == BSX_OK);
    CHECK(managed_svc->is_open(managed_svc->context) == 1u && fixture.calls == 2);

    // Automatic drain via callback_failed while another thread concurrently calls get_service().
    std::promise<void> fail_entered, fail_release;
    fixture.calls = 0;
    fixture.entered = &fail_entered;
    fixture.release = fail_release.get_future().share();
    auto fail_caller = std::async(std::launch::async, [&] {
        return managed_svc->is_open(managed_svc->context);
    });
    CHECK(fail_entered.get_future().wait_for(5s) == std::future_status::ready);
    CHECK(other.subscribe(other.self, BSX_EVENT_EQUIP, throwing_event, nullptr) == BSX_OK);
    auto fail_trigger = std::async(std::launch::async, [&] {
        loader.send(BSX_EVENT_EQUIP, nullptr);
    });
    // While callback_failed is draining external_menu_, get_service("Helpers") must not deadlock on Loader::mutex_.
    std::this_thread::sleep_for(20ms);
    CHECK(api.get_service("Helpers") != nullptr);
    CHECK(fail_trigger.wait_for(10ms) == std::future_status::timeout);
    fail_release.set_value();
    CHECK(fail_caller.get() == 1u);
    fail_trigger.get();
    CHECK(managed_svc->is_open(managed_svc->context) == 0u);
    CHECK(host->register_external_menu(other.self, &reg) == BSX_E_ARGS);
    CHECK(host->unregister_external_menu(other.self) == BSX_E_ARGS);

    // Exception inside is_open disables the faulty plugin cleanly without self-deadlock.
    ExternalMenuFixture throwing_fixture;
    throwing_fixture.should_throw = true;
    bsx_external_menu_registration throw_reg{sizeof throw_reg, BSX_EXTERNAL_MENU_REGISTRATION_VERSION,
                                             &throwing_fixture, &external_menu_is_open};
    CHECK(host->register_external_menu(load_owner.self, &throw_reg) == BSX_OK);
    CHECK(managed_svc->is_open(managed_svc->context) == 0u);
    CHECK(host->register_external_menu(load_owner.self, &throw_reg) == BSX_E_ARGS);
    // Healthy plugin can still register after another plugin faulted.
    fixture.entered = nullptr;
    fixture.release = {};
    fixture.calls = 0;
    CHECK(host->register_external_menu(api.self, &reg) == BSX_OK);
    CHECK(managed_svc->is_open(managed_svc->context) == 1u);
    CHECK(host->unregister_external_menu(api.self) == BSX_OK);
}
struct ThrowDeferred { const bsx_interface* api; int* calls; };
void throwing_deferred(void* user) {
    const auto& d = *static_cast<ThrowDeferred*>(user);
    CHECK(d.api->defer(d.api->self, count_deferred, d.calls) == BSX_OK);
    throw std::runtime_error("fixture");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::filesystem::path plugins = argv[1], scratch = argv[2];
    std::filesystem::create_directories(scratch);
#ifdef _WIN32
    const char* suffix = ".dll.ini";
#else
    const char* suffix = ".so.ini";
#endif
    const auto ini = plugins / (std::string("a_helpers") + suffix);
    {
        std::ofstream f(ini, std::ios::binary);
        f << "\xEF\xBB\xBF" "Root = 5\r\n; comment\r\n# comment\r\n[Main]\r\n"
             "Number=1\r\nNumber = 42 \r\nPositive=+12\r\nMin=-2147483648\r\nMax=2147483647\r\n"
             "Bad=9oops\r\nOverflow=2147483648\r\nMixedSigns=+-1\r\nQuoted=\"3\"\r\n"
             "Text=hello!\r\nEmpty=\r\nUtf8=\xC3\xA5\r\nignored line\r\n";
        std::ofstream other(plugins / (std::string("b_future_headers") + suffix));
        other << "[Main]\nNumber=-9\n";
    }
    bsx::Config config;
    config.plugin_dir = plugins;
    config.log_path = scratch / "helpers.log";
    bsx::Loader* active = nullptr;
    int frame_hooks = 0;
    const bsx_frame_event frame{sizeof frame, 1};
    config.enable_event = [&](std::uint32_t event) {
        if (event == BSX_EVENT_FRAME) ++frame_hooks;
        if (event == BSX_EVENT_SAVE_LOAD) active->send(BSX_EVENT_FRAME, &frame);
        return std::string();
    };
    bsx::Loader loader(config);
    active = &loader;
    loader.run();
    const auto* api = static_cast<const bsx_interface*>(loader.get_service("Helpers"));
    const auto* other = static_cast<const bsx_interface*>(loader.get_service("FutureHeaders"));
    const auto* short_info = static_cast<const bsx_interface*>(loader.get_service("ShortInfo"));
    const auto* load_owner = static_cast<const bsx_interface*>(loader.get_service("NeedsFutureHeaders"));
    CHECK(api && other && short_info && load_owner);
    if (!api || !other || !short_info || !load_owner) return 1;
    CHECK(loader.is_loaded("FrozenAPI1") && loader.is_loaded("NeedsFutureHeaders"));
    CHECK(!loader.is_loaded("NeedsNewAPI") && !loader.is_loaded("FailsHelpers"));
    CHECK(loader.get_service("FailsHelpers") == nullptr);
    CHECK(api->struct_size == sizeof(bsx_interface) && api->api_version == BSX_API_VERSION);
    CHECK(frame_hooks == 1); // defer installs FRAME even without a FRAME subscriber at that point
    CHECK(api->self->status.empty()); // the frame during load did not run deferred work
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(api->self->status == "deferred from load");
    test_settings(*api, *other, *short_info);
    { std::ofstream changed(ini); changed << "[Main]\nNumber=99\n"; }
    CHECK(api->config_int(api->self, "Main", "Number", 7) == 42); // immutable startup snapshot

    std::array<char, BSX_STATUS_MAX_LENGTH> long_status;
    long_status.fill('x'); // deliberately no terminator: reading must stop at the cap
    api->set_status(api->self, long_status.data());
    long_status.fill('y');
    CHECK(api->self->status == std::string(BSX_STATUS_MAX_LENGTH, 'x'));
    api->set_status(api->self, "ready\r\nnow");
    CHECK(api->self->status == "ready  now");
    api->set_status(api->self, nullptr);
    CHECK(api->self->status.empty());
    api->set_status(nullptr, "ignored");

    static int service_a = 1, service_b = 2;
    const auto* status = static_cast<const bsx_status_service_v1*>(api->get_service("BSX.Status/1"));
    CHECK(status && status->struct_size == sizeof(*status) && status->api_version == 1);
    CHECK(api->register_service(api->self, "BSX.Status/1", &service_a) == BSX_E_ARGS);
    api->set_status(api->self, "copied status");
    bool found_status = false;
    for (uint32_t i = 0; status && i < status->count(); ++i) {
        bsx_status_row_v1 row{}; CHECK(status->at(i, &row) == BSX_OK);
        if (std::strcmp(row.name, "Helpers") == 0) {
            CHECK(std::strcmp(row.status, "copied status") == 0);
            api->set_status(api->self, "changed after copy");
            CHECK(std::strcmp(row.status, "copied status") == 0); found_status = true;
        }
    }
    CHECK(found_status);
    bsx_status_row_v1 absent{};
    CHECK(status->at(status->count(), &absent) == BSX_E_NOT_FOUND);
    CHECK(status->at(0, nullptr) == BSX_E_ARGS);
    CHECK(api->register_service(api->self, "Example/1", &service_a) == BSX_OK);
    CHECK(other->get_service("Example/1") == &service_a);
    CHECK(other->register_service(other->self, "Example/1", &service_b) == BSX_E_ARGS);
    CHECK(api->register_service(api->self, "Example/1", &service_b) == BSX_OK);
    CHECK(api->get_service("Example/1") == &service_b);
    CHECK(!api->get_service("example/1") && !api->get_service(nullptr) && !api->get_service(""));
    CHECK(api->register_service(nullptr, "Invalid", &service_a) == BSX_E_ARGS);
    CHECK(api->register_service(api->self, nullptr, &service_a) == BSX_E_ARGS);
    CHECK(api->register_service(api->self, "", &service_a) == BSX_E_ARGS);
    CHECK(api->register_service(api->self, "Invalid", nullptr) == BSX_E_ARGS);
    CHECK(loader.get_public_service("BSX.Status/1") == status);
    CHECK(loader.get_public_service("Example/1") == &service_b);
    CHECK(!loader.get_public_service(nullptr) && !loader.get_public_service("") &&
          !loader.get_public_service("example/1"));
    CHECK(loader.get_public_service("BSX.WindowInput/1") == nullptr);
    int dummy = 0;
    CHECK(api->register_service(api->self, "BSX.Lua.Approval/1", &dummy) == BSX_OK);
    CHECK(api->register_service(api->self, "BSX.Lua.Approval/2", &dummy) == BSX_OK);
    CHECK(api->register_service(api->self, "BSX.Lua.Approval/3", &dummy) == BSX_OK);
    CHECK(api->register_service(api->self, "BSX.Lua.Console/1", &dummy) == BSX_OK);
    CHECK(api->get_service("BSX.Lua.Approval/2") == &dummy);
    CHECK(loader.get_public_service("BSX.Lua.Approval/1") == nullptr);
    CHECK(loader.get_public_service("BSX.Lua.Approval/2") == nullptr);
    CHECK(loader.get_public_service("BSX.Lua.Approval/3") == nullptr);
    CHECK(loader.get_public_service("BSX.Lua.Console/1") == nullptr);

    test_unsubscribe(loader, *api);
    test_defer(loader, *api, *other, frame);

    int dropped = 0, healthy = 0;
    CHECK(other->defer(other->self, count_deferred, &dropped) == BSX_OK);
    test_external_menu(loader, *api, *other, *load_owner);
    CHECK(!api->get_service("FutureHeaders"));
    CHECK(!loader.get_public_service("FutureHeaders"));
    CHECK(other->defer(other->self, count_deferred, &dropped) == BSX_E_ARGS);
    CHECK(other->register_service(other->self, "Rejected", &service_a) == BSX_E_ARGS);
    ThrowDeferred throwing{short_info, &dropped};
    CHECK(short_info->defer(short_info->self, throwing_deferred, &throwing) == BSX_OK);
    CHECK(short_info->defer(short_info->self, count_deferred, &dropped) == BSX_OK);
    CHECK(api->defer(api->self, count_deferred, &healthy) == BSX_OK);
    loader.send(BSX_EVENT_FRAME, &frame);
    loader.send(BSX_EVENT_FRAME, &frame);
    CHECK(dropped == 0 && healthy == 1 && !api->get_service("ShortInfo"));
    loader.flush_log();
    const auto log = read_file(config.log_path);
    for (const char* expected : {
        "needs BSX API 5 (built for API 5), this BSX has API 4: update BSX",
        "[FrozenAPI1] API 1 frame delivered",
        "[FailsHelpers] dropped 1 deferred call(s): plugin is switched off",
        "[FutureHeaders] dropped 1 deferred call(s): plugin is switched off",
        "[ShortInfo] dropped 2 deferred call(s): plugin is switched off",
        "[ShortInfo] a deferred call threw a C++ exception",
        "[Helpers] status: ready  now"}) CHECK(log.find(expected) != std::string::npos);

    // No game hook available: defer reports the same cached failure as subscribe.
    config.log_path = scratch / "unavailable.log";
    int attempts = 0;
    config.enable_event = [&](std::uint32_t) { ++attempts; return std::string("no FRAME hook"); };
    {
        bsx::Loader unavailable(config);
        unavailable.run();
        const auto* provider = static_cast<const bsx_interface*>(unavailable.get_service("FutureHeaders"));
        CHECK(provider != nullptr);
        if (provider) {
            CHECK(provider->defer(provider->self, count_deferred, &dropped) == BSX_E_UNAVAILABLE);
            CHECK(provider->defer(provider->self, count_deferred, &dropped) == BSX_E_UNAVAILABLE);
        }
        CHECK(attempts == 1);
    }

    // Early events go on in the early phase, before any plugin loads, because these plugins are
    // built for API 2 or later (test_replay covers a folder with none).
    config.log_path = scratch / "early.log";
    config.early_events = {BSX_EVENT_SAVE_LOAD};
    std::vector<std::uint32_t> early_enabled;
    config.enable_event = [&](std::uint32_t event) { early_enabled.push_back(event); return std::string(); };
    {
        bsx::Loader early(config);
        early.load_early();
        CHECK(early_enabled == std::vector<std::uint32_t>{BSX_EVENT_SAVE_LOAD});
        CHECK(early.plugin_count() == 0); // nothing decided or loaded yet
        early.load_rest();
        early.flush_log();
        CHECK(read_file(config.log_path).find("event 3 (SAVE_LOAD) goes on before plugins load") != std::string::npos);
    }
    if (failures) std::fprintf(stderr, "%d helper failure(s)\n", failures);
    else std::puts("BSX helper checks passed (ABI 1/2, two-thread unsubscribe, defer, settings, status, services)");
    return failures ? 1 : 0;
}
