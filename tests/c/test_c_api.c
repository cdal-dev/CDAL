/* C ABI tests against the shared runtime. Argument: fixture folder. */
#include <cdal/cdal.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            fprintf(stderr, "%s:%d: CHECK(%s) [%s]\n", __FILE__, __LINE__, #cond, \
                    cdal_last_error());                                            \
            ++failures;                                                            \
        }                                                                          \
    } while (0)

static unsigned char* read_all(const char* path, size_t* size) {
    FILE* f = fopen(path, "rb");
    unsigned char* buf;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (unsigned char*)malloc((size_t)n);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) n = 0;
    fclose(f);
    *size = (size_t)n;
    return buf;
}

int main(int argc, char** argv) {
    char path[1024], dir[1024], msg[256];
    size_t size = 0;
    unsigned char* img;
    cdal_init_options opt;
    cdal_entry_info info;
    uint64_t v = 0;
    uintptr_t object[1];
    uint32_t ids_ok[] = {1, 3, 4};
    uint32_t ids_bad[] = {4, 6};

    if (argc < 2) return 2;
    snprintf(path, sizeof path, "%s/fixture.exe", argv[1]);
    snprintf(dir, sizeof dir, "%s/exact", argv[1]);
    img = read_all(path, &size);
    CHECK(img != NULL && size > 0);

    CHECK(cdal_api_version() == CDAL_API_VERSION);
    memset(&opt, 0, sizeof opt);
    opt.struct_size = sizeof opt;
    opt.directory_utf8 = dir;
    opt.module_base = img;
    opt.module_size = size;
    opt.allow_scan = 1;
    CHECK(cdal_init_ex(&opt) == CDAL_OK);
    CHECK(cdal_init() == CDAL_OK); /* idempotent */
    CHECK(strcmp(cdal_build_name(), "fixture-1.0") == 0);
    CHECK(cdal_build_matched() == 1);

    CHECK(cdal_address(4) == (uintptr_t)img + 0x1300);
    CHECK(cdal_address_by_name("Test::vtable") == (uintptr_t)img + 0x2100);
    CHECK(cdal_id_by_name("Test::Second") == 5);
    CHECK(cdal_id_by_name("Nope") == 0);
    CHECK(cdal_address(2) == 0); /* offset, not an address */
    CHECK(cdal_value(2, &v) == CDAL_OK && v == 0x30);
    CHECK(cdal_value(4, &v) == CDAL_E_WRONG_KIND);
    CHECK(cdal_value(999, &v) == CDAL_E_UNKNOWN_ID);

    memset(&info, 0, sizeof info);
    info.struct_size = sizeof info;
    CHECK(cdal_lookup(9, &info) == CDAL_OK);
    CHECK(info.ok && info.kind == CDAL_KIND_OFFSET && info.value == 0x1A8 && strcmp(info.name, "Test::Field1A8") == 0);
    CHECK(cdal_lookup(6, &info) == CDAL_E_UNRESOLVED && !info.ok);

    CHECK(cdal_require(ids_ok, 3, msg, sizeof msg) == CDAL_OK && msg[0] == 0);
    CHECK(cdal_require(ids_bad, 2, msg, sizeof msg) == CDAL_E_UNRESOLVED);
    CHECK(strstr(msg, "Test::Missing") != NULL);

    /* Feature reports and extended error codes (C API 6 / API 9). */
    {
        cdal_feature_report rep;
        cdal_feature_info fi;
        uint32_t i, count, found = 0;
        memset(&rep, 0, sizeof rep);
        rep.struct_size = (uint32_t)offsetof(cdal_feature_report, error_code); /* pre-API-9 caller */
        rep.owner = "CApiMod";
        rep.feature = "LegacyFeature";
        rep.state = CDAL_FEATURE_OFF;
        rep.reason = "legacy off";
        CHECK(cdal_report_feature(&rep) == CDAL_OK);

        memset(&rep, 0, sizeof rep);
        rep.struct_size = sizeof rep;
        rep.owner = "CApiMod";
        rep.feature = "ExtendedFeature";
        rep.state = CDAL_FEATURE_OFF;
        rep.reason = "conflict";
        rep.error_code = CDAL_FEATURE_ERR_HOOK_CONFLICT;
        CHECK(cdal_report_feature(&rep) == CDAL_OK);

        /* Invalid error_code and NULL ids with nonzero id_count fail with CDAL_E_ARGS. */
        rep.error_code = 99;
        CHECK(cdal_report_feature(&rep) == CDAL_E_ARGS);
        rep.error_code = CDAL_FEATURE_ERR_OTHER;
        rep.id_count = 1;
        CHECK(cdal_report_feature(&rep) == CDAL_E_ARGS);
        rep.id_count = 0;

        /* Updating error_code alone succeeds and updates the row. */
        rep.error_code = CDAL_FEATURE_ERR_FAULT;
        rep.reason = "faulted";
        CHECK(cdal_report_feature(&rep) == CDAL_OK);

        count = cdal_feature_count();
        CHECK(count >= 3);
        for (i = 0; i < count; ++i) {
            memset(&fi, 0, sizeof fi);
            fi.struct_size = sizeof fi;
            CHECK(cdal_feature_at(i, &fi) == CDAL_OK);
            if (strcmp(fi.feature, "") == 0 && fi.state == CDAL_FEATURE_OFF) {
                CHECK(fi.error_code == CDAL_FEATURE_ERR_MISSING_ID);
                ++found;
            } else if (strcmp(fi.feature, "LegacyFeature") == 0) {
                CHECK(fi.error_code == CDAL_FEATURE_ERR_NONE);
                ++found;
            } else if (strcmp(fi.feature, "ExtendedFeature") == 0) {
                CHECK(fi.error_code == CDAL_FEATURE_ERR_FAULT);
                ++found;
            }
        }
        CHECK(found == 3);

        /* Pre-API-9 cdal_feature_info size still succeeds cleanly. */
        memset(&fi, 0, sizeof fi);
        fi.struct_size = (uint32_t)offsetof(cdal_feature_info, error_code);
        CHECK(cdal_feature_at(0, &fi) == CDAL_OK);

        /* Turning the feature back on clears error_code. */
        rep.state = CDAL_FEATURE_ON;
        rep.reason = NULL;
        rep.error_code = CDAL_FEATURE_ERR_OTHER;
        CHECK(cdal_report_feature(&rep) == CDAL_OK);
        for (i = 0; i < cdal_feature_count(); ++i) {
            memset(&fi, 0, sizeof fi);
            fi.struct_size = sizeof fi;
            if (cdal_feature_at(i, &fi) == CDAL_OK && strcmp(fi.feature, "ExtendedFeature") == 0) {
                CHECK(fi.state == CDAL_FEATURE_ON && fi.error_code == CDAL_FEATURE_ERR_NONE);
            }
        }
    }

    CHECK(cdal_entry_count() == 16);
    CHECK(cdal_entry_at(0, &info) == CDAL_OK && info.id == 1 && info.address == (uintptr_t)img + 0x2040);

    /* Classes through RTTI. */
    CHECK(cdal_vtable_by_type("test::Base") == (uintptr_t)img + 0x2548);
    CHECK(cdal_vtable_by_type(".?AVFixture@test@@") == (uintptr_t)img + 0x2348);
    CHECK(cdal_vtable_by_type("test::Other") == 0 && strstr(cdal_last_error(), "test::Other") != NULL);
    CHECK(cdal_vtable_by_type(NULL) == 0);
    object[0] = (uintptr_t)img + 0x2368;
    CHECK(cdal_class_name(object) != NULL && strcmp(cdal_class_name(object), ".?AVFixture@test@@") == 0);
    object[0] = (uintptr_t)img + 0x1300;
    CHECK(cdal_class_name(object) == NULL);
    CHECK(cdal_demangle(".?AVFixture@test@@", msg, sizeof msg) == 13 && strcmp(msg, "test::Fixture") == 0);
    CHECK(cdal_demangle(".?AVFixture@test@@", msg, 5) == 13 && strcmp(msg, "test") == 0);
    CHECK(cdal_demangle(".?AVFixture@test@@", NULL, 0) == 13);

    snprintf(dir, sizeof dir, "%s/scan", argv[1]);
    CHECK(cdal_reinit(&opt) == CDAL_OK);
    CHECK(cdal_build_matched() == 0);
    CHECK(cdal_lookup(4, &info) == CDAL_OK && info.status == CDAL_STATUS_SCANNED);

    /* Site packs, next to the main database. */
    {
        cdal_pack* pack = NULL;
        unsigned char* pimg;
        size_t psize = 0;
        uint32_t ids_pack[] = {1, 4};
        snprintf(path, sizeof path, "%s/pack-new.exe", argv[1]);
        pimg = read_all(path, &psize);
        CHECK(pimg != NULL && psize > 0);
        snprintf(dir, sizeof dir, "%s/pack/exact", argv[1]);
        opt.module_base = pimg;
        opt.module_size = psize;
        CHECK(cdal_pack_open("Bad Name", &opt, &pack) == CDAL_E_ARGS && pack == NULL);
        CHECK(cdal_pack_open("test-pack", &opt, &pack) == CDAL_OK && pack != NULL);
        CHECK(strcmp(cdal_pack_build_name(pack), "fixture-2.0") == 0 && cdal_pack_build_matched(pack) == 1);
        CHECK(cdal_pack_address(pack, 1) == (uintptr_t)pimg + 0x1180);
        CHECK(cdal_pack_id_by_name(pack, "Pack::sGlobal") == 6);
        CHECK(cdal_pack_lookup(pack, 3, &info) == CDAL_OK && info.status == CDAL_STATUS_VERIFIED &&
              info.address == (uintptr_t)pimg + 0x1387 && strcmp(info.name, "Pack::CallsDirect_call") == 0);
        CHECK(cdal_pack_lookup(pack, 4, &info) == CDAL_E_UNRESOLVED && !info.ok);
        CHECK(cdal_pack_require(pack, ids_pack, 2, msg, sizeof msg) == CDAL_E_UNRESOLVED);
        CHECK(strstr(msg, "Pack::Changed_call") != NULL);
        CHECK(cdal_pack_entry_count(pack) == 12);
        CHECK(cdal_pack_entry_at(pack, 5, &info) == CDAL_OK && info.address == (uintptr_t)pimg + 0x2080);
        /* The main database is untouched. */
        CHECK(cdal_lookup(4, &info) == CDAL_OK && info.address == (uintptr_t)img + 0x1300);
        cdal_pack_close(pack);
        cdal_pack_close(NULL);
        free(pimg);
    }

    CHECK(cdal_api_version() == CDAL_API_VERSION);
    CHECK(CDAL_API_VERSION == 10u);
    {
        cdal_adapter_info ainfo;
        memset(&ainfo, 0, sizeof ainfo);
        CHECK(cdal_lookup_adapter(4, NULL) == CDAL_E_ARGS);
        CHECK(cdal_lookup_adapter(4, &ainfo) == CDAL_E_ARGS);
        ainfo.struct_size = sizeof ainfo;
        CHECK(cdal_lookup_adapter(4, &ainfo) == CDAL_E_UNRESOLVED);
    }
    cdal_set_crash_context("c-api-test");
    cdal_set_crash_context(NULL);

    /* Filling the 256-row feature table returns CDAL_E_FULL for new rows while existing rows still update. */
    {
        char fname[48];
        uint32_t idx = 0;
        cdal_feature_report rep;
        cdal_result r = CDAL_OK;
        memset(&rep, 0, sizeof rep);
        rep.struct_size = sizeof rep;
        rep.owner = "CApiMod";
        rep.state = CDAL_FEATURE_OFF;
        rep.reason = "capacity test";
        rep.error_code = CDAL_FEATURE_ERR_DISABLED;
        while (cdal_feature_count() < 256 && idx < 300) {
            snprintf(fname, sizeof fname, "CapFeature_%u", idx++);
            rep.feature = fname;
            r = cdal_report_feature(&rep);
            CHECK(r == CDAL_OK);
        }
        CHECK(cdal_feature_count() == 256);
        rep.feature = "CapFeature_Overflow";
        CHECK(cdal_report_feature(&rep) == CDAL_E_FULL);
        rep.feature = "ExtendedFeature";
        rep.state = CDAL_FEATURE_OFF;
        rep.error_code = CDAL_FEATURE_ERR_DEPENDENCY;
        CHECK(cdal_report_feature(&rep) == CDAL_OK);
    }

    free(img);
    if (failures) fprintf(stderr, "%d check(s) failed\n", failures);
    else puts("all C API tests passed");
    return failures ? 1 : 0;
}
