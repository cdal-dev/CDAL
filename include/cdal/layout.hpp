// CDAL layouts: the types behind cdal/game.hpp. Include that one.
//
// A layout class holds a pointer to a game object. Its accessors ask CDAL for the field's offset on the game
// build that is running, so the same mod works when a field moves. Nothing here checks that the pointer is
// still valid: that is the caller's job, as with any game pointer.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include "cdal.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace cdal::game {

struct Vec3 {
    float x, y, z;
};

namespace detail {

// The offset an ID has on this game build, or nothing when CDAL has none. A found one is remembered; a missing
// one is asked for again, because the first call can come before cdal::init().
template <std::uint32_t Id>
std::optional<std::size_t> offset() {
    static std::atomic<std::uint64_t> known{0};  // the offset + 1
    if (const auto k = known.load(std::memory_order_relaxed)) return static_cast<std::size_t>(k - 1);
    const auto v = ::cdal::value(Id);
    if (!v || *v > 0x7FFFFFFF) return std::nullopt;  // no game object is that large
    known.store(*v + 1, std::memory_order_relaxed);
    return static_cast<std::size_t>(*v);
}

}  // namespace detail

// A plain value in a game object. Empty when the object pointer is null or this build has no offset for it.
template <class T>
class Field {
public:
    constexpr Field() = default;
    constexpr explicit Field(T* p) : p_(p) {}

    constexpr explicit operator bool() const { return p_ != nullptr; }
    constexpr T* ptr() const { return p_; }
    std::optional<T> get() const { return p_ ? std::optional<T>(*p_) : std::nullopt; }
    T value_or(T fallback) const { return p_ ? *p_ : fallback; }
    // False when there is nothing to write to. Read the field's note first: the game may not expect it.
    bool set(T v) const {
        if (!p_) return false;
        *p_ = v;
        return true;
    }

private:
    T* p_ = nullptr;
};

// A pointer to a game object, or null. Every class in cdal/game.hpp is one. Fields that point to a class
// without a layout give a plain Object.
class Object {
public:
    constexpr Object() = default;
    constexpr explicit Object(void* p) : p_(static_cast<std::byte*>(p)) {}
    explicit Object(std::uintptr_t address) : p_(reinterpret_cast<std::byte*>(address)) {}

    constexpr explicit operator bool() const { return p_ != nullptr; }
    void* ptr() const { return p_; }
    std::uintptr_t address() const { return reinterpret_cast<std::uintptr_t>(p_); }
    // The object's first pointer, for a comparison with cdal::address(ids::pa::...::vftable).
    std::uintptr_t vtable() const { return p_ ? *reinterpret_cast<const std::uintptr_t*>(p_) : 0; }

    friend bool operator==(const Object& a, const Object& b) { return a.p_ == b.p_; }
    friend bool operator!=(const Object& a, const Object& b) { return a.p_ != b.p_; }

protected:
    template <std::uint32_t Id>
    std::byte* at() const {
        if (!p_) return nullptr;
        const auto off = detail::offset<Id>();
        return off ? p_ + *off : nullptr;
    }
    template <class T, std::uint32_t Id>
    Field<T> field() const {
        return Field<T>(reinterpret_cast<T*>(at<Id>()));
    }
    template <class C, std::uint32_t Id>  // the object is a part of this one
    C part() const {
        return C(static_cast<void*>(at<Id>()));
    }
    template <class C, std::uint32_t Id>  // this one points to the object
    C follow() const {
        const auto* p = reinterpret_cast<void* const*>(at<Id>());
        return C(p ? *p : nullptr);
    }
    template <class C, std::uint32_t Id>  // CDAL's address holds a pointer to the object
    static C global() {
        const auto* p = reinterpret_cast<void* const*>(::cdal::address(Id));
        return C(p ? *p : nullptr);
    }

private:
    std::byte* p_ = nullptr;
};

// An array of pointers to game objects. Reads the count once, when you ask for the array.
template <class C>
class PointerArray {
public:
    class iterator {
    public:
        iterator(void* const* p) : p_(p) {}
        C operator*() const { return C(*p_); }
        iterator& operator++() {
            ++p_;
            return *this;
        }
        bool operator!=(const iterator& o) const { return p_ != o.p_; }

    private:
        void* const* p_;
    };

    PointerArray() = default;
    PointerArray(void* const* data, std::size_t count) : data_(data), count_(data ? count : 0) {}

    std::size_t size() const { return count_; }
    bool empty() const { return count_ == 0; }
    // A null object past the end, and for an entry that is null.
    C operator[](std::size_t i) const { return C(i < count_ ? data_[i] : nullptr); }
    iterator begin() const { return iterator(data_); }
    iterator end() const { return iterator(data_ ? data_ + count_ : data_); }

private:
    void* const* data_ = nullptr;
    std::size_t count_ = 0;
};

}  // namespace cdal::game
