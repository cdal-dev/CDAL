// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "../../src/loader.hpp"
#include "../../overlay/native_ui.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "%s(%d) failed: %s\n", __FILE__, __LINE__, #test); std::exit(1); \
} } while (false)

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using bsx::overlay::NativeUiAction;
using bsx::overlay::NativeUiPanel;
using bsx::overlay::NativeUiStore;
namespace {
struct Overlay {
    bsx::Loader* loader;
    bsx_plugin* provider;
    NativeUiStore* store;
    // No owner_of: every callback runs as the provider's own work, like a standalone .asi's.
    bsx::overlay::CallbackHost host() { return {this, nullptr, schedule, nullptr}; }
    static bool schedule(void* p, void*) noexcept {
        auto& self = *static_cast<Overlay*>(p);
        return self.loader->defer(self.provider, [](void* data) {
            static_cast<NativeUiStore*>(data)->dispatch_pending();
        }, self.store) == BSX_OK;
    }
};
}
