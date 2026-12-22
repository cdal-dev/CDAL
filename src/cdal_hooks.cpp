// Shared hook manager: implements hooks.h on top of SafetyHook.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define CDAL_BUILDING_DLL
#include "cdal/hooks.h"

#include "adapters.hpp"
#include "hook_stats.hpp"
#include "runtime.hpp"

#include <safetyhook.hpp>
#include <Zydis/Zydis.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <cwchar>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#include <intrin.h>  // _ReturnAddress
#endif
#ifdef _WIN32
#include <psapi.h>
#else
#include <dlfcn.h>
#endif

static_assert(sizeof(cdal_context) == sizeof(safetyhook::Context), "cdal_context must mirror SafetyHook's context");
static_assert(offsetof(cdal_context, rflags) == offsetof(safetyhook::Context, rflags), "cdal_context layout");
static_assert(offsetof(cdal_context, rax) == offsetof(safetyhook::Context, rax), "cdal_context layout");
static_assert(offsetof(cdal_context, rip) == offsetof(safetyhook::Context, rip), "cdal_context layout");

namespace {

// ---------------------------------------------------------------------------
// Jump stubs: "jmp [rip+disp]" through an 8-byte slot. Plugins hold stub
// addresses as their *original; relinking a chain only rewrites slots, so those
// pointers never change. Stubs live forever. A gate stub starts with NOPs, which
// SafetyHook can always move, so a mid hook can sit on it.
// ---------------------------------------------------------------------------
void store_slot(std::uintptr_t* slot, std::uintptr_t target) {
#ifdef _MSC_VER
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(slot), static_cast<LONG64>(target));
#else
    __atomic_store_n(slot, target, __ATOMIC_SEQ_CST);
#endif
}

class Stub {
public:
    static Stub make(std::string* err, std::size_t nops = 0) {
        // Never freed, not even by static destruction: code may still be running through a stub.
        static auto* keep = new std::deque<safetyhook::Allocation>;
        auto alloc = safetyhook::Allocator::global()->allocate(32);
        if (!alloc) {
            *err = "cannot allocate executable memory for a jump stub";
            return {};
        }
        Stub s;
        s.code_ = alloc->data();
        std::memset(s.code_, 0x90, nops);
        auto* jmp = s.code_ + nops;
        auto* slot = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(jmp) + 6 + 7) & ~std::uintptr_t{7});
        const auto disp = static_cast<std::int32_t>(slot - (jmp + 6));
        jmp[0] = 0xFF;
        jmp[1] = 0x25;
        std::memcpy(jmp + 2, &disp, 4);
        s.slot_ = reinterpret_cast<std::uintptr_t*>(slot);
        keep->push_back(std::move(*alloc));
        return s;
    }

    explicit operator bool() const { return code_ != nullptr; }
    void* entry() const { return code_; }

    void set(std::uintptr_t target) const { store_slot(slot_, target); }

private:
    std::uint8_t* code_ = nullptr;
    std::uintptr_t* slot_ = nullptr;
};

// ---------------------------------------------------------------------------
// Bookkeeping
// ---------------------------------------------------------------------------
struct Group;

struct Entry {
    cdal_hook_handle handle = 0;
    cdal_hook_kind kind = CDAL_HOOK_FUNCTION;
    std::uintptr_t target = 0;
    const char* owner = "";
    std::int32_t priority = 0;
    std::uint64_t seq = 0;
    std::uint32_t id = 0;
    const char* name = "";
    const char* foreign = "";
    bool adapted = false;
    cdal::AdapterKind adapter_kind = cdal::AdapterKind::None;
    cdal::AdapterRecord adapter{};
    const char* target_name = "";
    Group* group = nullptr;  // cdal_hook_group_install placed it: it goes on, off and away with its group
    bool linked = false;     // in its site's chain
    cdal::hookstats::Probe* probe = nullptr;  // its counts and times, made the first time someone measures
    bool measured = false;                    // probe's numbers are this hook's, not those of one it replaced
    bool internal = false;                    // cdal.dll's own function hook: never measured
    // function hooks
    void* detour = nullptr;      // the mod's detour, or its adapter wrapper
    void* gated = nullptr;       // group hooks: what the chain calls, the group's switch in front of detour
    void* mod_detour = nullptr;  // the mod's own
    void* exposed = nullptr;     // *original as handed out
    Stub next;
    // mid hooks
    cdal_mid_fn fn = nullptr;
    void* user = nullptr;
    std::atomic<bool>* live = nullptr;  // cleared by unhook; never freed (old call lists still point at it)
    std::atomic<bool>* lost = nullptr;  // adapted: a change with no place on this build was logged; never freed
    cdal::adapters::RegProjection mid_proj{};
    std::uintptr_t caller = 0;  // code that asked for the hook: names a mod whose detour is outside any module
    // patches
    std::vector<std::uint8_t> original;
    std::vector<std::uint8_t> bytes;
    bool applied = false;  // bytes are in the game now; false while the patch's group is switched off
};

// ---------------------------------------------------------------------------
// Hook groups. All hooks of a group read one flag, so they start and stop together. A function hook
// is reached through a switch: "cmp byte [on], 0; je off; jmp detour; off: jmp next". Flags are the
// only register state it changes, and no calling convention passes anything in them. The flag and
// the switches share one block, which keeps the flag in reach of a 32-bit displacement. Once a
// switch was in a chain the block is never freed, like a Stub.
// ---------------------------------------------------------------------------
class SwitchBlock {
public:
    static constexpr std::size_t kHeader = 16, kSwitch = 48, kDetourSlot = 32;

    static std::unique_ptr<SwitchBlock> make(std::size_t switches, std::string* err) {
        auto alloc = safetyhook::Allocator::global()->allocate(kHeader + 15 + switches * kSwitch);
        if (!alloc) {
            *err = "cannot allocate executable memory for the group's switch";
            return nullptr;
        }
        auto b = std::unique_ptr<SwitchBlock>(new SwitchBlock);
        b->memory_ = std::move(*alloc);
        b->base_ = reinterpret_cast<std::uint8_t*>((b->memory_.address() + 15) & ~std::uintptr_t{15});
        b->on_ = new (b->base_) std::atomic<bool>(false);
        return b;
    }

    std::atomic<bool>* on() const { return on_; }

    // The i-th switch, to detour while the group is on and to next (a Stub's entry) while it is off.
    void* write(std::size_t i, void* detour, void* next) const {
        auto* at = base_ + kHeader + i * kSwitch;
        auto put32 = [&](std::size_t where, const std::uint8_t* to, std::size_t end) {
            const auto d = static_cast<std::int32_t>(to - (at + end));
            std::memcpy(at + where, &d, 4);
        };
        std::memset(at, 0xCC, kSwitch);
        const std::uint8_t cmp[] = {0x80, 0x3D, 0, 0, 0, 0, 0x00, 0x74, 0x06, 0xFF, 0x25, 0, 0, 0, 0, 0xFF, 0x25};
        std::memcpy(at, cmp, sizeof cmp);
        put32(2, base_, 7);
        put32(11, at + kDetourSlot, 15);
        put32(17, at + 40, 21);
        std::memcpy(at + kDetourSlot, &detour, 8);
        std::memcpy(at + 40, &next, 8);
        return at;
    }

    // Where a switch that write() returned leads while the group is on.
    static void set_detour(void* gate, void* detour) {
        store_slot(reinterpret_cast<std::uintptr_t*>(static_cast<std::uint8_t*>(gate) + kDetourSlot),
                   reinterpret_cast<std::uintptr_t>(detour));
    }

private:
    SwitchBlock() = default;
    static_assert(sizeof(std::atomic<bool>) == 1 && std::atomic<bool>::is_always_lock_free);
    safetyhook::Allocation memory_;
    std::uint8_t* base_ = nullptr;
    std::atomic<bool>* on_ = nullptr;
};

struct Group {
    cdal_hook_group handle = 0;
    const char* owner = "";
    const char* name = "";
    SwitchBlock* block = nullptr;
    std::vector<Entry*> entries;  // in the order the mod listed them
    unsigned switches = 0;        // times it was switched on or off, to keep hooks.log short
    bool on() const { return block->on()->load(std::memory_order_acquire); }
};

bool runs_before(const Entry* a, const Entry* b) {
    return a->priority != b->priority ? a->priority > b->priority : a->seq < b->seq;
}

struct MidCall {
    cdal_mid_fn fn;
    void* user;
    const std::atomic<bool>* live;  // false once unhooked (or its group is off): a list a thread holds skips it
    std::atomic<bool>* lost;        // adapted hooks: set once the lost change below was logged
    const char* owner;              // interned, for "thread T is inside <owner>'s callback" in hang notes
    std::uintptr_t site;
    cdal::adapters::RegProjection proj;
    cdal::hookstats::Probe* probe;  // null while nobody measures

    bool operator==(const MidCall& o) const = default;
};

// An adapted callback changed a register that means something else on this build. Said once per hook:
// the callback may run thousands of times a frame. Heap-free, on the game's thread.
void note_lost_change(const MidCall& c) {
    if (!c.lost || c.lost->exchange(true, std::memory_order_acq_rel)) return;
#ifdef _WIN32
    const DWORD saved = ::GetLastError();
#endif
    char line[240];
    std::snprintf(line, sizeof line,
                  "warning: %s's mid hook at 0x%llX changed a register that holds something else on this game build; "
                  "that change is not applied (contract adapter)",
                  c.owner, static_cast<unsigned long long>(c.site));
    cdal_session_log_heap_free(line);
#ifdef _WIN32
    ::SetLastError(saved);
#endif
}

// Which thread is inside which mid hook callback right now, for hang notes: a few stores around each
// call, in a fixed table indexed by thread id (linear-probed with CAS on tid, seqlock for fields). Never locked.
struct InCallback {
    std::atomic<std::uint64_t> seq{0};
    std::atomic<unsigned long> tid{0};
    std::atomic<const char*> owner{nullptr};
    std::atomic<std::uintptr_t> site{0};
};
constexpr std::size_t kCallbackSlots = 256;
InCallback g_in_callback[kCallbackSlots];

unsigned long this_thread_id() {
#ifdef _WIN32
    return ::GetCurrentThreadId();
#else
    return 0;
#endif
}

// A function hook that was removed. Its stub (its original()) stays in the chain's links, so a
// thread still inside its detour continues to the next hook that is still placed, never into one
// removed after it. When the same mod hooks the same place with the same detour again (a menu
// toggle), it gets this link's stub back, so toggling needs no new memory and no longer chain.
struct RetiredLink {
    std::int32_t priority = 0;
    std::uint64_t seq = 0;
    Stub next;
    const char* owner = "";
    std::uint32_t id = 0;
    bool adapted = false;
    cdal::AdapterRecord adapter{};
    void* mod_detour = nullptr;
    void* detour = nullptr;
    void* exposed = nullptr;
    cdal::hookstats::Probe* probe = nullptr;
};

// The live flag of a removed mid hook, for the same reason.
struct RetiredMid {
    cdal_mid_fn fn = nullptr;
    void* user = nullptr;
    const char* owner = "";
    std::uint32_t id = 0;
    cdal::adapters::RegProjection proj{};
    std::atomic<bool>* live = nullptr;
    std::atomic<bool>* lost = nullptr;
    cdal::hookstats::Probe* probe = nullptr;
};

// One site per hooked address. kind is what CDAL placed in the game's code there. A function
// site can also carry mid hooks at the same address: they run on a gate stub between the game's
// jump and the function chain, so they see the registers as the game called the function.
struct Site {
    cdal_hook_kind kind = CDAL_HOOK_FUNCTION;
    std::uintptr_t target = 0;
    std::size_t length = 0;  // bytes displaced at target
    std::size_t mid_slot = SIZE_MAX;
    const char* foreign = "";
    std::vector<Entry*> chain;
    std::vector<RetiredLink> retired;  // removed function hooks, in no order
    std::vector<RetiredMid> retired_mids;
    // The displaced bytes as CDAL left them. Different bytes later mean something outside CDAL wrote there.
    std::vector<std::uint8_t> installed;
    // CDAL's mid hook is still in place below a hook from outside CDAL, and CDAL's function hook sits on
    // top of both (function_over_foreign). The mid hooks then run after the function hooks. Holds the
    // game's own bytes for the whole range.
    std::vector<std::uint8_t> under_foreign;
    // function
    safetyhook::InlineHook inline_hook;
    Stub head;
    std::uintptr_t trampoline = 0;
    Stub gate;  // function sites with mid hooks
    // mid (at the game's code, or on the gate)
    safetyhook::MidHook mid_hook;
    // Mid hooks lifted off the game's code when a function hook joined. Never freed: a callback that
    // was running then still returns through their stub and trampoline.
    std::deque<safetyhook::MidHook> retired_mid_hooks;
    std::atomic<const std::vector<MidCall>*> calls{nullptr};
    std::deque<std::vector<MidCall>> call_lists;  // retired lists stay alive for threads still reading them
};

struct State {
    std::mutex mutex;
    std::map<std::uintptr_t, Site*> sites;  // owned forever
    std::map<cdal_hook_handle, std::unique_ptr<Entry>> entries;
    std::map<cdal_hook_group, std::unique_ptr<Group>> groups;
    std::set<std::string> strings;
    std::deque<std::atomic<bool>> live_flags;  // of mid hooks, never freed
    cdal_hook_handle next_handle = 1;
    cdal_hook_group next_group = 1;
    std::uint64_t next_seq = 1;
    std::uint32_t stats_mode = CDAL_HOOK_STATS_OFF;
};

State& state() {
    static State* s = new State;  // never destroyed: hooks outlive static destruction
    return *s;
}

// True while the process is exiting. By then Windows has ended every other thread
// (one may have died holding the lock) and game code no longer runs, so plugins'
// destructors calling cdal_unhook must not wait for or undo anything.
bool process_exiting() {
#ifdef _WIN32
    using Fn = BOOLEAN(NTAPI*)();
    static const auto fn = reinterpret_cast<Fn>(reinterpret_cast<void (*)()>(
        ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "RtlDllShutdownInProgress")));
    return fn && fn();
#else
    return false;
#endif
}

cdal_result fail(cdal_result code, std::string msg) {
    cdal_runtime_set_error(std::move(msg));
    return code;
}

const char* intern(const std::string& s) { return state().strings.insert(s).first->c_str(); }

// ---------------------------------------------------------------------------
// Mid hook dispatch. SafetyHook's callback gets no user pointer, so each site
// takes one of a fixed pool of dispatcher functions.
// ---------------------------------------------------------------------------
constexpr std::size_t kMidSlots = 1024;
std::array<std::atomic<Site*>, kMidSlots> g_mid_sites{};

InCallback* acquire_callback_slot(unsigned long tid, unsigned long& prev_tid, const char*& prev_owner,
                                  std::uintptr_t& prev_site) {
    prev_tid = 0;
    prev_owner = nullptr;
    prev_site = 0;
    if (!tid) return nullptr;
    const std::size_t start = (tid >> 2) % kCallbackSlots;
    // First look for an existing slot owned by this thread (nested hooked call).
    for (std::size_t off = 0; off < 32; ++off) {
        InCallback& s = g_in_callback[(start + off) % kCallbackSlots];
        if (s.tid.load(std::memory_order_acquire) == tid) {
            prev_tid = tid;
            prev_owner = s.owner.load(std::memory_order_relaxed);
            prev_site = s.site.load(std::memory_order_relaxed);
            return &s;
        }
    }
    // Otherwise claim an empty slot cleanly with CAS.
    for (std::size_t off = 0; off < 32; ++off) {
        InCallback& s = g_in_callback[(start + off) % kCallbackSlots];
        unsigned long empty = 0;
        if (s.tid.compare_exchange_strong(empty, tid, std::memory_order_acq_rel)) return &s;
    }
    return nullptr;
}

void write_callback_slot(InCallback* slot, const char* owner, std::uintptr_t site) {
    if (!slot) return;
    const std::uint64_t seq = slot->seq.load(std::memory_order_relaxed);
    slot->seq.store(seq + 1, std::memory_order_release);
    slot->owner.store(owner, std::memory_order_relaxed);
    slot->site.store(site, std::memory_order_relaxed);
    slot->seq.store(seq + 2, std::memory_order_release);
}

void release_callback_slot(InCallback* slot, unsigned long prev_tid, const char* prev_owner,
                           std::uintptr_t prev_site) {
    if (!slot) return;
    write_callback_slot(slot, prev_owner, prev_site);
    if (!prev_tid) slot->tid.store(0, std::memory_order_release);
}

#if defined(_WIN32) && defined(_MSC_VER)
LONG mid_crash_filter(EXCEPTION_POINTERS* ep);  // below, with the crash notes

// SafetyHook's mid hook stub has no unwind data, so Windows can't walk the stack past
// it: an exception escaping a callback never reaches the unhandled-exception handlers
// (the game's crash reporter, CDAL's crash note) and the game just closes. This frame
// is the last one Windows can see, so it runs those handlers itself.
void run_mid_calls(const std::vector<MidCall>& calls, cdal_context* ctx) {
    const MidCall* c = calls.data();  // no iterators: debug ones need unwinding, which __try forbids
    const std::size_t n = calls.size();
    if (!n) return;
    const unsigned long tid = ::GetCurrentThreadId();
    unsigned long prev_tid = 0;
    const char* prev_owner = nullptr;
    std::uintptr_t prev_site = 0;
    InCallback* slot = acquire_callback_slot(tid, prev_tid, prev_owner, prev_site);
    __try {
        for (std::size_t i = 0; i < n; ++i) {
            if (!c[i].live->load(std::memory_order_acquire)) continue;
            write_callback_slot(slot, c[i].owner, c[i].site);
            if (c[i].probe) cdal::hookstats::begin_callback(c[i].probe, &slot);
            if (c[i].proj.count) {
                if (!cdal::adapters::run_projected_mid_call(c[i].fn, c[i].user, c[i].proj, ctx)) note_lost_change(c[i]);
            } else {
                c[i].fn(ctx, c[i].user);
            }
            if (c[i].probe) cdal::hookstats::end_callback(&slot);
        }
    } __except (mid_crash_filter(GetExceptionInformation())) {
        ::TerminateProcess(::GetCurrentProcess(), GetExceptionCode());
    }
    release_callback_slot(slot, prev_tid, prev_owner, prev_site);
}
#else
void run_mid_calls(const std::vector<MidCall>& calls, cdal_context* ctx) {
    if (calls.empty()) return;
    const unsigned long tid = this_thread_id();
    unsigned long prev_tid = 0;
    const char* prev_owner = nullptr;
    std::uintptr_t prev_site = 0;
    InCallback* slot = acquire_callback_slot(tid, prev_tid, prev_owner, prev_site);
    for (const auto& c : calls) {
        if (!c.live->load(std::memory_order_acquire)) continue;
        write_callback_slot(slot, c.owner, c.site);
        if (c.probe) cdal::hookstats::begin_callback(c.probe, &slot);
        if (c.proj.count) {
            if (!cdal::adapters::run_projected_mid_call(c.fn, c.user, c.proj, ctx)) note_lost_change(c);
        } else {
            c.fn(ctx, c.user);
        }
        if (c.probe) cdal::hookstats::end_callback(&slot);
    }
    release_callback_slot(slot, prev_tid, prev_owner, prev_site);
}
#endif

template <std::size_t I>
void mid_dispatch(safetyhook::Context& ctx) {
    Site* site = g_mid_sites[I].load(std::memory_order_acquire);
    if (!site) return;
    const auto* calls = site->calls.load(std::memory_order_acquire);
    if (!calls) return;
    run_mid_calls(*calls, reinterpret_cast<cdal_context*>(&ctx));
}

template <std::size_t... I>
constexpr std::array<safetyhook::MidHookFn, sizeof...(I)> make_dispatchers(std::index_sequence<I...>) {
    return {&mid_dispatch<I>...};
}
constexpr auto g_mid_dispatchers = make_dispatchers(std::make_index_sequence<kMidSlots>{});

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
std::string hex(std::uintptr_t v) { return cdal::detail::hex(v); }

// "CrimsonDesert.exe+0x1A61160" for addresses in the game image, otherwise absolute.
std::string where(std::uintptr_t a) {
    if (const auto lib = cdal_runtime_library()) {
        const auto base = reinterpret_cast<std::uintptr_t>(lib->image().base());
        if (a >= base && a < base + lib->image().size()) return "exe+" + hex(a - base);
    }
    return hex(a);
}

std::string module_of(std::uintptr_t addr) {
#ifdef _WIN32
    HMODULE mod = nullptr;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(addr), &mod))
        return {};
    wchar_t buf[MAX_PATH];
    const DWORD n = ::GetModuleFileNameW(mod, buf, MAX_PATH);
    return cdal::detail::path_utf8(std::filesystem::path(std::wstring(buf, n)).filename());
#else
    Dl_info info{};
    if (!::dladdr(reinterpret_cast<void*>(addr), &info) || !info.dli_fname) return {};
    return std::filesystem::path(info.dli_fname).filename().string();
#endif
}

bool readable(std::uintptr_t a, std::size_t n) {
#ifdef _WIN32
    if (!a || !n || a + n < a) return false;
    std::uintptr_t cur = a;
    const std::uintptr_t end = a + n;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!::VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof mbi)) return false;
        if (mbi.State != MEM_COMMIT) return false;
        const DWORD p = mbi.Protect;
        if (p & (PAGE_NOACCESS | PAGE_GUARD)) return false;
        constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((p & kReadMask) == 0) return false;
        const auto reg_end = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (reg_end <= cur) return false;
        cur = reg_end;
    }
    return true;
#else
    return safetyhook::vm_is_readable(reinterpret_cast<std::uint8_t*>(a), n);
#endif
}

std::size_t readable_prefix(std::uintptr_t a, std::size_t max_bytes) {
#ifdef _WIN32
    if (!a || !max_bytes) return 0;
    std::size_t total = 0;
    std::uintptr_t cur = a;
    while (total < max_bytes) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!::VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof mbi)) break;
        if (mbi.State != MEM_COMMIT) break;
        const DWORD p = mbi.Protect;
        if (p & (PAGE_NOACCESS | PAGE_GUARD)) break;
        constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                    PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if ((p & kReadMask) == 0) break;
        const auto reg_end = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (reg_end <= cur) break;
        const std::size_t avail = static_cast<std::size_t>(reg_end - cur);
        const std::size_t step = (std::min)(avail, max_bytes - total);
        total += step;
        cur += step;
    }
    return total;
#else
    std::size_t n = max_bytes;
    while (n > 0 && !readable(a, n)) --n;
    return n;
#endif
}

// True if addr is in a module loaded from the Windows folder (System32, SysWOW64, WinSxS).
bool in_windows_module(std::uintptr_t addr) {
#ifdef _WIN32
    HMODULE mod = nullptr;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(addr), &mod))
        return false;
    wchar_t path[MAX_PATH], windows[MAX_PATH];
    const DWORD n = ::GetModuleFileNameW(mod, path, MAX_PATH);
    const UINT w = ::GetWindowsDirectoryW(windows, MAX_PATH);
    return n && w && w < MAX_PATH && n > w && _wcsnicmp(path, windows, w) == 0 && (path[w] == L'\\' || path[w] == L'/');
#else
    (void)addr;
    return false;
#endif
}

// If target already starts with a jump into another module, someone outside CDAL hooked it: name them.
// Not a hook: a jump that stays in the same module (the game's own thunks), and a jump from one Windows
// DLL into another, which is how Windows forwards its exports (user32.dll's GetDoubleClickTime is
// "jmp [__imp_NtUserGetDoubleClickTime]" into win32u.dll; kernel32.dll's Sleep jumps to kernelbase.dll).
std::string foreign_hook_at(std::uintptr_t target) {
    const auto home = module_of(target);
    const bool home_windows = in_windows_module(target);
    std::uintptr_t at = target;
    std::uintptr_t anonymous = 0;
    for (int hop = 0; hop < 4; ++hop) {
        if (!readable(at, 5)) break;
        const auto* p = reinterpret_cast<const std::uint8_t*>(at);
        std::uintptr_t dest = 0;
        if (p[0] == 0xE9) {
            std::int32_t d;
            std::memcpy(&d, p + 1, 4);
            dest = at + 5 + static_cast<std::intptr_t>(d);
        } else if (readable(at, 6) && ((p[0] == 0xFF && p[1] == 0x25) ||
                   (readable(at, 7) && p[0] == 0x48 && p[1] == 0xFF && p[2] == 0x25))) {
            const int skip = p[0] == 0x48 ? 1 : 0;  // rex.w jmp [rip+disp]: Windows' own export stubs use it
            std::int32_t d;
            std::memcpy(&d, p + 2 + skip, 4);
            const std::uintptr_t slot = at + 6 + skip + static_cast<std::intptr_t>(d);
            if (!readable(slot, 8)) break;
            std::memcpy(&dest, reinterpret_cast<const void*>(slot), 8);
        } else if (readable(at, 12) && p[0] == 0x48 && p[1] == 0xB8 && p[10] == 0xFF && p[11] == 0xE0) {
            std::memcpy(&dest, p + 2, 8);  // mov rax, imm64; jmp rax
        } else {
            break;
        }
        const auto mod = module_of(dest);
        if (mod.empty()) {  // relay thunk in allocated memory (MinHook and others): follow it
            anonymous = dest;
            at = dest;
            continue;
        }
        if (mod == home) return {};  // a jump inside the same module is the game's own thunk
        if (!anonymous && home_windows && in_windows_module(dest)) return {};  // Windows forwarding its export
        return mod;
    }
    return anonymous ? "unknown (allocated memory at " + hex(anonymous) + ")" : std::string();
}

// hooks.log in the database folder, and the session's timeline (src/cdal_session.cpp).
void log(const std::string& line) {
    std::filesystem::path dir;
    {
        const auto lib = cdal_runtime_library();
        if (lib) dir = lib->directory();
    }
    cdal_session_log(dir, line);
}

// The file name of the mod behind a hook, for session.json: the module its code is in, or else
// the module that asked for the hook (a detour in allocated memory, a broker).
std::string mod_module(const void* code, std::uintptr_t caller) {
    std::string m = code ? module_of(reinterpret_cast<std::uintptr_t>(code)) : std::string();
    if (m.empty() && caller) m = module_of(caller);
    return m;
}

void arm_crash_notes();  // below; caller holds the mutex

// Hook sites, the crash filter and its re-arm thread keep running code in this module after the
// last hook is removed, so once anything is hooked or patched the module never unloads, not even
// when the last mod that loaded it does. Caller holds the mutex.
void pin_module() {
#ifdef _WIN32
    static bool pinned = false;
    if (pinned) return;
    HMODULE self = nullptr;
    pinned = ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                  reinterpret_cast<LPCWSTR>(&pin_module), &self) != FALSE;
    if (!pinned) log("note: could not keep cdal.dll loaded (error " + std::to_string(::GetLastError()) + ")");
#endif
}

// In the order they run: on a function site with mid hooks, the mid hooks come first, unless a hook from
// outside CDAL sits between the two.
std::string chain_text(const Site& s) {
    std::string out;
    const bool mids_first = s.under_foreign.empty();
    for (const auto kind : {mids_first ? CDAL_HOOK_MID : CDAL_HOOK_FUNCTION, mids_first ? CDAL_HOOK_FUNCTION : CDAL_HOOK_MID})
        for (const auto* e : s.chain) {
            if (e->kind != kind) continue;
            if (!out.empty()) out += " > ";
            out += std::string(e->owner) + "(" + std::to_string(e->priority) + (e->kind != s.kind ? ", mid" : "") + ")";
        }
    return out.empty() ? "(empty, pass-through)" : out;
}

const char* kind_name(cdal_hook_kind k) {
    return k == CDAL_HOOK_FUNCTION ? "function" : k == CDAL_HOOK_MID ? "mid" : "patch";
}

std::string describe(const Entry& e) {
    std::string s = std::string(kind_name(e.kind)) + " " + where(e.target);
    if (e.adapted && *e.name && *e.target_name) {
        s += " (" + std::string(e.name) + " -> " + e.target_name + ", " + cdal::adapters::kind_label(e.adapter_kind) + ")";
    } else if (*e.name) {
        s += " (" + std::string(e.name) + ")";
    }
    s += std::string(" owner=") + e.owner + " priority=" + std::to_string(e.priority);
    return e.group ? s + " group=\"" + e.group->name + "\"" : s;
}

// For the lists in crash and hang notes. Heap-free.
const char* off_text(const Entry& e) { return e.group && !e.group->on() ? ", switched off" : ""; }

// Range [target, target+len) used by an existing site or patch other than `self`.
const Entry* overlapping_patch(std::uintptr_t target, std::size_t len, const Entry* self = nullptr) {
    for (const auto& [h, e] : state().entries) {
        if (e.get() == self || e->kind != CDAL_HOOK_PATCH) continue;
        if (target < e->target + e->bytes.size() && e->target < target + len) return e.get();
    }
    return nullptr;
}

const Site* overlapping_site(std::uintptr_t target, std::size_t len, const Site* self = nullptr) {
    for (const auto& [t, s] : state().sites) {
        if (s == self) continue;
        if (target < s->target + s->length && s->target < target + len) return s;
    }
    return nullptr;
}

// The bytes a site's jump displaced, as they were when CDAL placed it. A function site's game code
// holds the inline hook (its mid hooks sit on the gate); a mid-only site holds the mid hook.
const std::vector<std::uint8_t>& displaced(const Site& s) {
    if (!s.under_foreign.empty()) return s.under_foreign;
    return s.kind == CDAL_HOOK_FUNCTION ? s.inline_hook.original_bytes() : s.mid_hook.original_bytes();
}

// What the scanner reads instead of CDAL's own changes (cdal_runtime_hooked_bytes). A copy is
// published after every change, under its own lock, so the scanner never waits for the hook mutex.
std::mutex& snapshot_mutex() {
    static auto* m = new std::mutex;
    return *m;
}
std::shared_ptr<const std::vector<cdal::HookedBytes>>& snapshot() {
    static auto* s = new std::shared_ptr<const std::vector<cdal::HookedBytes>>;
    return *s;
}

// Caller holds the hook mutex.
void publish_hooked_bytes() {
    auto v = std::make_shared<std::vector<cdal::HookedBytes>>();
    for (const auto& [t, s] : state().sites) v->push_back({s->target, displaced(*s)});
    for (const auto& [h, e] : state().entries)
        if (e->kind == CDAL_HOOK_PATCH && e->applied) v->push_back({e->target, e->original});
    std::lock_guard<std::mutex> lock(snapshot_mutex());
    snapshot() = std::move(v);
}

// Overlays what CDAL saved for [target, target+size) onto out (already a copy of memory). Returns
// true if any byte was CDAL's. Caller holds the mutex.
bool put_back_originals(std::uintptr_t target, std::uint8_t* out, std::size_t size) {
    bool changed = false;
    auto overlay = [&](std::uintptr_t at, const std::vector<std::uint8_t>& bytes) {
        const std::uintptr_t lo = (std::max)(at, target);
        const std::uintptr_t hi = (std::min)(at + bytes.size(), target + size);
        if (lo >= hi) return;
        std::memcpy(out + (lo - target), bytes.data() + (lo - at), hi - lo);
        changed = true;
    };
    for (const auto& [t, s] : state().sites) overlay(s->target, displaced(*s));
    for (const auto& [h, e] : state().entries)
        if (e->kind == CDAL_HOOK_PATCH && e->applied) overlay(e->target, e->original);
    return changed;
}

std::string conflict_text(const Site& s) {
    return std::string(kind_name(s.kind)) + " hook at " + where(s.target) + " by " +
           (s.chain.empty() ? std::string("an unhooked plugin") : chain_text(s));
}

// Gives a hook its counters if someone measures, and starts them at 0. False if there is no memory for
// their code: the hook then runs as it always does, and cdal_hook_stats_read says it isn't measured.
bool measure(Entry& e) {
    const std::uint32_t mode = state().stats_mode;
    // CDAL's own function hooks look for the caller on the stack, so nothing may come between.
    if (mode == CDAL_HOOK_STATS_OFF || e.kind == CDAL_HOOK_PATCH || e.internal) return true;
    if (!e.probe) {
        std::string err;
        e.probe = e.kind == CDAL_HOOK_MID ? cdal::hookstats::make_probe() : cdal::hookstats::make_probe(e.detour, err);
        if (!e.probe) return false;
    }
    auto& p = *e.probe;
    p.calls.store(0, std::memory_order_relaxed);
    p.ticks.store(0, std::memory_order_relaxed);
    p.longest.store(0, std::memory_order_relaxed);
    p.since = cdal::hookstats::now();
    p.until = 0;
    e.measured = true;
    p.timed = e.kind == CDAL_HOOK_MID || mode == CDAL_HOOK_STATS_ALL;
    return true;
}

// Rewires a function chain back to front, so every published pointer leads to a complete tail.
// A removed hook's original() gets the same tail as the place it had in the chain.
void relink(Site& s) {
    struct Link {
        std::int32_t priority;
        std::uint64_t seq;
        const Stub* next;
        void* detour;                   // null for a removed hook
        cdal::hookstats::Probe* timed;  // what original() leads to goes through it
    };
    const std::uint32_t mode = state().stats_mode;
    std::vector<Link> links;
    for (const auto* e : s.chain) {
        if (e->kind != CDAL_HOOK_FUNCTION) continue;
        auto* probe = mode == CDAL_HOOK_STATS_OFF ? nullptr : e->probe;
        const bool timed = probe && mode == CDAL_HOOK_STATS_ALL;
        void* detour = !probe ? e->detour : timed ? probe->detour_entry : probe->count_entry;
        if (e->gated) {
            SwitchBlock::set_detour(e->gated, detour);  // behind the switch: a group that is off counts nothing
            detour = e->gated;
        }
        links.push_back({e->priority, e->seq, &e->next, detour, timed ? probe : nullptr});
    }
    for (const auto& r : s.retired) links.push_back({r.priority, r.seq, &r.next, nullptr, nullptr});
    std::sort(links.begin(), links.end(), [](const Link& a, const Link& b) {
        return a.priority != b.priority ? a.priority > b.priority : a.seq < b.seq;
    });
    std::uintptr_t next = s.trampoline;
    for (auto it = links.rbegin(); it != links.rend(); ++it) {
        if (it->timed) it->timed->original.target.store(next, std::memory_order_release);
        it->next->set(it->timed ? reinterpret_cast<std::uintptr_t>(it->timed->original_entry) : next);
        if (it->detour) next = reinterpret_cast<std::uintptr_t>(it->detour);
    }
    if (s.gate) {
        s.gate.set(next);
        next = reinterpret_cast<std::uintptr_t>(s.gate.entry());
    }
    s.head.set(next);
}

void republish_calls(Site& s) {
    std::vector<MidCall> calls;
    for (const auto* e : s.chain)
        if (e->kind == CDAL_HOOK_MID)
            calls.push_back({e->fn, e->user, e->live, e->lost, e->owner, s.target, e->mid_proj,
                             state().stats_mode == CDAL_HOOK_STATS_OFF ? nullptr : e->probe});
    // The same hooks as before (one was toggled): use that list again. Lists are never freed.
    for (const auto& old : s.call_lists)
        if (old == calls) {
            s.calls.store(&old, std::memory_order_release);
            return;
        }
    s.call_lists.push_back(std::move(calls));
    s.calls.store(&s.call_lists.back(), std::memory_order_release);
}

struct Request {
    std::uintptr_t target = 0;
    std::uint32_t id = 0;
    const char* name = "";
    std::uintptr_t caller = 0;  // return address into whoever called the C API
    bool adapted = false;
    cdal::AdapterRecord adapter{};
    const char* target_name = "";
};

cdal_result check_options(const cdal_hook_options* o, cdal_hook_handle* out) {
    if (!out) return fail(CDAL_E_ARGS, "out is NULL");
    *out = 0;
    if (!o || o->struct_size < offsetof(cdal_hook_options, priority) + sizeof(o->priority))
        return fail(CDAL_E_ARGS, "cdal_hook_options.struct_size not set");
    if (!o->owner || !*o->owner) return fail(CDAL_E_ARGS, "cdal_hook_options.owner is required");
    return CDAL_OK;
}

cdal_result resolve_id(std::uint32_t id, bool (*kind_ok)(cdal::Kind), const char* what, Request& r) {
    cdal::Record rec;
    std::uintptr_t base = 0;
    std::size_t img_size = 0;
    bool lib_ok = false;
    bool is_adapted = false;
    cdal::AdapterRecord ad{};
    cdal::Kind old_kind = cdal::Kind::Unknown;
    cdal::Status tgt_status = cdal::Status::Missing;
    std::uint64_t tgt_value = 0;
    bool tgt_ok = false;
    std::string old_name_s;
    std::string tgt_name_s;
    {
        // Let go of the database before fail() or the hook mutex: see RuntimeLibrary.
        const auto lib = cdal_runtime_library();
        if (lib) {
            lib_ok = true;
            base = reinterpret_cast<std::uintptr_t>(lib->image().base());
            img_size = lib->image().size();
            if (lib->exact_match()) {
                if (const auto* db = lib->database()) {
                    if (const auto* found_ad = db->find_adapter(id)) {
                        is_adapted = true;
                        ad = *found_ad;
                        if (const auto* oe = db->find(id)) {
                            old_name_s.assign(oe->name);
                            old_kind = oe->kind;
                        }
                        if (const auto* te = db->find(ad.target_id)) tgt_name_s.assign(te->name);
                        const auto tr = lib->lookup(ad.target_id);
                        tgt_ok = tr.ok;
                        tgt_status = tr.status;
                        tgt_value = tr.value;
                    }
                }
            }
            if (!is_adapted) rec = lib->lookup(id);
        }
    }
    if (!lib_ok || !base) {
        const char* why = cdal_last_error();
        return fail(CDAL_E_NO_DATABASE, std::string("CDAL database unavailable: ") + (why && *why ? why : "not initialized"));
    }
    if (is_adapted) {
        if (!tgt_ok || (tgt_status != cdal::Status::Resolved && tgt_status != cdal::Status::Verified)) {
            return fail(CDAL_E_UNRESOLVED, (old_name_s.empty() ? std::string() : old_name_s + ": ") +
                                           "adapter target " + std::to_string(ad.target_id) + " is not resolved");
        }
        if (std::strcmp(what, "patch") == 0)
            return fail(CDAL_E_HOOK_FAILED, (old_name_s.empty() ? std::to_string(id) : old_name_s) + ": cannot patch an adapted ID");
        if (!kind_ok(old_kind)) {
            return fail(CDAL_E_WRONG_KIND,
                        old_name_s + " is a " + cdal::to_string(old_kind) + ", not a " + what + " target");
        }
        const std::uintptr_t tgt_addr = base + static_cast<std::uintptr_t>(tgt_value);
        const std::size_t max_bytes = tgt_value < img_size ? img_size - static_cast<std::size_t>(tgt_value) : 0;
        std::string err;
        if (!cdal::adapters::verify_code_adapter(ad, tgt_addr, max_bytes, err))
            return fail(CDAL_E_UNRESOLVED, (old_name_s.empty() ? std::string() : old_name_s + ": ") + err);
        r.target = tgt_addr;
        r.id = id;
        r.adapted = true;
        r.adapter = ad;
        std::lock_guard<std::mutex> lock(state().mutex);
        r.name = intern(old_name_s);
        r.target_name = intern(tgt_name_s);
        return CDAL_OK;
    }
    if (rec.name.empty() && !rec.ok) return fail(CDAL_E_UNKNOWN_ID, rec.error);
    if (!rec.ok) return fail(CDAL_E_UNRESOLVED, rec.name + ": " + rec.error);
    if (!kind_ok(rec.kind))
        return fail(CDAL_E_WRONG_KIND, rec.name + " is a " + cdal::to_string(rec.kind) + ", not a " + what + " target");
    r.target = base + static_cast<std::uintptr_t>(rec.value);
    r.id = id;
    std::lock_guard<std::mutex> lock(state().mutex);
    r.name = intern(rec.name);
    return CDAL_OK;
}

void enrich_from_thunk(std::uintptr_t target, Request& r) {
    cdal::adapters::ThunkLookup tl;
    if (!cdal::adapters::lookup_call_thunk(target, tl)) return;
    r.target = tl.target_addr;
    r.id = tl.old_id;
    r.adapted = true;
    r.adapter = tl.record;
    std::string old_s, tgt_s;
    {
        const auto lib = cdal_runtime_library();
        if (lib && lib->database()) {
            if (const auto* oe = lib->database()->find(tl.old_id)) old_s.assign(oe->name);
            if (const auto* te = lib->database()->find(tl.target_id)) tgt_s.assign(te->name);
        }
    }
    std::lock_guard<std::mutex> lock(state().mutex);
    if (!old_s.empty()) r.name = intern(old_s);
    if (!tgt_s.empty()) r.target_name = intern(tgt_s);
}

// cdal_hook_options.id on a patch by address: the ID that address was worked out from, for hooks.log and the
// hook list. Only a known ID is taken; the patch itself doesn't depend on it.
void name_patch_id(const cdal_hook_options* o, Request& r) {
    if (!o || o->struct_size < offsetof(cdal_hook_options, id) + sizeof(o->id) || !o->id) return;
    std::string name;
    {
        const auto lib = cdal_runtime_library();
        const auto* e = lib && lib->database() ? lib->database()->find(o->id) : nullptr;
        if (!e) return;
        name.assign(e->name);
    }
    r.id = o->id;
    std::lock_guard<std::mutex> lock(state().mutex);
    r.name = intern(name);
}

Entry* new_entry(cdal_hook_kind kind, const Request& r, const cdal_hook_options* o) {
    auto& st = state();
    auto e = std::make_unique<Entry>();
    e->handle = st.next_handle++;
    e->kind = kind;
    e->target = r.target;
    e->owner = intern(o->owner);
    e->priority = o->priority;
    e->seq = st.next_seq++;
    e->id = r.id;
    e->name = r.name;
    e->caller = r.caller;
    Entry* raw = e.get();
    st.entries.emplace(raw->handle, std::move(e));
    return raw;
}

int free_mid_slot() {
    for (std::size_t i = 0; i < kMidSlots; ++i)
        if (!g_mid_sites[i].load()) return static_cast<int>(i);
    return -1;
}

// Puts a gate stub between a function site's jump and its chain, with a mid hook on the gate,
// so mid hooks can join a function that is already hooked. Caller holds the mutex.
cdal_result open_gate(Site& s) {
    std::string err;
    Stub gate = Stub::make(&err, 8);
    if (!gate) return fail(CDAL_E_HOOK_FAILED, err);
    if (s.mid_slot == SIZE_MAX) {
        const int slot = free_mid_slot();
        if (slot < 0) return fail(CDAL_E_HOOK_FAILED, "too many mid hook sites");
        s.mid_slot = static_cast<std::size_t>(slot);
        g_mid_sites[s.mid_slot].store(&s, std::memory_order_release);
    }
    auto hook = safetyhook::MidHook::create(gate.entry(), g_mid_dispatchers[s.mid_slot]);
    if (!hook) return fail(CDAL_E_HOOK_FAILED, "SafetyHook could not place a mid hook on the gate for " + where(s.target));
    s.mid_hook = std::move(*hook);
    s.gate = gate;
    republish_calls(s);
    relink(s);  // the game's jump now leads through the gate
    log("site " + where(s.target) + ": mid hooks now run before its function hooks");
    return CDAL_OK;
}

// SafetyHook moves the instructions under its 5-byte jump into a trampoline and widens short
// branches there (2 bytes to 5 or 6). For a branch whose destination is inside those moved bytes it
// keeps the old displacement, which is right only for a forward branch with no widened instruction
// in between: a backward one (a loop) or a rel32 one lands in the wrong place. Such code is refused.
std::string unsafe_to_move(std::uintptr_t target) {
    ZydisDecoder decoder{};
#if SAFETYHOOK_ARCH_X86_64
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
#else
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LEGACY_32, ZYDIS_STACK_WIDTH_32);
#endif
    struct Ix {
        std::uintptr_t at, end, dest;
        bool relative, widened;
    };
    std::vector<Ix> moved;
    for (std::uintptr_t ip = target; ip < target + 5;) {
        const std::size_t avail = readable_prefix(ip, 15);
        if (!avail) return "target at " + where(ip) + " is not readable";
        ZydisDecodedInstruction ix{};
        if (!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&decoder, nullptr, reinterpret_cast<const void*>(ip), avail, &ix)))
            return {};  // SafetyHook decodes it too and says so
        const std::uintptr_t end = ip + ix.length;
        Ix m{ip, end, 0, (ix.attributes & ZYDIS_ATTRIB_IS_RELATIVE) != 0, false};
        if (m.relative) {
            const auto disp = ix.raw.disp.size ? ix.raw.disp.value : ix.raw.imm[0].value.s;
            m.dest = end + static_cast<std::uintptr_t>(disp);
            m.widened = ix.meta.branch_type == ZYDIS_BRANCH_TYPE_SHORT;
            // loop/jrcxz have no near form; SafetyHook would write a different instruction
            if (m.widened && ix.meta.category == ZYDIS_CATEGORY_COND_BR && (ix.opcode < 0x70 || ix.opcode > 0x7F))
                return "the instruction at " + where(ip) + " (loop or jrcxz) can't be moved by SafetyHook";
        }
        moved.push_back(m);
        ip = end;
    }
    const std::uintptr_t moved_end = moved.back().end;
    for (const auto& m : moved) {
        if (!m.relative || m.dest < target || m.dest >= moved_end) continue;
        bool ok = m.widened && m.dest >= m.end;
        for (const auto& n : moved)
            if (n.at >= m.end && n.at < m.dest && n.widened) ok = false;
        if (std::none_of(moved.begin(), moved.end(), [&](const Ix& n) { return n.at == m.dest; })) ok = false;
        if (!ok)
            return "the instruction at " + where(m.at) + " jumps to " + where(m.dest) +
                   ", inside the bytes the hook's jump replaces, and SafetyHook can't move that correctly";
    }
    return {};
}

std::vector<std::uint8_t> bytes_at(std::uintptr_t target, std::size_t n) {
    std::vector<std::uint8_t> b(n);
    if (n) std::memcpy(b.data(), reinterpret_cast<const void*>(target), n);
    return b;
}

// After SafetyHook says it wrote a site's jump: checks that it did (it reports success when the page could
// not be changed) and remembers the bytes, to tell later whether they are still CDAL's.
bool jump_written(Site& s, const std::vector<std::uint8_t>& before) {
    auto now = bytes_at(s.target, before.size());
    if (now == before) return false;
    s.installed = std::move(now);
    return true;
}

// mid_to_function_site() when something outside CDAL hooked the address after CDAL's mid hook. Taking the
// mid hook out would write the game's old bytes over that hook and silently end it. So CDAL's function hook
// goes on top of it instead, and the mid hook stays where it is, below: function hooks, then the outside
// hook, then the mid hooks. Caller holds the mutex.
cdal_result function_over_foreign(Site& s) {
    std::string who = foreign_hook_at(s.target);
    if (who.empty()) who = "unknown code";
    const std::string on = where(s.target) + ", which " + who + " changed after CDAL hooked it";
    if (const auto why = unsafe_to_move(s.target); !why.empty())
        return fail(CDAL_E_CONFLICT, "can't hook " + on + ": " + why);
    std::string err;
    Stub head = Stub::make(&err);
    if (!head) return fail(CDAL_E_HOOK_FAILED, err);
    auto hook = safetyhook::InlineHook::create(reinterpret_cast<void*>(s.target), head.entry(),
                                               safetyhook::InlineHook::StartDisabled);
    if (!hook) return fail(CDAL_E_CONFLICT, "SafetyHook could not hook " + on + " (error " +
                                                std::to_string(static_cast<int>(hook.error().type)) + ")");
    const std::vector<std::uint8_t> before = hook->original_bytes();
    if (overlapping_site(s.target, before.size(), &s) || overlapping_patch(s.target, before.size()))
        return fail(CDAL_E_CONFLICT, "a function hook at " + on + ", would overlap another hook or patch");
    std::vector<std::uint8_t> game = s.mid_hook.original_bytes();
    if (before.size() > game.size()) game.insert(game.end(), before.begin() + static_cast<std::ptrdiff_t>(game.size()), before.end());
    s.head = head;
    s.trampoline = hook->trampoline().address();
    s.head.set(s.trampoline);
    s.inline_hook = std::move(*hook);
    if (!s.inline_hook.enable() || !jump_written(s, before)) {
        s.inline_hook.reset();
        s.head = Stub{};
        s.trampoline = 0;
        return fail(CDAL_E_HOOK_FAILED, "could not enable the hook at " + on);
    }
    s.kind = CDAL_HOOK_FUNCTION;
    s.length = game.size();
    s.under_foreign = std::move(game);
    s.foreign = intern(who);
    for (auto* e : s.chain) e->foreign = s.foreign;
    log("note: " + who + " hooked " + where(s.target) + " outside CDAL after CDAL's mid hook; the function hook goes on top "
        "of it, and the mid hooks run after both");
    cdal_session_foreign_hook(who.c_str());
    return CDAL_OK;
}

// A function hook joins an address that has only mid hooks: the mid hook comes out of the game's
// code, a function hook goes in, and the mid hooks move onto a gate in front of the chain. Their
// callbacks and order stay. Caller holds the mutex.
cdal_result mid_to_function_site(Site& s) {
    const std::vector<std::uint8_t> game = s.mid_hook.original_bytes();
    if (!readable(s.target, s.installed.size()))
        return fail(CDAL_E_HOOK_FAILED, where(s.target) + " is not readable any more");
    if (const auto now = bytes_at(s.target, s.installed.size()); now != s.installed && now != game)
        return function_over_foreign(s);
    std::string err;
    Stub head = Stub::make(&err);
    if (!head) return fail(CDAL_E_HOOK_FAILED, err);
    if (!s.mid_hook.disable()) return fail(CDAL_E_HOOK_FAILED, "could not lift the mid hook at " + where(s.target));
    if (bytes_at(s.target, game.size()) != game) {  // the page could not be written: the mid hook is still in place
        (void)s.mid_hook.enable();
        return fail(CDAL_E_HOOK_FAILED, "could not write the game's bytes back at " + where(s.target));
    }
    s.retired_mid_hooks.push_back(std::move(s.mid_hook));  // not reset(): a running callback still needs its stub
    s.mid_hook = safetyhook::MidHook{};
    auto hook = safetyhook::InlineHook::create(reinterpret_cast<void*>(s.target), head.entry(),
                                               safetyhook::InlineHook::StartDisabled);
    auto put_back = [&] {  // the mid hook back in the game's code, as it was
        if (auto back = safetyhook::MidHook::create(reinterpret_cast<void*>(s.target), g_mid_dispatchers[s.mid_slot]))
            s.mid_hook = std::move(*back);
        if (!s.mid_hook || !jump_written(s, game))
            log("note: the mid hooks at " + where(s.target) + " could not be put back and no longer run");
    };
    if (!hook) {
        put_back();
        return fail(CDAL_E_HOOK_FAILED, "SafetyHook could not hook " + where(s.target) + " (error " +
                                            std::to_string(static_cast<int>(hook.error().type)) + ")");
    }
    const auto length = hook->original_bytes().size();
    if (overlapping_site(s.target, length, &s) || overlapping_patch(s.target, length)) {
        hook->reset();
        put_back();
        return fail(CDAL_E_CONFLICT, "a function hook at " + where(s.target) + " would overlap another hook or patch");
    }
    s.kind = CDAL_HOOK_FUNCTION;
    s.head = head;
    s.inline_hook = std::move(*hook);
    s.trampoline = s.inline_hook.trampoline().address();
    s.length = length;
    const cdal_result gate = open_gate(s);
    if (gate || !s.inline_hook.enable() || !jump_written(s, s.inline_hook.original_bytes())) {
        const std::string why = gate ? std::string(cdal_last_error()) : "could not enable the hook at " + where(s.target);
        s.inline_hook.reset();
        s.mid_hook.reset();
        s.gate = Stub{};
        s.head = Stub{};
        s.trampoline = 0;
        s.kind = CDAL_HOOK_MID;
        put_back();
        s.length = s.mid_hook.original_bytes().size();
        return fail(gate ? gate : CDAL_E_HOOK_FAILED, why);
    }
    log("site " + where(s.target) + " is now a function hook (" + std::to_string(s.length) + " bytes); its mid hooks run first");
    return CDAL_OK;
}

// Jumps from the rest of a function into the bytes [target + 1, target + len) a hook replaces: they would
// land in the middle of CDAL's jump and crash the game. unsafe_to_move() covers the moved bytes themselves.
//
// The code is followed from the hooked place and, when the exe's exception directory knows the function, from
// the start of each of its parts. Only instructions that are reached that way are looked at, never data
// between them, so nothing is refused by accident. A place reached only through a jump table is not seen.
// Caller holds the mutex. Returns "" or what jumps there.
struct FunctionParts {
    const std::uint8_t* base = nullptr;
    std::unique_ptr<cdal::detail::ReadableRuns> runs;
    std::vector<std::pair<std::uint32_t, cdal::detail::RuntimeFunction>> chained;  // by primary function's start
};

using CodeRange = std::pair<std::uintptr_t, std::uintptr_t>;

std::vector<CodeRange> function_ranges(std::uintptr_t target) {
    static auto* cache = new FunctionParts;  // of the game: walking its whole exception directory takes a while
    std::optional<cdal::Image> held;
    {
        const auto lib = cdal_runtime_library();
        if (!lib) return {};
        held = lib->image();
    }
    const cdal::Image& img = *held;
    const auto base = reinterpret_cast<std::uintptr_t>(img.base());
    if (!base || target < base || target >= base + img.size() || !img.pdata_count()) return {};
    namespace d = cdal::detail;
    if (cache->base != img.base()) {
        cache->base = nullptr;
        cache->chained.clear();
        cache->runs = std::make_unique<d::ReadableRuns>(img);
        if (!cache->runs->has(img.pdata_rva(), img.pdata_count() * 12)) return {};
        const std::uint8_t* t = img.base() + img.pdata_rva();
        for (std::size_t i = 0; i < img.pdata_count(); ++i) {
            const d::RuntimeFunction e{d::load<std::uint32_t>(t + i * 12), d::load<std::uint32_t>(t + i * 12 + 4),
                                       d::load<std::uint32_t>(t + i * 12 + 8)};
            if (e.end <= e.begin) continue;
            if (!(e.unwind & 1u)) {
                const std::uint64_t u = e.unwind;
                if (!img.contains(u, 4) || !cache->runs->has(u, 4) || !((img.base()[u] >> 3) & 4)) continue;
            }
            d::RuntimeFunction p;
            if (d::chain_primary(img, *cache->runs, e, p) && p.begin != e.begin) cache->chained.emplace_back(p.begin, e);
        }
        std::stable_sort(cache->chained.begin(), cache->chained.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        cache->base = img.base();
    }
    d::RuntimeFunction f, p, own;
    if (!d::pdata_entry(img, *cache->runs, target - base, f) || !d::chain_primary(img, *cache->runs, f, p) ||
        !d::pdata_entry(img, *cache->runs, p.begin, own) || own.begin != p.begin)
        return {};
    std::vector<CodeRange> out{{base + own.begin, base + own.end}};
    auto it = std::lower_bound(cache->chained.begin(), cache->chained.end(), p.begin,
                               [](const auto& a, std::uint32_t v) { return a.first < v; });
    for (; it != cache->chained.end() && it->first == p.begin; ++it)
        out.emplace_back(base + it->second.begin, base + it->second.end);
    std::size_t total = 0;
    for (const auto& [lo, hi] : out) {
        if (hi > base + img.size() || !readable(lo, hi - lo)) return {};
        total += hi - lo;
    }
    return total <= d::kFindInFuncMax ? out : std::vector<CodeRange>{};
}

// Up to 15 bytes of code, the longest instruction. Readable memory, but maybe not all of it one object, so the
// bytes are read one at a time, out of AddressSanitizer's sight.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((no_sanitize_address))
#endif
void read_code(std::uintptr_t from, std::uint8_t* to, std::size_t n) {
    const volatile auto* p = reinterpret_cast<const volatile std::uint8_t*>(from);
    for (std::size_t i = 0; i < n; ++i) to[i] = p[i];
}

std::string jumped_into(std::uintptr_t target, std::size_t len) {
    std::vector<CodeRange> parts = function_ranges(target);
    std::vector<std::uintptr_t> todo{target};
    for (const auto& part : parts) todo.push_back(part.first);
    if (parts.empty()) {  // no function known (a leaf function, another module): the pages around the place
        constexpr std::uintptr_t kPage = 4096;
        const std::uintptr_t page = target & ~(kPage - 1);
        if (!readable(page, kPage)) return {};
        parts.emplace_back(page >= kPage && readable(page - kPage, kPage) ? page - kPage : page,
                           readable(page + kPage, kPage) ? page + 2 * kPage : page + kPage);
    }
    std::unordered_set<std::uintptr_t> seen;
    // The game's code under CDAL's hooks and patches in these parts.
    std::vector<std::pair<std::uintptr_t, std::vector<std::uint8_t>>> originals;
    auto in_parts = [&](std::uintptr_t at, std::size_t n) {
        return std::any_of(parts.begin(), parts.end(),
                           [&](const CodeRange& p) { return at < p.second && p.first < at + n; });
    };
    for (const auto& [t, site] : state().sites)
        if (auto b = displaced(*site); in_parts(t, b.size())) originals.emplace_back(t, std::move(b));
    for (const auto& [h, e] : state().entries)
        if (e->kind == CDAL_HOOK_PATCH && e->applied && in_parts(e->target, e->original.size()))
            originals.emplace_back(e->target, e->original);
    ZydisDecoder decoder{};
#if SAFETYHOOK_ARCH_X86_64
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_64, ZYDIS_STACK_WIDTH_64);
#else
    ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LEGACY_32, ZYDIS_STACK_WIDTH_32);
#endif
    while (!todo.empty()) {
        std::uintptr_t ip = todo.back();
        todo.pop_back();
        const auto part = std::find_if(parts.begin(), parts.end(),
                                       [&](const CodeRange& p) { return ip >= p.first && ip < p.second; });
        if (part == parts.end()) continue;  // a tail call, or out of the pages looked at
        while (ip < part->second && seen.insert(ip).second) {
            std::uint8_t code[ZYDIS_MAX_INSTRUCTION_LENGTH];
            const std::size_t n = std::min<std::size_t>(sizeof code, part->second - ip);
            read_code(ip, code, n);
            for (const auto& [at, bytes] : originals)
                for (std::size_t i = at > ip ? at - ip : 0; i < n && ip + i < at + bytes.size(); ++i)
                    code[i] = bytes[ip + i - at];
            ZydisDecodedInstruction ix{};
            if (!ZYAN_SUCCESS(ZydisDecoderDecodeInstruction(&decoder, nullptr, code, n, &ix)))
                break;
            const auto cat = ix.meta.category;
            const bool conditional = cat == ZYDIS_CATEGORY_COND_BR;
            if (conditional || cat == ZYDIS_CATEGORY_UNCOND_BR) {
                if ((ix.attributes & ZYDIS_ATTRIB_IS_RELATIVE) && ix.raw.imm[0].is_relative) {
                    const std::uintptr_t dest = ip + ix.length + static_cast<std::uintptr_t>(ix.raw.imm[0].value.s);
                    if (dest > target && dest < target + len && (ip < target || ip >= target + len))
                        return "the instruction at " + where(ip) + " jumps to " + where(dest) + ", inside the " +
                               std::to_string(len) + " bytes the hook's jump replaces; the game would crash there";
                    todo.push_back(dest);
                }
                if (!conditional) break;
            }
            if (cat == ZYDIS_CATEGORY_RET || ix.mnemonic == ZYDIS_MNEMONIC_INT3 || ix.mnemonic == ZYDIS_MNEMONIC_UD2) break;
            ip += ix.length;
        }
    }
    return {};
}

// Finds or creates the site for a function or mid hook at r.target. Caller holds the mutex.
cdal_result get_site(cdal_hook_kind kind, const Request& r, const char* owner, Site*& out) {
    auto& st = state();
    if (auto it = st.sites.find(r.target); it != st.sites.end()) {
        Site* s = it->second;
        if (s->kind == CDAL_HOOK_MID && kind == CDAL_HOOK_FUNCTION) {
            if (auto e = mid_to_function_site(*s)) return e;
        } else if (s->kind == CDAL_HOOK_FUNCTION && kind == CDAL_HOOK_MID && !s->gate && s->under_foreign.empty()) {
            if (auto e = open_gate(*s)) return e;
        }
        out = s;
        return CDAL_OK;
    }
    if (const Site* other = overlapping_site(r.target, 5))
        return fail(CDAL_E_CONFLICT, "overlaps the " + conflict_text(*other));
    if (const Entry* p = overlapping_patch(r.target, 5))
        return fail(CDAL_E_CONFLICT, "overlaps a patch at " + where(p->target) + " by " + p->owner);
    if (const auto why = unsafe_to_move(r.target); !why.empty())
        return fail(CDAL_E_HOOK_FAILED, "can't hook " + where(r.target) + ": " + why);

    auto site = std::make_unique<Site>();
    site->kind = kind;
    site->target = r.target;
    const auto foreign = foreign_hook_at(r.target);
    site->foreign = intern(foreign);

    if (kind == CDAL_HOOK_FUNCTION) {
        std::string err;
        site->head = Stub::make(&err);
        if (!site->head) return fail(CDAL_E_HOOK_FAILED, err);
        auto hook = safetyhook::InlineHook::create(reinterpret_cast<void*>(r.target), site->head.entry(),
                                                   safetyhook::InlineHook::StartDisabled);
        if (!hook) return fail(CDAL_E_HOOK_FAILED, "SafetyHook could not hook " + where(r.target) + " (error " +
                                                       std::to_string(static_cast<int>(hook.error().type)) + ")");
        site->inline_hook = std::move(*hook);
        site->trampoline = site->inline_hook.trampoline().address();
        site->length = site->inline_hook.original_bytes().size();
        site->head.set(site->trampoline);
    } else {
        const int free = free_mid_slot();
        if (free < 0) return fail(CDAL_E_HOOK_FAILED, "too many mid hook sites");
        const auto slot = static_cast<std::size_t>(free);
        site->mid_slot = slot;
        g_mid_sites[slot].store(site.get(), std::memory_order_release);
        auto hook = safetyhook::MidHook::create(reinterpret_cast<void*>(r.target), g_mid_dispatchers[slot],
                                                safetyhook::MidHook::StartDisabled);
        if (!hook) {
            g_mid_sites[slot].store(nullptr);
            return fail(CDAL_E_HOOK_FAILED, "SafetyHook could not place a mid hook at " + where(r.target));
        }
        site->mid_hook = std::move(*hook);
        site->length = site->mid_hook.original_bytes().size();
        republish_calls(*site);
    }

    // Now that the displaced length is known, check the full range.
    const Site* other = overlapping_site(r.target, site->length);
    const Entry* patch = overlapping_patch(r.target, site->length);
    const std::string jump = other || patch ? std::string() : jumped_into(r.target, site->length);
    if (other || patch || !jump.empty()) {
        // Unhooked before it was ever enabled: nothing has run through it.
        site->inline_hook.reset();
        site->mid_hook.reset();
        if (site->mid_slot != SIZE_MAX) g_mid_sites[site->mid_slot].store(nullptr);
        if (!jump.empty()) return fail(CDAL_E_HOOK_FAILED, "can't hook " + where(r.target) + ": " + jump);
        return fail(CDAL_E_CONFLICT, other ? "overlaps the " + conflict_text(*other)
                                           : "overlaps a patch at " + where(patch->target) + " by " + patch->owner);
    }
    const std::vector<std::uint8_t> before = displaced(*site);
    const bool enabled = kind == CDAL_HOOK_FUNCTION ? site->inline_hook.enable().has_value()
                                                    : site->mid_hook.enable().has_value();
    if (!enabled || !jump_written(*site, before)) {
        site->inline_hook.reset();
        site->mid_hook.reset();
        if (site->mid_slot != SIZE_MAX) g_mid_sites[site->mid_slot].store(nullptr);
        return fail(CDAL_E_HOOK_FAILED, "could not enable the hook at " + where(r.target));
    }
    if (!foreign.empty()) {
        log("note: " + where(r.target) + " was already hooked outside CDAL by " + foreign + "; chaining on top of it");
        cdal_session_foreign_hook(foreign.c_str());
    }
    log(std::string("site ") + kind_name(kind) + " " + where(r.target) + " installed (" +
        std::to_string(site->length) + " bytes) for " + owner);
    out = site.release();
    st.sites.emplace(r.target, out);
    pin_module();
    arm_crash_notes();
    return CDAL_OK;
}

// Takes e out of its chain, if it is in one, and forgets it. Its stub stays allocated and in the chain's
// links, so a thread still inside the detour can safely call through its old *original.
void discard(Entry* e) {
    if (e->kind != CDAL_HOOK_PATCH) {
        Site& site = *state().sites.at(e->target);
        if (e->linked) site.chain.erase(std::find(site.chain.begin(), site.chain.end(), e));
        if (e->kind == CDAL_HOOK_FUNCTION) {
            site.retired.push_back({e->priority, e->seq, e->next, e->owner, e->id, e->adapted, e->adapter,
                                    e->mod_detour, e->detour, e->exposed, e->probe});
            relink(site);
        } else {
            // A group's hooks share the group's flag, which stays off for good: nothing to use again.
            if (!e->group) {
                e->live->store(false, std::memory_order_release);
                site.retired_mids.push_back({e->fn, e->user, e->owner, e->id, e->mid_proj, e->live, e->lost, e->probe});
            }
            if (e->linked) republish_calls(site);
        }
    }
    state().entries.erase(e->handle);
}

// Puts a placed function or mid hook into its site's chain.
void link(Entry* e) {
    Site& site = *state().sites.at(e->target);
    site.chain.insert(std::upper_bound(site.chain.begin(), site.chain.end(), e, runs_before), e);
    e->linked = true;
    measure(*e);
    if (e->kind == CDAL_HOOK_FUNCTION) relink(site);
    else republish_calls(site);
}

const void* code_of(const Entry& e) {
    return e.kind == CDAL_HOOK_MID ? reinterpret_cast<const void*>(e.fn)
                                   : e.kind == CDAL_HOOK_FUNCTION ? e.mod_detour : nullptr;
}

// Everything about a function hook that can fail: its site, its stub and its adapter. The game doesn't
// reach the detour before link(). internal: a hook cdal.dll places for itself (cdal_runtime_hook_internal),
// left out of session.json's counts. Caller holds the mutex.
cdal_result place_function(const Request& r, void* detour, const cdal_hook_options* o, bool internal, Entry*& out) {
    auto refuse = [&](cdal_result code, const std::string& why) {
        log(std::string("refused function hook at ") + where(r.target) + " for " + o->owner + ": " + why);
        if (!internal) cdal_session_hook_refused(mod_module(detour, r.caller).c_str(), o->owner);
        return fail(code, why);
    };
    Site* site = nullptr;
    const cdal_result got = get_site(CDAL_HOOK_FUNCTION, r, o->owner, site);
    publish_hooked_bytes();  // even on failure: a mid site that couldn't convert was put back
    if (got) return refuse(got, cdal_last_error());
    std::string err;
    const char* owner = intern(o->owner);
    const auto again = std::find_if(site->retired.begin(), site->retired.end(), [&](const RetiredLink& l) {
        return l.mod_detour == detour && l.owner == owner && l.id == r.id && l.adapted == r.adapted &&
               (!r.adapted || std::memcmp(&l.adapter, &r.adapter, sizeof r.adapter) == 0);
    });
    const bool reuse = again != site->retired.end();
    Stub next = reuse ? again->next : Stub::make(&err);
    if (!next) return refuse(CDAL_E_HOOK_FAILED, err);
    void* effective_detour = reuse ? again->detour : detour;
    void* exposed_original = reuse ? again->exposed : next.entry();
    const std::uint64_t next_handle = state().next_handle;
    if (r.adapted && !reuse) {
        if (!cdal::adapters::create_hook_wrappers(r.adapter, next_handle, detour, next.entry(), r.name,
                                                  r.target_name, o->owner, effective_detour, exposed_original, err))
            return refuse(CDAL_E_HOOK_FAILED, err);
    }
    Entry* e = new_entry(CDAL_HOOK_FUNCTION, r, o);
    if (reuse) {
        e->probe = again->probe;
        site->retired.erase(again);
    }
    e->internal = internal;
    e->detour = effective_detour;
    e->mod_detour = detour;
    e->exposed = exposed_original;
    e->next = next;
    e->adapted = r.adapted;
    e->adapter = r.adapter;
    e->adapter_kind = r.adapter.kind;
    e->target_name = r.target_name;
    e->foreign = site->foreign;
    out = e;
    return CDAL_OK;
}

cdal_result hook_function(const Request& r, void* detour, void** original, const cdal_hook_options* o,
                          cdal_hook_handle* out, bool internal = false) {
    if (auto e = check_options(o, out)) return e;
    if (!detour || !original) return fail(CDAL_E_ARGS, "detour and original are required");
    std::lock_guard<std::mutex> lock(state().mutex);
    Entry* e = nullptr;
    if (auto refused = place_function(r, detour, o, internal, e)) return refused;
    // Publish *original before linking: from then on another thread can be running the
    // detour, and the detour calls through *original.
    *original = e->exposed;
    link(e);
    *out = e->handle;
    log("hook " + describe(*e) + "; chain: " + chain_text(*state().sites.at(e->target)));
    if (!internal) cdal_session_hook_placed(mod_module(detour, r.caller).c_str(), e->owner);
    return CDAL_OK;
}

// As place_function, for a mid hook. With a group its callbacks run while the group's flag is on, otherwise
// from link() on. Caller holds the mutex.
cdal_result place_mid(const Request& r, cdal_mid_fn fn, void* user, const cdal_hook_options* o, bool internal,
                      std::atomic<bool>* group_flag, Entry*& out) {
    auto refuse = [&](cdal_result code, const std::string& why) {
        log(std::string("refused mid hook at ") + where(r.target) + " for " + o->owner + ": " + why);
        if (!internal) cdal_session_hook_refused(mod_module(reinterpret_cast<const void*>(fn), r.caller).c_str(), o->owner);
        return fail(code, why);
    };
    cdal::adapters::RegProjection proj{};
    if (r.adapted) {
        std::string err;
        if (!cdal::adapters::build_mid_projection(r.adapter, proj, err)) return refuse(CDAL_E_HOOK_FAILED, err);
    }
    Site* site = nullptr;
    const cdal_result got = get_site(CDAL_HOOK_MID, r, o->owner, site);
    publish_hooked_bytes();
    if (got) return refuse(got, cdal_last_error());
    Entry* e = new_entry(CDAL_HOOK_MID, r, o);
    e->fn = fn;
    e->user = user;
    const auto again = group_flag ? site->retired_mids.end()
                                  : std::find_if(site->retired_mids.begin(), site->retired_mids.end(), [&](const RetiredMid& m) {
        return m.fn == fn && m.user == user && m.owner == e->owner && m.id == r.id && m.proj == proj;
    });
    if (again != site->retired_mids.end()) {
        e->live = again->live;
        e->lost = again->lost;
        e->probe = again->probe;
        e->live->store(true, std::memory_order_release);
        site->retired_mids.erase(again);
    } else {
        e->live = group_flag ? group_flag : &state().live_flags.emplace_back(true);
        if (r.adapted) e->lost = &state().live_flags.emplace_back(false);
    }
    e->adapted = r.adapted;
    e->adapter_kind = r.adapter.kind;
    e->target_name = r.target_name;
    e->mid_proj = proj;
    e->foreign = site->foreign;
    out = e;
    return CDAL_OK;
}

cdal_result hook_mid(const Request& r, cdal_mid_fn fn, void* user, const cdal_hook_options* o, cdal_hook_handle* out,
                     bool internal = false) {
    if (auto e = check_options(o, out)) return e;
    if (!fn) return fail(CDAL_E_ARGS, "fn is required");
    std::lock_guard<std::mutex> lock(state().mutex);
    Entry* e = nullptr;
    if (auto refused = place_mid(r, fn, user, o, internal, nullptr, e)) return refused;
    link(e);
    *out = e->handle;
    log("hook " + describe(*e) + "; chain: " + chain_text(*state().sites.at(e->target)));
    if (!internal) cdal_session_hook_placed(mod_module(reinterpret_cast<const void*>(fn), r.caller).c_str(), e->owner);
    return CDAL_OK;
}

#ifdef _WIN32
bool writable(const std::uint8_t* p, std::size_t n) {
    constexpr DWORD kWrite = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    for (const std::uint8_t* q = p; q < p + n;) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!::VirtualQuery(q, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT || !(mbi.Protect & kWrite)) return false;
        q = static_cast<const std::uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
    }
    return true;
}
#endif

bool write_code(std::uintptr_t target, const std::uint8_t* bytes, std::size_t n) {
    bool ok = false;
    auto* p = reinterpret_cast<std::uint8_t*>(target);
    // On Windows trap_threads makes the bytes writable but not executable while it runs the copy, so a
    // thread that reaches them waits instead of running half-written code. safetyhook::unprotect() would
    // make them executable again, so it is only the fallback for when the trap couldn't change them.
    safetyhook::trap_threads(p, p, n, [&] {
#ifdef _WIN32
        if (writable(p, n)) {
            std::memcpy(p, bytes, n);
            ok = true;
            return;
        }
#endif
        if (auto unprotect = safetyhook::unprotect(p, n)) {
            std::memcpy(p, bytes, n);
            ok = true;
        }
    });
#ifdef _WIN32
    if (ok) ::FlushInstructionCache(::GetCurrentProcess(), p, n);
#endif
    return ok;
}

cdal_result refuse_patch(const Request& r, const cdal_hook_options* o, cdal_result code, const std::string& why) {
    log(std::string("refused patch at ") + where(r.target) + " for " + o->owner + ": " + why);
    cdal_session_hook_refused(mod_module(nullptr, r.caller).c_str(), o->owner);
    return fail(code, why);
}

// Reserves a patch's bytes and remembers the game's; apply_patch() writes. Caller holds the mutex.
cdal_result place_patch(const Request& r, const void* bytes, std::size_t size, const cdal_hook_options* o, Entry*& out) {
    if (const Site* s = overlapping_site(r.target, size))
        return refuse_patch(r, o, CDAL_E_CONFLICT, "overlaps the " + conflict_text(*s));
    if (const Entry* p = overlapping_patch(r.target, size))
        return refuse_patch(r, o, CDAL_E_CONFLICT, "overlaps a patch at " + where(p->target) + " by " + p->owner);
    if (!readable(r.target, size)) return refuse_patch(r, o, CDAL_E_HOOK_FAILED, "target is not readable");
    Entry* e = new_entry(CDAL_HOOK_PATCH, r, o);
    e->original = bytes_at(r.target, size);
    e->bytes.assign(static_cast<const std::uint8_t*>(bytes), static_cast<const std::uint8_t*>(bytes) + size);
    out = e;
    return CDAL_OK;
}

bool apply_patch(Entry& e) {
    if (!e.applied) e.applied = write_code(e.target, e.bytes.data(), e.bytes.size());
    return e.applied;
}

// Puts the game's bytes back, but only over CDAL's own: a later writer is left alone. False if they could
// not be written; the patch is then still in place.
bool revert_patch(Entry& e) {
    if (!e.applied) return true;
    if (!readable(e.target, e.bytes.size()) || bytes_at(e.target, e.bytes.size()) != e.bytes)
        log("note: patch at " + where(e.target) + " by " + e.owner + " was overwritten or unmapped; left as is");
    else if (!write_code(e.target, e.original.data(), e.original.size()))
        return false;
    e.applied = false;
    return true;
}

void log_patch(const Entry& e) { log("patch " + describe(e) + " (" + std::to_string(e.bytes.size()) + " bytes)"); }

cdal_result patch(const Request& r, const void* bytes, std::size_t size, const cdal_hook_options* o,
                  cdal_hook_handle* out) {
    if (auto e = check_options(o, out)) return e;
    if (!bytes || !size) return fail(CDAL_E_ARGS, "bytes and size are required");
    std::lock_guard<std::mutex> lock(state().mutex);
    Entry* e = nullptr;
    if (auto refused = place_patch(r, bytes, size, o, e)) return refused;
    if (!apply_patch(*e)) {
        discard(e);
        return refuse_patch(r, o, CDAL_E_HOOK_FAILED, "could not make the target writable");
    }
    publish_hooked_bytes();
    *out = e->handle;
    log_patch(*e);
    cdal_session_hook_placed(mod_module(nullptr, r.caller).c_str(), e->owner);
    pin_module();
    arm_crash_notes();
    return CDAL_OK;
}

bool is_function(cdal::Kind k) { return k == cdal::Kind::Function; }
bool is_code(cdal::Kind k) { return k == cdal::Kind::Function || k == cdal::Kind::Code; }
bool is_patchable(cdal::Kind k) { return cdal::is_address(k); }

// An id that can't be hooked (unknown, unresolved on this build, wrong kind) goes to hooks.log too,
// so a mod that lost a feature after a patch leaves a trace there.
cdal_result refuse_id(cdal_result code, const char* what, std::uint32_t id, const cdal_hook_options* o,
                      std::uintptr_t caller) {
    const std::string why = cdal_last_error();
    const bool has_owner = o && o->struct_size >= offsetof(cdal_hook_options, owner) + sizeof(o->owner) &&
                           o->owner && *o->owner;
    std::lock_guard<std::mutex> lock(state().mutex);
    log(std::string("refused ") + what + " on id " + std::to_string(id) + " for " +
        (has_owner ? o->owner : "(no owner)") + ": " + why);
    cdal_session_hook_refused(mod_module(nullptr, caller).c_str(), has_owner ? o->owner : "");
    return code;
}

// ---------------------------------------------------------------------------
// Groups (hooks API 4)
// ---------------------------------------------------------------------------
constexpr unsigned kLoggedSwitches = 20;

// The log lines read "group <title>: ..." and "refused group <title>: ..."; CDAL Companion takes the owner
// from them (studio/core/src/hookslog.rs).
std::string group_title(const Group& g) { return "\"" + std::string(g.name) + "\" for " + g.owner; }

// Writes the patches of a group that are not in the game, all or none. A place whose bytes are no longer
// the ones CDAL read there is not written over. Returns "" or why not. Caller holds the mutex.
std::string apply_patches(Group& g) {
    std::vector<Entry*> todo;
    for (auto* e : g.entries)
        if (e->kind == CDAL_HOOK_PATCH && !e->applied) todo.push_back(e);
    for (const auto* e : todo)
        if (!readable(e->target, e->original.size()) || bytes_at(e->target, e->original.size()) != e->original)
            return "something else changed the bytes at " + where(e->target) + " while the patch was off";
    for (std::size_t i = 0; i < todo.size(); ++i) {
        if (apply_patch(*todo[i])) continue;
        while (i-- > 0)
            if (!revert_patch(*todo[i])) log("note: the patch at " + where(todo[i]->target) + " could not be taken back");
        return "could not make the patch target writable";
    }
    return {};
}

// The other way round, last patch first. Returns "" or why not, with the patches back in the game.
std::string revert_patches(Group& g) {
    std::vector<Entry*> undone;
    for (auto it = g.entries.rbegin(); it != g.entries.rend(); ++it) {
        Entry* e = *it;
        if (e->kind != CDAL_HOOK_PATCH || !e->applied) continue;
        if (revert_patch(*e)) {
            undone.push_back(e);
            continue;
        }
        const std::string why = "could not write the original bytes back at " + where(e->target);
        for (auto* u : undone)
            if (bytes_at(u->target, u->original.size()) == u->original && !apply_patch(*u))
                log("note: the patch at " + where(u->target) + " could not be put back");
        return why;
    }
    return {};
}

// Patches go in before the hooks start and come out after they stop, so a hook never runs without the patch
// it belongs to. On failure the group stays as it was. Caller holds the mutex.
std::string switch_group(Group& g, bool on) {
    if (g.on() == on) return {};
    if (!on) g.block->on()->store(false);
    std::string why = on ? apply_patches(g) : revert_patches(g);
    g.block->on()->store(why.empty() ? on : !on);
    if (std::any_of(g.entries.begin(), g.entries.end(), [](const Entry* e) { return e->kind == CDAL_HOOK_PATCH; }))
        publish_hooked_bytes();
    return why;
}

struct GroupRequest {
    Request r;
    cdal_hook_item item{};
    cdal_hook_options options{};
};

// Turns the mod's list into requests. No lock held; nothing is placed yet. Returns the failed item's error.
cdal_result read_items(const cdal_hook_group_options& o, const cdal_hook_item* items, std::uint32_t count,
                       std::uintptr_t caller, std::vector<GroupRequest>& out) {
    const auto stride = items->struct_size;
    if (stride < sizeof(cdal_hook_item)) return fail(CDAL_E_ARGS, "items[0].struct_size not set");
    std::set<void**> originals;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto bad = [&](const std::string& why) {
            return fail(CDAL_E_ARGS, "item " + std::to_string(i + 1) + " of " + std::to_string(count) + ": " + why);
        };
        GroupRequest q;
        const auto* raw = reinterpret_cast<const std::uint8_t*>(items) + std::size_t{i} * stride;
        const auto kind = cdal::detail::load<std::uint32_t>(raw + offsetof(cdal_hook_item, kind));
        if (kind < CDAL_HOOK_FUNCTION || kind > CDAL_HOOK_PATCH) return bad("unknown kind");  // before it is an enum
        std::memcpy(&q.item, raw, sizeof q.item);
        const auto& it = q.item;
        if (it.struct_size != stride) return bad("struct_size differs from the first item's");
        if ((it.id != 0) == (it.target != 0)) return bad("set id or target, one of them");
        if (it.offset && (it.kind != CDAL_HOOK_PATCH || !it.id)) return bad("offset is only for a patch by id");
        if (it.kind == CDAL_HOOK_FUNCTION) {
            if (!it.detour || !it.original) return bad("detour and original are required");
            if (!originals.insert(it.original).second) return bad("two hooks share one original");
        } else if (it.kind == CDAL_HOOK_MID) {
            if (!it.fn) return bad("fn is required");
        } else if (!it.bytes || !it.size) {
            return bad("bytes and size are required");
        }
        q.options.struct_size = sizeof q.options;
        q.options.owner = o.owner;
        q.options.priority = it.priority;
        out.push_back(q);
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& q = out[i];
        const bool is_patch = q.item.kind == CDAL_HOOK_PATCH;
        q.r.caller = caller;
        cdal_result e = CDAL_OK;
        if (q.item.id) {
            const char* what = is_patch ? "patch" : q.item.kind == CDAL_HOOK_MID ? "mid hook" : "function hook";
            e = resolve_id(q.item.id, is_patch ? is_patchable : q.item.kind == CDAL_HOOK_MID ? is_code : is_function, what, q.r);
            if (e) refuse_id(e, what, q.item.id, &q.options, caller);
            else q.r.target += static_cast<std::uintptr_t>(q.item.offset);
        } else {
            q.r.target = q.item.target;
            cdal::adapters::ThunkLookup tl;
            if (!is_patch) enrich_from_thunk(q.r.target, q.r);
            else if (cdal::adapters::lookup_call_thunk(q.r.target, tl))
                e = fail(CDAL_E_HOOK_FAILED, "cannot patch an adapted ID");
        }
        if (e) return fail(e, std::string(cdal_last_error()) + " (item " + std::to_string(i + 1) + " of " +
                                  std::to_string(count) + "; none installed)");
    }
    return CDAL_OK;
}

// Forgets a group that is switched off. Caller holds the mutex.
void drop_group(Group& g) {
    for (auto it = g.entries.rbegin(); it != g.entries.rend(); ++it) discard(*it);
    g.entries.clear();
    state().groups.erase(g.handle);
}

cdal_result install_group(const cdal_hook_group_options& o, const std::vector<GroupRequest>& items, cdal_hook_group* out) {
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    std::string err;
    std::unique_ptr<SwitchBlock> block = SwitchBlock::make(
        static_cast<std::size_t>(std::count_if(items.begin(), items.end(), [](const GroupRequest& q) {
            return q.item.kind == CDAL_HOOK_FUNCTION;
        })), &err);
    if (!block) return fail(CDAL_E_HOOK_FAILED, err);
    auto owned = std::make_unique<Group>();
    Group& g = *owned;
    g.handle = st.next_group++;
    g.owner = intern(o.owner);
    g.name = intern(o.name);
    g.block = block.get();
    g.entries.reserve(items.size());
    st.groups.emplace(g.handle, std::move(owned));
    struct Undo {  // on every way out but success, exceptions included
        Group* g;
        ~Undo() {
            if (!g) return;
            try {
                g->block->on()->store(false);
                (void)revert_patches(*g);
                drop_group(*g);
            } catch (...) {  // out of memory: what is left is switched off
            }
        }
    } undo{&g};

    // 1. Everything that can fail: sites, stubs and conflicts. The game doesn't reach the mod's code yet.
    std::size_t switches = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& q = items[i];
        Entry* e = nullptr;
        cdal_result refused = CDAL_OK;
        if (q.item.kind == CDAL_HOOK_FUNCTION)
            refused = place_function(q.r, q.item.detour, &q.options, false, e);
        else if (q.item.kind == CDAL_HOOK_MID)
            refused = place_mid(q.r, q.item.fn, q.item.user, &q.options, false, block->on(), e);
        else
            refused = place_patch(q.r, q.item.bytes, q.item.size, &q.options, e);
        if (refused) {
            std::string why = cdal_last_error();  // copy: where() may touch the error slot
            if (*q.r.name) why = std::string(q.r.name) + ": " + why;
            why += " (item " + std::to_string(i + 1) + " of " + std::to_string(items.size()) + "; none installed)";
            log("refused group " + group_title(g) + ": " + why);
            return fail(refused, why);
        }
        e->group = &g;
        g.entries.push_back(e);  // reserved: can't throw between placing and remembering
        if (e->kind == CDAL_HOOK_FUNCTION) e->gated = block->write(switches++, e->detour, e->next.entry());
    }
    const bool on = !(o.flags & CDAL_HOOK_GROUP_START_OFF);
    if (on) {
        if (const std::string why = apply_patches(g); !why.empty()) {
            log("refused group " + group_title(g) + ": " + why);
            return fail(CDAL_E_HOOK_FAILED, why + " (none installed)");
        }
    }
    // 2. Into the chains, still switched off. From here a thread may be in a switch, so the block stays.
    static auto* keep = new std::deque<std::unique_ptr<SwitchBlock>>;
    keep->push_back(std::move(block));
    for (std::size_t i = 0; i < items.size(); ++i) {
        Entry* e = g.entries[i];
        // Written before link(), as in hook_function(). Not when it already holds this stub (the feature was
        // removed and installed again): a detour of the removed group may be reading it.
        if (e->kind == CDAL_HOOK_FUNCTION && *items[i].item.original != e->exposed) *items[i].item.original = e->exposed;
        if (e->kind != CDAL_HOOK_PATCH) link(e);
    }
    // 3. All of them at once.
    if (on) g.block->on()->store(true);
    undo.g = nullptr;
    *out = g.handle;
    publish_hooked_bytes();
    for (const auto* e : g.entries) {
        if (e->kind == CDAL_HOOK_PATCH) log_patch(*e);
        else log("hook " + describe(*e) + "; chain: " + chain_text(*st.sites.at(e->target)));
        cdal_session_hook_placed(mod_module(code_of(*e), e->caller).c_str(), e->owner);
    }
    log("group " + group_title(g) + ": installed (" + std::to_string(g.entries.size()) + " hooks and patches), " +
        (on ? "on" : "off"));
    pin_module();
    arm_crash_notes();
    return CDAL_OK;
}

Group* find_group(cdal_hook_group handle) {
    const auto it = state().groups.find(handle);
    return it == state().groups.end() ? nullptr : it->second.get();
}

// ---------------------------------------------------------------------------
// Crash notes. Once a mod hooks or patches through CDAL, an unhandled exception
// writes CDAL/crash-<time>-<pid>.txt: where it crashed, the mods on the crashed
// thread's stack and every hook and patch, with the likely suspects marked. Then
// the previous handler (the game's crash reporter) runs as before. The writer
// avoids the heap and the hook lock (try_lock only), since the crash may have
// happened inside either. A file CDAL/crash-notes.off switches this off.
// MSVC only: the writer is guarded by __try, which other compilers lack.
// ---------------------------------------------------------------------------
#if defined(_WIN32) && defined(_MSC_VER)
constexpr std::size_t kKeepNotes = 5;
constexpr int kTimelineInNote = 30;
wchar_t g_note_dir[MAX_PATH];
wchar_t g_windows_dir[MAX_PATH];
std::size_t g_windows_dir_len = 0;
std::uintptr_t g_image_base = 0;
std::size_t g_image_size = 0;
char g_build[64];
char g_cdal_sha12[16] = "";
char g_bsx_tag[48] = "none";
constexpr int kMaxRearms = 3;
// What CDAL's filter replaced each time it went on top, oldest first. A handler CDAL went on top
// of passes a crash on to what it replaced, which may be CDAL again: the n-th visit of one crash
// goes to the handler CDAL replaced n-th from last, so every crash handler in between still runs.
std::array<std::atomic<LPTOP_LEVEL_EXCEPTION_FILTER>, 1 + kMaxRearms> g_replaced{};
std::atomic<int> g_replaced_count{0};
thread_local int t_filter_depth = 0;
std::atomic<bool> g_note_written{false};
std::atomic<bool> g_note_claiming{false};
std::atomic<bool> g_notes_on{false};
HANDLE g_rearm_wait = nullptr;

struct CrashSymbol {
    std::uint64_t rva = 0;
    std::uint32_t id = 0;
    std::uint8_t kind = 0;
    char name[96]{};
};
constexpr std::size_t kCrashSymbolsMax = 8192;
CrashSymbol g_crash_symbols[kCrashSymbolsMax]{};
std::atomic<std::size_t> g_crash_symbol_count{0};

bool symbolicate_rva(std::uint64_t rva, std::uint32_t& out_id, const char*& out_name, std::uint64_t& out_off) {
    const std::size_t n = g_crash_symbol_count.load(std::memory_order_acquire);
    if (!n) return false;
    std::size_t lo = 0;
    std::size_t hi = n;
    while (lo < hi) {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (g_crash_symbols[mid].rva <= rva) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return false;
    const auto& sym = g_crash_symbols[lo - 1];
    const std::uint64_t off = rva - sym.rva;
    if (off >= 0x10000) return false;
    out_id = sym.id;
    out_name = sym.name;
    out_off = off;
    return true;
}

// Static scratch line buffer so NoteFile uses negligible stack even on stack overflow crashes.
char g_note_line_buf[1024];

class NoteFile {
public:
    explicit NoteFile(HANDLE h) : h_(h) {}
    void line(const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        int n = _vsnprintf_s(g_note_line_buf, sizeof g_note_line_buf - 2, _TRUNCATE, fmt, ap);
        va_end(ap);
        if (n < 0) n = static_cast<int>(std::strlen(g_note_line_buf));
        g_note_line_buf[n++] = '\r';
        g_note_line_buf[n++] = '\n';
        DWORD done = 0;
        ::WriteFile(h_, g_note_line_buf, static_cast<DWORD>(n), &done, nullptr);
    }

private:
    HANDLE h_;
};

struct ModuleRef {
    HMODULE mod = nullptr;
    std::uintptr_t end = 0;
    char name[MAX_PATH] = "";
    bool system = false;
};

struct CrashModSnapshot {
    HMODULE mod = nullptr;
    std::uintptr_t base = 0;
    std::uintptr_t end = 0;
    char name[MAX_PATH] = "";
    bool system = false;
};
constexpr int kCrashMods = 512;
CrashModSnapshot g_crash_mods[kCrashMods]{};
int g_ncrash_mods = 0;
HMODULE g_crash_mod_handles[kCrashMods]{};

void utf8_filename_safe(const wchar_t* file, char* out, std::size_t cap) {
    if (!cap) return;
    std::memset(out, 0, cap);
    if (!file) return;
    if (::WideCharToMultiByte(CP_UTF8, 0, file, -1, out, static_cast<int>(cap - 1), nullptr, nullptr) <= 0) {
        std::size_t j = 0;
        for (; file[j] && j + 1 < cap; ++j)
            out[j] = (file[j] >= 0x20 && file[j] < 0x7F) ? static_cast<char>(file[j]) : '?';
        out[j] = '\0';
    }
    out[cap - 1] = '\0';
}

// PEB-only module snapshot for write_note() so crash notes never acquire LdrpLoaderLock.
void refresh_crash_modules() {
    g_ncrash_mods = 0;
    const HANDLE self = ::GetCurrentProcess();
    DWORD bytes = 0;
    if (!::K32EnumProcessModules(self, g_crash_mod_handles, sizeof g_crash_mod_handles, &bytes)) return;
    int n = static_cast<int>(bytes / sizeof(HMODULE));
    if (n > kCrashMods) n = kCrashMods;
    for (int i = 0; i < n; ++i) {
        MODULEINFO mi{};
        wchar_t path[MAX_PATH];
        if (!::K32GetModuleInformation(self, g_crash_mod_handles[i], &mi, sizeof mi)) continue;
        const DWORD len = ::K32GetModuleFileNameExW(self, g_crash_mod_handles[i], path, MAX_PATH);
        if (!len || len >= MAX_PATH) continue;
        CrashModSnapshot& m = g_crash_mods[g_ncrash_mods++];
        m.mod = g_crash_mod_handles[i];
        m.base = reinterpret_cast<std::uintptr_t>(mi.lpBaseOfDll);
        m.end = m.base + mi.SizeOfImage;
        m.system = g_windows_dir_len && len > g_windows_dir_len &&
                   (path[g_windows_dir_len] == L'\\' || path[g_windows_dir_len] == L'/') &&
                   _wcsnicmp(path, g_windows_dir, g_windows_dir_len) == 0;
        const wchar_t* file = path;
        for (const wchar_t* p = path; *p; ++p)
            if (*p == L'\\' || *p == L'/') file = p + 1;
        utf8_filename_safe(file, m.name, sizeof m.name);
    }
}

bool crash_module_at(std::uintptr_t a, ModuleRef& out) {
    out = ModuleRef{};
    if (a < 0x10000) return false;
    for (int i = 0; i < g_ncrash_mods; ++i) {
        const CrashModSnapshot& m = g_crash_mods[i];
        if (a >= m.base && a < m.end) {
            out.mod = m.mod;
            out.end = m.end;
            out.system = m.system;
            strcpy_s(out.name, m.name);
            return true;
        }
    }
    return false;
}

// Used outside the crash filter (e.g. rearm_thread).
bool module_at(std::uintptr_t a, ModuleRef& out) {
    out = ModuleRef{};
    if (a < 0x10000) return false;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(a), &out.mod))
        return false;
    wchar_t path[MAX_PATH];
    const DWORD n = ::GetModuleFileNameW(out.mod, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return true;
    out.system = g_windows_dir_len && n > g_windows_dir_len &&
                 (path[g_windows_dir_len] == L'\\' || path[g_windows_dir_len] == L'/') &&
                 _wcsnicmp(path, g_windows_dir, g_windows_dir_len) == 0;
    const wchar_t* file = path;
    for (const wchar_t* p = path; *p; ++p)
        if (*p == L'\\' || *p == L'/') file = p + 1;
    utf8_filename_safe(file, out.name, MAX_PATH);
    return true;
}

// "exe+0x1A61160", "Mod.asi+0x2340" or a bare address (uses crash PEB snapshot only).
void crash_place(std::uintptr_t a, char* out, std::size_t n) {
    if (g_image_base && a >= g_image_base && a < g_image_base + g_image_size) {
        _snprintf_s(out, n, _TRUNCATE, "exe+0x%llX", static_cast<unsigned long long>(a - g_image_base));
        return;
    }
    ModuleRef m;
    if (crash_module_at(a, m) && *m.name)
        _snprintf_s(out, n, _TRUNCATE, "%s+0x%llX", m.name,
                    static_cast<unsigned long long>(a - reinterpret_cast<std::uintptr_t>(m.mod)));
    else if (cdal::hookstats::owns(a))
        _snprintf_s(out, n, _TRUNCATE, "0x%llX (CDAL's hook timing)", static_cast<unsigned long long>(a));
    else
        _snprintf_s(out, n, _TRUNCATE, "0x%llX (not in any module)", static_cast<unsigned long long>(a));
}

bool module_pe_fingerprint(HMODULE mod, std::uint32_t& out_ts, std::uint32_t& out_size) {
    out_ts = 0;
    out_size = 0;
    if (!mod) return false;
    const auto base = reinterpret_cast<std::uintptr_t>(mod);
    if (!readable(base, sizeof(IMAGE_DOS_HEADER))) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0x4000) return false;
    const auto nt_addr = base + static_cast<std::uintptr_t>(dos->e_lfanew);
    if (!readable(nt_addr, sizeof(IMAGE_NT_HEADERS64))) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(nt_addr);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    out_ts = nt->FileHeader.TimeDateStamp;
    out_size = nt->OptionalHeader.SizeOfImage;
    return true;
}

const char* exception_name(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION: return "access violation";
        case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
        case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
        case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
        case EXCEPTION_INT_DIVIDE_BY_ZERO: return "integer divide by zero";
        case EXCEPTION_IN_PAGE_ERROR: return "in-page error";
        case EXCEPTION_BREAKPOINT: return "breakpoint";
        case 0xE06D7363: return "C++ exception not caught";
        default: return "exception";
    }
}

struct StackModule {
    HMODULE mod;
    char name[MAX_PATH];
    int hits;
};

struct CrashGameFrame {
    std::uint64_t rva = 0;
    std::uint32_t id = 0;
    const char* name = nullptr;
    std::uint64_t off = 0;
};

// Static buffers for write_note() so EXCEPTION_STACK_OVERFLOW stays minimal on the crashing thread's stack.
wchar_t g_crash_path[MAX_PATH + 64]{};
char g_crash_at[MAX_PATH + 32]{};
char g_crash_sig_at[MAX_PATH + 32]{};
char g_crash_where[MAX_PATH + 32]{};
StackModule g_crash_stack[24]{};
CrashGameFrame g_crash_game_frames[12]{};

void write_note(EXCEPTION_POINTERS* ep) {
    refresh_crash_modules();
    SYSTEMTIME t;
    ::GetLocalTime(&t);
    _snwprintf_s(g_crash_path, _countof(g_crash_path), _TRUNCATE, L"%ls\\crash-%04u%02u%02u-%02u%02u%02u-%lu.txt", g_note_dir, t.wYear,
                 t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, ::GetCurrentProcessId());
    HANDLE h = ::CreateFileW(g_crash_path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    NoteFile f(h);
    const EXCEPTION_RECORD& er = *ep->ExceptionRecord;
    const CONTEXT& ctx = *ep->ContextRecord;
    const auto rip = static_cast<std::uintptr_t>(ctx.Rip);
    crash_place(rip, g_crash_at, sizeof g_crash_at);
    ModuleRef crash_mod;
    crash_module_at(rip, crash_mod);

    f.line("CDAL crash note");
    f.line("Written %04u-%02u-%02u %02u:%02u:%02u by cdal.dll %s on game build %s, just before the game's own crash handler ran.",
           t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, CDAL_VERSION_STRING, g_build);
    f.line("It lists what CDAL knows: it can point at suspects, not prove who caused the crash. Attach it to bug reports.");
    f.line("");
    f.line("Crash: %s (0x%08lX) at %s", exception_name(er.ExceptionCode), er.ExceptionCode, g_crash_at);
    if (er.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er.NumberParameters >= 2) {
        const auto op = er.ExceptionInformation[0];
        f.line("  %s address 0x%llX", op == 0 ? "reading" : op == 1 ? "writing" : "executing",
               static_cast<unsigned long long>(er.ExceptionInformation[1]));
    }
    const char* ad_sym = (!crash_mod.mod) ? cdal::adapters::symbolicate_pc(rip) : nullptr;
    f.line("  in: %s%s", ad_sym ? "CDAL contract adapter: "
                       : !crash_mod.mod ? "memory outside every module (often a hook trampoline or JIT code)"
                       : reinterpret_cast<std::uintptr_t>(crash_mod.mod) == g_image_base ? "the game"
                       : crash_mod.name,
           ad_sym ? ad_sym : "");
    f.line("  thread %lu, rsp 0x%llX", ::GetCurrentThreadId(), static_cast<unsigned long long>(ctx.Rsp));
    if (const char* ctx_str = cdal_runtime_crash_context(); ctx_str && *ctx_str) {
        f.line("  active crash context: %s", ctx_str);
    }
    if (g_image_base && rip >= g_image_base && rip < g_image_base + g_image_size) {
        std::uint32_t sym_id = 0;
        const char* sym_name = nullptr;
        std::uint64_t sym_off = 0;
        if (symbolicate_rva(static_cast<std::uint64_t>(rip - g_image_base), sym_id, sym_name, sym_off)) {
            f.line("  nearest CDAL ID: #%u %s+0x%llX", sym_id, sym_name, static_cast<unsigned long long>(sym_off));
        }
    }
    char pe_part[32] = "";
    if (g_image_base && rip >= g_image_base && rip < g_image_base + g_image_size) {
        _snprintf_s(g_crash_sig_at, sizeof g_crash_sig_at, _TRUNCATE, "exe+0x%llX", static_cast<unsigned long long>(rip - g_image_base));
    } else if (crash_mod.mod && *crash_mod.name) {
        _snprintf_s(g_crash_sig_at, sizeof g_crash_sig_at, _TRUNCATE, "%s+0x%llX", crash_mod.name,
                    static_cast<unsigned long long>(rip - reinterpret_cast<std::uintptr_t>(crash_mod.mod)));
        std::uint32_t mod_ts = 0, mod_size = 0;
        if (module_pe_fingerprint(crash_mod.mod, mod_ts, mod_size)) {
            _snprintf_s(pe_part, sizeof pe_part, _TRUNCATE, " pe=%08X:%08X", mod_ts, mod_size);
        }
    } else {
        _snprintf_s(g_crash_sig_at, sizeof g_crash_sig_at, _TRUNCATE, "outside");
    }
    f.line("Signature: build=%s cdal=%s%s%s bsx=%s exc=0x%08lX at=%s%s", *g_build ? g_build : "unknown",
           CDAL_VERSION_STRING, *g_cdal_sha12 ? "/" : "", g_cdal_sha12, *g_bsx_tag ? g_bsx_tag : "none",
           er.ExceptionCode, g_crash_sig_at, pe_part);

    // Modules with return addresses on the crashed thread's stack, game and Windows left out.
    // The crashing module comes first: it is the innermost frame, which is no return address.
    std::memset(g_crash_stack, 0, sizeof g_crash_stack);
    int nstack = 0;
    std::memset(g_crash_game_frames, 0, sizeof g_crash_game_frames);
    int ngame = 0;
    if (crash_mod.mod && !crash_mod.system && reinterpret_cast<std::uintptr_t>(crash_mod.mod) != g_image_base) {
        g_crash_stack[0].mod = crash_mod.mod;
        strcpy_s(g_crash_stack[0].name, crash_mod.name);
        g_crash_stack[0].hits = 0;
        nstack = 1;
    }
    const auto* tib = reinterpret_cast<const NT_TIB*>(::NtCurrentTeb());
    std::uintptr_t lo = static_cast<std::uintptr_t>(ctx.Rsp) & ~std::uintptr_t{7};
    std::uintptr_t hi = reinterpret_cast<std::uintptr_t>(tib->StackBase);
    if (hi <= lo || hi - lo > 64 * 1024) hi = lo + 64 * 1024;
    for (std::uintptr_t p = lo; p + 8 <= hi; p += 8) {
        if ((p == lo || (p & 0xFFF) == 0) && !readable(p, (p | 0xFFF) + 1 - p)) break;
        const auto v = *reinterpret_cast<const std::uintptr_t*>(p);
        if (g_image_base && v >= g_image_base && v < g_image_base + g_image_size) {
            if (ngame < static_cast<int>(_countof(g_crash_game_frames))) {
                const auto rva = static_cast<std::uint64_t>(v - g_image_base);
                bool seen = false;
                for (int gi = 0; gi < ngame; ++gi) {
                    if (g_crash_game_frames[gi].rva == rva) { seen = true; break; }
                }
                if (!seen) {
                    std::uint32_t sym_id = 0;
                    const char* sym_name = nullptr;
                    std::uint64_t sym_off = 0;
                    if (symbolicate_rva(rva, sym_id, sym_name, sym_off)) {
                        g_crash_game_frames[ngame++] = {rva, sym_id, sym_name, sym_off};
                    }
                }
            }
            continue;
        }
        ModuleRef m;
        if (!crash_module_at(v, m) || m.system) continue;
        int i = 0;
        while (i < nstack && g_crash_stack[i].mod != m.mod) ++i;
        if (i == nstack) {
            if (nstack == static_cast<int>(_countof(g_crash_stack))) continue;
            g_crash_stack[i].mod = m.mod;
            strcpy_s(g_crash_stack[i].name, m.name);
            g_crash_stack[i].hits = 0;
            ++nstack;
        }
        ++g_crash_stack[i].hits;
    }
    auto on_stack = [&](HMODULE mod) {
        if (!mod) return false;
        if (mod == crash_mod.mod && reinterpret_cast<std::uintptr_t>(mod) != g_image_base) return true;
        for (int i = 0; i < nstack; ++i)
            if (g_crash_stack[i].mod == mod) return true;
        return false;
    };
    f.line("");
    f.line("Mods and other DLLs on the crashed thread's stack (nearest first, game and Windows left out):");
    if (!nstack) f.line("  none");
    for (int i = 0; i < nstack; ++i) {
        const char* crashed = g_crash_stack[i].mod == crash_mod.mod ? "crashed here, " : "";
        f.line("  %s (%s%d return address%s)", g_crash_stack[i].name, crashed, g_crash_stack[i].hits, g_crash_stack[i].hits == 1 ? "" : "es");
    }
    if (ngame > 0) {
        f.line("");
        f.line("Game addresses on the crashed stack (nearest CDAL IDs):");
        for (int i = 0; i < ngame; ++i) {
            f.line("  +0x%llX -> #%u %s+0x%llX",
                   static_cast<unsigned long long>(g_crash_game_frames[i].rva),
                   g_crash_game_frames[i].id, g_crash_game_frames[i].name,
                   static_cast<unsigned long long>(g_crash_game_frames[i].off));
        }
    }

    f.line("");
    f.line("Hooks and patches placed through CDAL ('<<' marks a suspect):");
    auto& st = state();
    std::unique_lock<std::mutex> lock(st.mutex, std::try_to_lock);
    if (!lock.owns_lock()) {
        f.line("  (the hook list was busy when the game crashed; see hooks.log)");
    } else {
        int lines = 0;
        for (const auto& [target, site] : st.sites) {
            if (++lines > 300) break;
            crash_place(target, g_crash_where, sizeof g_crash_where);
            const char* name = site->chain.empty() ? "" : site->chain.front()->name;
            const bool near_site = rip >= target && rip - target < 0x1000 && crash_mod.mod &&
                                   reinterpret_cast<std::uintptr_t>(crash_mod.mod) == g_image_base;
            f.line("  %s %s%s%s%s", kind_name(site->kind), g_crash_where, *name ? " (" : "", name, *name ? ")" : "");
            if (near_site)
                f.line("     << the crash is 0x%llX bytes after this hooked site", static_cast<unsigned long long>(rip - target));
            if (*site->foreign) f.line("     also hooked outside CDAL by %s", site->foreign);
            for (const auto* e : site->chain) {
                const auto code = reinterpret_cast<std::uintptr_t>(e->kind == CDAL_HOOK_MID ? reinterpret_cast<void*>(e->fn) : e->detour);
                ModuleRef m;
                const bool in_module = crash_module_at(code, m);
                if (!in_module) crash_module_at(e->caller, m);  // a thunk or broker: name who placed the hook
                f.line("     %s%s (priority %d, code %s%s)%s%s", e->owner, e->kind != site->kind ? ", mid hook" : "",
                       e->priority, in_module ? "in " : *m.name ? "outside any module, hooked from " : "outside any module",
                       m.name, off_text(*e), on_stack(m.mod) ? "  << on the crashed stack" : "");
            }
        }
        for (const auto& [handle, e] : st.entries) {
            if (e->kind != CDAL_HOOK_PATCH) continue;
            if (++lines > 300) break;
            crash_place(e->target, g_crash_where, sizeof g_crash_where);
            const bool near_patch = rip + 0x40 >= e->target && rip < e->target + e->bytes.size() + 0x40;
            f.line("  patch %s%s%s%s, %zu bytes, by %s%s%s", g_crash_where, *e->name ? " (" : "", e->name, *e->name ? ")" : "",
                   e->bytes.size(), e->owner, off_text(*e), near_patch ? "  << the crash is at or next to this patch" : "");
        }
        if (lines > 300) f.line("  ... more in hooks.log");
        lock.unlock();
    }

    f.line("");
    f.line("Features that are off (reported by mods, or a require() that failed):");
    if (!cdal_session_features_off([](void* ctx, const char* l) { static_cast<NoteFile*>(ctx)->line("  %s", l); }, &f))
        f.line("  none");

    struct DupCtx {
        NoteFile* f;
        bool header = false;
    } dup_ctx{&f, false};
    cdal_session_duplicates(
        [](void* ctx, const char* l) {
            auto* c = static_cast<DupCtx*>(ctx);
            if (!c->header) {
                c->header = true;
                c->f->line("");
                c->f->line("Duplicate loaded modules (remove one copy so its hooks do not run twice):");
            }
            c->f->line("  %s", l);
        },
        &dup_ctx);

    f.line("");
    f.line("Last lines of hooks.log, oldest first:");
    if (!cdal_session_timeline(kTimelineInNote, [](void* ctx, const char* l) { static_cast<NoteFile*>(ctx)->line("  %s", l); }, &f))
        f.line("  none");
    ::FlushFileBuffers(h);
    ::CloseHandle(h);
    g_note_written.store(true, std::memory_order_release);

    char name[64];
    _snprintf_s(name, _countof(name), _TRUNCATE, "crash-%04u%02u%02u-%02u%02u%02u-%lu.txt", t.wYear, t.wMonth, t.wDay,
                t.wHour, t.wMinute, t.wSecond, ::GetCurrentProcessId());
    cdal_session_note_written(name, "crashed");
}

void write_note_guarded(EXCEPTION_POINTERS* ep) {
    __try {
        write_note(ep);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

LONG WINAPI crash_filter(EXCEPTION_POINTERS* ep) {
    // Visit 0 writes the note and goes to the newest handler CDAL replaced; a handler that chains
    // back to CDAL makes the next visit, which goes one generation older. Past the oldest, stop.
    const int depth = t_filter_depth++;
    if (depth == 0 && !g_note_written.load(std::memory_order_acquire) && !g_note_claiming.exchange(true))
        write_note_guarded(ep);
    const int n = g_replaced_count.load();
    const LPTOP_LEVEL_EXCEPTION_FILTER next = depth < n ? g_replaced[n - 1 - depth].load() : nullptr;
    const LONG r = next ? next(ep) : EXCEPTION_CONTINUE_SEARCH;
    --t_filter_depth;
    return r;
}

// An exception that escaped a mid hook callback: do what Windows would have done had it
// been able to walk the stack, which is to call the unhandled-exception handler, then end
// the process with the original exception code instead of letting RtlDispatchException
// unwind into SafetyHook's stub without unwind data. A debugger sees it as unhandled.
LONG mid_crash_filter(EXCEPTION_POINTERS* ep) {
    if (!g_notes_on.load() || ::IsDebuggerPresent()) return EXCEPTION_CONTINUE_SEARCH;
    const LONG r = crash_filter(ep);
    return r == EXCEPTION_CONTINUE_EXECUTION ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_EXECUTE_HANDLER;
}

// "CrimsonDesert.exe" or "crashpad_handler.dll" for a handler address, for hooks.log.
std::string handler_owner(void* fn) {
    ModuleRef m;
    if (module_at(reinterpret_cast<std::uintptr_t>(fn), m) && *m.name) return m.name;
    return fn ? "code outside any module" : "nothing";
}

// The game's crash reporter may install its handler after CDAL: put CDAL back on top
// (chaining to it), at most 3 times in the first 10 minutes, and say so in hooks.log.
DWORD WINAPI rearm_thread(void*) {
    int rearms = 0;
    for (int i = 0; i < 120 && rearms < kMaxRearms; ++i) {
        if (g_rearm_wait) ::WaitForSingleObject(g_rearm_wait, 5000);
        else ::Sleep(5000);
        const auto prev = ::SetUnhandledExceptionFilter(&crash_filter);
        if (prev != &crash_filter) {
            g_replaced[1 + rearms].store(prev);
            g_replaced_count.store(2 + rearms);
            ++rearms;
            log("crash notes: put back on top of the crash handler from " +
                handler_owner(reinterpret_cast<void*>(prev)) + " (" + std::to_string(rearms) + " of " +
                std::to_string(kMaxRearms) + ")");
        }
    }
    if (rearms == kMaxRearms) log("crash notes: stopped re-arming; a crash outside a mid hook may write no note");
    return 0;
}

// Keeps the newest kKeepNotes notes. Runs at arm time, never in the filter.
void prune_notes(const std::filesystem::path& dir) {
    std::error_code ec;
    std::vector<std::filesystem::path> notes;
    // increment(ec), not a range-for: its ++ throws when the folder changes or can't be read on.
    for (auto it = std::filesystem::directory_iterator(dir, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const auto name = it->path().filename().wstring();
        if (name.rfind(L"crash-", 0) == 0 && it->path().extension() == L".txt") notes.push_back(it->path());
    }
    if (notes.size() < kKeepNotes) return;
    std::sort(notes.begin(), notes.end());  // names start with the date and time
    for (std::size_t i = 0; i + kKeepNotes - 1 < notes.size(); ++i) std::filesystem::remove(notes[i], ec);
}

// Caller holds the hook mutex.
void arm_crash_notes() {
    static bool armed = false;
    if (armed || process_exiting()) return;
    std::filesystem::path folder;
    {
        const auto lib = cdal_runtime_library();  // let go before log(): see RuntimeLibrary
        if (!lib || lib->directory().empty()) return;  // no CDAL folder yet: try again on the next hook
        folder = lib->directory();
        g_image_base = reinterpret_cast<std::uintptr_t>(lib->image().base());
        g_image_size = lib->image().size();
        strncpy_s(g_build, lib->build().c_str(), _TRUNCATE);
        std::size_t sym_count = 0;
        lib->for_each_known_address([&](std::uint32_t id, cdal::Kind kind, std::uint64_t rva, std::string_view name) {
            if (sym_count >= kCrashSymbolsMax) return;
            CrashSymbol& dst = g_crash_symbols[sym_count++];
            dst.rva = rva;
            dst.id = id;
            dst.kind = static_cast<std::uint8_t>(kind);
            const std::size_t n = (std::min)(name.size(), sizeof(dst.name) - 1);
            if (n) std::memcpy(dst.name, name.data(), n);
            dst.name[n] = '\0';
        });
        std::sort(g_crash_symbols, g_crash_symbols + sym_count, [](const CrashSymbol& a, const CrashSymbol& b) {
            if (a.rva != b.rva) return a.rva < b.rva;
            if (a.kind != b.kind) return a.kind > b.kind;  // Function (1) lands last so upper_bound-1 prefers it
            return a.id < b.id;
        });
        g_crash_symbol_count.store(sym_count, std::memory_order_release);
    }
    armed = true;
    std::error_code ec;
    if (std::filesystem::exists(folder / L"crash-notes.off", ec)) {
        log("crash notes off (crash-notes.off)");
        return;
    }
    const auto dir = folder.wstring();
    if (dir.size() >= _countof(g_note_dir)) return;
    wcscpy_s(g_note_dir, dir.c_str());
    const UINT n = ::GetWindowsDirectoryW(g_windows_dir, MAX_PATH);
    g_windows_dir_len = n && n < MAX_PATH ? n : 0;
    prune_notes(folder);
    const std::string self_sha = cdal_runs_self_sha12();
    strncpy_s(g_cdal_sha12, self_sha.c_str(), _TRUNCATE);
    const std::string bsx_tag = cdal_runs_bsx_tag(folder);
    strncpy_s(g_bsx_tag, bsx_tag.empty() ? "none" : bsx_tag.c_str(), _TRUNCATE);
    const auto prev = ::SetUnhandledExceptionFilter(&crash_filter);
    g_replaced[0].store(prev);
    g_replaced_count.store(1);
    g_notes_on = true;
    g_rearm_wait = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (HANDLE t = ::CreateThread(nullptr, 0, &rearm_thread, nullptr, 0, nullptr)) ::CloseHandle(t);
    log("crash notes on: a crash writes CDAL\\crash-<time>-<pid>.txt (create crash-notes.off here to switch off)");
}
#else
void arm_crash_notes() {}
#endif

// All 0 for a hook that was never measured. Caller holds the mutex.
cdal_hook_stats stats_of(const Entry& e) {
    cdal_hook_stats out{};
    if (!e.measured) return out;
    const double per_ns = cdal::hookstats::ticks_per_ns();
    const auto ns = [&](std::uint64_t ticks) { return static_cast<std::uint64_t>(static_cast<double>(ticks) / per_ns); };
    const auto& p = *e.probe;
    out.timed = p.timed;
    out.calls = p.calls.load(std::memory_order_relaxed);
    out.total_ns = p.timed ? ns(p.ticks.load(std::memory_order_relaxed)) : 0;
    out.longest_ns = p.timed ? ns(p.longest.load(std::memory_order_relaxed)) : 0;
    out.elapsed_ns = ns((p.until ? p.until : cdal::hookstats::now()) - p.since);
    return out;
}

}  // namespace

std::vector<CdalHookTimes> cdal_runtime_hook_times() {
    std::vector<CdalHookTimes> out;
    std::lock_guard<std::mutex> lock(state().mutex);
    for (const auto& [handle, e] : state().entries) {
        if (!e->measured) continue;
        out.push_back({handle, e->owner, *e->name ? std::string(e->name) : where(e->target), kind_name(e->kind),
                       stats_of(*e)});
    }
    return out;
}

bool cdal_runtime_hooks_try_lock() { return state().mutex.try_lock(); }
void cdal_runtime_hooks_unlock() { state().mutex.unlock(); }

int cdal_runtime_hooks_describe(CdalNameOf name_of, CdalCodeOnStack code_on_stack, void* names,
                                void (*emit)(void*, const char*), void* ctx) {
    char line[512];
    char at[160];
    int lines = 0;
    auto where_of = [&](std::uintptr_t a) {
        std::uintptr_t base = 0;
        bool on_stack = false;
        const char* m = name_of(names, a, &base, &on_stack);
        if (m) std::snprintf(at, sizeof at, "%s+0x%llX", m, static_cast<unsigned long long>(a - base));
        else std::snprintf(at, sizeof at, "0x%llX", static_cast<unsigned long long>(a));
    };
    for (const auto& [target, site] : state().sites) {
        if (++lines > 300) break;
        where_of(target);
        const char* id_name = site->chain.empty() ? "" : site->chain.front()->name;
        std::snprintf(line, sizeof line, "%s %s%s%s%s", kind_name(site->kind), at, *id_name ? " (" : "", id_name,
                      *id_name ? ")" : "");
        emit(ctx, line);
        if (*site->foreign) {
            std::snprintf(line, sizeof line, "   also hooked outside CDAL by %s", site->foreign);
            emit(ctx, line);
        }
        for (const auto* e : site->chain) {
            const auto code = reinterpret_cast<std::uintptr_t>(e->kind == CDAL_HOOK_MID ? reinterpret_cast<void*>(e->fn) : e->detour);
            std::uintptr_t base = 0;
            bool module_on_stack = false;
            const char* m = name_of(names, code, &base, &module_on_stack);
            // Marked only when the detour's own function is on the stack, not every hook of a module
            // that is (PF-026 follow-up: all 12 of a mod's hooks were marked). Code in no module has no
            // function table, so it is never marked; the stack's module list still names who placed it.
            const bool on_stack = m && code_on_stack(names, code);
            const char* placed_by = m ? nullptr : name_of(names, e->caller, &base, &module_on_stack);
            char where_code[96];
            if (m) std::snprintf(where_code, sizeof where_code, "code in %s", m);
            else if (placed_by) std::snprintf(where_code, sizeof where_code, "code in no module, placed from %s", placed_by);
            else std::snprintf(where_code, sizeof where_code, "code in no module");
            std::snprintf(line, sizeof line, "   %s%s (priority %d, %s)%s%s", e->owner, e->kind != site->kind ? ", mid hook" : "",
                          e->priority, where_code, off_text(*e), on_stack ? "  << on the stuck thread's stack" : "");
            emit(ctx, line);
        }
    }
    for (const auto& [handle, e] : state().entries) {
        if (e->kind != CDAL_HOOK_PATCH) continue;
        if (++lines > 300) break;
        where_of(e->target);
        std::snprintf(line, sizeof line, "patch %s%s%s%s, %zu bytes, by %s%s", at, *e->name ? " (" : "", e->name,
                      *e->name ? ")" : "", e->bytes.size(), e->owner, off_text(*e));
        emit(ctx, line);
    }
    if (lines > 300) emit(ctx, "... more in hooks.log");
    return lines;
}

int cdal_runtime_callbacks_running(void (*emit)(void*, unsigned long tid, const char* owner, std::uintptr_t site),
                                   void* ctx) {
    int n = 0;
    for (const auto& s : g_in_callback) {
        const std::uint64_t seq1 = s.seq.load(std::memory_order_acquire);
        if (seq1 & 1u) continue;
        const unsigned long tid = s.tid.load(std::memory_order_acquire);
        const char* owner = s.owner.load(std::memory_order_relaxed);
        const std::uintptr_t site = s.site.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (s.seq.load(std::memory_order_acquire) != seq1 || !tid || !owner) continue;
        emit(ctx, tid, owner, site);
        ++n;
    }
    return n;
}

bool cdal_runtime_hook_internal(std::uintptr_t target, const char* name, void* detour, void** original) {
    if (!target) return false;
    cdal_hook_options o{};
    o.struct_size = sizeof o;
    o.owner = "CDAL";
    o.priority = INT32_MAX;  // first in the chain: no mod's detour sits between the caller and CDAL's
    const Request r{target, 0, name, reinterpret_cast<std::uintptr_t>(&cdal_runtime_hook_internal)};
    cdal_hook_handle h = 0;
    return hook_function(r, detour, original, &o, &h, true) == CDAL_OK;
}

bool cdal_runtime_hook_mid_internal(std::uintptr_t target, std::uint32_t id, const char* name, cdal_mid_fn fn,
                                    void* user) {
    if (!target || !fn) return false;
    cdal_hook_options o{};
    o.struct_size = sizeof o;
    o.owner = "CDAL";
    o.priority = INT32_MAX;
    const Request r{target, id, name ? name : "", reinterpret_cast<std::uintptr_t>(&cdal_runtime_hook_mid_internal)};
    cdal_hook_handle h = 0;
    return hook_mid(r, fn, user, &o, &h, true) == CDAL_OK;
}

void cdal_runtime_arm_crash_notes() {
    std::lock_guard<std::mutex> lock(state().mutex);
    pin_module();
    arm_crash_notes();
}

std::shared_ptr<const std::vector<cdal::HookedBytes>> cdal_runtime_hooked_bytes() {
    std::lock_guard<std::mutex> lock(snapshot_mutex());
    return snapshot();
}

#ifdef _MSC_VER
#define CDAL_CALLER() reinterpret_cast<std::uintptr_t>(_ReturnAddress())
#else
#define CDAL_CALLER() reinterpret_cast<std::uintptr_t>(__builtin_return_address(0))
#endif

extern "C" {

CDAL_API cdal_result cdal_hook_function(uintptr_t target, void* detour, void** original,
                                        const cdal_hook_options* options, cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (!target) return fail(CDAL_E_ARGS, "target is 0");
    Request r{target, 0, "", CDAL_CALLER()};
    enrich_from_thunk(target, r);
    return hook_function(r, detour, original, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_function_id(uint32_t id, void* detour, void** original,
                                           const cdal_hook_options* options, cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (out) *out = 0;
    Request r;
    r.caller = CDAL_CALLER();
    if (auto e = resolve_id(id, is_function, "function hook", r)) return refuse_id(e, "function hook", id, options, r.caller);
    return hook_function(r, detour, original, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_mid(uintptr_t target, cdal_mid_fn fn, void* user, const cdal_hook_options* options,
                                   cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (!target) return fail(CDAL_E_ARGS, "target is 0");
    Request r{target, 0, "", CDAL_CALLER()};
    enrich_from_thunk(target, r);
    return hook_mid(r, fn, user, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_mid_id(uint32_t id, cdal_mid_fn fn, void* user, const cdal_hook_options* options,
                                      cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (out) *out = 0;
    Request r;
    r.caller = CDAL_CALLER();
    if (auto e = resolve_id(id, is_code, "mid hook", r)) return refuse_id(e, "mid hook", id, options, r.caller);
    return hook_mid(r, fn, user, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_patch(uintptr_t target, const void* bytes, size_t size, const cdal_hook_options* options,
                                cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (!target) return fail(CDAL_E_ARGS, "target is 0");
    cdal::adapters::ThunkLookup tl;
    if (cdal::adapters::lookup_call_thunk(target, tl))
        return fail(CDAL_E_HOOK_FAILED, "cannot patch an adapted ID");
    Request r{target, 0, "", CDAL_CALLER()};
    name_patch_id(options, r);
    return patch(r, bytes, size, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_patch_id(uint32_t id, const void* bytes, size_t size, const cdal_hook_options* options,
                                   cdal_hook_handle* out) try {
    cdal_runtime_begin();
    if (out) *out = 0;
    Request r;
    r.caller = CDAL_CALLER();
    if (auto e = resolve_id(id, is_patchable, "patch", r)) return refuse_id(e, "patch", id, options, r.caller);
    return patch(r, bytes, size, options, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_unhook(cdal_hook_handle handle) try {
    if (process_exiting()) return CDAL_OK;
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    auto it = st.entries.find(handle);
    if (it == st.entries.end()) return fail(CDAL_E_ARGS, "unknown hook handle " + std::to_string(handle));
    Entry* e = it->second.get();
    if (e->group)
        return fail(CDAL_E_ARGS, "hook handle " + std::to_string(handle) + " belongs to the group " +
                                     group_title(*e->group) + "; use cdal_hook_group_enable or cdal_hook_group_remove");
    const std::string module = mod_module(code_of(*e), e->caller);
    if (e->kind == CDAL_HOOK_PATCH) {
        if (!revert_patch(*e)) {
            // Still patched, so it stays listed and the scanner keeps seeing the game's own bytes.
            const std::string why = "could not write the original bytes back at " + where(e->target);
            log("unpatch " + describe(*e) + " failed: " + why);
            return fail(CDAL_E_HOOK_FAILED, why + "; the patch is still in place");
        }
        log("unpatch " + describe(*e));
        discard(e);
        publish_hooked_bytes();
    } else {
        const std::string what = describe(*e);
        const Site& site = *st.sites.at(e->target);
        discard(e);
        log("unhook " + what + "; chain: " + chain_text(site));
    }
    cdal_session_hook_removed(module.c_str());
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_group_install(const cdal_hook_group_options* options, const cdal_hook_item* items,
                                             uint32_t count, cdal_hook_group* out) try {
    cdal_runtime_begin();
    if (!out) return fail(CDAL_E_ARGS, "out is NULL");
    *out = 0;
    if (!options || options->struct_size < sizeof(cdal_hook_group_options))
        return fail(CDAL_E_ARGS, "options.struct_size not set");
    if (!options->owner || !*options->owner || !options->name || !*options->name)
        return fail(CDAL_E_ARGS, "options.owner and options.name are required");
    if (options->flags & ~CDAL_HOOK_GROUP_START_OFF) return fail(CDAL_E_ARGS, "unknown flag in options.flags");
    if (!items || !count || count > CDAL_HOOK_GROUP_MAX)
        return fail(CDAL_E_ARGS, "a group holds 1 to " + std::to_string(CDAL_HOOK_GROUP_MAX) + " hooks and patches");
    std::vector<GroupRequest> requests;
    if (auto e = read_items(*options, items, count, CDAL_CALLER(), requests)) return e;
    return install_group(*options, requests, out);
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_group_enable(cdal_hook_group group, uint32_t on) try {
    if (process_exiting()) return CDAL_OK;
    std::lock_guard<std::mutex> lock(state().mutex);
    Group* g = find_group(group);
    if (!g) return fail(CDAL_E_ARGS, "unknown hook group " + std::to_string(group));
    if (g->on() == (on != 0)) return CDAL_OK;
    const char* word = on ? "on" : "off";
    if (const std::string why = switch_group(*g, on != 0); !why.empty()) {
        log("group " + group_title(*g) + ": could not be switched " + word + ": " + why);
        return fail(CDAL_E_HOOK_FAILED, why + "; the group is still " + (on ? "off" : "on"));
    }
    if (++g->switches <= kLoggedSwitches)
        log("group " + group_title(*g) + ": switched " + word +
            (g->switches == kLoggedSwitches ? "; later switches of this group are not logged" : ""));
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_group_remove(cdal_hook_group group) try {
    if (process_exiting()) return CDAL_OK;
    std::lock_guard<std::mutex> lock(state().mutex);
    Group* g = find_group(group);
    if (!g) return fail(CDAL_E_ARGS, "unknown hook group " + std::to_string(group));
    if (const std::string why = switch_group(*g, false); !why.empty()) {
        log("group " + group_title(*g) + ": could not be removed: " + why);
        return fail(CDAL_E_HOOK_FAILED, why + "; the group is still on");
    }
    log("group " + group_title(*g) + ": removed");
    for (const auto* e : g->entries) cdal_session_hook_removed(mod_module(code_of(*e), e->caller).c_str());
    drop_group(*g);
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_read_original(uintptr_t target, void* out, size_t size, uint32_t* changed) try {
    if (changed) *changed = 0;
    if (!out || !size) return fail(CDAL_E_ARGS, "out and size are required");
    cdal::adapters::ThunkLookup tl;
    if (cdal::adapters::lookup_call_thunk(target, tl))
        return fail(CDAL_E_HOOK_FAILED, "cannot read original bytes of an adapted ID");
    if (target + size < target || !readable(target, size))
        return fail(CDAL_E_ARGS, where(target) + " is not readable for " + std::to_string(size) + " bytes");
    std::lock_guard<std::mutex> lock(state().mutex);
    auto* bytes = static_cast<std::uint8_t*>(out);
    std::memcpy(bytes, reinterpret_cast<const void*>(target), size);  // under the lock: no hook changes it now
    const bool ours = put_back_originals(target, bytes, size);
    if (changed) *changed = ours ? 1u : 0u;
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API uint32_t cdal_hook_count(void) try {
    std::lock_guard<std::mutex> lock(state().mutex);
    return static_cast<uint32_t>(state().entries.size());
} catch (...) {
    cdal_runtime_caught();
    return 0;
}

CDAL_API cdal_result cdal_hook_at(uint32_t index, cdal_hook_info* out) try {
    if (!out || out->struct_size < sizeof(uint32_t)) return fail(CDAL_E_ARGS, "out.struct_size not set");
    auto& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    // Order: by target, then execution chain position (mid hooks run first, then function hooks; see chain_text).
    std::vector<std::pair<const Entry*, uint32_t>> all;
    for (const auto& [h, e] : st.entries) {
        uint32_t pos = 0;
        if (e->kind != CDAL_HOOK_PATCH) {
            const Site& site = *st.sites.at(e->target);
            const auto first = site.under_foreign.empty() ? CDAL_HOOK_MID : CDAL_HOOK_FUNCTION;
            for (const auto* c : site.chain) {
                if (c->kind == first && e->kind != first) {
                    ++pos;
                } else if (c->kind == e->kind) {
                    if (c == e.get()) break;
                    ++pos;
                }
            }
        }
        all.emplace_back(e.get(), pos);
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
        return a.first->target != b.first->target ? a.first->target < b.first->target : a.second < b.second;
    });
    if (index >= all.size()) return fail(CDAL_E_ARGS, "index out of range");
    const Entry& e = *all[index].first;
    const uint32_t size = out->struct_size;
    cdal_hook_info info{};
    info.struct_size = size;
    info.handle = e.handle;
    info.kind = e.kind;
    info.target = e.target;
    info.owner = e.owner;
    info.priority = e.priority;
    info.id = e.id;
    info.name = e.name;
    info.foreign = e.foreign;
    info.chain_index = all[index].second;
    info.group = e.group ? e.group->handle : 0;
    info.off = e.group && !e.group->on() ? 1u : 0u;
    std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API cdal_result cdal_hook_stats_set(uint32_t mode) try {
    if (mode > CDAL_HOOK_STATS_ALL) return fail(CDAL_E_ARGS, "unknown mode " + std::to_string(mode));
    const std::string by = module_of(CDAL_CALLER());
    (void)cdal::hookstats::ticks_per_ns();  // starts its clock, outside the lock
    std::lock_guard<std::mutex> lock(state().mutex);
    auto& st = state();
    if (mode == st.stats_mode) return CDAL_OK;
    st.stats_mode = mode;
    std::size_t hooks = 0, missed = 0;
    for (auto& [handle, e] : st.entries) {
        if (e->kind == CDAL_HOOK_PATCH || e->internal) continue;
        ++hooks;
        if (mode != CDAL_HOOK_STATS_OFF) missed += !measure(*e);
        else if (e->measured && !e->probe->until) e->probe->until = cdal::hookstats::now();
    }
    for (auto& [target, site] : st.sites) {
        if (site->kind == CDAL_HOOK_FUNCTION) relink(*site);
        if (site->calls.load(std::memory_order_relaxed)) republish_calls(*site);
    }
    static constexpr const char* what[] = {"off", "on: counts calls and times mid hooks",
                                           "on: counts and times every hook (detours see CDAL as their caller)"};
    log(std::string("hook timing ") + what[mode] + ", " + std::to_string(hooks) + " hooks" +
        (missed ? ", " + std::to_string(missed) + " not measured (no memory)" : "") +
        (by.empty() ? "" : ", set by " + by));
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

CDAL_API uint32_t cdal_hook_stats_mode(void) try {
    std::lock_guard<std::mutex> lock(state().mutex);
    return state().stats_mode;
} catch (...) {
    cdal_runtime_caught();
    return CDAL_HOOK_STATS_OFF;
}

CDAL_API cdal_result cdal_hook_stats_read(cdal_hook_handle handle, cdal_hook_stats* out) try {
    if (!out || out->struct_size < sizeof(uint32_t)) return fail(CDAL_E_ARGS, "out.struct_size not set");
    std::lock_guard<std::mutex> lock(state().mutex);
    const auto it = state().entries.find(handle);
    if (it == state().entries.end()) return fail(CDAL_E_ARGS, "unknown hook handle " + std::to_string(handle));
    if (it->second->kind == CDAL_HOOK_PATCH) return fail(CDAL_E_ARGS, "a patch has no calls to count");
    cdal_hook_stats stats = stats_of(*it->second);
    const uint32_t size = stats.struct_size = out->struct_size;
    std::memcpy(out, &stats, size < sizeof stats ? size : sizeof stats);
    return CDAL_OK;
} catch (...) {
    return cdal_runtime_caught();
}

}  // extern "C"
