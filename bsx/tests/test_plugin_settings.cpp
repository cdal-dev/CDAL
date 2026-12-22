// The settings a plugin describes: the shared cases in plugin_settings.json, then the loader over
// real plugins. Arguments: plugin_settings.json, test plugin folder, scratch folder.
#include "../src/ini_edit.hpp"
#include "../src/loader.hpp"
#include "../src/settings_store.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>
#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;
namespace ps = bsx::plugin_settings;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static std::string slurp(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
static void spit(const fs::path& path, const std::string& text) {
    std::ofstream(path, std::ios::binary) << text;
}

static void test_cases(const char* file) {
    static constexpr const char* names[] = {"", "section", "separator", "text", "checkbox", "slider",
                                            "combo", "hotkey", "input_text", "color"};
    bsx::json::JsonValue root;
    std::string err;
    CHECK(bsx::json::parse_json(slurp(file), root, err));
    std::size_t count = 0;
    for (const auto& c : root.find("descriptions")->arr_val) {
        ++count;
        const auto name = c.find("name")->as_string();
        const auto* want = c.find("items");
        ps::Page page;
        err.clear();
        const bool ok = ps::parse(c.find("text")->str_val, page, err);
        bool same = ok == want->is_array() && ok == err.empty();
        if (same && ok) {
            same = page.items.size() == want->arr_val.size();
            for (std::size_t i = 0; same && i < page.items.size(); ++i) {
                const auto& got = page.items[i]; const auto& row = want->arr_val[i];
                same = row.find("type")->str_val == names[got.type] && row.find("section")->str_val == got.section &&
                       row.find("key")->str_val == got.key && row.find("default")->str_val == got.fallback;
            }
        }
        if (!same) { std::fprintf(stderr, "description \"%s\": %s\n", name.c_str(), err.c_str()); ++failures; }
    }
    CHECK(count > 25);
    count = 0;
    for (const auto& c : root.find("values")->arr_val) {
        ++count;
        bsx::json::JsonValue text = bsx::json::JsonValue::make_object(), items = bsx::json::JsonValue::make_array();
        items.arr_val.push_back(*c.find("item"));
        text.set("items", items);
        ps::Page page;
        CHECK(ps::parse(bsx::json::serialize_json(text), page, err) && page.items.size() == 1);
        const auto got = ps::check(page.items.at(0), c.find("value")->str_val);
        const auto* want = c.find("expect");
        if (got.has_value() != want->is_string() || (got && *got != want->str_val)) {
            std::fprintf(stderr, "value \"%s\" for %s: got %s\n", c.find("value")->str_val.c_str(),
                         page.items[0].key.c_str(), got ? got->c_str() : "refused");
            ++failures;
        }
    }
    CHECK(count > 45);
    count = 0;
    for (const auto& c : root.find("edits")->arr_val) {
        ++count;
        const auto field = [&](const char* name) { return c.find(name)->str_val; };
        const auto got = bsx::ini_edit::update_ini_entry(field("before"), field("section"), field("key"), field("value"));
        if (got != field("after")) { std::fprintf(stderr, "edit %zu: got\n%s\n", count, got.c_str()); ++failures; }
    }
    CHECK(count > 6);
    ps::Page page;
    CHECK(!ps::parse(std::string(ps::kMaxBytes + 1, ' '), page, err) && err.find("65536") != err.npos);
    std::vector<std::string> notes;
    CHECK(ps::parse(R"({"items":[{"type":"knob"}]})", page, err, &notes) && page.items.empty() &&
          notes.size() == 1 && notes[0] == "item 1 left out: this BSX has no type \"knob\"");
}

template <class Fn>
static Fn symbol(const fs::path& dll, const char* name) {
#if defined(_WIN32)
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(::GetProcAddress(::GetModuleHandleW(dll.c_str()), name)));
#else
    void* module = ::dlopen(dll.c_str(), RTLD_NOW | RTLD_NOLOAD);
    Fn fn = module ? reinterpret_cast<Fn>(::dlsym(module, name)) : nullptr;
    if (module) ::dlclose(module);
    return fn;
#endif
}
template <class Done>
static bool eventually(Done done) {
    for (int i = 0; i < 300; ++i) {
        if (done()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}

static void test_loader(const fs::path& source, const fs::path& scratch) {
#if defined(_WIN32)
    const std::string ext = ".dll";
#else
    const std::string ext = ".so";
#endif
    std::error_code ec;
    fs::remove_all(scratch, ec);
    const auto plugins = scratch / "plugins";
    fs::create_directories(plugins);
    for (const auto* name : {"a_live", "b_quiet", "c_mistake", "d_plain"})
        fs::copy_file(source / (name + ext), plugins / (name + ext));
    const auto live_ini = plugins / ("a_live" + ext + ".ini");
    spit(live_ini, "; mine\r\n[Main]\r\nLines=9 \r\nScale=77\r\nUnknown=5\r\n\r\n[Other]\r\nx=1\r\n");
    for (const auto* name : {"c_mistake", "d_plain"}) spit(plugins / (name + ext + ".ini"), "[Main]\nA=4\n");

    bsx::Config config;
    config.plugin_dir = plugins;
    config.log_path = scratch / "bsx.log";
    config.enable_event = [](std::uint32_t) { return std::string(); };
    std::string saved;
    {
        bsx::Loader loader(config);
        loader.run();
        loader.flush_log();
        const auto log = slurp(config.log_path);
        CHECK(loader.is_loaded("Live") && loader.is_loaded("Quiet") && loader.is_loaded("Mistake") && loader.is_loaded("Plain"));
        CHECK(log.find("a_live" + ext + ".ini [Main] Scale: expected a number 0.5..2; default 1.25 used") != log.npos);
        CHECK(log.find("Mistake: no settings page, its settings description has a mistake: item 1: \"key\"") != log.npos);
        CHECK(log.find("Quiet: settings item 2 left out: this BSX has no type \"knob\"") != log.npos);

        const auto* s = static_cast<const bsx_settings_service_v1*>(loader.get_public_service(BSX_SETTINGS_SERVICE));
        CHECK(s && s->struct_size == sizeof(*s) && s->api_version == BSX_SETTINGS_VERSION);
        if (!s) return;
        CHECK(s->page_count() == 2);
        bsx_settings_page_v1 page{};
        CHECK(s->page_at(0, &page) == BSX_OK && page.file == "a_live" + ext && std::string(page.name) == "Live" &&
              std::string(page.title) == "Live \"page\"" && page.item_count == 8 && page.live == 1 && !page.error[0]);
        CHECK(s->page_at(1, &page) == BSX_OK && std::string(page.title) == "Quiet" && page.item_count == 1 && page.live == 0);
        CHECK(s->page_at(2, &page) == BSX_E_NOT_FOUND && s->page_at(0, nullptr) == BSX_E_ARGS);
        bsx_settings_item_v1 item{};
        CHECK(s->item_at(0, 0, &item) == BSX_OK && item.type == BSX_SETTING_SECTION && item.open == 1 && std::string(item.label) == "General");
        CHECK(s->item_at(0, 2, &item) == BSX_OK && item.type == BSX_SETTING_SLIDER && item.step == 1 && item.max_value == 20 &&
              std::string(item.value) == "9" && std::string(item.default_value) == "5");
        CHECK(s->item_at(0, 3, &item) == BSX_OK && std::string(item.value) == "1.25" && std::string(item.label) == "Scale");
        CHECK(s->item_at(0, 4, &item) == BSX_OK && item.choice_count == 2 && std::memcmp(item.choices, "Left\0Right\0", 12) == 0);
        CHECK(s->item_at(0, 8, &item) == BSX_E_NOT_FOUND);

        // What the plugin reads.
        const auto dll = plugins / ("a_live" + ext);
        const auto* api = symbol<const bsx_interface* (*)()>(dll, "plugin_api")();
        const auto seen = symbol<const char* (*)()>(dll, "seen_changes");
        const auto forget = symbol<void (*)()>(dll, "forget_changes");
        char text[64];
        double number = 0; std::uint32_t vk = 0, mods = 0; float color[4]{};
        CHECK(s->get_number(api->self, "Main", "Scale", &number) == BSX_OK && number == 1.25);
        CHECK(s->get_number(api->self, "Main", "Name", &number) == BSX_E_NOT_FOUND);
        CHECK(s->get_hotkey(api->self, "Main", "Key", &vk, &mods) == BSX_OK && vk == 'T' &&
              mods == (BSX_KEY_MOD_CTRL | BSX_KEY_MOD_SHIFT));
        CHECK(s->get_hotkey(api->self, "Main", "Lines", &vk, &mods) == BSX_E_NOT_FOUND);
        CHECK(s->get_color(api->self, "Main", "Tint", color) == BSX_OK && color[0] == 1 && color[1] > .5f && color[1] < .51f && color[2] == 0);
        CHECK(api->config_int(api->self, "Main", "Unknown", 0) == 5); // not described: as before

        // The player's changes: at once for config_int, on the next frame for the callback, once per setting.
        const auto file = "a_live" + ext;
        const auto before = s->revision();
        CHECK(s->change(file.c_str(), "Main", "Lines", "12") == BSX_OK && s->revision() > before);
        CHECK(api->config_int(api->self, "Main", "Lines", 0) == 12 && !*seen());
        CHECK(s->change(file.c_str(), "Main", "Lines", "13.2") == BSX_OK);
        CHECK(s->change(file.c_str(), "Main", "Key", "") == BSX_OK);
        CHECK(s->change(file.c_str(), "Main", "Lines", "21") == BSX_E_ARGS);
        CHECK(s->change(file.c_str(), "Main", "Unknown", "1") == BSX_E_NOT_FOUND && s->change("nobody.dll", "Main", "Lines", "1") == BSX_E_NOT_FOUND);
        bsx_frame_event frame{};
        frame.struct_size = sizeof frame;
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(std::string(seen()) == "Main.Lines=13 Main.Key= ");
        CHECK(s->get_hotkey(api->self, "Main", "Key", &vk, &mods) == BSX_OK && vk == 0 && mods == 0);
        forget();
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(!*seen());
        CHECK(s->change(file.c_str(), "Main", "Name", "  My  tally ") == BSX_OK);
        loader.send(BSX_EVENT_FRAME, &frame);
        loader.send(BSX_EVENT_FRAME, &frame);
        CHECK(std::string(seen()) == "Main.Name=My  tally "); // and set() inside the callback stays silent
        CHECK(api->config_int(api->self, "Main", "Lines", 0) == 7);
        CHECK(api->config_string(api->self, "Main", "Name", "", text, sizeof text) == 10 && std::string(text) == "My  tally");

        // Saved with every other line kept.
        const std::string want = "; mine\r\n[Main]\r\nLines=7\r\nScale=77\r\nUnknown=5\r\n\r\nKey=\r\nName=My  tally\r\n[Other]\r\nx=1\r\n";
        CHECK(eventually([&] { return slurp(live_ini) == want; }));

        // A file it must not touch: the value counts for this session and the page says why.
        spit(live_ini, "\xFF\xFE[");
        CHECK(s->change(file.c_str(), "Main", "Lines", "3") == BSX_OK);
        CHECK(eventually([&] { return s->page_at(0, &page) == BSX_OK && page.error[0]; }));
        CHECK(std::string(page.error) == "it is UTF-16; save it as UTF-8 first" && slurp(live_ini) == "\xFF\xFE[");
        spit(live_ini, "");
        CHECK(s->reset(file.c_str()) == BSX_OK && s->reset("nobody.dll") == BSX_E_NOT_FOUND);
        CHECK(api->config_int(api->self, "Main", "Lines", 0) == 5);
        CHECK(eventually([&] { return s->page_at(0, &page) == BSX_OK && !page.error[0]; }));
        // Still unsaved when the loader ends: written then.
        CHECK(s->change(("b_quiet" + ext).c_str(), "Main", "A", "1") == BSX_OK);
    }
    CHECK(slurp(live_ini).find("Lines=5") != std::string::npos);
    CHECK(slurp(plugins / ("b_quiet" + ext + ".ini")) == "[Main]\nA=1\n");
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    test_cases(argv[1]);
    test_loader(argv[2], argv[3]);
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    else std::puts("plugin settings: ok");
    return failures != 0;
}
