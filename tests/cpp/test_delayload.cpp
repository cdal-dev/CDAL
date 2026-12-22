// A mod's usual headers on a delay-loaded cdal.dll. Without arguments no cdal.dll can be found: the mod must
// start, get the reason and exit cleanly. With <cdal.dll's folder> <fixture folder> everything works as linked.
#define CDAL_SHARED
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/loader.hpp>

#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

// Their destructors run at exit and must not call a cdal.dll that isn't there.
static cdal::Pack g_pack;
static cdal::hooks::FunctionHook<int (*)()> g_hook;

int main(int argc, char** argv) {
    const std::filesystem::path dll_dir = argc > 1 ? argv[1] : "";
    const auto runtime = cdal::loader::load({0, 9}, {}, dll_dir.wstring());
    if (argc < 3) {
        std::printf("%s\n", runtime.message.c_str());
        return !runtime && runtime.status == cdal::loader::Status::NotFound ? 0 : 1;
    }
    if (!runtime) {
        std::fprintf(stderr, "FAILED: load (%s)\n", runtime.message.c_str());
        return 1;
    }
    const std::filesystem::path dir = argv[2];
    std::ifstream f(dir / "fixture.exe", std::ios::binary);
    std::vector<std::uint8_t> img{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    cdal::Options opt;
    opt.directory = dir / "exact";
    opt.module_base = img.data();
    opt.module_size = img.size();
    std::string missing;
    // Test::Missing (6) stays missing: a good load() is no substitute for require().
    const bool ok = cdal::init(opt) && runtime.version == CDAL_VERSION_STRING && runtime.api == CDAL_API_VERSION &&
                    cdal::address(4) == reinterpret_cast<std::uintptr_t>(img.data()) + 0x1300 &&
                    cdal::require({4}) && !cdal::require({4, 6}, &missing);
    if (!ok) std::fprintf(stderr, "FAILED: delay-loaded use (%s)\n", cdal::last_error().c_str());
    return ok ? 0 : 1;
}
