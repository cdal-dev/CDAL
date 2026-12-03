// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Included by host_tests.cpp after native_tests.inc. Native-tier `cdal.rule`:
// the compiled engine on synthetic register contexts, then the Lua binding.
namespace rule_tests {
using namespace bsx::lua::rules;
Rule& compile(Rule& r, std::initializer_list<std::tuple<const char*, Op, double>> ops) {
    for (const auto& [name, op, value] : ops) {
        auto& a = r.actions[r.action_count++];
        CHECK(parse_operand(name, false, a.operand).empty());
        a.op = op; a.real = real_value(a.operand, op);
        std::uint64_t bits = 0;
        if (a.real) std::memcpy(&bits, &value, sizeof bits);
        else bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
        a.value = bits;
    }
    return r;
}
void condition(Rule& r, const char* name, Cmp cmp, double value) {
    auto& k = r.conditions[r.condition_count++];
    CHECK(parse_operand(name, true, k.operand).empty());
    k.cmp = cmp; k.real = k.operand.is_float();
    std::uint64_t bits = 0;
    if (k.real) std::memcpy(&bits, &value, sizeof bits);
    else bits = static_cast<std::uint64_t>(static_cast<std::int64_t>(value));
    k.value = bits;
}
// Makes action/condition `i` read its value from an operand instead of a constant.
template <class Entry> void from(Entry& e, const char* text) {
    CHECK(parse_operand(text, true, e.source).empty());
    e.from_operand = true;
}
std::uint64_t fake_tick() noexcept { return 1000; }
// A stand-in game function for after-call thunks: Windows x64 calling convention.
extern "C" std::uint64_t BSX_RULES_MSABI after_target(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d,
                                                      std::uint64_t e, std::uint64_t f) {
    return a + b * 10 + c * 100 + d * 1000 + e * 10000 + f * 100000;
}
extern "C" double BSX_RULES_MSABI after_float(double a, double b) { return a * b; }
using AfterInt = std::uint64_t (BSX_RULES_MSABI*)(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t);
using AfterFloat = double (BSX_RULES_MSABI*)(double, double);
#if defined(_MSC_VER) && defined(_M_X64)
// A stand-in game function that raises a structured exception: the after-call
// thunk's registered unwind data must let it unwind to the caller's handler.
extern "C" std::uint64_t after_raises(std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t, std::uint64_t) {
    RaiseException(0xE0425358u, 0, 0, nullptr);
    return 0;
}
// No C++ objects here: __try needs a frame without destructors.
int call_raising_thunk(AfterInt thunk) {
    __try { thunk(1, 2, 3, 4, 5, 6); return 0; }
    __except (GetExceptionCode() == 0xE0425358u ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) { return 1; }
}
#endif
std::uint8_t* executable_page() {
#if defined(_WIN32)
    return static_cast<std::uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
#else
    void* p = mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : static_cast<std::uint8_t*>(p);
#endif
}
}
void rules_engine() {
    using namespace rule_tests;
    Operand o;
    for (const char* good : {"rax", "eax", "ax", "al", "r8", "r15d", "r9w", "r10b", "sil", "eax:u", "xmm0.f32", "xmm15.f64"})
        CHECK(parse_operand(good, false, o).empty());
    for (const char* bad : {"", "rsp", "rip", "ah", "r7", "r16", "xmm16.f32", "xmm0", "xmm0.f16", "tick", "$16", "$", "$1.f16", "eax:s"})
        CHECK(!parse_operand(bad, false, o).empty());
    CHECK(parse_operand("rsp", true, o).empty() && !o.writable);
    CHECK(parse_operand("[rsp+0x28].u64", true, o).empty() && o.place == Place::mem && o.offset == 0x28 && o.is_unsigned);
    CHECK(parse_operand("[rcx-8].f32", true, o).empty() && o.offset == -8 && o.width == Width::f32);
    for (const char* bad : {"[ecx+4].u8", "[rcx+4]", "[rcx+zz].u8", "[rcx+4].u128", "[rcx+0x80000000].u8"})
        CHECK(!parse_operand(bad, true, o).empty());
    // Engine v2 operands: writable memory, pointer chains, cells and tick.
    CHECK(parse_operand("[rcx+0x10].u32", false, o).empty() && o.place == Place::mem && o.writable && o.depth == 1);
    CHECK(parse_operand("[[rcx+0x68]+0x40].u32", false, o).empty() && o.depth == 2 && o.offsets[0] == 0x68 && o.offsets[1] == 0x40 && o.offset == 0x68);
    CHECK(parse_operand("[[[rcx+8]+0x10]-0x20].f32", true, o).empty() && o.depth == 3 && o.offsets[2] == -0x20);
    CHECK(parse_operand("[[rcx]].u8", true, o).empty() && o.depth == 2 && o.offsets[0] == 0 && o.offsets[1] == 0);
    for (const char* bad : {"[[[[rcx+8]+8]+8]+8].u8", "[[rcx+8].u8", "[[rcx+8]]+8].u8", "[[ecx+8]+8].u8", "[[rcx+8]*2].u8"})
        CHECK(!parse_operand(bad, true, o).empty());
    CHECK(parse_operand("$15", false, o).empty() && o.place == Place::cell && o.reg == 15 && o.width == Width::b64 && !o.is_unsigned);
    CHECK(parse_operand("$3.f32", false, o).empty() && o.reg == 3 && o.width == Width::f32);
    CHECK(parse_operand("$0.u32", true, o).empty() && o.is_unsigned && o.width == Width::b32);
    CHECK(parse_operand("tick", true, o).empty() && o.place == Place::tick && !o.writable && o.is_unsigned);
    CHECK(parse_operand("tick_us", true, o).empty() && o.place == Place::tick_us && !o.writable && !parse_operand("tick_us", false, o).empty());
    CHECK(parse_operand("xmm3.f32[2]", false, o).empty() && o.place == Place::xmm && o.reg == 3 && o.lane == 2 && o.width == Width::f32);
    CHECK(parse_operand("xmm1.f64[1]", false, o).empty() && o.lane == 1 && o.width == Width::f64);
    for (const char* bad : {"xmm0.f32[4]", "xmm0.f64[2]", "xmm0.f32[", "xmm0.f32[]", "xmm0.f32[x]", "xmm0.f32[1"})
        CHECK(!parse_operand(bad, false, o).empty());
    Op op{}; Cmp cmp{};
    CHECK(parse_op("mul", op).empty() && op == Op::mul && !parse_op("pow", op).empty() && parse_op("div", op).empty() && op == Op::div);
    CHECK(parse_op("sub", op).empty() && op == Op::sub && parse_op("xor", op).empty() && op == Op::bit_xor);
    CHECK(parse_op("and", op).empty() && op == Op::bit_and && parse_op("or", op).empty() && op == Op::bit_or);
    CHECK(parse_cmp("~=", cmp).empty() && cmp == Cmp::ne && parse_cmp("!=", cmp).empty() && !parse_cmp("=", cmp).empty());
    CHECK(parse_operand("al", false, o).empty());
    CHECK(check_integer(o, Op::set, 127, false).empty() && !check_integer(o, Op::set, 128, false).empty());
    CHECK(check_integer(o, Op::add, 1000, false).empty());
    CHECK(parse_operand("al:u", false, o).empty() && check_integer(o, Op::set, 255, false).empty());
    CHECK(!check_integer(o, Op::set, static_cast<std::uint64_t>(-1), true).empty());

    {   // Integer widths follow x86: 32-bit writes clear the top half, 8/16-bit keep it.
        Rule r; compile(r, {{"eax", Op::set, 5}, {"bl", Op::add, 1}, {"cx", Op::set, -1}});
        Context c{}; c.rax = 0xFFFFFFFF00000000ull; c.rbx = 0x11220000000000FFull; c.rcx = 0xAAAA0000;
        apply(r, c);
        CHECK(c.rax == 5 && c.rbx == 0x1122000000000000ull && c.rcx == 0xAAAAFFFF);
        CHECK(r.hits == 1);
    }
    {   // bl was -1 (signed 8-bit): saturating add stops at 127. Unsigned saturates at 255/0.
        Rule r; compile(r, {{"bl", Op::add, 200}, {"dl:u", Op::add, 200}, {"esi:u", Op::add, -9}});
        Context c{}; c.rbx = 0x7F; c.rdx = 100; c.rsi = 5;
        apply(r, c);
        CHECK((c.rbx & 0xFF) == 0x7F && (c.rdx & 0xFF) == 255 && c.rsi == 0);
    }
    {   // mul takes fractional factors and truncates toward zero; min/max clamp.
        Rule r; compile(r, {{"eax", Op::mul, 2.5}, {"ebx", Op::mul, 0.5}, {"r8", Op::min, 10}, {"r9d", Op::max, -3}});
        Context c{}; c.rax = 3; c.rbx = static_cast<std::uint32_t>(-7); c.r8 = 99; c.r9 = static_cast<std::uint32_t>(-8);
        apply(r, c);
        CHECK(c.rax == 7 && static_cast<std::int32_t>(c.rbx) == -3 && c.r8 == 10 && static_cast<std::int32_t>(c.r9) == -3);
    }
    {   // Floats: lane 0 only; NaN inputs and non-finite results leave the register unchanged.
        Rule r; compile(r, {{"xmm0.f32", Op::mul, 0.25}, {"xmm1.f64", Op::add, 1.5}, {"xmm2.f32", Op::mul, 2}, {"xmm3.f32", Op::mul, 1e300}});
        Context c{}; c.xmm[0].f32[0] = 8; c.xmm[0].f32[1] = 9; c.xmm[1].f64[0] = 1;
        c.xmm[2].f32[0] = std::numeric_limits<float>::quiet_NaN(); c.xmm[3].f32[0] = 2;
        apply(r, c);
        CHECK(c.xmm[0].f32[0] == 2 && c.xmm[0].f32[1] == 9 && c.xmm[1].f64[0] == 2.5);
        CHECK(std::isnan(c.xmm[2].f32[0]) && c.xmm[3].f32[0] == (std::numeric_limits<float>::max)());
    }
    {   // Conditions gate everything, including the hit count; disabled rules do nothing.
        Rule r; compile(r, {{"eax", Op::set, 1}});
        condition(r, "edx", Cmp::eq, 3); condition(r, "xmm1.f32", Cmp::gt, 0.5);
        Context c{}; c.rdx = 4; c.xmm[1].f32[0] = 1; apply(r, c);
        CHECK(c.rax == 0 && r.hits == 0);
        c.rdx = 3; apply(r, c); CHECK(c.rax == 1 && r.hits == 1);
        r.enabled = false; c.rax = 0; apply(r, c); CHECK(c.rax == 0 && r.hits == 1);
    }
    {   // Memory conditions read [reg+off]; an unreadable address is simply false.
        struct Obj { std::uint32_t pad; std::uint32_t kind; float scale; } obj{0, 7, 0.5f};
        Rule r; compile(r, {{"eax", Op::set, 9}});
        condition(r, "[rcx+4].u32", Cmp::eq, 7); condition(r, "[rcx+8].f32", Cmp::lt, 1);
        Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(&obj); apply(r, c); CHECK(c.rax == 9);
        c.rax = 0; obj.kind = 8; apply(r, c); CHECK(c.rax == 0);
        c.rcx = 16; apply(r, c); CHECK(c.rax == 0);  // guarded: no fault at address 0x14
        Rule s; compile(s, {{"eax", Op::set, 1}}); condition(s, "[rsp-8].i8", Cmp::eq, -2);
        std::int8_t below[16]{}; below[0] = -2;
        Context d{}; d.rsp = reinterpret_cast<std::uintptr_t>(&below[8]); apply(s, d); CHECK(d.rax == 1);
    }
    {   // `ret` sets the return register and resumes at the return stub.
        Rule r; compile(r, {{"eax", Op::set, 1}}); r.returns = true; r.return_target = 0x1234;
        Context c{}; c.rip = 0x5000; apply(r, c); CHECK(c.rax == 1 && c.rip == 0x1234);
        condition(r, "ecx", Cmp::ne, 0); c = {}; c.rip = 0x5000; apply(r, c); CHECK(c.rax == 0 && c.rip == 0x5000);
    }
    {   // Pointer chains read through each level; a null link fails the condition.
        struct Leaf { std::uint32_t pad[0x10]; std::uint32_t hp; } leaf{}; leaf.hp = 50;
        struct Mid { std::uint8_t pad[0x68]; Leaf* leaf; } mid{}; mid.leaf = &leaf;
        Rule r; compile(r, {{"eax", Op::set, 1}}); condition(r, "[[rcx+0x68]+0x40].u32", Cmp::eq, 50);
        Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(&mid); apply(r, c); CHECK(c.rax == 1);
        mid.leaf = nullptr; c.rax = 0; apply(r, c); CHECK(c.rax == 0);
    }
    {   // Memory targets write through the guarded writer, chains included.
        struct Leaf { std::uint8_t pad[8]; float speed; std::int32_t count; } leaf{{}, 2.0f, 5};
        struct Root { std::uint8_t pad[0x10]; Leaf* leaf; } root{}; root.leaf = &leaf;
        Rule r; compile(r, {{"[[rbx+0x10]+8].f32", Op::mul, 1.5}, {"[[rbx+0x10]+0xC].i32", Op::add, -9}});
        Context c{}; c.rbx = reinterpret_cast<std::uintptr_t>(&root); apply(r, c);
        CHECK(leaf.speed == 3.0f && leaf.count == -4);
        root.leaf = nullptr; apply(r, c); CHECK(leaf.speed == 3.0f && r.hits == 2);  // null link: nothing written
#if defined(_WIN32)
        static const std::uint32_t read_only = 5;  // .rdata: the writer refuses non-writable pages
        Rule ro; compile(ro, {{"[rcx].u32", Op::set, 9}});
        Context d{}; d.rcx = reinterpret_cast<std::uintptr_t>(&read_only); apply(ro, d);
        CHECK(*static_cast<volatile const std::uint32_t*>(&read_only) == 5);
        Rule code; compile(code, {{"[rcx].u8", Op::set, 0xCC}});
        Context e{}; e.rcx = reinterpret_cast<std::uintptr_t>(&fake_tick); apply(code, e);  // never into code
        CHECK(*reinterpret_cast<const std::uint8_t*>(&fake_tick) != 0xCC);
#endif
    }
    {   // Operand values: copy one register into another, sub, and bit operations.
        Rule r; compile(r, {{"xmm0.f32", Op::set, 0}, {"eax", Op::add, 0}, {"ebx", Op::sub, 0}, {"ecx:u", Op::bit_and, 0xF0},
                            {"edx:u", Op::bit_or, 1}, {"esi:u", Op::bit_xor, 0xFF}, {"r8", Op::sub, 5}});
        from(r.actions[0], "xmm1.f32"); from(r.actions[1], "r9d"); from(r.actions[2], "r9d");
        Context c{}; c.xmm[1].f32[0] = 7.5f; c.rax = 10; c.rbx = 10; c.r9 = static_cast<std::uint32_t>(-3);
        c.rcx = 0x1234; c.rdx = 0x10; c.rsi = 0x0F; c.r8 = 2;
        apply(r, c);
        CHECK(c.xmm[0].f32[0] == 7.5f && c.rax == 7 && c.rbx == 13 && c.rcx == 0x30 && c.rdx == 0x11 && c.rsi == 0xF0);
        CHECK(static_cast<std::int64_t>(c.r8) == -3);
        Rule f; compile(f, {{"eax", Op::set, 0}, {"bl:u", Op::set, 0}}); from(f.actions[0], "xmm2.f64"); from(f.actions[1], "r10d");
        Context d{}; d.xmm[2].f64[0] = -2.9; d.r10 = 300; apply(f, d);
        CHECK(static_cast<std::int32_t>(d.rax) == -2 && (d.rbx & 0xFF) == 255);  // floats truncate, wide sources saturate
        Rule m; compile(m, {{"eax", Op::mul, 0}}); from(m.actions[0], "xmm3.f32");
        Context e{}; e.rax = 10; e.xmm[3].f32[0] = 0.5f; apply(m, e); CHECK(e.rax == 5);
    }
    {   // Cells: one script's rules share $0..$15; tick reads the clock; operand comparisons.
        auto cells = std::make_shared<Cells>();
        Rule store; compile(store, {{"$0", Op::set, 0}, {"$1.u64", Op::set, 0}, {"$2.f32", Op::set, 0}});
        from(store.actions[0], "eax"); from(store.actions[1], "tick"); from(store.actions[2], "xmm0.f32");
        Rule load; compile(load, {{"ebx", Op::set, 0}, {"xmm1.f32", Op::set, 0}}); from(load.actions[0], "$0"); from(load.actions[1], "$2.f32");
        condition(load, "tick", Cmp::le, 0); from(load.conditions[0], "$1.u64");
        store.cells = load.cells = cells;
        set_tick_source(&fake_tick);
        Context c{}; c.rax = static_cast<std::uint32_t>(-6); c.xmm[0].f32[0] = 1.25f;
        apply(store, c);
        CHECK(cells->v[0] == static_cast<std::uint64_t>(-6) && cells->v[1] == 1000);
        Context d{}; apply(load, d);
        CHECK(d.rbx == 0xFFFFFFFAull && d.xmm[1].f32[0] == 1.25f);
        cells->v[1] = 999; d = {}; apply(load, d); CHECK(d.rbx == 0 && load.hits == 1);  // tick 1000 > 999
        set_tick_source(nullptr);
        Rule none; compile(none, {{"eax", Op::set, 0}}); from(none.actions[0], "$0");  // no cells: nothing read
        Context e{}; e.rax = 4; apply(none, e); CHECK(e.rax == 4);
        Rule mixed; compile(mixed, {{"eax", Op::set, 1}}); condition(mixed, "ecx:u", Cmp::gt, 0); from(mixed.conditions[0], "edx");
        Context g{}; g.rcx = 1; g.rdx = static_cast<std::uint32_t>(-1); apply(mixed, g); CHECK(g.rax == 1);  // 1 > -1
        g.rax = 0; g.rcx = 0xFFFFFFFF; g.rdx = 5; apply(mixed, g); CHECK(g.rax == 1);
        g.rax = 0; g.rcx = 3; g.rdx = 5; apply(mixed, g); CHECK(g.rax == 0);
    }
    {   // Packed lanes: each lane reads and writes alone; tick_us reads the microsecond clock.
        Rule r; compile(r, {{"xmm0.f32[1]", Op::mul, 2}, {"xmm0.f32[3]", Op::set, 0}, {"xmm1.f64[1]", Op::add, 0.5}, {"$4.u64", Op::set, 0}});
        from(r.actions[1], "xmm2.f32[2]"); from(r.actions[3], "tick_us");
        set_microsecond_source([]() noexcept -> std::uint64_t { return 123456789; });
        Context c{}; c.xmm[0].f32[0] = 1; c.xmm[0].f32[1] = 3; c.xmm[0].f32[2] = 5; c.xmm[0].f32[3] = 7;
        c.xmm[1].f64[0] = 1; c.xmm[1].f64[1] = 2; c.xmm[2].f32[2] = 9.5f;
        r.cells = std::make_shared<Cells>();
        apply(r, c);
        set_microsecond_source(nullptr);
        CHECK(c.xmm[0].f32[0] == 1 && c.xmm[0].f32[1] == 6 && c.xmm[0].f32[2] == 5 && c.xmm[0].f32[3] == 9.5f);
        CHECK(c.xmm[1].f64[0] == 1 && c.xmm[1].f64[1] == 2.5 && r.cells->v[4] == 123456789u);
    }
    {   // v3: division, per-call temporaries, addresses and text checks.
        CHECK(parse_operand("%7.f32", false, o).empty() && o.place == Place::temp && o.reg == 7 && !parse_operand("%8", false, o).empty());
        CHECK(parse_operand("&[[rcx+8]+0x10]", true, o).empty() && o.place == Place::address && o.depth == 2 && !parse_operand("&[rcx+8]", false, o).empty());
        CHECK(!parse_operand("&[rcx+8].u32", true, o).empty());
        CHECK(parse_operand("[[rcx+0x68]+0x18].str", true, o).empty() && o.is_string && !parse_operand("[rcx].str", false, o).empty());
        CHECK(parse_cmp("contains", cmp).empty() && cmp == Cmp::contains && parse_cmp("excludes", cmp).empty() && cmp == Cmp::excludes);
        Rule r; compile(r, {{"%0.f32", Op::set, 0}, {"%0.f32", Op::div, 4}, {"xmm0.f32", Op::set, 0}, {"eax", Op::div, 0},
                            {"ebx", Op::div, 3}});
        from(r.actions[0], "xmm1.f32"); from(r.actions[2], "%0.f32"); from(r.actions[3], "ecx");
        Context c{}; c.xmm[1].f32[0] = 10; c.rax = 7; c.rcx = 0; c.rbx = static_cast<std::uint32_t>(-10);
        apply(r, c);
        CHECK(c.xmm[0].f32[0] == 2.5f && c.rax == 7 && static_cast<std::int32_t>(c.rbx) == -3);  // /0 leaves eax alone
        Context d{}; apply(r, d); CHECK(d.xmm[0].f32[0] == 0);  // temporaries start at 0 on every call
        struct Named { char pad[8]; const char* name; } named{{}, "chr/1_pc/rifle_reload_a"};
        Rule t; compile(t, {{"eax", Op::set, 1}});
        auto& k1 = t.conditions[t.condition_count++]; CHECK(parse_operand("[[rcx+8]].str", true, k1.operand).empty());
        k1.cmp = Cmp::contains; std::memcpy(k1.text.data(), "_reload_", 8); k1.text_size = 8;
        auto& k2 = t.conditions[t.condition_count++]; CHECK(parse_operand("[[rcx+8]].str", true, k2.operand).empty());
        k2.cmp = Cmp::excludes; std::memcpy(k2.text.data(), "/1_npc/", 7); k2.text_size = 7;
        condition(t, "&[rcx+8]", Cmp::eq, 0); from(t.conditions[2], "rdx");
        Context e{}; e.rcx = reinterpret_cast<std::uintptr_t>(&named); e.rdx = e.rcx + 8; apply(t, e); CHECK(e.rax == 1);
        named.name = "chr/1_pc/rifle_aim"; e.rax = 0; apply(t, e); CHECK(e.rax == 0);
        named.name = "chr/1_npc/rifle_reload_a"; e.rax = 0; apply(t, e); CHECK(e.rax == 0);
        named.name = "chr/1_pc/rifle_reload_a"; e.rdx = 0; e.rax = 0; apply(t, e); CHECK(e.rax == 0);
        char unterminated[max_scan + 8]; std::memset(unterminated, 'x', sizeof unterminated); named.name = unterminated;
        e.rdx = e.rcx + 8; apply(t, e); CHECK(e.rax == 0);  // no NUL within 256 bytes: false
    }
#if defined(_M_X64) || defined(__x86_64__)
    {   // `after`: the generated thunk calls the next function with the same arguments
        // (six, two on the stack), then the rule sees entry arguments and the result.
        auto* page = executable_page(); CHECK(page);
        static void* next = reinterpret_cast<void*>(&after_target);
        Rule r; compile(r, {{"rax", Op::add, 0}}); from(r.actions[0], "[rsp+0x30].u64"); r.after = true;
        condition(r, "rcx", Cmp::eq, 1); condition(r, "r9", Cmp::eq, 4);
        const auto size = build_after_thunk(page, reinterpret_cast<std::uintptr_t>(&next), &r);
        CHECK(size <= after_thunk_size);
        const auto thunk = reinterpret_cast<AfterInt>(page);
        CHECK(thunk(1, 2, 3, 4, 5, 6) == 654321u + 6u && r.hits == 1);  // + sixth argument
        CHECK(thunk(2, 2, 3, 4, 5, 6) == 654322u && r.hits == 1);       // check false: result unchanged
        auto* fpage = page + 2048;
        static void* fnext = reinterpret_cast<void*>(&after_float);
        Rule f; compile(f, {{"xmm0.f64", Op::mul, 0}}); from(f.actions[0], "xmm1.f64"); f.after = true;
        build_after_thunk(fpage, reinterpret_cast<std::uintptr_t>(&fnext), &f);
        CHECK(reinterpret_cast<AfterFloat>(fpage)(3.0, 2.0) == 12.0);  // result 6 times entry xmm1 (2)
    }
    {   // `before`: at entry the rule saves rdx in %0, then changes rdx and the fifth
        // (stack) argument; the function receives the changed values, and at return
        // the same call's %0 is added to the result. Conditions are checked at entry.
        auto* page = executable_page(); CHECK(page);
        static void* next = reinterpret_cast<void*>(&after_target);
        Rule r; compile(r, {{"%0.u64", Op::set, 0}, {"rdx", Op::set, 7}, {"[rsp+0x28].u64", Op::set, 9}, {"rax", Op::add, 0}});
        from(r.actions[0], "rdx"); from(r.actions[3], "%0.u64");
        r.after = true; r.before_count = 3;
        condition(r, "rcx", Cmp::eq, 1);
        CHECK(build_after_thunk(page, reinterpret_cast<std::uintptr_t>(&next), &r) <= after_thunk_size);
        const auto thunk = reinterpret_cast<AfterInt>(page);
        CHECK(thunk(1, 2, 3, 4, 5, 6) == 694371u + 2u && r.hits == 1);  // b=7, e=9, plus the saved 2
        // A `context` + `buffer` call through the real thunk: the buffer and depth live for the call.
        auto* bpage = page + 2048;
        Rule b; compile(b, {{"buf[0].u64", Op::set, 0}, {"rax", Op::set, 0}, {"rax", Op::add, 0}});
        from(b.actions[0], "rcx"); from(b.actions[1], "buf[0].u64"); from(b.actions[2], "depth");
        b.after = true; b.context = true; b.buffer = true; b.before_count = 1; b.cells = std::make_shared<Cells>();
        CHECK(build_after_thunk(bpage, reinterpret_cast<std::uintptr_t>(&next), &b) <= after_thunk_size);
        CHECK(reinterpret_cast<AfterInt>(bpage)(40, 2, 3, 4, 5, 6) == 41u && live_calls(b.cells.get()) == 0);  // 40 + depth 1
        CHECK(thunk(2, 2, 3, 4, 5, 6) == 654322u && r.hits == 1);       // condition false at entry: nothing changes
        auto* fpage = page + 2048;
        static void* fnext = reinterpret_cast<void*>(&after_float);
        Rule f; compile(f, {{"xmm1.f64", Op::set, 4}, {"xmm0.f64", Op::add, 1}}); f.after = true; f.before_count = 1;
        build_after_thunk(fpage, reinterpret_cast<std::uintptr_t>(&fnext), &f);
        CHECK(reinterpret_cast<AfterFloat>(fpage)(3.0, 2.0) == 13.0);  // 3 * 4 (changed xmm1), then + 1
    }
    {   // LTCG callers may reuse volatile registers (like rcx or r11) that a tiny leaf
        // callee never writes. Both paused and active after-hooks (with and without
        // entry_phase) must preserve post-call volatile registers and flags.
        struct VolatileState {
            std::uint64_t rax, rcx, rdx, r8, r9, r10, r11, flags;
            std::uint64_t xmm[6][2];
        };
        auto* code = executable_page(); CHECK(code);
        // Leaf callee at code+0: leaves rcx..r11, xmm1..xmm5 untouched; sets ZF=1, CF=1, rax=77.
        std::size_t k = 0;
        const auto put = [&](std::initializer_list<std::uint8_t> b) { for (auto x : b) code[k++] = x; };
        const auto u64_at = [&](std::uint64_t v) { for (int i = 0; i < 8; ++i) code[k++] = static_cast<std::uint8_t>(v >> (8 * i)); };
        const auto u32_at = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) code[k++] = static_cast<std::uint8_t>(v >> (8 * i)); };
        put({0x31, 0xC0, 0xF9, 0xB8}); u32_at(77); put({0xC3});  // xor eax,eax; stc; mov eax,77; ret

        // Caller probe at code+64: void (VolatileState* rcx, void* thunk rdx)
        k = 64;
        using ProbeFn = void (BSX_RULES_MSABI*)(VolatileState*, void*);
        auto* probe = reinterpret_cast<ProbeFn>(code + 64);
        put({0x53, 0x56, 0x48, 0x83, 0xEC, 0x28});  // push rbx; push rsi; sub rsp, 0x28
        put({0x48, 0x89, 0xCB, 0x48, 0x89, 0xD6});  // mov rbx, rcx; mov rsi, rdx
        // Load all volatile registers from [rbx].
        put({0xF3, 0x0F, 0x6F, 0x43, 0x40});        // movdqu xmm0, [rbx+0x40]
        put({0xF3, 0x0F, 0x6F, 0x4B, 0x50});        // xmm1
        put({0xF3, 0x0F, 0x6F, 0x53, 0x60});        // xmm2
        put({0xF3, 0x0F, 0x6F, 0x5B, 0x70});        // xmm3
        put({0xF3, 0x0F, 0x6F, 0xA3}); u32_at(0x80);  // xmm4
        put({0xF3, 0x0F, 0x6F, 0xAB}); u32_at(0x90);  // xmm5
        put({0x48, 0x8B, 0x43, 0x00});              // mov rax, [rbx+0x00]
        put({0x48, 0x8B, 0x4B, 0x08});              // mov rcx, [rbx+0x08]
        put({0x48, 0x8B, 0x53, 0x10});              // mov rdx, [rbx+0x10]
        put({0x4C, 0x8B, 0x43, 0x18});              // mov r8,  [rbx+0x18]
        put({0x4C, 0x8B, 0x4B, 0x20});              // mov r9,  [rbx+0x20]
        put({0x4C, 0x8B, 0x53, 0x28});              // mov r10, [rbx+0x28]
        put({0x4C, 0x8B, 0x5B, 0x30});              // mov r11, [rbx+0x30]
        put({0xFF, 0xD6});                          // call rsi
        // Capture flags + all volatile registers back to [rbx].
        put({0x48, 0x89, 0x43, 0x00});              // mov [rbx+0x00], rax
        put({0x9C, 0x58});                          // pushfq; pop rax
        put({0x48, 0x89, 0x43, 0x38});              // mov [rbx+0x38], rax
        put({0x48, 0x89, 0x4B, 0x08});              // mov [rbx+0x08], rcx
        put({0x48, 0x89, 0x53, 0x10});              // mov [rbx+0x10], rdx
        put({0x4C, 0x89, 0x43, 0x18});              // mov [rbx+0x18], r8
        put({0x4C, 0x89, 0x4B, 0x20});              // mov [rbx+0x20], r9
        put({0x4C, 0x89, 0x53, 0x28});              // mov [rbx+0x28], r10
        put({0x4C, 0x89, 0x5B, 0x30});              // mov [rbx+0x30], r11
        put({0xF3, 0x0F, 0x7F, 0x43, 0x40});        // movdqu [rbx+0x40], xmm0
        put({0xF3, 0x0F, 0x7F, 0x4B, 0x50});        // xmm1
        put({0xF3, 0x0F, 0x7F, 0x53, 0x60});        // xmm2
        put({0xF3, 0x0F, 0x7F, 0x5B, 0x70});        // xmm3
        put({0xF3, 0x0F, 0x7F, 0xA3}); u32_at(0x80);  // xmm4
        put({0xF3, 0x0F, 0x7F, 0xAB}); u32_at(0x90);  // xmm5
        put({0x48, 0x83, 0xC4, 0x28, 0x5E, 0x5B, 0xC3});  // add rsp,0x28; pop rsi; pop rbx; ret

        static void* leaf_next = nullptr;
        leaf_next = code;
        auto* thunk_page = code + 1024;
        auto run_case = [&](Rule& rule, std::uint64_t expected_rax) {
            const auto sz = build_after_thunk(thunk_page, reinterpret_cast<std::uintptr_t>(&leaf_next), &rule);
            CHECK(sz > 0 && sz <= after_thunk_size);
            VolatileState st{};
            st.rax = 0x1010101010101010ULL;
            st.rcx = 0x2121212121212121ULL; st.rdx = 0x3232323232323232ULL;
            st.r8  = 0x4343434343434343ULL; st.r9  = 0x5454545454545454ULL;
            st.r10 = 0x6565656565656565ULL; st.r11 = 0x7676767676767676ULL;
            for (int i = 0; i < 6; ++i) {
                st.xmm[i][0] = 0xA000000000000000ULL + i;
                st.xmm[i][1] = 0xB000000000000000ULL + i;
            }
            probe(&st, thunk_page);
            CHECK(st.rax == expected_rax);
            CHECK(st.rcx == 0x2121212121212121ULL && st.rdx == 0x3232323232323232ULL);
            CHECK(st.r8  == 0x4343434343434343ULL && st.r9  == 0x5454545454545454ULL);
            CHECK(st.r10 == 0x6565656565656565ULL && st.r11 == 0x7676767676767676ULL);
            CHECK((st.flags & 0x41ULL) == 0x41ULL);  // ZF and CF from leaf callee
            for (int i = 0; i < 6; ++i) {
                CHECK(st.xmm[i][0] == 0xA000000000000000ULL + i);
                CHECK(st.xmm[i][1] == 0xB000000000000000ULL + i);
            }
        };
        // 1) Paused rule without entry_phase (matches wind_result installed paused).
        Rule paused; paused.after = true; paused.enabled = false;
        run_case(paused, 77);
        // 2) Active rule with entry_phase (`before` + return `set`).
        Rule active; compile(active, {{"%0.u64", Op::set, 10}, {"rax", Op::add, 0}});
        from(active.actions[1], "%0.u64"); active.after = true; active.before_count = 1;
        run_case(active, 87);
        CHECK(active.hits == 1);
    }
#endif
#if defined(_MSC_VER) && defined(_M_X64)
    {   // An exception raised inside the function unwinds through the thunk (with its
        // registered unwind data) to the caller's handler; the return phase is skipped.
        auto* page = executable_page(); CHECK(page);
        static void* next = reinterpret_cast<void*>(&after_raises);
        Rule r; compile(r, {{"%0.u64", Op::set, 1}, {"rax", Op::add, 1}});
        r.after = true; r.before_count = 1; r.context = true; r.cells = std::make_shared<Cells>();
        const auto size = build_after_thunk(page, reinterpret_cast<std::uintptr_t>(&next), &r);
        write_after_unwind(page, size);
        CHECK(RtlAddFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(page + after_function_offset), 1,
                                  reinterpret_cast<DWORD64>(page)));
        CHECK(call_raising_thunk(reinterpret_cast<AfterInt>(page)) == 1 && r.hits == 1);  // entry ran, then unwound
        CHECK(live_calls(r.cells.get()) == 0);  // the thunk's unwind handler popped its context call
        CHECK(RtlDeleteFunctionTable(reinterpret_cast<PRUNTIME_FUNCTION>(page + after_function_offset)));
    }
#endif
    {   // In an `after` rule, [rsp+0x28] to [rsp+0xA0] name the thunk's private copy of the stack
        // arguments: `before` changes what the function receives, never the caller's stack.
        std::uint64_t caller[21]{}; for (std::size_t i = 0; i < 21; ++i) caller[i] = 100 + i;  // [rsp+0] = return address
        std::uint64_t copy[16]{}; for (std::size_t i = 0; i < 16; ++i) copy[i] = caller[5 + i];
        Rule r; compile(r, {{"%0.u64", Op::set, 0}, {"[rsp+0x30].u64", Op::set, 9}, {"rax", Op::set, 0}});
        from(r.actions[0], "[rsp+0x30].u64"); from(r.actions[2], "%0.u64");
        r.after = true; r.before_count = 2;
        AfterFrame f{}; f.stack_args = reinterpret_cast<std::uintptr_t>(copy);
        const auto entry = reinterpret_cast<std::uintptr_t>(caller);
        bsx_rules_after_entry(&r, &f, entry);
        CHECK(f.matched == 1 && copy[1] == 9 && caller[6] == 106);  // the sixth argument, in the copy only
        bsx_rules_after_return(&r, &f, entry);
        CHECK(f.rax == 106);  // the saved original
        Operand o;
        CHECK(parse_operand("[rsp+0xA0].u64", true, o).empty() && after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp+0].u64", true, o).empty() && after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp+0xA4].u64", true, o).empty() && !after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp+0xA8].u32", true, o).empty() && !after_operand_check(o, false).empty());
        CHECK(parse_operand("[rsp+0x24].u64", true, o).empty() && !after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp-8].u64", true, o).empty() && !after_operand_check(o, true).empty());
        // The span is checked in 64 bits: a huge offset cannot wrap back into range.
        CHECK(parse_operand("[rsp+0x7FFFFFFF].u64", true, o).empty() && !after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp+0x7FFFFFFA].u64", true, o).empty() && !after_operand_check(o, false).empty());
        // A chain or text through a stack argument reads only the slot's 8-byte pointer there.
        CHECK(parse_operand("[[rsp+0x28]+0].str", true, o).empty() && after_operand_check(o, true).empty());
        CHECK(parse_operand("[[rsp+0xA0]+0].u32", true, o).empty() && after_operand_check(o, true).empty());
        CHECK(parse_operand("[rsp+0xA0].str", true, o).empty() && !after_operand_check(o, true).empty());
    }
    {   // The return phase sees the argument registers the caller passed, so a value saved
        // through an argument pointer goes back to that object even if `before` changed it.
        std::uint32_t a = 37, b = 55;
        Rule r; compile(r, {{"%0.u32", Op::set, 0}, {"[rcx+0].u32", Op::set, 100}, {"rcx", Op::set, 0}, {"[rcx+0].u32", Op::set, 0}});
        from(r.actions[0], "[rcx+0].u32"); from(r.actions[2], "rdx"); from(r.actions[3], "%0.u32");
        r.after = true; r.before_count = 3;
        AfterFrame f{}; f.rcx = reinterpret_cast<std::uintptr_t>(&a); f.rdx = reinterpret_cast<std::uintptr_t>(&b);
        bsx_rules_after_entry(&r, &f, 0);
        CHECK(f.matched == 1 && a == 100 && f.rcx == reinterpret_cast<std::uintptr_t>(&b));  // the function gets &b
        bsx_rules_after_return(&r, &f, 0);
        CHECK(a == 37 && b == 55);
    }
    {   // A `before` list that stops (a false check step or a failed change) skips the return phase,
        // so nothing that was never saved is "restored"; the arguments pass unchanged.
        std::uint32_t field = 37;
        Rule r; compile(r, {{"%0.u32", Op::set, 0}, {"[rcx+0].u32", Op::set, 100}, {"[rcx+0].u32", Op::set, 0}});
        from(r.actions[0], "[rdx+0].u32"); from(r.actions[2], "%0.u32");
        r.after = true; r.before_count = 2;
        AfterFrame f{}; f.rcx = reinterpret_cast<std::uintptr_t>(&field); f.rdx = 0x10;  // the save's read fails
        bsx_rules_after_entry(&r, &f, 0); CHECK(f.matched == 0 && field == 37);
        bsx_rules_after_return(&r, &f, 0); CHECK(field == 37);
        Rule k; compile(k, {{"%0.u32", Op::set, 0}, {"%0.u32", Op::set, 0}, {"[rcx+0].u32", Op::set, 100}, {"[rcx+0].u32", Op::set, 0}});
        from(k.actions[0], "[rcx+0].u32"); from(k.actions[3], "%0.u32");
        auto& stop = k.conditions[max_conditions - 1];
        CHECK(parse_operand("%0.u32", true, stop.operand).empty()); stop.cmp = Cmp::gt; stop.value = 50;
        k.actions[1].check = static_cast<std::int8_t>(max_conditions - 1); k.check_count = 1;
        k.after = true; k.before_count = 3;
        AfterFrame g{}; g.rcx = reinterpret_cast<std::uintptr_t>(&field);
        bsx_rules_after_entry(&k, &g, 0); CHECK(g.matched == 0 && field == 37);  // 37 > 50 is false: stop
        bsx_rules_after_return(&k, &g, 0); CHECK(field == 37);
        field = 60;
        bsx_rules_after_entry(&k, &g, 0); CHECK(g.matched == 1 && field == 100);
        bsx_rules_after_return(&k, &g, 0); CHECK(field == 60);
    }
    {   // A check step that stops, or a failed change with stop_on_failure, also cancels `jump`.
        Rule r; compile(r, {{"eax", Op::set, 1}, {"eax", Op::set, 2}}); r.jumps = true; r.jump_target = 0x2000;
        auto& k = r.conditions[max_conditions - 1];
        CHECK(parse_operand("ecx", true, k.operand).empty()); k.cmp = Cmp::eq; k.value = 1;
        r.actions[1].check = static_cast<std::int8_t>(max_conditions - 1); r.check_count = 1;
        Context c{}; c.rip = 0x1000; apply(r, c); CHECK(c.rip == 0x1000);
        c.rcx = 1; apply(r, c); CHECK(c.rip == 0x2000);
        Rule w; compile(w, {{"[rbx+0x10].u32", Op::set, 1}}); w.jumps = true; w.jump_target = 0x2000; w.stop_on_failure = true;
        rules::set_guarded_write([](std::uintptr_t, const void*, std::size_t) noexcept { return false; });
        Context d{}; d.rip = 0x1000; apply(w, d); CHECK(d.rip == 0x1000);
        rules::set_guarded_write(nullptr);
    }
    {   // The stack-argument copy for the thunk: 16 slots.
        std::uint64_t in[after_stack_slots], out[after_stack_slots]{};
        for (std::size_t i = 0; i < after_stack_slots; ++i) in[i] = i + 5;
        bsx_rules_copy_stack(out, in); CHECK(out[0] == 5 && out[15] == 20);
        // Phase checks for `after` rules: only captured registers.
        Operand o;
        CHECK(parse_operand("rbx", true, o).empty() && !after_operand_check(o, false).empty());
        CHECK(parse_operand("[rax+8].u32", true, o).empty() && !after_operand_check(o, true).empty() && after_operand_check(o, false).empty());
        CHECK(parse_operand("xmm4.f32", true, o).empty() && !after_operand_check(o, false).empty());
        CHECK(parse_operand("#0[rbx].0", true, o).empty() && !after_operand_check(o, false).empty());
        CHECK(parse_operand("[rsp+0x28].u64", true, o).empty() && after_operand_check(o, true).empty());
    }
    {   // `stop_on_failure`: a change that cannot be made skips the later ones.
        Rule r; compile(r, {{"[rbx+0x10].u32", Op::set, 1}, {"eax", Op::set, 5}});
        Context c{}; apply(r, c); CHECK(c.rax == 5 && r.hits == 1);  // without it, the next change still runs
        r.stop_on_failure = true; c.rax = 0;
        apply(r, c); CHECK(c.rax == 0 && r.hits == 2);
        Rule ok; compile(ok, {{"%1.u32", Op::set, 3}, {"eax", Op::add, 0}}); from(ok.actions[1], "%1.u32");
        ok.stop_on_failure = true;
        Context d{}; apply(ok, d); CHECK(d.rax == 3);  // every change succeeds: all run
    }
    {   // Check steps among the operations: compute into a temporary, then continue only if it holds.
        // %0 = x*x + 16; continue only while %0 < 100; xmm0 = sqrt(%0).
        Rule r; compile(r, {{"%0.f64", Op::set, 0}, {"%0.f64", Op::mul, 0}, {"%0.f64", Op::add, 16}, {"%0.f64", Op::set, 0},
                            {"%1.f64", Op::sqrt, 0}, {"xmm0.f32", Op::set, 0}});
        from(r.actions[0], "xmm1.f32"); from(r.actions[1], "xmm1.f32"); from(r.actions[4], "%0.f64"); from(r.actions[5], "%1.f64");
        auto& k = r.conditions[max_conditions - 1];
        CHECK(parse_operand("%0.f64", true, k.operand).empty()); k.cmp = Cmp::lt; k.real = true;
        const double limit = 100; std::uint64_t bits = 0; std::memcpy(&bits, &limit, sizeof bits); k.value = bits;
        r.actions[3].check = static_cast<std::int8_t>(max_conditions - 1); r.check_count = 1;
        Context c{}; c.xmm[1].f32[0] = 3; apply(r, c); CHECK(c.xmm[0].f32[0] == 5.0f);  // sqrt(9 + 16)
        Context d{}; d.xmm[1].f32[0] = 10; d.xmm[0].f32[0] = 1; apply(r, d); CHECK(d.xmm[0].f32[0] == 1.0f);  // 116: stops
        Rule neg; compile(neg, {{"%0.f64", Op::sqrt, -4}, {"eax", Op::set, 1}}); neg.stop_on_failure = true;
        Context e{}; apply(neg, e); CHECK(e.rax == 0);  // the square root of a negative number is a failed change
    }
    {   // `each`: the per-element operations walk a bounded list; @ is the element's address.
        // A false check step skips to the next element; the rest of `set` runs after the walk.
        struct Elem { std::uint32_t key, value; } list[6] = {{7, 1}, {3, 2}, {7, 3}, {9, 4}, {7, 5}, {7, 6}};
        // Element steps: %0 += value; continue only for key 7; value = 100. Then eax = %0.
        Rule r; compile(r, {{"%0.u32", Op::add, 0}, {"%1", Op::set, 0}, {"[@+4].u32", Op::set, 100}, {"eax", Op::set, 0}});
        from(r.actions[0], "[@+4].u32"); from(r.actions[3], "%0.u32");
        auto& k = r.conditions[max_conditions - 1];
        CHECK(parse_operand("[@+0].u32", true, k.operand).empty()); k.cmp = Cmp::eq; k.value = 7;
        r.actions[1].check = static_cast<std::int8_t>(max_conditions - 1); r.check_count = 1; r.each_count = 3;
        CHECK(parse_operand("rcx", true, r.each_list).empty() && parse_operand("edx", true, r.each_size).empty());
        r.each_stride = sizeof(Elem); r.each_max = 5;
        Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(list); c.rdx = 6;
        apply(r, c);
        CHECK(c.rax == 1 + 2 + 3 + 4 + 5);  // capped at max = 5 elements
        CHECK(list[0].value == 100 && list[1].value == 2 && list[2].value == 100 && list[3].value == 4 && list[4].value == 100);
        CHECK(list[5].value == 6);  // past the cap
        list[0].value = 1;
        r.each_by_end = true; CHECK(parse_operand("r8", true, r.each_size).empty());
        Context d{}; d.rcx = reinterpret_cast<std::uintptr_t>(list); d.r8 = reinterpret_cast<std::uintptr_t>(list + 2);
        apply(r, d); CHECK(d.rax == 1 + 2 && list[0].value == 100);  // end address: two elements
        Context z{}; z.rcx = 0; z.r8 = 64; z.rax = 9; apply(r, z); CHECK(z.rax == 0);  // a null list walks nothing
        // stop_on_failure: an element whose change fails stops the walk, and the rest of `set`.
        Rule stop; compile(stop, {{"[[@+0]+0].u32", Op::set, 1}, {"eax", Op::set, 5}});
        stop.each_count = 1; stop.stop_on_failure = true; stop.each_stride = 8; stop.each_max = 4;
        CHECK(parse_operand("rcx", true, stop.each_list).empty() && parse_operand("rdx", true, stop.each_size).empty());
        std::uint32_t a = 0, b = 0; std::uintptr_t ptrs[3] = {reinterpret_cast<std::uintptr_t>(&a), 0, reinterpret_cast<std::uintptr_t>(&b)};
        Context e{}; e.rcx = reinterpret_cast<std::uintptr_t>(ptrs); e.rdx = 3; apply(stop, e);
        CHECK(a == 1 && b == 0 && e.rax == 0);
        // A list running past the end of the address space is an incomplete walk: with
        // stop_on_failure the rest of `set` and the jump do not run.
        Rule edge; compile(edge, {{"%0.u32", Op::add, 1}, {"eax", Op::set, 42}});
        edge.each_count = 1; edge.stop_on_failure = true; edge.each_stride = 8; edge.each_max = 4;
        edge.jumps = true; edge.jump_target = 777;
        CHECK(parse_operand("rcx", true, edge.each_list).empty() && parse_operand("rdx", true, edge.each_size).empty());
        Context w{}; w.rcx = UINTPTR_MAX - 3; w.rdx = 2; w.rip = 555; apply(edge, w);
        CHECK(w.rax == 0 && w.rip == 555);
        Operand o; CHECK(parse_operand("@", true, o).empty() && !o.writable && !parse_operand("@", false, o).empty());
    }
    {   // Thread cells ^0..^7: per script and game thread, zero until written, kept across calls.
        auto one = std::make_shared<Cells>(), two = std::make_shared<Cells>();
        CHECK(one->id != two->id);
        Rule add; compile(add, {{"^0.u32", Op::add, 1}, {"eax", Op::set, 0}}); from(add.actions[1], "^0.u32"); add.cells = one;
        Rule other; compile(other, {{"^0.u32", Op::add, 10}, {"eax", Op::set, 0}}); from(other.actions[1], "^0.u32"); other.cells = two;
        Context c{}; apply(add, c); apply(add, c); CHECK(c.rax == 2);
        apply(other, c); CHECK(c.rax == 10);  // another script's ^0 is separate
        std::uint64_t seen = 99;
        std::thread([&] { Context t{}; apply(add, t); seen = t.rax; }).join();
        CHECK(seen == 1);  // another thread starts from zero
        apply(add, c); CHECK(c.rax == 3);
        Rule nothing; compile(nothing, {{"eax", Op::set, 0}}); from(nothing.actions[0], "^5.u32");
        nothing.cells = std::make_shared<Cells>(); c.rax = 7; apply(nothing, c); CHECK(c.rax == 0);  // unwritten: zero
        // A fifth script on this thread replaces the least recently used block.
        std::vector<std::shared_ptr<Cells>> more;
        for (int i = 0; i < 3; ++i) {
            more.push_back(std::make_shared<Cells>());
            Rule w; compile(w, {{"^0.u32", Op::set, 5}}); w.cells = more.back(); apply(w, c);
        }
        apply(add, c); CHECK(c.rax == 4);    // `add` was used more recently than `other`: kept
        apply(other, c); CHECK(c.rax == 10); // `other`'s block was replaced, so it counts from zero again
    }
    {   // Keyed tables #0..#3: rows found by key, absent keys fail reads, writes insert or replace the oldest row.
        auto cells = std::make_shared<Cells>();
        Operand o;
        CHECK(parse_operand("#1[rcx].2.f32", false, o).empty() && o.place == Place::table && o.reg == 1 && o.lane == 2);
        CHECK(parse_operand("#0[%3].0", true, o).empty() && o.key_place == Place::temp && o.key_reg == 3);
        CHECK(!parse_operand("#4[rcx].0", true, o).empty() && !parse_operand("#0[rcx].4", true, o).empty());
        CHECK(parse_operand("#0[ecx].0", true, o).find("64-bit register") != std::string::npos);
        CHECK(parse_operand("#0[[rcx+8].u64].0", true, o).find("64-bit register") != std::string::npos);
        // Store: when the key (rcx) has no row yet, start one with field 0 = edx; else add edx to it.
        Rule seen; compile(seen, {{"eax", Op::set, 0}}); from(seen.actions[0], "#0[rcx].0.u32"); seen.cells = cells;
        Rule put; compile(put, {{"#0[rcx].0.u32", Op::add, 0}}); from(put.actions[0], "edx"); put.cells = cells;
        Context c{}; c.rcx = 0x1000; c.rdx = 5; c.rax = 77;
        apply(seen, c); CHECK(c.rax == 77);  // absent: the read fails, eax unchanged
        apply(put, c);  // add to an absent row also fails (its read fails): nothing stored
        apply(seen, c); CHECK(c.rax == 77);
        Rule start; compile(start, {{"#0[rcx].0.u32", Op::set, 0}}); from(start.actions[0], "edx"); start.cells = cells;
        apply(start, c); apply(put, c); apply(seen, c); CHECK(c.rax == 10);
        c.rcx = 0x2000; c.rdx = 1; apply(start, c); apply(seen, c); CHECK(c.rax == 1);
        c.rcx = 0x1000; apply(seen, c); CHECK(c.rax == 10);  // rows are separate
        for (std::uint64_t k = 1; k <= table_rows; ++k) { c.rcx = 0x9000 + k; c.rdx = k; apply(start, c); }
        c.rcx = 0x1000; c.rax = 55; apply(seen, c); CHECK(c.rax == 55);  // 16 newer keys replaced both old rows
        c.rcx = 0x9000 + table_rows; apply(seen, c); CHECK(c.rax == table_rows);
        cells->tables[0].busy.test_and_set();  // another thread inside the table: fail instead of waiting
        c.rax = 3; apply(seen, c); CHECK(c.rax == 3);
        CHECK(cells->tables[0].busy.test_and_set());  // a failed try never releases another thread's hold
        cells->tables[0].busy.clear();
        // A phase keeps each table it touched until it ends: read, check and change are one step.
        Rule twice; compile(twice, {{"#0[rcx].0.u32", Op::add, 1}, {"#0[rcx].1.u32", Op::set, 0}, {"eax", Op::set, 0}});
        from(twice.actions[1], "#0[rcx].0.u32"); from(twice.actions[2], "#0[rcx].1.u32"); twice.cells = cells;
        c.rcx = 0x9000 + table_rows; apply(twice, c);
        CHECK(c.rax == table_rows + 1 && !cells->tables[0].busy.test_and_set());  // released when the phase ended
        cells->tables[0].busy.clear();        // absent / present: a claim. With the table held for the phase, two threads can never
        // both find a key absent and both claim it.
        Rule claim; compile(claim, {{"#1[rcx].0.u32", Op::set, 1}, {"eax", Op::set, 1}}); claim.cells = cells;
        auto& gone = claim.conditions[claim.condition_count++];
        CHECK(parse_operand("#1[rcx].0", true, gone.operand).empty() && parse_cmp("absent", gone.cmp).empty());
        Context p1{}; p1.rcx = 0x77; apply(claim, p1); CHECK(p1.rax == 1);
        Context p2{}; p2.rcx = 0x77; apply(claim, p2); CHECK(p2.rax == 0);  // already claimed
        gone.cmp = Cmp::present; Context p3{}; p3.rcx = 0x77; apply(claim, p3); CHECK(p3.rax == 1);
        cells->tables[1].busy.test_and_set();
        Context p4{}; p4.rcx = 0x78; gone.cmp = Cmp::absent; apply(claim, p4); CHECK(p4.rax == 0);  // busy: neither holds
        cells->tables[1].busy.clear();
    }
    {   // `context = true`: rules inside a live call reach its temporaries as %%N and count it in `depth`.
        auto cells = std::make_shared<Cells>();
        Rule outer; compile(outer, {{"%0.u32", Op::set, 0}, {"rax", Op::set, 0}});
        from(outer.actions[0], "depth"); from(outer.actions[1], "%1.u32");
        outer.after = true; outer.context = true; outer.before_count = 1; outer.cells = cells;
        Rule inner; compile(inner, {{"%%1.u32", Op::set, 0}}); from(inner.actions[0], "ecx"); inner.cells = cells;
        condition(inner, "depth", Cmp::eq, 1);  // only in the outermost call
        AfterFrame f{}; bsx_rules_after_entry(&outer, &f, 0);
        CHECK(f.matched == 1 && f.temps[0] == 1 && live_calls(cells.get()) == 1);
        Context m{}; m.rcx = 42; apply(inner, m);
        bsx_rules_after_return(&outer, &f, 0);
        CHECK(f.rax == 42 && live_calls(cells.get()) == 0);
        Rule read; compile(read, {{"eax", Op::set, 0}}); from(read.actions[0], "%%1.u32"); read.cells = cells;
        Context none{}; none.rax = 9; apply(read, none); CHECK(none.rax == 9);  // no live call: the read fails
        AfterFrame frames[2]{};  // frames[1] is higher on the stack: the outer call
        bsx_rules_after_entry(&outer, &frames[1], 0); bsx_rules_after_entry(&outer, &frames[0], 0);
        CHECK(frames[0].temps[0] == 2 && live_calls(cells.get()) == 2);
        Context deep{}; deep.rcx = 7; apply(inner, deep); CHECK(frames[0].temps[1] == 0 && frames[1].temps[1] == 0);  // depth 2
        // An exception unwinding the outer thunk drops both calls (the handler reads the frame at [rbp-8]).
        struct Record { std::uint32_t code, flags; } unwinding{0, 2};
        void* slot[2] = {&frames[1], nullptr};
        CHECK(bsx_rules_after_unwind(&unwinding, &slot[1], nullptr, nullptr) == 1 && live_calls(cells.get()) == 0);
        Record dispatching{0, 0};
        bsx_rules_after_entry(&outer, &frames[1], 0);
        bsx_rules_after_unwind(&dispatching, &slot[1], nullptr, nullptr); CHECK(live_calls(cells.get()) == 1);  // first pass: kept
        bsx_rules_after_return(&outer, &frames[1], 0); CHECK(live_calls(cells.get()) == 0);
        // No capacity limit: every call is linked. Past max_calls the depth is
        // unknown, so a depth check fails, while %%N still finds the innermost call.
        Rule plain; compile(plain, {{"%0", Op::set, 1}}); plain.after = true; plain.context = true;
        plain.before_count = 1; plain.cells = cells;
        static AfterFrame many[max_calls + 6]{};  // linked outermost (highest address) first
        for (std::size_t i = max_calls + 6; i-- > 0;) bsx_rules_after_entry(&plain, &many[i], 0);
        CHECK(live_calls(cells.get()) == max_calls + 6 && many[0].matched == 1);
        Context too_deep{}; too_deep.rcx = 5; apply(inner, too_deep); CHECK(many[0].temps[1] == 0);  // depth unknown: no write
        Rule any_depth; compile(any_depth, {{"%%1.u32", Op::set, 6}}); any_depth.cells = cells;
        Context reach{}; apply(any_depth, reach); CHECK(many[0].temps[1] == 6 && many[1].temps[1] == 0);
        bsx_rules_after_return(&plain, &many[max_calls + 5], 0); CHECK(live_calls(cells.get()) == 0);
        // An unmarked nested call (its `when` fails, or the rule is paused) hides
        // the older call: rules inside it cannot reach %%N, buf or depth.
        Rule filtered; compile(filtered, {{"%0", Op::set, 1}}); filtered.after = true; filtered.context = true;
        filtered.before_count = 1; filtered.cells = cells; condition(filtered, "rcx", Cmp::eq, 1);
        AfterFrame two[2]{}; two[1].rcx = 1; two[0].rcx = 2;
        bsx_rules_after_entry(&filtered, &two[1], 0); CHECK(two[1].matched == 1 && two[1].marked == 1);
        Context outer_hit{}; outer_hit.rcx = 11; apply(any_depth, outer_hit); CHECK(two[1].temps[1] == 6);
        two[1].temps[1] = 0;
        bsx_rules_after_entry(&filtered, &two[0], 0); CHECK(two[0].matched == 0 && two[0].marked == 0 && live_calls(cells.get()) == 2);
        apply(any_depth, outer_hit); apply(inner, outer_hit); CHECK(two[1].temps[1] == 0 && two[0].temps[1] == 0);
        Rule read_depth; compile(read_depth, {{"eax", Op::set, 0}}); from(read_depth.actions[0], "depth"); read_depth.cells = cells;
        Context d{}; d.rax = 77; apply(read_depth, d); CHECK(d.rax == 77);  // unmarked innermost: depth fails
        bsx_rules_after_return(&filtered, &two[0], 0); CHECK(live_calls(cells.get()) == 1);
        apply(read_depth, d); CHECK(d.rax == 1);  // back in the marked outer call
        filtered.enabled = false;
        bsx_rules_after_entry(&filtered, &two[0], 0); CHECK(two[0].marked == 0);  // paused: linked, unmarked
        apply(any_depth, outer_hit); CHECK(two[1].temps[1] == 0);
        bsx_rules_after_return(&filtered, &two[0], 0); bsx_rules_after_return(&filtered, &two[1], 0);
        CHECK(live_calls(cells.get()) == 0); filtered.enabled = true;
        // Other scripts' calls in between do not hide this script's call.
        auto other_cells = std::make_shared<Cells>();
        Rule other; compile(other, {{"%0", Op::set, 1}}); other.after = true; other.context = true;
        other.before_count = 1; other.cells = other_cells;
        AfterFrame mixed[3]{}; mixed[2].rcx = 1;
        bsx_rules_after_entry(&filtered, &mixed[2], 0); bsx_rules_after_entry(&other, &mixed[1], 0);
        other.enabled = false; bsx_rules_after_entry(&other, &mixed[0], 0); other.enabled = true;
        apply(any_depth, outer_hit); CHECK(mixed[2].temps[1] == 6);
        bsx_rules_after_return(&filtered, &mixed[2], 0); CHECK(live_calls(cells.get()) == 0 && live_calls(other_cells.get()) == 0);
        // The unwind handler ignores a thunk that has not stored its frame yet.
        bsx_rules_after_entry(&filtered, &two[1], 0);
        alignas(8) std::uint8_t page[0x100]{};
        const std::uint32_t entry_rva[3] = {0x10, 0x200, 0x400};
        struct Dispatcher { std::uint64_t pc, base; const std::uint32_t* entry; } early{0, 0, entry_rva};
        early.base = reinterpret_cast<std::uintptr_t>(page); early.pc = early.base + 0x10 + after_marker_ready - 1;
        void* stale[2] = {reinterpret_cast<void*>(~std::uintptr_t(0)), nullptr};
        bsx_rules_after_unwind(&unwinding, &stale[1], nullptr, &early); CHECK(live_calls(cells.get()) == 1);
        Dispatcher ready = early; ready.pc += 1;
        void* marker[2] = {&two[1], nullptr};
        bsx_rules_after_unwind(&unwinding, &marker[1], nullptr, &ready); CHECK(live_calls(cells.get()) == 0);
        Operand o;
        CHECK(parse_operand("%%7.f32", false, o).empty() && o.place == Place::call_temp && o.reg == 7);
        CHECK(!parse_operand("%%8", true, o).empty() && !parse_operand("depth", false, o).empty());
        CHECK(parse_operand("depth", true, o).empty() && o.place == Place::depth);
    }
    {   // `buffer = true`: each call gets a zeroed buffer; rules inside it copy a list into buf[...].
        auto cells = std::make_shared<Cells>();
        alignas(8) static std::uint8_t mem[call_buffer_size]; std::memset(mem, 0xAB, sizeof mem);
        Rule outer; compile(outer, {{"%0", Op::set, 0}, {"eax", Op::set, 0}}); from(outer.actions[1], "buf[0x10].u32");
        outer.after = true; outer.context = true; outer.buffer = true; outer.before_count = 1; outer.cells = cells;
        AfterFrame f{}; f.buffer = reinterpret_cast<std::uintptr_t>(mem);
        bsx_rules_after_entry(&outer, &f, 0);
        CHECK(f.matched == 1 && mem[0] == 0 && mem[call_buffer_size - 1] == 0);
        std::uint32_t list[5] = {3, 1, 4, 1, 5};
        Rule copy; compile(copy, {{"buf[%0].u32", Op::set, 0}, {"%0.u32", Op::add, 4}}); from(copy.actions[0], "[@+0].u32");
        copy.each_count = 2; copy.each_stride = 4; copy.each_max = 8; copy.cells = cells;
        CHECK(parse_operand("rcx", true, copy.each_list).empty() && parse_operand("edx", true, copy.each_size).empty());
        Context m{}; m.rcx = reinterpret_cast<std::uintptr_t>(list); m.rdx = 5; apply(copy, m);
        CHECK(std::memcmp(mem, list, sizeof list) == 0);
        // `each` can then walk the copy: count the 1s in it.
        Rule count; compile(count, {{"%1", Op::set, 0}, {"%0", Op::add, 1}, {"eax", Op::set, 0}}); count.cells = cells;
        from(count.actions[2], "%0");
        auto& one = count.conditions[max_conditions - 1];
        CHECK(parse_operand("[@+0].u32", true, one.operand).empty()); one.cmp = Cmp::eq; one.value = 1;
        count.actions[0].check = static_cast<std::int8_t>(max_conditions - 1); count.check_count = 1;
        count.each_count = 2; count.each_stride = 4; count.each_max = 8;
        CHECK(parse_operand("buf", true, count.each_list).empty() && parse_operand("edx", true, count.each_size).empty());
        Context k{}; k.rdx = 5; apply(count, k); CHECK(k.rax == 2);
        Rule over; compile(over, {{"buf[0x7FC].u64", Op::set, 1}}); over.cells = cells; apply(over, m); CHECK(mem[0x7FC] == 0);  // past the end: fails
        Rule nine; compile(nine, {{"buf[0x10].u32", Op::set, 9}}); nine.cells = cells; apply(nine, m);
        bsx_rules_after_return(&outer, &f, 0); CHECK(f.rax == 9 && live_calls(cells.get()) == 0);
        mem[0x20] = 0; Rule late; compile(late, {{"buf[0x20].u8", Op::set, 7}}); late.cells = cells; apply(late, m);
        CHECK(mem[0x20] == 0);  // no live call: no buffer
        Operand o;
        CHECK(parse_operand("buf[%1+8].f32", false, o).empty() && o.place == Place::buffer && o.key_place == Place::temp && o.offset == 8);
        CHECK(!parse_operand("buf[0x800].u8", false, o).empty() && !parse_operand("buf[rcx].u32", false, o).empty());
        CHECK(!parse_operand("buf", false, o).empty() && parse_operand("buf", true, o).empty() && o.place == Place::buffer_address);
    }
    {   // `cas`: write only if the memory still holds the expected value, as one atomic step.
        alignas(8) std::uint64_t field = 100; alignas(4) std::uint32_t small = 7;
        Rule r; compile(r, {{"[rcx+0].u64", Op::cas, 37}, {"eax", Op::set, 1}});
        r.actions[0].expected.value = 100; r.stop_on_failure = true;
        Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(&field); apply(r, c);
        CHECK(field == 37 && c.rax == 1);
        c.rax = 0; apply(r, c); CHECK(field == 37 && c.rax == 0);  // 37 is not 100: unchanged, and the rest stops
        Rule s; compile(s, {{"[rcx+0].u32", Op::cas, 0}}); from(s.actions[0], "edx");
        CHECK(parse_operand("%0.u32", true, s.actions[0].expected.source).empty()); s.actions[0].expected.from_operand = true;
        Context d{}; d.rcx = reinterpret_cast<std::uintptr_t>(&small); d.rdx = 9; apply(s, d); CHECK(small == 7);  // %0 is 0
        Rule t; compile(t, {{"%0.u32", Op::set, 7}, {"[rcx+0].u32", Op::cas, 0}}); from(t.actions[1], "edx");
        CHECK(parse_operand("%0.u32", true, t.actions[1].expected.source).empty()); t.actions[1].expected.from_operand = true;
        apply(t, d); CHECK(small == 9);
        std::uint8_t bytes[16]{}; Context e{}; e.rcx = reinterpret_cast<std::uintptr_t>(bytes + 1);  // misaligned: fails
        Rule u; compile(u, {{"[rcx+0].u32", Op::cas, 5}}); apply(u, e); CHECK(bytes[1] == 0);
        Op op{}; CHECK(parse_op("cas", op).empty() && op == Op::cas);
    }
    {   // `unwind = true`: an exception leaving a matched call still runs the return phase (no result).
        struct Record { std::uint32_t code, flags; } unwinding{0, 2};
        alignas(8) std::uint32_t field = 5;
        Rule r; compile(r, {{"%0.u32", Op::set, 0}, {"[rcx+0].u32", Op::set, 100}, {"[rcx+0].u32", Op::set, 0}});
        from(r.actions[0], "[rcx+0].u32"); from(r.actions[2], "%0.u32");
        r.after = true; r.before_count = 2; r.unwind = true;
        AfterFrame f{}; f.rcx = reinterpret_cast<std::uintptr_t>(&field); f.rax = 0x55;
        bsx_rules_after_entry(&r, &f, 0); CHECK(field == 100 && f.matched == 1 && f.rule == reinterpret_cast<std::uintptr_t>(&r));
        void* slot[2] = {&f, nullptr};
        bsx_rules_after_unwind(&unwinding, &slot[1], nullptr, nullptr); CHECK(field == 5 && f.matched == 0 && f.rax == 0x55);
        bsx_rules_after_unwind(&unwinding, &slot[1], nullptr, nullptr); CHECK(field == 5);  // once only
        r.unwind = false; field = 5;
        bsx_rules_after_entry(&r, &f, 0); bsx_rules_after_unwind(&unwinding, &slot[1], nullptr, nullptr);
        CHECK(field == 100);  // without `unwind` the exception skips the restore
    }
    {   // `each` with `entry = true` walks when the function is entered; `set` runs at return.
        std::uint32_t list[3] = {1, 2, 3};
        Rule w; compile(w, {{"[@+0].u32", Op::add, 10}, {"%0", Op::add, 1}, {"eax", Op::set, 0}});
        from(w.actions[2], "%0");
        w.after = true; w.each_count = 2; w.each_at_entry = true; w.each_stride = 4; w.each_max = 8;
        CHECK(parse_operand("rcx", true, w.each_list).empty() && parse_operand("edx", true, w.each_size).empty());
        AfterFrame f{}; f.rcx = reinterpret_cast<std::uintptr_t>(list); f.rdx = 3;
        bsx_rules_after_entry(&w, &f, 0); CHECK(list[0] == 11 && list[2] == 13 && f.matched == 1);
        bsx_rules_after_return(&w, &f, 0); CHECK(f.rax == 3 && list[0] == 11);  // not walked again
    }
    {   // Tables: `remove` frees a row; a kept table refuses new keys when full; a present probe counts as use.
        auto cells = std::make_shared<Cells>();
        Rule put; compile(put, {{"#2[rcx].0", Op::set, 1}, {"eax", Op::set, 1}}); put.cells = cells; put.stop_on_failure = true;
        Rule del; compile(del, {{"#2[rcx].0", Op::remove, 0}}); del.cells = cells;
        Rule has; compile(has, {{"eax", Op::set, 1}}); has.cells = cells;
        auto& k = has.conditions[has.condition_count++];
        CHECK(parse_operand("#2[rcx].0", true, k.operand).empty()); k.cmp = Cmp::present;
        cells->tables[2].keep = true;
        for (std::uint64_t key = 1; key <= table_rows; ++key) { Context c{}; c.rcx = key; apply(put, c); CHECK(c.rax == 1); }
        Context full{}; full.rcx = 1000; apply(put, full); CHECK(full.rax == 0);  // full and kept: refused
        Context gone{}; gone.rcx = 3; apply(del, gone); apply(has, gone); CHECK(gone.rax == 0);
        apply(put, full); CHECK(full.rax == 1);  // the freed row takes the new key
        Context first{}; first.rcx = 1; apply(has, first); CHECK(first.rax == 1);  // nothing was evicted
        Context missing{}; missing.rcx = 4242; apply(del, missing);  // removing an absent key is harmless
        auto lru = std::make_shared<Cells>(); put.cells = lru; has.cells = lru;
        for (std::uint64_t key = 1; key <= table_rows; ++key) { Context c{}; c.rcx = key; apply(put, c); }
        Context probe{}; probe.rcx = 1; apply(has, probe); CHECK(probe.rax == 1);  // key 1 is now the most recent
        Context extra{}; extra.rcx = 500; apply(put, extra);
        Context one{}; one.rcx = 1; apply(has, one); CHECK(one.rax == 1);
        Context two{}; two.rcx = 2; apply(has, two); CHECK(two.rax == 0);  // key 2 was the oldest
        auto small = std::make_shared<Cells>(); small->tables[2].rows = 16; put.cells = small; has.cells = small;
        for (std::uint64_t key = 1; key <= 17; ++key) { Context c{}; c.rcx = key; apply(put, c); }
        Context evicted{}; evicted.rcx = 1; apply(has, evicted); CHECK(evicted.rax == 0);  // 16 rows: the 17th key replaced key 1
        Context kept{}; kept.rcx = 17; apply(has, kept); CHECK(kept.rax == 1);
        Op op{}; CHECK(parse_op("remove", op).empty() && op == Op::remove && parse_op("copy16", op).empty() && op == Op::copy16);
    }
    {   // `copy16`: 16 bytes in one store, between memory and the call buffer.
        alignas(16) std::uint8_t src[16], dst[32]{};
        for (int i = 0; i < 16; ++i) src[i] = static_cast<std::uint8_t>(i + 1);
        Rule r; compile(r, {{"[rcx+8].u64", Op::copy16, 0}}); from(r.actions[0], "[rdx+0].u64");
        Context c{}; c.rcx = reinterpret_cast<std::uintptr_t>(dst); c.rdx = reinterpret_cast<std::uintptr_t>(src); apply(r, c);
        CHECK(std::memcmp(dst + 8, src, 16) == 0 && dst[7] == 0 && dst[24] == 0);
        auto cells = std::make_shared<Cells>();
        alignas(16) static std::uint8_t mem[call_buffer_size + 16];
        std::memset(mem, 0xAB, sizeof mem);
        Rule outer; compile(outer, {{"%0", Op::set, 0}}); outer.after = true; outer.context = true; outer.buffer = true;
        outer.before_count = 1; outer.cells = cells;
        AfterFrame f{}; f.buffer = reinterpret_cast<std::uintptr_t>(mem);
        bsx_rules_after_entry(&outer, &f, 0);
        Rule save; compile(save, {{"buf[0x7F0].u64", Op::copy16, 0}}); from(save.actions[0], "[rdx+0].u64"); save.cells = cells;
        apply(save, c); CHECK(std::memcmp(mem + 0x7F0, src, 16) == 0);
        Rule past; compile(past, {{"buf[0x7F8].u64", Op::copy16, 0}}); from(past.actions[0], "[rdx+0].u64"); past.cells = cells;
        apply(past, c); CHECK(mem[call_buffer_size] == 0xAB);  // 16 bytes do not fit: refused
        // A walk over `buf` stops at the buffer's end, whatever the count.
        Rule fill; compile(fill, {{"[@+0].u32", Op::set, 9}}); fill.cells = cells;
        fill.each_count = 1; fill.each_stride = 4; fill.each_max = 1024;
        CHECK(parse_operand("buf", true, fill.each_list).empty() && parse_operand("edx", true, fill.each_size).empty());
        Context w{}; w.rdx = 1000; apply(fill, w);
        CHECK(mem[call_buffer_size - 4] == 9 && mem[call_buffer_size] == 0xAB && mem[call_buffer_size + 3] == 0xAB);
        Rule wide; compile(wide, {{"[@+2].u32", Op::set, 7}}); wide.cells = cells;  // the last element's field would cross the end
        wide.each_count = 1; wide.each_stride = 4; wide.each_max = 1024;
        CHECK(parse_operand("buf", true, wide.each_list).empty() && parse_operand("edx", true, wide.each_size).empty());
        apply(wide, w); CHECK(mem[call_buffer_size] == 0xAB && mem[call_buffer_size + 1] == 0xAB);
        // Text at the end of the buffer: a match wholly inside counts, though
        // `.str8` could read past the end; no byte past the end is read.
        std::memcpy(mem + call_buffer_size - 3, "abc", 3);
        Rule text; compile(text, {{"%1", Op::set, 0}, {"eax", Op::set, 1}}); text.cells = cells;
        auto& tk = text.conditions[max_conditions - 1];
        CHECK(parse_operand("[@+0x7FD].str8", true, tk.operand).empty()); tk.cmp = Cmp::contains;
        std::memcpy(tk.text.data(), "abc", 3); tk.text_size = 3;
        text.actions[0].check = static_cast<std::int8_t>(max_conditions - 1); text.check_count = 1; text.each_count = 2;
        text.each_stride = 1; text.each_max = 1;
        CHECK(parse_operand("buf", true, text.each_list).empty() && parse_operand("edx", true, text.each_size).empty());
        Context tc{}; tc.rdx = 1; apply(text, tc); CHECK(tc.rax == 1);
        std::memcpy(mem + call_buffer_size - 3, "abd", 3);
        tc = {}; tc.rdx = 1; apply(text, tc); CHECK(tc.rax == 0);  // no match before the end: fails safely
        bsx_rules_after_return(&outer, &f, 0);
        Operand o;
        CHECK(parse_operand("buf[$0.u32].u32", false, o).find("takes no type") != std::string::npos);
        CHECK(parse_operand("#0[%0.u32].1", false, o).find("takes no type") != std::string::npos);
    }
    {   // `jump` resumes at site + offset after the operations; conditions still gate it.
        Rule r; compile(r, {{"eax", Op::set, 2}}); r.jumps = true; r.jump_offset = 7; r.jump_target = 0x5007;
        condition(r, "ecx", Cmp::eq, 1);
        Context c{}; c.rip = 0x5000; c.rcx = 1; apply(r, c); CHECK(c.rax == 2 && c.rip == 0x5007);
        c = {}; c.rip = 0x5000; apply(r, c); CHECK(c.rip == 0x5000 && c.rax == 0);
    }
    {   // `expect`: hex pairs with ?? wildcards, checked against the original bytes.
        Rule r;
        CHECK(parse_expect("C5 FA 11 83 ?? 01 00 00", r).empty() && r.expect_size == 8 && r.expect_mask[4] == 0);
        const std::uint8_t later[] = {0xC5, 0xFA, 0x11, 0x83, 0xC8, 0x01, 0, 0};
        const std::uint8_t early[] = {0xC5, 0xFA, 0x11, 0x83, 0xD8, 0x01, 0, 0};
        const std::uint8_t other[] = {0xC5, 0xFA, 0x11, 0x8B, 0xC8, 0x01, 0, 0};
        CHECK(check_expect(r, later).empty() && check_expect(r, early).empty());
        CHECK(check_expect(r, other) ==
              "the game's bytes differ from `expect` (expected C5 FA 11 83 ?? 01 00 00, found C5 FA 11 8B C8 01 00 00)");
        Rule bad;
        CHECK(!parse_expect("", bad).empty() && !parse_expect("?? C5", bad).empty());
        CHECK(!parse_expect("C5FA", bad).empty() && !parse_expect("C5 F", bad).empty() && !parse_expect("C5 GG", bad).empty());
        std::string many; for (int i = 0; i < 33; ++i) many += "90 ";
        CHECK(parse_expect(many, bad) == "`expect` holds at most 32 bytes");
        CHECK(parse_expect("c5 fa", bad).empty() && bad.expect[1] == 0xFA);
    }
    {   // cdal.clock_rate arithmetic: rebased at each change, so the clocks never jump or go back.
        bsx::lua::clock::Clock k;
        using Reading = bsx::lua::clock::Reading;
        CHECK(!k.active() && k.factor() == 1.0);
        const Reading t0{1000, 500, 500, 500};
        CHECK(k.set(1.0, t0) && !k.active());  // 1 before any change: nothing to do
        CHECK(!k.set(0.05, t0) && !k.set(101, t0) && !k.set(std::nan(""), t0) && !k.active());
        CHECK(k.set(2.0, t0) && k.active() && k.factor() == 2.0);
        CHECK(k.scale_qpc(1000) == 1000 && k.scale_qpc(1100) == 1200);
        CHECK(k.scale_ms64(510) == 520 && k.scale_tick32(510) == 520 && k.scale_time32(510) == 520);
        CHECK(k.set(0.5, Reading{1100, 510, 510, 510}));  // the virtual clocks stand at 1200 and 520
        CHECK(k.scale_qpc(1300) == 1300);  // 1200 + 200 * 0.5
        CHECK(k.scale_qpc(1150) == 1300);  // an older reading never goes back
        CHECK(k.scale_ms64(530) == 530 && k.scale_tick32(530) == 530);
        CHECK(k.set(1.0, Reading{1300, 530, 530, 530}) && k.active() && k.factor() == 1.0);
        CHECK(k.scale_qpc(1400) == 1400);  // real rate again, offset kept
        bsx::lua::clock::Clock w;  // 32-bit clocks wrap
        CHECK(w.set(2.0, Reading{0, 0, 0xFFFFFFF0u, 0xFFFFFFF0u}));
        CHECK(w.scale_tick32(0x10) == 0x30u && w.scale_time32(0x10) == 0x30u);
        bsx::lua::clock::Clock f;  // unscaled readings handed out before the first change are a floor
        f.note_qpc(5000); f.note_ms64(700); f.note_qpc(4000);
        CHECK(f.set(0.5, Reading{4800, 650, 650, 650}));  // the game already saw 5000 and 700
        CHECK(f.scale_qpc(4800) == 5000 && f.scale_qpc(5000) == 5100 && f.scale_ms64(650) == 700 && f.scale_ms64(670) == 710);
        bsx::lua::clock::Clock q;  // fractions survive repeated rebases
        CHECK(q.set(0.5, Reading{0, 0, 0, 0}));
        for (std::int64_t t = 1; t <= 1000; ++t) CHECK(q.set(0.5, Reading{t, 0, 0, 0}));  // each step adds half a tick
        CHECK(q.scale_qpc(1000) == 500);  // 1000 * 0.5, not rounded down to 0 at every rebase
        bsx::lua::clock::Clock m;  // timeGetTime hooked after the first change: anchored at its real reading
        Reading early{0, 0, 100, 0}; early.time32_valid = false;
        CHECK(m.set(2.0, early));
        CHECK(m.scale_time32(5000) == 5000u);  // not anchored yet: passed through unscaled
        Reading late{0, 0, 200, 9000}; late.time32_new = true;
        CHECK(m.set(2.0, late) && m.scale_time32(9010) == 9020u && m.scale_tick32(210) == 320u);
        bsx::lua::clock::Clock n;  // 32-bit readings handed out before the first change are a floor too
        n.note_tick32(110); n.note_time32(110);
        CHECK(n.set(0.1, Reading{0, 0, 100, 100}));  // anchors sampled at 100; the game already saw 110
        CHECK(n.scale_tick32(111) == 111u && n.scale_time32(111) == 111u && n.scale_tick32(105) == 111u);
        bsx::lua::clock::Clock v;  // the 32-bit floor compares across the wrap
        v.note_tick32(0xFFFFFFFEu);
        CHECK(v.set(0.5, Reading{0, 0, 0xFFFFFFF0u, 0}) && v.scale_tick32(0xFFFFFFF2u) == 0xFFFFFFFFu);
        CHECK(v.scale_tick32(0x10) == 0xEu);  // 0xFFFFFFFE + 0x20 * 0.5, wrapped
    }
}
void native_rules(const fs::path& root) {
    NativeFixture data;
    struct Installed { std::shared_ptr<rules::Rule> rule; std::string name, owner; };
    static std::vector<Installed> installed; installed.clear();
    static unsigned released = 0; released = 0;
    auto r = data.requirements();
    static std::vector<double> clock_rates; clock_rates.clear();
    r.clock_rate = [](void*, double factor, std::string&) { clock_rates.push_back(factor); return true; };
    r.rule = [](void*, std::string_view name, const std::shared_ptr<rules::Rule>& rule, std::string_view owner,
                std::string& error) -> std::shared_ptr<void> {
        if (name == "Test::Fault") { error = "conflict with Other Mod"; return {}; }
        if (rule->expect_size) {  // the fake game's original bytes at every ID
            const std::uint8_t game[] = {0xC5, 0xFA, 0x11, 0x83, 0xC8, 0x01, 0, 0};
            if (rule->expect_size > sizeof game) { error = "cannot read the game's bytes for `expect`"; return {}; }
            error = rules::check_expect(*rule, game);
            if (!error.empty()) return {};
        }
        if (rule->returns) {
            if (name != "Test::Call") { error = "`ret` needs a function ID (kind func): it returns from the function's entry"; return {}; }
            rule->return_target = 0x1234;
        }
        installed.push_back({rule, std::string(name), std::string(owner)});
        return std::shared_ptr<void>(new int(0), [](int* p) { delete p; ++released; });
    };
    // The script is split into several literals: MSVC limits each to 16 KB.
    const std::string source = R"lua(
        local function refused(why_part, ...)
            local ok, why = cdal.rule(...)
            assert(ok == nil and type(why) == 'string', 'expected refusal ' .. why_part)
            assert(why:find(why_part, 1, true), why)
        end
        refused('needs_ids', 'Undeclared', {set = {{'eax', 'set', 1}}})
        refused('table', 'Test::Code')
        refused('unknown rule spec key `sets`', 'Test::Code', {sets = {{'eax', 'set', 1}}})
        refused('needs `set` or `each` operations, a `ret` or a `jump`', 'Test::Code', {})
        refused('operation 1: unknown operand', 'Test::Code', {set = {{'eqx', 'set', 1}}})
        refused('rsp can be read', 'Test::Code', {set = {{'rsp', 'set', 1}}})
        refused('operation must be', 'Test::Code', {set = {{'eax', 'pow', 1}}})
        refused('does not fit', 'Test::Code', {set = {{'al', 'set', 300}}})
        refused('whole number', 'Test::Code', {set = {{'eax', 'set', 1.5}}})
        refused('never changed', 'Test::Code', {set = {{'tick', 'set', 1}}})
        refused('integer operands only', 'Test::Code', {set = {{'xmm0.f32', 'xor', 1}}})
        refused('need an integer value', 'Test::Code', {set = {{'eax', 'and', 'xmm1.f32'}}})
        refused('value unknown operand', 'Test::Code', {set = {{'eax', 'set', 'eqx'}}})
        refused('cell must be $0 to $15', 'Test::Code', {set = {{'$16', 'set', 1}}})
        refused('`jump` must be a nonzero', 'Test::Code', {jump = 0, set = {{'eax', 'set', 1}}})
        refused('`ret` cannot be combined with `jump`', 'Test::Call', {jump = 6, ret = {'eax', 1}})
        refused('`ret` cannot be combined with `after`', 'Test::Call', {after = true, ret = {'eax', 1}})
        refused('`jump` cannot be combined with `after`', 'Test::Call', {after = true, jump = 6, set = {{'eax', 'set', 1}}})
        refused('only the result', 'Test::Call', {after = true, set = {{'ecx', 'set', 1}}})
        refused('`after` must be true or false', 'Test::Call', {after = 1, set = {{'eax', 'set', 1}}})
        refused('`before` needs `after = true`', 'Test::Call', {before = {{'ecx', 'set', 1}}})
        refused('before operation 1: a `before` operation can change only the arguments', 'Test::Call',
            {after = true, before = {{'eax', 'set', 1}}})
        refused('checked at entry', 'Test::Call', {after = true, when = {{'eax', '==', 1}}, before = {{'ecx', 'set', 1}}})
        local before20, set13 = {}, {}
        for i = 1, 20 do before20[i] = {'ecx', 'set', 1} end
        for i = 1, 13 do set13[i] = {'eax', 'set', 1} end
        refused('at most 32 in `before`, `each` and `set` together', 'Test::Call', {after = true, before = before20, set = set13})
        refused('sqrt works on float operands only', 'Test::Code', {set = {{'eax', 'sqrt', 4}}})
        refused('operation 2: text (`.str`) can only be checked', 'Test::Code', {set = {{'eax', 'set', 1}, {'[rcx+8].str', '<', 1}}})
        refused('`jump` must skip at least 5 bytes', 'Test::Code', {jump = 4, set = {{'eax', 'set', 1}}})
        refused('`stop_on_failure` must be true or false', 'Test::Code', {stop_on_failure = 1, set = {{'eax', 'set', 1}}})
        refused('cannot divide by zero', 'Test::Code', {set = {{'xmm0.f32', 'div', 0}}})
        refused('text to find must be 1 to 32 bytes', 'Test::Code', {when = {{'[rcx].str', 'contains', ''}}, set = {{'eax', 'set', 1}}})
        refused('contains and excludes need a text operand', 'Test::Code', {when = {{'eax', 'contains', 'x'}}, set = {{'eax', 'set', 1}}})
        refused('can only be checked with contains', 'Test::Code', {when = {{'[rcx].str', '==', 1}}, set = {{'eax', 'set', 1}}})
        refused('cannot be a value', 'Test::Code', {set = {{'eax', 'set', '[rcx].str'}}})
        refused('temporary must be %0 to %7', 'Test::Code', {set = {{'%8', 'set', 1}}})
        refused('condition 1: comparison', 'Test::Code', {when = {{'edx', '=', 1}}, set = {{'eax', 'set', 1}}})
        local many = {}
        for i = 1, 33 do many[i] = {'eax', '==', 1} end
        refused('at most 32 conditions', 'Test::Code', {when = many, set = {{'eax', 'set', 1}}})
        refused('cannot be combined', 'Test::Call', {set = {{'eax', 'set', 1}}, ret = {'eax', 1}})
        refused('function ID', 'Test::Code', {ret = {'eax', 1}})
        refused('conflict with Other Mod', 'Test::Fault', {set = {{'eax', 'set', 1}}})
        refused('`expect` must be a string', 'Test::Code', {expect = 5, set = {{'eax', 'set', 1}}})
        refused('not hex or ??', 'Test::Code', {expect = 'C5 ZZ', set = {{'eax', 'set', 1}}})
        refused('differ from `expect`', 'Test::Code', {expect = 'C5 FA 11 8B', set = {{'eax', 'set', 1}}})
        refused('`enabled` must be true or false', 'Test::Code', {enabled = 1, set = {{'eax', 'set', 1}}})

        local hold = assert(cdal.rule('Test::Code', {
            expect = 'C5 FA 11 83 ?? 01 00 00',
            when = {{'edx', '==', 3}, {'[rcx+0x10].u8', '~=', 0}},
            set = {{'xmm0.f32', 'mul', 0.25}, {'eax:u', 'max', '4000000000'}},
        }))
        assert(hold:set(1, 0.5) and hold.set(1, 0.75))
        assert(hold:when(1, 4))
        assert(select(2, hold:set(3, 1)) == 'operation number out of range')
        assert(select(2, hold:when(1, 'x')) == 'value text must be a decimal integer')
        assert(hold:enable(false) and hold:active() == false and hold:enable(true) and hold:active())
        assert(hold:hits() == 0)
        local yes = assert(cdal.rule('Test::Call', {when = {{'rcx', '==', cdal.address('Test::Data')}}, ret = {'eax', 1}}))
        local paused = assert(cdal.rule('Test::Code', {enabled = false, set = {{'eax', 'set', 9}}}))
        assert(paused:active() == false and paused:enable(true) and paused:active() and paused:enable(false))
        local copy = assert(cdal.rule('Test::Code', {when = {{'tick', '>=', '$1.u64'}},
            set = {{'[[rcx+8]+4].f32', 'set', 'xmm1.f32'}, {'$0', 'add', 'eax'}}, jump = 6}))
        assert(select(2, copy:set(1, 2)) == 'this operation copies from an operand; only constant values can be changed')
        assert(select(2, copy:when(1, 2)) == 'this condition compares with an operand; only constant values can be changed')
)lua" R"lua(
        assert(cdal.set_cell(1, 5000, 'u64') and cdal.cell(1, 'u64') == 5000)
        assert(cdal.set_cell(2, -1.5, 'f32') and cdal.cell(2, 'f32') == -1.5)
        assert(cdal.set_cell(3, -2) and cdal.cell(3) == -2 and cdal.cell(3, 'u8') == 254)
        assert(select(2, cdal.set_cell(4, 300, 'i8')) == 'value does not fit the operand\'s size')
        assert(select(2, cdal.cell(16)) == 'cell number must be 0 to 15')
        assert(select(2, cdal.set_cell(0, 1.5)) ~= nil)
        local aft = assert(cdal.rule('Test::Call', {after = true,
            when = {{'[[rcx+0x68]+0x18].str', 'contains', '_reload_'}, {'&[rdx+8]', '~=', 0}},
            set = {{'%0.f32', 'set', 'xmm1.f32'}, {'xmm0.f32', 'div', '%0.f32'}, {'al', 'set', 1}}}))
        assert(select(2, aft:when(1, 2)) == 'text, absent and present conditions are fixed when the rule is created')
        -- `before`: save an argument field, change it for this call, restore it at return.
        local saved = assert(cdal.rule('Test::Call', {after = true, stop_on_failure = true,
            when = {{'edx', '==', 3}},
            before = {{'%0.u32', 'set', '[rcx+0x10].u32'}, {'[rcx+0x10].u32', 'set', 0}, {'r8d', 'set', 9}},
            set = {{'[rcx+0x10].u32', 'set', '%0.u32'}}}))
        assert(saved:set(2, 5) and saved:set(3, 8))
        -- Check steps: compute, then continue only while the result holds.
        local steps = assert(cdal.rule('Test::Code', {stop_on_failure = true,
            set = {{'%0.f64', 'set', 'xmm1.f32'}, {'%0.f64', 'mul', '%0.f64'}, {'%0.f64', '<', 100},
                   {'xmm0.f32', 'sqrt', '%0.f64'}}}))
        assert(select(2, steps:set(3, 50)) == 'this entry is a check step; its value is fixed when the rule is created')
        -- `each`: walk a bounded list; @ is the current element.
        local walk = assert(cdal.rule('Test::Code', {stop_on_failure = true,
            each = {list = '[rcx+0x48].u64', ['end'] = '[rcx+0x50].u64', stride = 0x18, max = 64,
                    set = {{'[@+8].u32', '==', 3}, {'[@+0x10].f32', 'mul', 2}}},
            set = {{'eax', 'set', 1}}}))
        assert(select(2, cdal.rule('Test::Code', {set = {{'eax', 'set', '[@+8].u32'}}})) == 'operation 1: @ (the current list element) can be used only inside `each`')
        assert(select(2, cdal.rule('Test::Code', {when = {{'@', '==', 0}}, ret = {'eax', 1}})) == 'condition 1: @ (the current list element) can be used only inside `each`')
        assert(select(2, cdal.rule('Test::Code', {ret = {'eax', '@'}})) == 'operation 1: @ (the current list element) can be used only inside `each`')
        assert(cdal.rule('Test::Code', {when = {{'#0[rcx].0', 'absent'}}, set = {{'#0[rcx].0', 'set', 1}, {'#0[rcx].1', 'present'}, {'eax', 'set', 1}}}))
        assert(select(2, cdal.rule('Test::Code', {when = {{'eax', 'absent'}}, set = {{'eax', 'set', 1}}})) == 'condition 1: absent and present test a keyed table row, such as {"#0[rcx].0", "absent"}')
        assert(select(2, cdal.rule('Test::Code', {when = {{'#0[rcx].0', 'absent', 1}}, set = {{'eax', 'set', 1}}})) == 'condition 1: absent and present take no value: {"#0[rcx].0", "absent"}')
        assert(select(2, cdal.rule('Test::Code', {when = {{'#0[rcx].0', '=='}}, set = {{'eax', 'set', 1}}})) == 'condition 1: must be {operand, comparison, value}')
        assert(cdal.rule('Test::Call', {after = true, context = true, when = {{'depth', '==', 1}}, set = {{'eax', 'set', '%1.u32'}}}))
        assert(select(2, cdal.rule('Test::Call', {after = true, buffer = true, set = {{'eax', 'set', 1}}})) == '`buffer` needs `context = true` (and `after = true`): the buffer lives for one call')
        assert(select(2, cdal.rule('Test::Code', {context = true, set = {{'eax', 'set', 1}}})) == '`context` needs `after = true`: it lasts from the function\'s entry to its return')
        assert(select(2, cdal.rule('Test::Call', {after = true, context = true, when = {{'eax', '==', 1}}, set = {{'eax', 'set', 1}}})) == 'condition 1: with `before` or `context`, conditions are checked at entry, before there is a result in rax')
        assert(select(2, cdal.rule('Test::Code', {set = {{'depth', 'set', 1}}})) == 'operation 1: depth (the live `context` calls of this script on this thread) can be read but never changed')
        assert(select(2, cdal.rule('Test::Code', {set = {{'%%8', 'set', 1}}})) == 'operation 1: call temporary must be %%0 to %%7, optionally with a type such as %%1.f32')
        local swap = assert(cdal.rule('Test::Code', {set = {{'%0.u32', 'set', 3}, {'[rcx+8].u32', 'cas', 5, '%0.u32'}}}))
        assert(swap:set(2, 6))
        assert(select(2, cdal.rule('Test::Code', {set = {{'[rcx+8].u32', 'cas', 5}}})) == 'operation 1: cas must be {operand, "cas", new value, expected value}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'[rcx+8].u32', 'set', 5, 1}}})) == 'operation 1: must be {operand, operation, value}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'[rcx+8].u16', 'cas', 5, 1}}})) == 'operation 1: cas works on 4- or 8-byte whole-number memory, such as [rcx+8].u32')
        assert(select(2, cdal.rule('Test::Code', {set = {{'eax', 'cas', 5, 1}}})) == 'operation 1: cas works on 4- or 8-byte whole-number memory, such as [rcx+8].u32')
        assert(select(2, cdal.rule('Test::Code', {each = {list = 'rcx', count = 'edx', stride = 8, max = 2000, set = {{'eax', 'set', 1}}}})) == 'each: `max` must be a whole number from 1 to 1024')
        assert(type(cdal.tick()) == 'number' and type(cdal.tick('us')) == 'number')
        assert(select(2, cdal.tick('s')) == "unit must be 'ms' (tick) or 'us' (tick_us)")
        assert(select(2, cdal.rule('Test::Code', {each = {list = 'rcx', stride = 8, max = 3, set = {{'eax', 'set', 1}}}})) == 'each: give either `count` (the number of elements) or `end` (the address after the last one)')
        assert(select(2, cdal.rule('Test::Code', {each = {list = 'rcx', count = 'edx', stride = 8, max = 3, set = {{'@', 'set', 1}}}})) == 'each operation 1: @ (the current list element\'s address) can be read but never changed')
        assert(select(2, cdal.rule('Test::Code', {each = {list = 'xmm0.f32', count = 'edx', stride = 8, max = 3, set = {{'eax', 'set', 1}}}})) == 'each list: must be a whole-number operand such as a register, [reg+off].u64 or a cell')
        assert(cdal.rule('Test::Call', {after = true, unwind = true, before = {{'%0.u32', 'set', '[rcx+8].u32'}, {'[rcx+8].u32', 'set', 1}}, set = {{'[rcx+8].u32', 'set', '%0.u32'}}}))
        assert(cdal.rule('Test::Call', {after = true, each = {entry = true, list = 'rcx', count = 'edx', stride = 32, max = 4, set = {{'[@+0]', 'copy16', '[@+16]'}, {'#1[rcx].0', 'remove'}}}}))
        assert(select(2, cdal.rule('Test::Call', {after = true, unwind = true, set = {{'eax', 'set', 1}}})) == '`unwind` needs `after = true` with `before`, `context` or an entry walk: it restores what the call saved at entry')
        assert(select(2, cdal.rule('Test::Call', {after = true, unwind = true, context = true, set = {{'eax', 'set', 1}}})) == 'operation 1: with `unwind`, the return phase can run during an exception, without a result: it cannot use rax or xmm0')
        assert(select(2, cdal.rule('Test::Call', {after = true, context = true, when = {{'#0[rcx].0', 'absent'}}, set = {{'#0[rcx].0', 'set', 1}}})) == 'operation 1: a claim must be checked and written in one phase; `when` runs at entry and `set` at return, so write the row in `before`')
        assert(cdal.rule('Test::Call', {after = true, context = true, when = {{'#0[rcx].0', 'absent'}}, before = {{'#0[rcx].0', 'set', 1}}}))
        assert(select(2, cdal.rule('Test::Code', {each = {entry = true, list = 'rcx', count = 'edx', stride = 8, max = 3, set = {{'eax', 'set', 1}}}})) == 'each: `entry = true` needs `after = true`: the walk runs when the function is entered')
        assert(select(2, cdal.rule('Test::Code', {set = {{'#0[rcx].0', 'remove', 1}}})) == 'operation 1: remove takes no value: {"#0[rcx].0", "remove"}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'eax', 'remove'}}})) == 'operation 1: remove works on a keyed table row, such as {"#0[rcx].0", "remove"}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'eax', 'copy16', '[rcx]'}}})) == 'operation 1: copy16 copies between memory or buffer places, such as {"[rax+0x10]", "copy16", "buf[0x20]"}')
        assert(select(2, cdal.rule('Test::Call', {after = true, before = {{'[rsp+0x20]', 'copy16', '[rdx]'}}})) == 'before operation 1: an `after` rule reaches the stack only at [rsp+0x00] to [rsp+0xA0] (return address, home slots and arguments 5 to 20)')
        assert(select(2, cdal.rule('Test::Call', {after = true, set = {{'[rdx]', 'copy16', '[rsp+0xA0]'}}})) == 'operation 1: an `after` rule reaches the stack only at [rsp+0x00] to [rsp+0xA0] (return address, home slots and arguments 5 to 20)')
        assert(cdal.rule('Test::Call', {after = true, before = {{'[rdx]', 'copy16', '[rsp+0x98]'}}}))
        assert(select(2, cdal.rule('Test::Code', {set = {{'[rcx].f32', 'copy16', '[rdx]'}}})) == 'operation 1: copy16 places take no type: write {"[rax+0x10]", "copy16", "buf[0x20]"}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'[rcx]', 'copy16', '[rdx].u32'}}})) == 'operation 1: copy16 places take no type: write {"[rax+0x10]", "copy16", "buf[0x20]"}')
        assert(select(2, cdal.rule('Test::Code', {set = {{'#0[rcx].0.f32', 'remove'}}})) == 'operation 1: remove takes the row\'s field without a float type, such as {"#0[rcx].0", "remove"}')
        assert(cdal.rule('Test::Call', {after = true, context = true, when = {{'#0[rcx].0', 'absent'}}, before = {{'#0[rcx].0', 'set', 1}}, set = {{'#0[rcx].0', 'remove'}}}))
        assert(select(2, cdal.rule('Test::Call', {after = true, context = true, when = {{'#0[rcx].0', 'absent'}}, before = {{'#0[rdx].0', 'set', 1}}, set = {{'#0[rcx].0', 'remove'}}})) == 'operation 2: a claim must be checked and written in one phase; `when` runs at entry and `set` at return, so write the row in `before`')
        assert(select(2, cdal.rule('Test::Code', {set = {{'buf[$0.u32].u32', 'set', 1}}})) == 'operation 1: buffer index takes no type: use buf[%1+8].u32, not buf[%1.u32+8].u32')
        assert(cdal.table_keep(1, true) and cdal.table_keep(1, false))
        assert(select(2, cdal.table_keep(4, true)) == 'table must be 0 to 3')
        assert(cdal.table_rows(2, 16))
        assert(select(2, cdal.table_rows(2, 65)) == 'rows must be a whole number from 1 to 64')
        local n = 16
        while true do
            local ok, why = cdal.rule('Test::Code', {set = {{'eax', 'add', 1}}})
            if not ok then assert(why == 'rule limit (32 per script)'); break end
            n = n + 1
        end
        assert(n == 32)
        assert(yes:remove() and yes:active() == false)
        assert(cdal.clock_rate() == 1 and cdal.clock_rate(2) and cdal.clock_rate() == 2)
        assert(select(2, cdal.clock_rate(200)) == 'factor must be a number from 0.1 to 100')
        assert(select(2, cdal.clock_rate('fast')) == 'factor must be a number from 0.1 to 100')
        bsx.log('rules ready')
        bsx.on('frame', function() rule_hits = hold:hits(); if cdal.cell(0) == 12 then bsx.log('cell seen') end end)
    )lua";
    std::string rule_manifest = native_manifest;
    script(root, "native", source, rule_manifest);
    Fake f; approve_native(f, root, "native");
    {
        Host h(f.api, root, r); CHECK(h.start()); f.frame();
        if (!f.logged("rules ready")) for (const auto& line : f.logs) std::cerr << line << '\n';
        CHECK(f.logged("rules ready"));
        CHECK(installed.size() == 32 && released == 1);
        CHECK(installed[0].name == "Test::Code" && installed[0].owner == "Native Test");
        auto& hold = *installed[0].rule;
        CHECK(hold.action_count == 2 && hold.condition_count == 2 && !hold.returns && hold.expect_size == 8);
        std::uint8_t object[0x20]{}; object[0x10] = 1;
        rules::Context c{}; c.rdx = 4; c.rcx = reinterpret_cast<std::uintptr_t>(object);
        c.xmm[0].f32[0] = 4; c.rax = 7;
        rules::apply(hold, c);
        CHECK(c.xmm[0].f32[0] == 3 && c.rax == 4000000000ull && hold.hits == 1);
        auto& yes = *installed[1].rule;
        CHECK(yes.returns && yes.return_target == 0x1234 && installed[1].name == "Test::Call");
        {   // `enabled = false`: installed, but paused until enable(true).
            auto& paused = *installed[2].rule;
            rules::Context p{}; p.rax = 1; rules::apply(paused, p);
            CHECK(!paused.enabled.load() && p.rax == 1 && paused.hits == 0);
        }
        rules::Context d{}; d.rcx = reinterpret_cast<std::uintptr_t>(data.pages); d.rip = 9;
        rules::apply(yes, d); CHECK(d.rax == 1 && d.rip == 0x1234);
        {   // Operand sources, a pointer-chain memory target, the script's cells and `jump`.
            auto& copy = *installed[3].rule;
            CHECK(copy.jumps && copy.jump_offset == 6 && copy.cells && copy.cells == hold.cells);
            CHECK(copy.actions[0].from_operand && copy.actions[0].operand.depth == 2 && copy.conditions[0].from_operand);
            struct Leaf { std::uint32_t pad; float value; } leaf{0, 1};
            struct Root { std::uint8_t pad[8]; Leaf* leaf; } root{}; root.leaf = &leaf;
            rules::Context e{}; e.rcx = reinterpret_cast<std::uintptr_t>(&root); e.xmm[1].f32[0] = 6.5f; e.rax = 12;
            rules::set_tick_source([]() noexcept -> std::uint64_t { return 5000; });
            rules::apply(copy, e);
            rules::set_tick_source(nullptr);
            CHECK(leaf.value == 6.5f && copy.cells->v[0] == 12 && copy.hits == 1);
            auto& aft = *installed[4].rule;
            CHECK(aft.after && !aft.returns && aft.condition_count == 2 && aft.action_count == 3 && aft.conditions[0].text_size == 8);
            CHECK(std::memcmp(aft.conditions[0].text.data(), "_reload_", 8) == 0 && aft.actions[1].op == rules::Op::div);
            auto& saved = *installed[5].rule;
            CHECK(saved.after && saved.stop_on_failure && saved.before_count == 3 && saved.action_count == 4);
            CHECK(saved.actions[1].value == 5 && saved.actions[2].value == 8);
            // Entry, then return, on one frame: the field is changed for the call and restored after.
            std::uint8_t game[0x20]{}; game[0x10] = 42;
            rules::AfterFrame frame{}; frame.rcx = reinterpret_cast<std::uintptr_t>(game); frame.rdx = 3; frame.r8 = 1;
            rules::bsx_rules_after_entry(&saved, &frame, 0);
            CHECK(frame.matched == 1 && game[0x10] == 5 && frame.r8 == 8 && frame.temps[0] == 42 && saved.hits == 1);
            rules::bsx_rules_after_return(&saved, &frame, 0);
            CHECK(game[0x10] == 42);
            frame.rdx = 4; game[0x10] = 7;
            rules::bsx_rules_after_entry(&saved, &frame, 0);
            rules::bsx_rules_after_return(&saved, &frame, 0);
            CHECK(frame.matched == 0 && game[0x10] == 7 && saved.hits == 1);  // condition false: untouched
            auto& steps = *installed[6].rule;
            CHECK(steps.check_count == 1 && steps.actions[2].check == 31 && steps.conditions[31].cmp == rules::Cmp::lt);
            CHECK(steps.condition_count == 0 && steps.actions[3].op == rules::Op::sqrt);
            rules::Context s1{}; s1.xmm[1].f32[0] = 4; rules::apply(steps, s1); CHECK(s1.xmm[0].f32[0] == 4.0f);
            rules::Context s2{}; s2.xmm[1].f32[0] = 11; rules::apply(steps, s2); CHECK(s2.xmm[0].f32[0] == 0.0f);
            auto& walk = *installed[7].rule;
            CHECK(walk.each_count == 2 && walk.each_by_end && walk.each_stride == 0x18 && walk.each_max == 64 && walk.action_count == 3);
            struct Row { std::uint64_t pad; std::uint32_t kind, pad2; float scale; std::uint32_t rest; } rows[3]{};
            rows[0].kind = 3; rows[0].scale = 1; rows[1].kind = 4; rows[1].scale = 1; rows[2].kind = 3; rows[2].scale = 2;
            static_assert(sizeof(Row) == 0x18, "row stride");
            struct Owner { std::uint8_t pad[0x48]; Row* begin; Row* end; } owner{}; owner.begin = rows; owner.end = rows + 3;
            rules::Context w{}; w.rcx = reinterpret_cast<std::uintptr_t>(&owner); rules::apply(walk, w);
            CHECK(rows[0].scale == 2 && rows[1].scale == 1 && rows[2].scale == 4 && w.rax == 1);
        }
        f.frame();
        CHECK(f.logged("cell seen"));

        // Pausing the native script suspends its enabled rules without losing per-rule `enabled` state.
        const auto* con = h.console_service();
        CHECK(con != nullptr);
        CHECK(con->submit(con->context, ":pause native", 13) == 1);
        f.frame();
        CHECK(hold.host_paused.load() && hold.enabled.load());
        CHECK(installed[2].rule->host_paused.load() && !installed[2].rule->enabled.load());
        {
            rules::Context pc{}; pc.rdx = 4; pc.rcx = reinterpret_cast<std::uintptr_t>(object);
            pc.xmm[0].f32[0] = 4; pc.rax = 7;
            rules::apply(hold, pc);
            CHECK(pc.xmm[0].f32[0] == 4 && pc.rax == 7 && hold.hits == 1);
            std::uint8_t game[0x20]{}; game[0x10] = 42;
            rules::AfterFrame af{}; af.rcx = reinterpret_cast<std::uintptr_t>(game); af.rdx = 3; af.r8 = 1;
            rules::bsx_rules_after_entry(&installed[5].rule.operator*(), &af, 0);
            CHECK(af.matched == 0 && game[0x10] == 42);
        }
        CHECK(con->submit(con->context, ":resume native", 14) == 1);
        f.frame();
        CHECK(!hold.host_paused.load() && hold.enabled.load());
        CHECK(!installed[2].rule->host_paused.load() && !installed[2].rule->enabled.load());
        {
            rules::Context p{}; p.rax = 1;
            rules::apply(*installed[2].rule, p);
            CHECK(p.rax == 1 && installed[2].rule->hits == 0);
            rules::Context rc{}; rc.rdx = 4; rc.rcx = reinterpret_cast<std::uintptr_t>(object);
            rc.xmm[0].f32[0] = 4; rc.rax = 7;
            rules::apply(hold, rc);
            CHECK(rc.xmm[0].f32[0] == 3 && rc.rax == 4000000000ull && hold.hits == 2);
        }
    }
    // Host teardown releases every remaining hook; the blocks stay valid for in-flight calls.
    CHECK(released == 32);  // limit includes the operand-copy rule
    CHECK(clock_rates == std::vector<double>({2.0, 1.0, 2.0, 1.0}));  // pause sets 1.0, resume restores 2.0, stop restores 1.0
    CHECK(installed[0].rule->hits == 2);
    // Safe and changes scripts never see cdal.rule.
    script(root / "safe", "plain", "assert(cdal.rule == nil and cdal.patch == nil); bsx.log('no rules')");
    Fake g; Host h(g.api, root / "safe", r); CHECK(h.start()); g.frame(); CHECK(g.logged("no rules"));
}
