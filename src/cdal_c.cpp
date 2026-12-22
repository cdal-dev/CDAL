// Shared runtime: exports the C ABI declared in cdal.h on top of the header-only core.
// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#define CDAL_BUILDING_DLL
#include "cdal/cdal.h"
#include "cdal/cdal.hpp"
#include "runtime.hpp"
#ifdef CDAL_HAS_HOOKS
#include "adapters.hpp"
#include "cdal/hooks.h"
#endif

#include <algorithm>
#include <atomic>
#include <exception>
#include <memory>
#include <cstddef>
#include <mutex>
#include <new>
#include <set>
#include <shared_mutex>
#include <string>
#include <vector>

#ifdef _MSC_VER
#include <intrin.h>  // _ReturnAddress
#define CDAL_CALLER() reinterpret_cast<std::uintptr_t>(_ReturnAddress())
#else
#define CDAL_CALLER() reinterpret_cast<std::uintptr_t>(__builtin_return_address(0))
#endif

namespace {

// Calls that read the database hold `mutex` shared for the whole call; init and cdal_reinit hold it
// alone, so a reinit never changes the database in the middle of a lookup.
struct Runtime {
    std::shared_mutex mutex;
    cdal::Library lib;
    bool attempted = false;
    bool reinit = false;  // the last start was cdal_reinit: later cdal_init calls leave it as it is
    cdal_result result = CDAL_E_NOT_INITIALIZED;
    std::set<std::string> failed;   // options that a start failed with (options_key)
    std::set<std::string> ignored;  // notes about ignored options already in hooks.log
    std::string starter;            // module whose cdal_init started CDAL, "" for a lookup
    const char* build = "";
    std::set<std::string> builds;  // every build name handed out; cdal_build_name's text stays valid
};

Runtime& rt() {
    static auto* r = new Runtime;  // outlives static destruction of loaded plugins
    return *r;
}

thread_local std::string t_error;

// Lets the scanner see the game's bytes under CDAL's own hooks and patches.
void see_through_hooks(cdal::Library& lib) {
#ifdef CDAL_HAS_HOOKS
    lib.set_hooked_bytes(&cdal_runtime_hooked_bytes);
#else
    (void)lib;
#endif
}

cdal_result set_error(cdal_result code, std::string msg) {
    t_error = std::move(msg);
    return code;
}

// The catch (...) of every export: an exception must never leave cdal.dll. The caller may be C, or a mod
// built with another compiler or runtime, where it would end the game. Mostly out of memory.
cdal_result caught() noexcept {
    try {
        try {
            throw;
        } catch (const std::bad_alloc&) {
            t_error = "out of memory";
        } catch (const std::exception& e) {
            t_error = std::string("internal error: ") + e.what();
        } catch (...) {
            t_error = "internal error";
        }
    } catch (...) {
        t_error.clear();  // no memory for the text either
    }
    return CDAL_E_INTERNAL;
}

bool read_options(const cdal_init_options* o, cdal::Options& opt) {
    if (o) {
        if (o->struct_size < sizeof(uint32_t)) {
            set_error(CDAL_E_ARGS, "cdal_init_options.struct_size not set");
            return false;
        }
        // Fields beyond what the caller's struct holds keep their defaults.
        auto has = [&](size_t end) { return o->struct_size >= end; };
        if (has(offsetof(cdal_init_options, directory_utf8) + sizeof(o->directory_utf8)) && o->directory_utf8)
            opt.directory = cdal::detail::path_from_utf8(o->directory_utf8);
        if (has(offsetof(cdal_init_options, module_base) + sizeof(o->module_base)))
            opt.module_base = static_cast<const std::uint8_t*>(o->module_base);
        if (has(offsetof(cdal_init_options, module_size) + sizeof(o->module_size)))
            opt.module_size = o->module_size;
        if (has(offsetof(cdal_init_options, allow_scan) + sizeof(o->allow_scan)))
            opt.allow_scan = o->allow_scan != 0;
        if (has(offsetof(cdal_init_options, embedded_size) + sizeof(o->embedded_size))) {
            opt.embedded_data = static_cast<const std::uint8_t*>(o->embedded_data);
            opt.embedded_size = o->embedded_size;
        }
    }
    // On the game itself, remember scan results per executable, so a build without stored values
    // costs one slow start, not one on every start. A caller's own module (tools, tests) never does.
    opt.scan_cache = opt.module_base == nullptr;
    return true;
}

// What a start would use, to not try the same thing again after it failed.
std::string options_key(const cdal::Options& o) {
    return cdal::detail::path_utf8(o.directory) + "|" + std::to_string(reinterpret_cast<std::uintptr_t>(o.module_base)) +
           "|" + std::to_string(o.module_size) + "|" +
           std::to_string(reinterpret_cast<std::uintptr_t>(o.embedded_data)) + "|" + std::to_string(o.embedded_size);
}

cdal_result do_init(const cdal::Options& opt, std::filesystem::path* fail_dir = nullptr,
                    std::string* fail_err = nullptr) {
    Runtime& r = rt();
    r.attempted = true;
    r.result = CDAL_E_NOT_INITIALIZED;
    see_through_hooks(r.lib);
    if (!r.lib.init(opt)) {
        r.result = CDAL_E_NO_DATABASE;
        r.failed.insert(options_key(opt));
        if (fail_dir) *fail_dir = opt.directory;
        if (fail_err) *fail_err = r.lib.last_error();
        return set_error(r.result, r.lib.last_error());
    }
    r.build = r.builds.insert(r.lib.build()).first->c_str();
    r.result = CDAL_OK;
#ifdef CDAL_HAS_HOOKS
    cdal::adapters::reset_runtime_cache();
#endif
    return CDAL_OK;
}

// Initialises on first use, then holds the database for reading in `lock` until the caller returns.
// With start_session, the first successful call also starts the session record (cdal_session_start),
// with no lock held. Only the C API's entry points pass it: their callers hold none of CDAL's locks,
// while cdal_runtime_library() may be called with the hook mutex held, which the session start takes.
cdal_result ready(std::shared_lock<std::shared_mutex>& lock, bool start_session = true) {
    Runtime& r = rt();
    lock = std::shared_lock<std::shared_mutex>(r.mutex);
    if (!r.attempted) {
        std::filesystem::path fail_dir;
        std::string fail_err;
        lock.unlock();
        {
            std::unique_lock<std::shared_mutex> init(r.mutex);
            cdal::Options opt;
            read_options(nullptr, opt);
            if (!r.attempted) do_init(opt, &fail_dir, &fail_err);
        }
        if (!fail_err.empty()) cdal_session_init_failed(fail_dir, fail_err);
        lock.lock();
    }
    if (start_session && r.result == CDAL_OK && cdal_session_pending()) {
        const std::filesystem::path dir = r.lib.directory();
        const std::string build = r.build;
        const bool matched = r.lib.exact_match();
        const std::vector<std::string> skipped = r.lib.skipped();
        const std::string source = r.lib.source();
        lock.unlock();
        cdal_session_start(dir, build, matched);
        static std::atomic<bool> told{false};
        if (!skipped.empty() && !told.exchange(true))
            for (const auto& s : skipped)
                cdal_session_log(dir, "warning: skipped a database that can't be used, " + s + "; using " + source);
        lock.lock();
    }
    if (r.result != CDAL_OK) return set_error(r.result, r.lib.last_error());
    return CDAL_OK;
}

std::string caller_module(std::uintptr_t caller) {
    std::string m = cdal_runtime_module_name(caller);
    return m.empty() ? "(unknown module)" : m;
}

// cdal_init and cdal_init_ex: starts CDAL, or starts it again with other options after a failure, so one mod's
// bad options or missing folder doesn't keep every other mod off. Once CDAL runs, a later call can only turn
// scanning on; a folder or module it asked for that isn't the one in use is noted in hooks.log.
cdal_result start(const cdal_init_options* options, std::uintptr_t caller) {
    cdal::Options opt;
    if (!read_options(options, opt)) return CDAL_E_ARGS;
    Runtime& r = rt();
    std::filesystem::path fail_dir;
    std::string fail_err, note;
    cdal_result err = CDAL_OK;
    {
        std::unique_lock<std::shared_mutex> lock(r.mutex);
        if (!r.attempted || (r.result != CDAL_OK && !r.failed.count(options_key(opt)))) {
            err = do_init(opt, &fail_dir, &fail_err);
            if (err == CDAL_OK) {
                r.reinit = false;
                r.starter = cdal_runtime_module_name(caller);
            }
        } else if (r.result == CDAL_OK && !r.reinit) {
            if (opt.allow_scan) r.lib.enable_scan();
            std::error_code ec;
            const bool other_dir = !opt.directory.empty() && opt.directory != r.lib.directory() &&
                                   !std::filesystem::equivalent(opt.directory, r.lib.directory(), ec);
            const bool other_module = opt.module_base && opt.module_base != r.lib.image().base();
            if (other_dir || other_module) {
                note = "note: " + caller_module(caller) + " asked CDAL to use " +
                       (other_dir ? "the folder " + cdal::detail::path_utf8(opt.directory) : std::string("another module")) +
                       ", but " + (r.starter.empty() ? std::string("an earlier call") : r.starter) +
                       " had already started it with " + r.lib.source() + ", which stays in use for every mod";
                if (!r.ignored.insert(note).second) note.clear();
            }
        }
    }
    if (!fail_err.empty()) cdal_session_init_failed(fail_dir, fail_err);
    if (err != CDAL_OK) return err;
    std::shared_lock<std::shared_mutex> lock;
    const cdal_result e = ready(lock);  // starts the session, outside the lock
    if (e == CDAL_OK && !note.empty()) cdal_session_log(r.lib.directory(), note);
    return e;
}

bool resolve_adapted_in(cdal::Library& lib, const cdal::AdapterRecord& ad, cdal_entry_info* out, std::string& err) {
    const uint32_t size = out->struct_size;
    cdal_entry_info info{};
    info.struct_size = size;
    info.id = ad.id;
    const auto* db = lib.database();
    const auto* old_e = db ? db->find(ad.id) : nullptr;
    const auto* tgt_e = db ? db->find(ad.target_id) : nullptr;
    if (old_e) {
        info.name = old_e->name.data();
        info.kind = static_cast<cdal_kind>(old_e->kind);
    }
    if (!lib.exact_match() || !db || !old_e || !tgt_e) {
        err = "adapter requires an exact build database";
        std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
        return false;
    }
    const auto tgt_rec = lib.lookup(ad.target_id);
    if (!tgt_rec.ok ||
        (tgt_rec.status != cdal::Status::Resolved && tgt_rec.status != cdal::Status::Verified)) {
        err = "adapter target " + std::to_string(ad.target_id) + " is not resolved";
        std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
        return false;
    }
    const std::uintptr_t tgt_addr =
        reinterpret_cast<std::uintptr_t>(lib.image().base()) + static_cast<std::uintptr_t>(tgt_rec.value);
    const std::size_t max_bytes =
        tgt_rec.value < lib.image().size() ? lib.image().size() - static_cast<std::size_t>(tgt_rec.value) : 0;
#ifdef CDAL_HAS_HOOKS
    if (ad.kind == cdal::AdapterKind::RegAlias || ad.kind == cdal::AdapterKind::ReturnAddressMap) {
        if (!cdal::adapters::verify_code_adapter(ad, tgt_addr, max_bytes, err)) {
            std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
            return false;
        }
        info.kind = CDAL_KIND_CODE;
        info.status = CDAL_STATUS_ADAPTED;
        info.ok = 1;
        info.value = ad.kind == cdal::AdapterKind::ReturnAddressMap ? tgt_rec.value : 0;
        info.address = ad.kind == cdal::AdapterKind::ReturnAddressMap ? tgt_addr : 0;
        std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
        return true;
    }
    const std::uintptr_t thunk =
        cdal::adapters::ensure_call_thunk(ad, tgt_addr, old_e->name.data(), tgt_e->name.data(), err);
    if (!thunk) {
        std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
        return false;
    }
    info.kind = CDAL_KIND_FUNCTION;
    info.status = CDAL_STATUS_ADAPTED;
    info.ok = 1;
    info.value = 0;
    info.address = thunk;
    std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
    return true;
#else
    (void)tgt_addr;
    err = "contract adapters require cdal.dll hook support";
    std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
    return false;
#endif
}

void fill(cdal::Library& lib, const cdal::Record& rec, cdal_entry_info* out) {
    const uint32_t size = out->struct_size;
    cdal_entry_info info{};
    info.struct_size = size;
    info.id = rec.id;
    if (auto* db = lib.database()) {
        if (auto* e = db->find(rec.id)) info.name = e->name.data();  // NUL-terminated inside the file
    }
    info.kind = static_cast<cdal_kind>(rec.kind);
    info.status = static_cast<cdal_status>(rec.status);
    info.ok = rec.ok ? 1 : 0;
    info.value = rec.value;
    if (rec.ok && cdal::is_address(rec.kind))
        info.address = reinterpret_cast<uintptr_t>(lib.image().base()) + static_cast<uintptr_t>(rec.value);
    std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
}

// The bodies shared by the global functions and the cdal_pack_* ones.
cdal_result lookup_in(cdal::Library& lib, uint32_t id, cdal_entry_info* out) {
    if (lib.exact_match()) {
        if (const auto* db = lib.database()) {
            if (const auto* ad = db->find_adapter(id)) {
                std::string err;
                if (resolve_adapted_in(lib, *ad, out, err)) return CDAL_OK;
                const auto* e = db->find(id);
                return set_error(CDAL_E_UNRESOLVED, (e ? std::string(e->name) + ": " : std::string()) + err);
            }
        }
    }
    const auto rec = lib.lookup(id);
    if (rec.name.empty() && !rec.ok) return set_error(CDAL_E_UNKNOWN_ID, rec.error);
    fill(lib, rec, out);
    return rec.ok ? CDAL_OK : set_error(CDAL_E_UNRESOLVED, rec.name + ": " + rec.error);
}

uintptr_t address_in(cdal::Library& lib, uint32_t id) {
    if (lib.exact_match()) {
        if (const auto* db = lib.database()) {
            if (const auto* ad = db->find_adapter(id)) {
                cdal_entry_info info{};
                info.struct_size = sizeof info;
                std::string err;
                if (!resolve_adapted_in(lib, *ad, &info, err)) {
                    set_error(CDAL_E_UNRESOLVED, err);
                    return 0;
                }
                if (!info.address) {
                    set_error(CDAL_E_UNRESOLVED, "reg_alias requires cdal_hook_mid_id (no callable address)");
                    return 0;
                }
                return info.address;
            }
        }
    }
    const auto rec = lib.lookup(id);
    if (!rec.ok) {
        set_error(rec.name.empty() ? CDAL_E_UNKNOWN_ID : CDAL_E_UNRESOLVED, rec.error);
        return 0;
    }
    if (!cdal::is_address(rec.kind)) {
        set_error(CDAL_E_WRONG_KIND, rec.name + " is not an address");
        return 0;
    }
    return reinterpret_cast<uintptr_t>(lib.image().base()) + static_cast<uintptr_t>(rec.value);
}

uint32_t id_in(cdal::Library& lib, const char* name) {
    auto id = lib.id_of(name);
    if (!id) set_error(CDAL_E_UNKNOWN_ID, std::string("unknown name ") + name);
    return id ? *id : 0;
}

void copy_to(char* out, std::size_t n, const std::string& s) {
    const std::size_t k = s.size() < n - 1 ? s.size() : n - 1;
    std::memcpy(out, s.data(), k);
    out[k] = 0;
}

// The same for a reason people read: a cut one ends in "...".
void copy_reason(char* out, std::size_t n, const std::string& s) {
    copy_to(out, n, s.size() < n ? s : s.substr(0, n - 4) + "...");
}

// The missing IDs for a caller's buffer. A list that doesn't fit ends after a whole entry with how many were
// left out, so a cut list never reads as a complete one.
std::string fit_list(const std::vector<std::string>& parts, std::size_t room) {
    std::string all;
    for (const auto& p : parts) all += (all.empty() ? "" : "; ") + p;
    if (all.size() <= room) return all;
    std::string best;
    std::string head;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        head += (i ? "; " : "") + parts[i];
        const std::string text = head + "; and " + std::to_string(parts.size() - i - 1) + " more";
        if (text.size() > room) break;
        best = text;
    }
    if (!best.empty()) return best;
    if (room > 3) return all.substr(0, room - 3) + "...";
    return all.substr(0, room);
}

cdal_result require_in(cdal::Library& lib, const uint32_t* ids, uint32_t count, char* msg, size_t msg_size,
                       std::string* missing_out = nullptr) {
    std::vector<std::string> parts;
    lib.prefetch(ids, count);
    const auto* db = lib.database();
    const bool adapters = lib.exact_match() && db && !db->adapters().empty();
    for (uint32_t i = 0; i < count; ++i) {
        if (adapters) {
            cdal_entry_info info{};
            info.struct_size = sizeof info;
            if (lookup_in(lib, ids[i], &info) != CDAL_OK) parts.push_back(t_error);
        } else if (const auto rec = lib.lookup(ids[i]); !rec.ok) {
            parts.push_back((rec.name.empty() ? std::to_string(rec.id) : rec.name) + ": " + rec.error);
        }
    }
    const std::string missing = fit_list(parts, std::string::npos);
    if (missing_out) *missing_out = missing;
    if (msg && msg_size) copy_to(msg, msg_size, fit_list(parts, msg_size - 1));
    return parts.empty() ? CDAL_OK : set_error(CDAL_E_UNRESOLVED, missing);
}

cdal_result entry_at_in(cdal::Library& lib, uint32_t index, cdal_entry_info* out) {
    const auto* db = lib.database();
    if (index >= db->size()) return set_error(CDAL_E_ARGS, "index out of range");
    const uint32_t id = db->at(index).id;
    if (lib.exact_match()) {
        if (const auto* ad = db->find_adapter(id)) {
            std::string err;
            resolve_adapted_in(lib, *ad, out, err);
            return CDAL_OK;
        }
    }
    fill(lib, lib.lookup(id), out);
    return CDAL_OK;
}

bool bad_info(const cdal_entry_info* out) { return !out || out->struct_size < sizeof(uint32_t) * 2; }

// Order-insensitive hash of an ID set (disjoint per pack name); never 0, which means "no IDs".
std::uint64_t ids_hash(const uint32_t* ids, uint32_t count, const char* pack = nullptr) {
    if (!ids || !count) return 0;
    std::vector<uint32_t> v(ids, ids + count);
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    std::uint64_t h = 1469598103934665603ull;
    if (pack && *pack) {
        for (const char* p = pack; *p; ++p) h = (h ^ static_cast<unsigned char>(*p)) * 1099511628211ull;
        h = (h ^ 0xFFu) * 1099511628211ull;
    }
    for (const uint32_t id : v)
        for (int b = 0; b < 4; ++b) h = (h ^ ((id >> (8 * b)) & 0xFF)) * 1099511628211ull;
    return h ? h : 1;
}

// A failed cdal_require or cdal_pack_require goes into the feature table under the module that
// called it, and into hooks.log when that row changes.
void record_failed_require(std::uintptr_t caller, const uint32_t* ids, uint32_t count, const std::string& missing,
                           const std::string& build, const char* pack, const std::filesystem::path& dir) {
    CdalFeatureRow row{};
    const std::string module = caller_module(caller);
    const std::string where = pack ? " in pack " + std::string(pack) : std::string();
    copy_to(row.module, sizeof row.module, module);
    copy_reason(row.reason, sizeof row.reason, "missing on " + build + where + ": " + missing);
    row.state = CDAL_FEATURE_OFF;
    row.ids = ids_hash(ids, count, pack);
    row.error_code = CDAL_FEATURE_ERR_MISSING_ID;
    if (cdal_session_feature(row) == CdalFeatureUpdate::Updated)
        cdal_session_log(dir, module + ": require failed on " + build + where + ": " + missing);
}

// A successful require after a failed one of the same IDs: that row goes back on. Cheap when no
// failed require is still off.
void record_require_ok(std::uintptr_t caller, const uint32_t* ids, uint32_t count, const std::string& build,
                       const char* pack, const std::filesystem::path& dir) {
    if (!cdal_session_has_unnamed_off()) return;
    const std::string module = caller_module(caller);
    if (cdal_session_require_ok(module.c_str(), ids_hash(ids, count, pack))) {
        const std::string where = pack ? " in pack " + std::string(pack) : std::string();
        cdal_session_log(dir, module + ": require succeeded on " + build + where + " after failing before");
    }
}

// Strings handed out by cdal_feature_at: never freed, so they stay valid.
const char* intern(const std::string& s) {
    static std::mutex m;
    static auto* strings = new std::set<std::string>;
    std::lock_guard<std::mutex> lock(m);
    return strings->insert(s).first->c_str();
}

}  // namespace

struct cdal_pack {
    cdal::Library lib;
    std::string build;
    std::string name;
};

RuntimeLibrary cdal_runtime_library() {
    std::string saved = t_error;
    RuntimeLibrary held;
    if (ready(held.lock, false) == CDAL_OK) {
        held.lib = &rt().lib;
        t_error = std::move(saved);
    } else {
        held.lock.unlock();
        if (!saved.empty()) t_error = std::move(saved);
    }
    return held;
}

void cdal_runtime_begin() {
    if (!cdal_session_pending()) return;
    std::string saved = t_error;
    {
        std::shared_lock<std::shared_mutex> lock;
        ready(lock);
    }
    t_error = std::move(saved);
}

cdal_result cdal_runtime_caught() noexcept { return caught(); }

void cdal_runtime_set_error(std::string msg) { t_error = std::move(msg); }

extern "C" {

CDAL_API uint32_t cdal_api_version(void) { return CDAL_API_VERSION; }
CDAL_API const char* cdal_library_version(void) { return CDAL_VERSION_STRING; }

CDAL_API cdal_result cdal_init(void) try {
    return start(nullptr, CDAL_CALLER());
} catch (...) {
    return caught();
}

CDAL_API cdal_result cdal_init_ex(const cdal_init_options* options) try {
    return start(options, CDAL_CALLER());
} catch (...) {
    return caught();
}

CDAL_API cdal_result cdal_reinit(const cdal_init_options* options) try {
    std::filesystem::path fail_dir;
    std::string fail_err;
    cdal::Options opt;
    if (!read_options(options, opt)) return CDAL_E_ARGS;
    cdal_result e;
    {
        std::unique_lock<std::shared_mutex> lock(rt().mutex);
        rt().reinit = true;
        e = do_init(opt, &fail_dir, &fail_err);
    }
    if (!fail_err.empty()) cdal_session_init_failed(fail_dir, fail_err);
    if (e == CDAL_OK) cdal_runtime_begin();
    return e;
} catch (...) {
    return caught();
}

CDAL_API cdal_result cdal_lookup(uint32_t id, cdal_entry_info* out) try {
    if (bad_info(out)) return set_error(CDAL_E_ARGS, "out.struct_size not set");
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) return e;
    return lookup_in(rt().lib, id, out);
} catch (...) {
    return caught();
}

CDAL_API uintptr_t cdal_address(uint32_t id) try {
    std::shared_lock<std::shared_mutex> lock;
    if (ready(lock) != CDAL_OK) return 0;
    return address_in(rt().lib, id);
} catch (...) {
    caught();
    return 0;
}

CDAL_API uint32_t cdal_id_by_name(const char* name) try {
    if (!name) return 0;
    std::shared_lock<std::shared_mutex> lock;
    if (ready(lock) != CDAL_OK) return 0;
    return id_in(rt().lib, name);
} catch (...) {
    caught();
    return 0;
}

CDAL_API uintptr_t cdal_address_by_name(const char* name) try {
    const uint32_t id = cdal_id_by_name(name);
    return id ? cdal_address(id) : 0;
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_value(uint32_t id, uint64_t* out) try {
    if (!out) return set_error(CDAL_E_ARGS, "out is NULL");
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) return e;
    const auto rec = rt().lib.lookup(id);
    if (!rec.ok) return set_error(rec.name.empty() ? CDAL_E_UNKNOWN_ID : CDAL_E_UNRESOLVED, rec.error);
    if (rec.kind != cdal::Kind::Offset) return set_error(CDAL_E_WRONG_KIND, rec.name + " is not an offset");
    *out = rec.value;
    return CDAL_OK;
} catch (...) {
    return caught();
}

CDAL_API cdal_result cdal_require(const uint32_t* ids, uint32_t count, char* msg, size_t msg_size) try {
    const std::uintptr_t caller = CDAL_CALLER();
    if (msg && msg_size) msg[0] = 0;
    if (!ids && count) {
        const cdal_result e = set_error(CDAL_E_ARGS, "ids is NULL");
        if (msg && msg_size) copy_to(msg, msg_size, t_error);
        return e;
    }
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) {
        if (msg && msg_size) copy_to(msg, msg_size, t_error);
        return e;
    }
    std::string missing;
    const cdal_result r = require_in(rt().lib, ids, count, msg, msg_size, &missing);
    if (r != CDAL_OK) {
        const std::string why = t_error;
        record_failed_require(caller, ids, count, missing, rt().build, nullptr, rt().lib.directory());
        t_error = why;
    } else {
        record_require_ok(caller, ids, count, rt().build, nullptr, rt().lib.directory());
    }
    return r;
} catch (...) {
    return caught();
}

CDAL_API uint32_t cdal_entry_count(void) try {
    std::shared_lock<std::shared_mutex> lock;
    if (ready(lock) != CDAL_OK) return 0;
    return static_cast<uint32_t>(rt().lib.database()->size());
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_entry_at(uint32_t index, cdal_entry_info* out) try {
    if (bad_info(out)) return set_error(CDAL_E_ARGS, "out.struct_size not set");
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) return e;
    return entry_at_in(rt().lib, index, out);
} catch (...) {
    return caught();
}

CDAL_API const char* cdal_build_name(void) try {
    std::shared_lock<std::shared_mutex> lock(rt().mutex);
    return rt().result == CDAL_OK ? rt().build : "";
} catch (...) {
    caught();
    return "";
}
CDAL_API int cdal_build_matched(void) try {
    std::shared_lock<std::shared_mutex> lock(rt().mutex);
    return rt().result == CDAL_OK && rt().lib.exact_match() ? 1 : 0;
} catch (...) {
    caught();
    return 0;
}
CDAL_API int cdal_build_supports(uint32_t id, int require_checked) try {
    std::shared_lock<std::shared_mutex> lock(rt().mutex);
    if (rt().result != CDAL_OK) return 0;
    if (rt().lib.build_supports(id, require_checked != 0)) return 1;
    if (!rt().lib.exact_match()) return 0;
    const auto* db = rt().lib.database();
    const auto* ad = db ? db->find_adapter(id) : nullptr;
    if (!ad) return 0;
    if (require_checked && (!ad->checked() || !db->checked(ad->target_id))) return 0;
    cdal_entry_info info{};
    info.struct_size = sizeof info;
    std::string err;
    return resolve_adapted_in(rt().lib, *ad, &info, err) ? 1 : 0;
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_lookup_adapter(uint32_t id, cdal_adapter_info* out) try {
    if (!out || out->struct_size < sizeof(uint32_t))
        return set_error(CDAL_E_ARGS, "out.struct_size not set");
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) return e;
    const auto* db = rt().lib.database();
    const auto* ad = rt().lib.exact_match() && db ? db->find_adapter(id) : nullptr;
    if (!ad) return set_error(CDAL_E_UNRESOLVED, "ID is not adapted on this build");
    cdal_entry_info ei{};
    ei.struct_size = sizeof ei;
    std::string err;
    if (!resolve_adapted_in(rt().lib, *ad, &ei, err)) return set_error(CDAL_E_UNRESOLVED, err);
    cdal_adapter_info res{};
    res.struct_size = out->struct_size;
    res.id = ad->id;
    res.target_id = ad->target_id;
    res.kind = static_cast<cdal_adapter_kind>(ad->kind);
    res.checked = ad->checked() ? 1 : 0;
    std::memcpy(out, &res, out->struct_size < sizeof res ? out->struct_size : sizeof res);
    return CDAL_OK;
} catch (...) {
    return caught();
}
CDAL_API uint32_t cdal_build_flags(void) try {
    std::shared_lock<std::shared_mutex> lock(rt().mutex);
    return rt().result == CDAL_OK ? rt().lib.build_flags() : 0u;
} catch (...) {
    caught();
    return 0;
}
CDAL_API uint32_t cdal_check_contract(const char* subject, uint32_t number) try {
    std::shared_lock<std::shared_mutex> lock(rt().mutex);
    if (!subject || rt().result != CDAL_OK) return CDAL_CONTRACT_UNPROVEN;
    return static_cast<uint32_t>(rt().lib.check_contract(subject, number));
} catch (...) {
    caught();
    return CDAL_CONTRACT_UNPROVEN;
}
CDAL_API const char* cdal_last_error(void) { return t_error.c_str(); }

CDAL_API cdal_result cdal_write_report(const char* path_utf8) try {
    if (!path_utf8) return set_error(CDAL_E_ARGS, "path is NULL");
    std::shared_lock<std::shared_mutex> lock;
    if (auto e = ready(lock)) return e;
    return rt().lib.write_report(cdal::detail::path_from_utf8(path_utf8)) ? CDAL_OK
                                                                     : set_error(CDAL_E_IO, "cannot write report");
} catch (...) {
    return caught();
}

CDAL_API uintptr_t cdal_vtable_by_type(const char* type_name) try {
    if (!type_name) {
        set_error(CDAL_E_ARGS, "type_name is NULL");
        return 0;
    }
    std::shared_lock<std::shared_mutex> lock;
    if (ready(lock) != CDAL_OK) return 0;
    const uintptr_t vt = rt().lib.find_vtable(type_name);
    if (!vt) set_error(CDAL_E_UNRESOLVED, std::string("no unique RTTI vtable for ") + type_name);
    return vt;
} catch (...) {
    caught();
    return 0;
}

CDAL_API const char* cdal_class_name(const void* object) try {
    std::shared_lock<std::shared_mutex> lock;
    if (ready(lock) != CDAL_OK) return nullptr;
    const char* name = rt().lib.class_name(object);
    if (!name) set_error(CDAL_E_UNRESOLVED, "no RTTI for that object");
    return name;
} catch (...) {
    caught();
    return nullptr;
}

CDAL_API size_t cdal_demangle(const char* type_name, char* out, size_t out_size) try {
    const std::string plain = type_name ? cdal::demangle_rtti(type_name) : std::string();
    if (out && out_size) {
        const size_t n = plain.size() < out_size - 1 ? plain.size() : out_size - 1;
        std::memcpy(out, plain.data(), n);
        out[n] = 0;
    }
    return plain.size();
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_pack_open(const char* name, const cdal_init_options* options, cdal_pack** out) try {
    if (!out) return set_error(CDAL_E_ARGS, "out is NULL");
    *out = nullptr;
    if (!name || !cdal::valid_pack_name(name))
        return set_error(CDAL_E_ARGS, "pack name must be 1-32 characters of a-z, 0-9, _ and -");
    cdal::Options opt;
    if (!read_options(options, opt)) return CDAL_E_ARGS;
    opt.pack = name;
    auto p = std::make_unique<cdal_pack>();
    see_through_hooks(p->lib);
    if (!p->lib.init(opt)) {
        return set_error(CDAL_E_NO_DATABASE, std::string("pack ") + name + ": " + p->lib.last_error());
    }
    p->build = p->lib.build();
    p->name = name;
    *out = p.release();
    return CDAL_OK;
} catch (...) {
    return caught();
}

CDAL_API void cdal_pack_close(cdal_pack* pack) { delete pack; }

CDAL_API cdal_result cdal_pack_lookup(cdal_pack* pack, uint32_t id, cdal_entry_info* out) try {
    if (!pack || bad_info(out)) return set_error(CDAL_E_ARGS, "pack is NULL or out.struct_size not set");
    return lookup_in(pack->lib, id, out);
} catch (...) {
    return caught();
}

CDAL_API uintptr_t cdal_pack_address(cdal_pack* pack, uint32_t id) try {
    if (!pack) {
        set_error(CDAL_E_ARGS, "pack is NULL");
        return 0;
    }
    return address_in(pack->lib, id);
} catch (...) {
    caught();
    return 0;
}

CDAL_API uint32_t cdal_pack_id_by_name(cdal_pack* pack, const char* name) try {
    if (!pack || !name) {
        set_error(CDAL_E_ARGS, "pack or name is NULL");
        return 0;
    }
    return id_in(pack->lib, name);
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_pack_require(cdal_pack* pack, const uint32_t* ids, uint32_t count, char* msg,
                                       size_t msg_size) try {
    if (msg && msg_size) msg[0] = 0;
    const std::uintptr_t caller = CDAL_CALLER();
    if (!pack || (!ids && count)) {
        const cdal_result e = set_error(CDAL_E_ARGS, "pack or ids is NULL");
        if (msg && msg_size) copy_to(msg, msg_size, t_error);
        return e;
    }
    std::string missing;
    const cdal_result r = require_in(pack->lib, ids, count, msg, msg_size, &missing);
    if (r != CDAL_OK) {
        const std::string why = t_error;
        std::filesystem::path dir;  // hooks.log is in CDAL's own folder, not the pack's
        {
            std::shared_lock<std::shared_mutex> lock;
            if (ready(lock) == CDAL_OK) dir = rt().lib.directory();
        }
        record_failed_require(caller, ids, count, missing, pack->build, pack->name.c_str(), dir);
        t_error = why;
    } else if (cdal_session_has_unnamed_off()) {
        const std::string saved = t_error;
        std::filesystem::path dir;
        {
            std::shared_lock<std::shared_mutex> lock;
            if (ready(lock) == CDAL_OK) dir = rt().lib.directory();
        }
        t_error = saved;
        record_require_ok(caller, ids, count, pack->build, pack->name.c_str(), dir);
    }
    return r;
} catch (...) {
    return caught();
}

CDAL_API uint32_t cdal_pack_entry_count(cdal_pack* pack) try {
    return pack ? static_cast<uint32_t>(pack->lib.database()->size()) : 0;
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_pack_entry_at(cdal_pack* pack, uint32_t index, cdal_entry_info* out) try {
    if (!pack || bad_info(out)) return set_error(CDAL_E_ARGS, "pack is NULL or out.struct_size not set");
    return entry_at_in(pack->lib, index, out);
} catch (...) {
    return caught();
}

CDAL_API const char* cdal_pack_build_name(cdal_pack* pack) try {
    return pack ? pack->build.c_str() : "";
} catch (...) {
    caught();
    return "";
}
CDAL_API int cdal_pack_build_matched(cdal_pack* pack) try {
    return pack && pack->lib.exact_match() ? 1 : 0;
} catch (...) {
    caught();
    return 0;
}

CDAL_API cdal_result cdal_pack_write_report(cdal_pack* pack, const char* path_utf8) try {
    if (!pack || !path_utf8) return set_error(CDAL_E_ARGS, "pack or path is NULL");
    return pack->lib.write_report(cdal::detail::path_from_utf8(path_utf8)) ? CDAL_OK
                                                                          : set_error(CDAL_E_IO, "cannot write report");
} catch (...) {
    return caught();
}

CDAL_API cdal_result cdal_report_feature(const cdal_feature_report* report) try {
    const std::uintptr_t caller = CDAL_CALLER();
    if (!report || report->struct_size < offsetof(cdal_feature_report, reason) + sizeof(report->reason))
        return set_error(CDAL_E_ARGS, "cdal_feature_report.struct_size not set");
    if (!report->owner || !*report->owner || !report->feature || !*report->feature)
        return set_error(CDAL_E_ARGS, "cdal_feature_report needs an owner and a feature name");
    if (report->state != CDAL_FEATURE_ON && report->state != CDAL_FEATURE_OFF)
        return set_error(CDAL_E_ARGS, "cdal_feature_report.state must be CDAL_FEATURE_ON or CDAL_FEATURE_OFF");
    const bool has_ids = report->struct_size >= offsetof(cdal_feature_report, id_count) + sizeof(report->id_count);
    if (has_ids && !report->ids && report->id_count > 0)
        return set_error(CDAL_E_ARGS, "cdal_feature_report.ids is NULL with nonzero id_count");
    // On x64 the API 9 field occupies the final four padding bytes of the API 6-8 layout.
    // The two reports have the same size, so only a recognized value can be used as a code.
    constexpr auto code_end = offsetof(cdal_feature_report, error_code) + sizeof(report->error_code);
    uint32_t code = CDAL_FEATURE_ERR_NONE;
    if (report->struct_size >= code_end) {
        std::memcpy(&code, &report->error_code, sizeof code);
        if (code > CDAL_FEATURE_ERR_OTHER) {
            if (report->struct_size != code_end || sizeof(void*) != 8)
                return set_error(CDAL_E_ARGS, "cdal_feature_report.error_code is invalid");
            code = CDAL_FEATURE_ERR_NONE;
        }
    }
    CdalFeatureRow row{};
    const std::string module = caller_module(caller);
    copy_to(row.module, sizeof row.module, module);
    copy_to(row.owner, sizeof row.owner, report->owner);
    copy_to(row.feature, sizeof row.feature, report->feature);
    copy_reason(row.reason, sizeof row.reason, report->state == CDAL_FEATURE_OFF && report->reason ? report->reason : "");
    row.state = report->state;
    row.ids = has_ids ? ids_hash(report->ids, report->id_count) : 0;
    row.error_code = report->state == CDAL_FEATURE_OFF ? code : CDAL_FEATURE_ERR_NONE;
    const CdalFeatureUpdate upd = cdal_session_feature(row);
    if (upd == CdalFeatureUpdate::Unchanged) return CDAL_OK;  // nothing new
    const std::string why = t_error;
    std::filesystem::path dir;
    {
        std::shared_lock<std::shared_mutex> lock;
        if (ready(lock) == CDAL_OK) dir = rt().lib.directory();
    }
    t_error = why;
    if (upd == CdalFeatureUpdate::Full) {
        static std::atomic<bool> full_logged{false};
        if (!full_logged.exchange(true))
            cdal_session_log(dir, "warning: feature table is full (256 rows); further new features are not recorded");
        return set_error(CDAL_E_FULL, "feature table is full (256 rows)");
    }
    std::string line = std::string(row.state == CDAL_FEATURE_ON ? "feature on: " : "feature off: ") + row.owner + " / " +
                       row.feature + " (" + module + ")";
    if (row.state == CDAL_FEATURE_OFF) {
        line += std::string(": ") + (*row.reason ? row.reason : "no reason given");
        const char* ec = cdal_feature_error_name(row.error_code);
        if (*ec) line += std::string(" [") + ec + "]";
    }
    cdal_session_log(dir, line);
    return CDAL_OK;
} catch (...) {
    return caught();
}

CDAL_API uint32_t cdal_feature_count(void) { return cdal_session_feature_count(); }

CDAL_API cdal_result cdal_feature_at(uint32_t index, cdal_feature_info* out) try {
    if (!out || out->struct_size < sizeof(uint32_t)) return set_error(CDAL_E_ARGS, "out.struct_size not set");
    CdalFeatureRow row{};
    if (!cdal_session_feature_at(index, row)) return set_error(CDAL_E_ARGS, "index out of range");
    const uint32_t size = out->struct_size;
    cdal_feature_info info{};
    info.struct_size = size;
    info.owner = intern(row.owner);
    info.feature = intern(row.feature);
    info.module = intern(row.module);
    info.state = row.state;
    info.reason = intern(row.reason);
    info.error_code = row.error_code;
    std::memcpy(out, &info, size < sizeof info ? size : sizeof info);
    return CDAL_OK;
} catch (...) {
    return caught();
}

namespace {
thread_local char t_crash_context[192] = "";
}  // namespace

}  // extern "C"

void cdal_runtime_set_crash_context(const char* context) noexcept {
    if (!context || !*context) {
        t_crash_context[0] = 0;
        return;
    }
    std::size_t i = 0;
    for (; i + 1 < sizeof(t_crash_context) && context[i]; ++i) {
        const unsigned char c = static_cast<unsigned char>(context[i]);
        t_crash_context[i] = c < 32 ? ' ' : static_cast<char>(c);
    }
    t_crash_context[i] = 0;
}

const char* cdal_runtime_crash_context() noexcept { return t_crash_context; }

extern "C" {

CDAL_API void cdal_set_crash_context(const char* context) { cdal_runtime_set_crash_context(context); }

CDAL_API uint32_t cdal_get_crash_context(char* out, size_t out_size) {
    if (!out || !out_size) return 0;
    const std::size_t n = std::strlen(t_crash_context);
    const std::size_t k = n < out_size - 1 ? n : out_size - 1;
    std::memcpy(out, t_crash_context, k);
    out[k] = 0;
    return 1;
}

}  // extern "C"
