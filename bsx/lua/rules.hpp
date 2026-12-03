// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// Native-tier hook rules (`cdal.rule`): a short, declarative list of register,
// memory and cell operations that runs inside one CDAL mid hook. Compiled here, applied by the
// hook with no Lua, allocation, lock or log. See bsx/lua/HOOK_RULES.md.
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace bsx::lua::rules {

// Same layout as cdal_context / SafetyHook's x64 context; cdal_adapter.cpp
// checks it with static_asserts so this header needs no CDAL include.
union Xmm { std::uint8_t u8[16]; std::uint32_t u32[4]; std::uint64_t u64[2]; float f32[4]; double f64[2]; };
struct Context {
    Xmm xmm[16];
    std::uintptr_t rflags, r15, r14, r13, r12, r11, r10, r9, r8, rdi, rsi, rdx, rcx, rbx, rax, rbp;
    std::uintptr_t rsp, trampoline_rsp, rip;
};

enum class Width : std::uint8_t { b8, b16, b32, b64, f32, f64 };
// mem: [reg+off], up to three levels of pointer chain. cell: one of the
// script's 16 shared 64-bit cells ($0..$15). tick: milliseconds since boot.
// tick_us: microseconds since boot (high-resolution counter).
// temp: one of 8 scratch values (%0..%7) that live for one call of the rule.
// address: the address a memory operand names (&[rcx+0x10]), not the value there.
// thread: one of 8 thread cells (^0..^7): per game thread and per script, zero
// until written, kept across calls on that thread.
// table: one field of a keyed table row (#0[rcx].1), see Cells::Table.
// call_temp: %%0..%%7, the temporaries of the innermost live `context = true`
// after-call of this script on this thread. depth: how many such calls are live.
// buffer: buf[OFF].type, bytes of the innermost live `buffer = true` call's
// buffer (OFF a constant or a slot, bounds-checked); buffer_address: `buf`.
enum class Place : std::uint8_t { gpr, xmm, mem, cell, tick, tick_us, temp, address, thread, table, call_temp, depth, buffer, buffer_address };
inline bool slot_place(Place p) { return p == Place::cell || p == Place::temp || p == Place::thread || p == Place::call_temp; }
constexpr std::size_t max_depth = 3, cell_count = 16, temp_count = 8, max_text = 32, max_scan = 256;
constexpr std::size_t thread_cell_count = 8, thread_scripts = 4;  // a thread keeps cells for 4 scripts at once
constexpr std::size_t table_count = 4, table_rows = 64, table_fields = 4;
struct Operand {
    Place place = Place::gpr;
    Width width = Width::b64;
    bool is_unsigned = false;
    bool writable = true;          // false for rsp, tick and tick_us
    std::uint8_t reg = 0;          // Context register index (see rules.cpp), xmm number or cell number
    std::uint8_t lane = 0;         // xmm lane: 0..3 for f32, 0..1 for f64
    // Memory: address = reg + offsets[0]; then for each next level, the
    // pointer read there plus offsets[k]. `offset` is offsets[0].
    std::uint8_t depth = 0;
    std::array<std::int32_t, max_depth> offsets{};
    std::int32_t offset = 0;
    bool is_string = false;        // `.str`: the bytes at the address, up to NUL (max_scan bytes)
    std::uint16_t scan = max_scan;  // `.strN`: read at most N bytes (1 to max_scan)
    // Table operands (#T[key].F): reg is the table, lane the field, and the
    // key is read from this register or slot each time.
    Place key_place = Place::gpr;
    std::uint8_t key_reg = 0;
    bool is_float() const { return width == Width::f32 || width == Width::f64; }
};
// cas: compare-and-exchange on aligned u32/u64 memory; writes the value only if
// the memory still holds Action::expected, as one atomic step.
// remove: deletes a keyed table row (no value). copy16: copies 16 bytes from
// the source memory or buffer to the target with one 16-byte store.
enum class Op : std::uint8_t { set, add, mul, min, max, sub, bit_and, bit_or, bit_xor, div, sqrt, cas, remove, copy16 };
// contains / excludes: a case-sensitive substring test on a `.str` memory operand.
// absent / present: whether a keyed table has a row for the key (no value).
enum class Cmp : std::uint8_t { eq, ne, lt, le, gt, ge, contains, excludes, absent, present };

// Values are 64-bit atomics: a double's bits when `real`, otherwise integer
// bits (int64 for signed operands and for add deltas, uint64 for unsigned).
// When `from_operand` is set, the value is read from `source` each time the
// rule runs instead of `value`. Fixed when the rule is compiled.
struct Action {
    Operand operand;
    Op op = Op::set;
    bool real = false;
    std::atomic<std::uint64_t> value{0};
    bool from_operand = false;
    Operand source;
    // A check step ({operand, "<", value} among the operations): when it does
    // not hold, the rule's remaining operations are skipped. Index into
    // Rule::conditions (check steps fill it from the end).
    std::int8_t check = -1;
    // `cas`: the value the memory must still hold (a constant or an operand).
    struct Expected {
        std::atomic<std::uint64_t> value{0};
        bool from_operand = false;
        Operand source;
    } expected;
};
struct Condition {
    Operand operand;
    Cmp cmp = Cmp::eq;
    bool real = false;
    std::atomic<std::uint64_t> value{0};
    bool from_operand = false;
    Operand source;
    std::array<char, max_text> text{};  // contains/excludes: the substring, fixed when compiled
    std::size_t text_size = 0;
};
// A script's shared state: every rule of one script points at the same cells.
// `id` tells the script's thread cells apart; it is never reused in a process.
struct Cells {
    Cells() noexcept;
    std::array<std::atomic<std::uint64_t>, cell_count> v{};
    std::uint64_t id;
    // Keyed tables #0..#3: 64 rows of {key, 4 fields}. A write to an absent key
    // takes an empty row or replaces the least recently used one (zeroed). A
    // read of an absent key fails. Each table has a try-lock, taken at a rule
    // phase's first access to the table and kept until that phase ends, so one
    // phase's reads, checks and changes to a table happen as one step. A call
    // that finds it busy fails that read or write instead of waiting. With
    // `keep` (cdal.table_keep), a full table refuses new keys instead of
    // replacing a row; `remove` frees a row.
    struct Table {
        std::atomic_flag busy = ATOMIC_FLAG_INIT;
        std::atomic<bool> keep{false};
        std::atomic<std::size_t> rows{table_rows};  // cdal.table_rows: 1 to table_rows in use
        std::uint64_t clock = 0;
        std::uint64_t key[table_rows]{}, used[table_rows]{};  // used == 0: empty row
        std::uint64_t field[table_rows][table_fields]{};
    };
    std::array<Table, table_count> tables;
};
// What a rule's slots refer to while it runs: the script's cells and this call's temporaries.
struct Store { Cells* cells; std::uint64_t* temps; };

constexpr std::size_t max_actions = 32, max_conditions = 32, max_rules_per_script = 32, max_expect = 32;
// `each`: the per-element operations walk at most max_each elements, each
// `stride` bytes (1 to max_stride) apart. `@` (Operand::reg element_reg) is
// the current element's address while they run.
constexpr std::size_t max_each = 1024, max_stride = 0x10000;
// `context` calls form a per-thread list through their AfterFrames (no
// capacity limit); a lookup walks at most max_calls entries and fails beyond.
constexpr std::size_t max_calls = 64;
constexpr std::size_t call_buffer_size = 0x800;  // `buffer = true`: bytes per call
constexpr std::uint8_t element_reg = 16;

struct Rule {
    std::array<Action, max_actions> actions;
    std::array<Condition, max_conditions> conditions;
    std::size_t action_count = 0, condition_count = 0;
    // `before` (after rules only): actions[0..before_count) run when the
    // function is entered, actions[before_count..action_count) when it returns.
    std::size_t before_count = 0;
    std::size_t check_count = 0;       // check steps, at conditions[max_conditions - check_count ..]
    bool stop_on_failure = false;      // `stop_on_failure`: a change that fails skips the later ones
    // `each`: actions[before_count .. before_count + each_count) run once per list
    // element (a false check step skips to the next element), before the rest of
    // `set`. The list starts at each_list's value; each_size is a count, or with
    // each_by_end the end address (one past the last element).
    std::size_t each_count = 0;
    Operand each_list, each_size;
    bool each_by_end = false;
    bool each_at_entry = false;        // `each = {..., entry = true}` (after rules): walk at entry, after `before`
    std::uint32_t each_stride = 0, each_max = 0;
    bool returns = false;              // `ret`: actions[0] is the return register
    std::uintptr_t return_target = 0;  // a `ret` instruction, set by the installer
    bool after = false;                // `after`: runs when the function returns (see after_return)
    // `context = true` (after rules): every call is linked into this thread's
    // call list at entry and marked when it passes `when`, so rules inside it
    // reach its temporaries as %%N and count it in `depth`. An unmarked call
    // (paused, `when` false, `before` failed) still hides older calls: %%N,
    // buf and depth then fail. It is unlinked at return or when an exception
    // unwinds through the thunk. Conditions are checked at entry.
    bool context = false;
    bool buffer = false;  // `buffer = true` (needs context): each call gets a zeroed call_buffer_size-byte buffer
    // `unwind = true`: when an exception unwinds through a matched call, the
    // return phase still runs (without a result), so saved values are restored.
    bool unwind = false;
    bool entry_phase() const { return before_count || context || each_at_entry; }
    bool jumps = false;                // `jump`: continue at site + jump_offset
    std::int64_t jump_offset = 0;
    std::uintptr_t jump_target = 0;    // set by the installer
    std::shared_ptr<Cells> cells;      // the script's cells; may be null when no operand uses them
    std::atomic<bool> enabled{true};
    std::atomic<bool> host_paused{false};
    std::atomic<std::uint64_t> hits{0};
    // `expect`: the game's original bytes at the hook address, checked by the
    // installer before hooking. A zero mask byte is a `??` wildcard.
    std::array<std::uint8_t, max_expect> expect{}, expect_mask{};
    std::size_t expect_size = 0;
};

// Runs in the game's thread inside the mid hook. Never throws or faults:
// memory condition reads are guarded and an unreadable address fails the test.
void apply(Rule&, Context&) noexcept;

// `after = true` rules on a function ID. The installer hooks the function with
// a small generated thunk (CDAL function hook): it saves the entry arguments,
// calls the next function in CDAL's chain with the same arguments (and 16
// stack argument slots), then calls after_return with this frame, and returns
// the (possibly changed) RAX and XMM0. In the rule, rcx/rdx/r8/r9 and
// xmm1..xmm3 are the ENTRY arguments, rsp is the entry stack pointer (so
// [rsp+0x28] is the fifth argument), rax and xmm0 are the RESULT.
// With `before` operations the thunk first calls after_entry, which checks the
// conditions on the entry values, runs the `before` operations and may change
// the arguments the function receives; the `set` operations then run at return
// only for that call, sharing its temporaries (%0..%7).
struct AfterFrame {
    std::uint64_t rcx, rdx, r8, r9;
    Xmm xmm0, xmm1, xmm2, xmm3;  // entry
    std::uint64_t rax;           // result
    std::uint64_t stack_args;    // the thunk's private copy of stack arguments 5..20, or 0
    Xmm result_xmm0;
    std::uint64_t temps[temp_count];  // shared by the before and after phases of one call
    std::uint64_t matched;            // set by after_entry when the conditions passed
    std::uint64_t buffer;             // the thunk's call_buffer_size-byte buffer, or 0
    // The argument registers as the caller passed them, kept by after_entry
    // before `before` changes the forwarded ones: the return phase sees these,
    // so a value saved through an argument pointer is restored to the same object.
    std::uint64_t entry_rcx, entry_rdx, entry_r8, entry_r9;
    Xmm entry_xmm1, entry_xmm2, entry_xmm3;
    std::uint64_t rule;               // the Rule, stored by the thunk (for the unwind handler)
    std::uint64_t prev;               // `context`: the next outer AfterFrame on this thread's list
    std::uint64_t cells;              // `context`: the Cells of the rule that linked it
    std::uint64_t marked;             // `context`: 1 when the call passed `when` (and `before`)
};
static_assert(sizeof(AfterFrame) == 0x140, "after frame layout used by the thunk");
static_assert(offsetof(AfterFrame, rule) == 0x120, "the thunk stores the rule here");
static_assert(offsetof(AfterFrame, stack_args) == 0x68, "the thunk stores the stack-argument copy here");
static_assert(offsetof(AfterFrame, buffer) == 0xC8, "the thunk stores the call buffer here");
#if defined(_WIN32) || !(defined(__GNUC__) || defined(__clang__))
#define BSX_RULES_MSABI
#else
#define BSX_RULES_MSABI __attribute__((ms_abi))
#endif
extern "C" void BSX_RULES_MSABI bsx_rules_after_return(Rule* rule, AfterFrame* frame, std::uintptr_t entry_rsp) noexcept;
extern "C" void BSX_RULES_MSABI bsx_rules_after_entry(Rule* rule, AfterFrame* frame, std::uintptr_t entry_rsp) noexcept;
// Called by Windows when an exception unwinds through an after thunk: pops
// the thunk's live calls (the AfterFrame address is kept at [rbp-8]).
extern "C" int BSX_RULES_MSABI bsx_rules_after_unwind(void* record, void* establisher, void* context, void* dispatcher) noexcept;
// How many `context` calls of these cells are linked on this thread, marked or not (for tests).
std::size_t live_calls(const struct Cells* cells) noexcept;
// Copies the 16 stack argument slots (arguments 5 to 20) for the thunk; on
// Windows it stops at the thread's stack base and passes missing slots as zero.
constexpr std::size_t after_stack_slots = 16;
extern "C" void BSX_RULES_MSABI bsx_rules_copy_stack(std::uint64_t* out, const std::uint64_t* in) noexcept;
// rcx, rdx, r8, r9 (any width) or xmm0..xmm3: what a `before` operation may change.
bool argument_register(const Operand&) noexcept;
// Whether an `after` rule can read this operand: at entry (`when` with
// `before`, and `before` itself) only rcx, rdx, r8, r9, rsp and xmm0..xmm3
// hold real values; at return also rax. Memory bases and table keys count.
// Empty when fine, else the reason.
// size: the bytes a direct (unchained) memory operand covers, if not its type's
// width; copy16 passes 16.
std::string after_operand_check(const Operand&, bool at_entry, std::size_t size = 0);
// Writes the thunk for `rule` into `out` (at least after_thunk_size bytes).
// `next_slot` is where CDAL stores the next function in its chain.
constexpr std::size_t after_thunk_size = 768;
static_assert(after_thunk_size <= 0x400, "the unwind data follows the thunk");
std::size_t build_after_thunk(std::uint8_t* out, std::uintptr_t next_slot, const Rule* rule) noexcept;
// x64 unwind data for a thunk at `page` (code_size bytes long): writes an
// UNWIND_INFO at page + after_unwind_offset and a RUNTIME_FUNCTION
// {begin, end, unwind} at page + after_function_offset, for RtlAddFunctionTable
// with base `page`. Without it, an exception or fault unwinding through the
// thunk could not reach the game's handlers.
constexpr std::size_t after_unwind_offset = 0x400, after_function_offset = 0x420, after_handler_offset = 0x440;
// The thunk stores its AfterFrame at [rbp-8] in the instruction ending at this
// offset; the unwind handler ignores the thunk at earlier addresses.
constexpr std::size_t after_marker_ready = 165;
void write_after_unwind(std::uint8_t* page, std::size_t code_size) noexcept;

// Parsing helpers for the Lua binding. Each returns an empty string on
// success, else a plain-English reason naming the part that is wrong.
std::string parse_operand(std::string_view text, bool for_condition, Operand& out);
std::string parse_op(std::string_view text, Op& out);
std::string parse_cmp(std::string_view text, Cmp& out);
// Whether a value for this operand/op is stored as a double.
inline bool real_value(const Operand& o, Op op) { return o.is_float() || op == Op::mul || op == Op::div || op == Op::sqrt; }
inline bool bit_op(Op op) { return op == Op::bit_and || op == Op::bit_or || op == Op::bit_xor; }
// Whether this operand needs the script's cells.
inline bool uses_cells(const Operand& o) { return o.place == Place::cell || o.place == Place::thread || o.place == Place::table; }
inline bool text_cmp(Cmp c) { return c == Cmp::contains || c == Cmp::excludes; }
inline bool presence_cmp(Cmp c) { return c == Cmp::absent || c == Cmp::present; }
// Range check for an integer value given as int64/uint64 bits. `negative`
// says the original number was below zero (int64 bits).
std::string check_integer(const Operand&, Op, std::uint64_t bits, bool negative);

// `expect` text: hex byte pairs separated by spaces, `??` for any byte, for
// example "C5 FA 11 83 ?? 01 00 00". Fills r.expect / expect_mask / expect_size.
std::string parse_expect(std::string_view text, Rule& r);
// Empty when bytes[0..expect_size) match, else "expected .. found ..".
std::string check_expect(const Rule& r, const std::uint8_t* bytes);

// The guarded read used by memory operands; replaceable in tests.
using GuardedRead = bool (*)(std::uintptr_t address, void* out, std::size_t size) noexcept;
void set_guarded_read(GuardedRead) noexcept;
// The guarded write used by memory targets: only committed, writable,
// non-executable pages, under SEH. Replaceable in tests.
using GuardedWrite = bool (*)(std::uintptr_t address, const void* in, std::size_t size) noexcept;
void set_guarded_write(GuardedWrite) noexcept;
// Source of `tick` (milliseconds since boot); replaceable in tests.
using TickSource = std::uint64_t (*)() noexcept;
void set_tick_source(TickSource) noexcept;
// Source of `tick_us` (microseconds since boot); replaceable in tests.
void set_microsecond_source(TickSource) noexcept;
// The current `tick` (milliseconds) or `tick_us` (microseconds), from the same
// sources the rules read; for Lua's cdal.tick.
std::uint64_t now(bool microseconds) noexcept;
} // namespace bsx::lua::rules
