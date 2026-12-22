// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "settings_store.hpp"
#include "atomic_file.hpp"
#include "ini_edit.hpp"
#include "loader.hpp"

#include <cstring>

namespace bsx {
namespace {
constexpr auto kSaveInterval = std::chrono::milliseconds(250);

template <std::size_t N>
void copy(char (&out)[N], const std::string& text) {
    auto n = (std::min)(text.size(), N - 1);
    while (n && n < text.size() && (static_cast<unsigned char>(text[n]) & 0xc0) == 0x80) --n;
    std::memcpy(out, text.data(), n);
    out[n] = '\0';
}
std::string label(const bsx_plugin& p, const plugin_settings::Item& item) {
    return p.file + ".ini [" + item.section + "] " + item.key;
}
} // namespace

void SettingsStore::add(bsx_plugin& plugin, plugin_settings::Page page) {
    std::vector<std::string> warnings;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& e = entries_.emplace_back();
        e.store = this; e.plugin = &plugin; e.page = std::move(page);
        e.notify.resize(e.page.items.size()); e.dirty.resize(e.page.items.size());
        for (const auto& item : e.page.items) {
            e.values.push_back(item.fallback);
            const auto it = item.stored() ? plugin.settings.find({item.section, item.key}) : plugin.settings.end();
            if (it == plugin.settings.end()) continue;
            if (auto value = plugin_settings::check(item, it->second)) e.values.back() = std::move(*value);
            else warnings.push_back(label(plugin, item) + ": expected " + plugin_settings::expected(item) +
                                    "; default " + (item.fallback.empty() ? "(empty)" : item.fallback) + " used");
        }
    }
    for (const auto& text : warnings) log_(BSX_LOG_WARN, text);
}

void SettingsStore::show(const bsx_plugin& plugin) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto* e = entry(&plugin)) { e->shown = true; ++revision_; }
}

void SettingsStore::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (writer_.joinable()) writer_.join();
}

SettingsStore::Entry* SettingsStore::entry(const bsx_plugin* plugin) {
    for (auto& e : entries_) if (e.plugin == plugin) return &e;
    return nullptr;
}
SettingsStore::Entry* SettingsStore::shown(std::uint32_t page) {
    for (auto& e : entries_) if (e.shown && !page--) return &e;
    return nullptr;
}
SettingsStore::Entry* SettingsStore::shown(const char* file) {
    if (file) for (auto& e : entries_) if (e.shown && e.plugin->file == file) return &e;
    return nullptr;
}
int SettingsStore::index(const Entry& e, const char* section, const char* key) const {
    if (!key) return -1;
    const auto* item = e.page.find(section ? section : "", key);
    return item ? static_cast<int>(item - e.page.items.data()) : -1;
}

bool SettingsStore::value(const bsx_plugin* plugin, const char* section, const char* key, std::string& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* e = entry(plugin);
    const int i = e ? index(*e, section, key) : -1;
    if (i < 0) return false;
    out = e->values[static_cast<std::size_t>(i)];
    return true;
}

bsx_result SettingsStore::on_change(bsx_plugin* plugin, bsx_setting_changed_fn fn, void* user) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto* e = entry(plugin);
    if (!e) return plugin ? BSX_E_NOT_FOUND : BSX_E_ARGS;
    e->fn = fn; e->user = user;
    ++revision_; // the page says whether changes apply at once
    return BSX_OK;
}
bsx_result SettingsStore::get_number(bsx_plugin* plugin, const char* section, const char* key, double* out) {
    std::string text;
    if (!plugin || !out) return BSX_E_ARGS;
    if (!value(plugin, section, key, text) || !plugin_settings::number(text, *out)) return BSX_E_NOT_FOUND;
    return BSX_OK;
}
bsx_result SettingsStore::get_hotkey(bsx_plugin* plugin, const char* section, const char* key,
                                     std::uint32_t* vk, std::uint32_t* mods) {
    if (!plugin || !vk || !mods) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* e = entry(plugin);
    const int i = e ? index(*e, section, key) : -1;
    if (i < 0 || e->page.items[static_cast<std::size_t>(i)].type != BSX_SETTING_HOTKEY) return BSX_E_NOT_FOUND;
    lua::KeyChord chord;
    (void)lua::parse_hotkey(e->values[static_cast<std::size_t>(i)], chord);
    *vk = chord.key; *mods = chord.modifiers;
    return BSX_OK;
}
bsx_result SettingsStore::get_color(bsx_plugin* plugin, const char* section, const char* key, float out[4]) {
    std::string text;
    if (!plugin || !out) return BSX_E_ARGS;
    if (!value(plugin, section, key, text) || text.size() != 9 || text[0] != '#') return BSX_E_NOT_FOUND;
    std::uint32_t rgba = 0;
    const auto r = std::from_chars(text.data() + 1, text.data() + 9, rgba, 16);
    if (r.ec != std::errc{} || r.ptr != text.data() + 9) return BSX_E_NOT_FOUND;
    for (int i = 0; i < 4; ++i) out[i] = static_cast<float>((rgba >> (24 - 8 * i)) & 255u) / 255.0f;
    return BSX_OK;
}

bool SettingsStore::store(Entry& e, std::size_t item, std::string value, bool notify) {
    if (e.values[item] == value) return false;
    e.values[item] = std::move(value);
    e.dirty[item] = 1;
    if (notify && e.fn) e.notify[item] = 1;
    ++revision_;
    unsaved_ = true;
    if (!writer_.joinable() && !stopping_) writer_ = std::thread([this] { write_loop(); });
    wake_.notify_all();
    return true;
}

// Hands the marked changes to the plugin on the next FRAME; one call is queued at a time.
void SettingsStore::deliver(Entry* e, std::unique_lock<std::mutex>& lock) {
    if (!e->fn || e->queued || std::count(e->notify.begin(), e->notify.end(), 1) == 0) return;
    e->queued = true;
    lock.unlock(); // defer takes the loader's lock
    const auto result = defer_(e->plugin, delivered, e);
    lock.lock();
    if (result != BSX_OK) e->queued = false;
}
void SettingsStore::delivered(void* user) {
    auto& e = *static_cast<Entry*>(user);
    auto& store = *e.store;
    struct Change { std::string section, key, value; };
    std::vector<Change> changes;
    bsx_setting_changed_fn fn; void* fn_user;
    {
        std::lock_guard<std::mutex> lock(store.mutex_);
        e.queued = false;
        fn = e.fn; fn_user = e.user;
        for (std::size_t i = 0; i < e.notify.size(); ++i) {
            if (!e.notify[i]) continue;
            e.notify[i] = 0;
            changes.push_back({e.page.items[i].section, e.page.items[i].key, e.values[i]});
        }
    }
    if (fn) for (const auto& c : changes) fn(c.section.c_str(), c.key.c_str(), c.value.c_str(), fn_user);
}

bsx_result SettingsStore::set(bsx_plugin* plugin, const char* section, const char* key, const char* value) {
    if (!plugin || !key || !value) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    auto* e = entry(plugin);
    const int i = e ? index(*e, section, key) : -1;
    if (i < 0) return BSX_E_NOT_FOUND;
    auto checked = plugin_settings::check(e->page.items[static_cast<std::size_t>(i)], value);
    if (!checked) return BSX_E_ARGS;
    store(*e, static_cast<std::size_t>(i), std::move(*checked), false);
    return BSX_OK;
}
bsx_result SettingsStore::change(const char* file, const char* section, const char* key, const char* value) {
    if (!file || !key || !value) return BSX_E_ARGS;
    std::unique_lock<std::mutex> lock(mutex_);
    auto* e = shown(file);
    const int i = e ? index(*e, section, key) : -1;
    if (i < 0) return BSX_E_NOT_FOUND;
    auto checked = plugin_settings::check(e->page.items[static_cast<std::size_t>(i)], value);
    if (!checked) return BSX_E_ARGS;
    if (store(*e, static_cast<std::size_t>(i), std::move(*checked), true)) deliver(e, lock);
    return BSX_OK;
}
bsx_result SettingsStore::reset(const char* file) {
    if (!file) return BSX_E_ARGS;
    std::unique_lock<std::mutex> lock(mutex_);
    auto* e = shown(file);
    if (!e) return BSX_E_NOT_FOUND;
    bool changed = false;
    for (std::size_t i = 0; i < e->values.size(); ++i)
        if (e->page.items[i].stored()) changed |= store(*e, i, e->page.items[i].fallback, true);
    if (changed) deliver(e, lock);
    return BSX_OK;
}

std::uint64_t SettingsStore::revision() {
    std::lock_guard<std::mutex> lock(mutex_);
    return revision_;
}
std::uint32_t SettingsStore::page_count() {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<std::uint32_t>(std::count_if(entries_.begin(), entries_.end(), [](const Entry& e) { return e.shown; }));
}
bsx_result SettingsStore::page_at(std::uint32_t page, bsx_settings_page_v1* out) {
    if (!out) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* e = shown(page);
    if (!e) return BSX_E_NOT_FOUND;
    *out = {};
    copy(out->file, e->plugin->file);
    copy(out->name, e->plugin->name);
    copy(out->title, e->page.title.empty() ? e->plugin->name : e->page.title);
    copy(out->error, e->error);
    out->item_count = static_cast<std::uint32_t>(e->page.items.size());
    out->live = e->fn ? 1 : 0;
    return BSX_OK;
}
bsx_result SettingsStore::item_at(std::uint32_t page, std::uint32_t item, bsx_settings_item_v1* out) {
    if (!out) return BSX_E_ARGS;
    std::lock_guard<std::mutex> lock(mutex_);
    const auto* e = shown(page);
    if (!e || item >= e->page.items.size()) return BSX_E_NOT_FOUND;
    const auto& from = e->page.items[item];
    *out = {};
    out->type = from.type; out->open = from.open ? 1 : 0;
    out->min_value = from.min; out->max_value = from.max; out->step = from.step;
    out->choice_count = static_cast<std::uint32_t>(from.choices.size());
    copy(out->label, from.label);
    copy(out->section, from.section);
    copy(out->key, from.key);
    copy(out->value, e->values[item]);
    copy(out->default_value, from.fallback);
    std::size_t at = 0; // the description's limit leaves room for both final NULs
    for (const auto& choice : from.choices) {
        std::memcpy(out->choices + at, choice.c_str(), choice.size() + 1);
        at += choice.size() + 1;
    }
    return BSX_OK;
}

void SettingsStore::write_loop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return unsaved_ || stopping_; });
        if (!unsaved_) return;
        unsaved_ = false;
        for (auto& e : entries_) { // only prepare() adds entries, and a deque keeps their addresses
            std::vector<std::pair<std::size_t, std::string>> values;
            for (std::size_t i = 0; i < e.dirty.size(); ++i)
                if (e.dirty[i]) { values.emplace_back(i, e.values[i]); e.dirty[i] = 0; }
            if (values.empty()) continue;
            lock.unlock();
            std::string error;
            try { error = save(e, values); }
            catch (const std::exception& ex) { error = ex.what(); }
            catch (...) { error = "unexpected error"; }
            if (!error.empty()) log_(BSX_LOG_WARN, e.plugin->file + ".ini was not saved: " + error);
            lock.lock();
            if (!error.empty()) for (const auto& v : values) e.dirty[v.first] = 1; // with the next change
            if (e.error != error) { e.error = error; ++revision_; }
        }
        if (!stopping_) wake_.wait_for(lock, kSaveInterval, [&] { return stopping_; });
    }
}

std::string SettingsStore::save(const Entry& e, const std::vector<std::pair<std::size_t, std::string>>& values) const {
    auto path = e.plugin->path;
    path += ".ini";
    std::string bytes;
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        const auto size = std::filesystem::file_size(path, ec);
        if (ec || size > 65536) return "it is unreadable or larger than 65536 bytes";
        std::ifstream in(path, std::ios::binary);
        bytes.resize(static_cast<std::size_t>(size));
        if (!in || (size && !in.read(bytes.data(), static_cast<std::streamsize>(size)))) return "it cannot be read";
        if (bytes.compare(0, 2, "\xFF\xFE") == 0 || bytes.compare(0, 2, "\xFE\xFF") == 0)
            return "it is UTF-16; save it as UTF-8 first";
    } else if (ec) return "it cannot be read";
    for (const auto& [i, value] : values)
        bytes = ini_edit::update_ini_entry(bytes, e.page.items[i].section, e.page.items[i].key, value);
    if (bytes.size() > 65536) return "it would be larger than 65536 bytes";
    std::string error;
    if (!atomic_write(path, bytes, e.plugin->file + ".ini", error)) return error;
    return {};
}
} // namespace bsx
