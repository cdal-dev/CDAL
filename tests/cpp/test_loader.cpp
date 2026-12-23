// loader.hpp on its own: no cdal.hpp, no cdal.lib. Each case runs in a process of its own, because a cdal.dll
// that passes stays loaded. Usage: cdal_loader_tests <case> [folder with the fake cdal.dll folders]
#include <cdal/loader.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

using cdal::loader::Status;
using cdal::loader::Version;

static int failures = 0;
static void check(bool ok, const char* what, const std::string& detail = {}) {
    if (ok) return;
    std::fprintf(stderr, "FAILED: %s (%s)\n", what, detail.c_str());
    ++failures;
}

static bool same(Version a, Version b) { return !(a < b) && !(b < a); }

static void version() {
    Version v;
    check(cdal::loader::parse_version("0.9.2", v) && same(v, {0, 9, 2}), "three numbers", v.str());
    check(cdal::loader::parse_version("0.11.0-dev", v) && same(v, {0, 11}), "text after the version", v.str());
    v = {7, 7, 7};
    for (const char* bad : {"", "0", "0.9", "0.9.", "v0.9.2", "0..2", "-1.0.0", "0.999999.0"})
        check(!cdal::loader::parse_version(bad, v), "not a version", bad);
    check(!cdal::loader::parse_version(nullptr, v), "no text");
    check(same(v, {7, 7, 7}), "a bad version leaves the output alone", v.str());
    check(Version{0, 9, 2} < Version{0, 10}, "0.9.2 is older than 0.10.0");
    check(!(Version{0, 10} < Version{0, 9, 2}), "0.10.0 is not older than 0.9.2");
    check(Version{0, 9} < Version{1}, "0.9.0 is older than 1.0.0");
#ifndef _WIN32
    const auto r = cdal::loader::load({0, 9});
    check(!r && r.status == Status::NotFound && !r.message.empty(), "no cdal.dll outside Windows", r.message);
    check(CDAL_FUNCTION(r, cdal_init) == nullptr, "no functions without cdal.dll");
#endif
}

#ifdef _WIN32
static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

static void with_dll(const std::string& name, const std::filesystem::path& root) {
    const auto dir = [&](const char* folder) { return (root / folder).wstring(); };
    const auto refused = [&](const cdal::loader::Runtime& r, Status status, const char* text) {
        check(!r && r.status == status, "refused for the right reason", r.message);
        check(has(r.message, text), text, r.message);
        check(has(r.message, "https://github.com/cdal-dev/CDAL/releases"), "says where to get CDAL", r.message);
        check(!r.module && !CDAL_FUNCTION(r, cdal_init), "gives no functions");
        check(!::GetModuleHandleW(L"cdal.dll"), "leaves the refused DLL unloaded");
    };

    if (name == "none") {
        refused(cdal::loader::load({0, 9}), Status::NotFound, "Install CDAL 0.9.0 or newer");  // the exe's own folder
        refused(cdal::loader::load({0, 9}, {}, dir("no such folder")), Status::NotFound, "not installed");
    } else if (name == "damaged") {
        std::filesystem::create_directories(root / "damaged");
        std::ofstream(root / "damaged" / "cdal.dll", std::ios::binary) << "not a DLL";
        // Without this, a build machine that hides Windows' error boxes would hide the mistake too.
        ::SetErrorMode(0);
        const auto r = cdal::loader::load({0, 9}, {}, dir("damaged"));
        refused(r, Status::LoadFailed, "could not load it (error ");
        check(r.win32_error == ERROR_BAD_EXE_FORMAT, "keeps Windows' error", std::to_string(r.win32_error));
    } else if (name == "new") {
        ::SetErrorMode(0);
        ::SetThreadErrorMode(SEM_NOGPFAULTERRORBOX, nullptr);
        refused(cdal::loader::load({0, 10}, {}, dir("new")), Status::TooOld, "CDAL 0.9.2 is too old");
        const auto r = cdal::loader::load({0, 9, 2}, {"cdal_init"}, dir("new"));
        check(r && r.message.empty() && r.version == "0.9.2" && r.api == 9, "accepts the exact version", r.message);
        const auto mode_at_load = r.function<std::uint32_t (*)()>("fake_mode_at_load");
        check(mode_at_load && (mode_at_load() & SEM_FAILCRITICALERRORS), "no Windows error box while it loads");
        check(::GetThreadErrorMode() == SEM_NOGPFAULTERRORBOX, "puts the thread's error mode back");
        const auto init = CDAL_FUNCTION(r, cdal_init);
        check(init && init() == CDAL_OK, "gives functions by name");
        check(!CDAL_FUNCTION(r, cdal_hook_function), "null for a function this cdal.dll lacks");
        check(std::filesystem::equivalent(r.path, root / "new" / "cdal.dll"), "says which file");
        ::FreeLibrary(static_cast<HMODULE>(r.module));
        ::FreeLibrary(static_cast<HMODULE>(r.module));
        check(::GetModuleHandleW(L"cdal.dll") == r.module, "stays loaded");
    } else if (name == "old") {
        refused(cdal::loader::load({0, 6}, {}, dir("old")), Status::TooOld, "Install CDAL 0.6.0 or newer");
        check(static_cast<bool>(cdal::loader::load({0, 5}, {}, dir("old"))), "old enough for a mod that needs less");
    } else if (name == "ancient") {
        refused(cdal::loader::load({}, {}, dir("ancient")), Status::TooOld, "Install CDAL 0.2.1 or newer");
    } else if (name == "other") {
        refused(cdal::loader::load({0, 9}, {}, dir("other")), Status::NotCdal, "Install the newest CDAL");
    } else if (name == "function") {
        refused(cdal::loader::load({0, 9}, {"cdal_init", "cdal_hook_group"}, dir("new")), Status::MissingFunction,
                "has no function cdal_hook_group");
    } else if (name == "loaded") {
        // Another mod loaded one first: that copy is used, whatever the folder holds.
        const HMODULE first = ::LoadLibraryW((root / "new" / "cdal.dll").c_str());
        const auto r = cdal::loader::load({0, 9}, {}, dir("old"));
        check(first && r && r.module == first && r.version == "0.9.2", "uses the loaded cdal.dll", r.message);
    } else {
        check(false, "known case", name);
    }
}
#endif

int main(int argc, char** argv) {
    const std::string name = argc > 1 ? argv[1] : "";
    if (name == "version") version();
#ifdef _WIN32
    else if (argc > 2) with_dll(name, argv[2]);
#endif
    else return 2;
    if (!failures) std::puts("loader: ok");
    return failures ? 1 : 0;
}
