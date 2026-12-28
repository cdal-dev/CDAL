// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

namespace bsx::lua {

// FRAME only. Cache ordinals, never borrowed rows or strings. Even an entry with
// its own name needs a loaded row to prove which serialized key it belongs to.
class InteractionNameCache {
    std::uintptr_t manager_token_ = 0; // comparison only
    std::unordered_map<uint32_t, uint16_t> rows_;
    uint64_t indexed_frame_ = 0;
    bool indexed_ = false;

public:
    template<class Shape, class Read>
    bool lookup(std::uintptr_t global, std::uintptr_t expected_vt, const Shape& shape,
                std::uintptr_t off_key, uint32_t key, uint64_t frame, std::string& out, Read read) {
        out.clear();
        std::uintptr_t manager = 0, vt = 0, entries = 0;
        uint32_t count = 0;
        const bool available = read(global, manager) && manager;
        if (!available || manager != manager_token_) {
            rows_.clear();
            indexed_ = false;
            manager_token_ = available ? manager : 0;
        }
        if (!available || !expected_vt || !read(manager, vt) || vt != expected_vt ||
            !read(manager + shape.off_capacity, count) || !count || count > UINT16_MAX ||
            !read(manager + shape.off_dir, entries) || !entries || !shape.stride) return false;

        const auto entry_at = [&](uint32_t i) { return entries + i * shape.stride; };
        // A miss can mean a newly loaded row. Limit even repeated Lua misses to
        // one scan per frame. Never interpret a small key as a slot number.
        if ((!indexed_ || indexed_frame_ != frame) && rows_.find(key) == rows_.end()) {
            rows_.clear();
            indexed_frame_ = frame;
            indexed_ = true;
            for (uint32_t i = 0; i < count; ++i) {
                std::uintptr_t row = 0;
                uint32_t candidate = 0;
                if (!read(entry_at(i) + shape.off_entry_row, row) ||
                    (row && !read(row + off_key, candidate))) {
                    rows_.clear();
                    return false;
                }
                if (!row) continue;
                auto [it, unique] = rows_.emplace(candidate, static_cast<uint16_t>(i));
                if (!unique) it->second = UINT16_MAX;
            }
        }
        const auto hit = rows_.find(key);
        if (hit == rows_.end()) return false;
        if (hit->second >= count) {
            rows_.erase(hit);
            return false;
        }
        const auto entry = entry_at(hit->second);
        std::uintptr_t row = 0, holder = 0, chars = 0;
        uint32_t actual = 0;
        if (!read(entry + shape.off_entry_row, row) || !row ||
            !read(row + off_key, actual) || actual != key) {
            rows_.erase(hit);
            return false;
        }
        const auto name = (shape.name_in_entry ? entry : row) + shape.off_name;
        if (!read(name, holder) || !holder || !read(holder, chars) || !chars) return false;
        char text[257]{};
        std::size_t n = 0;
        for (; n < sizeof text; ++n) {
            if (!read(chars + n, text[n])) return false;
            if (!text[n]) break;
            if (static_cast<unsigned char>(text[n]) < 32) return false;
        }
        if (!n || n == sizeof text) return false;

        // Recheck the entire chain after copying. A row can unload during the read.
        const auto same = [&](std::uintptr_t at, auto before) {
            decltype(before) after{};
            return read(at, after) && after == before;
        };
        for (std::size_t i = 0; i <= n; ++i)
            if (!same(chars + i, text[i])) return false;
        if (!same(holder, chars) || !same(name, holder) || !same(row + off_key, key) ||
            !same(entry + shape.off_entry_row, row) || !same(manager + shape.off_dir, entries) ||
            !same(manager + shape.off_capacity, count) || !same(manager, expected_vt) ||
            !same(global, manager)) return false;
        out.assign(text, n);
        return true;
    }
};

} // namespace bsx::lua
