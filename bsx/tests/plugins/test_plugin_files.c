/* Plugins that register one game file each, for test_resources.cpp: 1 and 2 are early, 3 is not.
 * SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#include <bsx/resource_provider.h>
#include <string.h>

#if TP_CASE == 1
#define NAME "FilesOne"
#elif TP_CASE == 2
#define NAME "FilesTwo"
#else
#define NAME "FilesLate"
#endif

static const char path[] = "ui/shared.css";
static const char text[] = {'m', 'o', 'd', '0' + TP_CASE};

static bsx_resource_result file_stat(void* c, const char* p, size_t n, bsx_resource_stat_v1* out) {
    (void)c;
    if (n != sizeof path - 1 || memcmp(p, path, n) != 0) return BSX_RES_MISS;
    out->byte_length = sizeof text;
    out->entry_flags = BSX_RES_ENTRY_FLAG_REPLACE;
    return BSX_RES_HIT;
}
static bsx_resource_result file_open(void* c, const char* p, size_t n, bsx_resource_file_handle* file,
                                     bsx_resource_stat_v1* out) {
    *file = 1;
    return file_stat(c, p, n, out);
}
static bsx_resource_result file_read(void* c, bsx_resource_file_handle file, uint64_t at, uint8_t* out, size_t n,
                                     const volatile uint32_t* cancel, size_t* got) {
    (void)c; (void)file; (void)cancel;
    memcpy(out, text + at, n);
    *got = n;
    return BSX_RES_HIT;
}
static void file_close(void* c, bsx_resource_file_handle file) { (void)c; (void)file; }
static bsx_resource_result file_list(void* c, const char* prefix, size_t n, uint32_t cursor,
                                     bsx_resource_enum_cb_v1 emit, void* user, uint32_t* next) {
    bsx_resource_enum_entry_v1 row = {sizeof row, BSX_RES_ENTRY_FLAG_REPLACE, path, sizeof path - 1, sizeof text};
    (void)c; (void)prefix; (void)n; (void)cursor;
    *next = 0;
    return emit(&row, user) ? BSX_RES_HIT : BSX_RES_ERROR;
}

static bsx_plugin_info info = {sizeof info, 3, NAME, "1.0", NULL, NULL, 0, NULL, NULL,
                               TP_CASE == 3 ? 0u : BSX_PLUGIN_EARLY, 3};

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }
BSX_EXPORT int bsx_plugin_load(const bsx_interface* bsx) {
    const bsx_resource_host_v1* host = (const bsx_resource_host_v1*)bsx->get_service(BSX_RESOURCE_PROVIDER_SERVICE_V1);
    bsx_resource_provider_v1 p;
    bsx_resource_handle handle = 0;
    if (!host) return 1;
    memset(&p, 0, sizeof p);
    p.struct_size = sizeof p;
    p.api_version = BSX_RESOURCE_PROVIDER_API_VERSION;
    p.provider_name = NAME;
    p.required_caps = BSX_RES_CAP_REPLACE_EXISTING | BSX_RES_CAP_ENUMERATE;
    p.stat = file_stat;
    p.open = file_open;
    p.read_at = file_read;
    p.close = file_close;
    p.enumerate = file_list;
    return host->register_provider(host->context, bsx->self, &p, &handle) == BSX_RES_HIT;
}
