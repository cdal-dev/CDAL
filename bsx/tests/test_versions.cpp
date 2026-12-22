// Version rules: the shared cases in version_rules.tsv, then the loader over real plugins.
// Arguments: version_rules.tsv, test plugin folder, scratch folder.
#include "../src/loader.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void test_rules(const char* file) {
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto a = line.find('\t'), b = line.find('\t', a + 1);
        const auto rule = bsx::parse_version_rule(line.substr(0, a));
        const std::string got = !rule ? "bad" : [&] {
            switch (bsx::match_version(*rule, line.substr(a + 1, b - a - 1))) {
            case bsx::VersionMatch::Yes: return "yes";
            case bsx::VersionMatch::No: return "no";
            default: return "unknown";
            }
        }();
        if (got != line.substr(b + 1)) { std::fprintf(stderr, "%s: got %s\n", line.c_str(), got.c_str()); ++failures; }
        ++cases;
    }
    CHECK(cases > 25);
    CHECK(bsx::describe(*bsx::parse_version_rule("A B >= 1.2 <2")) == "A B 1.2 or newer, but older than 2");
    CHECK(bsx::describe(*bsx::parse_version_rule("A <2")) == "A older than 2");
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    test_rules(argv[1]);
    const std::filesystem::path scratch = argv[3];
    std::filesystem::create_directories(scratch);
    bsx::Config config;
    config.plugin_dir = argv[2];
    config.log_path = scratch / "bsx.log";
    bsx::Loader loader(config);
    loader.run();

    std::map<std::string, bsx_status_row_v1> rows;
    std::map<std::string, std::uint32_t> position;
    for (std::uint32_t i = 0; i < loader.plugin_count(); ++i) {
        bsx_status_row_v1 row{};
        CHECK(loader.status_at(i, &row) == BSX_OK);
        rows[row.name] = row;
        position[row.name] = i;
        std::printf("%-14s %d reason=\"%s\" status=\"%s\"\n", row.name, static_cast<int>(row.state), row.reason, row.status);
    }
    CHECK(rows.size() == 12);
    const auto is = [&](const char* name, bsx_plugin_state state, const std::string& reason, const std::string& status) {
        const auto& r = rows[name];
        const bool ok = r.state == state && reason == r.reason && status == r.status;
        if (!ok) std::fprintf(stderr, "wrong row: %s\n", name);
        CHECK(ok);
    };
    is("Library", BSX_PLUGIN_LOADED, "", "");
    is("Fits", BSX_PLUGIN_LOADED, "", "");
    is("NeedsNewer", BSX_PLUGIN_DISABLED, "needs plugin Library 1.5 or newer, but version 1.4.2 is installed", "");
    is("NeedsOlder", BSX_PLUGIN_DISABLED, "needs plugin Library older than 1.4, but version 1.4.2 is installed", "");
    is("Optional", BSX_PLUGIN_LOADED, "", "is made for plugin Library 1.5 or newer, but version 1.4.2 is installed");
    is("NeedsUnknown", BSX_PLUGIN_LOADED, "", "needs plugin NoVersion 1 or newer, but its version is not stated");
    is("NoVersion", BSX_PLUGIN_LOADED, "", "");
    is("Conflicting", BSX_PLUGIN_LOADED, "", "ready; has a known conflict with plugin Library older than 1.5, and "
        "version 1.4.2 is installed: both are running, so either may misbehave");
    is("PairA", BSX_PLUGIN_LOADED, "", "has a known conflict with plugin PairB, and version 1.0 is installed: "
        "both are running, so either may misbehave");
    is("PairB", BSX_PLUGIN_LOADED, "", "has a known conflict with plugin PairA, and version 1.0 is installed: "
        "both are running, so either may misbehave");
    is("Unreadable", BSX_PLUGIN_LOADED, "", "");
    is("OldApi", BSX_PLUGIN_LOADED, "", "");
    CHECK(position["Library"] < position["Optional"]);  // a version rule alone also orders

    loader.flush_log();
    std::ifstream f(config.log_path, std::ios::binary);
    const std::string log(std::istreambuf_iterator<char>(f), {});
    for (const char* line : {
             "disabled NeedsNewer (",
             "Optional is made for plugin Library 1.5 or newer, but version 1.4.2 is installed",
             "Conflicting has a known conflict with plugin Library older than 1.5",
             "Unreadable: ignored \"Library > 1\" in version_rules: expected Name, Name >=1.2",
             "Unreadable: ignored \">=1\" in version_rules",
         }) {
        if (log.find(line) == std::string::npos) std::fprintf(stderr, "missing log line: %s\n", line);
        CHECK(log.find(line) != std::string::npos);
    }
    CHECK(log.find("NotInstalled") == std::string::npos);  // an absent optional plugin or conflict is normal
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("ok");
    return 0;
}
