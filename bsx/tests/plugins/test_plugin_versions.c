/* Plugins with version rules and conflicts. CMake builds it once per case with -DTP_CASE=n. */
#include <bsx/bsx.h>

#define LIST(name, ...) static const char* const name[] = {__VA_ARGS__, NULL}
#define PLUGIN(api, name, version, requires, after, rules, conflicts)                                      \
    static const bsx_plugin_info info = {sizeof info, api,   name, version, NULL,  NULL,     0,            \
                                         requires,    after, 0,    0,       rules, conflicts}

#if TP_CASE == 1 /* the plugin every other one names; its file sorts last */
PLUGIN(4, "Library", "1.4.2", NULL, NULL, NULL, NULL);
#elif TP_CASE == 2
LIST(req, "Library");
LIST(rules, "Library >=1.4 <2");
PLUGIN(4, "Fits", "1.0", req, NULL, rules, NULL);
#elif TP_CASE == 3
LIST(req, "Library");
LIST(rules, "Library >=1.5");
PLUGIN(4, "NeedsNewer", "1.0", req, NULL, rules, NULL);
#elif TP_CASE == 4
LIST(req, "Library");
LIST(rules, "Library <1.4");
PLUGIN(4, "NeedsOlder", "1.0", req, NULL, rules, NULL);
#elif TP_CASE == 5 /* optional and too old: a warning, and the library still loads first */
LIST(rules, "Library >=1.5", "NotInstalled >=1");
PLUGIN(4, "Optional", "1.0", NULL, NULL, rules, NULL);
#elif TP_CASE == 6
LIST(req, "NoVersion");
LIST(rules, "NoVersion >=1");
PLUGIN(4, "NeedsUnknown", "1.0", req, NULL, rules, NULL);
#elif TP_CASE == 7
PLUGIN(4, "NoVersion", NULL, NULL, NULL, NULL, NULL);
#elif TP_CASE == 8 /* one conflict that applies, and three that don't */
LIST(conf, "Library <1.5", "Fits >=2", "NotInstalled", "NeedsNewer");
PLUGIN(4, "Conflicting", "1.0", NULL, NULL, NULL, conf);
#elif TP_CASE == 9 /* name each other: both show it */
LIST(conf, "PairB");
PLUGIN(4, "PairA", "1.0", NULL, NULL, NULL, conf);
#elif TP_CASE == 10
LIST(conf, "PairA");
PLUGIN(4, "PairB", "1.0", NULL, NULL, NULL, conf);
#elif TP_CASE == 11 /* rules nobody can read are reported and left out */
LIST(rules, "Library > 1", ">=1");
LIST(conf, "Library ~1");
PLUGIN(4, "Unreadable", "1.0", NULL, NULL, rules, conf);
#elif TP_CASE == 12 /* built for API 3: the fields don't exist yet, whatever the memory holds */
LIST(rules, "Library >=99");
LIST(req, "Library");
PLUGIN(3, "OldApi", "1.0", req, NULL, rules, rules);
#endif

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &info; }
BSX_EXPORT int bsx_plugin_load(const bsx_interface* bsx) {
#if TP_CASE == 8
    bsx->set_status(bsx->self, "ready");
#else
    (void)bsx;
#endif
    return 1;
}
