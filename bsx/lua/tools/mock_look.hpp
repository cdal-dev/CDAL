// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// A stand-in for the character's live look, for bsx-lua-run --mock-world and the host tests.
// Like the game, it loads a changed mesh part for a moment, and a new part comes with its own colours.
#pragma once
#include "host.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

struct MockLook {
    struct Color { uint32_t key, original, now; };
    struct Part { uint32_t key; int mesh_part; std::uintptr_t token; std::vector<std::pair<std::string, std::vector<Color>>> materials; };

    bsx::lua::AppearanceLook look;
    std::vector<Part> parts{
        {101, 1, 0x1000, {{"mock_head", {{201, 0xFFE0B090u, 0xFFE0B090u}}}, {"mock_eye", {{202, 0xFF336699u, 0xFF336699u}}}}},
        {102, 2, 0x2000, {{"mock_hair", {{203, 0xFF201810u, 0xFF201810u}}}}},
        {103, -1, 0x3000, {{"mock_chest", {{204, 0xFF808080u, 0xFF808080u}}}}}};
    std::map<uint32_t, std::string> names{{101, "mock_head_part"}, {102, "mock_hair_part"}, {103, "mock_chest_part"},
        {201, "_skinColor"}, {202, "_irisColor"}, {203, "_hairColor"}, {204, "_tintColor"}};
    unsigned loading = 0; // signature reads until a changed part is in place
    unsigned applies = 0, writes = 0;

    MockLook(uint32_t actor_key = 1001, std::uintptr_t actor = 0x1000) {
        look.actor_key = actor_key;
        look.actor = actor;
        look.version = 1;
        look.param_count = 120;
        look.mesh = {0, 1, 2, 3, 0, 1, 2};
        look.mesh_options = {4, 160, 40, 20, 1, 6, 12};
        for (uint32_t i = 0; i < look.param_count; ++i) {
            look.param_min[i] = 0;
            look.param_max[i] = 100;
            look.param_default[i] = 50;
            look.params[i] = 50;
        }
    }
    bsx::lua::AppearanceLook read() const {
        auto out = look;
        if (loading) out.busy = "the character's parts are still loading";
        return out;
    }
    bool apply(const bsx::lua::AppearanceLookChange& change, bsx::lua::AppearanceLook& worn, std::string& error) {
        if (loading) { error = "the character's parts are still loading"; return false; }
        ++applies;
        for (uint32_t i = 0; i < bsx::lua::appearance_mesh_parts; ++i) {
            if (change.mesh[i] < 0 || change.mesh[i] == look.mesh[i]) continue;
            look.mesh[i] = static_cast<uint8_t>(change.mesh[i]);
            for (auto& p : parts) {
                if (p.mesh_part != static_cast<int>(i)) continue;
                p.token += 0x10;
                for (auto& m : p.materials) for (auto& c : m.second) c.now = c.original;
                loading = 2;
            }
        }
        for (uint32_t i = 0; i < look.param_count; ++i)
            if (change.params[i] >= 0) look.params[i] = static_cast<uint8_t>((std::min)(int(change.params[i]), int(look.param_max[i])));
        worn = look;
        return true;
    }
    bsx::lua::AppearanceSignature signature() {
        bsx::lua::AppearanceSignature s;
        s.actor_key = look.actor_key;
        s.actor = look.actor;
        s.busy = loading != 0;
        if (loading) --loading;
        s.look = 1469598103u;
        for (auto v : look.mesh) s.look = s.look * 1099511628211ULL + v;
        for (auto v : look.params) s.look = s.look * 1099511628211ULL + v;
        for (const auto& p : parts) s.parts.push_back({p.key, p.token, p.token + 8});
        return s;
    }
    std::vector<bsx::lua::AppearancePartMaterials> materials() const {
        std::vector<bsx::lua::AppearancePartMaterials> out;
        for (const auto& p : parts) {
            bsx::lua::AppearancePartMaterials part{p.key, names.at(p.key), {}};
            for (const auto& m : p.materials) {
                bsx::lua::AppearanceMaterial material{m.first, {}};
                for (const auto& c : m.second) material.colors.push_back({c.key, names.at(c.key), c.now});
                part.materials.push_back(std::move(material));
            }
            out.push_back(std::move(part));
        }
        return out;
    }
    Color* color(uint32_t part, uint32_t material, uint32_t param) {
        for (auto& p : parts) {
            if (p.key != part || material >= p.materials.size()) continue;
            for (auto& c : p.materials[material].second) if (c.key == param) return &c;
        }
        return nullptr;
    }
    void write(std::vector<bsx::lua::AppearanceColorWrite>& list) {
        using Result = bsx::lua::AppearanceColorWrite::Result;
        for (auto& w : list) {
            auto* c = color(w.part, w.material, w.param);
            if (!c) { w.result = Result::Missing; continue; }
            if (loading) { w.result = Result::Busy; continue; }
            w.before = c->now;
            w.result = c->now == w.argb ? Result::Same : Result::Written;
            if (w.result == Result::Written) { c->now = w.argb; ++writes; }
        }
    }
};

// Connects a mock to the host. `Get` turns the host's user pointer into the mock.
template<MockLook& (*Get)(void*)>
void use_mock_look(bsx::lua::Requirements& r) {
    using namespace bsx::lua;
    r.appearance_look = [](void* p, AppearanceLook& out, std::string&) { out = Get(p).read(); return true; };
    r.appearance_apply = [](void* p, const AppearanceLookChange& change, AppearanceLook& worn, std::string& error) {
        return Get(p).apply(change, worn, error); };
    r.appearance_signature = [](void* p, AppearanceSignature& out, std::string&) { out = Get(p).signature(); return true; };
    r.appearance_materials = [](void* p, std::vector<AppearancePartMaterials>& out, std::string&) { out = Get(p).materials(); return true; };
    r.appearance_write_colors = [](void* p, std::vector<AppearanceColorWrite>& writes, std::string&) { Get(p).write(writes); return true; };
    r.appearance_name = [](void* p, uint32_t key, std::string& out) {
        const auto& names = Get(p).names;
        const auto it = names.find(key);
        if (it == names.end()) return false;
        out = it->second;
        return true;
    };
}
