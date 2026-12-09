// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <bsx/locale.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>

namespace bsx {

namespace locale {

struct LanguageEntry {
    const char* code;
    const char* native_name;
    std::uint32_t flags;
};

inline constexpr std::uint32_t kLanguageCount = 15u;

// Lookup by canonical code (ASCII case-insensitive); returns nullptr if unknown.
const LanguageEntry* find_language(std::string_view code) noexcept;
const LanguageEntry& language_by_index(std::uint32_t index) noexcept;

// True for "auto" or any of the 15 canonical codes (ASCII case-insensitive).
bool is_valid_language_setting(std::string_view value) noexcept;

// Returns "auto" or canonical uppercase code ("ENG".."ARA"), or "" if invalid.
std::string normalize_language_setting(std::string_view value);

// Default path: %LOCALAPPDATA%\Pearl Abyss\CD\save\user_engine_option_save.xml on Windows,
// empty on non-Windows.
std::filesystem::path default_game_option_file();

enum class XmlParseStatus { Complete, Incomplete };

struct XmlParseResult {
    XmlParseStatus status = XmlParseStatus::Incomplete;
    std::string code;          // canonical code ("ENG".."ARA") when complete and known, else ""
    bool known = false;        // true when XML was valid and either omitted _textLanguage (ENG) or matched a known code
};

// Parses user_engine_option_save.xml for <... Name="_textLanguage" _value="CODE"/> regardless
// of attribute order. Requires closing </EngineOptionSave> to avoid reading mid-write files.
XmlParseResult parse_game_option_xml(std::string_view xml);

// Losslessly updates or inserts [BSX] Language=<value> in bsx.ini, preserving comments,
// line endings, and UTF-8 / UTF-16LE encoding, via atomic temp-file replacement.
bool save_bsx_ini_language(const std::filesystem::path& ini_path, std::string_view value, std::string& err);

}  // namespace locale

class LocaleManager {
public:
    struct Options {
        std::filesystem::path ini_path;      // BSX/bsx.ini for persistence
        std::filesystem::path option_file;   // empty -> default_game_option_file() when use_default_option_file is true
        bool use_default_option_file = true;
        std::string initial_setting = "auto";
        std::uint64_t poll_interval_ms = 1000;
        std::function<std::uint64_t()> clock_ms; // null -> monotonic system clock
        std::function<void(bsx_log_level, const std::string&)> log;
        std::function<bool(bsx_plugin*)> allow_control;
    };

    explicit LocaleManager(Options options);
    LocaleManager(const LocaleManager&) = delete;
    LocaleManager& operator=(const LocaleManager&) = delete;

    bsx_locale_service_v1* service() noexcept { return &service_; }
    bsx_locale_control_service_v1* control_service() noexcept { return &control_service_; }

    // Fast throttled poll (safe to call every FRAME; lock-free between poll intervals).
    void poll_if_due();

    std::uint64_t revision();
    bsx_result snapshot(bsx_locale_snapshot_v1* out);
    bsx_result refresh();
    std::uint32_t language_count() const noexcept { return locale::kLanguageCount; }
    bsx_result language_at(std::uint32_t index, bsx_locale_info_v1* out) const noexcept;

    bsx_result set_override(bsx_plugin* self, const char* code_or_auto, std::uint8_t persist,
                            char* err_out, std::size_t err_cap);

    // One-line summary for BSX startup logging.
    std::string summary();

private:
    std::uint64_t now_ms() const noexcept;
    void refresh_internal(bool force, std::uint64_t now);
    bool refresh_xml_locked(bool force);
    bool recompute_locked();
    void emit_log(bsx_log_level level, const std::string& msg) const;

    static std::uint64_t api_revision(void* context);
    static bsx_result api_snapshot(void* context, bsx_locale_snapshot_v1* out);
    static bsx_result api_refresh(void* context);
    static std::uint32_t api_language_count(void* context);
    static bsx_result api_language_at(void* context, std::uint32_t index, bsx_locale_info_v1* out);
    static bsx_result api_set_override(void* context, bsx_plugin* self,
                                       const char* code_or_auto, std::uint8_t persist,
                                       char* err_out, std::size_t err_cap);

    Options options_;
    std::filesystem::path option_file_;
    bsx_locale_service_v1 service_{};
    bsx_locale_control_service_v1 control_service_{};

    mutable std::mutex mutex_;
    std::atomic<std::uint64_t> revision_{1};
    std::atomic<std::uint64_t> last_poll_ms_{0};

    bool has_file_stamp_ = false;
    std::uint64_t file_mtime_ = 0;
    std::uint64_t file_size_ = 0;

    std::string override_code_ = "auto";
    std::string game_code_ = "ENG";
    bool game_from_xml_ = false;

    std::string active_code_ = "ENG";
    std::uint32_t active_source_ = BSX_LOCALE_SOURCE_DEFAULT;
    std::uint32_t active_flags_ = 0;
    std::uint32_t active_index_ = 0;
};

}  // namespace bsx
