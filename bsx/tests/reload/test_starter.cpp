// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// test_sdk.py runs this in its own scratch directory and rebuilds the
// calculation while the real loader keeps the original plugin loaded.
#include "../../src/loader.hpp"
#include <chrono>
#include <filesystem>
#include <thread>

int main() {
    using namespace std::chrono_literals;
    const auto root = std::filesystem::current_path() / "test game";
    if (!std::filesystem::is_regular_file(root / "BSX/plugins/ReloadStarter.dll")) return 1;
    bsx::Config config{};
    config.plugin_dir = root / "BSX" / "plugins";
    config.log_path = root / "bsx.log";
    config.locale_use_default_option_file = false;
    config.cdal_error = "offline";
    config.enable_event = [](uint32_t) { return std::string{}; };
    bsx::Loader loader(config);
    loader.run();
    if (loader.plugin_count() != 1 || !loader.is_loaded("Reload Starter")) return 1;

    const auto end = std::chrono::steady_clock::now() + 60s;
    uint64_t frame = 0;
    while (std::chrono::steady_clock::now() < end) {
        bsx_frame_event e{sizeof(e), ++frame};
        loader.send(BSX_EVENT_FRAME, &e);
        if (std::filesystem::exists(root / "done")) return 0;
        std::this_thread::sleep_for(10ms);
    }
    return 2;
}
