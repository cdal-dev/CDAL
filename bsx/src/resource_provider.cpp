// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "resource_provider.hpp"
#include "resource_order.hpp"
#include "settings.hpp"
#include <bsx/resource_report.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#include <windows.h>
#endif

namespace bsx::resources {
using Provider = bsx_resource_provider_v1;

struct Slot {
    bsx_plugin* owner = nullptr;
    std::string name;
    uint32_t serial = 0;
    uint32_t used = 0; // files it supplies in the published order; under Registry::writer
    Provider provider{};
    Catalog files; // empty: the plugin gave no list, so it is alone
    // Publication and lease count share a word. An acquire racing revocation
    // either precedes it and must drain, or fails without touching the plugin.
    std::atomic<uint64_t> gate{0};
    std::atomic<bool> faulted{false};
    std::mutex drain_mutex;
    std::condition_variable drained;
};
struct Table {
    std::vector<std::shared_ptr<Slot>> slots; // the last one wins
    Order order;                              // points into the slots' files
    bool unlisted() const noexcept { return slots.size() == 1 && slots[0]->files.empty(); }
};

namespace {
using Stat = bsx_resource_stat_v1;
using Result = bsx_resource_result;
constexpr uint64_t published = uint64_t{1} << 63;
constexpr uint32_t version = BSX_RESOURCE_PROVIDER_API_VERSION;
constexpr uint32_t replacement = BSX_RES_ENTRY_FLAG_REPLACE;
constexpr uint32_t addition = BSX_RES_ENTRY_FLAG_ADD;
constexpr uint32_t paired = BSX_RES_ENTRY_FLAG_ATOMIC;
constexpr uint32_t flags = BSX_RES_HOST_FLAG_EARLY_GUARANTEED |
                           BSX_RES_HOST_FLAG_EXACT_BUILD_MATCH | BSX_RES_HOST_FLAG_CHECKED_RESOURCE_IDS |
                           BSX_RES_HOST_FLAG_SHARED;
thread_local bsx_plugin* loading = nullptr;
thread_local bool in_provider = false;

const char* loading_name = "";

struct Registry {
    std::mutex writer; // registration, removal and the order; never held while a game thread waits
    std::vector<std::string> wanted; // set_order, lower case
    std::vector<std::string> notes;
    uint32_t serial = 0;
    std::atomic<uint32_t> revision{0};
    std::atomic<bool> any{false}; // lets the game's lookups skip the lock while nobody registered
    std::shared_mutex table_mutex; // only to copy or swap the pointer
    std::shared_ptr<const Table> table;
};

Registry registry;
static_assert(std::atomic<uint64_t>::is_always_lock_free, "provider lease must be lock-free");

std::shared_ptr<const Table> current() noexcept {
    std::shared_lock<std::shared_mutex> lock(registry.table_mutex);
    return registry.table;
}

// Under registry.writer.
void publish(std::vector<std::shared_ptr<Slot>> slots) {
    const auto rank = [](const Slot& s) {
        const auto it = std::find(registry.wanted.begin(), registry.wanted.end(), settings::lower(s.name));
        return it == registry.wanted.end() ? 0 : it - registry.wanted.begin() + 1;
    };
    std::stable_sort(slots.begin(), slots.end(), [&](const auto& a, const auto& b) {
        const auto x = rank(*a), y = rank(*b);
        return x != y ? x < y : a->serial < b->serial;
    });
    std::shared_ptr<Table> next;
    if (!slots.empty()) {
        next = std::make_shared<Table>();
        std::vector<const Catalog*> catalogs;
        for (const auto& s : slots) catalogs.push_back(&s->files);
        next->order = arrange(catalogs);
        for (const auto& s : slots) s->used = 0;
        for (const Claim& c : next->order.index) ++slots[c.owner]->used;
        next->slots = std::move(slots);
    }
    const bool any = next != nullptr;
    std::shared_ptr<const Table> table = std::move(next);
    {
        std::unique_lock<std::shared_mutex> lock(registry.table_mutex);
        registry.table.swap(table);
    }
    registry.any.store(any, std::memory_order_release);
    registry.revision.fetch_add(1, std::memory_order_acq_rel);
}

void note(std::string text) {
    if (registry.notes.size() < 64) registry.notes.push_back(std::move(text));
}

struct Callback {
    Callback() { in_provider = true; }
    ~Callback() { in_provider = false; }
};

template <typename F> Result invoke(F fn) noexcept {
    Result rc = BSX_RES_ERROR;
    return guard([&] { rc = fn(); }) ? rc : BSX_RES_ERROR;
}

bool mode(uint32_t attrs) noexcept {
    return (attrs & ~paired) == replacement || (attrs & ~paired) == addition;
}

bool valid(const Stat& st) noexcept {
    return st.struct_size >= sizeof(Stat) && st.reserved == 0 && st.byte_length <= UINT32_MAX &&
           mode(st.entry_flags) && bool(st.entry_flags & paired) == bool(st.atomic_group_id);
}

// Paths are published directly to the engine. Accept only canonical virtual
// names, with one spelling for each entry in the sorted ownership index.
bool canonical(std::string_view path) noexcept {
    if (path.empty() || path.front() == '/' || path.back() == '/') return false;
    size_t start = 0;
    for (size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            const auto part = path.substr(start, i - start);
            if (part.empty() || part == "." || part == "..") return false;
            start = i + 1;
            continue;
        }
        const unsigned char c = path[i];
        if (c < 32 || (c >= 'A' && c <= 'Z') || c == ':' || c == '\\' || c == '*' || c == '?') return false;
    }
    return true;
}

// Keep the full ownership index, including atomic siblings, independent of
// future provider calls. Only additions are appended to native listings.
struct Snapshot {
    std::vector<Entry> entries;
    bool bad = false;
};

int collect(const bsx_resource_enum_entry_v1* e, void* context) noexcept {
    auto& snapshot = *static_cast<Snapshot*>(context);
    if (snapshot.bad) return 0;
    snapshot.bad = true;
    char path[path_limit];
    bsx_resource_enum_entry_v1 entry{};
    if (!guard([&] {
        if (!e || e->struct_size < sizeof(entry) || !e->path_utf8 ||
            e->path_len == 0 || e->path_len > path_limit) return;
        entry = *e;
        std::memcpy(path, entry.path_utf8, entry.path_len);
    }) || !entry.path_len || entry.byte_length > UINT32_MAX ||
        !mode(entry.entry_flags) || !canonical({path, entry.path_len}) ||
        snapshot.entries.size() >= 100000) return 0;
    try {
        snapshot.entries.push_back({std::string(path, entry.path_len), entry.byte_length, entry.entry_flags});
    } catch (...) { return 0; }
    snapshot.bad = false;
    return 1;
}

Result snapshot_provider(const Provider& p, Snapshot& snapshot) {
    constexpr auto indexed = BSX_RES_CAP_ATOMIC_GROUPS | BSX_RES_CAP_ADD_NEW_PATH | BSX_RES_CAP_ENUMERATE;
    if (!p.enumerate) return (p.required_caps & indexed) ?
                             BSX_RES_E_UNSUPPORTED_CAPS : BSX_RES_HIT;
    Callback callback;
    uint32_t cursor = 0;
    do {
        const auto count = snapshot.entries.size();
        uint32_t next = 0;
        const auto rc = invoke([&] { return p.enumerate(p.context, "", 0, cursor, collect, &snapshot, &next); });
        if (rc != BSX_RES_HIT || snapshot.bad || (next && (next <= cursor || count == snapshot.entries.size())))
            return BSX_RES_ERROR;
        cursor = next;
    } while (cursor);
    auto& entries = snapshot.entries;
    if (entries.empty()) return BSX_RES_E_ARGS;
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.path < b.path; });
    const Entry* previous = nullptr;
    for (auto& e : entries) {
        Stat st{};
        st.struct_size = sizeof(st);
        if ((previous && previous->path == e.path) ||
            invoke([&] { return p.stat(p.context, e.path.c_str(), e.path.size(), &st); }) != BSX_RES_HIT ||
            !valid(st) || st.byte_length != e.length || st.entry_flags != e.attributes ||
            ((e.attributes & addition) && !(p.required_caps & BSX_RES_CAP_ADD_NEW_PATH)) ||
            (st.atomic_group_id && !(p.required_caps & BSX_RES_CAP_ATOMIC_GROUPS))) return BSX_RES_ERROR;
        e.group = st.atomic_group_id;
        previous = &e;
    }
    return BSX_RES_HIT;
}

const Entry* find(const Catalog& files, std::string_view path) noexcept {
    const auto it = std::lower_bound(files.begin(), files.end(), path,
        [](const Entry& e, std::string_view p) { return e.path < p; });
    return it != files.end() && it->path == path ? &*it : nullptr;
}

Result query(void* ctx, bsx_resource_host_caps_v1* out) noexcept {
    if (ctx != &registry || !out) return BSX_RES_E_ARGS;
    if (!loading || in_provider) return BSX_RES_E_LATE_PHASE;
    bsx_resource_host_caps_v1 caps{};
    const auto write = [&] {
        bool wrote = false;
        return guard([&] {
            if (out->struct_size < sizeof(caps)) return;
            caps.struct_size = sizeof(caps);
            std::memcpy(out, &caps, sizeof(caps));
            wrote = true;
        }) && wrote;
    };
    const auto reject = [&](const char* reason) {
        std::snprintf(caps.layout_error, sizeof(caps.layout_error), "%s", reason);
        write();
        return BSX_RES_E_UNSUPPORTED_CAPS;
    };
    if (!eligible())
        return reject("CDAL has no checked file-loading layout for this game build.");
    caps.api_version = version;
    caps.capability_mask = capabilities;
    caps.host_flags = flags | (competing() ? BSX_RES_HOST_FLAG_COMPETING_HOOK : 0u);
    if (const auto table = current()) caps.active_providers = static_cast<uint32_t>(table->slots.size());
    const char* build = game_build();
    if (!build || !*build || std::strlen(build) >= sizeof(caps.game_build)) return BSX_RES_ERROR;
    std::snprintf(caps.game_build, sizeof(caps.game_build), "%s", build);
    std::snprintf(caps.cdal_data_version, sizeof(caps.cdal_data_version), "%s", build);
    return write() ? BSX_RES_HIT : BSX_RES_E_ARGS;
}

// Why this provider can't stand next to the ones already there, or "". Under registry.writer.
std::string refusal(const std::string& name, bool listed, const Table* table) {
    if (!table) return {};
    for (const auto& s : table->slots) {
        if (settings::lower(s->name) == settings::lower(name)) return name + " registered its files twice";
        if (s->files.empty()) return s->name + " gave no file list, so " + name + " can't be ordered against it";
    }
    if (!listed) return name + " gave no file list, so it can't be ordered against " + table->slots[0]->name;
    return {};
}

Result add(void* ctx, bsx_plugin* owner, const Provider* source, bsx_resource_handle* handle) noexcept {
    if (ctx != &registry || !owner || !source || !handle || in_provider) return BSX_RES_E_ARGS;
    if (!guard([&] { *handle = 0; })) return BSX_RES_E_ARGS;
    if (!loading) return BSX_RES_E_LATE_PHASE;
    if (owner != loading) return BSX_RES_E_ARGS;
    Provider p{};
    if (!guard([&] {
        if (source->struct_size < sizeof(p) || !source->provider_name || !*source->provider_name) return;
        std::memcpy(&p, source, sizeof(p));
    }) || p.api_version != version || p.reg_flags ||
        !p.stat || !p.open || !p.read_at || !p.close) return BSX_RES_E_ARGS;
    if ((p.required_caps & ~capabilities) || ((p.required_caps & BSX_RES_CAP_ASYNC_READ) && !p.read_async))
        return BSX_RES_E_UNSUPPORTED_CAPS;
    try {
        const std::string name = loading_name;
        {
            std::lock_guard<std::mutex> lock(registry.writer);
            if (auto why = refusal(name, p.enumerate != nullptr, current().get()); !why.empty()) {
                note(std::move(why));
                return BSX_RES_E_COMPETING_PROVIDER;
            }
            if (competing()) {
                note("another mod already changes the game functions that load files, so " + name + " can't add its own");
                return BSX_RES_E_COMPETING_PROVIDER;
            }
        }
        // Only the serial InitializeASI load thread may register. No host
        // lock is held while enumerating or invoking plugin code.
        Snapshot snapshot;
        const auto rc = snapshot_provider(p, snapshot);
        std::lock_guard<std::mutex> lock(registry.writer);
        if (rc != BSX_RES_HIT) {
            note("the file list " + name + " gave is wrong or empty, so none of its files are used");
            return rc;
        }
        if (!eligible() || competing()) return BSX_RES_E_COMPETING_PROVIDER;
        if (!install() || competing()) return BSX_RES_E_COMPETING_PROVIDER;
        if (registry.serial == UINT16_MAX) return BSX_RES_ERROR;
        const auto serial = ++registry.serial;
        if (!guard([&] { *handle = serial; })) return BSX_RES_E_ARGS;
        auto slot = std::make_shared<Slot>();
        slot->owner = owner;
        slot->name = name;
        slot->serial = serial;
        slot->provider = p;
        slot->files = std::move(snapshot.entries);
        slot->gate.store(published, std::memory_order_release);
        std::vector<std::shared_ptr<Slot>> slots;
        if (const auto table = current()) slots = table->slots;
        slots.push_back(std::move(slot));
        publish(std::move(slots));
        return BSX_RES_HIT;
    } catch (...) { return BSX_RES_ERROR; }
}

Result remove(bsx_plugin* owner, bsx_resource_handle handle) noexcept {
    if (in_provider) return BSX_RES_E_ARGS; // never wait on our own lease
    try {
        std::lock_guard<std::mutex> lock(registry.writer);
        const auto table = current();
        if (!owner || !table) return BSX_RES_E_NOT_FOUND;
        std::shared_ptr<Slot> gone;
        std::vector<std::shared_ptr<Slot>> rest;
        for (const auto& s : table->slots) {
            if (s->owner == owner && (!handle || s->serial == handle)) gone = s;
            else rest.push_back(s);
        }
        if (!gone) return BSX_RES_E_NOT_FOUND;
        // The new order first: a lookup that finds this plugin closed can then take the next one.
        publish(std::move(rest));
        gone->gate.fetch_and(~published, std::memory_order_acq_rel);
        std::unique_lock<std::mutex> wait(gone->drain_mutex);
        gone->drained.wait(wait, [&] { return gone->gate.load(std::memory_order_acquire) == 0; });
        return BSX_RES_HIT;
    } catch (...) { return BSX_RES_ERROR; }
}

Result drop(void* ctx, bsx_plugin* owner, bsx_resource_handle handle) noexcept {
    if (ctx != &registry || !owner || !handle) return BSX_RES_E_ARGS;
    return remove(owner, handle);
}

template <size_t N> void copy_text(char (&out)[N], const std::string& text) {
    std::snprintf(out, N, "%s", text.c_str());
}

bsx_result provider_at(uint32_t index, bsx_resource_provider_row_v1* out) noexcept {
    try {
        std::lock_guard<std::mutex> lock(registry.writer); // for Slot::used
        const auto table = current();
        if (!out || out->struct_size < sizeof(*out) || !table || index >= table->slots.size()) return BSX_E_ARGS;
        const Slot& s = *table->slots[index];
        bsx_resource_provider_row_v1 row{};
        row.struct_size = sizeof(row);
        row.files = static_cast<uint32_t>(s.files.size());
        row.used = s.used;
        row.faulted = s.faulted.load(std::memory_order_acquire) ? 1u : 0u;
        copy_text(row.plugin, s.name);
        *out = row;
        return BSX_OK;
    } catch (...) { return BSX_E_ARGS; }
}

bsx_result conflict_at(uint32_t index, bsx_resource_conflict_v1* out) noexcept {
    const auto table = current();
    if (!out || out->struct_size < sizeof(*out) || !table || index >= table->order.conflicts.size()) return BSX_E_ARGS;
    const Conflict& c = table->order.conflicts[index];
    bsx_resource_conflict_v1 row{};
    row.struct_size = sizeof(row);
    row.reason = c.reason;
    row.winner_bytes = c.kept->length;
    row.loser_bytes = c.lost->length;
    copy_text(row.winner, table->slots[c.winner]->name);
    copy_text(row.loser, table->slots[c.loser]->name);
    copy_text(row.path, c.lost->path);
    copy_text(row.winner_path, c.kept->path);
    *out = row;
    return BSX_OK;
}

const bsx_resource_report_v1 report{
    sizeof(bsx_resource_report_v1), 1,
    [] { return registry.revision.load(std::memory_order_acquire); },
    [] { const auto t = current(); return t ? static_cast<uint32_t>(t->slots.size()) : 0u; }, provider_at,
    [] { const auto t = current(); return t ? static_cast<uint32_t>(t->order.conflicts.size()) : 0u; }, conflict_at};

bsx_resource_host_v1 host{sizeof(bsx_resource_host_v1), version, &registry, query, add, drop};
} // namespace

LoadScope::LoadScope(bsx_plugin* owner, const char* name) noexcept : previous_(loading), previous_name_(loading_name) {
    loading = owner;
    loading_name = name ? name : "";
}
LoadScope::~LoadScope() {
    loading = previous_;
    loading_name = previous_name_;
}

void* service() noexcept {
    return loading && !in_provider ? &host : nullptr; // query reports the exact gate failure
}
void* report_service() noexcept { return const_cast<bsx_resource_report_v1*>(&report); }

void revoke(bsx_plugin* owner) noexcept { (void)remove(owner, 0); }

void set_order(const std::string& names) {
    std::lock_guard<std::mutex> lock(registry.writer);
    registry.wanted.clear();
    std::istringstream in(names);
    for (std::string name; std::getline(in, name, ',');)
        if (name = settings::lower(settings::trim(name)); !name.empty()) registry.wanted.push_back(name);
}

std::vector<std::string> take_notes() {
    std::lock_guard<std::mutex> lock(registry.writer);
    return std::exchange(registry.notes, {});
}

std::vector<std::string> describe() {
    std::lock_guard<std::mutex> lock(registry.writer);
    const auto table = current();
    std::vector<std::string> lines;
    if (!table) return lines;
    const auto files = [](size_t n) { return std::to_string(n) + (n == 1 ? " file" : " files"); };
    std::string line = "game files: ";
    for (const auto& s : table->slots) {
        if (&s != &table->slots.front()) line += ", ";
        line += s->name + (s->files.empty() ? " (no file list)" :
                           " (" + std::to_string(s->used) + " of " + files(s->files.size()) + " used)");
    }
    if (table->slots.size() > 1) line += ". Where two change the same file, the later one in this list wins";
    lines.push_back(std::move(line));
    for (const auto& name : registry.wanted)
        if (std::none_of(table->slots.begin(), table->slots.end(),
                         [&](const auto& s) { return settings::lower(s->name) == name; }))
            lines.push_back("game files: ResourceOrder names " + name + ", but no plugin with that name registered files");
    // One line for each pair of plugins and reason, with a few examples.
    struct Sum { size_t count = 0; std::string examples; };
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, Sum> sums;
    for (const Conflict& c : table->order.conflicts) {
        auto& sum = sums[{c.loser, c.winner, c.reason}];
        if (sum.count++ < 5) sum.examples += (sum.examples.empty() ? "" : ", ") + c.lost->path;
    }
    for (const auto& [key, sum] : sums) {
        const auto& [loser, winner, reason] = key;
        const auto &a = table->slots[loser]->name, &b = table->slots[winner]->name;
        lines.push_back("game files: conflict: " + files(sum.count) + " from " + a + " not used, because " +
            (reason == BSX_RES_CONFLICT_SAME_FILE ? b + " changes the same" :
             reason == BSX_RES_CONFLICT_PAIR ? b + " changes the other half of the same table" :
             "they only work together with files it lost to " + b) +
            ": " + sum.examples + (sum.count > 5 ? " and " + std::to_string(sum.count - 5) + " more" : ""));
    }
    return lines;
}

Lease::Lease() noexcept {
    if (in_provider || !registry.any.load(std::memory_order_acquire)) return;
    table_ = current();
}

bool Lease::enter(Slot& slot) noexcept {
    if (slot_) return slot_ == &slot;
    auto state = slot.gate.load(std::memory_order_acquire);
    while (state & published) {
        if (slot.gate.compare_exchange_weak(state, state + 1, std::memory_order_acquire,
                                            std::memory_order_relaxed)) {
            slot_ = &slot;
            return true;
        }
    }
    return false;
}

Lease::~Lease() {
    if (slot_ && slot_->gate.fetch_sub(1, std::memory_order_acq_rel) == 1) {
        std::lock_guard<std::mutex> lock(slot_->drain_mutex);
        slot_->drained.notify_all();
    }
}

void Lease::accepted(std::string_view path, size_t bytes) const noexcept {
    if (!slot_ || !bytes || !slot_->provider.accepted || slot_->faulted.load(std::memory_order_acquire)) return;
    Callback callback;
    if (!guard([&] { slot_->provider.accepted(slot_->provider.context, path.data(), path.size(), bytes); }))
        slot_->faulted.store(true, std::memory_order_release);
}

uint32_t Lease::cookie() const noexcept { return slot_ ? (0x42530000u | slot_->serial) : 0u; }

bool Lease::claim(uint32_t cookie) noexcept {
    if (!table_) return false;
    for (const auto& s : table_->slots)
        if ((0x42530000u | s->serial) == cookie) return enter(*s);
    return false;
}

Result Lease::stat(std::string_view path, Stat& out) noexcept {
    const Entry* entry = nullptr;
    for (;; table_ = current()) {
        if (!table_) return BSX_RES_MISS;
        entry = nullptr;
        Slot* slot = nullptr;
        if (table_->unlisted()) slot = table_->slots[0].get();
        else if (const Claim* c = table_->order.find(path)) {
            slot = table_->slots[c->owner].get();
            entry = c->entry;
        } else return BSX_RES_MISS;
        if (enter(*slot)) break; // else it was removed just now, and a newer order is out
    }
    const Provider& p = slot_->provider;
    Callback callback;
    out = {};
    out.struct_size = sizeof(out);
    auto rc = invoke([&] { return p.stat(p.context, path.data(), path.size(), &out); });
    if (rc == BSX_RES_MISS && !entry) return rc;
    if (rc != BSX_RES_HIT || !valid(out) || (!entry && out.entry_flags != replacement) ||
        (entry && (entry->length != out.byte_length || entry->group != out.atomic_group_id ||
                   entry->attributes != out.entry_flags))) {
        slot_->faulted.store(true, std::memory_order_release);
        return BSX_RES_ERROR;
    }
    return slot_->faulted.load(std::memory_order_acquire) ? BSX_RES_ERROR : BSX_RES_HIT;
}

namespace {
bool matches(std::string_view name, std::string_view pattern) noexcept {
    if (pattern == "*" || pattern == "*.*") return true;
    size_t i = 0, j = 0, star = std::string_view::npos, resume = 0;
    while (i < name.size()) {
        if (j < pattern.size() && (pattern[j] == '?' || pattern[j] == name[i])) {
            ++i;
            ++j;
        } else if (j < pattern.size() && pattern[j] == '*') {
            star = j++;
            resume = i;
        } else if (star != std::string_view::npos) {
            j = star + 1;
            i = ++resume;
        } else {
            return false;
        }
    }
    while (j < pattern.size() && pattern[j] == '*') ++j;
    return j == pattern.size();
}

// An accepted async operation borrows the buffer and the handle up to its
// completion. The bundled plugin completes inline. A deferred provider can
// finish on an independent I/O thread even after cancellation was requested.
struct Completion {
    std::atomic<bool> done{false};
#ifdef _MSC_VER
    // A reply may be inline or deferred. Only deferred calls sleep. The
    // callback drops its lock before the waiting worker reclaims this stack.
    SRWLOCK lock = SRWLOCK_INIT;
    CONDITION_VARIABLE ready = CONDITION_VARIABLE_INIT;
#endif
    Result status = BSX_RES_ERROR;
    size_t bytes = 0;
    alignas(4) volatile uint32_t cancel = 0;

    static void complete(void* user, Result result, size_t count) noexcept {
        auto& self = *static_cast<Completion*>(user);
#ifdef _MSC_VER
        AcquireSRWLockExclusive(&self.lock);
#endif
        self.status = result;
        self.bytes = count;
        self.done.store(true, std::memory_order_release);
#ifdef _MSC_VER
        WakeConditionVariable(&self.ready);
        ReleaseSRWLockExclusive(&self.lock);
#endif
    }
};

Result read_job(const Provider& p, const AsyncJob& job, bsx_resource_file_handle file,
                uint64_t offset, uint8_t* dst, size_t amount, size_t& n) noexcept {
    Completion state;
    const bsx_resource_async_req_v1 req{sizeof(req), 0, file, offset, dst, amount,
                                        &state.cancel, Completion::complete, &state,
        [](const void* ctx) noexcept -> int32_t {
            return static_cast<const AsyncJob*>(ctx)->cancelled() ? 1 : 0;
        }, &job};
    const auto accepted = invoke([&] { return p.read_async(p.context, &req); });
    if (accepted != BSX_RES_HIT) return accepted;
#ifdef _MSC_VER
    AcquireSRWLockExclusive(&state.lock);
#endif
#ifdef _MSC_VER
    const auto started = GetTickCount64();
    bool warned = false;
#endif
    while (!state.done.load(std::memory_order_acquire)) {
#ifdef _MSC_VER
        if (!warned && GetTickCount64() - started > 10000) {
            warned = true;
            OutputDebugStringA("BSX resource provider has not completed an accepted read in 10 seconds. Waiting for safe drain.\n");
        }
#endif
        if (job.cancelled()) {
#ifdef _MSC_VER
            _InterlockedExchange(reinterpret_cast<volatile long*>(&state.cancel), 1);
#else
            __atomic_store_n(&state.cancel, 1u, __ATOMIC_RELEASE);
#endif
        }
#ifdef _MSC_VER
        // Timeout is for engine cancellation polling only. An accepted
        // request owns the buffer until its actual completion, even on drain.
        SleepConditionVariableSRW(&state.ready, &state.lock, 2, 0);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
#endif
    }
#ifdef _MSC_VER
    ReleaseSRWLockExclusive(&state.lock);
#endif
    n = state.bytes;
    return state.status;
}
} // namespace

bool AsyncJob::cancelled() const noexcept {
    if (gate && !(gate->load(std::memory_order_acquire) & published)) return true;
    bool changed = true;
    return !guard([&] {
#ifdef _MSC_VER
        changed = _InterlockedCompareExchange8(status, 0, 0) != initial;
#else
        changed = __atomic_load_n(status, __ATOMIC_ACQUIRE) != initial;
#endif
    }) || changed;
}

void Lease::enumerate(std::string_view prefix, std::string_view filter, bool recursive,
                      bsx_resource_enum_cb_v1 emit, void* context) const noexcept {
    if (!table_ || !emit || (!prefix.empty() && prefix.back() != '/')) return;
    const auto& index = table_->order.index;
    auto it = std::lower_bound(index.begin(), index.end(), prefix,
        [](const Claim& c, std::string_view p) { return c.entry->path < p; });
    for (; it != index.end(); ++it) {
        const Entry& file = *it->entry;
        const std::string_view full = file.path;
        if (full.substr(0, prefix.size()) != prefix) break;
        if (!(file.attributes & addition)) continue;
        const auto relative = full.substr(prefix.size());
        const auto slash = relative.rfind('/');
        if (!recursive && slash != std::string_view::npos) continue;
        if (!matches(slash == std::string_view::npos ? relative : relative.substr(slash + 1), filter)) continue;
        auto& faulted = table_->slots[it->owner]->faulted;
        if (faulted.load(std::memory_order_acquire)) continue;
        const bsx_resource_enum_entry_v1 entry{sizeof(entry), file.attributes, file.path.c_str(),
                                                file.path.size(), file.length};
        int more = 0;
        if (!guard([&] { more = emit(&entry, context); })) {
            faulted.store(true, std::memory_order_release);
            return;
        }
        if (!more) break;
    }
}

Result Lease::read(std::string_view path, uint32_t length, uint32_t offset, uint8_t* dst,
                   uint32_t count, AsyncJob* job) noexcept {
    if (!slot_ || offset > length || count > length - offset || (count && !dst)) return BSX_RES_ERROR;
    if (job) job->gate = &slot_->gate;
    if (job && job->cancelled()) return BSX_RES_CANCELLED;
    if (slot_->faulted.load(std::memory_order_acquire)) return BSX_RES_ERROR;
    Stat expected{};
    // The verified snapshot already supplies immutable metadata. Compare it
    // against open() below instead of repeating a provider stat for each slice.
    if (const auto* entry = find(slot_->files, path)) {
        expected.byte_length = entry->length;
        expected.entry_flags = entry->attributes;
        expected.atomic_group_id = entry->group;
    } else if (stat(path, expected) != BSX_RES_HIT) {
        slot_->faulted.store(true, std::memory_order_release);
        return BSX_RES_ERROR;
    }
    if (expected.byte_length != length) {
        slot_->faulted.store(true, std::memory_order_release);
        return BSX_RES_ERROR;
    }
    const Provider& p = slot_->provider;
    Callback callback;
    bsx_resource_file_handle file = 0;
    Stat actual{};
    actual.struct_size = sizeof(actual);
    Result rc = invoke([&] { return p.open(p.context, path.data(), path.size(), &file, &actual); });
    // Once metadata was handed to the game, even a subsequent MISS is a
    // broken ownership promise. Never submit the synthetic offset to the PAZ.
    const bool opened = rc == BSX_RES_HIT && file;
    if (!opened || !valid(actual) || actual.byte_length != length || actual.entry_flags != expected.entry_flags ||
        actual.atomic_group_id != expected.atomic_group_id) rc = BSX_RES_ERROR;
    uint32_t done = 0;
    while (rc == BSX_RES_HIT && done < count) {
        if (job && job->cancelled()) { rc = BSX_RES_CANCELLED; break; }
        size_t n = 0;
        const size_t amount = job ? (std::min)(count - done, 256u * 1024u) : count - done;
        if (job && p.read_async) {
            rc = read_job(p, *job, file, uint64_t(offset) + done, dst + done, amount, n);
        } else {
            rc = invoke([&] { return p.read_at(p.context, file, uint64_t(offset) + done, dst + done,
                                               amount, nullptr, &n); });
        }
        if (rc != BSX_RES_HIT) break;
        if (!n || n > amount) { rc = BSX_RES_ERROR; break; }
        done += static_cast<uint32_t>(n);
    }
    if (opened && !guard([&] { p.close(p.context, file); })) rc = BSX_RES_ERROR;
    if (rc == BSX_RES_HIT && job && job->cancelled()) return BSX_RES_CANCELLED;
    if (rc == BSX_RES_CANCELLED) return rc;
    if (rc != BSX_RES_HIT) slot_->faulted.store(true, std::memory_order_release);
    return slot_->faulted.load(std::memory_order_acquire) ? BSX_RES_ERROR : BSX_RES_HIT;
}
} // namespace bsx::resources
