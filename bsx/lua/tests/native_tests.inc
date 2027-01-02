// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included by host_tests.cpp after the fake host and its fixture helpers.
const std::string native_manifest = R"({"name":"Native Test","version":"1","lua_api":3,"native":true,
    "needs_ids":["Test::Data","Test::Readonly","Test::Code","Test::Reserved","Test::Call","Test::Fault"]})";
void approve_native(Fake& fake, const fs::path& root, const std::string& folder) {
    fake.settings["Native/" + folder] = 1;
    fake.strings["Native.SHA256/" + folder] = changes_fingerprint(Directory(root / folder).changes_snapshot());
}
struct NativeFixture {
    unsigned char* pages = nullptr;
    std::size_t page_size = 0;
    unsigned patches = 0, removed = 0;
    bool patch_active = false;
    std::string owner, replacement;
    static unsigned calls;
    static unsigned add(unsigned value) { ++calls; return value + 7; }
    __declspec(noinline) static void fault(std::uintptr_t address) {
        *reinterpret_cast<volatile unsigned char*>(address) = 1;
    }
    NativeFixture() {
        SYSTEM_INFO info{}; GetSystemInfo(&info); page_size = info.dwPageSize;
        pages = static_cast<unsigned char*>(VirtualAlloc(nullptr, page_size * 4, MEM_RESERVE, PAGE_NOACCESS));
        CHECK(pages && VirtualAlloc(pages, page_size * 3, MEM_COMMIT, PAGE_READWRITE));
        pages[0] = 42; pages[page_size] = 43; pages[page_size * 2] = 44;
        DWORD old = 0;
        CHECK(VirtualProtect(pages + page_size, page_size, PAGE_READONLY, &old));
        CHECK(VirtualProtect(pages + page_size * 2, page_size, PAGE_EXECUTE_READWRITE, &old));
    }
    ~NativeFixture() { if (pages) VirtualFree(pages, 0, MEM_RELEASE); }
    Requirements requirements() {
        Requirements r{this, [](void*, const auto&) { return std::string{}; },
            [](void* user, std::string_view name) -> Address {
                auto& f = *static_cast<NativeFixture*>(user);
                const auto p = reinterpret_cast<std::uintptr_t>(f.pages);
                if (name == "Test::Data") return {p, "verified"};
                if (name == "Test::Readonly") return {p + f.page_size, "verified"};
                if (name == "Test::Code") return {p + f.page_size * 2, "verified"};
                if (name == "Test::Reserved") return {p + f.page_size * 3, "verified"};
                if (name == "Test::Call") return {reinterpret_cast<std::uintptr_t>(&add), "verified"};
                if (name == "Test::Fault") return {reinterpret_cast<std::uintptr_t>(&fault), "verified"};
                return {0, "unresolved"};
            }};
        r.patch = [](void* user, std::string_view name, std::string_view bytes,
                     std::string_view owner, std::string& error) -> std::shared_ptr<void> {
            auto& f = *static_cast<NativeFixture*>(user);
            CHECK(name == "Test::Code");
            if (f.patch_active) { error = "conflict with Native Test"; return {}; }
            f.patch_active = true; ++f.patches; f.owner = owner; f.replacement = bytes;
            const auto before = f.pages[f.page_size * 2];
            f.pages[f.page_size * 2] = static_cast<unsigned char>(bytes[0]);
            return std::shared_ptr<void>(&f, [before](void* p) {
                auto& fixture = *static_cast<NativeFixture*>(p);
                fixture.pages[fixture.page_size * 2] = before;
                fixture.patch_active = false; ++fixture.removed;
            });
        };
        return r;
    }
};
unsigned NativeFixture::calls = 0;
void native_permissions(const fs::path& root) {
    CHECK(parse_manifest(native_manifest).native);
    for (const char* bad : {R"({"name":"x","version":"1","native":true})",
                           R"({"name":"x","version":"1","lua_api":2,"native":true})",
                           R"({"name":"x","version":"1","lua_api":3,"native":1})",
                           R"({"name":"x","version":"1","lua_api":3,"native":true,"native":false})"}) {
        bool refused = false; try { parse_manifest(bad); } catch (...) { refused = true; } CHECK(refused);
    }
    NativeFixture data;
    const std::string source = R"lua(
        assert(ffi == require('ffi') and bit == require('bit') and bit.band(3, 1) == 1)
        assert(not pcall(require, 'io') and not pcall(require, 'jit') and package == nil)
        -- API-3 reads remain available; Native approval does not imply Changes approval.
        assert(type(game.stats) == 'table' and type(game.stats.read) == 'function')
        assert(game.stats.add == nil and game.request == nil)
        bsx.log('native started')
    )lua";
    for (const std::string mode : {"missing", "hash-only", "flag-only", "changes-only", "stale",
                                   "renamed", "oversized-hash", "bad-snapshot", "valid", "data"}) {
        const auto dir = root / mode;
        script(dir, "native", source, native_manifest);
        Fake f;
        if (mode != "missing") approve_native(f, dir, "native");
        if (mode == "hash-only") f.settings.clear();
        if (mode == "flag-only") f.strings.clear();
        if (mode == "changes-only") { f.settings.clear(); f.strings.clear(); approve(f, dir, "native"); }
        if (mode == "stale") put(dir / "native/helper.lua", "-- added after approval");
        if (mode == "renamed") { f.settings.clear(); f.settings["Native/OtherFolder"] = 1; }
        if (mode == "oversized-hash") f.strings["Native.SHA256/native"] += "0";
        if (mode == "bad-snapshot") put(dir / "native/large.bin", std::string(8 * 1024 * 1024, 'x'));
        if (mode == "data") put(dir / "native/data/state.txt", "mutable");
        Host h(f.api, dir, data.requirements()); CHECK(h.start()); f.frame();
        const bool allowed = mode == "valid" || mode == "data";
        CHECK(f.logged("native started") == allowed);
        CHECK(h.status()[0].state == (allowed ? "on (native: safety promises off)"
            : mode == "bad-snapshot" ? "off: native tier not approved in BSX.Lua.dll.ini: "
                                       "script files are larger than 8 MB together, at 'main.lua'"
                                     : "off: native tier not approved in BSX.Lua.dll.ini"));
        if (allowed) CHECK(h.summary().find("native: safety promises off") != std::string::npos);
        if (mode != "bad-snapshot") CHECK(f.logged("native SHA-256:"));
    }
    const auto safe = root / "safe";
    for (int api = 1; api <= 3; ++api) {
        const auto folder = std::to_string(api);
        script(safe, folder, R"lua(
            assert(ffi == nil and cdal.patch == nil and not pcall(require, 'ffi') and not pcall(require, 'bit'))
            for _, n in ipairs({'u8','u16','u32','u64','f32','ptr'}) do assert(mem['write_'..n] == nil) end
            assert(type(bit.band) == 'function')
        )lua", "{\"name\":\"Safe\",\"version\":\"1\",\"lua_api\":" + folder +
                (api == 3 ? ",\"changes\":true}" : "}"));
    }
    Fake f; approve(f, safe, "3"); approve_native(f, safe, "1"); // A flag alone cannot opt a script in.
    Host h(f.api, safe); CHECK(h.start()); f.frame(); on(h, 3);

    // Native CDAL pointers and numeric read-helper results coexist in one state.
    const auto combined = root / "native-reads";
    ReadFixture reads;
    auto json = reads.manifest(); json.insert(1, "\"native\":true,");
    script(combined, "native", source + R"lua(
        assert(type(cdal.address('WorldSystem::sInstance')) == 'userdata')
        local actor = assert(game.player())
        assert(type(actor) == 'number' and type(game.stats(actor)) == 'number')
        assert(game.item_name(1980) == 'Money_Copper')
        assert(game.item_info(1980).max_stack == '9007199254740993')
        assert(game.stat_name(0) == 'Hp' and game.time().hour == 12)
        assert(game.weather().rain_base == 0.25)
        local value, why = game.stats.read(actor, 0)
        assert(value == nil and string.find(why, 'require [Lua] SnapshotProvider=1', 1, true))
    )lua", json);
    Fake both; approve_native(both, combined, "native");
    Host combined_host(both.api, combined, reads.requirements());
    CHECK(combined_host.start()); both.frame();
    CHECK(combined_host.status()[0].state == "on (native: safety promises off)");
}
void native_memory(const fs::path& root) {
    NativeFixture data;
    script(root, "native", R"lua(
        local p = assert(cdal.address('Test::Data'))
        assert(type(p) == 'userdata' and ffi.cast('uint8_t*', p)[0] == 42)
        assert(mem.read_u8(p) == 42)
        assert(mem.write_u8(p, 255) and mem.read_u8(p) == 255)
        assert(mem.write_u16(p, 65535) and ffi.cast('uint16_t*', p)[0] == 65535)
        assert(mem.write_u32(p, 4294967295) and mem.read_u32(p) == 4294967295)
        assert(mem.write_u64(p, '18446744073709551615') and mem.read_u64(p) == '18446744073709551615')
        assert(mem.write_u64(p, 123) and mem.read_u64(p) == '123')
        assert(mem.write_f32(p, 1.5) and mem.read_f32(p) == 1.5)
        assert(mem.write_ptr(p, p))
        local numeric = tonumber(ffi.cast('uintptr_t', p))
        assert(mem.read_ptr(p) == numeric)
        assert(mem.write_ptr(p, 0) and mem.read_ptr(p) == 0)
        assert(mem.write_u8(numeric, 42))
        for _, n in ipairs({'Readonly','Code','Reserved'}) do
            local q = assert(cdal.address('Test::'..n))
            local ok, why = mem.write_u8(q, 99)
            assert(ok == nil and string.find(why, 'non-executable', 1, true))
        end
        local ro = tonumber(ffi.cast('uintptr_t', cdal.address('Test::Readonly')))
        assert(mem.write_u32(ro - 1, 99) == nil) -- Preflight every page before touching any byte.
        assert(mem.read_u8(ro - 1) == 0)
        for _, n in ipairs({-1, 0.5, 256, math.huge, 0/0, '1'}) do assert(mem.write_u8(p, n) == nil) end
        assert(mem.write_u16(p, 65536) == nil and mem.write_u32(p, 4294967296) == nil)
        assert(mem.write_u64(p, '18446744073709551616') == nil)
        assert(mem.write_u64(p, '1\0') == nil and mem.write_u64(p, '-1') == nil)
        assert(mem.write_f32(p, 1e300) == nil and mem.write_f32(p, 0/0) == nil)
        assert(mem.write_u8(0, 1) == nil and mem.write_u8(1, 1) == nil)
        assert(cdal.address('Undeclared') == nil)
        local call = ffi.cast('unsigned(*)(unsigned)', assert(cdal.address('Test::Call')))
        assert(call(35) == 42)
        bsx.log('native memory ok')
    )lua", native_manifest);
    Fake f; approve_native(f, root, "native");
    Host h(f.api, root, data.requirements()); CHECK(h.start()); f.frame();
    CHECK(h.status()[0].state == "on (native: safety promises off)" && f.logged("native memory ok"));
    CHECK(data.pages[0] == 42 && data.pages[data.page_size] == 43 && data.pages[data.page_size * 2] == 44);
    CHECK(NativeFixture::calls == 1);

    // Ship the example unchanged and read a synthetic pointer slot, never game memory.
    const auto example = root / "example";
    const fs::path examples = BSX_LUA_EXAMPLES_DIR;
    fs::create_directories(example / "native_hello");
    for (const char* name : {"script.json", "main.lua"})
        fs::copy_file(examples / "native_hello" / name, example / "native_hello" / name);
    std::uintptr_t slot = 123;
    Requirements r{&slot, [](void*, const auto&) { return std::string{}; },
        [](void* user, std::string_view name) -> Address {
            CHECK(name == "WorldSystem::sInstance"); return {reinterpret_cast<std::uintptr_t>(user), "verified"};
        }};
    Fake example_fake; approve_native(example_fake, example, "native_hello");
    Host example_host(example_fake.api, example, r); CHECK(example_host.start()); example_fake.frame();
    CHECK(example_fake.logged("native_hello: pointer slot = 123ULL"));
    CHECK(slot == 123);
}
void native_patches(const fs::path& root) {
    NativeFixture data;
    const std::string source = R"lua(
        assert(cdal.patch('Undeclared', '\144') == nil)
        assert(cdal.patch('Test::Code', '') == nil and cdal.patch('Test::Code', string.rep('x', 4097)) == nil)
        assert(cdal.patch('Test::Code', '\144\0'))
        local ok, why = cdal.patch('Test::Code', '\144')
        assert(ok == nil and why == 'conflict with Native Test')
        bsx.on('save_load', function() bsx.log('old event') end)
        bsx.after(0, function() bsx.log('old timer') end)
        function on_unload() bsx.log('old unload') end
        keep = ffi.gc(ffi.new('int[1]'), function() error('must not finalize after stop') end)
        local mt = {__gc = function() while true do end end}
        local ct = ffi.metatype('struct {int x;}', mt)
        keep2 = ct(); mt.__gc = function() while true do end end
        bsx.log('patched')
    )lua";
    script(root, "native", source, native_manifest);
    Fake f; approve_native(f, root, "native");
    {
        Host h(f.api, root, data.requirements()); CHECK(h.start()); f.frame();
        CHECK(f.logged("patched") && data.patches == 1 && data.removed == 0);
        CHECK(data.owner == "Native Test" && data.replacement == std::string("\x90\0", 2));
        CHECK(data.pages[data.page_size * 2] == 0x90);
        HostTestAccess::flush_watcher(h); // drain startup's data/ creation before the edit
        bsx_save_load_event event{}; event.struct_size = sizeof event;
        f.send(BSX_EVENT_SAVE_LOAD, &event);
        put(root / "native/main.lua", "error('replacement must not start before approval')");
        // Watch notifications must revoke before debounce and before queued work.
        std::this_thread::sleep_for(std::chrono::milliseconds(30)); f.frame(2);
        CHECK(h.status()[0].state == "off: native tier not approved in BSX.Lua.dll.ini");
        CHECK(data.removed == 1 && data.pages[data.page_size * 2] == 44);
        CHECK(!f.logged("old event") && !f.logged("old timer") && !f.logged("old unload"));
        HostTestAccess::settle(h, "native"); f.frame(3);
        CHECK(h.status()[0].state == "off: native tier not approved in BSX.Lua.dll.ini");
        CHECK(!f.logged("replacement must not start"));
    }
    // Fresh approval starts the replacement, and normal host teardown restores its patch.
    put(root / "native/main.lua", "assert(cdal.patch('Test::Code', '\\144'))");
    approve_native(f, root, "native");
    { Host h(f.api, root, data.requirements()); CHECK(h.start()); f.frame(4); CHECK(data.patch_active); }
    CHECK(data.removed == 2 && !data.patch_active && data.pages[data.page_size * 2] == 44);
}
void native_faults(const fs::path& root) {
    NativeFixture data;
    const std::string call = "ffi.cast('void(*)(uintptr_t)', cdal.address('Test::Fault'))(1)";
    const std::vector<std::pair<std::string, std::string>> cases{
        {"startup", call}, {"pcall", "pcall(function() " + call + " end); bsx.log('swallowed')"},
        {"coroutine", "coroutine.resume(coroutine.create(function() " + call + " end)); bsx.log('swallowed')"},
        {"read", "bsx.log(ffi.cast('volatile uint8_t*', 1)[0])"},
        {"frame", "bsx.on('frame', function() " + call + " end)"},
        {"timer", "bsx.after(0, function() " + call + " end)"},
        {"jit", "local p=ffi.cast('volatile uint8_t*', cdal.address('Test::Data')); "
                "local function hot(q,n) local x=0; for i=1,n do x=x+q[0] end; return x end; "
                "assert(hot(p,10000)>0); bsx.on('frame',function() hot(ffi.cast('volatile uint8_t*',1),10000) end)"}
    };
    for (const auto& [name, body] : cases) {
        const auto dir = root / name;
        script(dir, "native", "assert(cdal.patch('Test::Code', '\\144')); " + body, native_manifest);
        script(dir, "safe", "bsx.on('frame',function() bsx.log('safe continues') end)");
        Fake f; approve_native(f, dir, "native");
        Host h(f.api, dir, data.requirements()); CHECK(h.start()); f.frame(); f.frame(2);
        CHECK(h.status()[0].state.find("off: native fault 0xC0000005 during callback at ") == 0);
        CHECK(h.status()[0].state.find("+0x") != std::string::npos || h.status()[0].state.find("module unavailable") != std::string::npos);
        CHECK(h.status()[0].state.find("access=") != std::string::npos);
        CHECK(h.status()[0].error_count == 1);
        CHECK(h.status()[0].last_error.find("location unavailable") != std::string::npos);
        CHECK(h.status()[1].state == "on" && f.logged("safe continues") && !f.logged("swallowed"));
        CHECK(!data.patch_active && data.pages[data.page_size * 2] == 44);
        f.frame(3); CHECK(h.status()[1].state == "on");
        std::cout << name << ": " << h.status()[0].state << '\n';
    }
}
void native_limits(const fs::path& root) {
    NativeFixture data;
    for (const std::string mode : {"memory", "interpreted", "jit"}) {
        const auto dir = root / mode;
        script(dir, "native", mode == "memory" ? "local a=ffi.new('uint8_t[?]', 2*1024*1024)" :
            "local function hot(n) local x=0; for i=1,n do x=x+i end; return x end; assert(hot(10000)>0); "
            "bsx.on('frame',function(e) if e.frame==2 then hot(1e300) end end)", native_manifest);
        Fake f; approve_native(f, dir, "native");
        Limits limits; limits.memory_bytes = 1024 * 1024; limits.enable_jit = mode == "jit";
        Host h(f.api, dir, data.requirements(), limits); CHECK(h.start()); f.frame();
        if (mode != "memory") { CHECK(!HostTestAccess::compiled(h)); f.frame(2); }
        off(h, mode == "memory" ? "memory cap" : "time limit");
        CHECK(h.status()[0].peak_memory <= limits.memory_bytes);
    }
}
void native_finalizers(const fs::path& root) {
    NativeFixture data;
    for (const std::string mode : {"gc", "metatype", "fault", "normal"}) {
        const auto dir = root / mode;
        const auto body = mode == "normal" ? "bsx.log('finalized ' .. tonumber(p[0]))" : mode == "fault" ?
            "ffi.cast('void(*)(uintptr_t)',cdal.address('Test::Fault'))(1)" : "while true do end";
        const auto make = mode == "metatype" ?
            "keep=ffi.metatype('struct {int x;}', {__gc=function(p) " + std::string(body) + " end})()" :
            "keep=ffi.gc(ffi.new('int[1]',42),function(p) " + std::string(body) + " end)";
        script(dir, "native", make + R"lua(
            bsx.on('frame',function(e)
                if e.frame==2 then keep=nil; collect_for_test(); bsx.log('after collector') end
            end)
        )lua", native_manifest);
        Fake f; approve_native(f, dir, "native");
        Host h(f.api, dir, data.requirements()); CHECK(h.start()); f.frame();
        HostTestAccess::install_gc_probe(h); f.frame(2);
        CHECK(f.logged("after collector"));
        if (mode == "normal") CHECK(f.logged("finalized 42") && h.status()[0].state == "on (native: safety promises off)");
        else off(h, mode == "fault" ? "native fault" : "time limit");
    }
}
