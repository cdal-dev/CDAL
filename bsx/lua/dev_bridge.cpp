// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "dev_bridge.hpp"
#include "host_internal.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <sddl.h>

namespace bsx::lua {
namespace {
constexpr const wchar_t* kPipeName = L"\\\\.\\pipe\\BSX.Lua.DevBridge.v1";
constexpr DWORD kMaxInstances = 4;
constexpr std::size_t kMaxRequestBytes = 64 * 1024;
constexpr auto kFrameWaitTimeout = std::chrono::milliseconds(2500);

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8]{};
                std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

std::string error_json(std::string_view msg) {
    return "{\"ok\":false,\"error\":\"" + json_escape(msg) + "\"}";
}

std::string current_build_name() {
    using Fn = const char* (*)();
    const HMODULE m = ::GetModuleHandleW(L"cdal.dll");
    if (!m) return {};
    const auto fn = reinterpret_cast<Fn>(reinterpret_cast<void (*)()>(::GetProcAddress(m, "cdal_build_name")));
    if (!fn) return {};
    const char* b = fn();
    return b ? std::string(b) : std::string();
}

void skip_ws(std::string_view s, std::size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
}

bool append_utf8(std::string& out, unsigned cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        return false;
    }
    return true;
}

bool parse_hex4(std::string_view s, std::size_t& i, unsigned& out) {
    if (i + 4 > s.size()) return false;
    unsigned v = 0;
    for (int k = 0; k < 4; ++k) {
        const char ch = s[i++];
        v <<= 4;
        if (ch >= '0' && ch <= '9') v |= static_cast<unsigned>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') v |= static_cast<unsigned>(ch - 'a' + 10);
        else if (ch >= 'A' && ch <= 'F') v |= static_cast<unsigned>(ch - 'A' + 10);
        else return false;
    }
    out = v;
    return true;
}

bool parse_json_string(std::string_view s, std::size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '"') return false;
    ++i;
    while (i < s.size()) {
        const char c = s[i++];
        if (c == '"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            const char e = s[i++];
            switch (e) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned cp = 0;
                if (!parse_hex4(s, i, cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                    std::size_t save = i;
                    i += 2;
                    unsigned low = 0;
                    if (parse_hex4(s, i, low) && low >= 0xDC00 && low <= 0xDFFF) {
                        cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    } else {
                        i = save;
                    }
                }
                if (!append_utf8(out, cp)) return false;
                break;
            }
            default: return false;
            }
        } else if (static_cast<unsigned char>(c) < 0x20) {
            return false;
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool skip_json_value(std::string_view s, std::size_t& i) {
    skip_ws(s, i);
    if (i >= s.size()) return false;
    if (s[i] == '"') {
        std::string tmp;
        return parse_json_string(s, i, tmp);
    }
    if (s[i] == '{' || s[i] == '[') {
        const char close = s[i] == '{' ? '}' : ']';
        int depth = 1;
        ++i;
        while (i < s.size() && depth > 0) {
            if (s[i] == '"') {
                std::string tmp;
                if (!parse_json_string(s, i, tmp)) return false;
                continue;
            }
            if (s[i] == '{' || s[i] == '[') ++depth;
            else if (s[i] == '}' || s[i] == ']') {
                if (depth == 1 && s[i] != close) return false;
                --depth;
            }
            ++i;
        }
        return depth == 0;
    }
    const std::size_t start = i;
    while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' &&
           s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') {
        ++i;
    }
    return i > start;
}

struct BridgeRequest {
    std::string op;
    std::string folder;
    std::string code;
    std::string query;
    std::string table;
    std::string filter;
    std::string channel;
    std::string script_id;
    std::string tweaks_json;
    uint64_t since_seq = 0;
    uint32_t limit = 50;
    uint32_t cursor = 0;
    int32_t priority = 0;
    bool has_priority = false;
    bool muted = false;
    bool has_muted = false;
    bool clear = false;
    uint32_t caps_mask = 0;
};

bool parse_json_bool(std::string_view s, std::size_t& i, bool& out) {
    if (s.compare(i, 4, "true") == 0) {
        const std::size_t end = i + 4;
        if (end == s.size() || s[end] == ',' || s[end] == '}' || s[end] == ' ' || s[end] == '\t' || s[end] == '\r' || s[end] == '\n') {
            i = end;
            out = true;
            return true;
        }
    }
    if (s.compare(i, 5, "false") == 0) {
        const std::size_t end = i + 5;
        if (end == s.size() || s[end] == ',' || s[end] == '}' || s[end] == ' ' || s[end] == '\t' || s[end] == '\r' || s[end] == '\n') {
            i = end;
            out = false;
            return true;
        }
    }
    return false;
}

bool parse_json_i64(std::string_view s, std::size_t& i, int64_t& out) {
    const std::size_t start = i;
    bool neg = false;
    if (i < s.size() && s[i] == '-') {
        neg = true;
        ++i;
    }
    if (i >= s.size() || s[i] < '0' || s[i] > '9') {
        i = start;
        return false;
    }
    uint64_t mag = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
        const unsigned d = static_cast<unsigned>(s[i] - '0');
        if (mag > (9223372036854775807ULL - d) / 10ULL) {
            i = start;
            return false;
        }
        mag = mag * 10ULL + d;
        ++i;
    }
    if (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') {
        i = start;
        return false;
    }
    out = neg ? -static_cast<int64_t>(mag) : static_cast<int64_t>(mag);
    return true;
}

bool parse_request(std::string_view line, BridgeRequest& out, std::string& err) {
    std::size_t i = 0;
    skip_ws(line, i);
    if (i >= line.size() || line[i] != '{') {
        err = "expected JSON object";
        return false;
    }
    ++i;
    skip_ws(line, i);
    if (i < line.size() && line[i] == '}') {
        err = "missing op";
        return false;
    }
    while (i < line.size()) {
        skip_ws(line, i);
        std::string key;
        if (!parse_json_string(line, i, key)) {
            err = "expected object key";
            return false;
        }
        skip_ws(line, i);
        if (i >= line.size() || line[i] != ':') {
            err = "expected ':'";
            return false;
        }
        ++i;
        skip_ws(line, i);
        if (key == "op" || key == "folder" || key == "code" || key == "query" ||
            key == "table" || key == "filter" || key == "channel" || key == "script_id" ||
            key == "tweaks_json" || key == "json") {
            std::string val;
            if (i < line.size() && line[i] == 'n' && line.compare(i, 4, "null") == 0) {
                i += 4;
                val.clear();
            } else if (!parse_json_string(line, i, val)) {
                err = "expected string value for " + key;
                return false;
            }
            if (key == "op") out.op = std::move(val);
            else if (key == "folder") out.folder = std::move(val);
            else if (key == "code") out.code = std::move(val);
            else if (key == "query") out.query = std::move(val);
            else if (key == "table") out.table = std::move(val);
            else if (key == "filter") out.filter = std::move(val);
            else if (key == "channel") out.channel = std::move(val);
            else if (key == "script_id") out.script_id = std::move(val);
            else out.tweaks_json = std::move(val);
        } else if (key == "tweaks" && i < line.size() && line[i] == '{') {
            const std::size_t obj_start = i;
            if (!skip_json_value(line, i)) {
                err = "invalid tweaks object";
                return false;
            }
            out.tweaks_json = std::string(line.substr(obj_start, i - obj_start));
        } else if (key == "has_priority" || key == "has_muted" || key == "muted" || key == "clear") {
            bool b = false;
            if (!parse_json_bool(line, i, b)) {
                err = "expected boolean value for " + key;
                return false;
            }
            if (key == "has_priority") out.has_priority = b;
            else if (key == "has_muted") out.has_muted = b;
            else if (key == "muted") out.muted = b;
            else out.clear = b;
        } else if (key == "limit" || key == "cursor" || key == "priority" || key == "caps_mask" || key == "since_seq") {
            if (i < line.size() && line[i] == 'n' && line.compare(i, 4, "null") == 0) {
                i += 4;
            } else {
                int64_t n = 0;
                if (!parse_json_i64(line, i, n)) {
                    err = "expected integer value for " + key;
                    return false;
                }
                if (key == "limit") out.limit = n < 1 ? 1u : (n > 200 ? 200u : static_cast<uint32_t>(n));
                else if (key == "cursor") out.cursor = n < 0 ? 0u : (n > 65535 ? 65535u : static_cast<uint32_t>(n));
                else if (key == "since_seq") out.since_seq = n < 0 ? 0ULL : static_cast<uint64_t>(n);
                else if (key == "priority") {
                    out.priority = n < -1000 ? -1000 : (n > 1000 ? 1000 : static_cast<int32_t>(n));
                    out.has_priority = true;
                } else {
                    out.caps_mask = n < 0 ? 0u : static_cast<uint32_t>(n);
                }
            }
        } else {
            if (!skip_json_value(line, i)) {
                err = "invalid JSON field value";
                return false;
            }
        }
        skip_ws(line, i);
        if (i >= line.size()) {
            err = "unterminated JSON object";
            return false;
        }
        if (line[i] == ',') { ++i; continue; }
        if (line[i] == '}') { ++i; break; }
        err = "expected ',' or '}'";
        return false;
    }
    skip_ws(line, i);
    if (i != line.size()) {
        err = "trailing characters after JSON object";
        return false;
    }
    if (out.op.empty()) {
        err = "missing op";
        return false;
    }
    return true;
}

struct SecurityHolder {
    PSECURITY_DESCRIPTOR sd = nullptr;
    ~SecurityHolder() { if (sd) ::LocalFree(sd); }
};

bool build_current_user_sd(SecurityHolder& holder) {
    HANDLE token = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    struct TokenGuard { HANDLE h; ~TokenGuard() { if (h) ::CloseHandle(h); } } tg{token};
    DWORD needed = 0;
    ::GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (!needed || ::GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;
    std::vector<BYTE> buf(needed);
    if (!::GetTokenInformation(token, TokenUser, buf.data(), needed, &needed)) return false;
    const auto* tu = reinterpret_cast<const TOKEN_USER*>(buf.data());
    LPWSTR sid_str = nullptr;
    if (!::ConvertSidToStringSidW(tu->User.Sid, &sid_str)) return false;
    struct SidGuard { LPWSTR p; ~SidGuard() { if (p) ::LocalFree(p); } } sg{sid_str};
    const std::wstring sddl = std::wstring(L"D:(A;;GA;;;") + sid_str + L")";
    return ::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &holder.sd, nullptr) != FALSE;
}

struct PendingJob {
    BridgeRequest req;
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    std::atomic<bool> cancelled{false};
    std::string response;
};

std::string build_scripts_json_array(const Runtime& rt) {
    std::string arr = "[";
    bool first = true;
    for (const auto& sp : rt.scripts) {
        if (!sp) continue;
        if (!first) arr += ',';
        first = false;
        const auto& s = *sp;
        arr += "{\"folder\":\"" + json_escape(s.folder) +
               "\",\"name\":\"" + json_escape(s.manifest.name) +
               "\",\"state\":\"" + json_escape(s.state) +
               "\",\"display_state\":\"" + json_escape(s.display_state()) +
               "\",\"lua_api\":" + std::to_string(s.manifest.lua_api) +
               ",\"errors\":" + std::to_string(s.error_count) +
               ",\"paused\":" + std::string(s.paused.load(std::memory_order_relaxed) ? "true" : "false") +
               ",\"last_error\":\"" + json_escape(s.last_error) + "\"}";
    }
    arr += ']';
    return arr;
}

class DevBridgeImpl final : public DevBridge {
public:
    explicit DevBridgeImpl(Runtime& rt) : rt_(rt) {}
    ~DevBridgeImpl() override { stop(); }

    bool start(std::string& err) {
        if (!build_current_user_sd(sd_)) {
            err = "cannot build current-user pipe security descriptor";
            return false;
        }
        stop_event_ = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        io_event_ = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_event_ || !io_event_) {
            err = "cannot create dev bridge events";
            close_events();
            return false;
        }
        thread_ = std::thread([this] { run(); });
        return true;
    }

    void drain(Runtime& rt) override {
        std::deque<std::shared_ptr<PendingJob>> batch;
        {
            std::lock_guard<std::mutex> lock(jobs_mutex_);
            batch.swap(jobs_);
        }
        for (auto& job : batch) {
            if (job->cancelled.load(std::memory_order_acquire)) continue;
            std::string resp;
            if (stopping_.load(std::memory_order_acquire)) {
                resp = error_json("shutting down");
            } else {
                try {
                    resp = execute_on_frame(rt, job->req);
                } catch (const std::exception& e) {
                    resp = error_json(e.what());
                } catch (...) {
                    resp = error_json("dev bridge frame execution failed");
                }
            }
            {
                std::lock_guard<std::mutex> jl(job->mutex);
                job->response = std::move(resp);
                job->done = true;
            }
            job->cv.notify_one();
        }
    }

    void stop() override {
        const bool already = stopping_.exchange(true, std::memory_order_acq_rel);
        if (!already && stop_event_) ::SetEvent(stop_event_);
        {
            std::lock_guard<std::mutex> lock(jobs_mutex_);
            while (!jobs_.empty()) {
                auto job = std::move(jobs_.front());
                jobs_.pop_front();
                {
                    std::lock_guard<std::mutex> jl(job->mutex);
                    if (!job->done) {
                        job->response = error_json("shutting down");
                        job->done = true;
                    }
                }
                job->cv.notify_one();
            }
        }
        if (thread_.joinable()) thread_.join();
        close_events();
    }

private:
    const wchar_t* pipe_name() const {
        return rt_.limits.dev_bridge_pipe.empty() ? kPipeName : rt_.limits.dev_bridge_pipe.c_str();
    }

    void close_events() {
        if (io_event_) { ::CloseHandle(io_event_); io_event_ = nullptr; }
        if (stop_event_) { ::CloseHandle(stop_event_); stop_event_ = nullptr; }
    }

    bool wait_overlapped(HANDLE pipe, OVERLAPPED& ov, DWORD& bytes, DWORD timeout_ms = INFINITE) {
        const HANDLE handles[2]{stop_event_, ov.hEvent};
        const DWORD w = ::WaitForMultipleObjects(2, handles, FALSE, timeout_ms);
        if (w != WAIT_OBJECT_0 + 1) {
            ::CancelIoEx(pipe, &ov);
            DWORD dummy = 0;
            ::GetOverlappedResult(pipe, &ov, &dummy, TRUE);
            return false;
        }
        return ::GetOverlappedResult(pipe, &ov, &bytes, FALSE) != FALSE;
    }

    bool write_all(HANDLE pipe, const std::string& data) {
        std::size_t off = 0;
        while (off < data.size()) {
            if (stopping_.load(std::memory_order_acquire)) return false;
            ::ResetEvent(io_event_);
            OVERLAPPED ov{};
            ov.hEvent = io_event_;
            const DWORD chunk = static_cast<DWORD>((std::min)(data.size() - off, std::size_t(65536)));
            DWORD wrote = 0;
            if (!::WriteFile(pipe, data.data() + off, chunk, &wrote, &ov)) {
                if (::GetLastError() != ERROR_IO_PENDING) return false;
                if (!wait_overlapped(pipe, ov, wrote, 5000)) return false;
            }
            if (wrote == 0) return false;
            off += wrote;
        }
        return true;
    }

    std::string handle_line(std::string_view raw) {
        BridgeRequest req;
        std::string parse_err;
        if (!parse_request(raw, req, parse_err)) return error_json(parse_err);

        if (req.op == "ping") {
            std::size_t script_count = 0;
            {
                std::lock_guard<std::mutex> lock(rt_.status_mutex);
                script_count = rt_.published_rows.size();
            }
            return "{\"ok\":true,\"protocol\":1,\"build\":\"" + json_escape(current_build_name()) +
                   "\",\"scripts\":" + std::to_string(script_count) + ",\"dev_mode\":true}";
        }
        if (req.op != "status" && req.op != "reload" && req.op != "eval" &&
            req.op != "inspect" && req.op != "item_search" && req.op != "table_search" &&
            req.op != "event_spy" && req.op != "tweaks_preview" && req.op != "tweaks_revert" &&
            req.op != "hooks_override" && req.op != "approve_script") {
            return error_json("unknown op: " + req.op);
        }
        if (req.op == "eval") {
            if (req.code.empty() || req.code.size() > 4096 || req.code.find('\0') != std::string::npos) {
                return error_json("eval code must be 1..4096 non-null bytes");
            }
        }
        if (stopping_.load(std::memory_order_acquire)) return error_json("shutting down");

        auto job = std::make_shared<PendingJob>();
        job->req = std::move(req);
        {
            std::lock_guard<std::mutex> lock(jobs_mutex_);
            if (stopping_.load(std::memory_order_acquire)) return error_json("shutting down");
            if (jobs_.size() >= 32) return error_json("dev bridge queue full");
            jobs_.push_back(job);
        }
        std::unique_lock<std::mutex> jl(job->mutex);
        const bool finished = job->cv.wait_for(jl, kFrameWaitTimeout, [&] {
            return job->done || stopping_.load(std::memory_order_acquire);
        });
        if (!finished || !job->done) {
            job->cancelled.store(true, std::memory_order_release);
            return error_json(stopping_.load(std::memory_order_acquire) ? "shutting down"
                                                                       : "game FRAME loop timed out");
        }
        return job->response;
    }

    std::string execute_on_frame(Runtime& rt, const BridgeRequest& req) {
        if (req.op == "status") {
            rt.publish_status();
            return "{\"ok\":true,\"protocol\":1,\"build\":\"" + json_escape(current_build_name()) +
                   "\",\"scripts\":" + build_scripts_json_array(rt) + "}";
        }
        if (req.op == "reload") {
            if (!req.folder.empty()) {
                auto it = std::find_if(rt.scripts.begin(), rt.scripts.end(),
                    [&](const auto& s) { return s && s->folder == req.folder; });
                if (it == rt.scripts.end()) {
                    return error_json("unknown script folder: " + req.folder);
                }
                auto& s = **it;
                s.stop(false);
                rt.changed.erase(s.folder);
                rt.load(s);
                rt.publish_status();
                const std::string line = "dev bridge reloaded [" + s.folder + "]: " + s.display_state();
                rt.console_line(line);
                if (!s.approval_lines.empty()) rt.console_line(s.approval_lines);
                return "{\"ok\":true,\"reloaded\":1,\"folder\":\"" + json_escape(s.folder) +
                       "\",\"state\":\"" + json_escape(s.state) +
                       "\",\"display_state\":\"" + json_escape(s.display_state()) +
                       "\",\"last_error\":\"" + json_escape(s.last_error) +
                       "\",\"approval_lines\":\"" + json_escape(s.approval_lines) + "\"}";
            }
            std::size_t count = 0;
            for (auto& s : rt.scripts) {
                if (!s) continue;
                s->stop(false);
                rt.changed.erase(s->folder);
                rt.load(*s);
                ++count;
            }
            rt.publish_status();
            rt.console_line("dev bridge reloaded all (" + std::to_string(count) + " scripts)");
            return "{\"ok\":true,\"reloaded\":" + std::to_string(count) +
                   ",\"scripts\":" + build_scripts_json_array(rt) + "}";
        }
        if (req.op == "inspect") {
            auto fmt_num = [](double v) -> std::string {
                if (!std::isfinite(v)) return "0";
                char buf[48];
                std::snprintf(buf, sizeof buf, "%.4f", v);
                return std::string(buf);
            };
            const bool wr = rt.world_ready.load(std::memory_order_acquire);
            WorldSnapshot snap;
            bool has_snap = false;
            if (wr && rt.limits.snapshot_provider && rt.requirements.snapshot_world) {
                std::string snap_err;
                has_snap = rt.requirements.snapshot_world(rt.requirements.user, 64, snap, snap_err);
            }
            PlayerStateSnapshot ps{};
            bool has_ps = false;
            if (wr && rt.requirements.read_player_state) {
                std::string ps_err;
                has_ps = rt.requirements.read_player_state(rt.requirements.user, ps, ps_err);
            }
            std::string ps_json = "null";
            if (has_snap || has_ps) {
                const bool has_battle = (has_ps && ps.has_in_battle) || (has_snap && snap.has_in_battle);
                const bool in_battle = (has_ps && ps.has_in_battle) ? ps.in_battle : (has_snap && snap.in_battle);
                const bool has_weapon = (has_ps && ps.has_weapon_out) || (has_snap && snap.has_weapon_out);
                const bool weapon_out = (has_ps && ps.has_weapon_out) ? ps.weapon_out : (has_snap && snap.weapon_out);
                const bool has_cc = (has_ps && ps.has_in_cc_state) || (has_snap && snap.has_in_cc_state);
                const bool in_cc = (has_ps && ps.has_in_cc_state) ? ps.in_cc_state : (has_snap && snap.in_cc_state);
                const bool has_wt = (has_ps && ps.has_weight_level) || (has_snap && snap.has_weight_level);
                const int32_t wt = (has_ps && ps.has_weight_level) ? ps.weight_level : (has_snap ? snap.weight_level : 0);
                ps_json = std::string("{") +
                    "\"controlled_key\":" + std::to_string(has_snap ? snap.controlled_key : 0) +
                    ",\"in_safe_zone\":" + (has_snap && snap.has_in_safe_zone ? (snap.in_safe_zone ? "true" : "false") : "null") +
                    ",\"in_town\":" + (has_snap && snap.has_in_town ? (snap.in_town ? "true" : "false") : "null") +
                    ",\"in_battle\":" + (has_battle ? (in_battle ? "true" : "false") : "null") +
                    ",\"weapon_out\":" + (has_weapon ? (weapon_out ? "true" : "false") : "null") +
                    ",\"in_cc_state\":" + (has_cc ? (in_cc ? "true" : "false") : "null") +
                    ",\"weight_level\":" + (has_wt ? std::to_string(wt) : "null");
                double px = 0.0, py = 0.0, pz = 0.0, pyaw = 0.0;
                bool has_pos = false, has_yaw = false;
                if (has_snap) {
                    for (const auto& a : snap.actors) {
                        if ((a.controlled || (snap.controlled && a.address == snap.controlled)) && a.has_position) {
                            px = a.position[0]; py = a.position[1]; pz = a.position[2];
                            has_pos = true;
                            if (a.has_yaw) { pyaw = a.yaw_deg; has_yaw = true; }
                            break;
                        }
                    }
                }
                if (has_pos) {
                    ps_json += ",\"x\":" + fmt_num(px) + ",\"y\":" + fmt_num(py) + ",\"z\":" + fmt_num(pz);
                }
                if (has_yaw) ps_json += ",\"yaw_deg\":" + fmt_num(pyaw);
                ps_json += "}";
            }

            std::string cam_json = "null";
            CameraPoseSnapshot cam{};
            if (wr && rt.requirements.get_camera_pose) {
                std::string cam_err;
                if (rt.requirements.get_camera_pose(rt.requirements.user, cam, cam_err) && cam.valid) {
                    cam_json = "{\"x\":" + fmt_num(cam.x) + ",\"y\":" + fmt_num(cam.y) + ",\"z\":" + fmt_num(cam.z) +
                               ",\"fov\":" + fmt_num(cam.fov) + ",\"roll_deg\":" + fmt_num(cam.roll_deg) +
                               ",\"fwd_x\":" + fmt_num(cam.fwd_x) + ",\"fwd_y\":" + fmt_num(cam.fwd_y) + ",\"fwd_z\":" + fmt_num(cam.fwd_z) + "}";
                }
            }

            std::string input_json = "null";
            InputBlockFlags bf{};
            if (wr && rt.requirements.read_input_block_flags) {
                std::string bf_err;
                if (rt.requirements.read_input_block_flags(rt.requirements.user, bf, bf_err) && bf.valid) {
                    input_json = std::string("{") +
                        "\"move_blocked\":" + std::to_string(bf.move_blocked) +
                        ",\"mode\":" + std::to_string(bf.mode) +
                        ",\"capture_keyboard\":" + (bf.capture_keyboard ? "true" : "false") +
                        ",\"capture_mouse\":" + (bf.capture_mouse ? "true" : "false") +
                        ",\"capture_camera\":" + (bf.capture_camera ? "true" : "false") + "}";
                }
            }

            std::string actors_json = "[";
            if (has_snap) {
                double cx = 0.0, cy = 0.0, cz = 0.0;
                bool have_c = false;
                for (const auto& a : snap.actors) {
                    if ((a.controlled || (snap.controlled && a.address == snap.controlled)) && a.has_position) {
                        cx = a.position[0]; cy = a.position[1]; cz = a.position[2];
                        have_c = true;
                        break;
                    }
                }
                struct RankedActor { const SnapshotActor* a; double dist; };
                std::vector<RankedActor> ranked;
                ranked.reserve(snap.actors.size());
                for (const auto& a : snap.actors) {
                    double d = 0.0;
                    if (have_c && a.has_position) {
                        const double dx = a.position[0] - cx, dy = a.position[1] - cy, dz = a.position[2] - cz;
                        d = std::sqrt(dx * dx + dy * dy + dz * dz);
                    }
                    ranked.push_back({&a, d});
                }
                std::sort(ranked.begin(), ranked.end(), [](const RankedActor& l, const RankedActor& r) {
                    if (l.a->controlled != r.a->controlled) return l.a->controlled;
                    return l.dist < r.dist;
                });
                const std::size_t n = (std::min)(ranked.size(), std::size_t(16));
                for (std::size_t idx = 0; idx < n; ++idx) {
                    const auto* a = ranked[idx].a;
                    if (idx > 0) actors_json += ',';
                    actors_json += "{\"key\":" + std::to_string(a->key) +
                                   ",\"controlled\":" + (a->controlled ? "true" : "false") +
                                   ",\"distance\":" + fmt_num(ranked[idx].dist) +
                                   ",\"name\":\"" + json_escape(a->has_display_name ? a->display_name : (a->has_character_name ? a->character_name : std::string{})) + "\"";
                    if (a->has_position) {
                        actors_json += ",\"x\":" + fmt_num(a->position[0]) +
                                       ",\"y\":" + fmt_num(a->position[1]) +
                                       ",\"z\":" + fmt_num(a->position[2]);
                    }
                    actors_json += "}";
                }
            }
            actors_json += "]";

            std::string ui_state_json = "null";
            UiStateSnapshot uis{};
            if (wr && rt.requirements.read_ui_state) {
                std::string ui_err;
                if (rt.requirements.read_ui_state(rt.requirements.user, uis, ui_err) && uis.available) {
                    ui_state_json = std::string("{") +
                        "\"available\":true" +
                        ",\"world_map_open\":" + (uis.world_map_open ? "true" : "false") +
                        ",\"main_menu_open\":" + (uis.main_menu_open ? "true" : "false") +
                        ",\"menu_open\":" + (uis.menu_open ? "true" : "false") +
                        ",\"menu_time_scale\":" + fmt_num(uis.menu_time_scale) +
                        ",\"active_control_count\":" + std::to_string(uis.active_control_count) + "}";
                }
            }

            return std::string("{\"ok\":true,\"protocol\":1,\"build\":\"") + json_escape(current_build_name()) +
                   "\",\"world_ready\":" + (wr ? "true" : "false") +
                   ",\"snapshot_provider\":" + (rt.limits.snapshot_provider ? "true" : "false") +
                   ",\"server_commands\":" + (rt.limits.server_commands ? "true" : "false") +
                   ",\"player_state\":" + ps_json +
                   ",\"camera_pose\":" + cam_json +
                   ",\"input_block_flags\":" + input_json +
                   ",\"ui_state\":" + ui_state_json +
                   ",\"actors\":" + actors_json +
                   ",\"conflicts\":" + conflicts_snapshot_json(rt) +
                   ",\"scripts\":" + build_scripts_json_array(rt) + "}";
        }
        if (req.op == "item_search") {
            if (!rt.requirements.search_items) {
                return error_json("item search adapter unavailable");
            }
            std::vector<ItemSearchHit> hits;
            std::string err;
            if (!rt.requirements.search_items(rt.requirements.user, req.query, req.limit, hits, err)) {
                return error_json(err.empty() ? "item search failed" : err);
            }
            std::string items = "[";
            for (std::size_t idx = 0; idx < hits.size(); ++idx) {
                const auto& h = hits[idx];
                if (idx > 0) items += ',';
                items += "{\"row\":" + std::to_string(h.row) +
                         ",\"key\":" + std::to_string(h.key) +
                         ",\"internal_name\":\"" + json_escape(h.internal_name) +
                         "\",\"display_name\":\"" + json_escape(h.display_name) +
                         "\",\"max_stack\":" + std::to_string(h.max_stack) +
                         ",\"max_durability\":" + std::to_string(h.max_durability) +
                         ",\"dyeable\":" + (h.dyeable ? "true" : "false") +
                         ",\"cooldown_ms\":" + std::to_string(h.cooldown_ms) + "}";
            }
            items += ']';
            return "{\"ok\":true,\"items\":" + items + "}";
        }
        if (req.op == "table_search") {
            const std::size_t lim = req.limit > 100 ? 100u : req.limit;
            if (req.table == "items" && req.cursor == 0 && rt.requirements.search_items) {
                std::vector<ItemSearchHit> hits;
                std::string err;
                if (!rt.requirements.search_items(rt.requirements.user, req.query, lim, hits, err))
                    return error_json(err.empty() ? "item search failed" : err);
                std::string rows = "[";
                for (std::size_t idx = 0; idx < hits.size(); ++idx) {
                    const auto& h = hits[idx];
                    if (idx > 0) rows += ',';
                    rows += "{\"row\":" + std::to_string(h.row) +
                            ",\"key\":" + std::to_string(h.key) +
                            ",\"internal_name\":\"" + json_escape(h.internal_name) +
                            "\",\"display_name\":\"" + json_escape(h.display_name) +
                            "\",\"max_stack\":" + std::to_string(h.max_stack) +
                            ",\"max_durability\":" + std::to_string(h.max_durability) +
                            ",\"dyeable\":" + (h.dyeable ? "true" : "false") +
                            ",\"cooldown_ms\":" + std::to_string(h.cooldown_ms) + "}";
                }
                rows += ']';
                return "{\"ok\":true,\"table\":\"items\",\"rows\":" + rows + ",\"next_cursor\":null}";
            }
            if (req.table == "audio") {
                if (!rt.requirements.audio_catalog) return error_json("audio catalog adapter unavailable");
                std::vector<AudioCatalogEntry> entries;
                uint32_t total = 0;
                std::string err;
                if (!rt.requirements.audio_catalog(rt.requirements.user, req.query, lim, entries, total, err))
                    return error_json(err.empty() ? "audio catalog search failed" : err);
                std::string rows = "[";
                for (std::size_t idx = 0; idx < entries.size(); ++idx) {
                    const auto& h = entries[idx];
                    if (idx > 0) rows += ',';
                    rows += "{\"row\":0,\"key\":" + std::to_string(h.event_id) +
                            ",\"internal_name\":\"" + json_escape(h.name) +
                            "\",\"display_name\":\"" + json_escape(h.name) +
                            "\",\"event_id\":" + std::to_string(h.event_id) + "}";
                }
                rows += ']';
                return "{\"ok\":true,\"table\":\"audio\",\"rows\":" + rows + ",\"next_cursor\":null}";
            }
            if (req.table == "audio_observed") {
                if (!rt.requirements.audio_observed_events) return error_json("audio observed events adapter unavailable");
                std::vector<AudioObservedEvent> entries;
                if (!rt.requirements.audio_observed_events(rt.requirements.user, entries))
                    return error_json("audio observed events query failed");
                auto ascii_icontains = [](const std::string& hay, const std::string& needle) -> bool {
                    if (needle.empty()) return true;
                    if (needle.size() > hay.size()) return false;
                    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
                        bool ok = true;
                        for (std::size_t j = 0; j < needle.size(); ++j) {
                            unsigned char a = static_cast<unsigned char>(hay[i + j]);
                            unsigned char b = static_cast<unsigned char>(needle[j]);
                            if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + 32);
                            if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + 32);
                            if (a != b) { ok = false; break; }
                        }
                        if (ok) return true;
                    }
                    return false;
                };
                std::vector<const AudioObservedEvent*> matched;
                for (const auto& h : entries) {
                    const std::string id_str = std::to_string(h.event_id);
                    if (ascii_icontains(h.name, req.query) || ascii_icontains(id_str, req.query)) {
                        matched.push_back(&h);
                    }
                }
                const std::size_t start = req.cursor < matched.size() ? static_cast<std::size_t>(req.cursor) : matched.size();
                const std::size_t end = (std::min)(matched.size(), start + static_cast<std::size_t>(lim));
                std::string rows = "[";
                for (std::size_t idx = start; idx < end; ++idx) {
                    const auto* h = matched[idx];
                    const std::string& label = h->name.empty() ? std::to_string(h->event_id) : h->name;
                    if (idx > start) rows += ',';
                    rows += "{\"row\":0,\"key\":" + std::to_string(h->event_id) +
                            ",\"internal_name\":\"" + json_escape(label) +
                            "\",\"display_name\":\"" + json_escape(label) +
                            "\",\"event_id\":" + std::to_string(h->event_id) +
                            ",\"obj_id\":" + std::to_string(h->obj_id) +
                            ",\"count\":" + std::to_string(h->count) + "}";
                }
                rows += ']';
                const uint32_t next_cur = end < matched.size() ? static_cast<uint32_t>(end) : 0;
                return "{\"ok\":true,\"table\":\"audio_observed\",\"rows\":" + rows +
                       ",\"next_cursor\":" + (next_cur > 0 ? std::to_string(next_cur) : "null") + "}";
            }
            if (req.table == "items" && !rt.requirements.search_table && !rt.requirements.search_items)
                return error_json("item search adapter unavailable");
            DataTableKind kind = DataTableKind::Characters;
            if (req.table == "items") kind = DataTableKind::Items;
            else if (req.table == "categories") kind = DataTableKind::Categories;
            else if (req.table == "characters") kind = DataTableKind::Characters;
            else if (req.table == "skills") kind = DataTableKind::Skills;
            else if (req.table == "buffs") kind = DataTableKind::Buffs;
            else if (req.table == "quests") kind = DataTableKind::Quests;
            else if (req.table == "stores") kind = DataTableKind::Stores;
            else if (req.table == "craft_tools") kind = DataTableKind::CraftTools;
            else if (req.table == "recipes") kind = DataTableKind::Recipes;
            else return error_json("unknown table: expected items, categories, characters, skills, buffs, quests, stores, craft_tools, recipes, audio, or audio_observed");
            if (!rt.requirements.search_table) return error_json("definition table search adapter unavailable");
            std::vector<TableRowHit> hits;
            uint32_t next_cursor = 0;
            std::string err;
            if (!rt.requirements.search_table(rt.requirements.user, kind, req.query, lim, req.cursor, hits, next_cursor, err))
                return error_json(err.empty() ? "table search failed" : err);
            std::string rows = "[";
            for (std::size_t idx = 0; idx < hits.size(); ++idx) {
                const auto& h = hits[idx];
                if (idx > 0) rows += ',';
                rows += "{\"row\":" + std::to_string(h.row) +
                        ",\"key\":" + std::to_string(h.key) +
                        ",\"internal_name\":\"" + json_escape(h.internal_name) +
                        "\",\"display_name\":\"" + json_escape(h.display_name) + "\"";
                if (h.has_is_farm_animal) rows += std::string(",\"is_farm_animal\":") + (h.is_farm_animal ? "true" : "false");
                if (h.has_status_group_row) rows += ",\"status_group_row\":" + std::to_string(h.status_group_row);
                if (h.has_apply_type) rows += ",\"apply_type\":" + std::to_string(h.apply_type);
                if (h.has_use_global_timer) rows += std::string(",\"use_global_timer\":") + (h.use_global_timer ? "true" : "false");
                if (h.has_min_level) rows += ",\"min_level\":" + std::to_string(h.min_level);
                if (h.has_max_level) rows += ",\"max_level\":" + std::to_string(h.max_level);
                if (h.has_is_blocked) rows += std::string(",\"is_blocked\":") + (h.is_blocked ? "true" : "false");
                if (h.has_fixed_price) rows += std::string(",\"fixed_price\":") + (h.fixed_price ? "true" : "false");
                if (h.has_store_type) rows += ",\"store_type\":" + std::to_string(h.store_type);
                if (h.has_reduce_price_by_looted_dead_body)
                    rows += std::string(",\"reduce_price_by_looted_dead_body\":") + (h.reduce_price_by_looted_dead_body ? "true" : "false");
                if (h.has_reset_day) rows += ",\"reset_day\":" + std::to_string(h.reset_day);
                if (h.has_reset_hour) rows += ",\"reset_hour\":" + std::to_string(h.reset_hour);
                if (h.has_sellable_stock_count) rows += ",\"sellable_stock_count\":" + std::to_string(h.sellable_stock_count);
                if (h.has_buyable_stock_count) rows += ",\"buyable_stock_count\":" + std::to_string(h.buyable_stock_count);
                if (h.has_sell_percents) rows += ",\"sell_percents\":" + std::to_string(h.sell_percents);
                if (h.has_craft_tool_group_row) rows += ",\"craft_tool_group_row\":" + std::to_string(h.craft_tool_group_row);
                if (h.has_fail_item_row) rows += ",\"fail_item_row\":" + std::to_string(h.fail_item_row);
                if (h.has_craft_tool_row) rows += ",\"craft_tool_row\":" + std::to_string(h.craft_tool_row);
                if (h.has_required_knowledge_row) rows += ",\"required_knowledge_row\":" + std::to_string(h.required_knowledge_row);
                if (h.has_item_consume_type) rows += ",\"item_consume_type\":" + std::to_string(h.item_consume_type);
                if (h.has_apply_enchant_level)
                    rows += std::string(",\"apply_enchant_level\":") + (h.apply_enchant_level ? "true" : "false");
                if (h.has_fixed_material_count) rows += ",\"fixed_material_count\":" + std::to_string(h.fixed_material_count);
                if (h.has_category_row) rows += ",\"category_row\":" + std::to_string(h.category_row);
                if (h.has_item_type) rows += ",\"item_type\":" + std::to_string(h.item_type);
                if (h.has_max_stack) rows += ",\"max_stack\":" + std::to_string(h.max_stack);
                if (h.has_max_durability) rows += ",\"max_durability\":" + std::to_string(h.max_durability);
                if (h.has_dyeable) rows += std::string(",\"dyeable\":") + (h.dyeable ? "true" : "false");
                rows += '}';
            }
            rows += ']';
            return "{\"ok\":true,\"table\":\"" + json_escape(req.table) + "\",\"rows\":" + rows +
                   ",\"next_cursor\":" + (next_cursor > 0 ? std::to_string(next_cursor) : "null") + "}";
        }
        if (req.op == "tweaks_preview") {
            const std::string& payload = !req.tweaks_json.empty() ? req.tweaks_json : req.code;
            if (payload.empty()) return error_json("missing tweaks_json payload");
            std::size_t applied = 0;
            std::string err;
            if (!apply_tweaks_preview(rt, payload, applied, err)) {
                return error_json(err.empty() ? "failed applying preview tweaks" : err);
            }
            return "{\"ok\":true,\"applied\":" + std::to_string(applied) + "}";
        }
        if (req.op == "tweaks_revert") {
            revert_tweaks_preview(rt);
            return "{\"ok\":true,\"reverted\":true}";
        }
        if (req.op == "hooks_override") {
            std::string err;
            if (req.clear) {
                if (!clear_hook_overrides(rt, err)) return error_json(err);
            } else {
                if (req.channel.empty() || req.script_id.empty()) {
                    return error_json("hooks_override requires channel and script_id");
                }
                if (!set_hook_override_entry(rt, req.channel, req.script_id,
                                             req.has_priority, req.priority,
                                             req.has_muted, req.muted, err)) {
                    return error_json(err);
                }
            }
            recompute_game_hooks(rt);
            return "{\"ok\":true,\"conflicts\":" + conflicts_snapshot_json(rt) + "}";
        }
        if (req.op == "event_spy") {
            auto contains_ci = [](std::string_view hay, std::string_view needle) -> bool {
                if (needle.empty()) return true;
                if (hay.size() < needle.size()) return false;
                for (std::size_t idx = 0; idx + needle.size() <= hay.size(); ++idx) {
                    bool ok = true;
                    for (std::size_t k = 0; k < needle.size(); ++k) {
                        const char a = hay[idx + k], b = needle[k];
                        const char la = (a >= 'A' && a <= 'Z') ? char(a + 32) : a;
                        const char lb = (b >= 'A' && b <= 'Z') ? char(b + 32) : b;
                        if (la != lb) { ok = false; break; }
                    }
                    if (ok) return true;
                }
                return false;
            };
            std::vector<Runtime::EventSpyEntry> matched;
            uint64_t latest_seq = 0;
            {
                std::lock_guard<std::mutex> lock(rt.event_spy_mutex);
                latest_seq = rt.next_event_spy_seq > 0 ? rt.next_event_spy_seq - 1 : 0;
                for (const auto& ev : rt.event_spy_ring) {
                    if (ev.seq <= req.since_seq) continue;
                    if (!req.filter.empty() && !contains_ci(ev.name, req.filter) && !contains_ci(ev.summary, req.filter))
                        continue;
                    matched.push_back(ev);
                }
            }
            const std::size_t cap = req.limit < 1 ? 1u : (req.limit > 200 ? 200u : req.limit);
            const std::size_t start_idx = matched.size() > cap ? matched.size() - cap : 0;
            std::string arr = "[";
            for (std::size_t idx = start_idx; idx < matched.size(); ++idx) {
                const auto& ev = matched[idx];
                uint32_t subs = 0;
                for (const auto& sp : rt.scripts) {
                    if (!sp || sp->state != "on" || sp->paused.load(std::memory_order_relaxed)) continue;
                    for (const auto& cb : sp->callbacks) {
                        if (cb.active && cb.event == ev.event_type) ++subs;
                    }
                    if (ev.event_type == BSX_EVENT_KEY) {
                        for (const auto& hk : sp->hotkeys) {
                            if (hk.active) ++subs;
                        }
                    }
                }
                if (idx > start_idx) arr += ',';
                arr += "{\"seq\":" + std::to_string(ev.seq) +
                       ",\"ts_ms\":" + std::to_string(ev.ts_ms) +
                       ",\"name\":\"" + json_escape(ev.name) +
                       "\",\"summary\":\"" + json_escape(ev.summary) +
                       "\",\"subscribers\":" + std::to_string(subs) + "}";
            }
            arr += ']';
            return "{\"ok\":true,\"dev_mode\":" + std::string(rt.limits.dev_mode ? "true" : "false") +
                   ",\"latest_seq\":" + std::to_string(latest_seq) +
                   ",\"events\":" + arr + "}";
        }
        if (req.op == "approve_script") {
            if (req.folder.empty()) return error_json("approve_script requires folder");
            if (!rt.approval_v2_api.approve_and_enable_caps) {
                return error_json("approval service unavailable");
            }
            uint8_t restart = 0;
            char err_buf[256]{};
            const int32_t rc = rt.approval_v2_api.approve_and_enable_caps(
                rt.approval_v2_api.context, req.folder.c_str(), req.caps_mask,
                &restart, err_buf, sizeof err_buf);
            if (rc != BSX_OK) {
                return error_json(err_buf[0] ? std::string_view(err_buf) : std::string_view("approval failed"));
            }
            rt.publish_status();
            return "{\"ok\":true,\"folder\":\"" + json_escape(req.folder) +
                   "\",\"restart_required\":" + (restart ? "true" : "false") + "}";
        }
        // req.op == "eval"
        std::string source = req.code;
        if (!source.empty() && source[0] == '=') {
            source = "return " + source.substr(1);
        }
        std::vector<std::string> lines;
        struct CaptureGuard {
            Runtime& rt;
            explicit CaptureGuard(Runtime& r, std::vector<std::string>& out) : rt(r) {
                rt.dev_eval_capture = &out;
            }
            ~CaptureGuard() { rt.dev_eval_capture = nullptr; }
        } guard(rt, lines);

        std::string eval_err;
        const bool ok = rt.exec_console_source(std::move(source), &eval_err);
        std::string out_arr = "[";
        for (std::size_t idx = 0; idx < lines.size(); ++idx) {
            if (idx > 0) out_arr += ',';
            out_arr += '"' + json_escape(lines[idx]) + '"';
        }
        out_arr += ']';
        std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"output\":" + out_arr;
        if (!eval_err.empty()) resp += ",\"error\":\"" + json_escape(eval_err) + "\"";
        resp += '}';
        return resp;
    }

    void run() {
        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), sd_.sd, FALSE};
        bool first_instance = true;
        while (!stopping_.load(std::memory_order_acquire)) {
            const DWORD open_mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED |
                (first_instance ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0u);
            first_instance = false;
            const HANDLE pipe = ::CreateNamedPipeW(
                pipe_name(),
                open_mode,
                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                kMaxInstances,
                65536,
                65536,
                0,
                &sa);
            if (pipe == INVALID_HANDLE_VALUE) {
                if (::WaitForSingleObject(stop_event_, 200) == WAIT_OBJECT_0) break;
                continue;
            }
            struct PipeGuard {
                HANDLE h;
                ~PipeGuard() {
                    if (h != INVALID_HANDLE_VALUE) {
                        ::DisconnectNamedPipe(h);
                        ::CloseHandle(h);
                    }
                }
            } pg{pipe};

            ::ResetEvent(io_event_);
            OVERLAPPED ov{};
            ov.hEvent = io_event_;
            bool connected = ::ConnectNamedPipe(pipe, &ov) != FALSE;
            if (!connected) {
                const DWORD err = ::GetLastError();
                if (err == ERROR_PIPE_CONNECTED) {
                    connected = true;
                } else if (err == ERROR_IO_PENDING) {
                    DWORD dummy = 0;
                    connected = wait_overlapped(pipe, ov, dummy);
                }
            }
            if (!connected) continue;

            std::string rx;
            char buf[4096];
            while (!stopping_.load(std::memory_order_acquire)) {
                ::ResetEvent(io_event_);
                OVERLAPPED rov{};
                rov.hEvent = io_event_;
                DWORD got = 0;
                bool read_ok = ::ReadFile(pipe, buf, sizeof buf, &got, &rov) != FALSE;
                if (!read_ok) {
                    const DWORD err = ::GetLastError();
                    if (err == ERROR_IO_PENDING) {
                        read_ok = wait_overlapped(pipe, rov, got, 5000);
                    }
                }
                if (read_ok && got > 0) {
                    if (rx.size() + got > kMaxRequestBytes) {
                        write_all(pipe, error_json("request exceeds 64 KiB") + "\n");
                        break;
                    }
                    rx.append(buf, got);
                    std::size_t nl = std::string::npos;
                    bool write_ok = true;
                    while ((nl = rx.find('\n')) != std::string::npos) {
                        std::string line = rx.substr(0, nl);
                        rx.erase(0, nl + 1);
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        if (line.empty()) continue;
                        const std::string resp = handle_line(line) + "\n";
                        if (!write_all(pipe, resp)) {
                            write_ok = false;
                            break;
                        }
                    }
                    if (!write_ok) break;
                } else {
                    if (!rx.empty() && !stopping_.load(std::memory_order_acquire)) {
                        if (!rx.empty() && rx.back() == '\r') rx.pop_back();
                        if (!rx.empty()) write_all(pipe, handle_line(rx) + "\n");
                    }
                    break;
                }
            }
        }
    }

    Runtime& rt_;
    SecurityHolder sd_;
    HANDLE stop_event_ = nullptr;
    HANDLE io_event_ = nullptr;
    std::atomic<bool> stopping_{false};
    std::mutex jobs_mutex_;
    std::deque<std::shared_ptr<PendingJob>> jobs_;
    std::thread thread_;
};
}  // namespace

std::unique_ptr<DevBridge> start_dev_bridge(Runtime& rt) {
    auto bridge = std::make_unique<DevBridgeImpl>(rt);
    std::string err;
    if (!bridge->start(err)) {
        rt.log(BSX_LOG_WARN, "BSX Lua DevBridge disabled: " + err);
        return nullptr;
    }
    if (rt.limits.dev_bridge_pipe.empty()) {
        rt.log(BSX_LOG_INFO, "BSX Lua DevBridge listening on \\\\.\\pipe\\BSX.Lua.DevBridge.v1 (DevMode=1)");
    } else {
        rt.log(BSX_LOG_INFO, "BSX Lua DevBridge listening on custom pipe (DevMode=1)");
    }
    return bridge;
}
}  // namespace bsx::lua
