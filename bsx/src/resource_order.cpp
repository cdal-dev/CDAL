// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "resource_order.hpp"
#include <bsx/resource_report.h>

#include <algorithm>
#include <unordered_map>

namespace bsx::resources {
namespace {
// A game table is a header with row offsets and a body with the rows. One plugin's header with
// another's body reads rows at the wrong place.
std::string other_half(const std::string& path) {
    constexpr std::string_view header = ".staticinfoheader", body = ".staticinfobody";
    const auto swap = [&](std::string_view from, std::string_view to) {
        return path.size() > from.size() && path.compare(path.size() - from.size(), from.size(), from) == 0
            ? path.substr(0, path.size() - from.size()).append(to) : std::string{};
    };
    auto other = swap(header, body);
    return other.empty() ? swap(body, header) : other;
}
} // namespace

const Claim* Order::find(std::string_view path) const noexcept {
    const auto it = std::lower_bound(index.begin(), index.end(), path,
        [](const Claim& c, std::string_view p) { return c.entry->path < p; });
    return it != index.end() && it->entry->path == path ? &*it : nullptr;
}

Order arrange(const std::vector<const Catalog*>& catalogs) {
    Order out;
    std::unordered_map<std::string_view, Claim> taken;
    // Strongest first, so a file is only ever compared with plugins that beat this one.
    for (auto owner = static_cast<std::uint32_t>(catalogs.size()); owner-- > 0;) {
        const Catalog& files = *catalogs[owner];
        // Files that only work together: a group, and the two halves of a table. unit[i] leads to
        // the first file of the set file i is in.
        std::vector<std::size_t> unit(files.size());
        std::unordered_map<std::uint32_t, std::size_t> groups;
        std::unordered_map<std::string, std::size_t> halves;
        const auto root = [&](std::size_t i) {
            while (unit[i] != i) i = unit[i] = unit[unit[i]];
            return i;
        };
        for (std::size_t i = 0; i < files.size(); ++i) {
            unit[i] = i;
            if (files[i].group) unit[i] = root(groups.emplace(files[i].group, i).first->second);
            if (const auto other = other_half(files[i].path); !other.empty()) {
                if (const auto it = halves.find(files[i].path); it != halves.end()) unit[root(i)] = root(it->second);
                else halves.emplace(other, i);
            }
        }
        std::vector<Claim> lost(files.size(), Claim{nullptr, 0}); // by first file: what the set lost to
        std::vector<std::size_t> free;
        for (std::size_t i = 0; i < files.size(); ++i) {
            std::uint32_t reason = BSX_RES_CONFLICT_SAME_FILE;
            auto it = taken.find(files[i].path);
            if (it == taken.end()) {
                reason = BSX_RES_CONFLICT_PAIR;
                if (const auto other = other_half(files[i].path); !other.empty()) it = taken.find(other);
            }
            if (it == taken.end()) {
                free.push_back(i);
                continue;
            }
            out.conflicts.push_back({&files[i], it->second.entry, owner, it->second.owner, reason});
            if (auto& cause = lost[root(i)]; !cause.entry) cause = it->second;
        }
        for (const std::size_t i : free) {
            if (const auto& cause = lost[root(i)]; cause.entry) {
                out.conflicts.push_back({&files[i], cause.entry, owner, cause.owner, BSX_RES_CONFLICT_GROUP});
                continue;
            }
            taken.emplace(files[i].path, Claim{&files[i], owner});
            out.index.push_back({&files[i], owner});
        }
    }
    std::sort(out.index.begin(), out.index.end(),
              [](const Claim& a, const Claim& b) { return a.entry->path < b.entry->path; });
    std::sort(out.conflicts.begin(), out.conflicts.end(), [](const Conflict& a, const Conflict& b) {
        const int c = a.lost->path.compare(b.lost->path);
        return c ? c < 0 : a.loser > b.loser;
    });
    return out;
}
} // namespace bsx::resources
