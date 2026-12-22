// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host.hpp"
#include "cdal_adapter.hpp"
#include "blood_physics_runtime.hpp"
#include "service.h"
#include <algorithm>
#include <cstring>
#include <exception>

namespace {
const bsx_plugin_info info{sizeof(bsx_plugin_info), BSX_API_VERSION,
    "BSX.Lua", "0.8.0", "Ratty123", nullptr, 0, nullptr, nullptr, 0, 2};
bsx::lua::Host* host = nullptr;
bsx_interface g_plugin_api{};
bool g_plugin_api_ready = false;
void diagnostic_log_to_bsx(const char* msg) {
    if (g_plugin_api_ready && g_plugin_api.log && msg && msg[0] != '\0') {
        g_plugin_api.log(g_plugin_api.self, BSX_LOG_INFO, msg);
    }
}
size_t status(char* out, size_t capacity) noexcept {
    try {
        const auto text = host ? host->summary() : "pending: host load";
        if (out && capacity) {
            const auto copied = (std::min)(text.size(), capacity - 1);
            std::memcpy(out, text.data(), copied); out[copied] = 0;
        }
        return text.size() + 1;
    } catch (...) {
        if (out && capacity) out[0] = 0;
        return 1;
    }
}
bsx_lua_service_v1 service{sizeof(bsx_lua_service_v1), 1, status};
}
extern "C" BSX_EXPORT const bsx_plugin_info* bsx_plugin_query() { return &info; }
extern "C" BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    if (!api || api->struct_size < sizeof(bsx_interface) || api->api_version < 2 ||
        !api->plugin_dir_utf8 || !api->log || !api->subscribe || !api->unsubscribe ||
        !api->defer || !api->config_int || !api->set_status || !api->register_service) return 0;
    if (host) return 1;
    try {
        const auto scripts = std::filesystem::u8path(api->plugin_dir_utf8).parent_path() / "scripts";
        auto next = std::make_unique<bsx::lua::Host>(*api, scripts,
            bsx::lua::cdal_requirements(api), bsx::lua::configured_limits(*api));
        if (!next->start()) { api->set_status(api->self, "off: FRAME unavailable"); return 0; }
        if (api->register_service(api->self, "BSX.Lua/1", &service) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua/1"); return 0;
        }
        if (api->register_service(api->self, "BSX.Lua.Console/1", next->console_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Console/1"); return 0;
        }
        if (api->register_service(api->self, BSX_SCRIPT_STATUS_SERVICE, next->script_status_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Status/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE, next->ui_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE_V2, next->ui_v2_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/2"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE_V3, next->ui_v3_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/3"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE_V4, next->ui_v4_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/4"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE_V5, next->ui_v5_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/5"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_UI_SERVICE_V6, next->ui_v6_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.UI/6"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_TOAST_SERVICE, next->toast_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Toast/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_SETTINGS_SERVICE, next->settings_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Settings/1"); return 0;
        }
        if (api->register_service(api->self, BSX_WORLD_SERVICE_V1, next->world_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.World/1"); return 0;
        }
        if (api->register_service(api->self, BSX_COMPANIONS_SERVICE_V1, next->companions_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Companions/1"); return 0;
        }
        if (api->register_service(api->self, BSX_COMPANIONS_SERVICE_V2, next->companions_v2_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Companions/2"); return 0;
        }
        if (api->register_service(api->self, BSX_COMPANIONS_SERVICE_V3, next->companions_v3_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Companions/3"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_DRAW_SERVICE, next->draw_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Draw/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_DRAW_SERVICE_V2, next->draw_v2_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Draw/2"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_DRAW_SERVICE_V3, next->draw_v3_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Draw/3"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_DRAW_SERVICE_V4, next->draw_v4_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Draw/4"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_TEXTURES_SERVICE, next->textures_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Textures/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_APPROVAL_SERVICE, next->approval_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Approval/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_APPROVAL_SERVICE_V2, next->approval_v2_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Approval/2"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_APPROVAL_SERVICE_V3, next->approval_v3_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Approval/3"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_CONFLICTS_SERVICE_V1, next->conflicts_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Conflicts/1"); return 0;
        }
        if (api->register_service(api->self, BSX_LUA_BUS_SERVICE_V1, next->bus_service()) != BSX_OK) {
            api->set_status(api->self, "off: cannot register BSX.Lua.Bus/1"); return 0;
        }
        // BSX services borrow process-lifetime storage. Never run Lua or join
        // threads in DLL detach/loader lock; scripts still stop/reload normally.
        g_plugin_api = *api;
        g_plugin_api_ready = true;
        bsx::lua::blood_physics_runtime::set_diagnostic_log_fn(&diagnostic_log_to_bsx);
        host = next.release();
        return 1;
    } catch (const std::exception& e) {
        api->log(api->self, BSX_LOG_ERROR, e.what());
        api->set_status(api->self, (std::string("off: ") + e.what()).c_str());
        return 0;
    }
}
