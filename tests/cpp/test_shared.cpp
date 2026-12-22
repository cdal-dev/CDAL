// The header in CDAL_SHARED mode, routed through the shared runtime's C ABI.
#define CDAL_SHARED
#include <cdal/cdal.hpp>
#include <cdal/ids.hpp>

#include <cstdio>
#include <fstream>
#include <iterator>

static_assert(cdal::ids::WorldSystem::sInstance == 1, "ids.hpp is generated from db/symbols");

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path dir = argv[1];
    std::ifstream f(dir / "fixture.exe", std::ios::binary);
    std::vector<std::uint8_t> img{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};

    cdal::Options opt;
    opt.directory = dir / "exact";
    opt.module_base = img.data();
    opt.module_size = img.size();
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) {
            std::fprintf(stderr, "FAILED: %s (%s)\n", what, cdal::last_error().c_str());
            ++failures;
        }
    };
    check(cdal::check_contract(2, 1) == cdal::Contract::Unproven, "contracts are unproven before init");
    check(cdal::init(opt), "init");
    check(cdal::check_contract(2, 1) == cdal::Contract::Same && cdal::check_contract(2, 2) == cdal::Contract::Changed &&
              cdal::check_contract("layout:Actor", 2) == cdal::Contract::Same && cdal::check_contract(3, 1) == cdal::Contract::Unproven,
          "cdal::check_contract asks cdal.dll");
    check(cdal::build() == "fixture-1.0", "build");
    check(cdal::address(4) == reinterpret_cast<std::uintptr_t>(img.data()) + 0x1300, "address");
    check(cdal::address("Test::vtable") == reinterpret_cast<std::uintptr_t>(img.data()) + 0x2100, "address by name");
    check(cdal::value(9) == 0x1A8u, "value");
    std::error_code ec;
    std::filesystem::remove(dir / "exact" / "hooks.log", ec);
    std::string missing;
    check(!cdal::require({4, 6}, &missing) && missing.find("Test::Missing") != std::string::npos, "require");

    // Feature states (C API 6). A failed require is recorded under the module that called it, once.
    auto row = [](const char* feature, const char* owner = nullptr) {
        cdal_feature_info info{};
        for (uint32_t i = 0, n = cdal_feature_count(); i < n; ++i) {
            info = {};
            info.struct_size = sizeof info;
            if (cdal_feature_at(i, &info) == CDAL_OK && std::string(info.feature) == feature &&
                (!owner || std::string(info.owner) == owner))
                return info;
        }
        return cdal_feature_info{};
    };
    check(cdal_feature_count() == 1, "a failed require is in the feature table");
    cdal_feature_info a = row("");
    check(a.state == CDAL_FEATURE_OFF && std::string(a.reason).find("missing on fixture-1.0: Test::Missing") == 0,
          "failed require row");
#ifdef _WIN32
    check(a.module && std::string(a.module) == "cdal_shared_tests.exe", "failed require names the calling module");
#endif
    check(!cdal::require({6, 4}) && cdal_feature_count() == 1, "the same failed require is recorded once");
    cdal_feature_info out{};
    out.struct_size = sizeof out;
    check(cdal_feature_at(1, &out) == CDAL_E_ARGS, "feature_at out of range");
    cdal_feature_report report{};
    report.struct_size = sizeof report;
    report.owner = "SharedMod";
    report.feature = "Bad";
    report.state = 7;
    check(cdal_report_feature(&report) == CDAL_E_ARGS, "a report needs a valid state");
    report.state = CDAL_FEATURE_ON;
    report.owner = "";
    check(cdal_report_feature(&report) == CDAL_E_ARGS, "a report needs an owner");
    // An older cdal.dll has no cdal_report_feature: cdal::Feature then reports nothing.
    check(cdal::detail::find_report_feature(L"kernel32.dll") == nullptr, "no reporter in a module without one");
    check(cdal::detail::find_report_feature(L"cdal-no-such-module.dll") == nullptr, "no reporter without the module");
#ifdef _WIN32
    check(cdal::detail::find_report_feature() != nullptr, "cdal.dll has the reporter");
    cdal::Feature travel{"SharedMod", "Fast travel"};
    check(!travel.require({4, 6}) && !travel.is_on() && travel.error_code() == cdal::FeatureError::MissingId,
          "feature require fails with MissingId");
    check(cdal_feature_count() == 1, "the named feature takes over the failed require's row");
    a = row("Fast travel", "SharedMod");
    check(a.state == CDAL_FEATURE_OFF && std::string(a.reason).find("missing on fixture-1.0: ") == 0 &&
          std::string(a.module) == "cdal_shared_tests.exe" && a.error_code == CDAL_FEATURE_ERR_MISSING_ID,
          "named feature row");
    travel.off("hook refused: overlaps another mod", cdal::FeatureError::HookConflict);
    check(std::string(row("Fast travel").reason) == "hook refused: overlaps another mod" &&
          row("Fast travel").error_code == CDAL_FEATURE_ERR_HOOK_CONFLICT,
          "off() updates the reason and error_code");
    travel.on();
    check(row("Fast travel").state == CDAL_FEATURE_ON && !*row("Fast travel").reason &&
          row("Fast travel").error_code == CDAL_FEATURE_ERR_NONE &&
          travel.error_code() == cdal::FeatureError::None,
          "on() clears the reason and error_code");
    cdal::Feature lookups{"SharedMod", "Lookups"};
    check(lookups.require({4}) && lookups.is_on(), "feature require succeeds");
    check(cdal_feature_count() == 2 && row("Lookups").state == CDAL_FEATURE_ON, "a feature that is on is listed too");
    lookups.on();
    check(cdal_feature_count() == 2, "the same report again changes nothing");
    std::ifstream logf(dir / "exact" / "hooks.log");
    const std::string log((std::istreambuf_iterator<char>(logf)), std::istreambuf_iterator<char>());
    auto count = [&](const std::string& what) {
        int n = 0;
        for (auto at = log.find(what); at != std::string::npos; at = log.find(what, at + 1)) ++n;
        return n;
    };
    check(count("cdal_shared_tests.exe: require failed on fixture-1.0: Test::Missing") == 1, "hooks.log: one require line");
    check(count("feature off: SharedMod / Fast travel (cdal_shared_tests.exe): missing on fixture-1.0: ") == 1,
          "hooks.log: feature off");
    check(count("[missing_id]") >= 1, "hooks.log: missing_id error tag");
    check(count("feature off: SharedMod / Fast travel (cdal_shared_tests.exe): hook refused: overlaps another mod [hook_conflict]") == 1,
          "hooks.log: off() with a reason and error_code");
    check(count("feature on: SharedMod / Fast travel (cdal_shared_tests.exe)") == 1, "hooks.log: on()");
    check(count("feature on: SharedMod / Lookups (cdal_shared_tests.exe)") == 1, "hooks.log: on once");
#endif
    check(cdal::Relocation<const std::uint8_t*>(4).get()[0] == 0x40, "relocation");
    const auto base = reinterpret_cast<std::uintptr_t>(img.data());
    check(cdal::find_vtable("test::Base") == base + 0x2548, "find_vtable");
    const std::uintptr_t object = base + 0x2348;
    const char* name = cdal::class_name(&object);
    check(name && std::string(name) == ".?AVFixture@test@@", "class_name");

    std::ifstream pf(dir / "pack-new.exe", std::ios::binary);
    std::vector<std::uint8_t> pimg{std::istreambuf_iterator<char>(pf), std::istreambuf_iterator<char>()};
    const auto pbase = reinterpret_cast<std::uintptr_t>(pimg.data());
    opt.directory = dir / "pack" / "exact";
    opt.module_base = pimg.data();
    opt.module_size = pimg.size();
    cdal::Pack pack;
    check(!pack.ready() && pack.address(1) == 0, "pack before open");
    check(pack.open("test-pack", opt), "pack open");
    check(pack.exact_match() && pack.build() == "fixture-2.0", "pack build");
    check(pack.address("Pack::LoadGlobal") == pbase + 0x1180, "pack address by name");
    check(pack.status(3) == cdal::Status::Verified && pack.address(3) == pbase + 0x1387, "pack verified site");
    check(pack.status(4) == cdal::Status::Missing && pack.address(4) == 0, "pack changed site");
    check(!pack.require({1, 5}, &missing) && missing.find("Pack::Gone") != std::string::npos, "pack require");
    auto unnamed_with = [](const char* prefix) {
        cdal_feature_info info{};
        for (uint32_t i = 0, n = cdal_feature_count(); i < n; ++i) {
            info = {};
            info.struct_size = sizeof info;
            if (cdal_feature_at(i, &info) == CDAL_OK && !*info.feature &&
                std::string(info.reason).find(prefix) == 0)
                return info;
        }
        return cdal_feature_info{};
    };
    const cdal_feature_info pack_row = unnamed_with("missing on fixture-2.0 in pack test-pack: Pack::Gone");
    check(pack_row.state == CDAL_FEATURE_OFF && std::string(pack_row.reason).find("Pack::Gone") != std::string::npos,
          "a failed pack require is recorded with the pack's name");
#ifndef _WIN32
    // On non-Windows the earlier main require({4, 6}) also stays unnamed; verify {1, 5} didn't overwrite it.
    check(row("") .state == CDAL_FEATURE_OFF && cdal_feature_count() == 2,
          "pack require gets its own row distinct from main IDs");
#endif
    // Cross-database non-collision: failing main require({1, 5}) must not collide with pack's failed {1, 5} row.
    check(!cdal::require({1, 999999}), "main require with missing ID fails");
    {
        // The same pack require succeeds later (on the build where the pack has the site): back on.
        cdal::Options old = opt;
        old.module_base = img.data();
        old.module_size = img.size();
        cdal::Pack again;
        check(again.open("test-pack", old) && again.require({1, 5}), "pack require on the older build");
        // Both unnamed rows from pack require (fixture-2.0) and main {1, 999999} behave independently.
        bool pack_back_on = false;
        for (uint32_t i = 0, n = cdal_feature_count(); i < n; ++i) {
            cdal_feature_info info{};
            info.struct_size = sizeof info;
            if (cdal_feature_at(i, &info) == CDAL_OK && !*info.feature && info.state == CDAL_FEATURE_ON && !*info.reason)
                pack_back_on = true;
        }
        check(pack_back_on, "a later successful pack require switches its own row on");
    }
    check(cdal::address(4) == base + 0x1300, "main database untouched");
    {
        cdal::ScopedCrashContext outer("outer-ctx");
        {
            cdal::ScopedCrashContext inner("inner-ctx");
        }
    }
#ifdef _WIN32
    {   // A context another mod set around this one is back afterwards.
        char text[192];
        auto now = [&] { return cdal_get_crash_context(text, sizeof text) ? std::string(text) : std::string("?"); };
        cdal_set_crash_context("their-ctx");
        {
            cdal::ScopedCrashContext outer("outer-ctx");
            check(now() == "outer-ctx", "scoped crash context");
            {
                cdal::ScopedCrashContext inner("inner-ctx");
                check(now() == "inner-ctx", "nested crash context");
            }
            check(now() == "outer-ctx", "the outer crash context is back");
        }
        check(now() == "their-ctx", "another mod's crash context is back");
        cdal_set_crash_context(nullptr);
    }
#endif
    cdal::Pack bad;
    check(!bad.open("Bad Name", opt) && bad.last_error().find("pack name") != std::string::npos, "bad pack name");
    if (!failures) std::puts("all shared-mode tests passed");
    return failures ? 1 : 0;
}
