// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Decides which plugin supplies each game file. Knows nothing about the game or file formats.
namespace bsx::resources {
struct Entry {
    std::string path;
    std::uint64_t length = 0;
    std::uint32_t attributes = 0;
    std::uint32_t group = 0; // 0: none. Numbers are private to one catalog.
};
using Catalog = std::vector<Entry>; // one plugin's files, sorted by path, each path once

struct Claim {
    const Entry* entry;
    std::uint32_t owner; // index of the catalog
};
struct Conflict {
    const Entry* lost;
    const Entry* kept; // the winner's file that caused it
    std::uint32_t loser, winner;
    std::uint32_t reason; // BSX_RES_CONFLICT_*
};
struct Order {
    std::vector<Claim> index; // sorted by path
    std::vector<Conflict> conflicts;
    const Claim* find(std::string_view path) const noexcept;
};

// The last catalog wins. A group is used whole or not at all, and the two halves of a game table
// never come from two catalogs. The result points into the catalogs.
Order arrange(const std::vector<const Catalog*>& catalogs);
} // namespace bsx::resources
