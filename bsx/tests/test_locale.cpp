// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "../src/loader.hpp"
#include "../src/locale.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;

#define CHECK(x)                                                                             \
    do {                                                                                     \
        if (!(x)) {                                                                          \
            std::fprintf(stderr, "CHECK FAILED at %s:%d: %s\n", __FILE__, __LINE__, #x);     \
            return 1;                                                                        \
        }                                                                                    \
    } while (false)

namespace {

void write_bytes(const fs::path& path, const std::string& bytes, int bump_seconds = 0) {
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("cannot write " + path.string());
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    if (bump_seconds != 0) {
        std::error_code ec;
        const auto cur = fs::last_write_time(path, ec);
        if (!ec) fs::last_write_time(path, cur + std::chrono::seconds(bump_seconds), ec);
    }
}

std::string read_bytes(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string make_xml(const std::string& inner) {
    return "<EngineOptionSave ReflectObjectXMLDataVersion=\"9\">\n"
           "\t<EngineOption Name=\"_option\" Template=\"/OS_M_Windows::Default.engineoption\">\n"
           "\t\t<EngineOptionLanguage Name=\"_languageOption\">\n" +
           inner +
           "\t\t</EngineOptionLanguage>\n"
           "\t</EngineOption>\n"
           "</EngineOptionSave>\n";
}

void make_plugin(bsx_plugin& p, const char* name) {
    p.name = name;
    p.api_version = 3;
    p.state = BSX_PLUGIN_LOADED;
    p.ready = true;
    p.decided = true;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc >= 2);
        const fs::path root = fs::path(argv[1]);
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root / "plugins", ec);

        // 1. Canonical 15-language catalog & normalization.
        {
            const char* const expected_codes[15] = {
                "ENG", "GER", "FRE", "SPA-ES", "SPA-MX", "ITA", "POL", "POR-BR",
                "RUS", "TUR", "JPN", "KOR", "ZHO-CN", "ZHO-TW", "ARA"
            };
            CHECK(bsx::locale::kLanguageCount == 15u);
            for (std::uint32_t i = 0; i < 15u; ++i) {
                const auto& entry = bsx::locale::language_by_index(i);
                CHECK(std::strcmp(entry.code, expected_codes[i]) == 0);
                CHECK(entry.native_name && entry.native_name[0] != '\0');
                const bool is_ara = (std::strcmp(entry.code, "ARA") == 0);
                CHECK(entry.flags == (is_ara ? BSX_LOCALE_FLAG_RTL : 0u));
                CHECK(bsx::locale::find_language(entry.code) == &entry);
            }
            CHECK(std::strcmp(bsx::locale::find_language("jpn")->native_name, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E") == 0);
            CHECK(std::strcmp(bsx::locale::find_language("kor")->native_name, "\xED\x95\x9C\xEA\xB5\xAD\xEC\x96\xB4") == 0);
            CHECK(std::strcmp(bsx::locale::find_language("ara")->native_name, "\xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9") == 0);
            CHECK(bsx::locale::normalize_language_setting("  AUTO ") == "auto");
            CHECK(bsx::locale::normalize_language_setting("spa-mx") == "SPA-MX");
            CHECK(bsx::locale::normalize_language_setting("por-br") == "POR-BR");
            CHECK(bsx::locale::normalize_language_setting("bogus").empty());
        }

        // 2. XML parser: all 15 codes, reversed attributes, BOM, comments, sparse omission, truncation.
        {
            for (std::uint32_t i = 0; i < 15u; ++i) {
                const char* code = bsx::locale::language_by_index(i).code;
                const auto xml = make_xml(std::string("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"") + code + "\"/>\n");
                const auto r = bsx::locale::parse_game_option_xml(xml);
                CHECK(r.status == bsx::locale::XmlParseStatus::Complete);
                CHECK(r.known);
                CHECK(r.code == code);
            }
            // UTF-8 BOM + reversed attribute order + single quotes + lowercase.
            const std::string rev = "\xEF\xBB\xBF" + make_xml("\t\t\t<OptionStringVector _value='zho-tw' Name='_textLanguage' />\n");
            const auto r_rev = bsx::locale::parse_game_option_xml(rev);
            CHECK(r_rev.status == bsx::locale::XmlParseStatus::Complete && r_rev.known && r_rev.code == "ZHO-TW");

            // Complete XML omitting _textLanguage (sparse diff against Default.engineoption) -> ENG.
            const std::string sparse = make_xml("\t\t\t<OptionFloat Name=\"_cutSceneFastForwardSpeed\" _value=\"4.000000\"/>\n");
            const auto r_sparse = bsx::locale::parse_game_option_xml(sparse);
            CHECK(r_sparse.status == bsx::locale::XmlParseStatus::Complete && r_sparse.known && r_sparse.code == "ENG");

            // Commented-out _textLanguage is ignored.
            const std::string commented = make_xml("\t\t\t<!-- <OptionStringVector Name=\"_textLanguage\" _value=\"RUS\"/> -->\n");
            const auto r_cmt = bsx::locale::parse_game_option_xml(commented);
            CHECK(r_cmt.status == bsx::locale::XmlParseStatus::Complete && r_cmt.known && r_cmt.code == "ENG");

            // Truncated / mid-write XML (missing </EngineOptionSave>) -> Incomplete.
            const std::string trunc = "<EngineOptionSave><EngineOptionLanguage><OptionStringVector Name=\"_textLanguage\" _value=\"GER\"/>";
            const auto r_trunc = bsx::locale::parse_game_option_xml(trunc);
            CHECK(r_trunc.status == bsx::locale::XmlParseStatus::Incomplete);

            // Unknown language code -> Complete, known == false (fallback ENG / DEFAULT).
            const std::string unknown = make_xml("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"KLINGON\"/>\n");
            const auto r_unk = bsx::locale::parse_game_option_xml(unknown);
            CHECK(r_unk.status == bsx::locale::XmlParseStatus::Complete && !r_unk.known && r_unk.code.empty());
        }

        // 3. Loader integration: public vs internal security boundary, polling, truncation safety, override & INI persistence.
        {
            const fs::path xml_path = root / "user_engine_option_save.xml";
            const fs::path ini_path = root / "bsx.ini";
            write_bytes(ini_path, "; user header comment\r\n[BSX]\r\nDelay=5\r\nKeys=1\r\n");

            std::uint64_t fake_clock = 1000;
            bsx::Config cfg;
            cfg.plugin_dir = root / "plugins";
            cfg.log_path = root / "bsx.log";
            cfg.locale_option_file = xml_path;
            cfg.locale_use_default_option_file = false;
            cfg.locale_poll_interval_ms = 1000;
            cfg.locale_clock_ms = [&] { return fake_clock; };
            bsx::Loader loader(cfg);

            // Security boundary checks.
            auto* pub_locale = static_cast<bsx_locale_service_v1*>(loader.get_public_service(BSX_LOCALE_SERVICE_V1));
            auto* int_locale = static_cast<bsx_locale_service_v1*>(loader.get_service(BSX_LOCALE_SERVICE_V1));
            CHECK(pub_locale != nullptr && pub_locale == int_locale);
            CHECK(pub_locale->struct_size >= sizeof(bsx_locale_service_v1));
            CHECK(pub_locale->api_version == BSX_LOCALE_VERSION);

            auto* int_ctrl = static_cast<bsx_locale_control_service_v1*>(loader.get_service(BSX_LOCALE_CONTROL_SERVICE_V1));
            CHECK(int_ctrl != nullptr);
            CHECK(int_ctrl->struct_size >= sizeof(bsx_locale_control_service_v1));
            CHECK(int_ctrl->api_version == BSX_LOCALE_CONTROL_VERSION);
            CHECK(loader.get_public_service(BSX_LOCALE_CONTROL_SERVICE_V1) == nullptr);

            // Reserved names cannot be overridden by plugins.
            bsx_plugin plugin;
            make_plugin(plugin, "overlay");
            int dummy = 0;
            CHECK(loader.register_service(&plugin, BSX_LOCALE_SERVICE_V1, &dummy) == BSX_E_ARGS);
            CHECK(loader.register_service(&plugin, BSX_LOCALE_CONTROL_SERVICE_V1, &dummy) == BSX_E_ARGS);

            // Language catalog API validation.
            CHECK(pub_locale->language_count(pub_locale->context) == 15u);
            bsx_locale_info_v1 info{};
            CHECK(pub_locale->language_at(pub_locale->context, 0, &info) == BSX_E_ARGS); // struct_size == 0
            info.struct_size = sizeof(info);
            CHECK(pub_locale->language_at(pub_locale->context, 14, &info) == BSX_OK);
            CHECK(std::strcmp(info.code, "ARA") == 0 && info.flags == BSX_LOCALE_FLAG_RTL);
            CHECK(pub_locale->language_at(pub_locale->context, 15, &info) == BSX_E_NOT_FOUND);

            // Initial state with missing XML -> ENG / DEFAULT / rev 1.
            bsx_locale_snapshot_v1 snap{};
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_E_ARGS); // struct_size == 0
            snap.struct_size = sizeof(snap);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.api_version == BSX_LOCALE_VERSION);
            CHECK(snap.revision == 1u);
            CHECK(snap.source == BSX_LOCALE_SOURCE_DEFAULT);
            CHECK(snap.flags == 0u);
            CHECK(std::strcmp(snap.code, "ENG") == 0);
            CHECK(std::strcmp(snap.game_code, "ENG") == 0);
            CHECK(std::strcmp(snap.override_code, "auto") == 0);

            // Create XML with GER; before 1000 ms poll interval elapses, throttled revision stays 1.
            write_bytes(xml_path, make_xml("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"GER\"/>\n"), 2);
            fake_clock += 500;
            CHECK(pub_locale->revision(pub_locale->context) == 1u);

            // Advance clock to >= 1000 ms and send FRAME -> lazy poll detects GER.
            fake_clock += 500;
            const bsx_frame_event fe{sizeof(fe), 1};
            loader.send(BSX_EVENT_FRAME, &fe);
            CHECK(pub_locale->revision(pub_locale->context) == 2u);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.source == BSX_LOCALE_SOURCE_GAME);
            CHECK(std::strcmp(snap.code, "GER") == 0);
            CHECK(std::strcmp(snap.native_name, "Deutsch") == 0);
            CHECK(std::strcmp(snap.game_code, "GER") == 0);

            // Switch game back to English by omitting _textLanguage + explicit refresh() -> resets to ENG.
            write_bytes(xml_path, make_xml("\t\t\t<OptionFloat Name=\"_cutSceneFastForwardSpeed\" _value=\"4.000000\"/>\n"), 4);
            CHECK(pub_locale->refresh(pub_locale->context) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 3u);
            CHECK(snap.source == BSX_LOCALE_SOURCE_GAME);
            CHECK(std::strcmp(snap.code, "ENG") == 0);
            CHECK(std::strcmp(snap.game_code, "ENG") == 0);

            // Switch to ARA -> RTL flag set.
            write_bytes(xml_path, make_xml("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"ARA\"/>\n"), 6);
            CHECK(pub_locale->refresh(pub_locale->context) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 4u);
            CHECK(std::strcmp(snap.code, "ARA") == 0);
            CHECK(snap.flags == BSX_LOCALE_FLAG_RTL);

            // Truncated mid-write XML preserves ARA and does NOT reset to ENG or bump revision.
            write_bytes(xml_path, "<EngineOptionSave><EngineOption><EngineOptionLanguage>", 8);
            CHECK(pub_locale->refresh(pub_locale->context) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 4u);
            CHECK(std::strcmp(snap.code, "ARA") == 0);
            CHECK(snap.flags == BSX_LOCALE_FLAG_RTL);

            // Next valid XML write (JPN) succeeds because truncated write did not cache its stamp.
            write_bytes(xml_path, make_xml("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"JPN\"/>\n"), 10);
            CHECK(pub_locale->refresh(pub_locale->context) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 5u);
            CHECK(std::strcmp(snap.code, "JPN") == 0);
            CHECK(snap.flags == 0u);

            // Control service rejects null plugin, switched-off plugin, and invalid code.
            char err[128]{};
            CHECK(int_ctrl->set_override(int_ctrl->context, nullptr, "GER", 0, err, sizeof(err)) == BSX_E_ARGS);
            CHECK(err[0] != '\0');
            CHECK(int_ctrl->set_override(int_ctrl->context, &plugin, "NOT_A_LANG", 1, err, sizeof(err)) == BSX_E_ARGS);
            CHECK(err[0] != '\0');
            bsx_plugin off_plugin;
            make_plugin(off_plugin, "stopped");
            off_plugin.callbacks_off = true;
            CHECK(int_ctrl->set_override(int_ctrl->context, &off_plugin, "GER", 0, err, sizeof(err)) == BSX_E_ARGS);

            // Valid override with persist=1 updates active language and writes bsx.ini losslessly.
            CHECK(int_ctrl->set_override(int_ctrl->context, &plugin, "spa-es", 1, err, sizeof(err)) == BSX_OK);
            CHECK(err[0] == '\0');
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 6u);
            CHECK(snap.source == BSX_LOCALE_SOURCE_OVERRIDE);
            CHECK(std::strcmp(snap.code, "SPA-ES") == 0);
            CHECK(std::strcmp(snap.override_code, "SPA-ES") == 0);
            CHECK(std::strcmp(snap.game_code, "JPN") == 0);

            const std::string saved_ini = read_bytes(ini_path);
            CHECK(saved_ini.find("; user header comment\r\n") != std::string::npos);
            CHECK(saved_ini.find("Delay=5\r\n") != std::string::npos);
            CHECK(saved_ini.find("Keys=1\r\n") != std::string::npos);
            CHECK(saved_ini.find("Language=SPA-ES\r\n") != std::string::npos);
            const auto reparsed = bsx::settings::read(ini_path);
            CHECK(reparsed.warnings.empty());
            CHECK(reparsed.get_string("BSX", "Language", "auto") == "SPA-ES");

            // Switching override back to "auto" restores game XML language (JPN) and persists Language=auto.
            CHECK(int_ctrl->set_override(int_ctrl->context, &plugin, "auto", 1, err, sizeof(err)) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 7u);
            CHECK(snap.source == BSX_LOCALE_SOURCE_GAME);
            CHECK(std::strcmp(snap.code, "JPN") == 0);
            CHECK(std::strcmp(snap.override_code, "auto") == 0);
            CHECK(bsx::settings::read(ini_path).get_string("BSX", "Language", "") == "auto");

            // Deleting XML resets to ENG / DEFAULT.
            fs::remove(xml_path, ec);
            CHECK(pub_locale->refresh(pub_locale->context) == BSX_OK);
            CHECK(pub_locale->snapshot(pub_locale->context, &snap) == BSX_OK);
            CHECK(snap.revision == 8u);
            CHECK(snap.source == BSX_LOCALE_SOURCE_DEFAULT);
            CHECK(std::strcmp(snap.code, "ENG") == 0);
        }

        // 4. UTF-16LE BOM bsx.ini persistence + startup loading of [BSX] Language + invalid fallback.
        {
            const fs::path sub = root / "utf16";
            fs::create_directories(sub / "plugins", ec);
            const fs::path ini_path = sub / "bsx.ini";
            const fs::path xml_path = sub / "user_engine_option_save.xml";
            write_bytes(xml_path, make_xml("\t\t\t<OptionStringVector Name=\"_textLanguage\" _value=\"FRE\"/>\n"));

            // Write UTF-16LE BOM bsx.ini with inline comment on Language.
            const std::string ascii = "; utf16 comment\r\n[bsx]\r\nKeys=1\r\nlanguage=GER ; custom\r\n";
            std::string u16("\xFF\xFE", 2);
            for (char c : ascii) { u16.push_back(c); u16.push_back('\0'); }
            write_bytes(ini_path, u16);

            std::string io_err;
            CHECK(bsx::locale::save_bsx_ini_language(ini_path, "kor", io_err));
            const std::string after_u16 = read_bytes(ini_path);
            CHECK(after_u16.size() >= 2 &&
                  static_cast<unsigned char>(after_u16[0]) == 0xFFu &&
                  static_cast<unsigned char>(after_u16[1]) == 0xFEu);
            const auto doc = bsx::settings::read(ini_path);
            CHECK(doc.warnings.empty());
            CHECK(doc.get("BSX", "Keys", 0) == 1);
            CHECK(doc.get_string("BSX", "Language", "auto") == "KOR");

            // Loader reads [BSX] Language=KOR on startup -> overrides FRE XML.
            bsx::Config cfg;
            cfg.plugin_dir = sub / "plugins";
            cfg.log_path = sub / "bsx.log";
            cfg.locale_option_file = xml_path;
            cfg.locale_use_default_option_file = false;
            bsx::Loader loader(cfg);
            auto* svc = static_cast<bsx_locale_service_v1*>(loader.get_service(BSX_LOCALE_SERVICE_V1));
            bsx_locale_snapshot_v1 snap{};
            snap.struct_size = sizeof(snap);
            CHECK(svc && svc->snapshot(svc->context, &snap) == BSX_OK);
            CHECK(snap.source == BSX_LOCALE_SOURCE_OVERRIDE);
            CHECK(std::strcmp(snap.code, "KOR") == 0);
            CHECK(std::strcmp(snap.game_code, "FRE") == 0);
            CHECK(std::strcmp(snap.override_code, "KOR") == 0);

            // Invalid [BSX] Language=Bogus warns and falls back to auto (follows XML FRE).
            const fs::path sub_bad = root / "bad_lang";
            fs::create_directories(sub_bad / "plugins", ec);
            write_bytes(sub_bad / "bsx.ini", "[BSX]\nLanguage=Bogus\n");
            bsx::Config cfg_bad;
            cfg_bad.plugin_dir = sub_bad / "plugins";
            cfg_bad.log_path = sub_bad / "bsx.log";
            cfg_bad.locale_option_file = xml_path;
            cfg_bad.locale_use_default_option_file = false;
            {
                bsx::Loader loader_bad(cfg_bad);
                auto* svc_bad = static_cast<bsx_locale_service_v1*>(loader_bad.get_service(BSX_LOCALE_SERVICE_V1));
                bsx_locale_snapshot_v1 snap_bad{};
                snap_bad.struct_size = sizeof(snap_bad);
                CHECK(svc_bad && svc_bad->snapshot(svc_bad->context, &snap_bad) == BSX_OK);
                CHECK(snap_bad.source == BSX_LOCALE_SOURCE_GAME);
                CHECK(std::strcmp(snap_bad.code, "FRE") == 0);
                CHECK(std::strcmp(snap_bad.override_code, "auto") == 0);
                loader_bad.flush_log();
            }
            const std::string bad_log = read_bytes(sub_bad / "bsx.log");
            CHECK(bad_log.find("[BSX] Language: expected auto or a game language code") != std::string::npos);
        }

        std::cout << "PASS bsx_locale: 15 languages, XML parsing/truncation/sparse-ENG, polling, INI UTF-8/UTF-16LE persistence, security boundaries\n";
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "EXCEPTION: %s\n", e.what());
        return 1;
    }
}
