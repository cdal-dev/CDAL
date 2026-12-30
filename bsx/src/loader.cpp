// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "loader.hpp"
#include "resource_provider.hpp"
#include "focus_ready.hpp"
#include "camera.hpp"
#include "control.hpp"
#include "world.hpp"
#include "locale.hpp"
#include "settings_store.hpp"
#if defined(_WIN32)
#include "cosave.hpp"
#include "quiet_load.hpp"
#endif
#include "callback_guard.hpp"
#include "buffered_log.hpp"
#include "combat_events.hpp"
#include "window_input.hpp"

#include <bsx/resource_report.h>
#include <cdal/cdal.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <set>
#include <utility>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif

namespace bsx {
namespace {

Loader* g_loader = nullptr;

// Names for log lines, so bsx.log says "event 6 (SAVE_LOADED)" and not only the number.
std::string event_label(std::uint32_t event) {
    static const char* const names[] = {nullptr, "PLUGINS_LOADED", "FRAME", "SAVE_LOAD", "EQUIP", "UNEQUIP",
        "SAVE_LOADED", "EQUIP_APPLIED", "UNEQUIP_APPLIED", "WORLD_READY", "TITLE_SCREEN", "LOAD_REQUEST",
        "WEAPON_SWAP", "QUICK_SLOT_USE", "MOVIE", "BATTLE_STATE", "STAT_CHANGE", "SAVE_LOAD_AFTER",
        "EQUIP_AFTER", "UNEQUIP_AFTER", "LOAD_REQUEST_AFTER", "WEAPON_SWAP_AFTER", "QUICK_SLOT_USE_AFTER",
        "MOVIE_AFTER", "BATTLE_STATE_AFTER", "KEY", "HIT", "DEATH", "REVIVE"};
    std::string out = "event " + std::to_string(event);
    if (event < sizeof names / sizeof *names && names[event]) out += std::string(" (") + names[event] + ")";
    return out;
}
const char* event_short_name(std::uint32_t event) noexcept {
    static const char* const names[] = {nullptr, "PLUGINS_LOADED", "FRAME", "SAVE_LOAD", "EQUIP", "UNEQUIP",
        "SAVE_LOADED", "EQUIP_APPLIED", "UNEQUIP_APPLIED", "WORLD_READY", "TITLE_SCREEN", "LOAD_REQUEST",
        "WEAPON_SWAP", "QUICK_SLOT_USE", "MOVIE", "BATTLE_STATE", "STAT_CHANGE", "SAVE_LOAD_AFTER",
        "EQUIP_AFTER", "UNEQUIP_AFTER", "LOAD_REQUEST_AFTER", "WEAPON_SWAP_AFTER", "QUICK_SLOT_USE_AFTER",
        "MOVIE_AFTER", "BATTLE_STATE_AFTER", "KEY", "HIT", "DEATH", "REVIVE"};
    if (event < sizeof names / sizeof *names && names[event]) return names[event];
    return "UNKNOWN";
}
void report_cdal_feature(const char* owner, const char* feature, bool on, const char* reason,
                         const std::vector<std::uint32_t>& ids) noexcept {
    if (!owner || !*owner || !feature || !*feature) return;
#if defined(_WIN32)
    // Resolve dynamically so BSX.asi keeps zero new delay-load imports from cdal.dll.
    using ReportFn = cdal_result (*)(const cdal_feature_report*);
    static std::atomic<ReportFn> cached{nullptr};
    ReportFn fn = cached.load(std::memory_order_acquire);
    if (!fn) {
        if (const HMODULE m = ::GetModuleHandleW(L"cdal.dll")) {
            fn = reinterpret_cast<ReportFn>(reinterpret_cast<void (*)()>(::GetProcAddress(m, "cdal_report_feature")));
            if (fn) cached.store(fn, std::memory_order_release);
        }
    }
    if (!fn) return;
#else
    auto fn = &cdal_report_feature;
#endif
    cdal_feature_report r{};
    r.struct_size = sizeof(r);
    r.owner = owner;
    r.feature = feature;
    r.state = on ? CDAL_FEATURE_ON : CDAL_FEATURE_OFF;
    r.reason = on ? nullptr : (reason && *reason ? reason : "unavailable");
    r.ids = ids.empty() ? nullptr : ids.data();
    r.id_count = static_cast<std::uint32_t>(ids.size());
    (void)fn(&r);
}
void set_cdal_crash_context(void (*sink)(const char*) noexcept, const char* ctx) noexcept {
    if (sink) {
        sink(ctx);
        return;
    }
#if defined(_WIN32)
    using SetCtxFn = void (*)(const char*);
    static std::atomic<SetCtxFn> cached{nullptr};
    SetCtxFn fn = cached.load(std::memory_order_acquire);
    if (!fn) {
        if (const HMODULE m = ::GetModuleHandleW(L"cdal.dll")) {
            fn = reinterpret_cast<SetCtxFn>(reinterpret_cast<void (*)()>(::GetProcAddress(m, "cdal_set_crash_context")));
            if (fn) cached.store(fn, std::memory_order_release);
        }
    }
    if (fn) fn(ctx);
#else
    cdal_set_crash_context(ctx);
#endif
}
struct CrashContextScope {
    static thread_local CrashContextScope* current;
    void (*sink_)(const char*) noexcept;
    CrashContextScope* previous_;
    char text_[192]{};
    CrashContextScope(void (*sink)(const char*) noexcept, const char* prefix, const char* name,
                      const char* detail = nullptr) noexcept
        : sink_(sink), previous_(current) {
        if (detail && *detail)
            std::snprintf(text_, sizeof text_, "%s%s (%s)", prefix ? prefix : "", name ? name : "", detail);
        else
            std::snprintf(text_, sizeof text_, "%s%s", prefix ? prefix : "", name ? name : "");
        current = this;
        set_cdal_crash_context(sink_, text_);
    }
    ~CrashContextScope() {
        current = previous_;
        set_cdal_crash_context(sink_, previous_ ? previous_->text_ : nullptr);
    }
    CrashContextScope(const CrashContextScope&) = delete;
    CrashContextScope& operator=(const CrashContextScope&) = delete;
};
thread_local CrashContextScope* CrashContextScope::current = nullptr;
constexpr const char* client_feature = "BSX events"; // a standalone mod's row in CDAL's feature table
constexpr std::size_t max_clients = 256;
bool known_event(std::uint32_t event) {
    return event >= BSX_EVENT_PLUGINS_LOADED && event <= BSX_EVENT_REVIVE;
}

// Stack-linked thread-local frames need no heap allocation, including recursive sends.
struct CallbackScope {
    static thread_local CallbackScope* current;
    bsx_plugin& plugin;
    CallbackScope* previous;
    explicit CallbackScope(bsx_plugin& p) : plugin(p), previous(current) {
        plugin.active_callbacks.fetch_add(1); // pairs with unsubscribe's cancellation and drain
        current = this;
    }
    ~CallbackScope() { current = previous; plugin.active_callbacks.fetch_sub(1); }
    static unsigned depth(bsx_plugin* plugin) {
        unsigned count = 0;
        for (auto* frame = current; frame; frame = frame->previous) if (&frame->plugin == plugin) ++count;
        return count;
    }
    // Called after cancellation, outside the loader lock. Later readers cannot
    // start a removed callback. An external caller must wait for every frame,
    // even one currently unsubscribing and about to resume its callback.
    static void drain(bsx_plugin* plugin) {
        const auto local = depth(plugin);
        if (!local) {
            while (plugin->active_callbacks.load()) std::this_thread::yield();
            return;
        }
        // Only callback-initiated removals can wait on each other. Count all
        // nested frames on this thread while avoiding a circular wait.
        plugin->unsubscribing.fetch_add(local);
        while (plugin->active_callbacks.load() > plugin->unsubscribing.load())
            std::this_thread::yield();
        plugin->unsubscribing.fetch_sub(local);
    }
};
thread_local CallbackScope* CallbackScope::current = nullptr;

struct ReaderScope {
    std::atomic<unsigned>& readers;
    explicit ReaderScope(std::atomic<unsigned>& value) : readers(value) { readers.fetch_add(1); }
    ~ReaderScope() { readers.fetch_sub(1); }
};
static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<void*>::is_always_lock_free);

// UTF-8 in C++17 and C++20, where u8string() returns std::u8string.
std::string utf8(const std::filesystem::path& p) {
#if defined(__cpp_char8_t)
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
#else
    return p.u8string();
#endif
}

#if defined(_WIN32)
constexpr const char* kPluginExtension = ".dll";

void* open_module(const std::filesystem::path& path, std::string& err) {
    // A plugin's own DLLs load from next to it, the game's folder or System32, never from the
    // current folder or PATH.
    std::error_code ec;
    const auto full = std::filesystem::absolute(path, ec);
    if (ec) {
        err = "can't resolve the path: " + ec.message();
        return nullptr;
    }
    HMODULE m = bsx::load_library_quiet(full.c_str(),
                                        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                                            LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) err = "LoadLibrary failed with error " + std::to_string(::GetLastError());
    return m;
}
void* module_symbol(void* module, const char* name) {
    return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(module), name));
}
void* module_from_address(const void* address) {
    HMODULE m = nullptr;
    return ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(address), &m) ? m : nullptr;
}
// The module's file name, after making sure it stays loaded; "" if address is in no module.
std::string pin_module(const void* address) {
    HMODULE m = nullptr;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                              static_cast<LPCWSTR>(address), &m) || !m) return {};
    std::wstring path(32768, L'\0'); // on the heap: a mod may call from a small stack
    path.resize(::GetModuleFileNameW(m, path.data(), static_cast<DWORD>(path.size())));
    const auto name = utf8(std::filesystem::path(path).filename());
    return name.empty() ? "?" : name;
}
#else
constexpr const char* kPluginExtension = ".so";

void* open_module(const std::filesystem::path& path, std::string& err) {
    void* m = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!m) err = ::dlerror();
    return m;
}
void* module_symbol(void* module, const char* name) { return ::dlsym(module, name); }
void* module_from_address(const void* address) {
    Dl_info info{};
    if (!::dladdr(address, &info) || !info.dli_fname) return nullptr;
    void* m = ::dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD);
    if (m) ::dlclose(m); // the plugin's own handle keeps it loaded
    return m;
}
std::string pin_module(const void* address) {
    Dl_info info{};
    if (!::dladdr(address, &info) || !info.dli_fname) return {};
    (void)::dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE); // never closed: that is the pin
    const auto name = utf8(std::filesystem::path(info.dli_fname).filename());
    return name.empty() ? "?" : name;
}
#endif

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> strings(const char* const* list) {
    std::vector<std::string> out;
    for (; list && *list; ++list)
        if (**list) out.emplace_back(*list);
    return out;
}

// Raises seen to n; false when it already held n or later (that save load was delivered).
bool claim(std::atomic<std::uint64_t>& seen, std::uint64_t n) {
    auto previous = seen.load();
    do {
        if (previous >= n) return false;
    } while (!seen.compare_exchange_weak(previous, n));
    return true;
}

const char* crash_prefix(const bsx_plugin& p) { return p.client ? "BSX client: " : "BSX plugin: "; }

bool accepting_work(const bsx_plugin& p) { // caller holds Loader::mutex_
    return !p.callbacks_off && (!p.decided || p.state == BSX_PLUGIN_LOADED);
}

bool remove_marker_file(const std::filesystem::path& path, std::error_code& last_ec) {
    last_ec.clear();
    for (int attempt = 0; attempt < 5; ++attempt) {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        if (!ec) return true;
        std::error_code exists_ec;
        if (!std::filesystem::exists(path, exists_ec) && !exists_ec) return true;
        last_ec = ec;
        if (attempt < 4) std::this_thread::sleep_for(std::chrono::milliseconds(5 << attempt));
    }
    return false;
}

// Covers DLL initialization, query/metadata, and load. A process death leaves the last
// filename/phase on disk, then the DLL's name alone on a second line; successful completion (including a handled failure) clears it.
struct LoadMarker {
    std::filesystem::path path;
    Loader* loader = nullptr;
    bool created = false;
    bool written = false;
    LoadMarker(const std::filesystem::path& file, const std::string& plugin, Loader* log_target = nullptr)
        : path(file), loader(log_target) {
#if defined(_WIN32)
        std::FILE* f = ::_wfopen(path.c_str(), L"wb");
#else
        std::FILE* f = std::fopen(path.c_str(), "wb");
#endif
        if (!f) return;
        created = true;
        const bool complete = std::fwrite(plugin.data(), 1, plugin.size(), f) == plugin.size() && std::fflush(f) == 0;
#if defined(_WIN32)
        written = complete && ::_commit(::_fileno(f)) == 0;
#else
        written = complete && ::fsync(::fileno(f)) == 0;
#endif
        std::fclose(f);
    }
    ~LoadMarker() {
        if (created) {
            std::error_code ec;
            if (!remove_marker_file(path, ec) && loader) {
                loader->log(nullptr, BSX_LOG_WARN,
                            "could not remove BSX/loading-plugin.txt (" + ec.message() +
                                "); the next start may skip this plugin");
            }
        }
    }
};

std::string fault_message(const CallbackFault& fault) {
    char text[128];
    std::snprintf(text, sizeof text, "fault 0x%08X at %p: no more events for this plugin",
                  static_cast<unsigned>(fault.code), fault.address);
    return text;
}

void read_settings(bsx_plugin& p, Loader& loader) {
    auto path = p.path;
    path += ".ini";
    auto doc = settings::read(path);
    for (const auto& warning : doc.warnings) loader.log(nullptr, BSX_LOG_WARN, warning);
    p.settings = std::move(doc.values);
}

const std::string* setting(bsx_plugin* plugin, const char* section, const char* key) {
    if (!plugin || !key) return nullptr;
    const auto it = plugin->settings.find({section ? section : "", key});
    return it == plugin->settings.end() ? nullptr : &it->second;
}

// True if a plugin built against an older bsx.h filled the field.
#define BSX_HAS(info, field) ((info)->struct_size >= offsetof(bsx_plugin_info, field) + sizeof((info)->field))

// The interface plugins get. Each function goes to the one loader.
void api_log(bsx_plugin* self, bsx_log_level level, const char* message) {
    if (g_loader && message) g_loader->log(self, level, message);
}
bsx_result api_subscribe(bsx_plugin* self, std::uint32_t event, bsx_event_fn fn, void* user) {
    return g_loader ? g_loader->subscribe(self, event, fn, user) : BSX_E_ARGS;
}
std::uint32_t api_plugin_count() { return g_loader ? g_loader->plugin_count() : 0; }
bsx_result api_plugin_at(std::uint32_t index, bsx_plugin_status* out) {
    return g_loader ? g_loader->plugin_at(index, out) : BSX_E_NOT_FOUND;
}
int api_is_loaded(const char* name) { return g_loader && g_loader->is_loaded(name) ? 1 : 0; }
bsx_result api_unsubscribe(bsx_plugin* self, std::uint32_t event, bsx_event_fn fn) {
    return g_loader ? g_loader->unsubscribe(self, event, fn) : BSX_E_ARGS;
}
bsx_result api_defer(bsx_plugin* self, void (*fn)(void*), void* user) {
    return g_loader ? g_loader->defer(self, fn, user) : BSX_E_ARGS;
}
std::int32_t api_config_int(bsx_plugin* self, const char* section, const char* key, std::int32_t fallback) {
    return g_loader ? g_loader->config_int(self, section, key, fallback) : fallback;
}
std::size_t api_config_string(bsx_plugin* self, const char* section, const char* key,
                            const char* fallback, char* out, std::size_t capacity) {
    return g_loader ? g_loader->config_string(self, section, key, fallback, out, capacity) : 0;
}
void api_set_status(bsx_plugin* self, const char* text) {
    if (g_loader) g_loader->set_status(self, text);
}
bsx_result api_register_service(bsx_plugin* self, const char* name, void* ptr) {
    return g_loader ? g_loader->register_service(self, name, ptr) : BSX_E_ARGS;
}
void* api_get_service(const char* name) { return g_loader ? g_loader->get_service(name) : nullptr; }
bsx_result api_status_at(std::uint32_t index, bsx_status_row_v1* out) {
    return g_loader ? g_loader->status_at(index, out) : BSX_E_NOT_FOUND;
}
bsx_status_service_v1 status_service{sizeof(bsx_status_service_v1), 1,
    []() { return g_loader ? g_loader->status_count() : 0; }, api_status_at};
bsx_overlay_host_service_v1 overlay_host_service{
    sizeof(bsx_overlay_host_service_v1), BSX_OVERLAY_HOST_VERSION, nullptr,
    [](void*, const void* address) { return g_loader ? g_loader->plugin_from_address(address) : nullptr; },
    [](void*, bsx_plugin* self, bsx_overlay_plugin_stopped_fn fn, void* user) {
        return g_loader ? g_loader->watch_stopped(self, fn, user) : BSX_E_ARGS;
    }};
bsx_hotkeys_service_v1 hotkeys_service{sizeof(bsx_hotkeys_service_v1), 1,
    [](bsx_plugin* self, uint32_t key, uint32_t modifiers, bsx_event_fn fn, void* user,
       const char* label, uint64_t* token) {
        return g_loader ? g_loader->register_hotkey(self, key, modifiers, fn, user, label, token) : BSX_E_ARGS;
    }, [](bsx_plugin* self, uint64_t token) {
        return g_loader ? g_loader->remove_hotkey(self, token) : BSX_E_ARGS;
    }};
SettingsStore* store() { return g_loader ? &g_loader->plugin_settings() : nullptr; }
bsx_settings_service_v1 settings_service{sizeof(bsx_settings_service_v1), BSX_SETTINGS_VERSION,
    [](bsx_plugin* self, bsx_setting_changed_fn fn, void* user) {
        return store() ? store()->on_change(self, fn, user) : BSX_E_ARGS;
    },
    [](bsx_plugin* self, const char* section, const char* key, double* out) {
        return store() ? store()->get_number(self, section, key, out) : BSX_E_ARGS;
    },
    [](bsx_plugin* self, const char* section, const char* key, uint32_t* virtual_key, uint32_t* modifiers) {
        return store() ? store()->get_hotkey(self, section, key, virtual_key, modifiers) : BSX_E_ARGS;
    },
    [](bsx_plugin* self, const char* section, const char* key, float* out_rgba) {
        return store() ? store()->get_color(self, section, key, out_rgba) : BSX_E_ARGS;
    },
    [](bsx_plugin* self, const char* section, const char* key, const char* value) {
        return store() ? store()->set(self, section, key, value) : BSX_E_ARGS;
    },
    []() -> uint64_t { return store() ? store()->revision() : 0; },
    []() -> uint32_t { return store() ? store()->page_count() : 0; },
    [](uint32_t page, bsx_settings_page_v1* out) { return store() ? store()->page_at(page, out) : BSX_E_ARGS; },
    [](uint32_t page, uint32_t item, bsx_settings_item_v1* out) {
        return store() ? store()->item_at(page, item, out) : BSX_E_ARGS;
    },
    [](const char* file, const char* section, const char* key, const char* value) {
        return store() ? store()->change(file, section, key, value) : BSX_E_ARGS;
    },
    [](const char* file) { return store() ? store()->reset(file) : BSX_E_ARGS; }};
bsx_external_menu_host_service_v1 external_menu_host_service{
    sizeof(bsx_external_menu_host_service_v1), BSX_EXTERNAL_MENU_HOST_VERSION,
    [](bsx_plugin* self, const bsx_external_menu_registration* registration) {
        return g_loader ? g_loader->register_external_menu(self, registration) : BSX_E_ARGS;
    },
    [](bsx_plugin* self) {
        return g_loader ? g_loader->unregister_external_menu(self) : BSX_E_ARGS;
    }};

// A callback in the client's own module needs nothing: connect() pinned it.
bool callback_loaded(const bsx_plugin& client, const void* fn) {
    return fn && (module_from_address(fn) == client.module || !pin_module(fn).empty());
}
void copy_error(const std::string& text, char* out, std::size_t capacity) {
    if (!out || !capacity) return;
    const auto n = (std::min)(text.size(), capacity - 1);
    std::memcpy(out, text.data(), n);
    out[n] = '\0';
}
// The events a standalone .asi can use. Each one only observes, and none of them needs the plugin's
// load phase. Adding one here makes it public: keep it to events whose callbacks can fail safely.
bool client_event(std::uint32_t event) {
    switch (event) {
        case BSX_EVENT_FRAME: case BSX_EVENT_SAVE_LOAD: case BSX_EVENT_SAVE_LOADED: case BSX_EVENT_WORLD_READY:
        case BSX_EVENT_TITLE_SCREEN: case BSX_EVENT_LOAD_REQUEST: case BSX_EVENT_KEY: return true;
        default: return false;
    }
}
// A failure must never leave the C ABI as an exception (bad_alloc from a string or a list).
template <class Fn>
bsx_result client_call(char* err_out, std::size_t err_cap, Fn&& fn) {
    if (err_out && err_cap) err_out[0] = '\0';
    if (!g_loader) return BSX_E_UNAVAILABLE;
    try {
        std::string err;
        const auto result = fn(err);
        if (result != BSX_OK) copy_error(err, err_out, err_cap);
        return result;
    } catch (...) {
        copy_error("BSX ran out of memory", err_out, err_cap);
        return BSX_E_UNAVAILABLE;
    }
}
bsx_events_service_v1 events_service{
    sizeof(bsx_events_service_v1), BSX_EVENTS_VERSION, nullptr,
    [](void*, uint32_t event) -> uint8_t { return client_event(event) ? 1u : 0u; },
    [](void*, const bsx_events_client_v1* info, bsx_plugin** out, char* err_out, size_t err_cap) {
        if (out) *out = nullptr;
        return client_call(err_out, err_cap, [&](std::string& err) { return g_loader->client_connect(info, out, err); });
    },
    [](void*, bsx_plugin* client) {
        return client_call(nullptr, 0, [&](std::string&) { return g_loader->client_disconnect(client); });
    },
    [](void*, bsx_plugin* client, uint32_t event, bsx_event_fn fn, void* user, char* err_out, size_t err_cap) {
        return client_call(err_out, err_cap, [&](std::string& err) {
            return g_loader->client_subscribe(client, event, fn, user, err);
        });
    },
    [](void*, bsx_plugin* client, uint32_t event, bsx_event_fn fn) {
        return client_call(nullptr, 0, [&](std::string&) { return g_loader->client_unsubscribe(client, event, fn); });
    },
    [](void*, bsx_plugin* client, void (*fn)(void*), void* user, char* err_out, size_t err_cap) {
        return client_call(err_out, err_cap, [&](std::string& err) { return g_loader->client_defer(client, fn, user, err); });
    },
    [](void*, bsx_plugin* client, char* err_out, size_t err_cap) -> uint8_t {
        return client_call(err_out, err_cap, [&](std::string& err) {
            return g_loader->client_connected(client, err) ? BSX_OK : BSX_E_NOT_FOUND;
        }) == BSX_OK ? 1u : 0u;
    }};

thread_local ExternalMenuState* t_in_external_menu_callback = nullptr;

}  // namespace

struct ExternalMenuState {
    Loader* loader = nullptr;
    void (*crash_context_sink)(const char*) noexcept = nullptr;
    bsx_overlay_state_service_v1 published{};  // initialized once in Loader::Loader, never mutated
    std::mutex mutex;
    std::condition_variable idle;
    bsx_plugin* plugin = nullptr;              // non-null while registered or draining
    bsx_external_menu_registration source{};
    bool enabled = false;                      // true while accepting new is_open calls
    unsigned active = 0;                       // in-flight is_open calls
    unsigned draining = 0;                     // threads waiting for active == 0
    std::uint64_t drain_generation = 0;        // incremented once slot is cleared after drain
};

namespace {

uint8_t call_external_menu(void* context) {
    auto& menu = *static_cast<ExternalMenuState*>(context);
    if (t_in_external_menu_callback == &menu) return 0;
    bsx_external_menu_registration source{};
    bsx_plugin* plugin = nullptr;
    Loader* loader = nullptr;
    {
        std::lock_guard<std::mutex> lock(menu.mutex);
        if (!menu.enabled || !menu.plugin ||
            !menu.plugin->ready.load(std::memory_order_acquire) ||
            menu.plugin->callbacks_off.load(std::memory_order_acquire)) {
            return 0;
        }
        ++menu.active;
        source = menu.source;
        plugin = menu.plugin;
        loader = menu.loader;
    }

    struct CallbackGuard {
        ExternalMenuState& menu;
        ExternalMenuState* previous;
        bool released = false;
        CallbackGuard(ExternalMenuState& m) noexcept
            : menu(m), previous(t_in_external_menu_callback) {
            t_in_external_menu_callback = &menu;
        }
        void release() noexcept {
            if (released) return;
            released = true;
            t_in_external_menu_callback = previous;
            std::lock_guard<std::mutex> lock(menu.mutex);
            --menu.active;
            if (menu.active == 0) menu.idle.notify_all();
        }
        ~CallbackGuard() { release(); }
    } guard(menu);

    uint8_t open = 0;
    CallbackFault fault{};
    bool threw = false;
    try {
        CrashContextScope crash_ctx(menu.crash_context_sink, "BSX plugin: ",
                                    plugin->name.c_str(), "external_menu");
        fault = call_external_menu_is_open(source.is_open, source.context, &open);
    } catch (...) {
        threw = true;
        open = 0;
    }

    // Release active count and thread-local marker before callback_failed drains.
    guard.release();

    if (fault.code && loader) {
        try {
            loader->external_menu_fault(*plugin, "external menu is_open: " + fault_message(fault));
        } catch (...) {}
        return 0;
    }
    if (threw && loader) {
        try {
            loader->external_menu_fault(*plugin, "external menu is_open threw a C++ exception");
        } catch (...) {}
        return 0;
    }
    return open ? 1u : 0u;
}

}  // namespace

Loader::Loader(Config config) : config_(std::move(config)), plugin_dir_(utf8(config_.plugin_dir)) {
    external_menu_ = std::make_unique<ExternalMenuState>();
    external_menu_->loader = this;
    external_menu_->crash_context_sink = config_.crash_context_sink;
    external_menu_->published = {sizeof(bsx_overlay_state_service_v1), BSX_OVERLAY_STATE_VERSION,
                                 external_menu_.get(), &call_external_menu};
    for (auto& off : events_off_) off.store(false);
    log_ = std::make_unique<BufferedLog>(config_.log_path, [this] { reclaim_snapshots(); });
    settings_ = std::make_unique<SettingsStore>(
        [this](bsx_log_level level, const std::string& text) { log(nullptr, level, text); },
        [this](bsx_plugin* plugin, void (*fn)(void*), void* user) { return defer(plugin, fn, user); });
    if (!config_.settings) config_.settings = std::make_shared<settings::Document>(
        settings::read(config_.log_path.parent_path() / "bsx.ini"));
    for (const auto& warning : config_.settings->warnings) log(nullptr, BSX_LOG_WARN, warning);
    {
        LocaleManager::Options locale_opts;
        locale_opts.ini_path = config_.log_path.parent_path() / "bsx.ini";
        locale_opts.option_file = config_.locale_option_file;
        locale_opts.use_default_option_file = config_.locale_use_default_option_file;
        locale_opts.initial_setting = config_.settings->get_string("BSX", "Language", "auto");
        locale_opts.poll_interval_ms = config_.locale_poll_interval_ms;
        locale_opts.clock_ms = config_.locale_clock_ms;
        locale_opts.log = [this](bsx_log_level level, const std::string& msg) { log(nullptr, level, msg); };
        locale_opts.allow_control = [this](bsx_plugin* plugin) {
            if (!plugin) return false;
            std::lock_guard<std::mutex> lock(mutex_);
            return accepting_work(*plugin);
        };
        locale_ = std::make_unique<LocaleManager>(std::move(locale_opts));
    }
    {
        CameraBackend cam_backend;
        cam_backend.require_world_ready = config_.camera_require_world_ready;
        cam_backend.log = [this](bsx_log_level level, const std::string& msg) { log(nullptr, level, msg); };
        cam_backend.request_lifecycle_event = [this](std::uint32_t ev) {
            if (config_.enable_event) (void)enable_event(nullptr, ev);
        };
        cam_backend.allow_plugin = [](bsx_plugin* plugin) -> bool {
            return plugin && !plugin->callbacks_off.load(std::memory_order_seq_cst);
        };
        cam_backend.plugin_name = [](bsx_plugin* plugin) -> std::string {
            return plugin ? plugin->name : std::string{};
        };
        camera_ = std::make_unique<CameraManager>(std::move(cam_backend));
    }
    {
        ControlBackend backend;
        backend.enable_event = [this](std::uint32_t event) {
            return enable_event(nullptr, event) == BSX_OK ? std::string{} : event_error(event);
        };
        backend.log = [this](bsx_log_level level, const std::string& text) { log(nullptr, level, text); };
        backend.known_plugin = [this](bsx_plugin* plugin) { return known_handle(plugin); };
        backend.allow_plugin = [](bsx_plugin* plugin) { return !plugin->callbacks_off.load(); };
        backend.plugin_name = [](bsx_plugin* plugin) { return plugin->name; }; // fixed before a mod has the handle
        control_ = std::make_unique<ControlManager>(std::move(backend));
    }
    world_ = std::make_unique<WorldManager>();  // refuses reads until set_world_backend
    g_loader = this;
#if defined(_WIN32)
    if (config_.observe_window) window_input_ = std::make_unique<WindowInput>(*this, keys_);
#endif
}

Loader::~Loader() {
    for (const auto& p : plugins_) resources::revoke(p.get());
    // The host stops event producers before destroying a loader. The ASI keeps it resident.
    if (external_menu_) {
        bool need_drain = false;
        {
            std::lock_guard<std::mutex> lock(external_menu_->mutex);
            if (external_menu_->plugin) {
                external_menu_->enabled = false;
                ++external_menu_->draining;
                need_drain = true;
            }
        }
        if (need_drain) drain_external_menu();
    }
#if defined(_WIN32)
    cosave_.reset(); // finish worker before unloading callback owners/logging
#endif
    camera_.reset(); // release any active camera lease before logging stops
    locale_.reset(); // stop locale logging before BufferedLog is destroyed
    settings_.reset(); // writes unsaved plugin settings
    log_.reset(); // flush/join before maintenance's snapshot storage is destroyed
    auto discard = [](Deferred* node) {
        while (node) { auto* next = node->next; delete node; node = next; }
    };
    discard(deferred_.exchange(nullptr));
    discard(waiting_deferred_);
    if (g_loader == this) g_loader = nullptr;
}

void Loader::run() {
    prepare();
    load_early();
    load_rest();
}

void Loader::prepare() {
    if (prepared_) return;
    prepared_ = true;
    log(nullptr, BSX_LOG_INFO, "BSX " BSX_VERSION_STRING ", API " + std::to_string(BSX_API_VERSION) +
                                   ", CDAL " + cdal_library_version());
    if (config_.cdal_ready && cdal_build_matched()) {
        log(nullptr, BSX_LOG_INFO, std::string("CDAL database: ") + cdal_build_name());
    } else if (config_.cdal_ready) {
        // The report holds the fingerprint CDAL read from the running exe, to compare with the database's.
        const auto report = config_.log_path.parent_path() / "cdal-report.json";
        const bool wrote = cdal_write_report(utf8(report).c_str()) == CDAL_OK;
        log(nullptr, BSX_LOG_WARN, std::string("CDAL database: ") + cdal_build_name() +
                                       " (not this game build: addresses come from scans" +
                                       (wrote ? "; the exe's fingerprint is in cdal-report.json)" : ")"));
    }
    else
        log(nullptr, BSX_LOG_WARN, "CDAL is not ready (" + config_.cdal_error +
                                       "): plugins that list CDAL ids stay disabled");

    const auto marker = marker_path();
    read_skipped();
    std::error_code marker_error;
    const bool interrupted = std::filesystem::exists(marker, marker_error);
    if (interrupted || marker_error) {
        char name[1024]{};
        std::ifstream previous(marker);
        previous.getline(name, sizeof name);
        std::string file;
        std::getline(previous, file);
        previous.close();
        std::error_code removed;
        // Remember the plugin first, then clear the marker: a failure between the two repeats this.
        if (marker_error || !hold_interrupted(file) || !remove_marker_file(marker, removed)) {
            log(nullptr, BSX_LOG_ERROR, std::string("SafeMode: interrupted plugin load: ") +
                (name[0] ? name : "unreadable loading-plugin.txt") +
                "; no plugins loaded. Remove/update that plugin, then delete BSX/loading-plugin.txt to retry.");
            discover();
            for (auto& p : plugins_) decide(*p, BSX_PLUGIN_DISABLED, "SafeMode: interrupted plugin load");
            return;
        }
        log(nullptr, BSX_LOG_ERROR, "interrupted plugin load: " + std::string(name) +
            "; the last start ended there, so this start skips that plugin and loads the others");
    }
    if (config_.settings->get("BSX", "SafeMode", 0) == 1) {
        log(nullptr, BSX_LOG_WARN, "SafeMode=1: no plugins loaded. Set [BSX] SafeMode=0 to retry.");
        discover();
        for (auto& p : plugins_) decide(*p, BSX_PLUGIN_DISABLED, "SafeMode=1");
        return;
    }
    discover();
    apply_skipped();
    for (auto& p : plugins_) if (!p->decided) query(*p);
    ordered_ = order();
    ordered_ready_ = true;
    std::lock_guard<std::mutex> lock(mutex_);
    loading_ = true;  // from here plugin_at lists plugins as they are decided
}

void Loader::load_early(bool from_initialize_asi) {
    prepare();
    inventory_ready_.store(true); // BSX.Events/1 clients are compared with the plugins from here on
    if (early_done_) return;
    early_done_ = true;
    // Only a plugin built for API 2 or later can get a replayed save load.
    if (std::any_of(ordered_.begin(), ordered_.end(), [](const bsx_plugin* p) { return p->api_version >= 2; }))
        for (const auto event : config_.early_events) {
            log(nullptr, BSX_LOG_INFO, event_label(event) +
                                           " goes on before plugins load, so later plugins can still get it");
            enable_event(nullptr, event);
        }
    resources::set_order(config_.settings->get_string("BSX", "ResourceOrder"));
    for (bsx_plugin* p : ordered_)
        if (p->early) load(*p, from_initialize_asi && config_.cdal_ready);
    for (const auto& line : resources::describe())
        log(nullptr, line.find(": conflict: ") == line.npos ? BSX_LOG_INFO : BSX_LOG_WARN, line);
}

void Loader::load_rest() {
    load_early();
    if (rest_done_) return;
    rest_done_ = true;
    for (bsx_plugin* p : ordered_)
        if (!p->decided) load(*p);
    {
        // The rest were disabled before ordering: show them after the ones BSX tried to load.
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& p : plugins_)
            if (std::find(published_.begin(), published_.end(), p.get()) == published_.end())
                published_.push_back(p.get());
    }

    finish_skipped();
    check_conflicts();

    std::size_t loaded = 0;
    for (auto& p : plugins_)
        if (p->state == BSX_PLUGIN_LOADED) ++loaded;
    log(nullptr, BSX_LOG_INFO, std::to_string(loaded) + " of " + std::to_string(plugins_.size()) + " plugins loaded");
    send(BSX_EVENT_PLUGINS_LOADED, nullptr);
    summary_ready_.store(true);
    startup_summary();
}

std::filesystem::path Loader::marker_path() const { return config_.log_path.parent_path() / "loading-plugin.txt"; }

namespace {
// Size and write time tell an updated DLL from the one whose load was interrupted.
std::string dll_fingerprint(const std::filesystem::path& path) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return {};
    const auto time = std::filesystem::last_write_time(path, ec);
    if (ec) return {};
    return std::to_string(size) + "-" + std::to_string(time.time_since_epoch().count());
}
// The marker's second line. A plain DLL name; anything else is not trusted.
bool plugin_file_name(const std::string& file) {
    const std::string extension = kPluginExtension;
    return file.size() > extension.size() && file.find_first_of("/\\\t\r\n") == std::string::npos &&
           lower(file).compare(file.size() - extension.size(), extension.size(), extension) == 0;
}
}  // namespace

// Lines: interruptions, 1 when the next start may try again, fingerprint, file. Tab separated.
void Loader::read_skipped() {
    std::ifstream in(config_.log_path.parent_path() / "skipped-plugins.txt");
    std::string line;
    while (skipped_.size() < 256 && std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1),
                   c = b == std::string::npos ? b : line.find('\t', b + 1);
        if (c == std::string::npos || c + 1 >= line.size()) continue;
        Skipped s;
        s.interruptions = line.compare(0, a, "1") == 0 ? 1u : 2u;
        s.retry = line.compare(a + 1, b - a - 1, "1") == 0;
        s.fingerprint = line.substr(b + 1, c - b - 1);
        s.file = line.substr(c + 1);
        skipped_.push_back(std::move(s));
    }
}
bool Loader::write_skipped() {
    const auto path = config_.log_path.parent_path() / "skipped-plugins.txt";
    if (skipped_.empty()) {
        std::error_code ec;
        std::filesystem::remove(path, ec);
        return !ec;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << "# BSX skips these plugins because the game stopped while one was loading.\n"
           "# Update the plugin, or delete this file, to load it again.\n";
    for (const auto& s : skipped_)
        out << s.interruptions << '\t' << (s.retry ? 1 : 0) << '\t' << s.fingerprint << '\t' << s.file << '\n';
    out.flush();
    return out.good();
}
bool Loader::hold_interrupted(const std::string& file) {
    if (!plugin_file_name(file)) return false;
    const auto fingerprint = dll_fingerprint(config_.plugin_dir / std::filesystem::u8path(file));
    auto it = std::find_if(skipped_.begin(), skipped_.end(), [&](const Skipped& s) { return lower(s.file) == lower(file); });
    if (it == skipped_.end()) it = skipped_.insert(skipped_.end(), Skipped{file, fingerprint, 0, false});
    if (it->fingerprint != fingerprint) *it = {file, fingerprint, 0, false};
    it->interruptions = (std::min)(it->interruptions + 1, 2u);
    it->retry = false;
    return write_skipped();
}
void Loader::apply_skipped() {
    for (auto& p : plugins_) {
        const auto it = std::find_if(skipped_.begin(), skipped_.end(),
                                     [&](const Skipped& s) { return lower(s.file) == lower(p->file); });
        if (it == skipped_.end()) continue;
        if (it->fingerprint != dll_fingerprint(p->path)) {
            log(nullptr, BSX_LOG_INFO, p->file + " changed since its load was interrupted: trying it again");
            it->file.clear();
            skipped_changed_ = true;
        } else if (it->retry) {
            log(nullptr, BSX_LOG_INFO, p->file + " was skipped once after an interrupted load: trying it again");
        } else {
            decide(*p, BSX_PLUGIN_DISABLED, it->interruptions < 2
                ? "skipped once: the last start ended while it was loading; the next start tries it again"
                : "skipped: the game stopped twice while it was loading; update it, or delete BSX/skipped-plugins.txt to try again");
        }
    }
    skipped_.erase(std::remove_if(skipped_.begin(), skipped_.end(), [](const Skipped& s) { return s.file.empty(); }),
                   skipped_.end());
}
// Every plugin has loaded or been refused, so this start was clean. A plugin that was tried again
// and got through is cleared; one that was skipped for the first time gets its second chance.
void Loader::finish_skipped() {
    if (!ordered_ready_) return;
    const auto before = skipped_.size();
    bool changed = false;
    skipped_.erase(std::remove_if(skipped_.begin(), skipped_.end(), [&](const Skipped& s) {
        return s.retry || std::none_of(plugins_.begin(), plugins_.end(),
                                       [&](const auto& p) { return lower(p->file) == lower(s.file); });
    }), skipped_.end());
    for (auto& s : skipped_) if (s.interruptions < 2) { s.retry = true; changed = true; }
    if ((changed || before != skipped_.size() || skipped_changed_) && !write_skipped())
        log(nullptr, BSX_LOG_WARN, "can't update BSX/skipped-plugins.txt");
}

void Loader::discover() {
    std::error_code ec;
    std::vector<std::filesystem::path> files;
    for (std::filesystem::directory_iterator it(config_.plugin_dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && lower(utf8(it->path().extension())) == kPluginExtension)
            files.push_back(it->path());
    if (ec && ec != std::errc::no_such_file_or_directory)
        log(nullptr, BSX_LOG_WARN, "can't list " + utf8(config_.plugin_dir) + ": " + ec.message());
    // Case-insensitive file order is the fallback load order, the same on every machine.
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
        return lower(utf8(a.filename())) < lower(utf8(b.filename()));
    });
    for (auto& f : files) {
        auto p = std::make_unique<bsx_plugin>();
        p->path = f;
        p->file = utf8(f.filename());
        p->name = p->file;
        read_settings(*p, *this);
        plugins_.push_back(std::move(p));
    }
}

void Loader::query(bsx_plugin& p) {
    LoadMarker marker(marker_path(), p.file + " (DLL/query)\n" + p.file, this);
    if (!marker.written) return decide(p, BSX_PLUGIN_DISABLED, "cannot write plugin-load recovery marker");
    CrashContextScope crash_ctx(config_.crash_context_sink, "BSX plugin query: ", p.file.c_str());
    std::string err;
    p.module = open_module(p.path, err);
    if (!p.module) return decide(p, BSX_PLUGIN_DISABLED, "can't load the file: " + err);
    using QueryFn = const bsx_plugin_info* (*)();
    auto q = reinterpret_cast<QueryFn>(module_symbol(p.module, "bsx_plugin_query"));
    p.load = reinterpret_cast<int (*)(const bsx_interface*)>(module_symbol(p.module, "bsx_plugin_load"));
    if (!q || !p.load) return decide(p, BSX_PLUGIN_DISABLED, "not a BSX plugin (needs bsx_plugin_query and bsx_plugin_load)");

    const bsx_plugin_info* info = nullptr;
    try {
        info = q();
    } catch (...) {
        // Its code has run, so it stays in memory.
        return decide(p, BSX_PLUGIN_FAILED, "bsx_plugin_query threw a C++ exception");
    }
    if (!info) return decide(p, BSX_PLUGIN_DISABLED, "the plugin chose not to load");
    if (!BSX_HAS(info, name) || !info->name || !*info->name)
        return decide(p, BSX_PLUGIN_DISABLED, "bsx_plugin_query returned no name");
    p.name = info->name;
    p.api_version = info->api_version;
    // API 1's sizeof can include padding at the new field's offset: size alone is insufficient.
    const bool has_min = p.api_version >= 2 && BSX_HAS(info, min_api_version) && info->min_api_version != 0;
    p.min_api_version = has_min ? info->min_api_version : p.api_version;
    if (BSX_HAS(info, version) && info->version) p.version = info->version;
    if (BSX_HAS(info, author) && info->author) p.author = info->author;
    if (BSX_HAS(info, cdal_id_count) && info->cdal_ids)
        p.cdal_ids.assign(info->cdal_ids, info->cdal_ids + info->cdal_id_count);
    if (BSX_HAS(info, requires_plugins)) p.requires_plugins = strings(info->requires_plugins);
    if (BSX_HAS(info, load_after)) p.load_after = strings(info->load_after);
    if (p.api_version >= 4) {
        const auto rules = [&](const char* const* list, std::vector<VersionRule>& out, const char* field) {
            for (const auto& text : strings(list)) {
                if (auto rule = parse_version_rule(text)) out.push_back(std::move(*rule));
                else log(nullptr, BSX_LOG_WARN, p.name + ": ignored \"" + text + "\" in " + field + ": " + kVersionRuleSyntax);
            }
        };
        if (BSX_HAS(info, version_rules)) rules(info->version_rules, p.version_rules, "version_rules");
        if (BSX_HAS(info, conflicts)) rules(info->conflicts, p.conflicts, "conflicts");
        // The version is checked as p loads, so the other plugin has to come first.
        for (const auto& rule : p.version_rules)
            if (std::count(p.requires_plugins.begin(), p.requires_plugins.end(), rule.name) == 0) p.load_after.push_back(rule.name);
    }
    read_description(p);
    if (BSX_HAS(info, flags)) p.early = (info->flags & BSX_PLUGIN_EARLY) != 0;

    if (has_min && p.min_api_version > BSX_API_VERSION)
        return decide(p, BSX_PLUGIN_DISABLED, "needs BSX API " + std::to_string(p.min_api_version) +
                         " (built for API " + std::to_string(p.api_version) + "), this BSX has API " +
                         std::to_string(BSX_API_VERSION) + ": update BSX");
    if (p.api_version == 0 || p.min_api_version > BSX_API_VERSION)
        return decide(p, BSX_PLUGIN_DISABLED, "built for BSX API " + std::to_string(p.api_version) +
                                                  ", this BSX has API " + std::to_string(BSX_API_VERSION) +
                                                  (p.api_version ? ": update BSX" : ""));
    for (auto& other : plugins_) {
        if (other.get() == &p) break;
        if (!other->decided && other->name == p.name)
            return decide(p, BSX_PLUGIN_DISABLED, "another plugin is already named \"" + p.name + "\" (" + other->file + ")");
    }
}

// The settings a plugin describes with BSX_PLUGIN_SETTINGS. A description with a mistake costs the
// plugin its page, not its start: config_int still reads the INI file as before.
void Loader::read_description(bsx_plugin& p) {
    const auto* text = static_cast<const char*>(module_symbol(p.module, "bsx_plugin_settings"));
    if (!text) return;
    std::size_t size = 0;
    while (size <= plugin_settings::kMaxBytes && text[size]) ++size;
    plugin_settings::Page page;
    std::string err;
    std::vector<std::string> notes;
    if (!plugin_settings::parse({text, size}, page, err, &notes)) {
        log(nullptr, BSX_LOG_WARN, p.name + ": no settings page, its settings description has a mistake: " + err);
        return;
    }
    for (const auto& text_note : notes) log(nullptr, BSX_LOG_INFO, p.name + ": settings " + text_note);
    settings_->add(p, std::move(page));
}

// Requirements and load_after first, file order otherwise. Plugins in a cycle are disabled.
std::vector<bsx_plugin*> Loader::order() {
    std::vector<bsx_plugin*> pending;
    for (auto& p : plugins_)
        if (!p->decided) pending.push_back(p.get());

    auto before = [&](bsx_plugin* p) {
        std::set<bsx_plugin*> deps;
        for (const auto* list : {&p->requires_plugins, &p->load_after})
            for (const auto& n : *list)
                for (bsx_plugin* q : pending)  // the phases load in turn, so only one phase orders
                    if (q != p && q->name == n && q->early == p->early) deps.insert(q);
        return deps;
    };

    std::vector<bsx_plugin*> out;
    while (!pending.empty()) {
        auto next = std::find_if(pending.begin(), pending.end(), [&](bsx_plugin* p) { return before(p).empty(); });
        if (next == pending.end()) break;
        out.push_back(*next);
        pending.erase(next);
    }
    for (bsx_plugin* p : pending) {
        std::string names;
        for (bsx_plugin* q : before(p)) names += (names.empty() ? "" : ", ") + q->name;
        decide(*p, BSX_PLUGIN_DISABLED, "load order cycle: it must load after " + names);
    }
    return out;
}

// Logged, and shown with the plugin's status, because the plugin itself still runs.
void Loader::note(bsx_plugin& p, const std::string& message) {
    log(nullptr, BSX_LOG_WARN, p.name + " " + message);
    std::lock_guard<std::mutex> lock(mutex_);
    p.notes += (p.notes.empty() ? "" : "; ") + message;
}

// Returns why a required plugin's version stops p from loading, or "".
std::string Loader::check_versions(bsx_plugin& p) {
    for (const auto& rule : p.version_rules) {
        const bsx_plugin* q = find(rule.name);
        if (!q || q->state != BSX_PLUGIN_LOADED) continue;
        const auto match = match_version(rule, q->version);
        if (match == VersionMatch::Yes) continue;
        const bool required = std::find(p.requires_plugins.begin(), p.requires_plugins.end(), rule.name) != p.requires_plugins.end();
        const auto detail = describe(rule) + ", but " + installed_version(q->version);
        if (required && match == VersionMatch::No) return "needs plugin " + detail;
        note(p, (required ? "needs plugin " : "is made for plugin ") + detail);
    }
    return {};
}

// After every plugin has loaded, so the order they load in doesn't matter.
void Loader::check_conflicts() {
    for (bsx_plugin* p : ordered_) {
        if (p->state != BSX_PLUGIN_LOADED) continue;
        for (const auto& rule : p->conflicts) {
            bsx_plugin* q = find(rule.name);
            if (!q || q == p || q->state != BSX_PLUGIN_LOADED || match_version(rule, q->version) == VersionMatch::No) continue;
            note(*p, "has a known conflict with plugin " + describe(rule) + ", and " + installed_version(q->version) +
                         ": both are running, so either may misbehave");
        }
    }
}

void Loader::load(bsx_plugin& p, bool before_archives) {
    for (const auto& n : p.requires_plugins) {
        bsx_plugin* q = find(n);
        if (!q) return decide(p, BSX_PLUGIN_DISABLED, "needs plugin " + n + ", which is not installed");
        if (p.early && !q->early)
            return decide(p, BSX_PLUGIN_DISABLED, "needs plugin " + n + ", which is not an early plugin");
        if (q->state != BSX_PLUGIN_LOADED) return decide(p, BSX_PLUGIN_DISABLED, "needs plugin " + n + ", which is not loaded");
    }
    if (auto wrong = check_versions(p); !wrong.empty()) return decide(p, BSX_PLUGIN_DISABLED, std::move(wrong));
    if (!p.cdal_ids.empty() && !config_.assume_ids) {
        if (!config_.cdal_ready) return decide(p, BSX_PLUGIN_DISABLED, "needs CDAL, which is not ready: " + config_.cdal_error);
        char msg[1024] = {};
        if (cdal_require(p.cdal_ids.data(), static_cast<std::uint32_t>(p.cdal_ids.size()), msg, sizeof msg) != CDAL_OK)
            return decide(p, BSX_PLUGIN_DISABLED, std::string("needs ") + msg);
    }

    bsx_interface& i = p.iface;
    i.struct_size = sizeof(bsx_interface);
    i.api_version = BSX_API_VERSION;
    i.bsx_version = BSX_VERSION_STRING;
    i.self = &p;
    i.plugin_dir_utf8 = plugin_dir_.c_str();
    i.log = api_log;
    i.subscribe = api_subscribe;
    i.plugin_count = api_plugin_count;
    i.plugin_at = api_plugin_at;
    i.is_loaded = api_is_loaded;
    i.unsubscribe = api_unsubscribe;
    i.defer = api_defer;
    i.config_int = api_config_int;
    i.config_string = api_config_string;
    i.set_status = api_set_status;
    i.register_service = api_register_service;
    i.get_service = api_get_service;
    log(nullptr, BSX_LOG_INFO, std::string(p.early ? "loading early " : "loading ") + p.name +
                                   (p.version.empty() ? "" : " " + p.version) + " (" + p.file + ")");
    LoadMarker marker(marker_path(), p.name + " (" + p.file + ", load)\n" + p.file, this);
    if (!marker.written) return decide(p, BSX_PLUGIN_DISABLED, "cannot write plugin-load recovery marker");
    int loaded = 0;
    std::string failure = "bsx_plugin_load returned 0";
    try {
        CrashContextScope crash_ctx(config_.crash_context_sink, "BSX plugin load: ", p.name.c_str());
        resources::LoadScope files(before_archives && p.api_version >= 3 ? &p : nullptr, p.name.c_str());
        loaded = p.load(&i);
    } catch (...) {
        failure = "bsx_plugin_load threw a C++ exception";
    }
    for (const auto& line : resources::take_notes()) log(nullptr, BSX_LOG_WARN, "game files: " + line);
    if (loaded) return decide(p, BSX_PLUGIN_LOADED, "");
    // It may have hooked something already, so it stays in memory, but it gets no events (decide
    // drops its subscriptions).
    decide(p, BSX_PLUGIN_FAILED, std::move(failure));
}

void Loader::decide(bsx_plugin& p, bsx_plugin_state state, std::string reason) {
    std::size_t dropped = 0;
    bool need_drain_external_menu = false;
    std::vector<std::shared_ptr<Subscription>> replay_saves;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        p.state = state;
        p.reason = std::move(reason);
        p.decided = true;
        if (state != BSX_PLUGIN_LOADED) dropped = stop_callbacks_locked(p, &need_drain_external_menu);
        else {
            p.ready.store(true);
            settings_->show(p);
            if (p.api_version >= 2) {
                for (const auto& s : subscriptions_) {
                    if (s->plugin == &p && s->event == BSX_EVENT_SAVE_LOAD && s->active.load())
                        replay_saves.push_back(s);
                }
            }
        }
        if (loading_) published_.push_back(&p);
        // Its DllMain and query have run and may have started a thread or placed a hook, so the
        // DLL stays in memory for the session. A disabled plugin just never gets loaded.
        if (state == BSX_PLUGIN_DISABLED) p.load = nullptr;
    }
    if (state != BSX_PLUGIN_LOADED) resources::revoke(&p);
    if (need_drain_external_menu) drain_external_menu();
    if (state != BSX_PLUGIN_LOADED) plugin_stopped(p, "plugin stopped");
    for (const auto& s : replay_saves) queue_save_replay(&p, s);
    log_dropped(p, dropped);
    if (state == BSX_PLUGIN_LOADED)
        log(nullptr, BSX_LOG_INFO, "loaded " + p.name);
    else
        log(nullptr, state == BSX_PLUGIN_FAILED ? BSX_LOG_ERROR : BSX_LOG_WARN,
            (state == BSX_PLUGIN_FAILED ? "failed " : "disabled ") + p.name +
                (p.name == p.file ? "" : " (" + p.file + ")") + ": " + p.reason);
    report_cdal_feature(p.name.c_str(), "plugin", state == BSX_PLUGIN_LOADED, p.reason.c_str(), p.cdal_ids);
}

bsx_plugin* Loader::find(const std::string& name) {
    for (auto& p : plugins_)
        // The first one BSX could load; later ones are duplicates. One requiring a newer API doesn't
        // count, so a working plugin of the same name after it is found.
        if (p->min_api_version != 0 && p->min_api_version <= BSX_API_VERSION && p->name == name) return p.get();
    return nullptr;
}

void Loader::log(const bsx_plugin* plugin, bsx_log_level level, const std::string& message) {
    // Lua scripts can emit only INFO under their own quota. Host diagnostics
    // bypass the aggregate plugin rate limit without blocking the caller on disk I/O.
    const auto urgency = (plugin && plugin->name == "BSX.Lua" && level >= BSX_LOG_WARN)
        ? LogUrgency::Diagnostic
        : LogUrgency::Normal;
    if (log_) log_->write(plugin ? plugin->name : std::string(), level, message, urgency);
}
void Loader::flush_log() { if (log_) log_->flush(); }
void Loader::try_flush_log() noexcept { if (log_) log_->try_flush(); }

void Loader::publish_locked() {
    auto next = std::make_unique<Snapshot>();
    for (const auto& sub : subscriptions_) next->events[sub->event].push_back(sub);
    // Sequential consistency couples publication with reader admission: a reader that
    // can see the old pointer is counted before reclamation can observe zero readers.
    if (owned_snapshot_) retired_snapshots_.push_back(std::move(owned_snapshot_));
    snapshot_.store(next.get());
    owned_snapshot_ = std::move(next);
    if (readers_.load() == 0) retired_snapshots_.clear();
}
void Loader::reclaim_snapshots() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (readers_.load() == 0) retired_snapshots_.clear();
}

bsx_result Loader::enable_event(bsx_plugin* plugin, std::uint32_t event) {
    if (!event_enabled(event)) return BSX_E_UNAVAILABLE;
    if (event == BSX_EVENT_KEY) {
        if (!config_.keys) {
            log(plugin, BSX_LOG_WARN, event_label(BSX_EVENT_KEY) + " is unavailable: [BSX] Keys=0");
            return BSX_E_UNAVAILABLE;
        }
        const auto frame = enable_event(plugin, BSX_EVENT_FRAME);
        if (frame != BSX_OK) return frame;
    }
    if (event != BSX_EVENT_PLUGINS_LOADED) {
        std::lock_guard<std::mutex> lock(events_mutex_);
        auto it = events_.find(event);
        if (it == events_.end()) {
            std::string err = config_.enable_event ? config_.enable_event(event) : "this BSX sends no game events";
            it = events_.emplace(event, err).first;
            if (err.empty())
                log(plugin, BSX_LOG_INFO, event_label(event) + " is on");
            else
                log(plugin, BSX_LOG_WARN, event_label(event) + " is unavailable: " + err);
        }
        if (!it->second.empty() || !event_enabled(event)) return BSX_E_UNAVAILABLE;
    }
    if (event == BSX_EVENT_KEY) keys_requested_ = true;
    return BSX_OK;
}

bsx_result Loader::subscribe(bsx_plugin* plugin, std::uint32_t event, bsx_event_fn fn, void* user) {
    if (!plugin || !fn) return BSX_E_ARGS;
    if (!known_event(event)) return BSX_E_UNKNOWN_EVENT;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!accepting_work(*plugin)) return BSX_E_ARGS;
    }
    const auto result = enable_event(plugin, event);
    if (result != BSX_OK) return result;
    std::shared_ptr<Subscription> subscription;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // A plugin that failed keeps its interface pointer, but gets no events.
        if (!accepting_work(*plugin)) return BSX_E_ARGS;
        if (!event_enabled(event)) return BSX_E_UNAVAILABLE;
        subscription = std::make_shared<Subscription>(plugin, event, fn, user);
        subscriptions_.push_back(subscription);
        publish_locked();
    }
    if (event == BSX_EVENT_SAVE_LOAD && plugin->api_version >= 2) queue_save_replay(plugin, subscription);
    return BSX_OK;
}

// A save load that happened before this subscription reaches it once, at a later FRAME and
// after the plugin has finished loading, unless the plugin got a newer load in the meantime.
void Loader::queue_save_replay(bsx_plugin* plugin, const std::shared_ptr<Subscription>& subscription) {
    {
        std::lock_guard<std::mutex> lock(save_mutex_);
        if (!save_count_) return;
    }
    if (enable_event(plugin, BSX_EVENT_FRAME) != BSX_OK) {
        log(plugin, BSX_LOG_WARN, "the last save load is not replayed: no FRAME event");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!accepting_work(*plugin) || !subscription->active.load()) return;
    auto* call = new Deferred{plugin, nullptr, nullptr, nullptr, {}};
    call->replay = subscription;
    push_deferred_locked(call);
}

void Loader::replay_save(Subscription& s) {
    if (!s.active.load() || !event_enabled(BSX_EVENT_SAVE_LOAD)) return;
    bsx_save_load_event e;
    std::uint64_t n;
    {
        std::lock_guard<std::mutex> lock(save_mutex_);
        e = last_save_;
        n = save_count_;
    }
    if (!n || !claim(s.save_seen, n)) return;
    e.struct_size = sizeof e;
    e.flags = BSX_EVENT_FLAG_REPLAYED;
    call_subscription(s, BSX_EVENT_SAVE_LOAD, &e, "a replayed callback for event ");
}

bsx_result Loader::unsubscribe(bsx_plugin* plugin, std::uint32_t event, bsx_event_fn fn) {
    if (!plugin || !fn) return BSX_E_ARGS;
    if (!known_event(event)) return BSX_E_UNKNOWN_EVENT;
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        subscriptions_.erase(std::remove_if(subscriptions_.begin(), subscriptions_.end(), [&](const auto& s) {
            if (s->hotkey || s->plugin != plugin || s->event != event || s->fn != fn) return false;
            s->active = false; // also invalidates every snapshot already taken by send()
            removed = true;
            return true;
        }), subscriptions_.end());
        if (removed) publish_locked();
    }
    CallbackScope::drain(plugin);
    return removed ? BSX_OK : BSX_E_NOT_FOUND;
}

bsx_result Loader::defer(bsx_plugin* plugin, void (*fn)(void*), void* user) {
    if (!plugin || !fn) return BSX_E_ARGS;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!accepting_work(*plugin)) return BSX_E_ARGS;
    }
    const auto result = enable_event(plugin, BSX_EVENT_FRAME);
    if (result != BSX_OK) return result;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!accepting_work(*plugin)) return BSX_E_ARGS;
    push_deferred_locked(new Deferred{plugin, fn, user, nullptr, {}}); // allocation belongs to defer(), not FRAME
    return BSX_OK;
}

bsx_result Loader::register_hotkey(bsx_plugin* plugin, uint32_t key, uint32_t modifiers,
                                 bsx_event_fn fn, void* user, const char* label, uint64_t* token) {
    if (!plugin || !fn || !token || !key || key > 255 || (modifiers & ~15u)) return BSX_E_ARGS;
    std::string name;
    for (size_t i = 0; label && label[i]; ++i) {
        if (i == 128) return BSX_E_ARGS;
        name += label[i] == '\r' || label[i] == '\n' ? ' ' : label[i];
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!accepting_work(*plugin)) return BSX_E_ARGS;
    }
    const auto result = enable_event(plugin, BSX_EVENT_KEY);
    if (result != BSX_OK) return result;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!accepting_work(*plugin) || !next_hotkey_) return BSX_E_ARGS;
    size_t count = 0;
    for (const auto& s : subscriptions_) if (s->plugin == plugin && s->hotkey) ++count;
    if (count >= 128) return BSX_E_ARGS;
    const std::string chord = "VK " + std::to_string(key) + " modifiers " + std::to_string(modifiers);
    for (const auto& s : subscriptions_) if (s->hotkey && s->virtual_key == key && s->modifiers == modifiers) {
        log(plugin, BSX_LOG_WARN, "hotkey conflict: " + chord + " [" + name + "] with " +
            s->plugin->name + " [" + s->label + "]; both still fire");
    }
    auto s = std::make_shared<Subscription>(plugin, BSX_EVENT_KEY, fn, user);
    s->hotkey = next_hotkey_++; s->virtual_key = key; s->modifiers = modifiers; s->label = name;
    subscriptions_.push_back(s);
    try { publish_locked(); }
    catch (...) { s->active = false; subscriptions_.pop_back(); throw; }
    *token = s->hotkey;
    // Once published, never report failure merely because an optional log
    // allocation failed: the caller owns a live token and callback state.
    try { log(plugin, BSX_LOG_INFO, "hotkey registered: " + chord + " [" + name + "]"); }
    catch (...) {}
    return BSX_OK;
}

bsx_result Loader::remove_hotkey(bsx_plugin* plugin, uint64_t token) {
    if (!plugin || !token) return BSX_E_ARGS;
    bool removed = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        subscriptions_.erase(std::remove_if(subscriptions_.begin(), subscriptions_.end(), [&](const auto& s) {
            if (s->plugin != plugin || s->hotkey != token) return false;
            s->active = false; removed = true; return true;
        }), subscriptions_.end());
        if (removed) publish_locked();
    }
    CallbackScope::drain(plugin);
    return removed ? BSX_OK : BSX_E_NOT_FOUND;
}

void Loader::drain_keys() {
    if (!keys_requested_ || draining_keys_.test_and_set()) return;
    struct Clear { std::atomic_flag& flag; ~Clear() { flag.clear(); } } clear{draining_keys_};
    if (key_thread_ == std::thread::id{}) {
        key_thread_ = std::this_thread::get_id();
#if defined(_WIN32)
        log(nullptr, BSX_LOG_INFO, "keys: callbacks bound to FRAME thread " + std::to_string(GetCurrentThreadId()));
#endif
    }
    if (key_thread_ != std::this_thread::get_id()) {
        if (!key_thread_warned_) {
            key_thread_warned_ = true;
            log(nullptr, BSX_LOG_WARN, "keys: FRAME moved to another thread; key events and hotkeys stay off on it");
        }
        return;
    }
#if defined(_WIN32)
    if (window_input_) window_input_->poll();
#endif
    const auto batch = keys_.take();
    if (batch.overflow) log(nullptr, BSX_LOG_WARN, "keys: queue overflow/contention; discarded pending keys and reset held state");
    if (batch.reset) {
        for (auto& held : held_keys_) if (held.down) {
            held.down = held.repeat = held.modifiers = held.repeat_count = 0;
            held.flags |= BSX_KEY_RESET;
            send(BSX_EVENT_KEY, &held);
        }
        const bsx_key_event reset{sizeof(reset), 0, 0, 0, 0, 0, 0, BSX_KEY_RESET};
        send(BSX_EVENT_KEY, &reset);
    }
    for (size_t i = 0; i < batch.size; ++i) {
        if (keys_.generation() != batch.generation) break; // focus/reset invalidated this snapshot
        const auto& key = batch.events[i];
        held_keys_[key.virtual_key] = key;
        send(BSX_EVENT_KEY, &key);
    }
    if (config_.gamepad) drain_gamepad();
}

void Loader::drain_gamepad() {
    if (!gamepad_tried_) {
        gamepad_tried_ = true;
        std::string why;
        if (auto source = xinput_source(why)) {
            gamepad_.set_source(source, nullptr);
            log(nullptr, BSX_LOG_INFO, "gamepad: XInput buttons are KEY events with BSX_KEY_GAMEPAD, read at FRAME");
        } else log(nullptr, BSX_LOG_WARN, "gamepad: off: " + why);
    }
    if (!gamepad_.has_source()) return;
    bool focused = true;
    if (gamepad_focus_) focused = gamepad_focus_(gamepad_user_);
#if defined(_WIN32)
    // Only while the game window is in front, like keyboard keys.
    else if (window_input_) focused = window_input_->window() && window_input_->window() == foreground_source();
#endif
    GamepadObserver::Events events;
    const size_t n = gamepad_.poll(focused, events);
    for (size_t i = 0; i < n; ++i) {
        send(BSX_EVENT_KEY, &events[i]);
    }
}

void Loader::push_deferred_locked(Deferred* call) {
    call->plugin->queued_calls.fetch_add(1);
    auto* head = deferred_.load();
    do { call->next = head; } while (!deferred_.compare_exchange_weak(head, call));
    deferred_pending_.store(true);
}

std::size_t Loader::stop_callbacks_locked(bsx_plugin& plugin, bool* out_drain_external_menu) {
    plugin.callbacks_off.store(true);
    plugin.ready.store(false);
    if (external_menu_) {
        std::lock_guard<std::mutex> lock(external_menu_->mutex);
        if (external_menu_->plugin == &plugin) {
            external_menu_->enabled = false;
            ++external_menu_->draining;
            if (out_drain_external_menu) *out_drain_external_menu = true;
        }
    }
    subscriptions_.erase(std::remove_if(subscriptions_.begin(), subscriptions_.end(), [&](const auto& s) {
        if (s->plugin != &plugin) return false;
        s->active = false;
        return true;
    }), subscriptions_.end());
    publish_locked();
    for (auto it = services_.begin(); it != services_.end();) {
        if (it->second.plugin == &plugin) it = services_.erase(it);
        else ++it;
    }
    return plugin.queued_calls.load(); // nodes are cancelled here, reclaimed at FRAME/shutdown
}

void Loader::drain_external_menu() {
    if (!external_menu_) return;
    std::unique_lock<std::mutex> lock(external_menu_->mutex);
    const std::uint64_t gen = external_menu_->drain_generation;
    external_menu_->idle.wait(lock, [&] {
        return external_menu_->active == 0 || external_menu_->drain_generation != gen;
    });
    if (external_menu_->drain_generation != gen) return;
    if (external_menu_->draining > 0 && --external_menu_->draining == 0) {
        external_menu_->plugin = nullptr;
        external_menu_->source = {};
        ++external_menu_->drain_generation;
        external_menu_->idle.notify_all();
    } else {
        external_menu_->idle.wait(lock, [&] { return external_menu_->drain_generation != gen; });
    }
}

void Loader::external_menu_fault(bsx_plugin& plugin, const std::string& reason) {
    callback_failed(plugin, reason);
}

void Loader::log_dropped(bsx_plugin& plugin, std::size_t count) {
    if (count) log(&plugin, BSX_LOG_WARN, "dropped " + std::to_string(count) +
                  " deferred call(s): plugin is switched off");
}

void Loader::plugin_stopped(bsx_plugin& plugin, const char* why) {
    if (camera_) camera_->on_plugin_stopped(&plugin, why);
    if (control_) control_->on_plugin_stopped(&plugin, why);
    world_->on_plugin_stopped(&plugin);
    StopWatcher watcher;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        watcher = stop_watcher_;
    }
    if (!watcher.fn || watcher.plugin == &plugin || watcher.plugin->callbacks_off.load()) return;
    try { watcher.fn(watcher.user, &plugin, plugin.name.c_str()); }
    catch (...) { log(nullptr, BSX_LOG_ERROR, "the overlay couldn't remove the panels of " + plugin.name); }
}

bsx_plugin* Loader::plugin_from_address(const void* address) {
    if (void* module = address ? module_from_address(address) : nullptr) {
        for (const auto& p : plugins_) if (p->module == module) return p.get(); // fixed after discover()
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& c : clients_) if (c->module == module && !c->callbacks_off.load()) return c.get();
    }
    return CallbackScope::current ? &CallbackScope::current->plugin : nullptr;
}

bsx_result Loader::watch_stopped(bsx_plugin* self, bsx_overlay_plugin_stopped_fn fn, void* user) {
    if (!self || !fn) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    stop_watcher_ = {self, fn, user};
    return BSX_OK;
}

void Loader::callback_failed(bsx_plugin& plugin, const std::string& reason) {
    std::size_t dropped;
    bool need_drain_external_menu = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (plugin.callbacks_off.exchange(true)) return;
        plugin.stopped = reason;
        plugin.faulted = true;
        dropped = stop_callbacks_locked(plugin, &need_drain_external_menu);
    }
    if (need_drain_external_menu) drain_external_menu();
    resources::revoke(&plugin);
    plugin_stopped(plugin, "plugin callback failed");
    log_dropped(plugin, dropped);
    // Host fault diagnostics bypass plugin rate limiting and flush all preceding lines.
    if (log_) log_->write(plugin.name, BSX_LOG_ERROR, reason, true);
    report_cdal_feature(plugin.name.c_str(), plugin.client ? client_feature : "plugin", false, reason.c_str(),
                        plugin.cdal_ids);
}

bool Loader::known_handle(bsx_plugin* plugin) {
    for (const auto& p : plugins_) if (p.get() == plugin) return true; // fixed after discover()
    std::lock_guard<std::mutex> lock(mutex_);
    return client_locked(plugin) != nullptr;
}

bsx_plugin* Loader::client_locked(bsx_plugin* client) const {
    // Never dereference a caller's pointer before it is known: a mod may pass a stale one.
    for (const auto& c : clients_) if (c.get() == client) return c.get();
    return nullptr;
}

std::string Loader::event_error(std::uint32_t event) {
    if (event == BSX_EVENT_KEY && !config_.keys) return event_label(event) + " is off: [BSX] Keys=0";
    if (!event_enabled(event)) return event_label(event) + " was switched off after a failed sanity check; see bsx.log";
    std::lock_guard<std::mutex> lock(events_mutex_);
    auto it = events_.find(event);
    // KEY needs FRAME, whose own reason is the useful one.
    if ((it == events_.end() || it->second.empty()) && event == BSX_EVENT_KEY) it = events_.find(BSX_EVENT_FRAME);
    return event_label(event) + " is unavailable" + (it == events_.end() || it->second.empty() ? "" : ": " + it->second);
}

bsx_result Loader::client_connect(const bsx_events_client_v1* info, bsx_plugin** out, std::string& err) {
    if (!out || !info || info->struct_size < sizeof(bsx_events_client_v1) || !info->api_version || !info->module) {
        err = "connect needs struct_size, api_version, name, module and an output handle";
        return BSX_E_ARGS;
    }
    std::string name;
    bool bad_name = !info->name || !*info->name;
    for (const char* c = info->name; !bad_name && *c; ++c) {
        name += *c;
        bad_name = static_cast<unsigned char>(*c) < 0x20 || name.size() >= BSX_EVENTS_MAX_NAME;
    }
    const auto lowered = lower(name);
    if (bad_name || lowered == "bsx" || lowered.compare(0, 4, "bsx.") == 0) {
        err = "name must be 1 to 63 bytes without control characters, and not BSX or BSX.*";
        return BSX_E_ARGS;
    }
    if (!config_.mod_events) {
        err = "[BSX] ModEvents=0 in bsx.ini keeps events from standalone mods";
        return BSX_E_UNAVAILABLE;
    }
    if (!inventory_ready_.load()) {
        err = "BSX is still starting; try again later";
        return BSX_E_UNAVAILABLE;
    }
    void* module = module_from_address(info->module);
    if (!module) {
        err = "module is not an address in a loaded module";
        return BSX_E_ARGS;
    }
    for (const auto& p : plugins_) if (p->module == module) {
        err = p->file + " is in BSX/plugins: a BSX plugin uses bsx->subscribe";
        return BSX_E_ARGS;
    }
    auto client = std::make_unique<bsx_plugin>();
    client->client = true;
    client->file = pin_module(info->module);
    client->name = name;
    client->version = info->version ? info->version : "";
    client->api_version = client->min_api_version = info->api_version;
    client->module = module;
    client->state = BSX_PLUGIN_LOADED;
    client->decided = true;
    client->ready.store(true);
    auto* handle = client.get();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& c : clients_) {
            if (c->module == module && c->faulted) {
                err = "BSX stopped " + c->name + " for this session after " + c->stopped;
                return BSX_E_UNAVAILABLE;
            }
            if (c->name == name && !c->callbacks_off.load()) {
                err = "the name \"" + name + "\" is in use by " + c->file;
                return BSX_E_BUSY;
            }
        }
        for (const auto& p : plugins_) if (p->name == name && accepting_work(*p)) {
            err = "the name \"" + name + "\" is in use by the BSX plugin " + p->file;
            return BSX_E_BUSY;
        }
        // Dead handles stay allocated, so a late call with one is refused instead of crashing.
        if (clients_.size() >= max_clients) {
            err = "too many connections in this session; connect once and keep the handle";
            return BSX_E_UNAVAILABLE;
        }
        clients_.push_back(std::move(client));
    }
    *out = handle;
    // The mod holds a live handle now, so a failed log line must not look like a failed connect.
    try {
        log(nullptr, BSX_LOG_INFO, "standalone mod connected: " + name +
            (handle->version.empty() ? "" : " " + handle->version) + " (" + handle->file + ")");
        report_cdal_feature(name.c_str(), client_feature, true, "", {});
    } catch (...) {}
    return BSX_OK;
}

bsx_result Loader::client_disconnect(bsx_plugin* client) {
    std::size_t dropped = 0;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        client = client_locked(client);
        if (!client) return BSX_E_ARGS;
        if (client->callbacks_off.load()) return BSX_E_NOT_FOUND;
        client->stopped = "the mod disconnected";
        dropped = stop_callbacks_locked(*client);
    }
    CallbackScope::drain(client);
    plugin_stopped(*client, "mod disconnected");
    log(nullptr, BSX_LOG_INFO, "standalone mod disconnected: " + client->name +
        (dropped ? "; " + std::to_string(dropped) + " deferred call(s) dropped" : ""));
    report_cdal_feature(client->name.c_str(), client_feature, false, "the mod disconnected", {});
    return BSX_OK;
}

bool Loader::client_connected(bsx_plugin* client, std::string& err) {
    std::lock_guard<std::mutex> lock(mutex_);
    client = client_locked(client);
    if (client && !client->callbacks_off.load()) return true;
    err = client ? "not connected: " + client->stopped : "not a handle from connect()";
    return false;
}

bsx_result Loader::client_subscribe(bsx_plugin* client, std::uint32_t event, bsx_event_fn fn, void* user,
                                    std::string& err) {
    if (!client_connected(client, err)) return BSX_E_ARGS;
    if (!client_event(event)) {
        err = event_label(event) + (known_event(event) ? " is only for BSX plugins" : " does not exist in this BSX");
        return BSX_E_UNKNOWN_EVENT;
    }
    if (!callback_loaded(*client, reinterpret_cast<const void*>(fn))) {
        err = "the callback is not in a loaded module";
        return BSX_E_ARGS;
    }
    const auto result = subscribe(client, event, fn, user);
    if (result == BSX_E_UNAVAILABLE) err = event_error(event);
    else if (result != BSX_OK) (void)client_connected(client, err);
    return result;
}

bsx_result Loader::client_unsubscribe(bsx_plugin* client, std::uint32_t event, bsx_event_fn fn) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!client_locked(client)) return BSX_E_ARGS;
    }
    return client_event(event) ? unsubscribe(client, event, fn) : BSX_E_UNKNOWN_EVENT;
}

bsx_result Loader::client_defer(bsx_plugin* client, void (*fn)(void*), void* user, std::string& err) {
    if (!client_connected(client, err)) return BSX_E_ARGS;
    if (!callback_loaded(*client, reinterpret_cast<const void*>(fn))) {
        err = "the callback is not in a loaded module";
        return BSX_E_ARGS;
    }
    const auto result = defer(client, fn, user);
    if (result == BSX_E_UNAVAILABLE) err = event_error(BSX_EVENT_FRAME);
    else if (result != BSX_OK) (void)client_connected(client, err);
    return result;
}

void Loader::drain_deferred() {
    if (!deferred_pending_.load() || draining_deferred_.test_and_set()) return;
    struct ClearFlag {
        std::atomic_flag& flag;
        ~ClearFlag() { flag.clear(); }
    } clear_guard{draining_deferred_};
    // Leave the entire FIFO parked while its first caller is still loading.
    // New submissions can stay on the producer stack until it unblocks.
    const auto loading = [](const Deferred* call) {
        return !call->plugin->ready.load() && !call->plugin->callbacks_off.load();
    };
    if (waiting_deferred_ && loading(waiting_deferred_)) return;
    deferred_pending_.store(false);
    Deferred* work = nullptr;
    auto* node = deferred_.exchange(nullptr);
    while (node) { auto* next = node->next; node->next = work; work = node; node = next; }
    if (waiting_deferred_) {
        auto* tail = waiting_deferred_;
        while (tail->next) tail = tail->next;
        tail->next = work;
        work = waiting_deferred_;
        waiting_deferred_ = nullptr;
    }
    while (work && !loading(work)) {
        auto* next = work->next;
        {
            CallbackScope executing(*work->plugin);
            work->plugin->queued_calls.fetch_sub(1);
            if (work->replay && !work->plugin->callbacks_off.load()) {
                replay_save(*work->replay);
            } else if (!work->plugin->callbacks_off.load()) {
                try {
                    CrashContextScope crash_ctx(config_.crash_context_sink, crash_prefix(*work->plugin), work->plugin->name.c_str(),
                                                "deferred");
                    const auto fault = call_deferred(work->fn, work->user);
                    if (fault.code) callback_failed(*work->plugin, "a deferred call: " + fault_message(fault));
                } catch (...) {
                    callback_failed(*work->plugin, "a deferred call threw a C++ exception: no more events for this plugin");
                }
            }
        }
        delete work;
        work = next;
    }
    waiting_deferred_ = work;
    if (waiting_deferred_ || deferred_.load()) deferred_pending_.store(true);
}

void Loader::send(std::uint32_t event, const void* data) {
    if (!event_enabled(event)) return;
#if defined(_WIN32)
    if (auto* co = cosave()) {
        try { co->event(event, data); }
        catch (...) { log(nullptr, BSX_LOG_ERROR, "CoSave: event refused after internal exception"); }
    }
#endif
#if defined(CDAL_HAS_HOOKS)
    if (auto* combat = combat_.load()) combat->on_event(event, data);
#endif
    if (camera_) camera_->on_event(event, data);
    if (control_) control_->on_event(event, data);
    world_->on_event(event, data);
    if (event == BSX_EVENT_FRAME) {
        drain_keys();
        if (locale_) locale_->poll_if_due();
    }
    std::uint64_t save = 0; // this save load's number, for replays to late subscribers
    if (event == BSX_EVENT_SAVE_LOAD && data &&
        static_cast<const bsx_save_load_event*>(data)->struct_size >= offsetof(bsx_save_load_event, flags)) {
        const auto& in = *static_cast<const bsx_save_load_event*>(data);
        std::lock_guard<std::mutex> lock(save_mutex_);
        last_save_.key = in.key;
        last_save_.argument = in.argument;
        save = ++save_count_;
    }
    ReaderScope reading(readers_);
    const auto* snapshot = snapshot_.load();
    if (event == BSX_EVENT_FRAME) drain_deferred();
    for (const auto& s : snapshot->events[event]) {
        CallbackScope executing(*s->plugin);
        if (!event_enabled(event) || !s->active.load() || !s->plugin->ready.load() || s->plugin->callbacks_off.load()) continue;
        if (s->hotkey) {
            if (!data) continue;
            const auto& key = *static_cast<const bsx_key_event*>(data);
            if (key.struct_size < sizeof key || !key.down || key.repeat || (key.flags & BSX_KEY_RESET) ||
                key.virtual_key != s->virtual_key || key.modifiers != s->modifiers) continue;
        }
        if (save && !claim(s->save_seen, save)) continue; // its replay already delivered this load
        call_subscription(*s, event, data, "a callback for event ");
    }
    if (event == BSX_EVENT_FRAME) startup_summary();
}

void Loader::call_subscription(Subscription& s, std::uint32_t event, const void* data, const char* what) {
    try {
        CrashContextScope crash_ctx(config_.crash_context_sink, crash_prefix(*s.plugin), s.plugin->name.c_str(),
                                    event_short_name(event));
        const auto fault = call_event(s.fn, event, data, s.user);
        if (fault.code) callback_failed(*s.plugin, what + std::to_string(event) + ": " + fault_message(fault));
    } catch (...) {
        // The plugin stays resident (it may have hooks), but gets no more events.
        callback_failed(*s.plugin, what + std::to_string(event) + " threw a C++ exception: no more events for this plugin");
    }
}

bool Loader::event_enabled(std::uint32_t event) const {
    return known_event(event) && !events_off_[event].load();
}
void Loader::disable_event(std::uint32_t event, const std::string& reason) {
    if (!known_event(event) || events_off_[event].exchange(true)) return;
    if (log_) log_->write("", BSX_LOG_ERROR, event_label(event) +
                         " switched off: sanity check failed: " + reason, true);
}

std::int32_t Loader::config_int(bsx_plugin* plugin, const char* section, const char* key, std::int32_t fallback) {
    std::string described;
    const auto* value = settings_->value(plugin, section, key, described) ? &described : setting(plugin, section, key);
    if (!value) return fallback;
    std::int32_t result;
    if (settings::integer(*value, result)) return result;
    bool warn;
    { std::lock_guard<std::mutex> lock(mutex_);
      warn = plugin->warned_settings.insert({section ? section : "", key}).second; }
    if (warn) log(nullptr, BSX_LOG_WARN, plugin->file + ".ini [" + (section ? section : "") + "] " + key +
        ": expected integer -2147483648..2147483647; default " + std::to_string(fallback) + " used");
    return fallback;
}

std::size_t Loader::config_string(bsx_plugin* plugin, const char* section, const char* key,
                                const char* fallback, char* out, std::size_t capacity) {
    std::string described;
    const auto* value = settings_->value(plugin, section, key, described) ? &described : setting(plugin, section, key);
    const char* text = value ? value->c_str() : (fallback ? fallback : "");
    const auto length = std::strlen(text);
    if (out && capacity) {
        const auto copied = (std::min)(length, capacity - 1);
        std::memmove(out, text, copied);
        out[copied] = '\0';
    }
    return length + 1;
}

void Loader::set_status(bsx_plugin* plugin, const char* text) {
    if (!plugin) return;
    std::string status;
    for (std::size_t i = 0; text && i < BSX_STATUS_MAX_LENGTH && text[i]; ++i)
        status += text[i] == '\r' || text[i] == '\n' ? ' ' : text[i];
    std::lock_guard<std::mutex> lock(mutex_);
    plugin->status = std::move(status);
    log(plugin, BSX_LOG_INFO, "status: " + plugin->status);
}

bsx_result Loader::register_service(bsx_plugin* plugin, const char* name, void* ptr) {
    if (!plugin || !name || !*name || !ptr) return BSX_E_ARGS;
    if (std::strcmp(name, "BSX.Status/1") == 0 || std::strcmp(name, BSX_HOTKEYS_SERVICE) == 0 ||
        std::strcmp(name, BSX_SETTINGS_SERVICE) == 0 ||
        std::strcmp(name, focus_ready::service) == 0 ||
        std::strcmp(name, BSX_EXTERNAL_MENU_HOST_SERVICE) == 0 ||
        std::strcmp(name, BSX_LOCALE_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_LOCALE_CONTROL_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_CAMERA_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_EVENTS_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_CONTROL_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_CAMERA_HOST_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_RESOURCE_PROVIDER_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_RESOURCE_REPORT_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_OVERLAY_HOST_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_COSAVE_SERVICE) == 0 || std::strcmp(name, window_input_service) == 0) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!accepting_work(*plugin)) return BSX_E_ARGS;
    if (std::strcmp(name, BSX_WORLD_SERVICE_V1) == 0) {
        // BSX owns the service. BSX.Lua still registers its table under this name, also the releases from
        // before the reads moved here: its queue_* commands are used, its reads are not.
        if (plugin->name != "BSX.Lua") return BSX_E_ARGS;
        return world_->set_command_provider(plugin, static_cast<bsx_world_service_v1*>(ptr));
    }
    const auto it = services_.find(name);
    if (it != services_.end() && it->second.plugin != plugin) return BSX_E_ARGS;
    services_[name] = {plugin, ptr};
    return BSX_OK;
}

bsx_result Loader::register_external_menu(bsx_plugin* plugin,
                                          const bsx_external_menu_registration* registration) {
    if (!plugin || !registration || !registration->is_open ||
        registration->api_version != BSX_EXTERNAL_MENU_REGISTRATION_VERSION ||
        registration->struct_size < sizeof(bsx_external_menu_registration)) {
        return BSX_E_ARGS;
    }
    bsx_external_menu_registration copied{};
    copied.struct_size = sizeof(copied);
    copied.api_version = registration->api_version;
    copied.context = registration->context;
    copied.is_open = registration->is_open;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!accepting_work(*plugin)) return BSX_E_ARGS;
        std::lock_guard<std::mutex> menu_lock(external_menu_->mutex);
        if (external_menu_->plugin != nullptr || external_menu_->draining > 0) return BSX_E_ARGS;
        external_menu_->plugin = plugin;
        external_menu_->source = copied;
        external_menu_->enabled = true;
    }
    try { log(plugin, BSX_LOG_INFO, "external menu state registered"); } catch (...) {}
    return BSX_OK;
}

bsx_result Loader::unregister_external_menu(bsx_plugin* plugin) {
    if (!plugin || !external_menu_) return BSX_E_ARGS;
    if (t_in_external_menu_callback == external_menu_.get()) return BSX_E_ARGS;
    bool was_enabled = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool accepting = accepting_work(*plugin);
        std::lock_guard<std::mutex> menu_lock(external_menu_->mutex);
        if (!external_menu_->plugin) {
            return accepting ? BSX_E_NOT_FOUND : BSX_E_ARGS;
        }
        if (external_menu_->plugin != plugin) return BSX_E_ARGS;
        was_enabled = external_menu_->enabled;
        external_menu_->enabled = false;
        ++external_menu_->draining;
    }
    drain_external_menu();
    if (was_enabled) {
        try { log(plugin, BSX_LOG_INFO, "external menu state unregistered"); } catch (...) {}
        return BSX_OK;
    }
    return BSX_E_NOT_FOUND;
}

void* Loader::get_service(const char* name) {
    if (!name || !*name) return nullptr;
    if (std::strcmp(name, focus_ready::service)==0) return &focus_ready::signal();
    if (std::strcmp(name, "BSX.Status/1") == 0) return &status_service;
    if (std::strcmp(name, BSX_RESOURCE_REPORT_SERVICE_V1) == 0) return resources::report_service();
    if (std::strcmp(name, BSX_RESOURCE_PROVIDER_SERVICE_V1) == 0) {
        void* host = resources::service();
        if (!host) log(nullptr, BSX_LOG_WARN, "a plugin asked for " BSX_RESOURCE_PROVIDER_SERVICE_V1 " too late. Only an "
                       "early plugin (BSX_PLUGIN_EARLY, API 3) gets it, inside bsx_plugin_load, with CDAL ready");
        return host;
    }
    if (std::strcmp(name, BSX_HOTKEYS_SERVICE) == 0) return &hotkeys_service;
    if (std::strcmp(name, BSX_OVERLAY_HOST_SERVICE_V1) == 0) return &overlay_host_service;
    if (std::strcmp(name, BSX_SETTINGS_SERVICE) == 0) return &settings_service;
    if (std::strcmp(name, BSX_EXTERNAL_MENU_HOST_SERVICE) == 0) return &external_menu_host_service;
    if (std::strcmp(name, BSX_EVENTS_SERVICE_V1) == 0) return &events_service;
    if (std::strcmp(name, BSX_CONTROL_SERVICE_V1) == 0) return control_ ? control_->service() : nullptr;
    if (std::strcmp(name, BSX_LOCALE_SERVICE_V1) == 0) return locale_ ? locale_->service() : nullptr;
    if (std::strcmp(name, BSX_LOCALE_CONTROL_SERVICE_V1) == 0) return locale_ ? locale_->control_service() : nullptr;
    if (std::strcmp(name, BSX_CAMERA_SERVICE_V1) == 0) {
        if (!camera_) return nullptr;
        camera_->note_service_queried();
        return camera_->service();
    }
    if (std::strcmp(name, BSX_CAMERA_HOST_SERVICE_V1) == 0) {
        return camera_ ? camera_->host_service() : nullptr;
    }
    if (std::strcmp(name, BSX_WORLD_SERVICE_V1) == 0) {
        world_->note_service_queried();
        return world_->service();
    }
    if (std::strcmp(name, BSX_EXTERNAL_MENU_STATE_SERVICE_V1) == 0 && external_menu_) {
        std::lock_guard<std::mutex> menu_lock(external_menu_->mutex);
        if (external_menu_->enabled && external_menu_->plugin &&
            external_menu_->plugin->ready.load(std::memory_order_acquire) &&
            !external_menu_->plugin->callbacks_off.load(std::memory_order_acquire)) {
            return &external_menu_->published;
        }
    }
#if defined(_WIN32)
    if (std::strcmp(name, BSX_COSAVE_SERVICE) == 0) { auto* co = cosave(); return co ? co->service() : nullptr; }
    if (std::strcmp(name, window_input_service) == 0) return window_input_ ? window_input_->service() : nullptr;
#endif
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = services_.find(name);
    if (it == services_.end()) return nullptr;
    const auto& service = it->second;
    return service.plugin->decided && accepting_work(*service.plugin) ? service.ptr : nullptr;
}

void* Loader::get_public_service(const char* name) {
    if (!name || !*name) return nullptr;
    if (std::strcmp(name,focus_ready::service)==0) return nullptr;
#if defined(_WIN32)
    if (std::strcmp(name, window_input_service) == 0) return nullptr;
#endif
    if (std::strcmp(name, BSX_EXTERNAL_MENU_HOST_SERVICE) == 0 ||
        std::strcmp(name, BSX_LOCALE_CONTROL_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_RESOURCE_PROVIDER_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_CAMERA_HOST_SERVICE_V1) == 0 ||
        std::strcmp(name, BSX_OVERLAY_HOST_SERVICE_V1) == 0 ||
        std::strcmp(name, "BSX.Lua.Approval/1") == 0 ||
        std::strcmp(name, "BSX.Lua.Approval/2") == 0 ||
        std::strcmp(name, "BSX.Lua.Approval/3") == 0 ||
        std::strcmp(name, "BSX.Lua.Console/1") == 0)
        return nullptr;
    return get_service(name);
}

void Loader::set_camera_backend(CameraBackend backend) {
    if (!camera_) return;
    if (!backend.log) {
        backend.log = [this](bsx_log_level level, const std::string& msg) { log(nullptr, level, msg); };
    }
    if (!backend.request_lifecycle_event) {
        backend.request_lifecycle_event = [this](std::uint32_t ev) {
            if (config_.enable_event) (void)enable_event(nullptr, ev);
        };
    }
    if (!backend.allow_plugin) {
        backend.allow_plugin = [](bsx_plugin* plugin) -> bool {
            return plugin && !plugin->callbacks_off.load(std::memory_order_seq_cst);
        };
    }
    if (!backend.plugin_name) {
        backend.plugin_name = [](bsx_plugin* plugin) -> std::string {
            return plugin ? plugin->name : std::string{};
        };
    }
    camera_->set_backend(std::move(backend));
}

void Loader::set_world_backend(WorldBackend backend) {
    if (!backend.log)
        backend.log = [this](bsx_log_level level, const std::string& msg) { log(nullptr, level, msg); };
    if (!backend.request_lifecycle_event) {
        backend.request_lifecycle_event = [this](std::uint32_t event) {
            if (config_.enable_event) (void)enable_event(nullptr, event);
        };
    }
    world_->set_backend(std::move(backend));
}

std::uint32_t Loader::plugin_count() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::uint32_t>(published_.size());
}

bsx_result Loader::plugin_at(std::uint32_t index, bsx_plugin_status* out) {
    if (!out || out->struct_size < sizeof(bsx_plugin_status)) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    if (index >= published_.size()) return BSX_E_NOT_FOUND;
    const bsx_plugin& p = *published_[index];
    out->file = p.file.c_str();
    out->name = p.name.c_str();
    out->version = p.version.c_str();
    out->state = p.state;
    out->reason = p.reason.c_str();
    return BSX_OK;
}

bool Loader::is_loaded(const char* name) {
    if (!name) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    for (const bsx_plugin* p : published_)
        if (p->state == BSX_PLUGIN_LOADED && p->name == name) return true;
    return false;
}

#if defined(_WIN32)
void Loader::set_cosave(std::unique_ptr<CoSave> value) {
    // On installation failure keep any already observed object alive, but hide
    // its service. Native hooks stay disabled. ASI state is process-lifetime.
    if (!value) { cosave_visible_.store(nullptr, std::memory_order_release); return; }
    cosave_ = std::move(value);
    cosave_visible_.store(cosave_.get(), std::memory_order_release);
}
std::string Loader::cosave_owner(bsx_plugin* plugin) const {
    // Plugin inventory is fixed before load callbacks. Do not trust a caller's name.
    for (const auto& p : plugins_) if (p.get() == plugin && !p->callbacks_off.load()) {
        if (p->file.empty() || p->file.size() > 48) return {};
        static constexpr char hex[] = "0123456789abcdef";
        std::string name = "p";
        for (unsigned char c : lower(p->file)) { name += hex[c >> 4]; name += hex[c & 15]; }
        return name;
    }
    return {};
}
bool Loader::call_cosave(bsx_plugin* p, void (*fn)(void*), void* user) {
    CallbackScope executing(*p);
    if (!p->ready.load() || p->callbacks_off.load()) return false;
    try {
        CrashContextScope crash_ctx(config_.crash_context_sink, "BSX plugin: ", p->name.c_str(), "cosave");
        const auto fault = call_deferred(fn, user);
        if (!fault.code) return !p->callbacks_off.load();
        callback_failed(*p, "co-save callback: " + fault_message(fault));
    } catch (...) { callback_failed(*p, "co-save callback threw a C++ exception"); }
    return false;
}
#endif

bsx_result Loader::status_at(std::uint32_t index, bsx_status_row_v1* out) {
    if (!out) return BSX_E_ARGS;
    std::unique_lock<std::mutex> lock(mutex_);
    if (index >= published_.size()) {
        index -= static_cast<uint32_t>(published_.size());
        lock.unlock();
        const auto* lua = static_cast<const bsx_script_status_service_v1*>(get_service(BSX_SCRIPT_STATUS_SERVICE));
        if (!lua || lua->struct_size < sizeof(*lua) || lua->api_version != 1 || !lua->at) return BSX_E_NOT_FOUND;
        return lua->at(lua->context, index, out);
    }
    const auto& p = *published_[index];
    *out = {};
    const auto copy = [](auto& dest, const std::string& src) {
        const auto n = (std::min)(sizeof dest - 1, src.size());
        std::memcpy(dest, src.data(), n); dest[n] = 0;
    };
    copy(out->file, p.file); copy(out->name, p.name); copy(out->version, p.version);
    out->state = p.state; copy(out->reason, p.reason); copy(out->status, p.status.empty() || p.notes.empty() ? p.status + p.notes : p.status + "; " + p.notes);
    return BSX_OK;
}

std::uint32_t Loader::status_count() {
    auto count = plugin_count();
    const auto* lua = static_cast<const bsx_script_status_service_v1*>(get_service(BSX_SCRIPT_STATUS_SERVICE));
    uint32_t scripts = 0;
    if (lua && lua->struct_size >= sizeof(*lua) && lua->api_version == 1 && lua->count &&
        lua->count(lua->context, &scripts) == BSX_OK) count += (std::min)(scripts, 65u);
    return count;
}

void Loader::startup_summary() {
    if (!summary_ready_.load() || summary_written_.load()) return;
    const auto* lua = static_cast<const bsx_script_status_service_v1*>(get_service(BSX_SCRIPT_STATUS_SERVICE));
    uint32_t scripts = 0;
    if (lua && lua->struct_size >= sizeof(*lua) && lua->api_version == 1 && lua->count &&
        lua->count(lua->context, &scripts) == BSX_E_UNAVAILABLE) return; // first FRAME has not finished
    if (summary_written_.exchange(true)) return;
    log(nullptr, BSX_LOG_INFO, "Startup summary: BSX " BSX_VERSION_STRING ", CDAL " +
        std::string(cdal_library_version()) + ", game build " +
        (config_.cdal_ready && cdal_build_matched() ? std::string(cdal_build_name()) :
         "unknown (no exact CDAL match; see cdal-report.json)"));
    std::string switches = "Enabled BSX switches:";
    for (const auto& rule : settings::schema("bsx.ini"))
        if (rule.high == 1 && config_.settings->get(rule.section, rule.key, rule.fallback) == 1)
            switches += " " + rule.key + "=1";
    log(nullptr, BSX_LOG_INFO, switches);
    if (locale_) log(nullptr, BSX_LOG_INFO, locale_->summary());
    {
        // One line that says which asked-for game events are off and why, so nobody has to read
        // the event lines one by one.
        std::string on, off;
        std::size_t off_count = 0;
        std::lock_guard<std::mutex> lock(events_mutex_);
        for (const auto& [event, why] : events_) {
            if (why.empty()) { on += (on.empty() ? "" : ", ") + event_label(event); continue; }
            ++off_count;
            off += (off.empty() ? "" : "; ") + event_label(event) + ": " + why;
        }
        if (events_.empty()) log(nullptr, BSX_LOG_INFO, "Game events: no plugin or script asked for one");
        else if (off.empty()) log(nullptr, BSX_LOG_INFO, "Game events: every event asked for is on (" + on + ")");
        else log(nullptr, BSX_LOG_WARN, "Game events: " + std::to_string(off_count) + " of " +
                 std::to_string(events_.size()) + " asked for are off: " + off);
    }
    const auto count = status_count();
    for (uint32_t i = 0; i < count; ++i) {
        bsx_status_row_v1 row{};
        if (status_at(i, &row) != BSX_OK) continue;
        log(nullptr, BSX_LOG_INFO, std::string(row.file) + " (" + row.name + "): " +
            (row.state == BSX_PLUGIN_LOADED && std::string(row.status).find("off:") != 0 ? "loaded" : "off") +
            (row.reason[0] ? "; " + std::string(row.reason) : "") +
            (row.status[0] ? "; " + std::string(row.status) : ""));
    }
    if (!is_loaded("BSX.Lua")) {
        std::error_code ec; uint32_t seen = 0;
        const auto root = config_.plugin_dir.parent_path() / "scripts";
        for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end && seen < 64; it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
            ++seen;
            log(nullptr, BSX_LOG_INFO, "scripts/" + utf8(it->path().filename()) + ": off; BSX.Lua is not loaded");
        }
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto* p : published_) {
            if (p->state != BSX_PLUGIN_LOADED) continue;
            for (const auto& [key, value] : p->settings) {
                if (value == "1" && ((key.first == "Overlay" && (key.second == "Enabled" || key.second == "Debug")) ||
                    key.first == "Changes" || key.first == "Native" || (key.first == "Console" && key.second == "Changes")))
                    log(nullptr, BSX_LOG_INFO, "Configured opt-in flag: " + p->file + ".ini [" + key.first + "] " + key.second + "=1");
            }
        }
    }
    log(nullptr, BSX_LOG_INFO, "Startup summary end");
}

}  // namespace bsx
