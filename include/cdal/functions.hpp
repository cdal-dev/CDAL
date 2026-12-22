// CDAL function types: C++ types for the functions whose arguments CDAL knows, and a compile-time check
// of a detour against them. Include cdal/ids.hpp too, before or after it. Needs C++17 and no cdal.dll.
//
//   static cdal::hooks::FunctionHook<cdal::function_t<cdal::ids::ClientRequest::SendPacket>> g_send;
//   static cdal::Relocation<cdal::function_t<cdal::ids::ClientRequest::SendPacket>> send{...};
//
//   // Your own types are fine too: install<ID>() doesn't compile when the arguments don't fit.
//   g_send.install<cdal::ids::ClientRequest::SendPacket>(&on_send, {"MyMod", 0}, &err);
//
// The lists come from the newest game build each ID works on when this SDK was made. They say how a function
// is called, not what the arguments mean or when a call is safe: read the ID's description for that.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace cdal {

// An ID's argument list. cdal/ids.hpp has an entry for each function ID that has one; this is every other ID.
template <std::uint32_t Id>
struct function_of {
    using type = void (*)();
    static constexpr bool listed = false;  // there is a list
    static constexpr bool proven = false;  // it is right on the newest build the ID works on
    static constexpr bool exact = false;   // false: only the count and the floating-point positions are proven
};

// How a detour's (or a call's) type compares with an ID's argument list.
enum class FunctionFit {
    ok,
    not_a_function,  // Fn is not a plain function pointer
    count,           // another number of arguments
    floating_point,  // float, double and integer arguments in other places
    size,            // an argument or the result is smaller than the game's, or a struct passed by value
    result,          // the game's result is dropped, or is an integer where the detour has a float or the other way round
};

namespace detail {

template <class... A>
struct Args {
    static constexpr std::size_t count = sizeof...(A);
};

template <class Fn>
struct Signature {
    static constexpr bool valid = false;
};
template <class R, class... A>
struct Signature<R (*)(A...)> {
    static constexpr bool valid = true;
    using Result = R;
    using Arguments = Args<A...>;
};
template <class R, class... A>
struct Signature<R (*)(A...) noexcept> : Signature<R (*)(A...)> {};

// Win64 passes a value of 1, 2, 4 or 8 bytes in one register or slot, and anything else by address.
template <class T>
constexpr std::size_t passed_size() {
    if constexpr (std::is_reference_v<T>) return sizeof(void*);
    else if constexpr (std::is_void_v<T>) return 0;
    else return sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8 ? sizeof(T) : 0;
}

// Both in an integer register, or both the same floating-point type.
template <class Game, class Mod>
constexpr bool same_register() {
    if constexpr (std::is_floating_point_v<Game> || std::is_floating_point_v<Mod>)
        return std::is_same_v<std::remove_cv_t<Game>, std::remove_cv_t<Mod>>;
    else return true;
}

template <bool Exact, class... G, class... M>
constexpr FunctionFit fit_arguments(Args<G...>, Args<M...>) {
    if constexpr (sizeof...(G) != sizeof...(M)) return FunctionFit::count;
    else if constexpr (!(same_register<G, M>() && ...)) return FunctionFit::floating_point;
    else if constexpr (!((passed_size<M>() >= (Exact ? sizeof(G) : 1)) && ...)) return FunctionFit::size;
    else return FunctionFit::ok;
}

template <class Game, class Mod>
constexpr FunctionFit fit_result() {
    if constexpr (std::is_void_v<Game>) return FunctionFit::ok;
    else if constexpr (std::is_void_v<Mod> || !same_register<Game, Mod>()) return FunctionFit::result;
    else return passed_size<Mod>() >= sizeof(Game) ? FunctionFit::ok : FunctionFit::size;
}

template <std::uint32_t Id, class Fn>
constexpr FunctionFit fit() {
    using Game = function_of<Id>;
    using List = Signature<typename Game::type>;
    if constexpr (!Signature<Fn>::valid) return FunctionFit::not_a_function;
    else {
        constexpr auto args = fit_arguments<Game::exact>(typename List::Arguments{}, typename Signature<Fn>::Arguments{});
        if constexpr (args != FunctionFit::ok || !Game::exact) return args;
        else return fit_result<typename List::Result, typename Signature<Fn>::Result>();
    }
}

// The messages an author reads when a type is not available or doesn't fit.
template <std::uint32_t Id, bool AllowUnproven>
struct ListedFunction {
    static_assert(function_of<Id>::listed,
                  "CDAL has no argument list for this ID (or cdal/ids.hpp is not included). Write the type yourself from the "
                  "ID's description, and hook with install(ID, ...).");
    static_assert(!function_of<Id>::listed || function_of<Id>::proven || AllowUnproven,
                  "This ID's argument list is not proven on the newest game build that has it. Compare it with "
                  "docs/reference/ids.md, then use cdal::unproven_function_t<ID>, and install(ID, ...) for a hook.");
    using type = typename function_of<Id>::type;
};

template <std::uint32_t Id, class Fn>
constexpr bool check_function() {
    static_assert(sizeof(ListedFunction<Id, false>) != 0);
    constexpr FunctionFit fit = detail::fit<Id, Fn>();
    constexpr bool known = function_of<Id>::listed && function_of<Id>::proven;
    static_assert(!known || fit != FunctionFit::not_a_function, "The detour has to be a plain function.");
    static_assert(!known || fit != FunctionFit::count,
                  "The detour takes another number of arguments than the game's function. See this ID in docs/reference/ids.md; "
                  "a reserved_scratch argument has to be taken and passed on too.");
    static_assert(!known || fit != FunctionFit::floating_point,
                  "The detour has a float, double or integer argument where the game's function has another kind.");
    static_assert(!known || fit != FunctionFit::size,
                  "An argument or the result of the detour is smaller than the game's, or is a struct passed by value.");
    static_assert(!known || fit != FunctionFit::result,
                  "The detour drops the game's result, or returns a float where the game returns an integer or the other way round.");
    return true;
}

}  // namespace detail

// How Fn (a function pointer type) compares with the ID's list. Without a list it compares with void().
template <std::uint32_t Id, class Fn>
inline constexpr FunctionFit function_fit = detail::fit<Id, Fn>();

// The function's type, `R (*)(A...)`. Pointers are void*. In a list read from the game's code alone, every
// argument that isn't floating point is a std::uint64_t: pass it on whole, and the result too.
template <std::uint32_t Id>
using function_t = typename detail::ListedFunction<Id, false>::type;

// The same for a list that isn't proven on the newest build. The name is the reminder to compare it yourself.
template <std::uint32_t Id>
using unproven_function_t = typename detail::ListedFunction<Id, true>::type;

}  // namespace cdal
