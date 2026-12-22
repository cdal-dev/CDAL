// CDAL hooks: C++ wrapper over hooks.h. Needs the shared runtime (link cdal.lib).
//
//   static cdal::hooks::FunctionHook<int (*)(void*, int)> g_apply;
//   int detour(void* self, int delta) { return g_apply.original()(self, delta * 2); }
//
//   std::string err;
//   if (!g_apply.install(cdal::ids::StatusComponent::ApplyStatDelta, &detour, {"MyMod", 0}, &err)) log(err);
//
// Hooks are removed when the object is destroyed or reset().
//
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include "hooks.h"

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
    using Callback = std::function<void(cdal_context&)>;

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
    // Once the hook was placed, the callback is never freed: a game thread may have entered it just
    // before the unhook. That keeps one small std::function per removed mid hook.
    void drop() {
        if (!handle_) {
            fn_.reset();
            return;
        }
        handle_.reset();
        // Never freed, like the hook stubs, so this also works during static destruction.
        static auto* m = new std::mutex;
        static auto* kept = new std::vector<std::unique_ptr<Callback>>;
        std::lock_guard<std::mutex> lock(*m);
        kept->push_back(std::move(fn_));
    }

    static void thunk(cdal_context* ctx, void* user) { (*static_cast<Callback*>(user))(*ctx); }

    template <class Install>
    static MidHook make(Callback& fn, const Options& opt, std::string* err, Install install) {
        MidHook h;
        h.fn_ = std::make_unique<Callback>(std::move(fn));
        const auto o = opt.c();
        cdal_hook_handle handle = 0;
        if (install(&thunk, h.fn_.get(), &o, &handle) != CDAL_OK) set_err(err);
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
};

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
                       info.foreign, info.chain_index});
    }
    return out;
}

}  // namespace cdal::hooks
