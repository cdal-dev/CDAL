// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "plugin_settings.hpp"

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace bsx {
// The described settings of every loaded C++ plugin: values, the player's changes and saving
// (BSX.Settings/1). A change is visible at once; the INI file is written by a thread of its own, so
// dragging a slider never waits for the disk.
class SettingsStore {
public:
    using Log = std::function<void(bsx_log_level, const std::string&)>;
    using Defer = std::function<bsx_result(bsx_plugin*, void (*)(void*), void*)>;
    SettingsStore(Log log, Defer defer) : log_(std::move(log)), defer_(std::move(defer)) {}
    ~SettingsStore() { stop(); }
    SettingsStore(const SettingsStore&) = delete;
    SettingsStore& operator=(const SettingsStore&) = delete;

    // Before the plugin loads: checks its INI values against the description.
    void add(bsx_plugin& plugin, plugin_settings::Page page);
    // After it loaded: its page is listed from now on.
    void show(const bsx_plugin& plugin);
    // Writes what is still unsaved and ends the thread.
    void stop();

    // False when the plugin did not describe this setting.
    bool value(const bsx_plugin* plugin, const char* section, const char* key, std::string& out);

    bsx_result on_change(bsx_plugin* plugin, bsx_setting_changed_fn fn, void* user);
    bsx_result get_number(bsx_plugin* plugin, const char* section, const char* key, double* out);
    bsx_result get_hotkey(bsx_plugin* plugin, const char* section, const char* key, std::uint32_t* vk, std::uint32_t* mods);
    bsx_result get_color(bsx_plugin* plugin, const char* section, const char* key, float out[4]);
    bsx_result set(bsx_plugin* plugin, const char* section, const char* key, const char* value);
    std::uint64_t revision();
    std::uint32_t page_count();
    bsx_result page_at(std::uint32_t page, bsx_settings_page_v1* out);
    bsx_result item_at(std::uint32_t page, std::uint32_t item, bsx_settings_item_v1* out);
    bsx_result change(const char* file, const char* section, const char* key, const char* value);
    bsx_result reset(const char* file);

private:
    struct Entry {
        SettingsStore* store = nullptr;
        bsx_plugin* plugin = nullptr;
        plugin_settings::Page page;
        std::vector<std::string> values; // by item index
        std::vector<char> notify, dirty; // by item index
        bsx_setting_changed_fn fn = nullptr;
        void* user = nullptr;
        bool shown = false, queued = false;
        std::string error;
    };
    Entry* entry(const bsx_plugin* plugin);
    Entry* shown(std::uint32_t page);
    Entry* shown(const char* file);
    int index(const Entry& e, const char* section, const char* key) const;
    bool store(Entry& e, std::size_t item, std::string value, bool notify); // true: changed
    void deliver(Entry* e, std::unique_lock<std::mutex>& lock);
    static void delivered(void* user);
    void write_loop();
    std::string save(const Entry& e, const std::vector<std::pair<std::size_t, std::string>>& values) const;

    Log log_;
    Defer defer_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Entry> entries_; // stable addresses: a queued delivery holds one
    std::uint64_t revision_ = 1;
    std::thread writer_;
    bool stopping_ = false, unsaved_ = false;
};
} // namespace bsx
