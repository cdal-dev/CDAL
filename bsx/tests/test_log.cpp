#include "../src/buffered_log.hpp"
#include <atomic>
#include <cstdio>
#include <fstream>
#include <iterator>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
std::string read(const std::filesystem::path& path) { std::ifstream f(path); return {std::istreambuf_iterator<char>(f), {}}; }
std::size_t occurrences(const std::string& text, const std::string& needle) {
    std::size_t n = 0, pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) { ++n; pos += needle.size(); }
    return n;
}
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path scratch = argv[1];
    std::filesystem::remove_all(scratch);
    std::filesystem::create_directories(scratch);
    const auto path = scratch / "buffered.log";
    const auto old_path = scratch / "buffered.old.log";
    {
        std::ofstream seed(path, std::ios::binary | std::ios::trunc);
        seed << "previous session line\n";
    }
    std::atomic<unsigned> ticks{0};
    {
        bsx::BufferedLog log(path, [&] { ++ticks; });
        CHECK(read(old_path) == "previous session line\n");
        for (unsigned i = 0; i < 500; ++i) log.write("Noisy", BSX_LOG_INFO, "burst");
        log.write("Quiet", BSX_LOG_INFO, "independent plugin");
        log.write("Noisy", BSX_LOG_ERROR, "host crash diagnostic", true); // must bypass the exhausted budget
        auto text = read(path);
        CHECK(occurrences(text, "[Noisy] burst") == bsx::BufferedLog::lines_per_second);
        CHECK(text.find("suppressed 400 log line(s)") != std::string::npos);
        CHECK(text.find("[Quiet] independent plugin") != std::string::npos);
        CHECK(text.find("[Noisy] host crash diagnostic") != std::string::npos);
        log.write("Quiet", BSX_LOG_INFO, "background flush");
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (ticks.load() == 0 && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(read(path).find("background flush") != std::string::npos);
        // Diagnostic writes bypass per-plugin rate limits and wake the background writer
        // without flushing synchronously on the caller or advancing periodic maintenance.
        for (unsigned i = 0; i < bsx::BufferedLog::lines_per_second + 20; ++i)
            log.write("LuaHost", BSX_LOG_INFO, "script spam");
        const unsigned ticks_before_diag = ticks.load();
        log.write("LuaHost", BSX_LOG_WARN, "async host diagnostic", bsx::LogUrgency::Diagnostic);
        const auto diag_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (read(path).find("[LuaHost] async host diagnostic") == std::string::npos &&
               std::chrono::steady_clock::now() < diag_deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        CHECK(read(path).find("[LuaHost] async host diagnostic") != std::string::npos);
        CHECK(ticks.load() <= ticks_before_diag + 1);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        log.write("Noisy", BSX_LOG_INFO, "new rate window");
        log.write("Quiet", BSX_LOG_INFO, std::string(5000, 'x'));
        log.write("Quiet", BSX_LOG_INFO, "before_try_flush_1");
        log.try_flush();
        log.write("Quiet", BSX_LOG_INFO, "after_try_flush_1");
        log.flush();
        log.write("Quiet", BSX_LOG_INFO, "before_try_flush_2");
        log.try_flush();
        log.write("Quiet", BSX_LOG_INFO, "after_try_flush_2");
        log.flush();
        log.write("Quiet", BSX_LOG_INFO, "shutdown flush");
    }
    const auto text = read(path);
    CHECK(text.find("new rate window") != std::string::npos);
    CHECK(text.find("[truncated]") != std::string::npos);
    const auto p1 = text.find("before_try_flush_1");
    const auto p2 = text.find("after_try_flush_1");
    const auto p3 = text.find("before_try_flush_2");
    const auto p4 = text.find("after_try_flush_2");
    CHECK(p1 != std::string::npos && p2 != std::string::npos && p3 != std::string::npos && p4 != std::string::npos);
    CHECK(p1 < p2 && p2 < p3 && p3 < p4);
    CHECK(text.find("shutdown flush") != std::string::npos);
    CHECK(text.size() >= 19 && text[4] == '-' && text[7] == '-' && text[10] == ' ' && text[13] == ':' && text[16] == ':');
    if (!failures) std::puts("BSX log passed: per-plugin rate limit, critical bypass, background/shutdown flush, bounded lines");
    return failures ? 1 : 0;
}
