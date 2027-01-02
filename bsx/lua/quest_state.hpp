// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "adapter_decode.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>

// Copies the quest and mission states out of the client quest manager and finds what changed between copies.
namespace bsx::lua::quest_state {

struct Entry {
    uint32_t key = 0;
    uint8_t state = 0;
    bool operator==(const Entry& o) const noexcept { return key == o.key && state == o.state; }
};
using States = std::vector<Entry>;  // sorted by key, each key once, never with state 0

inline constexpr uint32_t max_buckets = 65536, max_entries = 65536;

// `read(address, dest)` copies sizeof dest bytes and returns false for unreadable memory. The map isn't
// locked, so a copy can be torn while the game changes it: Tracker reports only what two copies agree on.
template<class Read>
bool dump(std::uintptr_t manager, const QuestMapLayout& l, uint32_t node_state, States& out, Read&& read) {
    struct Bucket { uint32_t count, pad; struct { uint32_t key, node; } slots[31]; };
    static_assert(sizeof(Bucket) == 0x100);
    out.clear();
    uint32_t capacity = 0, count = 0;
    std::uintptr_t buckets = 0, nodes = 0;
    if (!manager || !read(manager + l.capacity, capacity) || !read(manager + l.count, count) ||
        !read(manager + l.buckets, buckets) || !read(manager + l.nodes, nodes)) return false;
    if (!count || !capacity) return true;
    if (!buckets || !nodes || capacity > max_buckets || count > max_entries) return false;
    out.reserve(count);
    for (uint32_t b = 0; b < capacity; ++b) {
        Bucket bucket;
        if (!read(buckets + std::uintptr_t(b) * sizeof bucket, bucket) || bucket.count > 31) return false;
        for (uint32_t i = 0; i < bucket.count; ++i) {
            std::uintptr_t node = 0;
            Entry e;
            uint32_t key = 0;
            if (bucket.slots[i].node > max_entries ||
                !read(nodes + std::uintptr_t(bucket.slots[i].node) * sizeof node, node)) return false;
            if (!node || !read(node + 4, key) || key != bucket.slots[i].key || !read(node + node_state, e.state) ||
                !e.state) continue;
            if (out.size() >= max_entries) return false;
            e.key = key;
            out.push_back(e);
        }
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
    out.erase(std::unique(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.key == b.key; }), out.end());
    return true;
}

inline uint8_t find(const States& s, uint32_t key) noexcept {
    const auto it = std::lower_bound(s.begin(), s.end(), key, [](const Entry& e, uint32_t k) { return e.key < k; });
    return it != s.end() && it->key == key ? it->state : uint8_t{0};
}

struct Change { uint32_t key = 0; uint8_t previous = 0, state = 0; };

// After a load the game fills the maps in steps, so the first `settle` equal copies in a row only set the
// baseline. From then on a state counts as changed when two copies in a row show it.
class Tracker {
    uint64_t epoch_ = 0;
    std::uintptr_t manager_ = 0;
    uint32_t equal_ = 0;
    States baseline_, last_;
public:
    static constexpr uint32_t settle = 3;
    static constexpr std::size_t max_changes = 64;

    void reset() { *this = {}; }
    bool ready() const noexcept { return equal_ >= settle; }

    // False when so much changed at once that it is a resync and not play: the copy becomes the new baseline.
    bool observe(uint64_t epoch, std::uintptr_t manager, const States& now, std::vector<Change>& changes) {
        changes.clear();
        if (epoch != epoch_ || manager != manager_) {
            epoch_ = epoch;
            manager_ = manager;
            equal_ = 1;
            last_ = now;
            return true;
        }
        if (!ready()) {
            equal_ = now == last_ ? equal_ + 1 : 1;
            last_ = now;
            if (ready()) baseline_ = now;
            return true;
        }
        const auto check = [&](uint32_t key) {
            const auto before = find(baseline_, key), state = find(now, key);
            if (state != before && state == find(last_, key)) changes.push_back({key, before, state});
        };
        for (const auto& e : now) check(e.key);
        for (const auto& e : baseline_) if (!find(now, e.key)) check(e.key);
        last_ = now;
        if (changes.empty()) return true;
        if (changes.size() > max_changes) {
            changes.clear();
            baseline_ = now;
            return false;
        }
        for (const auto& c : changes) set(c);
        return true;
    }

private:
    void set(const Change& c) {
        const auto it = std::lower_bound(baseline_.begin(), baseline_.end(), c.key,
                                         [](const Entry& e, uint32_t k) { return e.key < k; });
        const bool have = it != baseline_.end() && it->key == c.key;
        if (!c.state) { if (have) baseline_.erase(it); }
        else if (have) it->state = c.state;
        else baseline_.insert(it, {c.key, c.state});
    }
};

} // namespace bsx::lua::quest_state
