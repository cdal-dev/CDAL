// CDAL hooks: C++ wrapper over hooks.h. Needs the shared runtime (link cdal.lib).
//
//   static cdal::hooks::FunctionHook<int (*)(void*, int)> g_apply;
//   int detour(void* self, int delta) { return g_apply.original()(self, delta * 2); }
//
//   std::string err;
//   if (!g_apply.install(cdal::ids::StatusComponent::ApplyStatDelta, &detour, {"MyMod", 0}, &err)) log(err);
//
// Hooks are removed when the object is destroyed or reset(). A feature with more than one hook or
// patch uses a HookGroup (below), which installs all of them or none.
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include "functions.hpp"
#include "hooks.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace cdal::hooks {

struct Options {
    std::string owner;  // your plugin's name, shown in CDAL/hooks.log
    std::int32_t priority = 0;  // higher runs first

    cdal_hook_options c() const {
        cdal_hook_options o{};
        o.struct_size = sizeof o;
        o.owner = owner.c_str();
        o.priority = priority;
        return o;
    }
};

inline void set_err(std::string* err) {
    if (err) *err = cdal_last_error();
}

namespace detail {
using MidCallback = std::function<void(cdal_context&)>;

inline void mid_thunk(cdal_context* ctx, void* user) { (*static_cast<MidCallback*>(user))(*ctx); }

// Once a mid hook was placed, its callback is never freed: a game thread may have entered it just
// before the unhook. That keeps one small std::function per removed mid hook.
inline void keep_forever(std::unique_ptr<MidCallback> fn) {
    // Never freed, like the hook stubs, so this also works during static destruction.
    static auto* m = new std::mutex;
    static auto* kept = new std::vector<std::unique_ptr<MidCallback>>;
    std::lock_guard<std::mutex> lock(*m);
    kept->push_back(std::move(fn));
}

template <class T>
struct Same {
    using type = T;
};
}  // namespace detail

// Owns one hook handle; unhooks on destruction.
class Handle {
public:
    Handle() = default;
    explicit Handle(cdal_hook_handle h) : h_(h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& o) noexcept : h_(std::exchange(o.h_, 0)) {}
    Handle& operator=(Handle&& o) noexcept {
        if (this != &o) {
            reset();
            h_ = std::exchange(o.h_, 0);
        }
        return *this;
    }
    ~Handle() { reset(); }

    void reset() {
        if (h_) cdal_unhook(std::exchange(h_, 0));
    }
    cdal_hook_handle get() const { return h_; }
    explicit operator bool() const { return h_ != 0; }

private:
    cdal_hook_handle h_ = 0;
};

// Install a function hook in place, on an object that outlives it (a global or a static).
// CDAL writes original() before the detour can first run, so the detour may call it at
// once, even when the game calls the function on another thread during install().
// The object can't be copied or moved, because detours read original() from it.
template <class Fn>
class FunctionHook {
public:
    FunctionHook() = default;
    FunctionHook(const FunctionHook&) = delete;
    FunctionHook& operator=(const FunctionHook&) = delete;

    bool install(std::uint32_t id, Fn detour, const Options& opt, std::string* err = nullptr) {
        reset();
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        const bool ok = cdal_hook_function_id(id, reinterpret_cast<void*>(detour), &original_, &o, &handle) == CDAL_OK;
        if (!ok) set_err(err);
        handle_ = Handle(handle);
        return ok;
    }

    // The same with the ID as a template argument: it doesn't compile when Fn doesn't fit the arguments CDAL has
    // proven for the ID (cdal/functions.hpp), or when none are proven. Needs cdal/ids.hpp.
    template <std::uint32_t Id>
    bool install(Fn detour, const Options& opt, std::string* err = nullptr) {
        static_assert(::cdal::detail::check_function<Id, Fn>());
        return install(Id, detour, opt, err);
    }

    bool install_at(std::uintptr_t target, Fn detour, const Options& opt, std::string* err = nullptr) {
        reset();
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        const bool ok = cdal_hook_function(target, reinterpret_cast<void*>(detour), &original_, &o, &handle) == CDAL_OK;
        if (!ok) set_err(err);
        handle_ = Handle(handle);
        return ok;
    }

    // The rest of the chain: call it to run lower-priority hooks and then the game's function.
    // It stays callable after reset(), for detours that are still running.
    Fn original() const { return reinterpret_cast<Fn>(original_); }
    explicit operator bool() const { return static_cast<bool>(handle_); }
    void reset() { handle_.reset(); }
    cdal_hook_handle handle() const { return handle_.get(); }

private:
    Handle handle_;
    void* original_ = nullptr;
};

class MidHook {
public:
    using Callback = detail::MidCallback;

    MidHook() = default;
    MidHook(MidHook&&) noexcept = default;
    MidHook& operator=(MidHook&& o) noexcept {
        if (this != &o) {
            drop();
            fn_ = std::move(o.fn_);
            handle_ = std::move(o.handle_);
        }
        return *this;
    }
    ~MidHook() { drop(); }

    static MidHook create(std::uint32_t id, Callback fn, const Options& opt, std::string* err = nullptr) {
        return make(fn, opt, err, [&](cdal_mid_fn f, void* user, const cdal_hook_options* o, cdal_hook_handle* out) {
            return cdal_hook_mid_id(id, f, user, o, out);
        });
    }

    static MidHook create_at(std::uintptr_t target, Callback fn, const Options& opt, std::string* err = nullptr) {
        return make(fn, opt, err, [&](cdal_mid_fn f, void* user, const cdal_hook_options* o, cdal_hook_handle* out) {
            return cdal_hook_mid(target, f, user, o, out);
        });
    }

    explicit operator bool() const { return static_cast<bool>(handle_); }
    // Removes the hook. A callback that another thread is running right now finishes normally.
    void reset() { drop(); }
    cdal_hook_handle handle() const { return handle_.get(); }

private:
    void drop() {
        if (!handle_) {
            fn_.reset();
            return;
        }
        handle_.reset();
        detail::keep_forever(std::move(fn_));
    }

    template <class Install>
    static MidHook make(Callback& fn, const Options& opt, std::string* err, Install install) {
        MidHook h;
        h.fn_ = std::make_unique<Callback>(std::move(fn));
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        if (install(&detail::mid_thunk, h.fn_.get(), &o, &handle) != CDAL_OK) set_err(err);
        h.handle_ = Handle(handle);
        return h;
    }

    std::unique_ptr<Callback> fn_;
    Handle handle_;
};

class Patch {
public:
    Patch() = default;

    static Patch create(std::uint32_t id, std::ptrdiff_t offset, const std::vector<std::uint8_t>& bytes,
                        const Options& opt, std::string* err = nullptr) {
        Patch p;
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        cdal_result r;
        if (offset == 0) {
            r = cdal_patch_id(id, bytes.data(), bytes.size(), &o, &handle);
        } else {
            // Check the ID before adding the offset. An address inside a call adapter no longer
            // identifies the adapter to cdal_patch, which only receives the final address.
            cdal_entry_info info{};
            info.struct_size = sizeof info;
            r = cdal_lookup(id, &info);
            if (r == CDAL_OK) {
                if (info.status == CDAL_STATUS_ADAPTED || !info.address) {
                    if (err) *err = info.status == CDAL_STATUS_ADAPTED ? "cannot patch an adapted ID"
                                                                       : "patch requires an address ID";
                    return p;
                }
                auto named = o;
                named.id = id;  // so hooks.log and the hook list still say which ID this patch belongs to
                r = cdal_patch(info.address + static_cast<std::uintptr_t>(offset), bytes.data(), bytes.size(), &named,
                               &handle);
            }
        }
        if (r != CDAL_OK) set_err(err);
        p.handle_ = Handle(handle);
        return p;
    }

    static Patch create_at(std::uintptr_t target, const std::vector<std::uint8_t>& bytes, const Options& opt,
                           std::string* err = nullptr) {
        Patch p;
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        if (cdal_patch(target, bytes.data(), bytes.size(), &o, &handle) != CDAL_OK) set_err(err);
        p.handle_ = Handle(handle);
        return p;
    }

    explicit operator bool() const { return static_cast<bool>(handle_); }
    void reset() { handle_.reset(); }

private:
    Handle handle_;
};

// The original() of a function hook in a HookGroup. Keep it as a global or static: detours read it.
template <class Fn>
class Original {
public:
    Original() = default;
    Original(const Original&) = delete;
    Original& operator=(const Original&) = delete;

    // As FunctionHook::original(): the next hook in the chain, then the game's function.
    Fn original() const { return reinterpret_cast<Fn>(p_); }
    void** slot() { return &p_; }

private:
    void* p_ = nullptr;
};

// One hook or patch of a HookGroup; made by the functions below.
struct GroupItem {
    cdal_hook_item c{};
    detail::MidCallback fn;
    std::vector<std::uint8_t> bytes;

    explicit GroupItem(cdal_hook_kind kind, std::uint32_t id, std::uintptr_t target, std::int32_t priority) {
        c.struct_size = sizeof c;
        c.kind = kind;
        c.id = id;
        c.target = target;
        c.priority = priority;
    }
};

template <class Fn>
GroupItem function(std::uint32_t id, typename detail::Same<Fn>::type detour, Original<Fn>& original,
                   std::int32_t priority = 0) {
    GroupItem i(CDAL_HOOK_FUNCTION, id, 0, priority);
    i.c.detour = reinterpret_cast<void*>(detour);
    i.c.original = original.slot();
    return i;
}

// The same with the ID as a template argument, checked as in FunctionHook::install<ID>. Needs cdal/ids.hpp.
template <std::uint32_t Id, class Fn>
GroupItem function(typename detail::Same<Fn>::type detour, Original<Fn>& original, std::int32_t priority = 0) {
    static_assert(::cdal::detail::check_function<Id, Fn>());
    return function(Id, detour, original, priority);
}

template <class Fn>
GroupItem function_at(std::uintptr_t target, typename detail::Same<Fn>::type detour, Original<Fn>& original,
                      std::int32_t priority = 0) {
    GroupItem i = function(0, detour, original, priority);
    i.c.target = target;
    return i;
}

inline GroupItem mid(std::uint32_t id, detail::MidCallback fn, std::int32_t priority = 0) {
    GroupItem i(CDAL_HOOK_MID, id, 0, priority);
    i.fn = std::move(fn);
    return i;
}

inline GroupItem mid_at(std::uintptr_t target, detail::MidCallback fn, std::int32_t priority = 0) {
    GroupItem i(CDAL_HOOK_MID, 0, target, priority);
    i.fn = std::move(fn);
    return i;
}

inline GroupItem patch(std::uint32_t id, std::ptrdiff_t offset, std::vector<std::uint8_t> bytes) {
    GroupItem i(CDAL_HOOK_PATCH, id, 0, 0);
    i.c.offset = offset;
    i.bytes = std::move(bytes);
    return i;
}

inline GroupItem patch_at(std::uintptr_t target, std::vector<std::uint8_t> bytes) {
    GroupItem i(CDAL_HOOK_PATCH, 0, target, 0);
    i.bytes = std::move(bytes);
    return i;
}

// Every hook and patch of one feature (hooks API 4, CDAL 0.11): install() places all of them or none.
//
//   static cdal::hooks::Original<ApplyFn> g_apply;
//   static cdal::hooks::HookGroup g_group;
//
//   if (!g_group.install("My Mod", "Half damage", {
//           cdal::hooks::function<ids::A::B>(&detour, g_apply),
//           cdal::hooks::mid(ids::C::D, [](cdal_context& ctx) { ctx.rax = 0; }),
//           cdal::hooks::patch(ids::E::F, 0, {0x90, 0x90}),
//       }, &err)) g_feature.off(err);
//
// enable(false) and enable(true) switch the whole group without unhooking. hooks.h says what a call that is
// already running sees when the group starts or stops. Install, enable and reset from one thread at a time.
class HookGroup {
public:
    enum class Start { On, Off };

    HookGroup() = default;
    HookGroup(const HookGroup&) = delete;
    HookGroup& operator=(const HookGroup&) = delete;
    ~HookGroup() {
        reset();
        release();  // reset() failed: the callbacks may still run
    }

    // owner and name as in cdal::Feature: your plugin's name and the feature's.
    bool install(const std::string& owner, const std::string& name, std::vector<GroupItem> items,
                 std::string* err = nullptr, Start start = Start::On) {
        if (!reset(err)) return false;
        std::vector<std::unique_ptr<detail::MidCallback>> callbacks;
        std::vector<cdal_hook_item> list;
        for (auto& i : items) {
            if (i.c.kind == CDAL_HOOK_MID && i.fn) {
                callbacks.push_back(std::make_unique<detail::MidCallback>(std::move(i.fn)));
                i.c.fn = &detail::mid_thunk;
                i.c.user = callbacks.back().get();
            } else if (i.c.kind == CDAL_HOOK_PATCH) {
                i.c.bytes = i.bytes.data();
                i.c.size = i.bytes.size();
            }
            list.push_back(i.c);
        }
        cdal_hook_group_options o{};
        o.struct_size = sizeof o;
        o.flags = start == Start::Off ? CDAL_HOOK_GROUP_START_OFF : 0u;
        o.owner = owner.c_str();
        o.name = name.c_str();
        cdal_hook_group group = 0;
        if (cdal_hook_group_install(&o, list.data(), static_cast<std::uint32_t>(list.size()), &group) != CDAL_OK) {
            set_err(err);
            return false;
        }
        group_ = group;
        callbacks_ = std::move(callbacks);
        on_ = start == Start::On;
        return true;
    }

    // False if a patch could not be written or taken out; the group then stays as it was.
    bool enable(bool on, std::string* err = nullptr) {
        if (cdal_hook_group_enable(group_, on ? 1u : 0u) != CDAL_OK) {
            set_err(err);
            return false;
        }
        on_ = on;
        return true;
    }

    bool enabled() const { return on_; }
    explicit operator bool() const { return group_ != 0; }  // installed, on or off
    cdal_hook_group handle() const { return group_; }

    // Removes the whole group. False if a patch could not be taken out; the group is then still installed.
    bool reset(std::string* err = nullptr) {
        if (!group_) return true;
        if (cdal_hook_group_remove(group_) != CDAL_OK) {
            set_err(err);
            return false;
        }
        group_ = 0;
        on_ = false;
        release();
        return true;
    }

private:
    void release() {
        for (auto& c : callbacks_) detail::keep_forever(std::move(c));
        callbacks_.clear();
    }

    std::vector<std::unique_ptr<detail::MidCallback>> callbacks_;
    std::atomic<cdal_hook_group> group_{0};
    std::atomic<bool> on_{false};
};

struct HookInfo {
    cdal_hook_handle handle;
    cdal_hook_kind kind;
    std::uintptr_t target;
    std::string owner;
    std::int32_t priority;
    std::uint32_t id;
    std::string name;
    std::string foreign;
    std::uint32_t chain_index;
    cdal_hook_group group = 0;  // hooks API 4: the group it belongs to, 0 if none
    bool off = false;           // its group is switched off
};

// How often a hook ran and what it cost (hooks API 5, CDAL 0.11). Zeros until cdal_hook_stats_set() starts
// measuring; hooks.h says what each mode measures. False for a patch or an unknown handle.
inline bool read_stats(cdal_hook_handle handle, cdal_hook_stats& out, std::string* err = nullptr) {
    out = {};
    out.struct_size = sizeof out;
    if (cdal_hook_stats_read(handle, &out) == CDAL_OK) return true;
    set_err(err);
    return false;
}

// The bytes at target as the game had them before CDAL hooked or patched them (hooks API 2,
// CDAL 0.6). Empty on failure, with the reason in *err. *changed says whether CDAL changes any of
// them right now. Bytes a non-CDAL hook changed first come back as that mod left them.
inline std::vector<std::uint8_t> read_original(std::uintptr_t target, std::size_t size, bool* changed = nullptr,
                                               std::string* err = nullptr) {
    std::vector<std::uint8_t> out(size);
    std::uint32_t c = 0;
    if (!size || cdal_read_original(target, out.data(), size, &c) != CDAL_OK) {
        if (!size && err) *err = "size is 0";
        else set_err(err);
        out.clear();
    }
    if (changed) *changed = c != 0;
    return out;
}

// Every hook and patch in the process, for menus and diagnostics.
inline std::vector<HookInfo> list() {
    std::vector<HookInfo> out;
    const std::uint32_t n = cdal_hook_count();
    for (std::uint32_t i = 0; i < n; ++i) {
        cdal_hook_info info{};
        info.struct_size = sizeof info;
        if (cdal_hook_at(i, &info) != CDAL_OK) break;
        out.push_back({info.handle, info.kind, info.target, info.owner, info.priority, info.id, info.name,
                       info.foreign, info.chain_index, info.group, info.off != 0});
    }
    return out;
}

}  // namespace cdal::hooks
