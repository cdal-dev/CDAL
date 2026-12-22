// The resource service without a game: the real registry, order and package adapters, with
// BSX_RESOURCE_OFFLINE_FIXTURE in place of the game's functions and hooks.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/resource_package.cpp"
#include "../src/loader.hpp"
#include "../src/resource_order.hpp"
#include <bsx/resource_report.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

static int failures;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)

namespace {
using namespace bsx::resources;
constexpr uint32_t repl = BSX_RES_ENTRY_FLAG_REPLACE, added = BSX_RES_ENTRY_FLAG_ADD, group = BSX_RES_ENTRY_FLAG_ATOMIC;

struct Mod {
    std::string name;
    struct File { std::string text; uint32_t flags = repl; uint32_t group = 0; };
    std::map<std::string, File> files;
    bool fault = false, lie = false, cancel = false, late_cancel = false, deferred = false;
    std::atomic<int> accepted{0}, opened{0}, closed{0}, done{0};
    uint8_t status = 0; // the game's request, for cancel and late_cancel
    std::thread worker;
    std::atomic<bool> submitted{false};
    bsx_resource_provider_v1 p{};
    bsx_resource_handle handle = 0;

    explicit Mod(std::string n, std::map<std::string, File> f = {}) : name(std::move(n)), files(std::move(f)) {
        p.struct_size = sizeof(p);
        p.api_version = BSX_RESOURCE_PROVIDER_API_VERSION;
        p.context = this;
        p.provider_name = name.c_str();
        p.required_caps = capabilities;
        p.stat = [](void* c, const char* s, size_t n, bsx_resource_stat_v1* out) {
            return static_cast<Mod*>(c)->stat({s, n}, *out);
        };
        p.open = [](void* c, const char* s, size_t n, bsx_resource_file_handle* h, bsx_resource_stat_v1* out) {
            auto& m = *static_cast<Mod*>(c);
            ++m.opened;
            const auto it = m.files.find(std::string(s, n));
            *h = it == m.files.end() ? 0 : reinterpret_cast<uintptr_t>(&it->second);
            return m.stat({s, n}, *out);
        };
        p.close = [](void* c, bsx_resource_file_handle) { ++static_cast<Mod*>(c)->closed; };
        p.read_at = [](void* c, bsx_resource_file_handle h, uint64_t at, uint8_t* out, size_t n, const volatile uint32_t*,
                       size_t* got) {
            if (static_cast<Mod*>(c)->fault) return BSX_RES_ERROR;
            std::memcpy(out, reinterpret_cast<const File*>(h)->text.data() + at, n);
            *got = n;
            return BSX_RES_HIT;
        };
        p.read_async = [](void* c, const bsx_resource_async_req_v1* r) {
            auto& m = *static_cast<Mod*>(c);
            if (m.deferred) {
                m.worker = std::thread([&m, req = *r] {
                    m.submitted = true;
                    while (!*req.cancel_flag) std::this_thread::yield();
                    ++m.done;
                    req.on_done(req.on_done_user, BSX_RES_CANCELLED, 0);
                });
                return BSX_RES_HIT;
            }
            if (m.cancel) m.status = 7;
            CHECK(r->poll_inline && bool(r->poll_inline(r->poll_user)) == m.cancel);
            ++m.done;
            std::memcpy(r->out_buf, reinterpret_cast<const File*>(r->file)->text.data(), r->out_cap);
            r->on_done(r->on_done_user, m.cancel ? BSX_RES_CANCELLED : BSX_RES_HIT, m.cancel ? 0 : r->out_cap);
            if (m.late_cancel) m.status = 7; // the plugin is done, the game cancels before it hears so
            return BSX_RES_HIT;
        };
        p.enumerate = [](void* c, const char*, size_t, uint32_t, bsx_resource_enum_cb_v1 emit, void* user, uint32_t* next) {
            for (const auto& [path, f] : static_cast<Mod*>(c)->files) {
                const bsx_resource_enum_entry_v1 row{sizeof(row), f.flags, path.c_str(), path.size(), f.text.size()};
                if (!emit(&row, user)) return BSX_RES_ERROR;
            }
            *next = 0;
            return BSX_RES_HIT;
        };
        p.accepted = [](void* c, const char*, size_t, size_t) { ++static_cast<Mod*>(c)->accepted; };
    }
    ~Mod() { remove(); }

    bsx_plugin* owner() { return reinterpret_cast<bsx_plugin*>(this); }
    bsx_resource_result stat(std::string_view path, bsx_resource_stat_v1& out) {
        const auto it = files.find(std::string(path));
        if (it == files.end()) return BSX_RES_MISS;
        out.byte_length = it->second.text.size() + (lie ? 1 : 0);
        out.entry_flags = it->second.flags;
        out.atomic_group_id = it->second.group;
        return BSX_RES_HIT;
    }
    bsx_resource_result add() {
        LoadScope load(owner(), name.c_str());
        auto* host = static_cast<bsx_resource_host_v1*>(service());
        return host->register_provider(host->context, owner(), &p, &handle);
    }
    void remove() {
        revoke(owner());
        handle = 0;
    }
};

// The game's own functions behind the hooks. Its only files hold "game", and one table header.
constexpr char carrier[] = "gamedata/binarystaticinfo__/bin/iteminfo.staticinfoheader";
bool game_has(const Name* const* n) {
    const std::string_view s((*n)->text);
    return s.find("new") == s.npos && s != "g/2"; // what the tests add isn't there
}
bool game_info(void*, const Name* const* n, void*, Descriptor* out) {
    if (!game_has(n)) return false;
    *out = {16, 4, 4, 3, {1, 2, 3}, 0x99};
    return true;
}
bool game_raw(Job*, const PackageFile*, void**, uint8_t* dst, uint32_t, uint32_t, uint32_t) {
    std::memcpy(dst, "game", 4);
    return true;
}
bool game_size(void*, const Name* const* n, uint64_t* out) {
    *out = game_has(n) ? 4 : UINT64_MAX;
    return game_has(n);
}
bool game_find(void*, const Name* const* n, uint8_t*, void**, uint32_t*) { return game_has(n); }
void game_list(void*, const Name* const*, const char*, uint8_t, Sink* sink) {
    reinterpret_cast<EmitFn>(sink->vtable[1])(sink, "dir/stock.pac");
}
int names = 0;
const Name* game_name(const char* text) {
    CHECK(!std::strcmp(text, carrier));
    ++names;
    static const Name name{carrier, sizeof(carrier) - 1};
    return &name;
}
void game_release(const Name**) { --names; }
void connect() {
    next_info = reinterpret_cast<void*>(game_info);
    next_raw = reinterpret_cast<void*>(game_raw);
    next_size5 = next_size6 = reinterpret_cast<void*>(game_size);
    next_find = reinterpret_cast<void*>(game_find);
    next_list = reinterpret_cast<void*>(game_list);
    create_name = game_name;
    release_name = game_release;
}

// What the game does for one file: ask about it, then read the bytes through the descriptor.
struct Handed {
    std::string path;
    Descriptor info{};
    bool found = false;
};
Handed look(const std::string& path) {
    Handed h;
    h.path = path;
    const Name name{h.path.c_str(), static_cast<uint32_t>(h.path.size())};
    const Name* ptr = &name;
    uint64_t size5 = 0, size6 = 0;
    h.found = read_info(nullptr, &ptr, nullptr, &h.info);
    CHECK(get_size<&next_size5>(nullptr, &ptr, &size5) == h.found && get_size<&next_size6>(nullptr, &ptr, &size6) == h.found);
    CHECK(size5 == (h.found ? h.info.decoded : UINT64_MAX) && size6 == size5 && !names);
    CHECK(find_entry(nullptr, &ptr, nullptr, nullptr, nullptr) == h.found);
    return h;
}
std::string transfer(const Handed& h, Mod* async = nullptr) {
    const Name name{h.path.c_str(), UINT32_MAX};
    PackageFile file{};
    file.path = &name;
    file.info = h.info;
    const auto size = h.info.decoded;
    std::string out(size + 1, '#');
    uint8_t task[64]{};
    if (async) async->status = 0;
    Job job{async ? &async->status : nullptr, task};
    const bool ok = read_raw(async ? &job : nullptr, &file, nullptr, reinterpret_cast<uint8_t*>(&out[0]), size, size, 0);
    CHECK(out.back() == '#');
    if (async) CHECK(task[0x2b] == (ok ? 1 : 0));
    out.pop_back();
    return ok ? out : "failed";
}
std::string get(const std::string& path) {
    const auto h = look(path);
    return h.found ? transfer(h) : "none";
}

// A directory listing as the game asks for it.
std::string* listing;
std::string list(const char* directory, bool recursive) {
    std::string seen;
    listing = &seen;
    void* vtable[2]{nullptr, reinterpret_cast<void*>(+[](Sink*, const char* p) { *listing += std::string(p) + " "; })};
    Sink sink{vtable};
    const Name name{directory, UINT32_MAX};
    const Name* ptr = &name;
    enumerate_paths(nullptr, &ptr, "*.pac", recursive, &sink);
    return seen;
}

const bsx_resource_report_v1& report() { return *static_cast<const bsx_resource_report_v1*>(report_service()); }
std::string conflicts() {
    std::string all;
    for (uint32_t i = 0; i < report().conflict_count(); ++i) {
        bsx_resource_conflict_v1 c{};
        c.struct_size = sizeof(c);
        CHECK(report().conflict_at(i, &c) == BSX_OK);
        all += std::string(c.loser) + "<" + c.winner + ":" + c.path + ":" + std::to_string(c.reason) + " ";
    }
    return all;
}
bool any_line(const std::vector<std::string>& lines, const std::string& part) {
    return std::any_of(lines.begin(), lines.end(), [&](const auto& l) { return l.find(part) != l.npos; });
}

void order() {
    Mod a("Alpha", {{"ui/a.css", {"alpha"}}, {"ui/shared.css", {"from alpha"}}});
    Mod b("Beta", {{"ui/b.css", {"beta"}}, {"ui/shared.css", {"from beta!"}}});
    CHECK(get("ui/shared.css") == "game" && describe().empty() && report().provider_count() == 0);
    const auto before = report().revision();
    CHECK(a.add() == BSX_RES_HIT && b.add() == BSX_RES_HIT && report().revision() == before + 2);
    CHECK(get("ui/a.css") == "alpha" && get("ui/b.css") == "beta" && get("ui/other.css") == "game");
    CHECK(get("ui/shared.css") == "from beta!"); // the last one loaded wins
    CHECK(get("/UI\\Shared.CSS") == "from beta!"); // however the game spells it
    CHECK(conflicts() == "Alpha<Beta:ui/shared.css:1 ");
    bsx_resource_provider_row_v1 row{};
    row.struct_size = sizeof(row);
    CHECK(report().provider_at(0, &row) == BSX_OK && !std::strcmp(row.plugin, "Alpha") && row.files == 2 && row.used == 1);
    CHECK(report().provider_at(1, &row) == BSX_OK && row.used == 2 && !row.faulted && report().provider_at(2, &row) == BSX_E_ARGS);
    auto lines = describe();
    CHECK(any_line(lines, "Alpha (1 of 2 files used), Beta (2 of 2 files used). Where two change the same file, the later one"));
    CHECK(any_line(lines, "conflict: 1 file from Alpha not used, because Beta changes the same: ui/shared.css"));
    // A file the game looked up before the winner went away: Alpha's bytes must not come instead.
    const auto old = look("ui/shared.css");
    b.remove();
    CHECK(transfer(old) == "failed" && get("ui/shared.css") == "from alpha" && get("ui/b.css") == "game" && conflicts().empty());
    // And one it looked up before a stronger plugin came: still the same plugin's bytes.
    const auto earlier = look("ui/shared.css");
    CHECK(b.add() == BSX_RES_HIT && transfer(earlier) == "from alpha" && get("ui/shared.css") == "from beta!");
    a.remove();
    b.remove();

    set_order(" beta , Missing");
    CHECK(b.add() == BSX_RES_HIT && a.add() == BSX_RES_HIT);
    CHECK(get("ui/shared.css") == "from beta!"); // named, so it beats the later Alpha
    CHECK(any_line(describe(), "ResourceOrder names missing, but no plugin with that name"));
    a.remove();
    b.remove();
    set_order("Beta,Alpha");
    CHECK(a.add() == BSX_RES_HIT && b.add() == BSX_RES_HIT && get("ui/shared.css") == "from alpha"); // later in the list
    set_order("");
}

void groups() {
    // Beta takes one file of Alpha's group: Alpha's whole group stays out, its other file stays in.
    Mod a("Alpha", {{"g/1", {"a1", repl | group, 7}}, {"g/2", {"a2", added | group, 7}}, {"other", {"a"}}});
    Mod b("Beta", {{"g/1", {"b1"}}});
    CHECK(a.add() == BSX_RES_HIT && get("g/2") == "a2" && b.add() == BSX_RES_HIT);
    CHECK(get("g/1") == "b1" && get("g/2") == "none" && get("other") == "a");
    CHECK(conflicts() == "Alpha<Beta:g/1:1 Alpha<Beta:g/2:2 ");
    CHECK(any_line(describe(), "1 file from Alpha not used, because they only work together with files it lost to Beta: g/2"));
    // Its group is out, so a third plugin below Alpha can have g/2.
    Mod c("Gamma", {{"g/2", {"c2", added}}});
    set_order("Gamma,Alpha,Beta");
    CHECK(c.add() == BSX_RES_HIT && get("g/2") == "c2");
    a.remove();
    b.remove();
    c.remove();
    set_order("");

    // The two halves of a table never come from two plugins, group or not.
    const std::string t = "gamedata/binarystaticinfo__/bin/iteminfo.staticinfo";
    Mod d("Delta", {{t + "body", {"db"}}, {t + "header", {"dh"}}});
    Mod e("Echo", {{t + "header", {"eh"}}});
    CHECK(d.add() == BSX_RES_HIT && e.add() == BSX_RES_HIT);
    CHECK(get(t + "header") == "eh" && get(t + "body") == "game");
    CHECK(conflicts() == "Delta<Echo:" + t + "body:3 Delta<Echo:" + t + "header:1 ");
}

void refusals() {
    Mod a("Alpha", {{"x", {"a"}}}), b("Beta", {{"x", {"b"}}});
    LoadScope load(a.owner(), "Alpha");
    auto* host = static_cast<bsx_resource_host_v1*>(service());
    bsx_resource_host_caps_v1 caps{};
    caps.struct_size = sizeof(caps);
    fixture::layout = false;
    CHECK(host->query_caps(host->context, &caps) == BSX_RES_E_UNSUPPORTED_CAPS && caps.layout_error[0]);
    fixture::layout = true;
    CHECK(host->query_caps(host->context, &caps) == BSX_RES_HIT && caps.capability_mask == capabilities &&
          (caps.host_flags & BSX_RES_HOST_FLAG_SHARED) && !caps.active_providers);
    caps.struct_size = sizeof(caps) - 1;
    CHECK(host->query_caps(host->context, &caps) == BSX_RES_E_ARGS);
    a.p.struct_size = sizeof(a.p) - 1;
    CHECK(a.add() == BSX_RES_E_ARGS);
    a.p.struct_size = sizeof(a.p);

    a.p.required_caps |= 1u << 7; // a capability this host doesn't know
    CHECK(a.add() == BSX_RES_E_UNSUPPORTED_CAPS);
    a.p.required_caps = capabilities;
    fixture::occupied = true;
    CHECK(a.add() == BSX_RES_E_COMPETING_PROVIDER && any_line(take_notes(), "another mod already changes"));
    fixture::occupied = false;
    a.lie = true;
    CHECK(a.add() == BSX_RES_ERROR && any_line(take_notes(), "the file list Alpha gave is wrong"));
    a.lie = false;
    for (const char* bad : {"../x", "/x", "X", "a//b", "c:/x", "a/*"}) {
        Mod m("Bad", {{bad, {"x"}}});
        CHECK(m.add() == BSX_RES_ERROR);
    }
    take_notes();
    CHECK(!a.handle && get("x") == "game");

    // Without a file list a plugin has to be alone. The log says who is why.
    a.p.reg_flags = 1;
    CHECK(a.add() == BSX_RES_E_ARGS);
    a.p.reg_flags = 0;
    CHECK(b.add() == BSX_RES_HIT);
    CHECK(b.add() == BSX_RES_E_COMPETING_PROVIDER && any_line(take_notes(), "Beta registered its files twice"));
    a.p.enumerate = nullptr;
    a.p.required_caps = BSX_RES_CAP_REPLACE_EXISTING;
    CHECK(a.add() == BSX_RES_E_COMPETING_PROVIDER && any_line(take_notes(), "Alpha gave no file list, so it can't"));
    b.remove();
    CHECK(a.add() == BSX_RES_HIT && get("x") == "a" && get("y") == "game" && b.add() == BSX_RES_E_COMPETING_PROVIDER);
    CHECK(any_line(describe(), "Alpha (no file list)"));
    CHECK(host->unregister_provider(host->context, b.owner(), a.handle) == BSX_RES_E_NOT_FOUND);
    CHECK(host->unregister_provider(host->context, a.owner(), a.handle) == BSX_RES_HIT && get("x") == "game");
}

void reads() {
    Mod a("Alpha", {{"dir/new.pac", {"1234", added}}, {"dir/old.pac", {"5678"}}, {"dir/sub/new.pac", {"90", added}}});
    Mod b("Beta", {{"dir/b.pac", {"beta", added}}, {"dir/new.pac", {"BETA", added}}});
    CHECK(a.add() == BSX_RES_HIT && b.add() == BSX_RES_HIT);
    // Listings show each added file once, whoever supplies it.
    CHECK(list("dir", false) == "dir/stock.pac dir/b.pac dir/new.pac ");
    CHECK(list("/dir/", true) == "dir/stock.pac dir/b.pac dir/new.pac dir/sub/new.pac ");
    b.remove();

    const auto file = look("dir/new.pac");
    a.cancel = true;
    CHECK(transfer(file, &a) == "failed" && a.status == 7 && !a.accepted && a.done == 1);
    a.cancel = false;
    a.late_cancel = true;
    CHECK(transfer(file, &a) == "failed" && a.status == 7 && !a.accepted && a.done == 2);
    a.late_cancel = false;
    CHECK(transfer(file, &a) == "1234" && a.status == 2 && a.accepted == 1);
    CHECK(transfer(file) == "1234" && a.accepted == 2 && a.opened == a.closed);

    // One plugin's failure doesn't touch another's files, and never brings the game's own file back.
    CHECK(b.add() == BSX_RES_HIT);
    a.fault = true;
    CHECK(get("dir/old.pac") == "failed" && get("dir/sub/new.pac") == "none" && get("dir/b.pac") == "beta");
    bsx_resource_provider_row_v1 row{};
    row.struct_size = sizeof(row);
    CHECK(report().provider_at(0, &row) == BSX_OK && row.faulted);
    a.remove();
    a.fault = false;
    CHECK(a.add() == BSX_RES_HIT && get("dir/old.pac") == "5678");

    // Removing a plugin waits for its own read, and only that one is cancelled.
    a.deferred = true;
    const auto slow = look("dir/new.pac");
    std::thread reader([&] { CHECK(transfer(slow, &a) == "failed"); });
    while (!a.submitted) std::this_thread::yield();
    CHECK(get("dir/b.pac") == "beta");
    b.remove(); // returns while Alpha's read is still going
    CHECK(a.closed == a.opened - 1);
    a.remove();
    CHECK(a.closed == a.opened);
    reader.join();
    a.worker.join();
    a.deferred = false;
    CHECK(!Lease());
}

// Lookups and reads while plugins come and go: every answer is one plugin's whole file or the game's.
void concurrent() {
    Mod a("Alpha", {{"x", {"aaaa"}}}), b("Beta", {{"x", {"bbbb"}}});
    CHECK(a.add() == BSX_RES_HIT);
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0}, reads{0};
    std::vector<std::thread> readers;
    for (int i = 0; i < 3; ++i) readers.emplace_back([&] {
        while (!stop) {
            Handed h;
            h.path = "x";
            const Name name{"x", 1};
            const Name* ptr = &name;
            h.found = read_info(nullptr, &ptr, nullptr, &h.info);
            const auto got = h.found ? transfer(h) : "none";
            // "failed": the winner went away between the lookup and the read.
            if (got != "aaaa" && got != "bbbb" && got != "failed") ++wrong;
            ++reads;
        }
    });
    for (int i = 0; i < 300; ++i) {
        CHECK(b.add() == BSX_RES_HIT);
        std::this_thread::yield();
        b.remove();
        conflicts();
    }
    stop = true;
    for (auto& t : readers) t.join();
    CHECK(!wrong && reads && get("x") == "aaaa");
}

// Real plugins through the real loader, which gives them their names and writes bsx.log.
std::string run_loader(const std::filesystem::path& plugins, const std::filesystem::path& scratch,
                       bool from_initialize_asi, const std::string& ini, const std::string& expect) {
    std::filesystem::remove_all(scratch);
    std::filesystem::create_directories(scratch);
    std::ofstream(scratch / "bsx.ini") << ini;
    bsx::Config config;
    config.plugin_dir = plugins;
    config.log_path = scratch / "bsx.log";
    config.cdal_ready = true; // these plugins list no CDAL IDs
    config.settings = std::make_shared<bsx::settings::Document>(bsx::settings::read(scratch / "bsx.ini"));
    CHECK(config.settings->warnings.empty());
    {
        bsx::Loader loader(std::move(config));
        loader.load_early(from_initialize_asi);
        loader.load_rest();
        CHECK(get("ui/shared.css") == expect && loader.is_loaded("FilesTwo") && loader.is_loaded("FilesLate"));
        CHECK(loader.get_public_service(BSX_RESOURCE_REPORT_SERVICE_V1) == report_service());
        CHECK(!loader.get_public_service(BSX_RESOURCE_PROVIDER_SERVICE_V1));
        bsx_plugin fake;
        int data = 0;
        CHECK(loader.register_service(&fake, BSX_RESOURCE_PROVIDER_SERVICE_V1, &data) == BSX_E_ARGS);
        CHECK(loader.register_service(&fake, BSX_RESOURCE_REPORT_SERVICE_V1, &data) == BSX_E_ARGS);
        loader.flush_log();
    }
    CHECK(get("ui/shared.css") == "game"); // the loader is gone, and its plugins' files with it
    std::ifstream f(scratch / "bsx.log", std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void loader(const char* plugins, const char* scratch) {
    const auto has = [](const std::string& log, const char* text) { return log.find(text) != log.npos; };
    auto log = run_loader(plugins, scratch, true, "", "mod2");
    CHECK(has(log, "game files: FilesOne (0 of 1 file used), FilesTwo (1 of 1 file used). Where two change"));
    CHECK(has(log, "conflict: 1 file from FilesOne not used, because FilesTwo changes the same: ui/shared.css"));
    CHECK(has(log, "a plugin asked for BSX.ResourceProvider/1 too late")); // FilesLate
    log = run_loader(plugins, scratch, true, "[BSX]\nResourceOrder=filestwo, FilesOne\n", "mod1");
    CHECK(has(log, "FilesTwo (0 of 1 file used), FilesOne (1 of 1 file used)"));
    // Without the ASI loader's early call the archives may be open already.
    log = run_loader(plugins, scratch, false, "", "game");
    CHECK(!has(log, "game files: "));
}
} // namespace

int main(int argc, char** argv) {
    connect();
    CHECK(!service()); // no plugin is loading
    order();
    groups();
    refusals();
    reads();
    concurrent();
    if (argc > 2) loader(argv[1], argv[2]);
    if (!failures) std::puts("ok");
    return failures ? 1 : 0;
}
