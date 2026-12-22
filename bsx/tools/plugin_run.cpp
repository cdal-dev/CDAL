// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// bsx-plugin-run: runs C and C++ BSX plugins without the game, so an author can see a plugin load,
// get its events, keys, settings and save data, and check what it does with test files.
//
//   bsx-plugin-run <plugin.dll | plugins folder>... [tests.test ...] [options]
//
// This is BSX's own loader (src/loader.cpp), not a copy of it: load order, version rules, settings,
// hotkeys, services, the log and, on Windows, co-save are the code players run. Only the game is
// missing, so this file sends the events the game hooks would send. Each case runs in its own
// process with a copy of the plugins, so nothing carries over and a crash is one failed case.
// Exit code: 0 when everything passed, 1 otherwise, 2 for a bad command line or test file.
// bsx/PLUGIN_TESTS.md is the guide.
#include "../src/ini_edit.hpp"
#include "../src/loader.hpp"
#include "../src/settings_store.hpp"
#include "../lua/hotkey.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <type_traits>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <process.h>
#include "../src/cosave.hpp"
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {
#if defined(_WIN32)
constexpr const char* kPluginExtension = ".dll";
#else
constexpr const char* kPluginExtension = ".so";
#endif
constexpr std::uint64_t kSaveKey = 0x7FFFFFFFFFFFFFFFull; // what the game passes for a local save
constexpr std::uint32_t kDefaultSlot = 100;

// --- The events a test can send ---------------------------------------------------------------

struct Field { const char* name; std::size_t offset, size; bool is_signed, text; };
struct Event { const char* name; std::uint32_t id; std::size_t size; std::vector<Field> fields; };

template <class T>
Field field(const char* name, std::size_t offset) {
    using Value = std::remove_extent_t<T>;
    return {name, offset, sizeof(T), std::is_integral_v<Value> && std::is_signed_v<Value>, std::is_array_v<T>};
}
#define F(type, name) field<decltype(type::name)>(#name, offsetof(type, name))

// Every event of bsx.h with every field; python/tests/test_bsx_plugin_run.py compares the two.
const std::vector<Event>& events() {
    static const std::vector<Event> list{
        {"SAVE_LOAD", BSX_EVENT_SAVE_LOAD, sizeof(bsx_save_load_event),
         {F(bsx_save_load_event, key), F(bsx_save_load_event, argument), F(bsx_save_load_event, flags)}},
        {"EQUIP", BSX_EVENT_EQUIP, sizeof(bsx_equip_event),
         {F(bsx_equip_event, equipment), F(bsx_equip_event, bucket), F(bsx_equip_event, index), F(bsx_equip_event, tag)}},
        {"UNEQUIP", BSX_EVENT_UNEQUIP, sizeof(bsx_equip_event),
         {F(bsx_equip_event, equipment), F(bsx_equip_event, bucket), F(bsx_equip_event, index), F(bsx_equip_event, tag)}},
        {"SAVE_LOADED", BSX_EVENT_SAVE_LOADED, sizeof(bsx_save_loaded_event),
         {F(bsx_save_loaded_event, argument), F(bsx_save_loaded_event, generation), F(bsx_save_loaded_event, key),
          F(bsx_save_loaded_event, actor)}},
        {"EQUIP_APPLIED", BSX_EVENT_EQUIP_APPLIED, sizeof(bsx_equipment_applied_event),
         {F(bsx_equipment_applied_event, cause), F(bsx_equipment_applied_event, generation),
          F(bsx_equipment_applied_event, actor), F(bsx_equipment_applied_event, equipment),
          F(bsx_equipment_applied_event, tag), F(bsx_equipment_applied_event, row),
          F(bsx_equipment_applied_event, reserved), F(bsx_equipment_applied_event, item_word0),
          F(bsx_equipment_applied_event, count), F(bsx_equipment_applied_event, player_flags)}},
        {"UNEQUIP_APPLIED", BSX_EVENT_UNEQUIP_APPLIED, sizeof(bsx_equipment_applied_event),
         {F(bsx_equipment_applied_event, cause), F(bsx_equipment_applied_event, generation),
          F(bsx_equipment_applied_event, actor), F(bsx_equipment_applied_event, equipment),
          F(bsx_equipment_applied_event, tag), F(bsx_equipment_applied_event, row),
          F(bsx_equipment_applied_event, reserved), F(bsx_equipment_applied_event, item_word0),
          F(bsx_equipment_applied_event, count), F(bsx_equipment_applied_event, player_flags)}},
        {"WORLD_READY", BSX_EVENT_WORLD_READY, sizeof(bsx_world_ready_event),
         {F(bsx_world_ready_event, generation), F(bsx_world_ready_event, actor),
          F(bsx_world_ready_event, requested_stage), F(bsx_world_ready_event, follows_save)}},
        {"TITLE_SCREEN", BSX_EVENT_TITLE_SCREEN, sizeof(bsx_title_screen_event), {F(bsx_title_screen_event, root)}},
        {"LOAD_REQUEST", BSX_EVENT_LOAD_REQUEST, sizeof(bsx_load_request_event),
         {F(bsx_load_request_event, manager), F(bsx_load_request_event, requested_stage),
          F(bsx_load_request_event, previous_stage)}},
        {"WEAPON_SWAP", BSX_EVENT_WEAPON_SWAP, sizeof(bsx_weapon_swap_event),
         {F(bsx_weapon_swap_event, equipment), F(bsx_weapon_swap_event, slot), F(bsx_weapon_swap_event, slot2)}},
        {"QUICK_SLOT_USE", BSX_EVENT_QUICK_SLOT_USE, sizeof(bsx_quick_slot_use_event),
         {F(bsx_quick_slot_use_event, holder), F(bsx_quick_slot_use_event, actor), F(bsx_quick_slot_use_event, storage),
          F(bsx_quick_slot_use_event, index), F(bsx_quick_slot_use_event, use_parameter),
          F(bsx_quick_slot_use_event, amount)}},
        {"MOVIE", BSX_EVENT_MOVIE, sizeof(bsx_movie_event),
         {F(bsx_movie_event, movie), F(bsx_movie_event, path_truncated), F(bsx_movie_event, path)}},
        {"BATTLE_STATE", BSX_EVENT_BATTLE_STATE, sizeof(bsx_battle_state_event),
         {F(bsx_battle_state_event, hud), F(bsx_battle_state_event, in_battle)}},
        {"STAT_CHANGE", BSX_EVENT_STAT_CHANGE, sizeof(bsx_stat_change_event),
         {F(bsx_stat_change_event, source_kind), F(bsx_stat_change_event, stat_container),
          F(bsx_stat_change_event, stat_id), F(bsx_stat_change_event, delta), F(bsx_stat_change_event, source_raw),
          F(bsx_stat_change_event, source_actor)}},
        {"SAVE_LOAD_AFTER", BSX_EVENT_SAVE_LOAD_AFTER, sizeof(bsx_save_load_after_event),
         {F(bsx_save_load_after_event, key), F(bsx_save_load_after_event, argument), F(bsx_save_load_after_event, flags),
          F(bsx_save_load_after_event, native_result), F(bsx_save_load_after_event, result)}},
        {"EQUIP_AFTER", BSX_EVENT_EQUIP_AFTER, sizeof(bsx_equip_after_event),
         {F(bsx_equip_after_event, equipment), F(bsx_equip_after_event, bucket), F(bsx_equip_after_event, index),
          F(bsx_equip_after_event, tag), F(bsx_equip_after_event, native_result), F(bsx_equip_after_event, result)}},
        {"UNEQUIP_AFTER", BSX_EVENT_UNEQUIP_AFTER, sizeof(bsx_unequip_after_event),
         {F(bsx_unequip_after_event, equipment), F(bsx_unequip_after_event, bucket), F(bsx_unequip_after_event, index),
          F(bsx_unequip_after_event, tag), F(bsx_unequip_after_event, native_result),
          F(bsx_unequip_after_event, result)}},
        {"LOAD_REQUEST_AFTER", BSX_EVENT_LOAD_REQUEST_AFTER, sizeof(bsx_load_request_after_event),
         {F(bsx_load_request_after_event, manager), F(bsx_load_request_after_event, requested_stage),
          F(bsx_load_request_after_event, previous_stage), F(bsx_load_request_after_event, current_stage)}},
        {"WEAPON_SWAP_AFTER", BSX_EVENT_WEAPON_SWAP_AFTER, sizeof(bsx_weapon_swap_after_event),
         {F(bsx_weapon_swap_after_event, equipment), F(bsx_weapon_swap_after_event, slot),
          F(bsx_weapon_swap_after_event, slot2), F(bsx_weapon_swap_after_event, native_result),
          F(bsx_weapon_swap_after_event, result)}},
        {"QUICK_SLOT_USE_AFTER", BSX_EVENT_QUICK_SLOT_USE_AFTER, sizeof(bsx_quick_slot_use_after_event),
         {F(bsx_quick_slot_use_after_event, holder), F(bsx_quick_slot_use_after_event, actor),
          F(bsx_quick_slot_use_after_event, storage), F(bsx_quick_slot_use_after_event, index),
          F(bsx_quick_slot_use_after_event, use_parameter), F(bsx_quick_slot_use_after_event, amount),
          F(bsx_quick_slot_use_after_event, native_result), F(bsx_quick_slot_use_after_event, result)}},
        {"MOVIE_AFTER", BSX_EVENT_MOVIE_AFTER, sizeof(bsx_movie_after_event),
         {F(bsx_movie_after_event, movie), F(bsx_movie_after_event, path_truncated), F(bsx_movie_after_event, path),
          F(bsx_movie_after_event, result)}},
        {"BATTLE_STATE_AFTER", BSX_EVENT_BATTLE_STATE_AFTER, sizeof(bsx_battle_state_after_event),
         {F(bsx_battle_state_after_event, hud), F(bsx_battle_state_after_event, in_battle)}},
        {"HIT", BSX_EVENT_HIT, sizeof(bsx_hit_event),
         {F(bsx_hit_event, attacker_key), F(bsx_hit_event, target_key), F(bsx_hit_event, skill_key),
          F(bsx_hit_event, sequence), F(bsx_hit_event, generation), F(bsx_hit_event, producer_thread)}},
        {"DEATH", BSX_EVENT_DEATH, sizeof(bsx_death_event),
         {F(bsx_death_event, actor_key), F(bsx_death_event, source_key), F(bsx_death_event, sequence),
          F(bsx_death_event, generation), F(bsx_death_event, producer_thread)}},
        {"REVIVE", BSX_EVENT_REVIVE, sizeof(bsx_revive_event),
         {F(bsx_revive_event, actor_key), F(bsx_revive_event, sequence), F(bsx_revive_event, generation),
          F(bsx_revive_event, producer_thread)}},
    };
    return list;
}
#undef F

// Events with their own command, or that only BSX sends. A test can still switch FRAME and KEY off.
const std::map<std::string, std::pair<std::uint32_t, const char*>>& other_events() {
    static const std::map<std::string, std::pair<std::uint32_t, const char*>> list{
        {"PLUGINS_LOADED", {BSX_EVENT_PLUGINS_LOADED, "BSX sends PLUGINS_LOADED by itself"}},
        {"FRAME", {BSX_EVENT_FRAME, "use: frames <count>"}},
        {"KEY", {BSX_EVENT_KEY, "use: press <key>"}},
    };
    return list;
}
const Event* find_event(const std::string& name) {
    for (const auto& e : events()) if (name == e.name) return &e;
    return nullptr;
}
std::uint32_t event_id(const std::string& name) {
    if (const auto* e = find_event(name)) return e->id;
    const auto it = other_events().find(name);
    return it == other_events().end() ? 0 : it->second.first;
}

// --- Reading a test file ----------------------------------------------------------------------

struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

std::string trim(const std::string& s) { return bsx::settings::trim(s); }

// Words, with "quoted text" as one word. Inside quotes, \" and \\ stand for " and \.
std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (true) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        if (i >= line.size() || line[i] == '#') return out;
        std::string word;
        bool quoted = false;
        for (; i < line.size() && (quoted || (line[i] != ' ' && line[i] != '\t')); ++i) {
            if (line[i] == '"') quoted = !quoted;
            else if (quoted && line[i] == '\\' && i + 1 < line.size() && (line[i + 1] == '"' || line[i + 1] == '\\')) word += line[++i];
            else word += line[i];
        }
        if (quoted) throw Error("a \" is missing");
        out.push_back(word);
    }
}
long long number(const std::string& text, long long low, long long high, const char* what) {
    char* end = nullptr;
    const long long n = std::strtoll(text.c_str(), &end, 0);
    if (text.empty() || *end || n < low || n > high)
        throw Error(std::string(what) + " must be a number " + std::to_string(low) + ".." + std::to_string(high));
    return n;
}

struct Step { int line; std::vector<std::string> words; };
struct Case { std::string name; int line; std::vector<Step> setup, steps; };
struct Setting { std::string section, key, value; };

Setting setting(const std::string& text) {
    const auto eq = text.find('=');
    const auto slash = text.rfind('/', eq);
    if (eq == text.npos || slash == text.npos || slash + 1 >= eq) throw Error("write a setting as Section/Key=value");
    return {trim(text.substr(0, slash)), trim(text.substr(slash + 1, eq - slash - 1)), trim(text.substr(eq + 1))};
}

const std::set<std::string> kSetup{"on", "off", "set", "assume_ids"};

// Finds a mistake in a line before anything runs.
void check_step(const std::vector<std::string>& w) {
    const auto need = [&](bool ok, const char* form) { if (!ok) throw Error(std::string("write it as: ") + form); };
    const auto& c = w[0];
    if (c == "on") { need(w.size() == 2 && w[1] == "CoSave", "on CoSave"); }
    else if (c == "off") {
        need(w.size() > 1, "off <event> ...");
        for (std::size_t i = 1; i < w.size(); ++i)
            if (!event_id(w[i]) || w[i] == "PLUGINS_LOADED") throw Error("there is no event " + w[i] + " to switch off");
    } else if (c == "set" || c == "change") { need(w.size() == 2, (c + " Section/Key=value").c_str()); setting(w[1]); }
    else if (c == "assume_ids" || c == "start") need(w.size() == 1, c.c_str());
    else if (c == "plugin") need(w.size() == 2, "plugin <file name>");
    else if (c == "frames") { need(w.size() == 2, "frames <count>"); number(w[1], 1, 1000000, "the count"); }
    else if (c == "wait") { need(w.size() == 2, "wait <milliseconds>"); number(w[1], 1, 600000, "the time"); }
    else if (c == "press") {
        need(w.size() == 2, "press <key>");
        bsx::lua::KeyChord chord;
        if (!bsx::lua::parse_hotkey(w[1], chord)) throw Error("no such key: " + w[1] + " (write it like F8 or Ctrl+Shift+T)");
    } else if (c == "send") {
        need(w.size() > 1, "send <event> [field=value ...]");
        const auto* e = find_event(w[1]);
        if (!e) {
            const auto it = other_events().find(w[1]);
            throw Error(it != other_events().end() ? it->second.second : "there is no event " + w[1]);
        }
        for (std::size_t i = 2; i < w.size(); ++i) {
            const auto eq = w[i].find('=');
            const auto name = w[i].substr(0, eq);
            const auto f = std::find_if(e->fields.begin(), e->fields.end(), [&](const Field& x) { return name == x.name; });
            if (eq == name.npos || f == e->fields.end()) {
                std::string all;
                for (const auto& x : e->fields) all += (all.empty() ? "" : ", ") + std::string(x.name);
                throw Error(std::string(e->name) + " has the fields " + all + "; write them as field=value");
            }
        }
    } else if (c == "load_game" || c == "save_game") need(w.size() <= 2, (c + " [slot]").c_str());
    else if (c == "expect") {
        const bool no = w.size() > 1 && w[1] == "no";
        const std::size_t at = no ? 2 : 1;
        const auto what = w.size() > at ? w[at] : "";
        if (what == "log" || what == "service") need(w.size() == at + 2 && !w[at + 1].empty(),
                                                     what == "log" ? "expect [no] log \"text\"" : "expect [no] service <name>");
        else if (!no && what == "status") need(w.size() == 3, "expect status \"text\"");
        else if (!no && what == "setting") { need(w.size() == 3, "expect setting Section/Key=value"); setting(w[2]); }
        else if (!no && what == "state") need((w.size() == 3 || w.size() == 4) && (w[2] == "loaded" || w[2] == "disabled" || w[2] == "failed"),
                                              "expect state loaded|disabled|failed [\"reason\"]");
        else throw Error("expect takes log, status, state, setting or service (and no log, no service)");
    } else throw Error("there is no command " + c);
}

std::vector<Case> read_tests(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw Error(path.u8string() + ": can't be read");
    std::vector<Case> cases;
    std::vector<Step> shared;
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (number == 1 && line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        try {
            if (const auto text = trim(line); text.compare(0, 5, "case ") == 0) {
                cases.push_back({trim(text.substr(5)), number, shared, {}});
                continue;
            }
            auto w = words(line);
            if (w.empty()) continue;
            check_step(w);
            const bool setup = kSetup.count(w[0]) != 0;
            if (cases.empty()) {
                if (!setup) throw Error("write \"case <name>\" before the first " + w[0]);
                shared.push_back({number, std::move(w)});
            } else if (setup) {
                if (!cases.back().steps.empty()) throw Error(w[0] + " goes at the start of a case, before the plugin loads");
                cases.back().setup.push_back({number, std::move(w)});
            } else cases.back().steps.push_back({number, std::move(w)});
        } catch (const Error& e) {
            throw Error(path.u8string() + ":" + std::to_string(number) + ": " + e.what());
        }
    }
    if (cases.empty()) throw Error(path.u8string() + ": has no case");
    return cases;
}

// --- One run ------------------------------------------------------------------------------------

struct Failed : std::runtime_error { using std::runtime_error::runtime_error; };

class Run {
public:
    explicit Run(fs::path root) : root_(std::move(root)) {}

    void setup(const std::vector<std::string>& w) {
        if (w[0] == "on") cosave_ = true;
        else if (w[0] == "off") for (std::size_t i = 1; i < w.size(); ++i) off_.insert(event_id(w[i]));
        else if (w[0] == "assume_ids") assume_ids_ = true;
        else sets_.push_back(setting(w[1]));
    }

    void start() {
        if (loader_) return;
        bsx::Config config;
        config.plugin_dir = root_ / "BSX" / "plugins";
        config.log_path = root_ / "BSX" / "bsx.log";
        config.cdal_error = "there is no game here; assume_ids loads the plugin anyway";
        config.assume_ids = assume_ids_;
        config.keys = !off_.count(BSX_EVENT_KEY);
        config.early_events = {BSX_EVENT_SAVE_LOAD};
        config.locale_use_default_option_file = false;
        config.enable_event = [this](std::uint32_t event) {
            return off_.count(event) ? std::string("switched off for this run") : std::string();
        };
        if (!sets_.empty()) {
            const auto file = first_plugin(config.plugin_dir);
            const auto path = config.plugin_dir / fs::u8path(file + ".ini");
            std::ifstream in(path, std::ios::binary);
            std::string text{std::istreambuf_iterator<char>(in), {}};
            in.close();
            for (const auto& s : sets_) text = bsx::ini_edit::update_ini_entry(text, s.section, s.key, s.value);
            std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        }
        loader_ = std::make_unique<bsx::Loader>(std::move(config));
        if (cosave_) start_cosave();
        loader_->run();
        if (loader_->plugin_count()) plugin_ = status(0).file;
    }

    // Leaves the place in the test file and the log on disk, for run_all() if the next step ends the process.
    void at(const std::string& place) {
        if (loader_) loader_->flush_log();
        std::ofstream(root_ / "at.txt", std::ios::binary | std::ios::trunc) << place;
    }

    void step(const std::vector<std::string>& w) {
        start();
        const auto& c = w[0];
        if (c == "start") return;
        if (c == "plugin") { plugin_ = w[1]; (void)selected(); }
        else if (c == "frames") for (auto n = number(w[1], 1, 1000000, "the count"); n > 0; --n) frame();
        else if (c == "wait") wait(static_cast<int>(number(w[1], 1, 600000, "the time")));
        else if (c == "press") press(w[1]);
        else if (c == "change") change(setting(w[1]));
        else if (c == "send") send(w);
        else if (c == "load_game") load_game(slot(w));
        else if (c == "save_game") save_game(slot(w));
        else expect(w);
    }

    void frame() {
        if (off_.count(BSX_EVENT_FRAME)) return;
        const bsx_frame_event e{sizeof e, ++frames_};
        loader_->send(BSX_EVENT_FRAME, &e);
    }
    void wait(int ms) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        do {
            frame();
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
        } while (std::chrono::steady_clock::now() < end);
    }

    // SAVE_LOAD, then what a finished load brings: SAVE_LOADED and WORLD_READY.
    void load_game(std::uint32_t slot) {
        ++generation_;
        const bsx_save_load_event begin{sizeof begin, kSaveKey, slot, 0};
        const bsx_save_load_after_event after{sizeof after, kSaveKey, slot, 0, nullptr, 0};
        const bsx_save_loaded_event loaded{sizeof loaded, slot, generation_, kSaveKey, nullptr};
        const bsx_world_ready_event ready{sizeof ready, generation_, nullptr, 0, 1};
#if defined(_WIN32)
        auto* co = loader_->cosave();
#endif
        emit(BSX_EVENT_SAVE_LOAD, &begin);
#if defined(_WIN32)
        if (co) {
            const auto token = co->begin_load(slot);
            const auto target = save_files(slot, false);
            co->queued_load(token, slot, kSaveKey);
            co->load_return(token, true);
            const auto read = co->reading(target).first;
            co->read_result(read, 3, true);
            co->wait_idle();
        }
#endif
        emit(BSX_EVENT_SAVE_LOAD_AFTER, &after);
        frame();
        emit(BSX_EVENT_SAVE_LOADED, &loaded);
        frame();
        emit(BSX_EVENT_WORLD_READY, &ready);
        frame();
    }
    void save_game(std::uint32_t slot) {
        (void)slot;
        if (!cosave_) throw Failed("a plugin only notices a save through CoSave: write \"on CoSave\" at the start of the case");
#if defined(_WIN32)
        auto& co = *loader_->cosave();
        const auto target = save_files(slot, true);
        bsx::CoSave::Write write;
        write.slot = slot;
        co.begin_write(write);
        co.target(write, target);
        co.publish(write);
        co.finish(write, true);
        co.wait_idle();
        frame();
#endif
    }

    // Lines BSX logged as errors that no expect asked for.
    std::string unexpected() {
        read_log();
        for (std::size_t i = 0; i < log_.size(); ++i)
            if (log_[i].compare(0, 5, "error") == 0 && !matched_.count(i)) return "an error in the log: " + log_[i];
        if (!state_checked_)
            for (std::uint32_t i = 0; i < loader_->plugin_count(); ++i)
                if (const auto s = status(i); s.state != BSX_PLUGIN_LOADED)
                    return s.file + " did not load: " + s.reason + " (write an \"expect state\" if that is right)";
        return {};
    }
    // The log since the last call, for a live run.
    void print_new_log() {
        read_log();
        for (; printed_ < log_.size(); ++printed_) std::printf("%s\n", log_[printed_].c_str());
        std::fflush(stdout);
    }
    std::string log_after_match() {
        read_log();
        std::string out;
        const auto from = (std::max)(next_, log_.size() > 20 ? log_.size() - 20 : std::size_t{0});
        for (auto i = from; i < log_.size(); ++i) out += "\n        " + log_[i];
        return out.empty() ? " nothing" : out;
    }
    bool summary() {
        bool all = true;
        for (std::uint32_t i = 0; i < loader_->plugin_count(); ++i) {
            const auto s = status(i);
            static constexpr const char* names[] = {"loaded", "disabled", "failed"};
            std::printf("%s: %s%s%s\n", s.file.c_str(), names[s.state], s.reason.empty() ? "" : ": ", s.reason.c_str());
            all &= s.state == BSX_PLUGIN_LOADED;
        }
        return all && loader_->plugin_count();
    }

private:
    struct Status { std::string file, reason, text; bsx_plugin_state state; };

    static std::string first_plugin(const fs::path& folder) {
        std::vector<std::string> files;
        for (const auto& e : fs::directory_iterator(folder))
            if (e.path().extension() == kPluginExtension) files.push_back(e.path().filename().u8string());
        if (files.empty()) throw Failed("no plugin to set anything for");
        return *std::min_element(files.begin(), files.end());
    }
    static std::uint32_t slot(const std::vector<std::string>& w) {
        const auto n = w.size() > 1 ? number(w[1], 0, 207, "the slot") : kDefaultSlot;
        return static_cast<std::uint32_t>(n);
    }
    Status status(std::uint32_t index) {
        bsx_plugin_status s{};
        s.struct_size = sizeof s;
        bsx_status_row_v1 row{};
        if (loader_->plugin_at(index, &s) != BSX_OK || loader_->status_at(index, &row) != BSX_OK) throw Failed("no plugin found");
        return {s.file, s.reason, row.status, s.state};
    }
    Status selected() {
        for (std::uint32_t i = 0; i < loader_->plugin_count(); ++i)
            if (auto s = status(i); s.file == plugin_) return s;
        throw Failed("there is no plugin file " + plugin_);
    }

    void start_cosave() {
#if defined(_WIN32)
        for (const std::uint32_t event : {std::uint32_t{BSX_EVENT_WORLD_READY}, std::uint32_t{BSX_EVENT_FRAME}})
            if (off_.count(event)) throw Failed("CoSave needs WORLD_READY and FRAME");
        auto& host = *loader_;
        bsx::CoSave::Options options;
        options.root = root_ / "BSX" / "cosave";
        options.log = [&host](const std::string& s) { host.log(nullptr, BSX_LOG_INFO, s); };
        options.owner = [&host](bsx_plugin* p) { return host.cosave_owner(p); };
        options.alive = [](bsx_plugin* p) { return p && p->ready.load() && !p->callbacks_off.load(); };
        options.loading = [](bsx_plugin* p) { return p && !p->ready.load() && !p->callbacks_off.load(); };
        options.invoke = [&host](bsx_plugin* p, void (*fn)(void*), void* u) { return host.call_cosave(p, fn, u); };
        host.set_cosave(std::make_unique<bsx::CoSave>(std::move(options)));
#else
        throw Failed("CoSave runs on Windows only");
#endif
    }
#if defined(_WIN32)
    // The two files the game keeps for a slot. Saving gives them new bytes, as the game does.
    bsx::cosave::Target save_files(std::uint32_t slot, bool write) {
        if (!bsx::cosave::valid_slot(slot)) throw Failed("the game has no save slot " + std::to_string(slot));
        bsx::cosave::Target target{"1", slot, root_ / "game" / "save" / "1" / ("slot" + std::to_string(slot))};
        fs::create_directories(target.directory);
        for (const char* name : {"save.save", "lobby.save"}) {
            if (!write && fs::exists(target.directory / name)) continue;
            std::string bytes = std::string("SAVE\x02\0\x80\0", 8) + "test save " + std::to_string(++saves_);
            bytes.resize(160);
            std::ofstream(target.directory / name, std::ios::binary | std::ios::trunc) << bytes;
        }
        return target;
    }
#endif

    void emit(std::uint32_t event, const void* data) { if (!off_.count(event)) loader_->send(event, data); }

    void send(const std::vector<std::string>& w) {
        const auto& e = *find_event(w[1]);
        if (off_.count(e.id)) throw Failed(w[1] + " is off in this case");
        std::vector<std::uint64_t> storage((e.size + 7) / 8);
        auto* bytes = reinterpret_cast<unsigned char*>(storage.data());
        const auto size = static_cast<std::uint32_t>(e.size);
        std::memcpy(bytes, &size, sizeof size); // struct_size is the first field of every payload
        const auto put = [&](const Field& f, const std::string& text) {
            if (f.text) {
                if (text.size() >= f.size) throw Failed(std::string(f.name) + " is longer than " + std::to_string(f.size - 1) + " bytes");
                std::memcpy(bytes + f.offset, text.c_str(), text.size() + 1);
                return;
            }
            const auto bits = f.size * 8;
            char* end = nullptr;
            unsigned long long value = 0;
            bool fits = !text.empty();
            if (f.is_signed) {
                const long long n = std::strtoll(text.c_str(), &end, 0);
                if (bits < 64) fits &= n >= -(1ll << (bits - 1)) && n < (1ll << (bits - 1));
                value = static_cast<unsigned long long>(n);
            } else {
                value = std::strtoull(text.c_str(), &end, 0);
                fits &= text[0] != '-' && (bits == 64 || value < (1ull << bits));
            }
            if (!fits || *end) throw Failed(std::string(f.name) + " can't hold " + text);
            std::memcpy(bytes + f.offset, &value, f.size); // Windows x64 and every test machine are little-endian
        };
        for (const auto& f : e.fields) {
            if (std::strcmp(f.name, "generation") == 0) put(f, std::to_string(generation_));
            if (std::strcmp(f.name, "sequence") == 0) put(f, std::to_string(++sequence_));
        }
        for (std::size_t i = 2; i < w.size(); ++i) {
            const auto eq = w[i].find('=');
            for (const auto& f : e.fields)
                if (w[i].compare(0, eq, f.name) == 0) put(f, w[i].substr(eq + 1));
        }
        loader_->send(e.id, bytes);
    }

    void press(const std::string& text) {
        if (off_.count(BSX_EVENT_KEY)) throw Failed("KEY is off in this case");
        bsx::lua::KeyChord chord;
        (void)bsx::lua::parse_hotkey(text, chord);
        for (const std::uint32_t message : {0x100u, 0x101u}) { // WM_KEYDOWN, WM_KEYUP
            loader_->key_observer().observe(message, chord.key, 1, chord.modifiers);
            frame();
        }
    }

    void change(const Setting& s) {
        const auto result = loader_->plugin_settings().change(plugin_.c_str(), s.section.c_str(), s.key.c_str(), s.value.c_str());
        if (result == BSX_E_NOT_FOUND) throw Failed(plugin_ + " describes no setting [" + s.section + "] " + s.key);
        if (result != BSX_OK) throw Failed("[" + s.section + "] " + s.key + " can't be " + s.value);
        frame(); // the plugin hears about it on FRAME
    }
    std::string value(const Setting& s) {
        auto& all = loader_->plugin_settings();
        for (std::uint32_t p = 0; p < all.page_count(); ++p) {
            bsx_settings_page_v1 page{};
            if (all.page_at(p, &page) != BSX_OK || plugin_ != page.file) continue;
            for (std::uint32_t i = 0; i < page.item_count; ++i) {
                bsx_settings_item_v1 item{};
                if (all.item_at(p, i, &item) == BSX_OK && item.type >= BSX_SETTING_CHECKBOX && s.section == item.section && s.key == item.key)
                    return item.value;
            }
        }
        throw Failed(plugin_ + " describes no setting [" + s.section + "] " + s.key);
    }

    void expect(const std::vector<std::string>& w) {
        const bool no = w[1] == "no";
        const auto& what = w[no ? 2 : 1];
        const auto& text = w[no ? 3 : 2];
        if (what == "log") {
            read_log();
            for (auto i = next_; i < log_.size(); ++i) {
                if (log_[i].find(text) == std::string::npos) continue;
                if (no) throw Failed("the log should not have \"" + text + "\", but has:\n        " + log_[i]);
                matched_.insert(i);
                next_ = i + 1;
                return;
            }
            if (!no) throw Failed("the log should have \"" + text + "\". Since the last match it has:" + log_after_match());
        } else if (what == "service") {
            if ((loader_->get_service(text.c_str()) != nullptr) == no)
                throw Failed("the service " + text + (no ? " should not be there" : " is missing"));
        } else if (what == "status") {
            const auto s = selected();
            if (s.text.find(text) == std::string::npos) throw Failed("the status should have \"" + text + "\", but is \"" + s.text + "\"");
        } else if (what == "setting") {
            const auto want = setting(text);
            if (const auto have = value(want); have != want.value)
                throw Failed("[" + want.section + "] " + want.key + " should be " + want.value + ", but is " + have);
        } else {
            const auto s = selected();
            static constexpr const char* names[] = {"loaded", "disabled", "failed"};
            state_checked_ = true;
            const auto have = std::string(names[s.state]) + (s.reason.empty() ? "" : ": " + s.reason);
            if (text != names[s.state] || (w.size() == 4 && s.reason.find(w[3]) == std::string::npos))
                throw Failed(plugin_ + " should be " + text + (w.size() == 4 ? ": " + w[3] : "") + ", but is " + have);
            if (s.state == BSX_PLUGIN_FAILED) // BSX logs a failed load as an error; this expect asked for it
                for (std::size_t i = 0; i < (read_log(), log_.size()); ++i)
                    if (log_[i].find(s.reason) != std::string::npos) matched_.insert(i);
        }
    }

    // Lines without the date, so they start with the level.
    void read_log() {
        loader_->flush_log();
        std::ifstream in(root_ / "BSX" / "bsx.log", std::ios::binary);
        log_.clear();
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            log_.push_back(line.size() > 24 ? line.substr(24) : line);
        }
    }

    fs::path root_;
    bool cosave_ = false, assume_ids_ = false, state_checked_ = false;
    std::set<std::uint32_t> off_;
    std::vector<Setting> sets_;
    std::unique_ptr<bsx::Loader> loader_;
    std::string plugin_; // the file the next commands are about
    std::uint64_t frames_ = 0, generation_ = 0, sequence_ = 0;
    unsigned saves_ = 0;
    std::vector<std::string> log_;
    std::size_t next_ = 0, printed_ = 0; // the line after the last match
    std::set<std::size_t> matched_;
};

// --- The command ----------------------------------------------------------------------------------

struct Options {
    std::vector<fs::path> plugins, tests;
    std::vector<std::vector<std::string>> setup;
    double seconds = 3;
    bool game = true, verbose = false;
    fs::path child; // set in the process that runs one case: its folder
    std::size_t test = 0, index = 0;
};

constexpr const char* kUsage =
    "bsx-plugin-run <plugin.dll | plugins folder>... [tests.test ...] [options]\n"
    "  --set Section/Key=value   a setting in the first plugin's INI file\n"
    "  --off EVENT               the event is unavailable, as on a build where it isn't checked\n"
    "  --cosave                  switch [BSX] CoSave on\n"
    "  --assume-ids              load plugins that list CDAL IDs (every address is still 0)\n"
    "  --seconds N               how long a run without tests lasts (default 3)\n"
    "  --no-load                 no save load in a run without tests\n"
    "  --verbose                 print the whole log of every case\n"
    "  --list-events             every event and field that send takes\n"
    "Guide: bsx/PLUGIN_TESTS.md in the CDAL SDK.\n";

int run_case(const Options& o) {
    Run run(o.child);
    if (o.tests.empty()) {
        try {
            for (const auto& s : o.setup) run.setup(s);
            run.start();
            run.print_new_log();
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(o.seconds * 1000));
            if (o.game) { run.wait((std::min)(1000, static_cast<int>(o.seconds * 500) + 1)); run.load_game(kDefaultSlot); }
            while (std::chrono::steady_clock::now() < end) { run.wait(100); run.print_new_log(); }
            run.print_new_log();
        } catch (const std::exception& e) {
            std::printf("%s\n", e.what());
            return 1;
        }
        const bool loaded = run.summary();
        const auto wrong = run.unexpected();
        return loaded && wrong.empty() ? 0 : 1;
    }
    const auto& path = o.tests[o.test];
    const auto cases = read_tests(path);
    const auto& c = cases.at(o.index);
    const auto name = path.filename().u8string();
    int line = c.line;
    try {
        for (const auto& s : o.setup) run.setup(s);
        for (const auto& s : c.setup) { line = s.line; run.setup(s.words); }
        line = c.line;
        run.at(name + ":" + std::to_string(line));
        run.start();
        for (const auto& s : c.steps) {
            line = s.line;
            run.at(name + ":" + std::to_string(line));
            try { run.step(s.words); }
            catch (const Error& e) { throw Failed(e.what()); }
        }
        if (const auto wrong = run.unexpected(); !wrong.empty()) throw Failed(wrong);
    } catch (const std::exception& e) {
        std::printf("FAIL  %s\n      %s:%d: %s\n", c.name.c_str(), name.c_str(), line, e.what());
        if (o.verbose) run.print_new_log();
        return 1;
    }
    std::printf("ok    %s\n", c.name.c_str());
    if (o.verbose) run.print_new_log();
    return 0;
}

// Runs this program again with the same arguments for one case and returns its exit code, or -1
// when it crashed.
int spawn(const std::vector<std::string>& args, std::string& crash) {
    std::fflush(stdout);
#if defined(_WIN32)
    std::wstring command;
    for (const auto& a : args) {
        auto text = fs::u8path(a).wstring();
        std::wstring quoted = L"\"";
        std::size_t slashes = 0;
        for (const auto ch : text) {
            if (ch == L'\\') { ++slashes; continue; }
            quoted.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
            slashes = 0;
            quoted += ch;
        }
        quoted.append(slashes * 2, L'\\');
        command += (command.empty() ? L"" : L" ") + quoted + L"\"";
    }
    std::wstring self(32768, L'\0');
    self.resize(::GetModuleFileNameW(nullptr, self.data(), static_cast<DWORD>(self.size())));
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(self.c_str(), command.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        crash = "could not start (Windows error " + std::to_string(::GetLastError()) + ")";
        return -1;
    }
    ::WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    ::GetExitCodeProcess(pi.hProcess, &code);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    if (code <= 1) return static_cast<int>(code);
    char text[32]; // an exception code such as 0xC0000005 in hex, an exit code as the plugin wrote it
    std::snprintf(text, sizeof text, code < 0x10000 ? "%lu" : "0x%08lX", static_cast<unsigned long>(code));
    crash = std::string("the plugin ended the process, code ") + text;
    return -1;
#else
    std::vector<char*> argv;
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    const auto pid = ::fork();
    if (pid == 0) {
        ::execv("/proc/self/exe", argv.data());
        std::_Exit(127);
    }
    int state = 0;
    if (pid < 0 || ::waitpid(pid, &state, 0) < 0) { crash = "could not start"; return -1; }
    if (WIFEXITED(state) && WEXITSTATUS(state) <= 1) return WEXITSTATUS(state);
    crash = WIFSIGNALED(state) ? "the plugin crashed, signal " + std::to_string(WTERMSIG(state))
                               : "the plugin ended the process, code " + std::to_string(WEXITSTATUS(state));
    return -1;
#endif
}

unsigned long process_id() {
#if defined(_WIN32)
    return ::GetCurrentProcessId();
#else
    return static_cast<unsigned long>(::getpid());
#endif
}

void copy_plugins(const Options& o, const fs::path& to) {
    fs::create_directories(to);
    for (const auto& p : o.plugins) {
        if (fs::is_directory(p)) { fs::copy(p, to, fs::copy_options::recursive); continue; }
        fs::copy_file(p, to / p.filename());
        // Tests start from the defaults, whatever the author has set for playing.
        auto ini = p;
        ini += ".ini";
        if (o.tests.empty() && fs::exists(ini)) fs::copy_file(ini, to / ini.filename());
    }
}

int run_all(const Options& o, const std::vector<std::string>& args) {
    std::vector<std::pair<std::size_t, std::vector<Case>>> files;
    for (std::size_t i = 0; i < o.tests.size(); ++i) files.emplace_back(i, read_tests(o.tests[i]));
    if (files.empty()) files.push_back({0, {Case{}}});
    const auto root = fs::temp_directory_path() / ("bsx-plugin-run-" + std::to_string(process_id()));
    std::size_t total = 0, passed = 0;
    for (const auto& [file, cases] : files) {
        for (std::size_t i = 0; i < cases.size(); ++i) {
            ++total;
            std::error_code ec;
            fs::remove_all(root, ec);
            copy_plugins(o, root / "BSX" / "plugins");
            auto child = args;
            child.insert(child.end(), {"--child", root.u8string(), std::to_string(file), std::to_string(i)});
            std::string crash;
            const int code = spawn(child, crash);
            if (code == 0) ++passed;
            if (code < 0) {
                std::string place;
                std::getline(std::ifstream(root / "at.txt", std::ios::binary), place);
                std::printf("FAIL  %s\n      %s%s", o.tests.empty() ? "run" : cases[i].name.c_str(),
                    place.empty() ? "" : (place + ": ").c_str(), crash.c_str());
                std::string loading; // BSX leaves this file when a plugin's load doesn't return
                if (std::getline(std::ifstream(root / "BSX" / "loading-plugin.txt", std::ios::binary), loading))
                    std::printf(" while BSX loaded %s", loading.c_str());
                std::printf(". The end of its log:\n");
                std::ifstream in(root / "BSX" / "bsx.log", std::ios::binary);
                std::vector<std::string> lines;
                for (std::string line; std::getline(in, line);) lines.push_back(line);
                if (lines.empty()) lines.push_back("(nothing was written yet)");
                for (auto n = lines.size() > 10 ? lines.size() - 10 : 0; n < lines.size(); ++n) std::printf("        %s\n", lines[n].c_str());
            }
            fs::remove_all(root, ec);
        }
    }
    if (!o.tests.empty()) std::printf("%zu of %zu cases passed\n", passed, total);
    return passed == total ? 0 : 1;
}

int run_main(const std::vector<std::string>& args) {
    Options o;
    const auto next = [&](std::size_t& i) -> const std::string& {
        if (i + 1 >= args.size()) throw Error(args[i] + " needs a value");
        return args[++i];
    };
    const auto setup = [&](std::vector<std::string> w) { check_step(w); o.setup.push_back(std::move(w)); };
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto& a = args[i];
        if (a == "--set") setup({"set", next(i)});
        else if (a == "--off") setup({"off", next(i)});
        else if (a == "--cosave") setup({"on", "CoSave"});
        else if (a == "--assume-ids") setup({"assume_ids"});
        else if (a == "--seconds") o.seconds = static_cast<double>(number(next(i), 1, 600, "--seconds"));
        else if (a == "--no-load") o.game = false;
        else if (a == "--verbose") o.verbose = true;
        else if (a == "--list-events") {
            for (const auto& e : events()) {
                std::printf("%s", e.name);
                for (const auto& f : e.fields) std::printf(" %s", f.name);
                std::printf("\n");
            }
            return 0;
        } else if (a == "--child") {
            o.child = fs::u8path(next(i));
            o.test = static_cast<std::size_t>(number(next(i), 0, 100000, "--child"));
            o.index = static_cast<std::size_t>(number(next(i), 0, 100000, "--child"));
        } else if (a == "--help" || a == "-h") { std::printf("%s", kUsage); return 0; }
        else if (a.compare(0, 2, "--") == 0) throw Error("there is no option " + a);
        else {
            const auto path = fs::absolute(fs::u8path(a));
            if (path.extension() == ".test") o.tests.push_back(path);
            else if (fs::is_directory(path) || (fs::is_regular_file(path) && path.extension() == kPluginExtension)) o.plugins.push_back(path);
            else throw Error(a + " is not a plugin (" + kPluginExtension + "), a folder or a .test file");
        }
    }
    if (o.plugins.empty()) throw Error("name a plugin or a folder with plugins");
    if (o.child.empty()) return run_all(o, args);
    const int code = run_case(o);
    std::fflush(stdout);
    std::_Exit(code); // a plugin's threads may still run; the process ends without unloading them
}
} // namespace

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) {
    ::SetConsoleOutputCP(CP_UTF8);
    ::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); // a crash is a failed case, not a dialog
#else
int main(int argc, char** argv) {
#endif
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(fs::path(argv[i]).u8string());
    try { return run_main(args); }
    catch (const Error& e) { std::fprintf(stderr, "%s\n%s", e.what(), args.size() < 2 ? kUsage : ""); }
    catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); }
    return 2;
}
