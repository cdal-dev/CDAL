// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Version ranges, optional dependencies and conflicts in script.json.
std::string version_manifest(const std::string& name, const std::string& version, const std::string& rest = "") {
    return R"({"name":")" + name + R"(","version":")" + version + R"(","lua_api":4)" + rest + "}";
}
void versions(const fs::path& root) {
    {
        const auto m = parse_manifest(version_manifest("x", "1",
            R"(,"requires":["lib >=1.2 <2","plain"],"needs_plugins":["My Plugin >=0.3"],"optional":["extra"],"conflicts":["old <3"])"));
        CHECK((m.requires == std::vector<std::string>{"lib", "plain"}) && m.plugins == std::vector<std::string>{"My Plugin"});
        CHECK(m.script_versions.size() == 1 && m.script_versions[0].min == "1.2" && m.script_versions[0].below == "2");
        CHECK(m.plugin_versions.size() == 1 && m.optional.size() == 1 && m.conflicts.size() == 1 && m.conflicts[0].below == "3");
        for (const auto& [rest, expected] : std::vector<std::pair<std::string, std::string>>{
                 {R"(,"requires":["lib > 1"])", "expected Name, Name >=1.2"},
                 {R"(,"conflicts":["lib >=2 <1"])", "key 'conflicts': 'lib >=2 <1'"},
                 {R"(,"optional":["lib >=1","lib <2"])", "'lib' is listed twice"},
                 {R"(,"optional":"lib")", "array of at most 128"}}) {
            std::string error;
            try { parse_manifest(version_manifest("x", "1", rest)); } catch (const std::runtime_error& e) { error = e.what(); }
            if (error.find(expected) == error.npos) std::cerr << rest << ": " << error << '\n';
            CHECK(error.find(expected) != error.npos);
        }
        std::string error;
        try { parse_manifest(R"({"name":"x","version":"1","lua_api":3,"optional":["lib"]})"); } catch (const std::runtime_error& e) { error = e.what(); }
        CHECK(error == "optional requires lua_api 4");
    }

    const auto add = [&](const char* folder, const std::string& version, const std::string& rest = "") {
        script(root, folder, "bsx.log('ran " + std::string(folder) + "')", version_manifest(folder, version, rest));
    };
    // Folder names sort against the order these have to load in.
    add("z_lib", "1.4.2");
    add("a_fits", "1", R"(,"requires":["z_lib >=1.4 <2"])");
    add("b_newer", "1", R"(,"requires":["z_lib >=1.5"])");
    add("c_optional", "1", R"(,"optional":["z_lib >=1.5","not_there >=1","Present >=2","b_newer"])");
    add("d_conflicts", "1", R"(,"conflicts":["z_lib <1.5","a_fits >=2","not_there","b_newer","Other Plugin"])");
    add("e_plugin", "1", R"(,"needs_plugins":["Present >=1"])");
    add("f_old_plugin", "1", R"(,"needs_plugins":["Present >=1.9"])");
    // Optional scripts that name each other both load.
    add("g_pair", "1", R"(,"optional":["h_pair"])");
    add("h_pair", "1", R"(,"optional":["g_pair"])");

    Fake fake;
    fake.api.plugin_count = [] { return 2u; };
    fake.api.plugin_at = [](uint32_t i, bsx_plugin_status* out) {
        out->name = i ? "Present" : "Absent"; out->version = "1.5"; out->state = i ? BSX_PLUGIN_LOADED : BSX_PLUGIN_DISABLED;
        return BSX_OK;
    };
    Host host(fake.api, root);
    CHECK(host.start());
    fake.frame(1);
    const auto state = [&](const std::string& folder) {
        for (const auto& s : host.status()) if (s.folder == folder) return s.state;
        return std::string("no such script");
    };
    const auto shown = [&](const std::string& folder) {
        const auto* service = host.script_status_service();
        uint32_t count = 0;
        CHECK(service->count(service->context, &count) == BSX_OK);
        for (uint32_t i = 0; i < count; ++i) {
            bsx_status_row_v1 row{};
            if (service->at(service->context, i, &row) == BSX_OK && row.file == "scripts/" + folder) return std::string(row.status);
        }
        return std::string();
    };
    const auto ran = [&](const std::string& folder) {
        const auto it = std::find_if(fake.logs.begin(), fake.logs.end(), [&](const auto& l) { return l.find("ran " + folder) != l.npos; });
        CHECK(it != fake.logs.end());
        return it - fake.logs.begin();
    };
    for (const char* folder : {"z_lib", "a_fits", "c_optional", "d_conflicts", "e_plugin", "g_pair", "h_pair"}) {
        if (state(folder) != "on") std::cerr << folder << ": " << state(folder) << '\n';
        CHECK(state(folder) == "on");
    }
    CHECK(state("b_newer") == "off: needs script z_lib 1.5 or newer, but version 1.4.2 is installed");
    CHECK(state("f_old_plugin") == "off: needs plugin Present 1.9 or newer, but version 1.5 is installed");
    CHECK(ran("z_lib") < ran("a_fits") && ran("z_lib") < ran("c_optional"));
    CHECK(fake.logged("[c_optional] is made for z_lib 1.5 or newer, but version 1.4.2 is installed"));
    CHECK(fake.logged("[c_optional] is made for Present 2 or newer, but version 1.5 is installed"));
    CHECK(fake.logged("[d_conflicts] has a known conflict with z_lib older than 1.5, and version 1.4.2 is installed"));
    CHECK(!fake.logged("not_there") && !fake.logged("conflict with a_fits") && !fake.logged("conflict with b_newer"));
    CHECK(shown("c_optional").find("is made for z_lib 1.5 or newer") != std::string::npos);
    CHECK(shown("d_conflicts").find("known conflict with z_lib") != std::string::npos);
    CHECK(shown("a_fits") == "errors=0; on (read-only)" || shown("a_fits").find("z_lib") == std::string::npos);

    // Updating the library reloads the scripts that name it, also the optional ones, and clears the notes.
    fake.logs.clear();
    add("z_lib", "1.6");
    HostTestAccess::settle(host, "z_lib");
    fake.frame(2);
    CHECK(state("b_newer") == "on" && state("z_lib") == "on");
    CHECK(ran("z_lib") < ran("c_optional"));
    CHECK(shown("c_optional").find("z_lib") == std::string::npos);
    CHECK(shown("d_conflicts").find("z_lib") == std::string::npos);
    // b_newer runs now, and d_conflicts names it, although d_conflicts wasn't reloaded.
    CHECK(shown("d_conflicts").find("known conflict with b_newer, and version 1 is installed") != std::string::npos);
}
