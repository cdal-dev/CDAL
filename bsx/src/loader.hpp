// BSX plugin loader: finds the plugins in a folder, orders them, checks what they need and loads
// them. It is the part of BSX.asi that doesn't depend on the game, so the tests run it on Linux
// with plugins built as shared objects.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <bsx/bsx.h>
#include <bsx/camera.h>
#include <bsx/control.h>
#include <bsx/events.h>
#include <bsx/world.h>
#include <bsx/external_menu.h>
#include <bsx/locale.h>
#include <bsx/status.h>
#include <bsx/hotkeys.h>
#include <bsx/settings.h>
#include "key_observer.hpp"
#include "overlay_host_abi.h"
#include "gamepad.hpp"
#include "settings.hpp"
#include "version_rule.hpp"

#include <cstdint>
#include <array>
#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <string>
#include <vector>
#include <thread>

#define BSX_VERSION_STRING "0.8.0"

struct bsx_plugin {
    std::string file;
    std::filesystem::path path;
    void* module = nullptr;
    int (*load)(const bsx_interface*) = nullptr;

    std::string name, version, author;
    std::uint32_t api_version = 0;
    std::uint32_t min_api_version = 0;
    std::vector<std::uint32_t> cdal_ids;
    std::vector<std::string> requires_plugins, load_after;
    std::vector<bsx::VersionRule> version_rules, conflicts;
    bool early = false;  // BSX_PLUGIN_EARLY
    bool client = false; // a standalone .asi connected through BSX.Events/1, not a DLL BSX loaded

    bsx_plugin_state state = BSX_PLUGIN_DISABLED;
    std::string reason;
    bool decided = false;
    std::atomic<bool> callbacks_off{false};
    std::atomic<bool> ready{false}; // published only after load returns successfully
    std::atomic<unsigned> active_callbacks{0};
    std::atomic<unsigned> unsubscribing{0}; // prevents mutual spin deadlock on cross-thread unsubscribe
    std::atomic<std::size_t> queued_calls{0};
    bsx_interface iface{};
    std::map<std::pair<std::string, std::string>, std::string> settings; // immutable after load starts
    std::string status; // copied, under Loader::mutex_
    std::string stopped; // why its callbacks were switched off, under Loader::mutex_
    bool faulted = false; // switched off by a callback fault, under Loader::mutex_
    std::string notes;  // unmet version rules and conflicts, shown after status; under Loader::mutex_
    std::set<bsx::settings::Key> warned_settings; // under Loader::mutex_
};

namespace bsx {
class BufferedLog;
class CameraManager;
struct CameraBackend;
class ControlManager;
class CoSave;
class CombatEvents;
class LocaleManager;
class SettingsStore;
class WindowInput;
class WorldManager;
struct WorldBackend;
struct ExternalMenuState;

struct Config {
    std::filesystem::path plugin_dir;  // BSX/plugins
    std::filesystem::path log_path;    // BSX/bsx.log, truncated by run()
    bool cdal_ready = false;           // cdal_init succeeded
    std::string cdal_error;            // why it didn't
    bool assume_ids = false;           // bsx-plugin-run only: load plugins without looking up their CDAL IDs
    // Places the game hook behind a game event (BSX_EVENT_FRAME and up) and returns "", or why
    // it couldn't. Called once per event, the first time a plugin subscribes to it.
    std::function<std::string(std::uint32_t event)> enable_event;
    // Game events placed before the early plugins load, when some plugin is built for API 2 or
    // later. BSX_EVENT_SAVE_LOAD here lets a plugin that loads later still get the last save load.
    std::vector<std::uint32_t> early_events;
    bool keys = true; // [BSX] Keys; observer starts only after a subscription
    bool mod_events = true; // [BSX] ModEvents; 0 refuses standalone mods on BSX.Events/1
    bool gamepad = false; // [BSX] Gamepad; XInput buttons as KEY events, polled only while keys are requested
    bool observe_window = false; // Windows ASI only; fake hosts inject scalar messages
    std::shared_ptr<const settings::Document> settings;
    void (*crash_context_sink)(const char* context) noexcept = nullptr; // tests only; null uses cdal_set_crash_context
    // Optional locale overrides for deterministic offline tests; empty uses default Windows XML path & 1000 ms poll.
    std::filesystem::path locale_option_file;
    bool locale_use_default_option_file = true;
    std::uint64_t locale_poll_interval_ms = 1000;
    std::function<std::uint64_t()> locale_clock_ms;
    bool camera_require_world_ready = true;
};

// One per process: the interface functions plugins call find it through a global.
class Loader {
public:
    explicit Loader(Config config);
    ~Loader();
    Loader(const Loader&) = delete;
    Loader& operator=(const Loader&) = delete;

    // The three phases, each called once and in this order (later ones call the earlier ones
    // if needed): find, query and order every plugin; load the early ones; load the rest and
    // send BSX_EVENT_PLUGINS_LOADED. run() does all three.
    void prepare();
    // from_initialize_asi: this is the ASI loader's call before the game opens its archives, the only
    // moment a plugin may register game files (resource_provider.hpp).
    void load_early(bool from_initialize_asi = false);
    void load_rest();
    void run();

    void log(const bsx_plugin* plugin, bsx_log_level level, const std::string& message);
    void flush_log();
    void try_flush_log() noexcept;
    bsx_result subscribe(bsx_plugin* plugin, std::uint32_t event, bsx_event_fn fn, void* user);
    bsx_result unsubscribe(bsx_plugin* plugin, std::uint32_t event, bsx_event_fn fn);
    bsx_result defer(bsx_plugin* plugin, void (*fn)(void*), void* user);
    std::int32_t config_int(bsx_plugin* plugin, const char* section, const char* key, std::int32_t fallback);
    std::size_t config_string(bsx_plugin* plugin, const char* section, const char* key,
                            const char* fallback, char* out, std::size_t capacity);
    void set_status(bsx_plugin* plugin, const char* text);
    bsx_result register_service(bsx_plugin* plugin, const char* name, void* ptr);
    void* get_service(const char* name);
    void* get_public_service(const char* name);
    // BSX.Overlay.Host/1: which plugin owns an overlay button or page (overlay_host_abi.h).
    bsx_plugin* plugin_from_address(const void* address);
    bsx_result watch_stopped(bsx_plugin* self, bsx_overlay_plugin_stopped_fn fn, void* user);
    bsx_result register_external_menu(bsx_plugin* plugin, const bsx_external_menu_registration* registration);
    bsx_result unregister_external_menu(bsx_plugin* plugin);
    // BSX.Events/1 (bsx/events.h): standalone .asi mods as event subscribers.
    bsx_result client_connect(const bsx_events_client_v1* info, bsx_plugin** out, std::string& err);
    bsx_result client_disconnect(bsx_plugin* client);
    bsx_result client_subscribe(bsx_plugin* client, std::uint32_t event, bsx_event_fn fn, void* user, std::string& err);
    bsx_result client_unsubscribe(bsx_plugin* client, std::uint32_t event, bsx_event_fn fn);
    bsx_result client_defer(bsx_plugin* client, void (*fn)(void*), void* user, std::string& err);
    bool client_connected(bsx_plugin* client, std::string& err);
    void external_menu_fault(bsx_plugin& plugin, const std::string& reason);
    void send(std::uint32_t event, const void* data);
    void disable_event(std::uint32_t event, const std::string& reason);
    bool event_enabled(std::uint32_t event) const;
    bsx_result register_hotkey(bsx_plugin*, uint32_t key, uint32_t modifiers, bsx_event_fn,
                              void*, const char* label, uint64_t* token);
    bsx_result remove_hotkey(bsx_plugin*, uint64_t token);
    KeyObserver& key_observer() { return keys_; }
    SettingsStore& plugin_settings() { return *settings_; }
    CameraManager* camera() const noexcept { return camera_.get(); }
    void set_camera_backend(CameraBackend backend);
    ControlManager* control() const noexcept { return control_.get(); }
    WorldManager* world() const noexcept { return world_.get(); }
    void set_world_backend(WorldBackend backend);
    // Offline tests replace XInput and the focus check; focused may be null (always focused).
    void set_gamepad_source_for_tests(PadSource source, void* user, bool (*focused)(void*) = nullptr) {
        gamepad_.set_source(source, user); gamepad_focus_ = focused; gamepad_user_ = user; gamepad_tried_ = true;
    }

    std::uint32_t plugin_count();
    bsx_result plugin_at(std::uint32_t index, bsx_plugin_status* out);
    bsx_result status_at(std::uint32_t index, bsx_status_row_v1* out);
    std::uint32_t status_count();
    void startup_summary();
    bool is_loaded(const char* name);
#if defined(_WIN32)
    void set_cosave(std::unique_ptr<CoSave>);
    CoSave* cosave() const { return cosave_visible_.load(std::memory_order_acquire); }
    std::string cosave_owner(bsx_plugin*) const;
    bool call_cosave(bsx_plugin*, void (*)(void*), void*);
#endif

private:
    friend class CombatEvents;
    std::atomic<CombatEvents*> combat_{nullptr};
    struct Subscription {
        bsx_plugin* plugin;
        std::uint32_t event;
        bsx_event_fn fn;
        void* user;
        std::atomic<bool> active{true}; // snapshots share cancellation state
        std::atomic<std::uint64_t> save_seen{0}; // SAVE_LOAD: newest load number delivered
        uint64_t hotkey = 0;
        uint32_t virtual_key = 0, modifiers = 0;
        std::string label;
        Subscription(bsx_plugin* p, std::uint32_t e, bsx_event_fn f, void* u) : plugin(p), event(e), fn(f), user(u) {}
    };
    struct Snapshot {
        std::array<std::vector<std::shared_ptr<Subscription>>, BSX_EVENT_REVIVE + 1> events;
    };
    struct Deferred {
        bsx_plugin* plugin;
        void (*fn)(void*);
        void* user;
        Deferred* next = nullptr;
        std::shared_ptr<Subscription> replay; // set: replay the last save load to it, not fn
    };
    struct Service {
        bsx_plugin* plugin;
        void* ptr;
    };

    // A plugin whose load was interrupted is held back alone, in BSX/skipped-plugins.txt.
    struct Skipped {
        std::string file, fingerprint; // the DLL's size and write time: an updated DLL is tried again
        unsigned interruptions = 0;
        bool retry = false; // one clean start has passed since the interruption
    };
    bool hold_interrupted(const std::string& file);
    std::filesystem::path marker_path() const;
    void read_skipped();
    bool write_skipped();
    void apply_skipped();
    void finish_skipped();
    void discover();
    void query(bsx_plugin& p);
    void read_description(bsx_plugin& p);
    std::vector<bsx_plugin*> order();
    void load(bsx_plugin& p, bool before_archives = false);
    void note(bsx_plugin& p, const std::string& message);
    std::string check_versions(bsx_plugin& p);
    void check_conflicts();
    void decide(bsx_plugin& p, bsx_plugin_state state, std::string reason);
    bsx_plugin* find(const std::string& name);
    bsx_result enable_event(bsx_plugin* plugin, std::uint32_t event);
    std::size_t stop_callbacks_locked(bsx_plugin& plugin, bool* out_drain_external_menu = nullptr);
    void drain_external_menu();
    bool known_handle(bsx_plugin* plugin); // never dereferences it
    bsx_plugin* client_locked(bsx_plugin* client) const; // null unless connect() returned it
    std::string event_error(std::uint32_t event);
    void callback_failed(bsx_plugin& plugin, const std::string& reason);
    void log_dropped(bsx_plugin& plugin, std::size_t count);
    void plugin_stopped(bsx_plugin& plugin, const char* why); // outside mutex_
    void publish_locked();
    void reclaim_snapshots();
    void drain_deferred();
    void drain_keys();
    void drain_gamepad();
    void push_deferred_locked(Deferred* call);
    void queue_save_replay(bsx_plugin* plugin, const std::shared_ptr<Subscription>& subscription);
    void replay_save(Subscription& subscription);
    void call_subscription(Subscription& s, std::uint32_t event, const void* data, const char* what);

    Config config_;
    std::string plugin_dir_;  // UTF-8, for bsx_interface
    std::vector<std::unique_ptr<bsx_plugin>> plugins_;  // file order
    std::atomic<bool> inventory_ready_{false};          // plugins_ and their names are final
    std::vector<std::unique_ptr<bsx_plugin>> clients_;  // under mutex_; kept for the session, like plugins
    std::vector<bsx_plugin*> published_;                // what plugin_at shows, once decided
    std::vector<std::shared_ptr<Subscription>> subscriptions_;
    Snapshot initial_snapshot_;
    std::atomic<const Snapshot*> snapshot_{&initial_snapshot_};
    std::atomic<unsigned> readers_{0};
    std::unique_ptr<Snapshot> owned_snapshot_;
    std::vector<std::unique_ptr<Snapshot>> retired_snapshots_; // reclaim only at a reader-free point
    std::atomic<Deferred*> deferred_{nullptr}; // producer stack; reversed by the FRAME consumer
    Deferred* waiting_deferred_ = nullptr; // FIFO blocked by a plugin still loading; consumer only
    std::atomic<bool> deferred_pending_{false};
    std::atomic_flag draining_deferred_ = ATOMIC_FLAG_INIT;
    std::map<std::string, Service> services_;
    struct StopWatcher {
        bsx_plugin* plugin = nullptr;
        bsx_overlay_plugin_stopped_fn fn = nullptr;
        void* user = nullptr;
    } stop_watcher_; // under mutex_
    std::unique_ptr<ExternalMenuState> external_menu_;
    bool loading_ = false;  // past ordering: decided plugins go to published_
    std::vector<bsx_plugin*> ordered_;
    std::vector<Skipped> skipped_; // loader thread only
    bool skipped_changed_ = false, ordered_ready_ = false;
    bool prepared_ = false, early_done_ = false, rest_done_ = false;
    std::atomic<bool> summary_ready_{false}, summary_written_{false};
    std::mutex events_mutex_;                      // held while a game hook is placed
    std::map<std::uint32_t, std::string> events_;  // game events tried: "" placed, else why not
    std::array<std::atomic<bool>, BSX_EVENT_REVIVE + 1> events_off_{};
    std::mutex mutex_;      // published_, subscriptions_, plugin state
    std::mutex save_mutex_; // last_save_, save_count_
    bsx_save_load_event last_save_{};
    std::uint64_t save_count_ = 0; // save loads seen; 0: none yet
    std::unique_ptr<BufferedLog> log_;
    std::unique_ptr<LocaleManager> locale_;
    std::unique_ptr<SettingsStore> settings_; // described plugin settings
    std::unique_ptr<CameraManager> camera_;
    std::unique_ptr<ControlManager> control_;
    std::unique_ptr<WorldManager> world_;
#if defined(_WIN32)
    std::unique_ptr<CoSave> cosave_;
    std::atomic<CoSave*> cosave_visible_{nullptr};
#endif
    KeyObserver keys_;
    GamepadObserver gamepad_; // FRAME consumer only
    bool gamepad_tried_ = false; // FRAME consumer only
    bool (*gamepad_focus_)(void*) = nullptr;
    void* gamepad_user_ = nullptr;
#if defined(_WIN32)
    std::unique_ptr<WindowInput> window_input_;
#endif
    std::atomic<bool> keys_requested_{false};
    std::atomic_flag draining_keys_ = ATOMIC_FLAG_INIT;
    std::thread::id key_thread_;
    bool key_thread_warned_ = false; // under draining_keys_
    std::array<bsx_key_event, 256> held_keys_{};    // FRAME consumer only
    uint64_t next_hotkey_ = 1; // under mutex_
};

}  // namespace bsx
