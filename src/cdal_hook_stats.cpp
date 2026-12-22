// Hook call counts and timing: the code CDAL puts in front of a detour while someone measures, and the
// bookkeeping that charges each moment to one hook. src/cdal_hooks.cpp decides when it is in a chain.
// Contracts: docs/agents/MAINTAINER_NOTES.md ("Hook timing").
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define CDAL_BUILDING_DLL
#include "hook_stats.hpp"
#include "runtime.hpp"

#include <safetyhook.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <cstddef>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <vector>

#ifdef _MSC_VER
#include <intrin.h>
#else
#include <x86intrin.h>
#endif
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace cdal::hookstats {

namespace {

// ---------------------------------------------------------------------------
// Who the time belongs to. Each thread keeps the timed calls it is inside. The time between two events
// goes to one hook, the "owner" of the innermost call: a detour owns its own time, and its original()
// gives the time back to whoever had it when the detour was called. So a hook is never charged for the
// game, nor for another mod further down the chain.
//
// Nothing here points into a stack, and nothing the game does depends on it: a detour left by an
// exception, longjmp or a fiber switch costs a few wrong numbers, never a wrong jump or write.
// ---------------------------------------------------------------------------
constexpr int kDepth = 32;  // timed calls inside each other; deeper ones are counted, not timed

struct Call {
    Probe* probe;
    std::uintptr_t frame;  // its stack frame: a call whose frame is below the current one has ended
    std::uint64_t self;
    int owner;  // index of the call that gets the time spent here, -1: nobody
    bool original;
};

struct Thread {
    std::uint64_t last;
    std::uintptr_t stack;  // which stack the calls are on: a fiber has its own
    int count;
    Call calls[kDepth];
};
constinit thread_local Thread t_calls{};

void finish(const Call& c) noexcept {
    if (c.original) return;
    c.probe->ticks.fetch_add(c.self, std::memory_order_relaxed);
    auto longest = c.probe->longest.load(std::memory_order_relaxed);
    while (c.self > longest && !c.probe->longest.compare_exchange_weak(longest, c.self, std::memory_order_relaxed)) {
    }
}

void charge(Thread& t, std::uint64_t at) noexcept {
    if (!t.count) return;
    const int owner = t.calls[t.count - 1].owner;
    if (owner >= 0 && at > t.last) t.calls[owner].self += at - t.last;
}

// The end of the stack this thread runs on. False when frame is on no stack Windows knows of (a
// coroutine library's own): nothing is timed there, because its end is unknown.
bool stack_end(std::uintptr_t frame, std::uintptr_t& end) noexcept {
#ifdef _WIN32
    const auto* tib = reinterpret_cast<const NT_TIB*>(::NtCurrentTeb());
    end = reinterpret_cast<std::uintptr_t>(tib->StackBase);
    return frame < end && frame >= reinterpret_cast<std::uintptr_t>(tib->StackLimit);
#else
    (void)frame;
    end = UINTPTR_MAX;
    return true;
#endif
}

bool begin(Probe* p, bool original, std::uintptr_t frame, std::uintptr_t stack) noexcept {
    Thread& t = t_calls;
    if (t.stack != stack) {
        t.stack = stack;
        t.count = 0;
    }
    const std::uint64_t at = now();
    charge(t, at);
    while (t.count && t.calls[t.count - 1].frame <= frame) finish(t.calls[--t.count]);  // left by an exception
    int owner = t.count;
    if (original) {
        int d = t.count - 1;
        while (d >= 0 && (t.calls[d].original || t.calls[d].probe != p)) --d;
        owner = d > 0 ? t.calls[d - 1].owner : -1;
        if (d < 0) owner = -2;  // original() outside its detour: whoever calls it pays
    }
    const bool room = t.count < kDepth && owner != -2;
    if (room) t.calls[t.count++] = {p, frame, 0, owner, original};
    t.last = now();  // what this function took is nobody's
    return room;
}

void end(std::uintptr_t frame, std::uintptr_t stack) noexcept {
    Thread& t = t_calls;
    if (t.stack != stack) return;
    charge(t, now());
    while (t.count && t.calls[t.count - 1].frame <= frame) finish(t.calls[--t.count]);
    t.last = now();
}

// ---------------------------------------------------------------------------
// The timed way into a detour. Knowing when a detour returns means being its caller, so this code calls
// it with a copy of the arguments. A detour that looks at its return address therefore sees CDAL's code.
//
// All entries share one body, with unwind data, so Windows can walk and unwind through a timed detour:
//   entry: push rax; mov rax, <leg>; jmp body
//   body:  save the argument registers; enter(leg, rbp, copy of the stack arguments)
//          timed:     call the target; leave(rbp); return its result
//          not timed: jump to the target as if this code had never been here
// ---------------------------------------------------------------------------
constexpr int kStackArgs = 32;  // 8-byte places copied: on Windows 4 are the callee's own, so 32 arguments
constexpr int kFrame = 480;
constexpr int kTimed = -8, kTarget = -16, kRegs = -64, kXmm = -208;  // from rbp

// Copies plain stack memory it knows nothing about, which the address checker would report.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((no_sanitize("address", "thread")))
#endif
void copy_stack(std::uint64_t* to, const std::uint64_t* from, std::uintptr_t end) noexcept {
    for (int i = 0; i < kStackArgs && reinterpret_cast<std::uintptr_t>(from + i + 1) <= end; ++i)
        static_cast<volatile std::uint64_t*>(to)[i] = static_cast<const volatile std::uint64_t*>(from)[i];
}

void enter(Leg* leg, std::uint8_t* rbp, std::uint64_t* args) noexcept {
    const auto frame = reinterpret_cast<std::uintptr_t>(rbp);
    if (!leg->original) leg->probe->calls.fetch_add(1, std::memory_order_relaxed);
    std::uintptr_t stack = 0;
    const std::uint64_t timed = stack_end(frame, stack) && begin(leg->probe, leg->original, frame, stack);
    if (timed) copy_stack(args, reinterpret_cast<const std::uint64_t*>(rbp + 24), stack);
    const std::uint64_t target = leg->target.load(std::memory_order_acquire);
    std::memcpy(rbp + kTimed, &timed, 8);
    std::memcpy(rbp + kTarget, &target, 8);
}

void leave(std::uint8_t* rbp) noexcept {
    std::uintptr_t stack = 0;
    if (stack_end(reinterpret_cast<std::uintptr_t>(rbp), stack)) end(reinterpret_cast<std::uintptr_t>(rbp), stack);
}

struct Code {
    std::vector<std::uint8_t> bytes;
    void op(std::initializer_list<int> xs) {
        for (int x : xs) bytes.push_back(static_cast<std::uint8_t>(x));
    }
    void i32(std::int32_t v) { raw(&v, 4); }
    void ptr(const void* p) { raw(&p, 8); }
    void raw(const void* p, std::size_t n) {
        const auto* b = static_cast<const std::uint8_t*>(p);
        bytes.insert(bytes.end(), b, b + n);
    }
    void xmm(int opcode, int i) {  // movdqu between xmm<i> and its place
        op({0xF3, 0x0F, opcode, 0x85 | i << 3});
        i32(kXmm + i * 16);
    }
    void gpr(int opcode, int rex, int reg, int disp) {  // mov between a register and [rbp+disp]
        op({rex, opcode, 0x85 | reg << 3});
        i32(disp);
    }
    void call(const void* fn) {  // with room for the callee's four places on Windows
        op({0x48, 0x83, 0xEC, 0x20, 0x48, 0xB8});  // sub rsp, 32; mov rax, fn
        ptr(fn);
        op({0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x20});  // call rax; add rsp, 32
    }
};

constexpr int kStore = 0x89, kLoad = 0x8B, kStoreXmm = 0x7F, kLoadXmm = 0x6F;

void arguments(Code& c, int mov, int movdqu) {  // the registers either calling convention passes arguments in
    static constexpr struct { int rex, reg; } regs[] = {{0x48, 1}, {0x48, 2}, {0x4C, 0}, {0x4C, 1}, {0x48, 6}, {0x48, 7}};
    int at = kRegs;  // rcx, rdx, r8, r9, rsi, rdi
    for (const auto& r : regs) {
        c.gpr(mov, r.rex, r.reg, at);
        at += 8;
    }
    for (int i = 0; i < 8; ++i) c.xmm(movdqu, i);
}

std::vector<std::uint8_t> body_code() {
    Code c;
    c.op({0x55, 0x48, 0x89, 0xE5});  // push rbp; mov rbp, rsp (the prologue the unwind data describes)
    c.op({0x48, 0x81, 0xEC});        // sub rsp, kFrame
    c.i32(kFrame);
    c.op({0x48, 0x83, 0xE4, 0xF0});  // and rsp, -16
    arguments(c, kStore, kStoreXmm);
#ifdef _WIN32
    c.op({0x48, 0x89, 0xC1, 0x48, 0x89, 0xEA, 0x49, 0x89, 0xE0});  // enter(rcx = rax, rdx = rbp, r8 = rsp)
#else
    c.op({0x48, 0x89, 0xC7, 0x48, 0x89, 0xEE, 0x48, 0x89, 0xE2});  // enter(rdi = rax, rsi = rbp, rdx = rsp)
#endif
    c.call(reinterpret_cast<const void*>(&enter));
    arguments(c, kLoad, kLoadXmm);
    c.gpr(kLoad, 0x48, 0, 8);             // mov rax, [rbp+8]: as the entry pushed it
    c.op({0x80, 0x7D, kTimed & 0xFF, 0});  // cmp byte [rbp+kTimed], 0
    c.op({0x0F, 0x84, 0, 0, 0, 0});       // je not_timed
    const std::size_t jump = c.bytes.size();
    c.op({0xFF, 0x55, kTarget & 0xFF});  // call [rbp+kTarget]
    c.gpr(kStore, 0x48, 0, kRegs);       // the result: rax, rdx and xmm0 to xmm3 cover every convention
    c.gpr(kStore, 0x48, 2, kRegs + 8);
    for (int i = 0; i < 4; ++i) c.xmm(kStoreXmm, i);
#ifdef _WIN32
    c.op({0x48, 0x89, 0xE9});  // mov rcx, rbp
#else
    c.op({0x48, 0x89, 0xEF});  // mov rdi, rbp
#endif
    c.call(reinterpret_cast<const void*>(&leave));
    for (int i = 0; i < 4; ++i) c.xmm(kLoadXmm, i);
    c.gpr(kLoad, 0x48, 0, kRegs);
    c.gpr(kLoad, 0x48, 2, kRegs + 8);
    c.op({0x48, 0x89, 0xEC, 0x5D, 0x48, 0x8D, 0x64, 0x24, 0x08, 0xC3});  // mov rsp, rbp; pop rbp; lea rsp, [rsp+8]; ret
    const auto over = static_cast<std::int32_t>(c.bytes.size() - jump);
    std::memcpy(c.bytes.data() + jump - 4, &over, 4);
    c.op({0x4C, 0x8B, 0x5D, kTarget & 0xFF});                                  // not_timed: mov r11, [rbp+kTarget]
    c.op({0x48, 0x89, 0xEC, 0x5D, 0x48, 0x8D, 0x64, 0x24, 0x08, 0x41, 0xFF, 0xE3});  // the same, then jmp r11
    return c.bytes;
}

std::atomic<std::uintptr_t> g_body{0};
std::size_t g_body_size = 0;

// The shared body, made on first use. Under the hook mutex, like make_probe.
std::uintptr_t body(std::string& err) {
    if (const auto b = g_body.load(std::memory_order_relaxed)) return b;
    std::vector<std::uint8_t> code = body_code();
    g_body_size = code.size();
#ifdef _WIN32
    while (code.size() % 4) code.push_back(0xCC);
    const auto unwind_at = static_cast<DWORD>(code.size());
    // The entry's push rax (8 bytes, done before the body starts), push rbp, mov rbp, rsp; no handler.
    static constexpr std::uint8_t unwind[] = {0x01, 0x04, 0x03, 0x05, 0x04, 0x03, 0x01, 0x50, 0x00, 0x02, 0x00, 0x00};
    code.insert(code.end(), std::begin(unwind), std::end(unwind));
    const RUNTIME_FUNCTION row{0, static_cast<DWORD>(g_body_size), {unwind_at}};
    const std::size_t row_at = code.size();
    code.resize(row_at + sizeof row);
    std::memcpy(code.data() + row_at, &row, sizeof row);
#endif
    static auto* keep = new std::deque<safetyhook::Allocation>;  // never freed, like the probes
    auto memory = safetyhook::Allocator::global()->allocate(code.size() + 15);
    if (!memory) {
        err = "cannot allocate executable memory for hook timing";
        return 0;
    }
    const std::uintptr_t at = (memory->address() + 15) & ~std::uintptr_t{15};
    std::memcpy(reinterpret_cast<void*>(at), code.data(), code.size());
    keep->push_back(std::move(*memory));
#ifdef _WIN32
    if (!::RtlAddFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(at + row_at), 1, at)) {
        err = "Windows refused the unwind data for hook timing";
        return 0;
    }
#endif
    g_body.store(at, std::memory_order_release);
    return at;
}

}  // namespace

std::uint64_t now() noexcept { return __rdtsc(); }

double ticks_per_ns() noexcept {
    using Clock = std::chrono::steady_clock;
    struct Point {
        std::uint64_t ticks = 0;
        Clock::time_point time;
    };
    // Both clocks at one moment: of a few tries, the one where the thread was held up least between the reads.
    const auto read = [] {
        Point best;
        std::uint64_t least = ~std::uint64_t{0};
        for (int i = 0; i < 8; ++i) {
            const std::uint64_t before = now();
            const auto time = Clock::now();
            const std::uint64_t took = now() - before;
            if (took < least) least = took, best = {before + took / 2, time};
        }
        return best;
    };
    static const Point start = read();
    static std::atomic<double> settled{0};
    if (const double rate = settled.load(std::memory_order_relaxed)) return rate;
    // Long enough for the clock's own steps not to matter. Only the first reader can be this early.
    Point end;
    double ns = 0;
    while (ns < 2e6) {
        end = read();
        ns = std::chrono::duration<double, std::nano>(end.time - start.time).count();
    }
    const double rate = static_cast<double>(end.ticks - start.ticks) / ns;
    // Good to a millionth, and the same for every reader from here on, also after the PC slept.
    if (ns > 1e9) settled.store(rate, std::memory_order_relaxed);
    return rate;
}

Probe* make_probe() { return new Probe; }

Probe* make_probe(void* detour, std::string& err) {
    const std::uintptr_t shared = body(err);
    if (!shared) return nullptr;
    static auto* keep = new std::deque<safetyhook::Allocation>;
    constexpr std::size_t kSize = 48;
    auto memory = safetyhook::Allocator::global()->allocate(3 * kSize + 15);
    if (!memory) {
        err = "cannot allocate executable memory for hook timing";
        return nullptr;
    }
    auto* p = new Probe;
    p->detour.probe = p->original.probe = p;
    p->original.original = true;
    p->detour.target.store(reinterpret_cast<std::uintptr_t>(detour), std::memory_order_relaxed);
    auto* at = reinterpret_cast<std::uint8_t*>((memory->address() + 15) & ~std::uintptr_t{15});
    keep->push_back(std::move(*memory));
    const auto place = [&at](const Code& c) {
        std::memset(at, 0xCC, kSize);
        std::memcpy(at, c.bytes.data(), c.bytes.size());
        void* entry = at;
        at += kSize;
        return entry;
    };
    const auto entry = [&](const Leg* leg) {
        Code c;
        c.op({0x50, 0x48, 0xB8});  // push rax; mov rax, leg
        c.ptr(leg);
        c.op({0xFF, 0x25, 0, 0, 0, 0});  // jmp body
        c.ptr(reinterpret_cast<const void*>(shared));
        return place(c);
    };
    Code count;
    count.op({0x50, 0x48, 0xB8});  // push rax; mov rax, &calls
    count.ptr(&p->calls);
    count.op({0xF0, 0x48, 0xFF, 0x00, 0x58, 0xFF, 0x25, 0, 0, 0, 0});  // lock inc qword [rax]; pop rax; jmp detour
    count.ptr(detour);
    p->count_entry = place(count);
    p->detour_entry = entry(&p->detour);
    p->original_entry = entry(&p->original);
    return p;
}

void begin_callback(Probe* p, const void* frame) noexcept {
    p->calls.fetch_add(1, std::memory_order_relaxed);
    std::uintptr_t stack = 0;
    const auto f = reinterpret_cast<std::uintptr_t>(frame);
    if (stack_end(f, stack)) begin(p, false, f, stack);
}

void end_callback(const void* frame) noexcept {
    std::uintptr_t stack = 0;
    const auto f = reinterpret_cast<std::uintptr_t>(frame);
    if (stack_end(f, stack)) end(f, stack);
}

bool owns(std::uintptr_t code) noexcept {
    const auto b = g_body.load(std::memory_order_acquire);
    return b && code >= b && code < b + g_body_size;
}

}  // namespace cdal::hookstats

// ---------------------------------------------------------------------------
// CDAL/hook-times.txt, for players and authors looking for a slow mod. The file CDAL/hook-timing.on
// switches it on at the game's start; "all" in it also times function hooks.
// ---------------------------------------------------------------------------
#ifdef _WIN32
namespace {

struct Cost {
    std::uint64_t calls = 0, ns = 0, longest = 0;
    bool untimed = false;  // some of it was only counted
    void add(const Cost& o) {
        calls += o.calls;
        ns += o.ns;
        longest = (std::max)(longest, o.longest);
        untimed |= o.untimed;
    }
};

struct Row {
    std::string name;
    Cost cost;
};

void write_table(std::string& out, std::vector<Row> rows, double seconds, std::uint64_t frames) {
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        return a.cost.ns != b.cost.ns ? a.cost.ns > b.cost.ns : a.cost.calls > b.cost.calls;
    });
    char line[160];
    out += "  ms per frame   ms per second   calls per second   longest ms\n";
    for (const auto& r : rows) {
        char frame[24] = "-", second[24] = "-", longest[24] = "-";
        const double ms = static_cast<double>(r.cost.ns) / 1e6;
        if (!r.cost.untimed || r.cost.ns) {
            if (frames) std::snprintf(frame, sizeof frame, "%.3f", ms / static_cast<double>(frames));
            std::snprintf(second, sizeof second, "%.2f", ms / seconds);
            std::snprintf(longest, sizeof longest, "%.3f", static_cast<double>(r.cost.longest) / 1e6);
        }
        std::snprintf(line, sizeof line, "  %12s   %13s   %16.0f   %10s   ", frame, second,
                      static_cast<double>(r.cost.calls) / seconds, longest);
        out += line + r.name + (r.cost.untimed && r.cost.ns ? "  (its function hooks not timed)" : "") + "\n";
    }
}

std::string timestamp() {
    SYSTEMTIME t;
    ::GetLocalTime(&t);
    char text[32];
    std::snprintf(text, sizeof text, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                  t.wSecond);
    return text;
}

struct Reporter {
    std::filesystem::path dir;
    DWORD period = 10000;
    std::string since = timestamp();
    std::map<cdal_hook_handle, cdal_hook_stats> before;
    std::uint64_t frames_before = 0, at_before = 0;

    // What happened since the last call, as text. "longest" is over the whole session: a rare slow call
    // is what a player feels, and it would be gone from the file 10 seconds later.
    std::string report() {
        const std::uint32_t mode = cdal_hook_stats_mode();
        const std::uint64_t frames_now = cdal_watchdog_frames(), at = cdal::hookstats::now();
        const double seconds = static_cast<double>(at - at_before) / cdal::hookstats::ticks_per_ns() / 1e9;
        const std::uint64_t frames = frames_now - frames_before;
        std::map<cdal_hook_handle, cdal_hook_stats> seen;
        std::map<std::string, Cost> mods;
        std::vector<Row> hooks;
        for (const auto& h : cdal_runtime_hook_times()) {
            seen[h.handle] = h.stats;
            const auto old = before.find(h.handle);
            Cost c{h.stats.calls, h.stats.total_ns, h.stats.longest_ns, h.stats.timed == 0};
            if (old != before.end() && old->second.calls <= c.calls && old->second.total_ns <= c.ns) {
                c.calls -= old->second.calls;
                c.ns -= old->second.total_ns;
            }
            mods[h.owner].add(c);
            hooks.push_back({std::string(h.owner) + ": " + h.place + " (" + h.kind + ")", c});
        }
        before = std::move(seen);
        frames_before = frames_now;
        at_before = at;

        char head[320];
        std::snprintf(head, sizeof head, "CDAL hook times, written %s. Measuring since %s.\nThe last %.0f seconds",
                      timestamp().c_str(), since.c_str(), seconds);
        std::string out = head;
        out += frames ? ", " + std::to_string(frames) + " frames.\n" : ".\n";
        if (mode == CDAL_HOOK_STATS_OFF) out += "A mod switched the measuring off.\n";
        if (mode == CDAL_HOOK_STATS_COUNT)
            out += "Function hooks are only counted (-). To time them too, write the word all in CDAL\\hook-timing.on and "
                   "restart the game.\n";
        out += "The time is what each mod's own code took inside its hooks, on all threads together. It leaves out the\n"
               "game's own work, and work a mod does outside its hooks. \"longest\" is over the whole session.\n\nMods\n";
        std::vector<Row> rows;
        for (const auto& [owner, c] : mods) rows.push_back({owner, c});
        write_table(out, std::move(rows), seconds, frames);
        out += "\nHooks\n";
        write_table(out, std::move(hooks), seconds, frames);
        return out;
    }

    void run() {
        const HANDLE tick = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set; Sleep() may be hooked
        if (!tick) return;
        at_before = cdal::hookstats::now();
        for (;;) {
            ::WaitForSingleObject(tick, period);
            const std::string text = report();
            std::ofstream(dir / L"hook-times.txt", std::ios::binary | std::ios::trunc) << text;
        }
    }
};

DWORD WINAPI reporter_thread(void* arg) {
    try {
        static_cast<Reporter*>(arg)->run();
    } catch (...) {  // out of memory: no more reports
    }
    return 0;
}

}  // namespace

void cdal_hook_times_start(const std::filesystem::path& dir) {
    std::ifstream file(dir / L"hook-timing.on");
    if (!file) return;
    std::string word;
    file >> word;
    if (word.rfind("\xEF\xBB\xBF", 0) == 0) word.erase(0, 3);  // Notepad's mark for UTF-8
    std::transform(word.begin(), word.end(), word.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (cdal_hook_stats_set(word == "all" ? CDAL_HOOK_STATS_ALL : CDAL_HOOK_STATS_COUNT) != CDAL_OK) return;
    auto* r = new Reporter;  // for the life of the process
    r->dir = dir;
    wchar_t buf[32];
    if (::GetEnvironmentVariableW(L"CDAL_SESSION_ANY_PROCESS", buf, 32) && buf[0] == L'1' &&
        ::GetEnvironmentVariableW(L"CDAL_HOOK_TIMES_MS", buf, 32))
        r->period = static_cast<DWORD>(::wcstoul(buf, nullptr, 10));  // tests only
    if (HANDLE t = ::CreateThread(nullptr, 0, &reporter_thread, r, 0, nullptr)) ::CloseHandle(t);
    cdal_session_log(dir, "hook times: written to CDAL\\hook-times.txt every " + std::to_string(r->period / 1000) +
                              " s (delete hook-timing.on here to switch off)");
}
#else
void cdal_hook_times_start(const std::filesystem::path&) {}
#endif
