// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "adapter_decode.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>
#include <xmmintrin.h>

// Copies the quest and mission states out of the client quest manager and finds what changed between copies.
namespace bsx::lua::quest_state {

struct Entry {
    uint32_t key = 0;
    uint8_t state = 0;
    bool operator==(const Entry& o) const noexcept { return key == o.key && state == o.state; }
};
using States = std::vector<Entry>;  // never with state 0

inline constexpr uint32_t max_buckets = 65536, max_entries = 65536;

// Copies the entries in the order the map holds them; sorted() is for whoever needs find().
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
        // The nodes lie all over the game's memory, so reading them is mostly waiting. Asking for all of a bucket's
        // nodes first makes that one wait. It is a hint to the processor: an address that can't be read does no harm.
        std::uintptr_t found[31]{};
        for (uint32_t i = 0; i < bucket.count; ++i) {
            if (bucket.slots[i].node > max_entries ||
                !read(nodes + std::uintptr_t(bucket.slots[i].node) * sizeof found[i], found[i])) return false;
            _mm_prefetch(reinterpret_cast<const char*>(found[i] + 4), _MM_HINT_T0);
            _mm_prefetch(reinterpret_cast<const char*>(found[i] + node_state), _MM_HINT_T0);
        }
        for (uint32_t i = 0; i < bucket.count; ++i) {
            const auto node = found[i];
            Entry e;
            uint32_t key = 0;
            if (!node || !read(node + 4, key) || key != bucket.slots[i].key || !read(node + node_state, e.state) ||
                !e.state) continue;
            if (out.size() >= max_entries) return false;
            e.key = key;
            out.push_back(e);
        }
    }
    return true;
}

// By key, each key once.
inline States sorted(States s) {
    std::sort(s.begin(), s.end(), [](const Entry& a, const Entry& b) { return a.key < b.key; });
    s.erase(std::unique(s.begin(), s.end(), [](const Entry& a, const Entry& b) { return a.key == b.key; }), s.end());
    return s;
}

// The state of a key in a sorted list, 0 when it isn't there.
inline uint8_t find(const States& s, uint32_t key) noexcept {
    const auto it = std::lower_bound(s.begin(), s.end(), key, [](const Entry& e, uint32_t k) { return e.key < k; });
    return it != s.end() && it->key == key ? it->state : uint8_t{0};
}

// find() for keys that only go up: one pass over the sorted list instead of a search for each key.
class Walk {
    States::const_iterator at_, end_;
public:
    explicit Walk(const States& s) noexcept : at_(s.begin()), end_(s.end()) {}
    uint8_t find(uint32_t key) noexcept {
        while (at_ != end_ && at_->key < key) ++at_;
        return at_ != end_ && at_->key == key ? at_->state : uint8_t{0};
    }
};

struct Change { uint32_t key = 0; uint8_t previous = 0, state = 0; };

// After a load the game fills the maps in steps, so the first `settle` equal copies in a row only set the
// baseline. From then on a state counts as changed when two copies in a row show it.
// The game has thousands of entries and nearly every copy equals the one before, in the same order. Such a copy is
// done after one comparison: sorting and searching it took longer than making it.
class Tracker {
    uint64_t epoch_ = 0;
    std::uintptr_t manager_ = 0;
    uint32_t equal_ = 0;
    States copy_;             // the copy before, as it came
    States baseline_, last_;  // sorted: what scripts know, and the copy before
public:
    static constexpr uint32_t settle = 3;
    static constexpr std::size_t max_changes = 64;

    void reset() { *this = {}; }
    bool ready() const noexcept { return equal_ >= settle; }

    // False when so much changed at once that it is a resync and not play: the copy becomes the new baseline.
    bool observe(uint64_t epoch, std::uintptr_t manager, const States& copy, std::vector<Change>& changes) {
        changes.clear();
        if (epoch != epoch_ || manager != manager_) {
            reset();
            epoch_ = epoch;
            manager_ = manager;
            equal_ = 1;
            copy_ = copy;
            return true;
        }
        const bool same = copy == copy_;
        if (!same) copy_ = copy;
        if (!ready()) {
            equal_ = same ? equal_ + 1 : 1;
            if (ready()) baseline_ = last_ = sorted(copy);
            return true;
        }
        if (same && last_ == baseline_) return true;
        const States now = same ? last_ : sorted(copy);
        Walk before(baseline_), last(last_);
        for (const auto& e : now) {
            const auto was = before.find(e.key);
            if (e.state != was && e.state == last.find(e.key)) changes.push_back({e.key, was, e.state});
        }
        Walk still(now), gone(last_);
        for (const auto& e : baseline_)
            if (!still.find(e.key) && !gone.find(e.key)) changes.push_back({e.key, e.state, 0});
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
