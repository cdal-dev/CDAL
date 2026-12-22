// A plugin that starts with or without CDAL. When cdal.dll is missing or too old it logs one sentence the player
// can act on and leaves its game features off. A plugin linked to cdal.lib the normal way (shared_hooks) doesn't
// load at all then.
//
// The two differences from shared_hooks: the build adds /DELAYLOAD:cdal.dll and delayimp.lib, and
// cdal::loader::load() runs before any other CDAL call. init() and require() stay as they are.
// Build: part of the CDAL CMake project with MSVC (target optional_cdal).
#include <windows.h>

#include <cdal/cdal.hpp>  // built with CDAL_SHARED: addresses come from cdal.dll
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include <cdal/loader.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

namespace ids = cdal::ids;
HMODULE g_module = nullptr;

// The log sits next to this .asi, wherever the player installed it.
void log(const std::string& line) {
    wchar_t path[MAX_PATH * 4];
    const DWORD n = ::GetModuleFileNameW(g_module, path, MAX_PATH * 4);
    if (!n || n >= MAX_PATH * 4) return;
    const auto file = std::filesystem::path(std::wstring(path, n)).parent_path() / L"optional_cdal.log";
    if (std::ofstream out{file, std::ios::app}) out << line << '\n';
}

const cdal::hooks::Options opts{"optional_cdal example", 0};
cdal::Feature g_feature{opts.owner, "No wear"};
cdal::hooks::MidHook g_no_wear;

void install_no_wear() {
    std::string missing, err;
    if (!g_feature.require({ids::ItemDurability::ApplyDelta_Hook}, &missing)) {
        log("no wear off on CDAL " + cdal::build() + ": " + missing);
        return;
    }
    g_no_wear = cdal::hooks::MidHook::create(
        ids::ItemDurability::ApplyDelta_Hook,
        [](cdal_context& ctx) {
            if (static_cast<std::int16_t>(ctx.r12) < 0) ctx.r12 = 0;  // r12w = signed durability delta
        },
        opts, &err);
    if (!g_no_wear) {
        log("no wear disabled: " + err);
        g_feature.off(err);
    }
}

DWORD WINAPI run(LPVOID) {
    // Start what doesn't touch the game's code here: hotkeys, settings, a DirectX overlay.

    ::Sleep(20000);  // let the game unpack; never load CDAL or hook inside DllMain

    // 0.2 is what a mod with only mid hooks needs: "What to ship" in docs/guides/MOD_AUTHORS.md has the table.
    const auto runtime = cdal::loader::load({0, 2});
    if (!runtime) {
        log("no wear off: " + runtime.message);
        return 0;  // no cdal:: call may follow
    }
    if (!cdal::init()) {
        log("CDAL " + runtime.version + " unavailable: " + cdal::last_error());
        return 0;
    }
    install_no_wear();
    return 0;
}

// ASI loaders also load every .asi into the game's crashpad_handler.exe: only start in the game.
bool in_game_process() {
    wchar_t path[MAX_PATH * 4];
    const DWORD n = ::GetModuleFileNameW(nullptr, path, MAX_PATH * 4);
    const wchar_t* name = path + n;
    while (name > path && name[-1] != L'\\' && name[-1] != L'/') --name;
    return ::CompareStringOrdinal(name, -1, L"CrimsonDesert.exe", -1, TRUE) == CSTR_EQUAL;
}

}  // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH && in_game_process()) {
        g_module = module;
        ::DisableThreadLibraryCalls(module);
        if (HANDLE t = ::CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) ::CloseHandle(t);
    }
    return TRUE;
}
