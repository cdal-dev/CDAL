// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "rules.hpp"
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <emmintrin.h>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace bsx::lua::rules {
namespace {
// Register numbering used by Operand::reg for general registers.
enum Reg : std::uint8_t { rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp, r8, r9, r10, r11, r12, r13, r14, r15 };

// `@`: the current element of an `each` walk on this thread (0 outside one).
thread_local std::uintptr_t current_element = 0;
// While `each` walks the call buffer (`list = "buf"`), [@+off] reads and
// writes must stay inside it: [element_low, element_high). 0, 0 otherwise.
thread_local std::uintptr_t element_low = 0, element_high = 0;
std::uintptr_t& gpr(Context& c, std::uint8_t r) noexcept {
    if (r == element_reg) return current_element;
    switch (r) {
    case rax: return c.rax; case rbx: return c.rbx; case rcx: return c.rcx; case rdx: return c.rdx;
    case rsi: return c.rsi; case rdi: return c.rdi; case rbp: return c.rbp; case rsp: return c.rsp;
    case r8: return c.r8; case r9: return c.r9; case r10: return c.r10; case r11: return c.r11;
    case r12: return c.r12; case r13: return c.r13; case r14: return c.r14; default: return c.r15;
    }
}

#if defined(_MSC_VER)
bool seh_read(std::uintptr_t address, void* out, std::size_t size) noexcept {
    __try { std::memcpy(out, reinterpret_cast<const void*>(address), size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#else
bool seh_read(std::uintptr_t address, void* out, std::size_t size) noexcept {
    std::memcpy(out, reinterpret_cast<const void*>(address), size); return true;
}
#endif
std::atomic<GuardedRead> guarded_read{&seh_read};

#if defined(_WIN32)
// Committed, writable and not executable: code is never written by a rule.
bool writable_pages(std::uintptr_t address, std::size_t size) noexcept {
    if (!address || address > UINTPTR_MAX - (size - 1)) return false;
    auto cursor = address;
    const auto last = address + size - 1;
    while (cursor <= last) {
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(reinterpret_cast<const void*>(cursor), &region, sizeof region) ||
            region.State != MEM_COMMIT || (region.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
            ((region.Protect & 0xff) != PAGE_READWRITE && (region.Protect & 0xff) != PAGE_WRITECOPY)) return false;
        const auto end = reinterpret_cast<std::uintptr_t>(region.BaseAddress) + region.RegionSize - 1;
        if (end >= last) break;
        cursor = end + 1;
    }
    return true;
}
#endif
#if defined(_MSC_VER)
bool seh_write(std::uintptr_t address, const void* in, std::size_t size) noexcept {
    if (!writable_pages(address, size)) return false;
    __try { std::memcpy(reinterpret_cast<void*>(address), in, size); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#else
bool seh_write(std::uintptr_t address, const void* in, std::size_t size) noexcept {
#if defined(_WIN32)
    if (!writable_pages(address, size)) return false;
#endif
    std::memcpy(reinterpret_cast<void*>(address), in, size); return true;
}
#endif
std::atomic<GuardedWrite> guarded_write{&seh_write};
// One 16-byte store (movdqu) of `in` to a writable, non-executable address.
#if defined(_MSC_VER)
bool seh_store16(std::uintptr_t address, const std::uint8_t* in) noexcept {
    if (!writable_pages(address, 16)) return false;
    __try { _mm_storeu_si128(reinterpret_cast<__m128i*>(address), _mm_loadu_si128(reinterpret_cast<const __m128i*>(in))); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#else
bool seh_store16(std::uintptr_t address, const std::uint8_t* in) noexcept {
#if defined(_WIN32)
    if (!writable_pages(address, 16)) return false;
#endif
    _mm_storeu_si128(reinterpret_cast<__m128i*>(address), _mm_loadu_si128(reinterpret_cast<const __m128i*>(in)));
    return true;
}
#endif
// Compare-and-exchange of an aligned 4- or 8-byte value on a writable page.
// False if the address is not writable or faults; *swapped tells whether the
// memory held `expected` (and now holds `desired`).
#if defined(_MSC_VER)
bool seh_cas(std::uintptr_t address, std::size_t size, std::uint64_t expected, std::uint64_t desired, bool& swapped) noexcept {
    swapped = false;
    if (address % size || !writable_pages(address, size)) return false;
    __try {
        if (size == 8)
            swapped = static_cast<std::uint64_t>(_InterlockedCompareExchange64(reinterpret_cast<volatile long long*>(address),
                static_cast<long long>(desired), static_cast<long long>(expected))) == expected;
        else
            swapped = static_cast<std::uint32_t>(_InterlockedCompareExchange(reinterpret_cast<volatile long*>(address),
                static_cast<long>(desired), static_cast<long>(expected))) == static_cast<std::uint32_t>(expected);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
#else
bool seh_cas(std::uintptr_t address, std::size_t size, std::uint64_t expected, std::uint64_t desired, bool& swapped) noexcept {
    swapped = false;
    if (address % size) return false;
#if defined(_WIN32)
    if (!writable_pages(address, size)) return false;
#endif
    if (size == 8) {
        auto e = expected;
        swapped = __atomic_compare_exchange_n(reinterpret_cast<std::uint64_t*>(address), &e, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    } else {
        auto e = static_cast<std::uint32_t>(expected);
        swapped = __atomic_compare_exchange_n(reinterpret_cast<std::uint32_t*>(address), &e, static_cast<std::uint32_t>(desired), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    }
    return true;
}
#endif

std::uint64_t system_tick() noexcept {
#if defined(_WIN32)
    return GetTickCount64();
#else
    return 0;
#endif
}
std::atomic<TickSource> tick_source{&system_tick};
std::uint64_t system_microseconds() noexcept {
#if defined(_WIN32)
    static const std::int64_t frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f.QuadPart; }();
    LARGE_INTEGER now{};
    if (frequency <= 0 || !QueryPerformanceCounter(&now)) return 0;
    const auto count = static_cast<std::uint64_t>(now.QuadPart), hz = static_cast<std::uint64_t>(frequency);
    return count / hz * 1000000u + count % hz * 1000000u / hz;  // no overflow for any uptime
#else
    return 0;
#endif
}
std::atomic<TickSource> microsecond_source{&system_microseconds};

unsigned bits_of(Width w) { return w == Width::b8 ? 8 : w == Width::b16 ? 16 : w == Width::b32 || w == Width::f32 ? 32 : 64; }
std::int64_t smin(Width w) { return w == Width::b64 ? (std::numeric_limits<std::int64_t>::min)() : -(std::int64_t(1) << (bits_of(w) - 1)); }
std::int64_t smax(Width w) { return w == Width::b64 ? (std::numeric_limits<std::int64_t>::max)() : (std::int64_t(1) << (bits_of(w) - 1)) - 1; }
std::uint64_t umax(Width w) { return w == Width::b64 ? (std::numeric_limits<std::uint64_t>::max)() : (std::uint64_t(1) << bits_of(w)) - 1; }

// Integer value of an operand, as raw low bits (unsigned) and sign-extended.
struct Int { std::uint64_t u; std::int64_t s; };
Int widen(std::uint64_t raw, Width w) {
    const auto mask = umax(w);
    const std::uint64_t u = raw & mask;
    std::int64_t s = static_cast<std::int64_t>(u);
    if (w != Width::b64 && (u >> (bits_of(w) - 1)) & 1) s = static_cast<std::int64_t>(u | ~mask);
    return {u, s};
}

std::uintptr_t add_offset(std::uintptr_t base, std::int32_t offset) noexcept {
    return base + static_cast<std::uintptr_t>(static_cast<std::intptr_t>(offset));
}
// In an `after` rule (rip 0, which no mid hook has) trampoline_rsp holds the
// thunk's private copy of stack arguments 5..20: [rsp+0x28] to [rsp+0xA0] name
// that copy, which is what the function receives, so `before` never changes
// the caller's own stack. after_operand_check keeps such operands inside it.
constexpr std::int32_t first_stack_arg = 0x28, stack_args_end = 0x28 + 8 * 16;
std::uintptr_t first_address(const Operand& o, Context& c) noexcept {
    const auto off = o.offsets[0];
    if (o.reg == rsp && c.rip == 0 && c.trampoline_rsp && off >= first_stack_arg && off < stack_args_end)
        return c.trampoline_rsp + static_cast<std::uintptr_t>(off - first_stack_arg);
    return add_offset(gpr(c, o.reg), off);
}
// The final address of a memory operand, following its pointer chain.
// `size` overrides the bytes the first read covers (for copy16).
bool address_of(const Operand& o, Context& c, std::uintptr_t& out, std::size_t size = 0) noexcept {
    auto at = first_address(o, c);
    if (o.reg == element_reg && element_high && o.place == Place::mem) {
        const std::size_t first = o.depth > 1 ? 8 : size ? size : o.is_string ? 1 : bits_of(o.width) / 8;
        if (at < element_low || at > element_high || first > element_high - at) return false;
    }
    for (std::size_t k = 1; k < o.depth; ++k) {
        std::uintptr_t next = 0;
        if (!guarded_read.load(std::memory_order_relaxed)(at, &next, sizeof next) || !next) return false;
        at = add_offset(next, o.offsets[k]);
    }
    out = at;
    return true;
}
float to_float(double v) noexcept {
    const double limit = (std::numeric_limits<float>::max)();
    return static_cast<float>(v > limit ? limit : v < -limit ? -limit : v);
}

// Thread cells (^N): one block per script and game thread, at most
// thread_scripts blocks per thread; the least recently used is replaced
// (and zeroed) when a fifth script writes. Plain thread-local memory, so the
// hook path never allocates or locks.
struct ThreadCells {
    std::uint64_t owner[thread_scripts];
    std::uint64_t used[thread_scripts];
    std::uint64_t v[thread_scripts][thread_cell_count];
    std::uint64_t clock;
};
thread_local ThreadCells thread_cells{};
std::uint64_t* thread_block(std::uint64_t id, bool create) noexcept {
    auto& t = thread_cells;
    std::size_t oldest = 0;
    for (std::size_t i = 0; i < thread_scripts; ++i) {
        if (t.owner[i] == id) { t.used[i] = ++t.clock; return t.v[i]; }
        if (t.used[i] < t.used[oldest]) oldest = i;
    }
    if (!create) return nullptr;
    t.owner[oldest] = id; t.used[oldest] = ++t.clock;
    for (auto& x : t.v[oldest]) x = 0;
    return t.v[oldest];
}
std::atomic<std::uint64_t> next_cells_id{1};

bool read_int(const Operand& o, Context& c, Int& out, const Store& cells) noexcept;
// The tables this thread holds for the rule phase that is running. A phase
// (TableScope) keeps each table it touches locked until it ends, so a
// read-modify-write such as {"#0[rcx].0", "add", 1} or several fields of one
// row are never interleaved with another thread's phase: that thread's access
// fails as busy instead. Nothing waits.
struct TableHold { Cells* cells = nullptr; std::uint8_t mask = 0; };
thread_local TableHold table_hold;
void release_tables() noexcept {
    if (table_hold.cells)
        for (std::size_t i = 0; i < table_count; ++i)
            if (table_hold.mask & (1u << i)) table_hold.cells->tables[i].busy.clear(std::memory_order_release);
    table_hold = {};
}
struct TableScope {
    TableHold saved;
    TableScope() noexcept : saved(table_hold) { table_hold = {}; }
    ~TableScope() { release_tables(); table_hold = saved; }
    TableScope(const TableScope&) = delete;
    TableScope& operator=(const TableScope&) = delete;
};
// Keyed tables (#T[key].F): the key comes from a register or slot.
bool table_key(const Operand& o, Context& c, const Store& s, std::uint64_t& key) noexcept;
// probe: never fails for an absent key; raw becomes 1 when the row exists, else 0
// (a present row counts as used). remove: frees the key's row, if any.
// A write to an absent key fails when the table keeps its rows and is full.
bool table_access(const Operand& o, Context& c, const Store& s, std::uint64_t& raw, bool write, bool probe = false, bool remove = false) noexcept {
    std::uint64_t key = 0;
    if (!s.cells || !table_key(o, c, s, key)) return false;
    auto& t = s.cells->tables[o.reg];
    const auto bit = static_cast<std::uint8_t>(1u << o.reg);
    const bool held = table_hold.cells == s.cells && (table_hold.mask & bit);
    bool keep = false;
    if (!held) {
        if (t.busy.test_and_set(std::memory_order_acquire)) return false;  // another phase is in this table
        if (!table_hold.cells || table_hold.cells == s.cells) { table_hold.cells = s.cells; table_hold.mask |= bit; keep = true; }
    }
    // cdal.table_rows: a table can be limited to fewer rows (rows past the
    // limit are ignored, so a smaller table replaces sooner).
    const std::size_t rows = t.rows.load(std::memory_order_relaxed);
    std::size_t row = table_rows, oldest = 0;
    for (std::size_t i = 0; i < rows; ++i) {
        if (t.used[i] && t.key[i] == key) { row = i; break; }
        if (t.used[i] < t.used[oldest]) oldest = i;
    }
    bool ok = true;
    if (remove) {
        if (row != table_rows) { t.used[row] = 0; t.key[row] = 0; for (auto& f : t.field[row]) f = 0; }
    } else if (probe) {
        raw = row == table_rows ? 0 : 1;
        if (row != table_rows) t.used[row] = ++t.clock;
    } else if (row == table_rows) {
        if (!write) ok = false;  // absent: a read fails
        else if (t.used[oldest] && t.keep.load(std::memory_order_relaxed)) ok = false;  // full, rows kept
        else { row = oldest; t.key[row] = key; for (auto& f : t.field[row]) f = 0; }
    }
    if (ok && !probe && !remove) {
        t.used[row] = ++t.clock;
        if (write) t.field[row][o.lane] = raw; else raw = t.field[row][o.lane];
    }
    if (!held && !keep) t.busy.clear(std::memory_order_release);
    return ok;
}

// The `context` after-calls on this thread, innermost first, linked through
// their AfterFrames (prev). Every call of a context rule is linked at entry,
// marked or not, so an unmarked call (paused, `when` false, `before` failed)
// hides the older calls of its script: %%N, buf and depth then fail instead
// of reaching an outer call. Unlinked by after_return or by the thunk's unwind
// handler. Frames are on the stack: an inner (later) call has a lower address.
// Plain thread-local memory, no capacity limit; lookups walk at most max_calls.
thread_local AfterFrame* call_head = nullptr;
void link_call(Cells* cells, AfterFrame* f) noexcept {
    f->prev = reinterpret_cast<std::uintptr_t>(call_head);
    f->cells = reinterpret_cast<std::uintptr_t>(cells);
    f->marked = 0;
    call_head = f;
}
// Unlinks f and anything linked after it (a deeper frame left by a skipped return).
void pop_calls(const void* f) noexcept {
    while (call_head && reinterpret_cast<std::uintptr_t>(call_head) <= reinterpret_cast<std::uintptr_t>(f))
        call_head = reinterpret_cast<AfterFrame*>(static_cast<std::uintptr_t>(call_head->prev));
}
// The innermost call of these cells if it is marked; null when there is none,
// when it is unmarked, or when the walk is longer than max_calls.
AfterFrame* innermost_call(const Cells* cells) noexcept {
    std::size_t n = 0;
    for (auto* f = call_head; f && n < max_calls; f = reinterpret_cast<AfterFrame*>(static_cast<std::uintptr_t>(f->prev)), ++n)
        if (f->cells == reinterpret_cast<std::uintptr_t>(cells)) return f->marked ? f : nullptr;
    return nullptr;
}
// The marked calls of these cells; false when the innermost one is unmarked
// or the list is longer than max_calls (depth is then unknown).
bool count_calls(const Cells* cells, std::uint64_t& out) noexcept {
    std::size_t n = 0;
    std::uint64_t marked = 0;
    bool first = true;
    const auto* f = call_head;
    for (; f && n < max_calls; f = reinterpret_cast<const AfterFrame*>(static_cast<std::uintptr_t>(f->prev)), ++n) {
        if (f->cells != reinterpret_cast<std::uintptr_t>(cells)) continue;
        if (first && !f->marked) return false;
        first = false;
        marked += f->marked != 0;
    }
    if (f) return false;
    out = marked;
    return true;
}
std::size_t linked_calls(const Cells* cells) noexcept {
    std::size_t n = 0;
    for (const auto* f = call_head; f; f = reinterpret_cast<const AfterFrame*>(static_cast<std::uintptr_t>(f->prev)))
        n += f->cells == reinterpret_cast<std::uintptr_t>(cells);
    return n;
}

bool load_slot(const Operand& o, const Store& s, std::uint64_t& raw) noexcept;
// buf[OFF]: the address of `size` bytes at OFF in the innermost live buffer
// call's buffer; false when there is none or the bytes do not fit.
bool buffer_at(const Operand& o, const Store& s, std::size_t size, std::uint8_t*& out) noexcept {
    auto* f = s.cells ? innermost_call(s.cells) : nullptr;
    if (!f || !f->buffer) return false;
    std::uint64_t off = static_cast<std::uint32_t>(o.offset);
    if (o.key_place != Place::gpr) {  // an index slot (%N, $N, ^N, %%N) plus the constant
        Operand k; k.place = o.key_place; k.reg = o.key_reg; k.width = Width::b64;
        std::uint64_t index = 0;
        if (!load_slot(k, s, index) || index > call_buffer_size) return false;
        off += index;
    }
    if (off > call_buffer_size || size > call_buffer_size - off) return false;
    out = reinterpret_cast<std::uint8_t*>(static_cast<std::uintptr_t>(f->buffer)) + off;
    return true;
}

// Cells ($N) are the script's shared atomics; temporaries (%N) belong to one call.
bool load_slot(const Operand& o, const Store& s, std::uint64_t& raw) noexcept {
    if (o.place == Place::temp) { if (!s.temps) return false; raw = s.temps[o.reg]; return true; }
    if (o.place == Place::call_temp) {  // the enclosing context call's %N; none: fails
        auto* f = s.cells ? innermost_call(s.cells) : nullptr;
        if (!f) return false;
        raw = f->temps[o.reg];
        return true;
    }
    if (o.place == Place::thread) {
        if (!s.cells) return false;
        const auto* block = thread_block(s.cells->id, false);
        raw = block ? block[o.reg] : 0;  // never written on this thread: zero
        return true;
    }
    if (!s.cells) return false;
    raw = s.cells->v[o.reg].load(std::memory_order_acquire);
    return true;
}
bool store_slot(const Operand& o, const Store& s, std::uint64_t raw) noexcept {
    if (o.place == Place::temp) { if (!s.temps) return false; s.temps[o.reg] = raw; return true; }
    if (o.place == Place::call_temp) {
        auto* f = s.cells ? innermost_call(s.cells) : nullptr;
        if (!f) return false;
        f->temps[o.reg] = raw;
        return true;
    }
    if (!s.cells) return false;
    if (o.place == Place::thread) { thread_block(s.cells->id, true)[o.reg] = raw; return true; }
    s.cells->v[o.reg].store(raw, std::memory_order_release);
    return true;
}
bool read_int(const Operand& o, Context& c, Int& out, const Store& cells) noexcept {
    std::uint64_t raw = 0;
    if (o.place == Place::gpr) raw = gpr(c, o.reg);
    else if (o.place == Place::mem) {
        std::uintptr_t address = 0;
        if (!address_of(o, c, address)) return false;
        if (!guarded_read.load(std::memory_order_relaxed)(address, &raw, bits_of(o.width) / 8)) return false;
    } else if (slot_place(o.place)) {
        if (!load_slot(o, cells, raw)) return false;
    } else if (o.place == Place::table) {
        if (!table_access(o, c, cells, raw, false)) return false;
    } else if (o.place == Place::address) {
        std::uintptr_t address = 0;
        if (!address_of(o, c, address)) return false;
        raw = address;
    } else if (o.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(o, cells, bits_of(o.width) / 8, at)) return false;
        std::memcpy(&raw, at, bits_of(o.width) / 8);
    } else if (o.place == Place::buffer_address) {
        auto* f = cells.cells ? innermost_call(cells.cells) : nullptr;
        if (!f || !f->buffer) return false;
        raw = f->buffer;
    } else if (o.place == Place::depth) { if (!cells.cells || !count_calls(cells.cells, raw)) return false; }
    else if (o.place == Place::tick) raw = tick_source.load(std::memory_order_relaxed)();
    else if (o.place == Place::tick_us) raw = microsecond_source.load(std::memory_order_relaxed)();
    else return false;
    out = widen(raw, o.width);
    return true;
}
bool read_real(const Operand& o, Context& c, double& out, const Store& cells) noexcept {
    if (o.place == Place::xmm) {
        out = o.width == Width::f32 ? static_cast<double>(c.xmm[o.reg].f32[o.lane & 3]) : c.xmm[o.reg].f64[o.lane & 1];
        return true;
    }
    std::uint64_t raw = 0;
    if (slot_place(o.place)) {
        if (!load_slot(o, cells, raw)) return false;
    } else if (o.place == Place::table) {
        if (!table_access(o, c, cells, raw, false)) return false;
    } else if (o.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(o, cells, o.width == Width::f32 ? 4 : 8, at)) return false;
        std::memcpy(&raw, at, o.width == Width::f32 ? 4 : 8);
    } else if (o.place == Place::mem) {
        std::uintptr_t address = 0;
        if (!address_of(o, c, address)) return false;
        if (!guarded_read.load(std::memory_order_relaxed)(address, &raw, o.width == Width::f32 ? 4 : 8)) return false;
    } else return false;
    if (o.width == Width::f32) { float f; const auto low = static_cast<std::uint32_t>(raw); std::memcpy(&f, &low, sizeof f); out = f; }
    else std::memcpy(&out, &raw, sizeof out);
    return true;
}
bool table_key(const Operand& o, Context& c, const Store& s, std::uint64_t& key) noexcept {
    Operand k; k.place = o.key_place; k.reg = o.key_reg; k.width = Width::b64; k.is_unsigned = true;
    Int x{};
    if (!read_int(k, c, x, s)) return false;
    key = x.u;
    return true;
}
// Any operand as a double (integers convert).
bool read_number(const Operand& o, Context& c, double& out, const Store& cells) noexcept {
    if (o.is_float()) return read_real(o, c, out, cells);
    Int x{};
    if (!read_int(o, c, x, cells)) return false;
    out = o.is_unsigned ? static_cast<double>(x.u) : static_cast<double>(x.s);
    return true;
}
// Each write reports whether it happened, for `stop_on_failure`.
bool write_int(const Operand& o, Context& c, std::uint64_t value, const Store& cells) noexcept {
    if (o.place == Place::mem) {
        std::uintptr_t address = 0;
        return address_of(o, c, address) && guarded_write.load(std::memory_order_relaxed)(address, &value, bits_of(o.width) / 8);
    }
    if (slot_place(o.place)) return store_slot(o, cells, value & umax(o.width));
    if (o.place == Place::table) { auto v = value & umax(o.width); return table_access(o, c, cells, v, true); }
    if (o.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(o, cells, bits_of(o.width) / 8, at)) return false;
        std::memcpy(at, &value, bits_of(o.width) / 8);
        return true;
    }
    if (o.place != Place::gpr) return false;
    auto& r = gpr(c, o.reg);
    if (o.width == Width::b64) r = value;
    else if (o.width == Width::b32) r = value & 0xFFFFFFFFu;  // x86: a 32-bit write clears the upper half
    else { const auto mask = umax(o.width); r = (r & ~static_cast<std::uintptr_t>(mask)) | (value & mask); }
    return true;
}
bool write_real(const Operand& o, Context& c, double v, const Store& cells) noexcept {
    std::uint64_t raw = 0;
    if (o.width == Width::f32) { const float f = to_float(v); std::uint32_t low; std::memcpy(&low, &f, sizeof low); raw = low; }
    else std::memcpy(&raw, &v, sizeof raw);
    if (o.place == Place::xmm) {
        if (o.width == Width::f32) c.xmm[o.reg].f32[o.lane & 3] = to_float(v); else c.xmm[o.reg].f64[o.lane & 1] = v;
        return true;
    }
    if (slot_place(o.place)) return store_slot(o, cells, raw);
    if (o.place == Place::table) return table_access(o, c, cells, raw, true);
    if (o.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(o, cells, o.width == Width::f32 ? 4 : 8, at)) return false;
        std::memcpy(at, &raw, o.width == Width::f32 ? 4 : 8);
        return true;
    }
    if (o.place == Place::mem) {
        std::uintptr_t address = 0;
        return address_of(o, c, address) && guarded_write.load(std::memory_order_relaxed)(address, &raw, o.width == Width::f32 ? 4 : 8);
    }
    return false;
}
double as_double(std::uint64_t bits) { double d; std::memcpy(&d, &bits, sizeof d); return d; }

std::uint64_t clamp_signed(double v, Width w) {
    if (v <= static_cast<double>(smin(w))) return static_cast<std::uint64_t>(smin(w));
    if (v >= static_cast<double>(smax(w))) return static_cast<std::uint64_t>(smax(w));
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));  // truncates toward zero
}
std::uint64_t clamp_unsigned(double v, Width w) {
    if (v <= 0) return 0;
    if (v >= static_cast<double>(umax(w))) return umax(w);
    return static_cast<std::uint64_t>(v);
}

// The value bits of an action or condition: its constant, or its source
// operand read now and encoded like a constant for `target` and `op`
// (double bits when real, else int64 or uint64 bits). False if the read failed.
template <class Entry>
bool value_bits(const Entry& e, const Operand& target, Op op, Context& c, const Store& cells, std::uint64_t& bits) noexcept {
    if (!e.from_operand) { bits = e.value.load(std::memory_order_acquire); return true; }
    const auto& src = e.source;
    if (real_value(target, op)) {
        double d = 0;
        if (!read_number(src, c, d, cells)) return false;
        std::memcpy(&bits, &d, sizeof bits);
        return true;
    }
    if (src.is_float()) {
        double d = 0;
        if (!read_real(src, c, d, cells) || !std::isfinite(d)) return false;
        const bool as_unsigned = target.is_unsigned && op != Op::add && op != Op::sub && !bit_op(op);
        bits = as_unsigned ? clamp_unsigned(d, Width::b64) : clamp_signed(d, Width::b64);
        return true;
    }
    Int x{};
    if (!read_int(src, c, x, cells)) return false;
    if (bit_op(op)) { bits = x.u; return true; }
    const bool as_unsigned = target.is_unsigned && op != Op::add && op != Op::sub;
    if (as_unsigned) bits = src.is_unsigned ? x.u : (x.s < 0 ? 0 : static_cast<std::uint64_t>(x.s));
    else bits = src.is_unsigned && x.u > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())
        ? static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()) : (src.is_unsigned ? x.u : static_cast<std::uint64_t>(x.s));
    return true;
}
// A subtraction is an addition of the negated delta (saturating at the int64 edge).
std::int64_t negate(std::int64_t v) noexcept {
    return v == (std::numeric_limits<std::int64_t>::min)() ? (std::numeric_limits<std::int64_t>::max)() : -v;
}

// Each returns false when the change did not happen (an unreadable or
// unwritable operand, a division by zero or a non-finite result).
// A `set` value fitted to an integer operand's width (wide sources saturate).
std::uint64_t fit(const Operand& o, std::uint64_t bits) noexcept {
    if (o.is_unsigned) return bits > umax(o.width) ? umax(o.width) : bits;
    const auto v = static_cast<std::int64_t>(bits);
    return static_cast<std::uint64_t>(v < smin(o.width) ? smin(o.width) : v > smax(o.width) ? smax(o.width) : v) & umax(o.width);
}
bool apply_cas(const Action& a, Context& c, const Store& cells) noexcept {
    std::uint64_t desired = 0, expected = 0;
    if (!value_bits(a, a.operand, Op::set, c, cells, desired) ||
        !value_bits(a.expected, a.operand, Op::set, c, cells, expected)) return false;
    std::uintptr_t address = 0;
    if (!address_of(a.operand, c, address)) return false;
    bool swapped = false;
    return seh_cas(address, bits_of(a.operand.width) / 8, fit(a.operand, expected), fit(a.operand, desired), swapped) && swapped;
}
// copy16: 16 bytes from the source (memory or buffer) to the target (memory or
// buffer), written with one 16-byte store. The read is not one step.
bool apply_copy16(const Action& a, Context& c, const Store& cells) noexcept {
    alignas(16) std::uint8_t bytes[16];
    if (a.source.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(a.source, cells, 16, at)) return false;
        std::memcpy(bytes, at, 16);
    } else {
        std::uintptr_t at = 0;
        if (!address_of(a.source, c, at, 16) || !guarded_read.load(std::memory_order_relaxed)(at, bytes, 16)) return false;
    }
    if (a.operand.place == Place::buffer) {
        std::uint8_t* at = nullptr;
        if (!buffer_at(a.operand, cells, 16, at)) return false;
        _mm_storeu_si128(reinterpret_cast<__m128i*>(at), _mm_load_si128(reinterpret_cast<const __m128i*>(bytes)));
        return true;
    }
    std::uintptr_t at = 0;
    return address_of(a.operand, c, at, 16) && seh_store16(at, bytes);
}
bool apply_int(const Action& a, Context& c, const Store& cells) noexcept {
    if (a.op == Op::cas) return apply_cas(a, c, cells);
    if (a.op == Op::copy16) return apply_copy16(a, c, cells);
    if (a.op == Op::remove) { std::uint64_t unused = 0; return table_access(a.operand, c, cells, unused, true, false, true); }
    Int x{};
    // `set` needs no old value: a new table row is written without being read.
    const bool fresh = a.op == Op::set && a.operand.place == Place::table;
    if (!read_int(a.operand, c, x, cells) && !fresh) return false;
    std::uint64_t bits = 0;
    if (!value_bits(a, a.operand, a.op, c, cells, bits)) return false;
    const auto w = a.operand.width;
    std::uint64_t out = x.u;
    Op op = a.op;
    if (op == Op::sub) { bits = static_cast<std::uint64_t>(negate(static_cast<std::int64_t>(bits))); op = Op::add; }
    if (op == Op::bit_and) out = x.u & bits;
    else if (op == Op::bit_or) out = x.u | bits;
    else if (op == Op::bit_xor) out = x.u ^ bits;
    else if (op == Op::mul || op == Op::div) {
        double f = as_double(bits);
        if (op == Op::div) { if (f == 0 || !std::isfinite(f)) return false; f = 1 / f; }
        if (!std::isfinite(f)) return false;
        out = a.operand.is_unsigned ? clamp_unsigned(static_cast<double>(x.u) * f, w)
                                    : clamp_signed(static_cast<double>(x.s) * f, w);
    } else if (a.operand.is_unsigned) {
        auto v = bits;  // set/min/max: uint64; add: int64 delta
        if (op != Op::add && v > umax(w)) v = umax(w);  // a wide source saturates
        if (op == Op::set) out = v;
        else if (op == Op::min) out = x.u < v ? x.u : v;
        else if (op == Op::max) out = x.u > v ? x.u : v;
        else {
            const auto d = static_cast<std::int64_t>(v);
            if (d >= 0) out = static_cast<std::uint64_t>(d) > umax(w) - x.u ? umax(w) : x.u + static_cast<std::uint64_t>(d);
            else {
                const auto down = static_cast<std::uint64_t>(-(d + 1)) + 1;  // |d| without overflow
                out = down > x.u ? 0 : x.u - down;
            }
        }
    } else {
        auto v = static_cast<std::int64_t>(bits);
        if (op != Op::add) v = v < smin(w) ? smin(w) : v > smax(w) ? smax(w) : v;  // a wide source saturates
        std::int64_t s = x.s;
        if (op == Op::set) s = v;
        else if (op == Op::min) s = x.s < v ? x.s : v;
        else if (op == Op::max) s = x.s > v ? x.s : v;
        else if (v > 0) s = x.s > smax(w) - v ? smax(w) : x.s + v;
        else if (v < 0) s = x.s < smin(w) - v ? smin(w) : x.s + v;
        out = static_cast<std::uint64_t>(s);
    }
    return write_int(a.operand, c, out, cells);
}
bool apply_real(const Action& a, Context& c, const Store& cells) noexcept {
    double x = 0;
    const bool fresh = a.op == Op::set && a.operand.place == Place::table;  // a new row is written unread
    if (!fresh && (!read_real(a.operand, c, x, cells) || !std::isfinite(x))) return false;
    std::uint64_t bits = 0;
    if (!value_bits(a, a.operand, a.op, c, cells, bits)) return false;
    const double v = as_double(bits);
    if (!std::isfinite(v)) return false;
    double out = x;
    switch (a.op) {
    case Op::set: out = v; break;
    case Op::add: out = x + v; break;
    case Op::sub: out = x - v; break;
    case Op::mul: out = x * v; break;
    case Op::div: if (v == 0) return false; out = x / v; break;
    case Op::min: out = x < v ? x : v; break;
    case Op::max: out = x > v ? x : v; break;
    case Op::sqrt: if (v < 0) return false; out = std::sqrt(v); break;
    default: return false;  // bit operations are refused for floats when parsing
    }
    return std::isfinite(out) && write_real(a.operand, c, out, cells);
}

template <class T> bool compare(T x, T v, Cmp cmp) {
    switch (cmp) {
    case Cmp::eq: return x == v; case Cmp::ne: return x != v; case Cmp::lt: return x < v;
    case Cmp::le: return x <= v; case Cmp::gt: return x > v; default: return x >= v;
    }
}
// Compares integers of either signedness exactly.
bool compare_mixed(const Int& x, bool x_unsigned, const Int& y, bool y_unsigned, Cmp cmp) {
    if (x_unsigned == y_unsigned) return x_unsigned ? compare(x.u, y.u, cmp) : compare(x.s, y.s, cmp);
    // One side signed: a negative signed value is below every unsigned value.
    if (!x_unsigned && x.s < 0) return compare(-1, 0, cmp);
    if (!y_unsigned && y.s < 0) return compare(0, -1, cmp);
    return compare(x_unsigned ? x.u : static_cast<std::uint64_t>(x.s), y_unsigned ? y.u : static_cast<std::uint64_t>(y.s), cmp);
}
// Case-sensitive substring search in the text at a `.str` operand, reading at
// most its scan length (256, or N for `.strN`), one byte at a time. `contains`
// holds as soon as the text is found, even if later bytes are unreadable or no
// NUL follows; `excludes` holds only when a NUL ends the text without a match.
bool text_test(const Condition& k, Context& c) noexcept {
    std::uintptr_t at = 0;
    if (!address_of(k.operand, c, at)) return false;
    char text[max_scan];
    std::size_t limit = k.operand.scan < max_scan ? k.operand.scan : max_scan;
    // In a walk over buf, text reads stop at the walk's end (address_of checked
    // the first byte): a match wholly inside still counts.
    if (k.operand.reg == element_reg && element_high && k.operand.depth <= 1 && element_high - at < limit)
        limit = element_high - at;
    const auto read = guarded_read.load(std::memory_order_relaxed);
    for (std::size_t n = 0; n < limit; ++n) {
        if (!read(at + n, &text[n], 1)) return false;
        if (!text[n]) return k.cmp == Cmp::excludes;  // ended without a match
        if (n + 1 >= k.text_size && std::memcmp(text + n + 1 - k.text_size, k.text.data(), k.text_size) == 0)
            return k.cmp == Cmp::contains;
    }
    return false;  // no NUL within the scan length: `excludes` cannot be sure
}
bool test(const Condition& k, Context& c, const Store& cells) noexcept {
    if (text_cmp(k.cmp)) return text_test(k, c);
    if (presence_cmp(k.cmp)) {  // an unreadable key or a busy table: neither holds
        std::uint64_t present = 0;
        if (!table_access(k.operand, c, cells, present, false, true)) return false;
        return (present != 0) == (k.cmp == Cmp::present);
    }
    if (k.from_operand) {
        if (k.operand.is_float() || k.source.is_float()) {
            double x = 0, v = 0;
            if (!read_number(k.operand, c, x, cells) || !read_number(k.source, c, v, cells)) return false;
            return !std::isnan(x) && !std::isnan(v) && compare(x, v, k.cmp);
        }
        Int x{}, y{};
        if (!read_int(k.operand, c, x, cells) || !read_int(k.source, c, y, cells)) return false;
        return compare_mixed(x, k.operand.is_unsigned, y, k.source.is_unsigned, k.cmp);
    }
    const auto bits = k.value.load(std::memory_order_acquire);
    if (k.operand.is_float()) {
        double x = 0;
        if (!read_real(k.operand, c, x, cells) || std::isnan(x)) return false;
        const double v = as_double(bits);
        return !std::isnan(v) && compare(x, v, k.cmp);
    }
    Int x{};
    if (!read_int(k.operand, c, x, cells)) return false;
    return k.operand.is_unsigned ? compare(x.u, bits, k.cmp) : compare(x.s, static_cast<std::int64_t>(bits), k.cmp);
}

struct Name { std::string_view text; std::uint8_t reg; Width width; };
constexpr Name names[] = {
    {"rax", rax, Width::b64}, {"rbx", rbx, Width::b64}, {"rcx", rcx, Width::b64}, {"rdx", rdx, Width::b64},
    {"rsi", rsi, Width::b64}, {"rdi", rdi, Width::b64}, {"rbp", rbp, Width::b64}, {"rsp", rsp, Width::b64},
    {"eax", rax, Width::b32}, {"ebx", rbx, Width::b32}, {"ecx", rcx, Width::b32}, {"edx", rdx, Width::b32},
    {"esi", rsi, Width::b32}, {"edi", rdi, Width::b32}, {"ebp", rbp, Width::b32},
    {"ax", rax, Width::b16}, {"bx", rbx, Width::b16}, {"cx", rcx, Width::b16}, {"dx", rdx, Width::b16},
    {"si", rsi, Width::b16}, {"di", rdi, Width::b16}, {"bp", rbp, Width::b16},
    {"al", rax, Width::b8}, {"bl", rbx, Width::b8}, {"cl", rcx, Width::b8}, {"dl", rdx, Width::b8},
    {"sil", rsi, Width::b8}, {"dil", rdi, Width::b8}, {"bpl", rbp, Width::b8},
    {"@", element_reg, Width::b64},
};
bool parse_gpr(std::string_view t, std::uint8_t& reg, Width& width) {
    for (const auto& n : names) if (n.text == t) { reg = n.reg; width = n.width; return true; }
    if (t.size() < 2 || t[0] != 'r') return false;
    std::size_t i = 1; unsigned number = 0;
    while (i < t.size() && t[i] >= '0' && t[i] <= '9' && i < 3) number = number * 10 + unsigned(t[i++] - '0');
    if (i == 1 || number < 8 || number > 15) return false;
    const auto suffix = t.substr(i);
    if (suffix.empty()) width = Width::b64;
    else if (suffix == "d") width = Width::b32;
    else if (suffix == "w") width = Width::b16;
    else if (suffix == "b") width = Width::b8;
    else return false;
    reg = static_cast<std::uint8_t>(r8 + (number - 8));
    return true;
}
bool parse_memory_type(std::string_view t, Width& w, bool& is_unsigned) {
    struct T { std::string_view n; Width w; bool u; };
    constexpr T types[] = {{"u8", Width::b8, true}, {"u16", Width::b16, true}, {"u32", Width::b32, true},
        {"u64", Width::b64, true}, {"i8", Width::b8, false}, {"i16", Width::b16, false}, {"i32", Width::b32, false},
        {"i64", Width::b64, false}, {"f32", Width::f32, false}, {"f64", Width::f64, false}};
    for (const auto& x : types) if (x.n == t) { w = x.w; is_unsigned = x.u; return true; }
    return false;
}
} // namespace

Cells::Cells() noexcept : id(next_cells_id.fetch_add(1, std::memory_order_relaxed)) {}

void set_guarded_read(GuardedRead fn) noexcept { guarded_read.store(fn ? fn : &seh_read); }

void set_guarded_write(GuardedWrite fn) noexcept { guarded_write.store(fn ? fn : &seh_write); }
void set_tick_source(TickSource fn) noexcept { tick_source.store(fn ? fn : &system_tick); }
void set_microsecond_source(TickSource fn) noexcept { microsecond_source.store(fn ? fn : &system_microseconds); }
std::uint64_t now(bool microseconds) noexcept {
    return microseconds ? microsecond_source.load(std::memory_order_relaxed)() : tick_source.load(std::memory_order_relaxed)();
}

namespace {
// actions[from..to); with stop_on_failure, a change that fails skips the rest.
// Returns false when a check step stopped the list or a failed change stopped
// it (stop_on_failure, or always for `before`); the rule then neither jumps,
// returns early nor runs its return phase.
bool run_actions(const Rule& r, Context& c, const Store& cells, std::size_t from, std::size_t to, bool stop_on_failure) noexcept {
    for (std::size_t i = from; i < to; ++i) {
        const auto& a = r.actions[i];
        if (a.check >= 0) {  // a check step: the rest runs only while it holds
            if (!test(r.conditions[static_cast<std::size_t>(a.check)], c, cells)) return false;
            continue;
        }
        const bool done = a.operand.is_float() ? apply_real(a, c, cells) : apply_int(a, c, cells);
        if (!done && stop_on_failure) return false;
    }
    return true;
}
// The `each` walk: returns false when a failed change stopped it (stop_on_failure)
// or the list could not be read; then the rule neither jumps nor returns early.
bool run_each(const Rule& r, Context& c, const Store& cells) noexcept {
    Int list{}, size{};
    if (!read_int(r.each_list, c, list, cells) || !read_int(r.each_size, c, size, cells)) return !r.stop_on_failure;
    std::uint64_t n = 0;
    if (r.each_by_end) n = size.u > list.u ? (size.u - list.u) / r.each_stride : 0;
    else n = r.each_size.is_unsigned || size.s > 0 ? size.u : 0;
    if (n > r.each_max) n = r.each_max;
    if (!list.u) n = 0;
    const auto from = r.before_count, to = r.before_count + r.each_count;
    const auto outer = current_element;  // kept for any walk this one runs inside
    const auto outer_low = element_low, outer_high = element_high;
    if (r.each_list.place == Place::buffer_address) {
        // A walk over the call buffer: at most the elements that start in it,
        // and every [@+off] access must end inside it.
        const auto fit = call_buffer_size / r.each_stride + (call_buffer_size % r.each_stride != 0);
        if (n > fit) n = fit;
        element_low = static_cast<std::uintptr_t>(list.u); element_high = element_low + call_buffer_size;
    } else element_low = element_high = 0;
    bool ok = true;
    for (std::uint64_t i = 0; i < n && ok; ++i) {
        const auto step = i * r.each_stride;
        // An element past the end of the address space: the walk is incomplete.
        if (list.u > (std::numeric_limits<std::uintptr_t>::max)() - step) { ok = !r.stop_on_failure; break; }
        current_element = static_cast<std::uintptr_t>(list.u + step);
        for (std::size_t k = from; k < to; ++k) {
            const auto& a = r.actions[k];
            if (a.check >= 0) {  // a false check step skips to the next element
                if (!test(r.conditions[static_cast<std::size_t>(a.check)], c, cells)) break;
                continue;
            }
            const bool done = a.operand.is_float() ? apply_real(a, c, cells) : apply_int(a, c, cells);
            if (!done && r.stop_on_failure) { ok = false; break; }
        }
    }
    current_element = outer;
    element_low = outer_low; element_high = outer_high;
    return ok;
}
// The return-phase (or mid-hook) body: the `each` walk, then the rest of `set`.
bool run_body(const Rule& r, Context& c, const Store& cells) noexcept {
    if (r.each_count && !run_each(r, c, cells)) return false;
    return run_actions(r, c, cells, r.before_count + r.each_count, r.action_count, r.stop_on_failure);
}
bool conditions_pass(Rule& r, Context& c, const Store& cells) noexcept {
    for (std::size_t i = 0; i < r.condition_count; ++i)
        if (!test(r.conditions[i], c, cells)) return false;
    r.hits.fetch_add(1, std::memory_order_relaxed);
    return true;
}
} // namespace

bool argument_register(const Operand& o) noexcept {
    if (o.place == Place::gpr) return o.reg == rcx || o.reg == rdx || o.reg == r8 || o.reg == r9;
    return o.place == Place::xmm && o.reg < 4;
}

std::string after_operand_check(const Operand& o, bool at_entry, std::size_t size_override) {
    const auto captured = [&](std::uint8_t reg) {
        return reg == rcx || reg == rdx || reg == r8 || reg == r9 || reg == rsp || reg == element_reg || (!at_entry && reg == rax);
    };
    const char* which = at_entry ? "at entry an `after` rule sees only rcx, rdx, r8, r9, rsp and xmm0 to xmm3"
                                 : "an `after` rule sees only rax, rcx, rdx, r8, r9, rsp and xmm0 to xmm3";
    if (o.place == Place::xmm && o.reg >= 4) return which;
    if ((o.place == Place::gpr || o.place == Place::mem || o.place == Place::address) && !captured(o.reg)) return which;
    if ((o.place == Place::mem || o.place == Place::address) && o.reg == rsp) {
        // [rsp+0] is the return address and [rsp+8..0x28) the caller's home slots;
        // [rsp+0x28..0xA8) the function's private copy of arguments 5..20.
        // The first read is the whole span: a pointer (8 bytes) when the operand
        // follows a chain, else the value or text. 64-bit sums cannot overflow.
        const std::int64_t off = o.offsets[0];
        const std::int64_t size = o.place == Place::address || o.depth > 1 ? 8 : size_override ? static_cast<std::int64_t>(size_override)
                                 : o.is_string ? o.scan : bits_of(o.width) / 8;
        if (off < 0 || (off < first_stack_arg && off + size > first_stack_arg) || off + size > stack_args_end)
            return "an `after` rule reaches the stack only at [rsp+0x00] to [rsp+0xA0] (return address, home slots and arguments 5 to 20)";
    }
    if (o.place == Place::table && o.key_place == Place::gpr && !captured(o.key_reg)) return which;
    return {};
}

void apply(Rule& r, Context& c) noexcept {
    if (!r.enabled.load(std::memory_order_acquire) || r.host_paused.load(std::memory_order_acquire)) return;
    TableScope tables;
    std::uint64_t temps[temp_count]{};  // %0..%7: this call only
    const Store cells{r.cells.get(), temps};
    if (!conditions_pass(r, c, cells)) return;
    if (!run_body(r, c, cells)) return;  // no jump or early return
    if (r.returns) { if (r.return_target) c.rip = r.return_target; }
    else if (r.jumps && r.jump_target) c.rip = r.jump_target;
}

namespace {
// A signed offset such as "+0x40" or "-8"; empty text is zero.
std::string parse_offset(std::string_view t, std::int32_t& out) {
    out = 0;
    if (t.empty()) return {};
    if (t[0] != '+' && t[0] != '-') return "memory offset must follow + or -, for example [rcx+0x40]";
    auto digits = t.substr(1);
    int base = 10;
    if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) { base = 16; digits.remove_prefix(2); }
    std::uint64_t magnitude = 0;
    const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), magnitude, base);
    if (digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || magnitude > 0x7FFFFFFF)
        return "memory offset must be a number up to 0x7FFFFFFF, for example [rcx+0x40]";
    out = t[0] == '-' ? -static_cast<std::int32_t>(magnitude) : static_cast<std::int32_t>(magnitude);
    return {};
}
// The inside of one bracket level: "reg+off" or "[inner]+off". Appends
// offsets innermost first.
std::string parse_address(std::string_view t, Operand& out) {
    std::string_view rest;
    if (!t.empty() && t[0] == '[') {
        int depth = 0;
        std::size_t close = t.npos;
        for (std::size_t i = 0; i < t.size(); ++i) {
            if (t[i] == '[') ++depth;
            else if (t[i] == ']' && --depth == 0) { close = i; break; }
        }
        if (close == t.npos) return "memory operand has an unmatched [";
        if (auto e = parse_address(t.substr(1, close - 1), out); !e.empty()) return e;
        rest = t.substr(close + 1);
    } else {
        const auto sign = t.find_first_of("+-");
        Width base_width{};
        if (!parse_gpr(t.substr(0, sign), out.reg, base_width) || base_width != Width::b64)
            return "memory base must be a 64-bit register such as rcx or rsp";
        rest = sign == t.npos ? std::string_view{} : t.substr(sign);
    }
    if (out.depth == max_depth) return "memory operands follow at most 3 pointers, such as [[[rcx+8]+0x10]+0x20].u32";
    std::int32_t offset = 0;
    if (auto e = parse_offset(rest, offset); !e.empty()) return e;
    out.offsets[out.depth++] = offset;
    return {};
}
} // namespace

// Reads the caller's stack above the thunk's frame, which a sanitizer cannot
// know is the caller's argument area.
#if defined(__GNUC__) || defined(__clang__)
#define BSX_NO_ASAN __attribute__((no_sanitize("address")))
#else
#define BSX_NO_ASAN
#endif
extern "C" BSX_NO_ASAN void BSX_RULES_MSABI bsx_rules_copy_stack(std::uint64_t* out, const std::uint64_t* in) noexcept {
    std::size_t n = after_stack_slots;
#if defined(_WIN32)
    // Never read at or above the thread's stack base: slots that do not exist
    // there are passed as zero (the function cannot have been given them).
    const auto base = reinterpret_cast<std::uintptr_t>(reinterpret_cast<NT_TIB*>(NtCurrentTeb())->StackBase);
    const auto from = reinterpret_cast<std::uintptr_t>(in);
    if (from >= base) n = 0;
    else if ((base - from) / 8 < n) n = (base - from) / 8;
#endif
    for (std::size_t i = 0; i < after_stack_slots; ++i) out[i] = i < n ? in[i] : 0;
}
extern "C" void BSX_RULES_MSABI bsx_rules_after_entry(Rule* rule, AfterFrame* f, std::uintptr_t entry_rsp) noexcept {
    f->matched = 0;
    f->rule = reinterpret_cast<std::uintptr_t>(rule);
    f->entry_rcx = f->rcx; f->entry_rdx = f->rdx; f->entry_r8 = f->r8; f->entry_r9 = f->r9;
    f->entry_xmm1 = f->xmm1; f->entry_xmm2 = f->xmm2; f->entry_xmm3 = f->xmm3;
    for (auto& t : f->temps) t = 0;
    // Every call of a context rule is linked, even one that is paused or
    // filtered out: unmarked, it hides the script's older calls from rules
    // that run inside it.
    if (rule->context) link_call(rule->cells.get(), f);
    if (!rule->enabled.load(std::memory_order_acquire) || rule->host_paused.load(std::memory_order_acquire)) return;
    Context c{};
    c.rcx = f->rcx; c.rdx = f->rdx; c.r8 = f->r8; c.r9 = f->r9;
    c.xmm[0] = f->xmm0; c.xmm[1] = f->xmm1; c.xmm[2] = f->xmm2; c.xmm[3] = f->xmm3;
    c.rsp = entry_rsp; c.trampoline_rsp = f->stack_args;  // rip stays 0: an after context
    TableScope tables;
    const Store cells{rule->cells.get(), f->temps};
    if (!conditions_pass(*rule, c, cells)) return;
    // Marked before `before`, so `before` already counts this call in `depth`.
    if (rule->context) f->marked = 1;
    if (rule->buffer && f->buffer) std::memset(reinterpret_cast<void*>(static_cast<std::uintptr_t>(f->buffer)), 0, call_buffer_size);
    // A failed `before` change always stops the list, and then the return phase
    // does not run: it would restore values that were never saved.
    if (!run_actions(*rule, c, cells, 0, rule->before_count, true)) {
        f->marked = 0;
        return;
    }
    // An entry walk (`each` with `entry = true`) runs after `before`. A walk
    // stopped by a failed change still lets the return phase run, so it can
    // restore what the walk recorded before it stopped.
    if (rule->each_at_entry && rule->each_count) run_each(*rule, c, cells);
    // The thunk passes these (possibly changed) arguments to the function.
    f->rcx = c.rcx; f->rdx = c.rdx; f->r8 = c.r8; f->r9 = c.r9;
    f->xmm0 = c.xmm[0]; f->xmm1 = c.xmm[1]; f->xmm2 = c.xmm[2]; f->xmm3 = c.xmm[3];
    f->matched = 1;
}
namespace {
// The return phase of an entry-phase rule. `unwinding`: the call is leaving by
// an exception, so there is no result (rax and xmm0 read as zero).
void return_phase(Rule* rule, AfterFrame* f, std::uintptr_t entry_rsp, bool unwinding) noexcept {
    Context c{};
    c.rcx = f->entry_rcx; c.rdx = f->entry_rdx; c.r8 = f->entry_r8; c.r9 = f->entry_r9;
    c.xmm[1] = f->entry_xmm1; c.xmm[2] = f->entry_xmm2; c.xmm[3] = f->entry_xmm3;
    c.rsp = entry_rsp; c.trampoline_rsp = f->stack_args;
    if (!unwinding) { c.rax = f->rax; c.xmm[0] = f->result_xmm0; }
    {
        TableScope tables;
        const Store cells{rule->cells.get(), f->temps};
        if (rule->each_at_entry) run_actions(*rule, c, cells, rule->before_count + rule->each_count, rule->action_count, rule->stop_on_failure);
        else run_body(*rule, c, cells);
    }
    f->matched = 0;
    if (!unwinding) { f->rax = c.rax; f->result_xmm0 = c.xmm[0]; }
}
} // namespace
extern "C" void BSX_RULES_MSABI bsx_rules_after_return(Rule* rule, AfterFrame* f, std::uintptr_t entry_rsp) noexcept {
    if (rule->entry_phase()) {
        // The conditions were checked at entry. The return phase runs for every
        // call that passed them, even if the rule was paused meanwhile, so a
        // value saved by `before` is always restored. It sees the argument
        // registers the caller passed, not ones `before` changed.
        if (f->matched) return_phase(rule, f, entry_rsp, false);
        if (rule->context) pop_calls(f);
        return;
    }
    Context c{};
    c.rcx = f->rcx; c.rdx = f->rdx; c.r8 = f->r8; c.r9 = f->r9;
    c.xmm[0] = f->result_xmm0; c.xmm[1] = f->xmm1; c.xmm[2] = f->xmm2; c.xmm[3] = f->xmm3;
    c.rax = f->rax; c.rsp = entry_rsp; c.trampoline_rsp = f->stack_args;
    apply(*rule, c);
    f->rax = c.rax; f->result_xmm0 = c.xmm[0];
}
namespace {
struct Emitter {
    std::uint8_t* p; std::size_t n = 0;
    void bytes(std::initializer_list<std::uint8_t> b) { for (auto x : b) p[n++] = x; }
    void u32(std::uint32_t v) { for (int i = 0; i < 4; ++i) p[n++] = static_cast<std::uint8_t>(v >> (8 * i)); }
    void u64(std::uint64_t v) { for (int i = 0; i < 8; ++i) p[n++] = static_cast<std::uint8_t>(v >> (8 * i)); }
};
} // namespace
std::size_t build_after_thunk(std::uint8_t* out, std::uintptr_t next_slot, const Rule* rule) noexcept {
    // Frame after `and rsp,-16`: [rsp+0x00..0x20) shadow space, [rsp+0x20..0xA0)
    // 16 copied stack arguments, [rsp+0xA0..0x1E0) the AfterFrame,
    // [rsp+0x1E0..0x280) volatile register/flag save area across helper calls.
    // With `buffer`, call_buffer_size more bytes follow at [rsp+0x280..).
    // Preserve all volatile registers & flags across entry/return handlers so
    // LTCG callers that reuse registers untouched by the callee keep working.
    constexpr std::uint32_t frame = 0xA0, extra = 0x1E0, extra_size = 0xA0, plain = 0x290;
    static_assert(frame + sizeof(AfterFrame) <= extra, "after frame fits before volatile save area");
    static_assert(extra + extra_size + 15 <= plain, "thunk stack allocation");
    constexpr std::uint32_t ex_rax = extra + 0x00, ex_r10 = extra + 0x08, ex_r11 = extra + 0x10;
    constexpr std::uint32_t ex_rcx = extra + 0x18, ex_rdx = extra + 0x20, ex_r8 = extra + 0x28, ex_r9 = extra + 0x30;
    constexpr std::uint32_t ex_flags = extra + 0x38, ex_target = extra + 0x40;
    constexpr std::uint32_t ex_xmm1 = extra + 0x50, ex_xmm2 = extra + 0x60, ex_xmm3 = extra + 0x70;
    constexpr std::uint32_t ex_xmm4 = extra + 0x80, ex_xmm5 = extra + 0x90;
    const bool buffered = rule && rule->buffer;
    const std::uint32_t allocation = plain + (buffered ? static_cast<std::uint32_t>(call_buffer_size) : 0);
    Emitter e{out};
    e.bytes({0x55});                                  // push rbp
    e.bytes({0x48, 0x89, 0xE5});                      // mov rbp, rsp
    e.bytes({0x48, 0x81, 0xEC}); e.u32(allocation);   // sub rsp, allocation
    e.bytes({0x48, 0x83, 0xE4, 0xF0});                // and rsp, -16
    e.bytes({0x48, 0x89, 0x8C, 0x24}); e.u32(frame + 0x00);  // mov [rsp+..], rcx
    e.bytes({0x48, 0x89, 0x94, 0x24}); e.u32(frame + 0x08);  // rdx
    e.bytes({0x4C, 0x89, 0x84, 0x24}); e.u32(frame + 0x10);  // r8
    e.bytes({0x4C, 0x89, 0x8C, 0x24}); e.u32(frame + 0x18);  // r9
    e.bytes({0xF3, 0x0F, 0x7F, 0x84, 0x24}); e.u32(frame + 0x20);  // movdqu [..], xmm0
    e.bytes({0xF3, 0x0F, 0x7F, 0x8C, 0x24}); e.u32(frame + 0x30);  // xmm1
    e.bytes({0xF3, 0x0F, 0x7F, 0x94, 0x24}); e.u32(frame + 0x40);  // xmm2
    e.bytes({0xF3, 0x0F, 0x7F, 0x9C, 0x24}); e.u32(frame + 0x50);  // xmm3
    // Save remaining entry volatile registers before copy_stack / after_entry clobber rax..xmm5.
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(ex_rax);               // mov [..], rax
    e.bytes({0x4C, 0x89, 0x94, 0x24}); e.u32(ex_r10);               // r10
    e.bytes({0x4C, 0x89, 0x9C, 0x24}); e.u32(ex_r11);               // r11
    e.bytes({0xF3, 0x0F, 0x7F, 0xA4, 0x24}); e.u32(ex_xmm4);        // movdqu [..], xmm4
    e.bytes({0xF3, 0x0F, 0x7F, 0xAC, 0x24}); e.u32(ex_xmm5);        // xmm5
    // Copy stack arguments 5..20 first, with a helper that stops at the thread's
    // stack base, so a caller near the top of its stack is never read past the
    // end. `before` then changes this private copy, never the caller's stack.
    // The rule and a zero `matched` go into the frame before [rbp-8] = the
    // AfterFrame is stored for the unwind handler (outside the frame area);
    // the handler reads it only once the thunk is past that store
    // (after_marker_ready), never an uninitialized slot.
    e.bytes({0x48, 0xB8}); e.u64(reinterpret_cast<std::uintptr_t>(rule));      // mov rax, rule
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(frame + 0x120);                    // mov [frame.rule], rax
    e.bytes({0x31, 0xC0});                                                      // xor eax, eax
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(frame + 0xC0);                     // mov [frame.matched], rax
    e.bytes({0x48, 0x8D, 0x84, 0x24}); e.u32(frame);  // lea rax, [rsp+frame]
    e.bytes({0x48, 0x89, 0x45, 0xF8});                // mov [rbp-8], rax
    if (e.n != after_marker_ready) return 0;          // the handler's bound must match this code
    if (buffered) { e.bytes({0x48, 0x8D, 0x84, 0x24}); e.u32(extra + extra_size); }  // lea rax, [buffer]
    else e.bytes({0x31, 0xC0});                       // xor eax, eax
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(frame + 0xC8);  // mov [frame.buffer], rax
    e.bytes({0x48, 0x8D, 0x4C, 0x24, 0x20});          // lea rcx, [rsp+0x20]
    e.bytes({0x48, 0x8D, 0x55, 0x30});                // lea rdx, [rbp+0x30]
    e.bytes({0x49, 0xBA}); e.u64(reinterpret_cast<std::uintptr_t>(&bsx_rules_copy_stack));  // mov r10, helper
    e.bytes({0x41, 0xFF, 0xD2});                      // call r10
    e.bytes({0x48, 0x8D, 0x44, 0x24, 0x20});          // lea rax, [rsp+0x20]
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(frame + 0x68);  // mov [frame.stack_args], rax
    if (rule && rule->entry_phase()) {                // after_entry(rule, frame, entry rsp)
        e.bytes({0x48, 0xB9}); e.u64(reinterpret_cast<std::uintptr_t>(rule));  // mov rcx, rule
        e.bytes({0x48, 0x8D, 0x94, 0x24}); e.u32(frame);  // lea rdx, [rsp+frame]
        e.bytes({0x4C, 0x8D, 0x45, 0x08});                // lea r8, [rbp+8]
        e.bytes({0x49, 0xBA}); e.u64(reinterpret_cast<std::uintptr_t>(&bsx_rules_after_entry));  // mov r10, handler
        e.bytes({0x41, 0xFF, 0xD2});                      // call r10
    }
    e.bytes({0x49, 0xBA}); e.u64(next_slot);          // mov r10, next_slot
    e.bytes({0x4D, 0x8B, 0x12});                      // mov r10, [r10]
    e.bytes({0x4C, 0x89, 0x94, 0x24}); e.u32(ex_target);  // mov [..], r10
    {                                                 // reload the (possibly changed) arguments and entry volatiles
        e.bytes({0x48, 0x8B, 0x8C, 0x24}); e.u32(frame + 0x00);  // mov rcx, [..]
        e.bytes({0x48, 0x8B, 0x94, 0x24}); e.u32(frame + 0x08);  // mov rdx, [..]
        e.bytes({0x4C, 0x8B, 0x84, 0x24}); e.u32(frame + 0x10);  // mov r8, [..]
        e.bytes({0x4C, 0x8B, 0x8C, 0x24}); e.u32(frame + 0x18);  // mov r9, [..]
        e.bytes({0xF3, 0x0F, 0x6F, 0x84, 0x24}); e.u32(frame + 0x20);  // movdqu xmm0, [..]
        e.bytes({0xF3, 0x0F, 0x6F, 0x8C, 0x24}); e.u32(frame + 0x30);  // xmm1
        e.bytes({0xF3, 0x0F, 0x6F, 0x94, 0x24}); e.u32(frame + 0x40);  // xmm2
        e.bytes({0xF3, 0x0F, 0x6F, 0x9C, 0x24}); e.u32(frame + 0x50);  // xmm3
        e.bytes({0x48, 0x8B, 0x84, 0x24}); e.u32(ex_rax);        // rax
        e.bytes({0x4C, 0x8B, 0x94, 0x24}); e.u32(ex_r10);        // r10
        e.bytes({0x4C, 0x8B, 0x9C, 0x24}); e.u32(ex_r11);        // r11
        e.bytes({0xF3, 0x0F, 0x6F, 0xA4, 0x24}); e.u32(ex_xmm4); // xmm4
        e.bytes({0xF3, 0x0F, 0x6F, 0xAC, 0x24}); e.u32(ex_xmm5); // xmm5
    }
    e.bytes({0xFF, 0x94, 0x24}); e.u32(ex_target);    // call qword ptr [rsp+ex_target]
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(frame + 0x60);        // mov [frame.rax], rax
    e.bytes({0xF3, 0x0F, 0x7F, 0x84, 0x24}); e.u32(frame + 0x70);  // movdqu [frame.result_xmm0], xmm0
    // Save post-call volatile registers and flags around bsx_rules_after_return.
    e.bytes({0x48, 0x89, 0x8C, 0x24}); e.u32(ex_rcx);              // rcx
    e.bytes({0x48, 0x89, 0x94, 0x24}); e.u32(ex_rdx);              // rdx
    e.bytes({0x4C, 0x89, 0x84, 0x24}); e.u32(ex_r8);               // r8
    e.bytes({0x4C, 0x89, 0x8C, 0x24}); e.u32(ex_r9);               // r9
    e.bytes({0x4C, 0x89, 0x94, 0x24}); e.u32(ex_r10);              // r10
    e.bytes({0x4C, 0x89, 0x9C, 0x24}); e.u32(ex_r11);              // r11
    e.bytes({0xF3, 0x0F, 0x7F, 0x8C, 0x24}); e.u32(ex_xmm1);       // xmm1
    e.bytes({0xF3, 0x0F, 0x7F, 0x94, 0x24}); e.u32(ex_xmm2);       // xmm2
    e.bytes({0xF3, 0x0F, 0x7F, 0x9C, 0x24}); e.u32(ex_xmm3);       // xmm3
    e.bytes({0xF3, 0x0F, 0x7F, 0xA4, 0x24}); e.u32(ex_xmm4);       // xmm4
    e.bytes({0xF3, 0x0F, 0x7F, 0xAC, 0x24}); e.u32(ex_xmm5);       // xmm5
    e.bytes({0x9C, 0x58});                                         // pushfq; pop rax
    e.bytes({0x48, 0x89, 0x84, 0x24}); e.u32(ex_flags);            // mov [ex_flags], rax
    e.bytes({0x48, 0xB9}); e.u64(reinterpret_cast<std::uintptr_t>(rule));  // mov rcx, rule
    e.bytes({0x48, 0x8D, 0x94, 0x24}); e.u32(frame);  // lea rdx, [rsp+frame]
    e.bytes({0x4C, 0x8D, 0x45, 0x08});                // lea r8, [rbp+8] (entry rsp)
    e.bytes({0x49, 0xBA}); e.u64(reinterpret_cast<std::uintptr_t>(&bsx_rules_after_return));  // mov r10, handler
    e.bytes({0x41, 0xFF, 0xD2});                      // call r10
    e.bytes({0x48, 0x8B, 0x8C, 0x24}); e.u32(ex_rcx);              // rcx
    e.bytes({0x48, 0x8B, 0x94, 0x24}); e.u32(ex_rdx);              // rdx
    e.bytes({0x4C, 0x8B, 0x84, 0x24}); e.u32(ex_r8);               // r8
    e.bytes({0x4C, 0x8B, 0x8C, 0x24}); e.u32(ex_r9);               // r9
    e.bytes({0x4C, 0x8B, 0x94, 0x24}); e.u32(ex_r10);              // r10
    e.bytes({0x4C, 0x8B, 0x9C, 0x24}); e.u32(ex_r11);              // r11
    e.bytes({0xF3, 0x0F, 0x6F, 0x8C, 0x24}); e.u32(ex_xmm1);       // xmm1
    e.bytes({0xF3, 0x0F, 0x6F, 0x94, 0x24}); e.u32(ex_xmm2);       // xmm2
    e.bytes({0xF3, 0x0F, 0x6F, 0x9C, 0x24}); e.u32(ex_xmm3);       // xmm3
    e.bytes({0xF3, 0x0F, 0x6F, 0xA4, 0x24}); e.u32(ex_xmm4);       // xmm4
    e.bytes({0xF3, 0x0F, 0x6F, 0xAC, 0x24}); e.u32(ex_xmm5);       // xmm5
    e.bytes({0xFF, 0xB4, 0x24}); e.u32(ex_flags);                  // push qword ptr [ex_flags]
    e.bytes({0x9D});                                               // popfq
    e.bytes({0x48, 0x8B, 0x84, 0x24}); e.u32(frame + 0x60);        // mov rax, [frame.rax]
    e.bytes({0xF3, 0x0F, 0x6F, 0x84, 0x24}); e.u32(frame + 0x70);  // movdqu xmm0, [frame.result_xmm0]
    e.bytes({0x48, 0x89, 0xEC});                      // mov rsp, rbp
    e.bytes({0x5D});                                  // pop rbp
    e.bytes({0xC3});                                  // ret
    if (e.n > after_thunk_size) return 0;
    return e.n;
}

extern "C" int BSX_RULES_MSABI bsx_rules_after_unwind(void* record, void* establisher, void*, void* dispatcher) noexcept {
    // EXCEPTION_UNWINDING (2) or EXCEPTION_EXIT_UNWIND (4): this thunk's call is over.
    constexpr std::uint32_t unwinding = 0x2 | 0x4;
    const auto flags = record ? *reinterpret_cast<const std::uint32_t*>(static_cast<const std::uint8_t*>(record) + 4) : 0;
    if (!(flags & unwinding) || !establisher) return 1;
    if (dispatcher) {
        // DISPATCHER_CONTEXT: ControlPc at 0, ImageBase at 8, FunctionEntry at
        // 0x10 (BeginAddress first). Before after_marker_ready the thunk has not
        // stored its frame at [rbp-8]: nothing of this call is linked yet.
        const auto* d = static_cast<const std::uint8_t*>(dispatcher);
        std::uint64_t pc = 0, base = 0; const std::uint32_t* entry = nullptr;
        std::memcpy(&pc, d, 8); std::memcpy(&base, d + 8, 8); std::memcpy(&entry, d + 0x10, 8);
        if (!entry || pc < base + entry[0] + after_marker_ready) return 1;
    }
    auto* frame = *reinterpret_cast<AfterFrame* const*>(static_cast<const std::uint8_t*>(establisher) - 8);
    if (!frame) return 1;
    auto* rule = reinterpret_cast<Rule*>(static_cast<std::uintptr_t>(frame->rule));
    // `unwind = true`: restore what this call saved, without a result.
    if (rule && rule->unwind && rule->entry_phase() && frame->matched)
        return_phase(rule, frame, reinterpret_cast<std::uintptr_t>(establisher) + 8, true);
    pop_calls(frame);
    return 1;  // ExceptionContinueSearch
}
std::size_t live_calls(const Cells* cells) noexcept { return linked_calls(cells); }
void write_after_unwind(std::uint8_t* page, std::size_t code_size) noexcept {
    // Prologue: push rbp (ends at 1); mov rbp, rsp (ends at 4). RBP is the frame
    // register from then on, so the later sub/and need no unwind codes.
    // With UNW_FLAG_UHANDLER the handler (a jump stub in this page to
    // bsx_rules_after_unwind) runs when an exception unwinds through the thunk.
#if defined(_WIN32)
    constexpr std::uint8_t flags = 0x11;  // version 1, UNW_FLAG_UHANDLER
#else
    constexpr std::uint8_t flags = 0x01;  // version 1, no handler
#endif
    const std::uint8_t info[] = {
        flags,
        0x04,        // prologue size
        0x02,        // two unwind codes
        0x05,        // frame register RBP, offset 0
        0x04, 0x03,  // at 4: UWOP_SET_FPREG
        0x01, 0x50,  // at 1: UWOP_PUSH_NONVOL RBP
    };
    std::memcpy(page + after_unwind_offset, info, sizeof info);
#if defined(_WIN32)
    const std::uint32_t handler_rva = static_cast<std::uint32_t>(after_handler_offset);
    std::memcpy(page + after_unwind_offset + sizeof info, &handler_rva, sizeof handler_rva);
    Emitter stub{page + after_handler_offset};
    stub.bytes({0x48, 0xB8}); stub.u64(reinterpret_cast<std::uintptr_t>(&bsx_rules_after_unwind));  // mov rax, handler
    stub.bytes({0xFF, 0xE0});                                                                       // jmp rax
#endif
    const std::uint32_t function[] = {0, static_cast<std::uint32_t>(code_size), static_cast<std::uint32_t>(after_unwind_offset)};
    std::memcpy(page + after_function_offset, function, sizeof function);
}

std::string parse_operand(std::string_view t, bool for_condition, Operand& out) {
    out = {};
    if (!t.empty() && t.front() == '[') {
        const auto close = t.rfind(']');
        if (close == t.npos || close + 1 >= t.size() || t[close + 1] != '.')
            return "memory operand must look like [rcx+0x10].u32 or [[rcx+0x68]+0x40].f32";
        const auto type = t.substr(close + 2);
        if (type.substr(0, 3) == "str") {
            out.is_string = true; out.width = Width::b8; out.is_unsigned = true;
            if (type.size() > 3) {  // `.str192`: read at most 192 bytes
                unsigned n = 0;
                const auto digits = type.substr(3);
                const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), n);
                if (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || n < 1 || n > max_scan)
                    return "text length must be 1 to 256, as in [rcx+0x10].str192";
                out.scan = static_cast<std::uint16_t>(n);
            }
        }
        else if (!parse_memory_type(type, out.width, out.is_unsigned))
            return "memory type must be u8, u16, u32, u64, i8, i16, i32, i64, f32, f64 or str";
        if (auto e = parse_address(t.substr(1, close - 1), out); !e.empty()) return e;
        out.place = Place::mem; out.offset = out.offsets[0]; out.writable = !out.is_string;
        if (out.is_string && !for_condition) return "text (`.str`) can only be checked with contains or excludes";
        return {};
    }
    if (t.size() > 2 && t[0] == '&' && t[1] == '[') {
        // &[rcx+0x10]: the address itself, for comparing pointers.
        if (!for_condition) return "an address (&[...]) can be read but never changed";
        const auto close = t.rfind(']');
        if (close != t.size() - 1) return "an address operand must look like &[rcx+0x10] (no type)";
        if (auto e = parse_address(t.substr(2, close - 2), out); !e.empty()) return e;
        out.place = Place::address; out.width = Width::b64; out.is_unsigned = true; out.writable = false;
        out.offset = out.offsets[0];
        return {};
    }
    if (t.size() > 2 && t[0] == '%' && t[1] == '%') {
        // %%N: temporary N of the innermost live `context = true` call of this script.
        const auto dot = t.find('.');
        const auto digits = t.substr(2, dot == t.npos ? t.npos : dot - 2);
        unsigned n = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        if (digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || n >= temp_count)
            return "call temporary must be %%0 to %%7, optionally with a type such as %%1.f32";
        out.width = Width::b64; out.is_unsigned = false;
        if (dot != t.npos && !parse_memory_type(t.substr(dot + 1), out.width, out.is_unsigned))
            return "cell type must be u8, u16, u32, u64, i8, i16, i32, i64, f32 or f64";
        out.place = Place::call_temp; out.reg = static_cast<std::uint8_t>(n);
        return {};
    }
    if (!t.empty() && (t.front() == '$' || t.front() == '%' || t.front() == '^')) {
        const auto dot = t.find('.');
        const auto digits = t.substr(1, dot == t.npos ? t.npos : dot - 1);
        unsigned n = 0;
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        const bool temp = t.front() == '%', thread = t.front() == '^';
        if (digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() ||
            n >= (temp ? temp_count : thread ? thread_cell_count : cell_count))
            return temp ? "temporary must be %0 to %7, optionally with a type such as %1.f32"
                 : thread ? "thread cell must be ^0 to ^7, optionally with a type such as ^1.u32"
                        : "cell must be $0 to $15, optionally with a type such as $3.f32";
        out.width = Width::b64; out.is_unsigned = false;
        if (dot != t.npos && !parse_memory_type(t.substr(dot + 1), out.width, out.is_unsigned))
            return "cell type must be u8, u16, u32, u64, i8, i16, i32, i64, f32 or f64";
        out.place = temp ? Place::temp : thread ? Place::thread : Place::cell; out.reg = static_cast<std::uint8_t>(n);
        return {};
    }
    if (t.size() > 3 && t[0] == '#') {
        // #T[key].F[.type]: field F of the row whose key is the value of `key`.
        const auto open = t.find('[');
        std::size_t close = t.npos;
        for (std::size_t i = open, depth = 0; open != t.npos && i < t.size(); ++i) {
            if (t[i] == '[') ++depth;
            else if (t[i] == ']' && --depth == 0) { close = i; break; }
        }
        const auto bad = "table operand must look like #0[rcx].1 or #2[%0].0.f32 (table 0 to 3, field 0 to 3)";
        if (open != 2 || close == t.npos || close + 2 >= t.size() || t[close + 1] != '.' || t[1] < '0' || t[1] > '3') return bad;
        Operand key;
        // A key is the whole 64-bit register or slot; a type such as %0.u32 would be ignored, so it is refused.
        if (t[3] != '[' && t.substr(3, close - 3).find('.') != t.npos) return "table key takes no type: use #0[%0].1, not #0[%0.u32].1";
        if (auto e = parse_operand(t.substr(3, close - 3), true, key); !e.empty()) return "table key: " + e;
        const bool slot = slot_place(key.place);
        if (!(slot || (key.place == Place::gpr && key.width == Width::b64)))
            return "table key must be a 64-bit register or a cell, such as #0[rcx].1 or #0[%0].1";
        const auto rest = t.substr(close + 2);
        if (rest[0] < '0' || rest[0] > '3' || (rest.size() > 1 && rest[1] != '.')) return bad;
        out.width = Width::b64; out.is_unsigned = false;
        if (rest.size() > 1 && !parse_memory_type(rest.substr(2), out.width, out.is_unsigned))
            return "table field type must be u8, u16, u32, u64, i8, i16, i32, i64, f32 or f64";
        out.place = Place::table; out.reg = static_cast<std::uint8_t>(t[1] - '0');
        out.lane = static_cast<std::uint8_t>(rest[0] - '0');
        out.key_place = key.place; out.key_reg = key.reg;
        return {};
    }
    if (t == "buf") {
        if (!for_condition) return "buf (the call buffer's address) can be read but never changed";
        out.place = Place::buffer_address; out.width = Width::b64; out.is_unsigned = true; out.writable = false;
        return {};
    }
    if (t.size() > 4 && t.substr(0, 4) == "buf[") {
        // buf[0x10].u32, buf[%1].u64 or buf[%1+8].f32: bytes of the call buffer.
        const auto bad = "buffer operand must look like buf[0x10].u32, buf[%1].u64 or buf[%1+8].f32";
        const auto close = t.find(']');
        if (close == t.npos || close + 2 >= t.size() || t[close + 1] != '.') return bad;
        auto inside = t.substr(4, close - 4);
        std::string_view index, constant = inside;
        if (!inside.empty() && (inside[0] == '%' || inside[0] == '$' || inside[0] == '^')) {
            const auto plus = inside.find('+');
            index = inside.substr(0, plus);
            constant = plus == inside.npos ? std::string_view{} : inside.substr(plus + 1);
            Operand k;
            if (index.find('.') != index.npos) return "buffer index takes no type: use buf[%1+8].u32, not buf[%1.u32+8].u32";
            if (auto e = parse_operand(index, true, k); !e.empty()) return "buffer index: " + e;
            if (!slot_place(k.place)) return bad;
            out.key_place = k.place; out.key_reg = k.reg;
        } else out.key_place = Place::gpr;  // no index slot
        std::uint64_t value = 0;
        if (!constant.empty()) {
            int base = 10;
            if (constant.size() > 2 && constant[0] == '0' && (constant[1] == 'x' || constant[1] == 'X')) { base = 16; constant.remove_prefix(2); }
            const auto parsed = std::from_chars(constant.data(), constant.data() + constant.size(), value, base);
            if (constant.empty() || parsed.ec != std::errc{} || parsed.ptr != constant.data() + constant.size()) return bad;
        } else if (index.empty()) return bad;
        if (value >= call_buffer_size) return "buffer offset must be below 0x800";
        out.offset = static_cast<std::int32_t>(value);
        if (!parse_memory_type(t.substr(close + 2), out.width, out.is_unsigned))
            return "memory type must be u8, u16, u32, u64, i8, i16, i32, i64, f32 or f64";
        out.place = Place::buffer;
        return {};
    }
    if (t == "depth") {
        if (!for_condition) return "depth (the live `context` calls of this script on this thread) can be read but never changed";
        out.place = Place::depth; out.width = Width::b64; out.is_unsigned = true; out.writable = false;
        return {};
    }
    if (t == "tick" || t == "tick_us") {
        if (!for_condition) return std::string(t) + " (time since boot) can be read but never changed";
        out.place = t == "tick" ? Place::tick : Place::tick_us;
        out.width = Width::b64; out.is_unsigned = true; out.writable = false;
        return {};
    }
    if (t.size() > 3 && t.substr(0, 3) == "xmm") {
        const auto dot = t.find('.');
        if (dot == t.npos) return "xmm operand needs a lane type, for example xmm0.f32 or xmm1.f64";
        unsigned n = 0;
        const auto digits = t.substr(3, dot - 3);
        const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), n);
        if (digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || n > 15)
            return "xmm register must be xmm0 to xmm15";
        auto lane = t.substr(dot + 1);
        unsigned index = 0;
        if (const auto open = lane.find('['); open != lane.npos) {
            // xmm0.f32[2]: one lane of a packed register (f32: 0..3, f64: 0..1).
            const auto digits = lane.substr(open + 1, lane.size() - open - 2);
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), index);
            if (lane.back() != ']' || digits.empty() || parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size())
                return "xmm lane must look like xmm0.f32[2]";
            lane = lane.substr(0, open);
        }
        if (lane == "f32") out.width = Width::f32;
        else if (lane == "f64") out.width = Width::f64;
        else return "xmm lane type must be f32 or f64";
        if (index > (out.width == Width::f32 ? 3u : 1u)) return "xmm lane must be 0 to 3 for f32 or 0 to 1 for f64";
        out.lane = static_cast<std::uint8_t>(index);
        out.place = Place::xmm; out.reg = static_cast<std::uint8_t>(n);
        return {};
    }
    auto name = t;
    if (name.size() > 2 && name.substr(name.size() - 2) == ":u") { out.is_unsigned = true; name.remove_suffix(2); }
    if (!parse_gpr(name, out.reg, out.width))
        return "unknown operand `" + std::string(t) + "` (use rax..r15, eax..r15d, ax..r15w, al..r15b, xmm0.f32, xmm0.f32[1], [reg+off].type, $0..$15, tick or tick_us)";
    out.place = Place::gpr;
    if (out.reg == rsp) {
        if (!for_condition) return "rsp can be read in conditions but never changed";
        out.writable = false;
    }
    if (out.reg == element_reg) {
        if (!for_condition) return "@ (the current list element's address) can be read but never changed";
        out.writable = false;
    }
    return {};
}
std::string parse_op(std::string_view t, Op& out) {
    if (t == "set") out = Op::set; else if (t == "add") out = Op::add; else if (t == "mul") out = Op::mul; else if (t == "div") out = Op::div;
    else if (t == "min") out = Op::min; else if (t == "max") out = Op::max; else if (t == "sub") out = Op::sub;
    else if (t == "and") out = Op::bit_and; else if (t == "or") out = Op::bit_or; else if (t == "xor") out = Op::bit_xor;
    else if (t == "sqrt") out = Op::sqrt; else if (t == "cas") out = Op::cas;
    else if (t == "remove") out = Op::remove; else if (t == "copy16") out = Op::copy16;
    else return "operation must be set, add, sub, mul, div, min, max, and, or, xor, sqrt, cas, copy16 or remove, or a comparison (==, ~=, <, <=, >, >=, absent, present) that stops the operations unless it holds";
    return {};
}
std::string parse_cmp(std::string_view t, Cmp& out) {
    if (t == "==") out = Cmp::eq; else if (t == "~=" || t == "!=") out = Cmp::ne; else if (t == "<") out = Cmp::lt;
    else if (t == "<=") out = Cmp::le; else if (t == ">") out = Cmp::gt; else if (t == ">=") out = Cmp::ge;
    else if (t == "contains") out = Cmp::contains; else if (t == "excludes") out = Cmp::excludes;
    else if (t == "absent") out = Cmp::absent; else if (t == "present") out = Cmp::present;
    else return "comparison must be ==, ~=, <, <=, >, >=, contains, excludes, absent or present";
    return {};
}
std::string check_integer(const Operand& o, Op op, std::uint64_t bits, bool negative) {
    if (op == Op::add || op == Op::sub) return {};  // any int64 delta; the result saturates
    if (bit_op(op)) return {};                       // a bit mask; only the operand's low bits matter  // any int64 delta; the result saturates
    if (o.is_unsigned) {
        if (negative) return "value is negative but the operand is unsigned";
        if (bits > umax(o.width)) return "value does not fit the operand's size";
        return {};
    }
    const auto v = static_cast<std::int64_t>(bits);
    if (!negative && bits > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)()))
        return "value does not fit a signed operand (add :u for unsigned)";
    if (v < smin(o.width) || v > smax(o.width)) return "value does not fit the operand's size";
    return {};
}
namespace {
int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}
std::string hex_bytes(const std::uint8_t* b, const std::uint8_t* mask, std::size_t n) {
    static const char digits[] = "0123456789ABCDEF";
    std::string out;
    for (std::size_t i = 0; i < n; ++i) {
        if (i) out += ' ';
        if (mask && !mask[i]) { out += "??"; continue; }
        out += digits[b[i] >> 4]; out += digits[b[i] & 15];
    }
    return out;
}
} // namespace
std::string parse_expect(std::string_view t, Rule& r) {
    std::size_t n = 0, i = 0;
    while (i < t.size()) {
        if (t[i] == ' ') { ++i; continue; }
        if (i + 1 >= t.size() || (i + 2 < t.size() && t[i + 2] != ' '))
            return "`expect` must be hex byte pairs separated by spaces, such as \"C5 FA 11 83 ?? 01 00 00\"";
        if (n == max_expect) return "`expect` holds at most 32 bytes";
        if (t[i] == '?' && t[i + 1] == '?') { r.expect[n] = 0; r.expect_mask[n] = 0; }
        else {
            const int hi = hex_digit(t[i]), lo = hex_digit(t[i + 1]);
            if (hi < 0 || lo < 0) return "`expect` byte " + std::to_string(n + 1) + " is not hex or ??";
            r.expect[n] = static_cast<std::uint8_t>(hi * 16 + lo); r.expect_mask[n] = 0xFF;
        }
        ++n; i += 2;
    }
    if (!n) return "`expect` is empty";
    if (r.expect_mask[0] == 0) return "`expect` must start with a fixed byte, not ??";
    r.expect_size = n;
    return {};
}
std::string check_expect(const Rule& r, const std::uint8_t* bytes) {
    for (std::size_t i = 0; i < r.expect_size; ++i)
        if ((bytes[i] & r.expect_mask[i]) != r.expect[i])
            return "the game's bytes differ from `expect` (expected " +
                   hex_bytes(r.expect.data(), r.expect_mask.data(), r.expect_size) + ", found " +
                   hex_bytes(bytes, nullptr, r.expect_size) + ")";
    return {};
}
} // namespace bsx::lua::rules
