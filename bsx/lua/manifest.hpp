// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "../src/version_rule.hpp"
#include <string>
#include <string_view>
#include <vector>
namespace bsx::lua {
struct Manifest {
    std::string name, version;
    std::vector<std::string> ids, plugins, packs, uses, requires;
    // The version ranges of `requires` and `plugins`, and the optional and conflicting mods:
    // each names a script folder or a BSX plugin.
    std::vector<VersionRule> script_versions, plugin_versions, optional, conflicts;
    bool changes = false;
    bool native = false;
    bool data_only = false;
    int lua_api = 1;  // 2 adds cdal.value/player; 3 inventory/save/requests; 4 uses/handles/bus; 5 API 5
};
Manifest parse_manifest(std::string_view);
// Lua source reduced to the full names it uses: comments and spaces are left out,
// and `local w = game.world; w.set_time(1)` reads `game.world.set_time(1)`.
// Names built at run time are not seen.
std::string lua_call_names(std::string_view source);
} // namespace bsx::lua
