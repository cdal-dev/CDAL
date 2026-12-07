#include <bsx/bsx.h>
#include <bsx/external_menu.h>

#if TP_CASE == 1
#define NAME "Helpers"
/* Keep an API-2-declaring plugin in the compatibility fixture after newer API additions. */
static bsx_plugin_info info = {sizeof info, 2, NAME, NULL, NULL, NULL, 0, NULL, NULL, 0, 2};
#elif TP_CASE == 2
#define NAME "FutureHeaders"
static bsx_plugin_info info = {sizeof info, BSX_API_VERSION + 1, NAME, NULL, NULL, NULL, 0, NULL, NULL, 0, 2};
#elif TP_CASE == 3
#define NAME "NeedsNewAPI"
static bsx_plugin_info info = {sizeof info, BSX_API_VERSION + 1, NAME, NULL, NULL, NULL, 0, NULL, NULL, 0,
                               BSX_API_VERSION + 1};
#elif TP_CASE == 4
#define NAME "FailsHelpers"
static bsx_plugin_info info = {sizeof info, BSX_API_VERSION, NAME, NULL, NULL, NULL, 0, NULL, NULL, 0, 0};
#elif TP_CASE == 5
#define NAME "ShortInfo"
/* Size stops before the new field; the poisoned field must not be read. */
static bsx_plugin_info info = {offsetof(bsx_plugin_info, min_api_version), BSX_API_VERSION, NAME,
                               NULL, NULL, NULL, 0, NULL, NULL, 0, 0xA5A5A5A5u};
#elif TP_CASE == 6
#define NAME "NeedsFutureHeaders"
static const char* const requires[] = {"FutureHeaders", NULL};
static bsx_plugin_info info = {sizeof info, BSX_API_VERSION, NAME, NULL, NULL, NULL, 0, requires, NULL, 0, 0};
#endif

static const bsx_interface* bsx;
static void later(void* user) {
    (void)user;
    bsx->set_status(bsx->self, "deferred from load");
}
static void ignored_event(uint32_t event, const void* data, void* user) {
    (void)event; (void)data; (void)user;
}
static uint8_t load_time_is_open(void* user) {
    return user ? 1u : 0u;
}

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }
BSX_EXPORT int bsx_plugin_load(const bsx_interface* api) {
    bsx = api;
    if (api->register_service(api->self, NAME, (void*)api) != BSX_OK) return 0;
    if (api->get_service(NAME) != NULL) return 0; /* not published while loading */
#if TP_CASE == 1
    if (api->config_int(api->self, "Main", "Number", 7) != 42) return 0;
    if (api->defer(api->self, later, NULL) != BSX_OK) return 0;
    /* The test sends a frame here, after defer queued work but before load completes. */
    if (api->subscribe(api->self, BSX_EVENT_SAVE_LOAD, ignored_event, NULL) != BSX_OK) return 0;
#elif TP_CASE == 4
    {
        const bsx_external_menu_host_service_v1* host =
            (const bsx_external_menu_host_service_v1*)api->get_service(BSX_EXTERNAL_MENU_HOST_SERVICE);
        if (host && host->register_external_menu) {
            bsx_external_menu_registration reg = {
                sizeof reg, BSX_EXTERNAL_MENU_REGISTRATION_VERSION, (void*)api, load_time_is_open
            };
            if (host->register_external_menu(api->self, &reg) != BSX_OK) return 0;
            if (api->get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) != NULL) return 0;
        }
    }
    api->defer(api->self, later, NULL);
    return 0;
#elif TP_CASE == 6
    {
        const bsx_external_menu_host_service_v1* host =
            (const bsx_external_menu_host_service_v1*)api->get_service(BSX_EXTERNAL_MENU_HOST_SERVICE);
        if (!host || !host->register_external_menu) return 0;
        bsx_external_menu_registration reg = {
            sizeof reg, BSX_EXTERNAL_MENU_REGISTRATION_VERSION, (void*)api, load_time_is_open
        };
        if (host->register_external_menu(api->self, &reg) != BSX_OK) return 0;
        if (api->get_service(BSX_EXTERNAL_MENU_STATE_SERVICE_V1) != NULL) return 0;
    }
#endif
    return 1;
}
