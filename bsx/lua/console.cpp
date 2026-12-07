// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "host_internal.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace bsx::lua {
namespace {
constexpr size_t kMaxTableOutputChars = 512;
constexpr int kMaxTableDepth = 3;
constexpr int kMaxTableEntries = 16;

void append_bounded(std::string& out, std::string_view part, size_t limit) {
    if (out.size() >= limit || part.empty()) return;
    const size_t n = (std::min)(part.size(), limit - out.size());
    out.append(part.data(), n);
}

bool is_bare_ident(const char* s, size_t len) noexcept {
    if (!s || !len) return false;
    const auto c0 = static_cast<unsigned char>(s[0]);
    if (!((c0 >= 'a' && c0 <= 'z') || (c0 >= 'A' && c0 <= 'Z') || c0 == '_')) return false;
    for (size_t i = 1; i < len; ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}

void format_quoted(std::string& out, const char* s, size_t len, size_t limit) {
    append_bounded(out, "\"", limit);
    for (size_t i = 0; i < len && out.size() + 4 < limit; ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\') { append_bounded(out, "\\", limit); out.push_back(static_cast<char>(c)); }
        else if (c == '\n') append_bounded(out, "\\n", limit);
        else if (c == '\r') append_bounded(out, "\\r", limit);
        else if (c == '\t') append_bounded(out, "\\t", limit);
        else if (c < 0x20) append_bounded(out, "?", limit);
        else out.push_back(static_cast<char>(c));
    }
    append_bounded(out, "\"", limit);
}

void format_scalar(lua_State* L, int idx, std::string& out, size_t limit) {
    const int t = lua_type(L, idx);
    if (t == LUA_TNUMBER) {
        char buf[64]{};
        const int len = std::snprintf(buf, sizeof buf, "%.14g", static_cast<double>(lua_tonumber(L, idx)));
        if (len > 0)
            append_bounded(out, {buf, static_cast<size_t>((std::min)(len, static_cast<int>(sizeof buf - 1)))}, limit);
    } else if (t == LUA_TSTRING) {
        size_t n = 0;
        const char* p = lua_tolstring(L, idx, &n);
        format_quoted(out, p ? p : "", n, limit);
    } else if (t == LUA_TBOOLEAN) {
        append_bounded(out, lua_toboolean(L, idx) ? "true" : "false", limit);
    } else {
        append_bounded(out, lua_typename(L, t), limit);
    }
}

void format_value(lua_State* L, int idx, int depth, std::vector<const void*>& active,
                  std::string& out, size_t limit) {
    if (out.size() >= limit) return;
    if (lua_type(L, idx) != LUA_TTABLE) {
        format_scalar(L, idx, out, limit);
        return;
    }
    const void* ptr = lua_topointer(L, idx);
    if (std::find(active.begin(), active.end(), ptr) != active.end()) {
        append_bounded(out, "<cycle>", limit);
        return;
    }
    if (depth >= kMaxTableDepth) {
        append_bounded(out, "{...}", limit);
        return;
    }
    if (!lua_checkstack(L, 4)) {
        append_bounded(out, "{...}", limit);
        return;
    }
    active.push_back(ptr);
    const int abs_idx = idx > 0 ? idx : lua_gettop(L) + idx + 1;
    append_bounded(out, "{", limit);
    int emitted = 0;
    bool truncated = false;
    lua_pushnil(L);
    while (lua_next(L, abs_idx) != 0) {
        if (emitted >= kMaxTableEntries || out.size() + 8 >= limit) {
            truncated = true;
            lua_pop(L, 2);
            break;
        }
        if (emitted > 0) append_bounded(out, ", ", limit);
        const int kt = lua_type(L, -2);
        if (kt == LUA_TSTRING) {
            size_t kl = 0;
            const char* ks = lua_tolstring(L, -2, &kl);
            if (is_bare_ident(ks, kl)) {
                append_bounded(out, {ks, kl}, limit);
            } else {
                append_bounded(out, "[", limit);
                format_quoted(out, ks ? ks : "", kl, limit);
                append_bounded(out, "]", limit);
            }
            append_bounded(out, " = ", limit);
        } else {
            append_bounded(out, "[", limit);
            format_scalar(L, -2, out, limit);
            append_bounded(out, "] = ", limit);
        }
        format_value(L, -1, depth + 1, active, out, limit);
        lua_pop(L, 1);
        ++emitted;
    }
    if (truncated) append_bounded(out, ", ...", limit);
    append_bounded(out, "}", limit);
    active.pop_back();
}

size_t copy(const std::string& text, char* out, size_t capacity) {
    if (out && capacity) {
        const auto n = (std::min)(text.size(), capacity - 1);
        std::memcpy(out, text.data(), n); out[n] = 0;
    }
    return text.size() + 1;
}
int print(lua_State* L) {
    void* ud = nullptr; lua_getallocf(L, &ud);
    auto& s = *static_cast<Script*>(ud);
    s.scratch.clear();
    for (int i = 1; i <= lua_gettop(L) && s.scratch.size() < 1024; ++i) {
        if (i > 1) s.scratch += '\t';
        size_t n = 0;
        const int type = lua_type(L, i);
        const char* p = nullptr;
        if (type == LUA_TSTRING || type == LUA_TNUMBER) {
            p = lua_tolstring(L, i, &n);
            s.scratch.append(p, (std::min)(n, 1024 - s.scratch.size()));
        } else if (type == LUA_TTABLE) {
            std::string formatted;
            std::vector<const void*> active;
            const size_t budget = (std::min)(kMaxTableOutputChars, 1024 - s.scratch.size());
            format_value(L, i, 0, active, formatted, budget);
            s.scratch.append(formatted);
        } else {
            p = type == LUA_TBOOLEAN ? (lua_toboolean(L, i) ? "true" : "false") : lua_typename(L, type);
            n = std::strlen(p);
            s.scratch.append(p, (std::min)(n, 1024 - s.scratch.size()));
        }
    }
    try { s.owner.console_line(s.scratch); } catch (...) {}
    return 0;
}
}
void setup_console(lua_State* L) {
    lua_pushcfunction(L, print); lua_setglobal(L, "print");
}
void Runtime::console_line(std::string_view line) {
    if (dev_eval_capture && dev_eval_capture->size() < 256) {
        std::string captured;
        const size_t n = (std::min)(line.size(), size_t(4096));
        captured.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            const auto c = static_cast<unsigned char>(line[i]);
            captured.push_back(c < 32 && c != '\n' && c != '\t' ? '?' : static_cast<char>(c));
        }
        dev_eval_capture->push_back(std::move(captured));
    }
    std::lock_guard<std::mutex> lock(console_mutex);
    // Bounded native storage independent of Lua's allocator; no unlimited log.
    for (size_t i = 0, n = (std::min)(line.size(), size_t(4096)); i < n; ++i) {
        const auto c = static_cast<unsigned char>(line[i]);
        console_output += c < 32 && c != '\n' && c != '\t' ? '?' : static_cast<char>(c);
    }
    console_output += '\n';
    if (console_output.size() > 32768) console_output.erase(0, console_output.size() - 32768);
}
void Runtime::init_console_service() {
    script_status_api = {sizeof(script_status_api), 1, this,
        [](void* context, uint32_t* out) -> bsx_result {
            if (!out) return BSX_E_ARGS;
            auto& r = *static_cast<Runtime*>(context);
            std::lock_guard<std::mutex> lock(r.status_mutex);
            *out = static_cast<uint32_t>(r.published_rows.size());
            return r.reported ? BSX_OK : BSX_E_UNAVAILABLE;
        },
        [](void* context, uint32_t index, bsx_status_row_v1* out) -> bsx_result {
            if (!out) return BSX_E_ARGS;
            auto& r = *static_cast<Runtime*>(context);
            std::lock_guard<std::mutex> lock(r.status_mutex);
            if (index >= r.published_rows.size()) return BSX_E_NOT_FOUND;
            *out = r.published_rows[index]; return BSX_OK;
        }};
    console_api = {sizeof(console_api), 1, this,
        [](void* context, char* out, size_t capacity) -> size_t {
            try {
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.status_mutex);
                return copy(r.reported ? r.published_scripts : "pending: first FRAME", out, capacity);
            } catch (...) { if (out && capacity) out[0] = 0; return 1; }
        },
        [](void* context, const char* source, size_t length) -> int {
            if (!source || !length || length > 4096 || std::memchr(source, 0, length)) return 0;
            try {
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.console_mutex);
                if (r.console_pending.size() >= 8) return 0;
                r.console_pending.emplace_back(source, length); return 1;
            } catch (...) { return 0; }
        },
        [](void* context, char* out, size_t capacity) -> size_t {
            try {
                auto& r = *static_cast<Runtime*>(context);
                std::lock_guard<std::mutex> lock(r.console_mutex);
                return copy(r.console_output, out, capacity);
            } catch (...) { if (out && capacity) out[0] = 0; return 1; }
        }};
}
void Runtime::run_console() {
    std::vector<std::string> batch;
    {
        std::lock_guard<std::mutex> lock(console_mutex);
        if (console_pending.empty()) return;
        const std::size_t n = (std::min)(console_pending.size(), std::size_t(8));
        batch.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            batch.push_back(std::move(console_pending[i]));
        }
        console_pending.erase(console_pending.begin(),
                              console_pending.begin() + static_cast<std::ptrdiff_t>(n));
    }
    for (auto& source : batch) {
        (void)exec_console_source(std::move(source));
    }
}
bool Runtime::exec_console_source(std::string source, std::string* error_out) {
    auto fail = [&](std::string msg) -> bool {
        console_line(msg);
        if (error_out) *error_out = std::move(msg);
        return false;
    };
    if (source.compare(0, 8, ":reload ") == 0) {
        const auto folder = source.substr(8);
        auto it = std::find_if(scripts.begin(), scripts.end(), [&](const auto& s) { return s->folder == folder; });
        if (it == scripts.end()) return fail("reload refused: unknown script folder " + folder);
        auto& s = **it;
        // Stop before events/timers and never execute an old approved unload
        // callback after a manual request. load() rechecks the complete snapshot.
        s.stop(false); changed.erase(folder); load(s);
        publish_status();
        console_line("reloaded [" + folder + "]: " + s.display_state());
        if (!s.approval_lines.empty()) console_line(s.approval_lines);
        return true;
    }
    if (source == ":reload-all") {
        std::size_t count = 0;
        for (auto& s : scripts) {
            if (!s) continue;
            s->stop(false);
            changed.erase(s->folder);
        }
        for (auto& s : scripts) {
            if (!s) continue;
            load(*s);
            ++count;
        }
        publish_status();
        console_line("reloaded all (" + std::to_string(count) + " scripts)");
        return true;
    }
    if (source == ":pause-all" || source == ":resume-all") {
        const bool pause = source == ":pause-all";
        std::size_t count = 0;
        for (auto& s : scripts) {
            if (!s || s->state != "on") continue;
            if (pause || s->paused.load(std::memory_order_relaxed)) ++count;
            set_script_paused(*s, pause);
        }
        publish_status();
        console_line(std::string(pause ? "paused all (" : "resumed all (") + std::to_string(count) + " scripts)");
        return true;
    }
    if (source.compare(0, 7, ":pause ") == 0 || source.compare(0, 8, ":resume ") == 0) {
        const bool pause = source[1] == 'p';
        const auto folder = source.substr(pause ? 7 : 8);
        auto it = std::find_if(scripts.begin(), scripts.end(), [&](const auto& s) { return s->folder == folder; });
        if (it == scripts.end()) return fail(std::string(pause ? "pause" : "resume") + " refused: unknown script folder " + folder);
        auto& s = **it;
        if (s.state != "on") return fail(std::string(pause ? "pause" : "resume") + " refused: [" + folder + "] is " + s.display_state());
        set_script_paused(s, pause);
        publish_status();
        console_line(std::string(pause ? "paused [" : "resumed [") + folder + "]: " + s.display_state());
        return true;
    }
    if (source == ":list") {
        publish_status();
        std::lock_guard<std::mutex> lock(status_mutex);
        console_line(published_scripts.empty() ? "no scripts loaded" : published_scripts);
        return true;
    }
    if (!console) {
        console = std::make_unique<Script>(*this);
        auto& s = *console;
        s.console = true; s.folder = "<console>"; s.manifest.name = "Lua console"; s.manifest.lua_api = 3;
        // Interactive text has no approved static-file snapshot. Native folder
        // approvals (even for "<console>") never apply to this state. Changes
        // remains a separate opt-in to the existing typed helpers only.
        s.manifest.native = false; s.native_allowed = false;
        s.changes_allowed = api.config_int && api.config_int(api.self, "Console", "Changes", 0) == 1;
        s.manifest.changes = s.changes_allowed;
        s.scratch.reserve(string_limit);
        s.L = lua_newstate(Script::allocate, &s);
        if (!s.L) s.off("cannot allocate console state");
        else if (s.call(LUA_NOREF)) s.state = "on";
        console_line(s.changes_allowed ? "Console typed changes enabled by ini; native tier remains disabled."
                                      : "Console read-only. No declared game IDs, files, subscriptions or timers.");
    }
    auto& s = *console;
    if (s.state != "on") return fail(s.state + "; restart BSX to reset console");
    console_line("> " + source);
    s.source = std::move(source);
    const bool call_ok = s.call(console_chunk_ref);
    s.source.clear();
    if (!call_ok) {
        if (error_out) *error_out = s.last_error.empty() ? s.state : s.last_error;
        if (s.state != "on") console_line(s.state);
        return false;
    }
    return true;
}
}
