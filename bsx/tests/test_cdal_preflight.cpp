// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/cdal_preflight.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                                    \
        }                                                                                \
    } while (0)

static std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    CHECK(argc >= 5);
    const fs::path scratch = fs::path(argv[1]);
    const fs::path bsx_asi = fs::path(argv[2]);
    const fs::path old_cdal = fs::path(argv[3]);
    const fs::path real_cdal = fs::path(argv[4]);

    std::error_code ec;
    fs::remove_all(scratch, ec);
    fs::create_directories(scratch, ec);

    // 1. BSX.asi must load without cdal.dll present beside it (delay-loaded).
    {
        const fs::path iso = scratch / "isolated";
        fs::create_directories(iso, ec);
        const fs::path copied_asi = iso / "BSX.asi";
        fs::copy_file(bsx_asi, copied_asi, fs::copy_options::overwrite_existing);
        HMODULE mod = ::LoadLibraryExW(copied_asi.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        CHECK(mod != nullptr);
        ::FreeLibrary(mod);
    }

    // 2. Missing cdal.dll fails preflight cleanly.
    {
        const auto res = bsx::preflight::check_cdal_at_path(scratch / "missing" / "cdal.dll", "0.4.0", false);
        CHECK(!res.ok);
        CHECK(res.error.find("was not found") != std::string::npos);
        CHECK(res.error.find("same release") != std::string::npos);
    }

    // 3. Outdated cdal.dll missing required exports fails preflight and names version + missing export.
    {
        const auto res = bsx::preflight::check_cdal_at_path(old_cdal, "0.4.0", false);
        CHECK(!res.ok);
        CHECK(res.error.find("0.1.0") != std::string::npos);
        CHECK(res.error.find("missing cdal_init") != std::string::npos);
    }

    // 3b. A damaged cdal.dll is reported and shows no Windows error box, which would hold this test (PF-832b).
    {
        const fs::path damaged = scratch / "damaged" / "cdal.dll";
        fs::create_directories(damaged.parent_path(), ec);
        {
            std::ofstream out(damaged, std::ios::binary);
            out << "MZ, but not a DLL";
        }
        ::SetThreadErrorMode(SEM_NOGPFAULTERRORBOX, nullptr);
        const auto res = bsx::preflight::check_cdal_at_path(damaged, "0.4.0", false);
        CHECK(!res.ok);
        CHECK(res.error.find("could not load cdal.dll (win32 error ") != std::string::npos);
        CHECK(::GetThreadErrorMode() == SEM_NOGPFAULTERRORBOX);

        const HMODULE old = bsx::load_library_quiet(old_cdal.c_str(), LOAD_WITH_ALTERED_SEARCH_PATH);
        CHECK(old != nullptr);
        const auto mode_at_load = reinterpret_cast<unsigned (*)()>(
            reinterpret_cast<void*>(::GetProcAddress(old, "stub_mode_at_load")));
        CHECK(mode_at_load && (mode_at_load() & SEM_FAILCRITICALERRORS));
        CHECK(::GetThreadErrorMode() == SEM_NOGPFAULTERRORBOX);
        ::FreeLibrary(old);
        ::SetThreadErrorMode(0, nullptr);
    }

    // 4. Current cdal.dll passes preflight.
    {
        const auto res = bsx::preflight::check_cdal_at_path(real_cdal, "0.4.0", false);
        CHECK(res.ok);
        CHECK(res.module != nullptr);
        if (res.loaded_here) ::FreeLibrary(res.module);
    }

    // 5. write_preflight_log writes bsx.log and rotates prior log to bsx.old.log.
    {
        const fs::path bsx_dir = scratch / "BSX";
        fs::create_directories(bsx_dir, ec);
        {
            std::ofstream old(bsx_dir / "bsx.log", std::ios::binary);
            old << "previous session\n";
        }
        CHECK(bsx::preflight::write_preflight_log(bsx_dir, "missing cdal.dll test"));
        CHECK(read_text(bsx_dir / "bsx.old.log") == "previous session\n");
        const std::string cur = read_text(bsx_dir / "bsx.log");
        CHECK(cur.find("error [BSX] missing cdal.dll test") != std::string::npos);
    }

    std::printf("bsx_cdal_preflight: ok\n");
    return 0;
}
