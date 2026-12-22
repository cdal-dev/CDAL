// cdal/functions.hpp: the types made from the argument lists, and the compile-time check of a detour.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include <cdal/functions.hpp>
#include <cdal/ids.hpp>

#include <cstdint>
#include <cstdio>
#include <type_traits>

namespace cdal {
template <>
struct function_of<0xFFFFFF01u> {  // reviewed and proven
    using type = std::uint32_t (*)(void*, std::uint16_t, float, bool, std::uint64_t);
    static constexpr bool listed = true, proven = true, exact = true;
};
template <>
struct function_of<0xFFFFFF02u> {  // reviewed, not proven on the newest build
    using type = void (*)(void*);
    static constexpr bool listed = true, proven = false, exact = true;
};
template <>
struct function_of<0xFFFFFF03u> {  // read from the code
    using type = std::uint64_t (*)(std::uint64_t, double);
    static constexpr bool listed = true, proven = true, exact = false;
};
}  // namespace cdal

namespace {
constexpr std::uint32_t kReviewed = 0xFFFFFF01u, kUnproven = 0xFFFFFF02u, kFromCode = 0xFFFFFF03u, kNone = 0xFFFFFF04u;
using cdal::function_fit;
using cdal::FunctionFit;

struct Actor;
struct Vec3 { float x, y, z; };
struct Pair { std::uint32_t a, b; };
enum class Slot : std::uint16_t {};
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

static_assert(std::is_same_v<cdal::function_t<kReviewed>, u32 (*)(void*, u16, float, bool, u64)>);
static_assert(std::is_same_v<cdal::unproven_function_t<kUnproven>, void (*)(void*)>);
static_assert(std::is_same_v<cdal::function_t<kFromCode>, u64 (*)(u64, double)>);

// An author's own types are fine when they are passed in the same place and keep every byte.
static_assert(function_fit<kReviewed, cdal::function_t<kReviewed>> == FunctionFit::ok);
static_assert(function_fit<kReviewed, u64 (*)(Actor*, Slot, float, u64, Pair)> == FunctionFit::ok);
static_assert(function_fit<kReviewed, int (*)(Actor&, short, float, u8, void*) noexcept> == FunctionFit::ok);

static_assert(function_fit<kReviewed, u32 (*)(void*, u16, float, bool)> == FunctionFit::count);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, float, bool, u64, u64)> == FunctionFit::count);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, u32, bool, u64)> == FunctionFit::floating_point);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, double, bool, u64)> == FunctionFit::floating_point);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, float, float, u64)> == FunctionFit::floating_point);
static_assert(function_fit<kReviewed, u32 (*)(void*, u8, float, bool, u64)> == FunctionFit::size);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, float, bool, u32)> == FunctionFit::size);
static_assert(function_fit<kReviewed, u32 (*)(void*, u16, float, bool, Vec3)> == FunctionFit::size);
static_assert(function_fit<kReviewed, void (*)(void*, u16, float, bool, u64)> == FunctionFit::result);
static_assert(function_fit<kReviewed, float (*)(void*, u16, float, bool, u64)> == FunctionFit::result);
static_assert(function_fit<kReviewed, u16 (*)(void*, u16, float, bool, u64)> == FunctionFit::size);
static_assert(function_fit<kReviewed, int> == FunctionFit::not_a_function);

// A list read from the code proves the count and the floating-point positions, so only those are checked.
static_assert(function_fit<kFromCode, void (*)(Actor*, double)> == FunctionFit::ok);
static_assert(function_fit<kFromCode, u8 (*)(u16, double)> == FunctionFit::ok);
static_assert(function_fit<kFromCode, u64 (*)(double, u64)> == FunctionFit::floating_point);
static_assert(function_fit<kFromCode, u64 (*)(u64)> == FunctionFit::count);

static_assert(!cdal::function_of<kNone>::listed && !cdal::function_of<kNone>::proven);
static_assert(cdal::detail::check_function<kReviewed, cdal::function_t<kReviewed>>());

// The generated entries, on an ID with a stack slot the game writes to.
namespace ids = cdal::ids;
static_assert(function_fit<ids::ClientRequest::SendPacket, void* (*)(void*, int*, u32, const u8*, u16, u8, u16, u64)> ==
              FunctionFit::ok);
static_assert(function_fit<ids::ClientRequest::SendPacket, void* (*)(void*, int*, u32, const u8*, u16, u8, u16)> ==
              FunctionFit::count);
}  // namespace

int main() {
    std::puts("function types ok");
    return 0;
}
