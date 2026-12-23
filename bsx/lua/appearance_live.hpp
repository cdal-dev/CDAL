// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include "host.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

// The look of the controlled character, read from its own client actor. No barber visit and no captured pointer:
//   actor -> components -> character control -> wrapper -> CharacterCustomizationController.
// Everything here only reads. `read(address, dest)` copies sizeof dest bytes and returns false for unreadable memory.
// docs/research/CHARACTER_APPEARANCE.md says which game function proves each offset; verify() checks them in the
// running game's code before anything is used.
namespace bsx::lua::appearance_live {

namespace off {
inline constexpr std::uintptr_t component_owner = 0x08;       // component -> its actor
inline constexpr std::uintptr_t control_customization = 0xB8; // character control -> wrapper
inline constexpr std::uintptr_t wrapper_controller = 0x20;
inline constexpr std::uintptr_t control_scene = 0x130;        // character control -> handle of the part set's owner
inline constexpr std::uintptr_t ref_payload = 0x08;           // reference -> payload
inline constexpr std::uintptr_t payload_deleting = 0x15;
inline constexpr std::uintptr_t payload_object = 0x28;        // the object starts this far before its payload
inline constexpr std::uintptr_t scene_parts = 0xB0;           // scene -> part set
inline constexpr std::uintptr_t parts_rows = 0x58, parts_count = 0x60;
inline constexpr std::uintptr_t entry_mesh = 0x28, entry_other = 0x78;
inline constexpr std::uintptr_t ctrl_scene = 0x60;
inline constexpr std::uintptr_t ctrl_meshes = 0xA0, ctrl_params = 0xB0;       // arrays, count 8 bytes further
inline constexpr std::uintptr_t ctrl_mesh_defs = 0x128, ctrl_param_defs = 0x130;
inline constexpr std::uintptr_t defs_rows = 0x48, defs_count = 0x50;
inline constexpr std::uintptr_t mesh_row_size = 0xC0, mesh_row_options = 0xB8;
inline constexpr std::uintptr_t param_row_size = 0xB0, param_row_min = 0x7C, param_row_version = 0x80;
inline constexpr std::uintptr_t param_row_kind = 0xA4; // a value that picks from a list
inline constexpr std::uintptr_t choice_lists = 0x08;          // choice manager -> its lists
inline constexpr std::uintptr_t lists_a = 0x50, lists_a_count = 0x58; // rows for kind 1: {data, u32 count}
inline constexpr std::uintptr_t lists_b = 0x40, lists_b_count = 0x48; // rows for kind 2
inline constexpr std::uintptr_t status_look = 0x3B0;          // status component -> CharacterCustomizationData
inline constexpr std::uintptr_t look_params = 0x10, look_version = 0x20;
inline constexpr std::uintptr_t mesh_slots = 0xB8;            // skinned mesh -> its own material slots
inline constexpr std::uintptr_t slots_owner = 0x18, slots_base = 0x40, slots_override = 0x50;
inline constexpr std::uintptr_t slots_override_count = 0x58, slots_own = 0x60, slots_count = 0xA0, slots_dirty = 0x170;
inline constexpr std::uintptr_t owner_render = 0x1A0;         // what a rebuilt slot marks as changed
inline constexpr std::uintptr_t material_ref = 0x18;          // material -> payload of its resource
inline constexpr std::uintptr_t material_params = 0x78, material_param_count = 0x80, material_shared = 0x140;
inline constexpr std::uintptr_t material_parent = 0x98, shared_base = 0x38;
inline constexpr std::uintptr_t param_name = 0x28, param_value = 0x30;
inline constexpr std::uintptr_t own_values = 0x20;            // a slot's private values, keyed by parameter name
}

inline constexpr uint8_t no_choice = 0xFF;
inline constexpr uint32_t mesh_bytes = 16, param_bytes = 250;

inline bool plausible(std::uintptr_t p) noexcept {
    return p >= 0x10000ULL && p < 0x00007FFFFFFFFFFFULL && (p & 7ULL) == 0;
}
template<class Read>
bool pointer(Read& read, std::uintptr_t at, std::uintptr_t& out) noexcept {
    return read(at, out) && plausible(out);
}

struct Vtables {
    std::uintptr_t normal = 0, child = 0, status = 0, control = 0, controller = 0, skinned_mesh = 0, color = 0;
};
struct Layout {
    std::uintptr_t components = 0, status = 0, control = 0; // from CDAL's offset IDs
    std::uintptr_t choices = 0; // the cell with the choice manager, from choices_cell()
    Vtables vt;
};

// The game's code, where the offsets above come from.
using Bytes = std::vector<uint8_t>;
inline bool matches(const Bytes& b, std::size_t at, std::initializer_list<uint8_t> expected) {
    return at <= b.size() && expected.size() <= b.size() - at &&
           std::memcmp(b.data() + at, expected.begin(), expected.size()) == 0;
}
inline bool contains(const Bytes& b, std::initializer_list<uint8_t> expected) {
    for (std::size_t i = 0; i + expected.size() <= b.size(); ++i) if (matches(b, i, expected)) return true;
    return false;
}
inline std::uintptr_t branch(std::uintptr_t base, const Bytes& b, std::size_t at, uint8_t opcode) {
    if (!matches(b, at, {opcode}) || b.size() - at < 5) return 0;
    int32_t displacement = 0;
    std::memcpy(&displacement, b.data() + at + 1, sizeof displacement);
    return base + at + 5 + static_cast<std::intptr_t>(displacement);
}

struct Witnesses {
    std::uintptr_t apply_look = 0;      // pa::ClientChildOnlyInGameActor::Slot85
    std::uintptr_t set_decoration = 0, set_mesh_part = 0, store_look = 0;
};
// `code(address, size)` returns the game's original bytes, also where a mod hooked them.
template<class Code>
bool verify_look(const Layout& l, const Witnesses& w, Code code) {
    if (!w.apply_look || !w.set_decoration || !w.set_mesh_part || !w.store_look ||
        !l.components || l.components > 0x7F || !l.control || l.control > 0x7F) return false;
    const auto comp = static_cast<uint8_t>(l.components), ctrl = static_cast<uint8_t>(l.control);
    const Bytes a = code(w.apply_look, 0x140);
    if (!matches(a, 0x1A, {0x48,0x8B,0x41,comp, 0x4C,0x8B,0x40,ctrl, 0x4D,0x8B,0xA8,0xB8,0,0,0, 0x49,0x8B,0x75,0x20}) ||
        !matches(a, 0x56, {0x48,0x8D,0x53,0x10, 0x44,0x8B,0x43,0x20}) ||
        !matches(a, 0x111, {0x48,0x8B,0x81,0x30,1,0,0, 0x48,0x8B,0x08, 0x48,0x8B,0x41,0x08, 0x4C,0x8D,0x80,0xB0,0,0,0}))
        return false;
    // The parameter setter this function calls holds the rule for row versions and defaults. It can be a jump
    // into the protected part of the game, where the surrounding code differs per build.
    auto setter = branch(w.apply_look, a, 0x61, 0xE8);
    if (!setter) return false;
    if (const auto jump = branch(setter, code(setter, 5), 0, 0xE9)) setter = jump;
    const Bytes s = code(setter, 0x240);
    if (!contains(s, {0x3B,0x85,0x80,0,0,0}) || !contains(s, {0x0F,0xB6,0x45,0x7E})) return false;
    const Bytes d = code(w.set_decoration, 0xF7);
    if (!matches(d, 0x2A, {0x48,0x8B,0x86,0x30,1,0,0}) || !matches(d, 0x38, {0x3B,0x58,0x50}) ||
        !matches(d, 0x41, {0x81,0xFB,0xFA,0,0,0}) || !matches(d, 0x4D, {0x4C,0x8B,0x40,0x48}) ||
        !matches(d, 0x65, {0x48,0x69,0xCF,0xB0,0,0,0}) || !matches(d, 0xF0, {0x48,0x8B,0x8E,0xB0,0,0,0})) return false;
    const Bytes m = code(w.set_mesh_part, 0xD5);
    if (!matches(m, 0x23, {0x48,0x8B,0x41,0x60, 0x4C,0x8B,0x48,0x08}) ||
        !matches(m, 0x5B, {0x48,0x8B,0x97,0x28,1,0,0, 0x3B,0x6A,0x50}) ||
        !matches(m, 0x76, {0x49,0xC1,0xE0,0x06, 0x4C,0x03,0x42,0x48, 0x45,0x8B,0x88,0xB8,0,0,0}) ||
        !matches(m, 0xCE, {0x48,0x8B,0x87,0xA0,0,0,0})) return false;
    const Bytes k = code(w.store_look, 0xD0);
    return matches(k, 0x17, {0x48,0x8D,0xB1,0xB0,0x03,0,0, 0x48,0x8B,0x1E});
}

// Some parameters are a choice from a list (a colour, a make-up picture). The range in their row doesn't say how long
// the list is; the function that limits a value looks it up. Returns the cell that function's manager comes from, or 0.
template<class Code>
std::uintptr_t choices_cell(const Witnesses& w, Code code) {
    const Bytes d = code(w.set_decoration, 0xF7);
    if (!matches(d, 0x51, {0x4C,0x8B,0x15}) || !matches(d, 0x6C, {0x42,0x0F,0xBE,0x44,0x01,0x7F}) ||
        !matches(d, 0x76, {0x42,0x0F,0xB6,0x8C,0x01,0xA4,0,0,0})) return 0;
    auto limit = branch(w.set_decoration, d, 0xEB, 0xE8);
    if (!limit) return 0;
    if (const auto jump = branch(limit, code(limit, 5), 0, 0xE9)) limit = jump;
    const Bytes f = code(limit, 0x180);
    if (!contains(f, {0x48,0x8B,0x41,0x08, 0x41,0x0F,0xBE,0x49,0x7F, 0x3B,0x48,0x58}) || !contains(f, {0x4C,0x8B,0x40,0x50}) ||
        !contains(f, {0x48,0x8B,0x41,0x08, 0x41,0x0F,0xBE,0x49,0x7F, 0x3B,0x48,0x48}) || !contains(f, {0x4C,0x8B,0x40,0x40}) ||
        !contains(f, {0x45,0x8B,0x40,0x08}) || !contains(f, {0x41,0x0F,0xB6,0x41,0x7E})) return 0;
    int32_t displacement = 0;
    std::memcpy(&displacement, d.data() + 0x54, sizeof displacement);
    return w.set_decoration + 0x58 + static_cast<std::intptr_t>(displacement);
}

struct MaterialWitnesses {
    std::uintptr_t apply_parts = 0; // CharacterCustomizationController::ApplyPendingPartChanges
    std::uintptr_t set_raw = 0, refresh = 0;
};
template<class Code>
bool verify_materials(const Layout& l, const MaterialWitnesses& w, Code code) {
    if (!w.apply_parts || !w.set_raw || !w.refresh || !l.vt.color) return false;
    const auto walk = branch(w.apply_parts, code(w.apply_parts, 0x463), 0x45E, 0xE8);
    if (!walk) return false;
    const Bytes p = code(walk, 0x180);
    if (!matches(p, 0x38, {0x48,0x83,0x78,0x78,0}) || !matches(p, 0x43, {0x48,0x8B,0x48,0x28}) ||
        !matches(p, 0x4F, {0x48,0x8B,0x49,0x08}) || !matches(p, 0x58, {0x44,0x38,0x79,0x15}) ||
        !matches(p, 0x5E, {0x48,0x83,0xC1,0xD8}) ||
        !matches(p, 0x119, {0x49,0x8B,0x85,0xB8,0,0,0, 0x8B,0x80,0xA0,0,0,0}) ||
        !matches(p, 0x147, {0x3B,0x69,0x58, 0x73,0x0D, 0x48,0x8B,0x41,0x50}) ||
        !matches(p, 0x159, {0x48,0x8B,0x41,0x40}) || !matches(p, 0x161, {0x49,0x8B,0x47,0x18})) return false;
    const Bytes r = code(w.refresh, 0x130);
    if (!matches(r, 0x27, {0x48,0x8B,0x81,0x70,1,0,0}) || !matches(r, 0x33, {0x48,0x8B,0x41,0x18, 0x4C,0x8B,0x40,0x08, 0x49,0x8D,0x80,0xA0,1,0,0}) ||
        !matches(r, 0x65, {0x49,0x8B,0x45,0x60}) || !matches(r, 0x76, {0x49,0x8B,0x45,0x40, 0x4A,0x8B,0x0C,0x10, 0x48,0x8B,0x41,0x18}) ||
        !matches(r, 0x93, {0x48,0x8B,0x81,0x40,1,0,0, 0x48,0x8B,0x48,0x38}) || !matches(r, 0xC3, {0x48,0x8B,0x4A,0x20}))
        return false;
    const auto lookup = branch(w.refresh, r, 0x129, 0xE8);
    if (!lookup) return false;
    const Bytes q = code(lookup, 0x60);
    if (!matches(q, 0x0A, {0x44,0x8B,0x89,0x80,0,0,0}) || !matches(q, 0x1E, {0x4C,0x8B,0x51,0x78}) ||
        !matches(q, 0x2C, {0x44,0x39,0x58,0x28}) || !matches(q, 0x3E, {0x48,0x8B,0x81,0x98,0,0,0})) return false;
    const Bytes x = code(w.set_raw, 0x88);
    if (!matches(x, 0x29, {0x48,0x8B,0x43,0x60}) || !matches(x, 0x7E, {0x48,0x8B,0x49,0x20})) return false;
    // A colour is four bytes, copied to +0x30 of its parameter.
    const auto slot = [&](std::size_t at) {
        std::uintptr_t f = 0;
        const Bytes b = code(l.vt.color + at, sizeof f);
        if (b.size() == sizeof f) std::memcpy(&f, b.data(), sizeof f);
        return f;
    };
    const auto size = slot(0x2C0), assign = slot(0x2E0);
    return size && assign && matches(code(size, 6), 0, {0xB8,4,0,0,0,0xC3}) &&
           matches(code(assign, 6), 0, {0x8B,0x02,0x89,0x41,0x30,0xC3});
}

struct Paths {
    std::uintptr_t components = 0, status = 0, control = 0, wrapper = 0, controller = 0;
};
template<class Read>
const char* find(const Layout& l, std::uintptr_t actor, Paths& out, Read read) noexcept {
    out = {};
    std::uintptr_t vt = 0, back = 0;
    const auto component = [&](std::uintptr_t at, std::uintptr_t expected, std::uintptr_t& dest) noexcept {
        return pointer(read, at, dest) && read(dest, vt) && vt == expected &&
               read(dest + off::component_owner, back) && back == actor;
    };
    if (!plausible(actor) || !read(actor, vt) || !vt || (vt != l.vt.normal && vt != l.vt.child))
        return "the controlled character is not a player character";
    if (!pointer(read, actor + l.components, out.components) ||
        !component(out.components + l.status, l.vt.status, out.status) ||
        !component(out.components + l.control, l.vt.control, out.control))
        return "the character's components are not ready";
    if (!pointer(read, out.control + off::control_customization, out.wrapper) ||
        !pointer(read, out.wrapper + off::wrapper_controller, out.controller) ||
        !read(out.controller, vt) || vt != l.vt.controller)
        return "this character has no look to change";
    return nullptr;
}

template<class Read>
bool live_ref(Read& read, std::uintptr_t ref, std::uintptr_t& payload) noexcept {
    uint8_t deleting = 1;
    return plausible(ref) && pointer(read, ref + off::ref_payload, payload) &&
           read(payload + off::payload_deleting, deleting) && !deleting;
}
template<class Read>
bool part_set(std::uintptr_t control, std::uintptr_t& out, Read read) noexcept {
    std::uintptr_t handle = 0, ref = 0, scene = 0;
    return pointer(read, control + off::control_scene, handle) && pointer(read, handle, ref) &&
           live_ref(read, ref, scene) && pointer(read, scene + off::scene_parts, out);
}

// Null when the game's own functions can take a change now. They follow these pointers without checking them.
template<class Read>
const char* ready(const Paths& p, Read read) noexcept {
    std::uintptr_t ref = 0, payload = 0, defs = 0, parts = 0;
    if (!pointer(read, p.controller + off::ctrl_scene, ref) || !live_ref(read, ref, payload) ||
        !part_set(p.control, parts, read))
        return "the character is still loading; try again when appearance_ready fires";
    for (const auto at : {off::ctrl_mesh_defs, off::ctrl_param_defs}) {
        uint8_t gone = 1;
        if (!pointer(read, p.controller + at, defs) || !read(defs + off::payload_deleting, gone) || gone == 1)
            return "the character's look definitions are not loaded";
    }
    return nullptr;
}

// The highest value the game keeps for a row that picks from a list. A higher one becomes the row's default.
template<class Read>
bool last_choice(const Layout& l, uint8_t kind, uint8_t list, uint8_t& out, Read read) noexcept {
    std::uintptr_t manager = 0, lists = 0, rows = 0;
    uint32_t count = 0, choices = 0;
    if (!pointer(read, l.choices, manager) || !pointer(read, manager + off::choice_lists, lists) ||
        !read(lists + (kind == 1 ? off::lists_a_count : off::lists_b_count), count)) return false;
    out = 0;
    if (list >= 0x80 || list >= count) return true;
    if (!pointer(read, lists + (kind == 1 ? off::lists_a : off::lists_b), rows) || !read(rows + list * 16ULL + 8, choices)) return false;
    if (choices) out = static_cast<uint8_t>(choices - 1);
    return true;
}

template<class Read>
const char* sample(const Layout& l, const Paths& p, AppearanceLook& out, Read read) noexcept {
    std::uintptr_t defs = 0, rows = 0, meshes = 0, params = 0, stored = 0;
    uint32_t count = 0, mesh_count = 0, param_count = 0;
    if (!pointer(read, p.controller + off::ctrl_mesh_defs, defs) || !read(defs + off::defs_count, count) ||
        count < appearance_mesh_parts || count > mesh_bytes || !pointer(read, defs + off::defs_rows, rows))
        return "the character's look definitions are not loaded";
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i)
        if (!read(rows + i * off::mesh_row_size + off::mesh_row_options, out.mesh_options[i]) || out.mesh_options[i] > 255)
            return "the character's look definitions could not be read";
    if (!pointer(read, p.controller + off::ctrl_param_defs, defs) || !read(defs + off::defs_count, count) ||
        !count || count > param_bytes || !pointer(read, defs + off::defs_rows, rows))
        return "the character's look definitions are not loaded";
    out.param_count = count;
    out.version = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t version = 0;
        std::array<uint8_t, 4> range{}; // minimum, maximum, default, list
        uint8_t kind = 0;
        const auto row = rows + i * off::param_row_size;
        if (!read(row + off::param_row_min, range) || !read(row + off::param_row_version, version) ||
            !read(row + off::param_row_kind, kind) ||
            ((kind == 1 || kind == 2) && !last_choice(l, kind, range[3], range[1], read)))
            return "the character's look definitions could not be read";
        out.param_min[i] = range[0];
        out.param_max[i] = range[1];
        out.param_default[i] = range[2];
        if (version > out.version) out.version = version;
    }
    uint32_t stored_version = 0;
    const bool has_stored = pointer(read, p.status + off::status_look, stored);
    if (has_stored && read(stored + off::look_version, stored_version) && stored_version > out.version)
        out.version = stored_version;
    // The controller creates its arrays on first use. Before that the look is the one the character came with.
    const auto array = [&](std::uintptr_t at, std::uintptr_t& data, uint32_t want, uint32_t& n) noexcept {
        return read(at, data) && read(at + 8, n) && plausible(data) && n >= want;
    };
    if (!array(p.controller + off::ctrl_meshes, meshes, mesh_bytes, mesh_count) &&
        !(has_stored && array(stored, meshes, mesh_bytes, mesh_count)))
        return "the character's look is not loaded yet";
    if (!array(p.controller + off::ctrl_params, params, param_bytes, param_count) &&
        !(has_stored && array(stored + off::look_params, params, param_bytes, param_count)))
        return "the character's look is not loaded yet";
    if (!read(meshes, out.mesh) || !read(params, out.params)) return "the character's look could not be read";
    return nullptr;
}

// What CharacterCustomizationData::AssignFromRecord reads.
#pragma pack(push, 1)
struct Record {
    uint32_t version = 0;
    uint8_t flag = 0;
    std::array<uint8_t, mesh_bytes> mesh{};
    std::array<uint8_t, param_bytes> params{};
};
#pragma pack(pop)
static_assert(offsetof(Record, mesh) == 5 && offsetof(Record, params) == 0x15 && sizeof(Record) == 0x10F);

// The whole look with the change in it. Its version is at least every row's own: the game puts a row back to its
// default when the row is newer than the look, which is how a head change used to lose values.
inline Record record_with(const AppearanceLook& look, const AppearanceLookChange& change) noexcept {
    Record r;
    r.version = look.version;
    r.mesh = look.mesh;
    r.params = look.params;
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i)
        if (change.mesh[i] >= 0) r.mesh[i] = static_cast<uint8_t>(change.mesh[i]);
    for (uint32_t i = 0; i < look.param_count; ++i)
        if (change.params[i] >= 0) r.params[i] = static_cast<uint8_t>(change.params[i]);
    return r;
}
inline bool refused(const AppearanceLook& look, const AppearanceLookChange& change, std::string& error) {
    for (uint32_t i = 0; i < appearance_mesh_parts; ++i) {
        const int v = change.mesh[i];
        if (v < 0 || v == no_choice || static_cast<uint32_t>(v) < look.mesh_options[i]) continue;
        error = std::string(appearance_mesh_names[i]) + " has choices 0 to " +
            std::to_string(look.mesh_options[i] ? look.mesh_options[i] - 1 : 0) + " (255 = nothing chosen), not " + std::to_string(v);
        return true;
    }
    for (uint32_t i = look.param_count; i < change.params.size(); ++i) {
        if (change.params[i] < 0) continue;
        error = "params[" + std::to_string(i) + "] does not exist; this character has 0 to " +
            std::to_string(look.param_count - 1);
        return true;
    }
    return false;
}

struct Part {
    uint32_t name = 0;
    std::uintptr_t mesh = 0, slots = 0;
    uint32_t materials = 0;
};
// Calls visit(Part) for each part that has a skinned mesh. False when the set changed or could not be read.
template<class Read, class Visit>
bool each_part(const Layout& l, std::uintptr_t set, Read read, Visit visit) noexcept {
    struct Row { uint32_t name, pad; std::uintptr_t entry; };
    std::uintptr_t rows = 0, again = 0;
    uint32_t count = 0, count_again = 0;
    if (!read(set + off::parts_count, count) || count > 1024) return false;
    if (!count) return true;
    if (!pointer(read, set + off::parts_rows, rows)) return false;
    for (uint32_t i = 0; i < count; ++i) {
        Row row{};
        std::uintptr_t ref = 0, payload = 0, other = 0, vt = 0;
        if (!read(rows + i * sizeof(Row), row)) return false;
        if (!row.name || !plausible(row.entry) || !read(row.entry + off::entry_other, other) || other ||
            !read(row.entry + off::entry_mesh, ref) || !live_ref(read, ref, payload)) continue;
        Part part;
        part.name = row.name;
        part.mesh = payload - off::payload_object;
        if (!read(part.mesh, vt) || vt != l.vt.skinned_mesh) continue;
        if (pointer(read, part.mesh + off::mesh_slots, part.slots)) {
            if (!read(part.slots + off::slots_count, part.materials) || part.materials > 256) part.materials = 0;
        } else {
            part.slots = 0;
        }
        visit(part);
    }
    return read(set + off::parts_rows, again) && again == rows && read(set + off::parts_count, count_again) &&
           count_again == count;
}

// The material a slot shows, as the game picks it: the replacement when there is one, else the part's own.
template<class Read>
bool slot_material(const Part& part, uint32_t index, std::uintptr_t& material, Read read) noexcept {
    std::uintptr_t list = 0;
    uint32_t replaced = 0;
    material = 0;
    if (!part.slots || index >= part.materials) return false;
    if (read(part.slots + off::slots_override_count, replaced) && index < replaced &&
        pointer(read, part.slots + off::slots_override, list) && read(list + index * 8ULL, material) && plausible(material))
        return true;
    return pointer(read, part.slots + off::slots_base, list) && pointer(read, list + index * 8ULL, material);
}

// Calls visit(name key, packed colour) for every colour the material has; the first of a name wins, as in the game.
template<class Read, class Visit>
void each_color(const Layout& l, std::uintptr_t material, Read read, Visit visit) noexcept {
    std::uintptr_t payload = 0;
    if (!pointer(read, material + off::material_ref, payload)) return;
    const auto list = [&](std::uintptr_t resource) noexcept {
        std::uintptr_t rows = 0;
        uint32_t count = 0;
        if (!read(resource + off::material_param_count, count) || !count || count > 1024 ||
            !pointer(read, resource + off::material_params, rows)) return;
        for (uint32_t i = 0; i < count; ++i) {
            std::uintptr_t param = 0, vt = 0;
            uint32_t name = 0, value = 0;
            if (pointer(read, rows + i * 8ULL, param) && read(param, vt) && vt == l.vt.color &&
                read(param + off::param_name, name) && name && read(param + off::param_value, value)) visit(name, value);
        }
    };
    std::uintptr_t resource = payload - off::payload_object;
    for (int depth = 0; depth < 4; ++depth) {
        std::uintptr_t shared = 0, base = 0, parent_ref = 0, parent = 0;
        list(resource);
        if (pointer(read, resource + off::material_shared, shared)) (void)pointer(read, shared + off::shared_base, base);
        if (pointer(read, resource + off::material_parent, parent_ref) && live_ref(read, parent_ref, parent) && parent != base) {
            resource = parent - off::payload_object;
            continue;
        }
        if (base) list(base - off::payload_object);
        return;
    }
}

// Null when RefreshSlot can rebuild this slot: it follows these pointers without checking them.
template<class Read>
const char* slot_ready(const Part& part, uint32_t index, Read read) noexcept {
    std::uintptr_t p = 0, q = 0;
    if (!part.slots || index >= part.materials) return "this part has no such material";
    if (!pointer(read, part.slots + off::slots_owner, p) || !live_ref(read, p, q) ||
        !pointer(read, q + off::owner_render, p) ||
        !read(part.slots + off::slots_dirty, p) || !p || !pointer(read, part.slots + off::slots_own, p) ||
        !pointer(read, part.slots + off::slots_base, p) || !pointer(read, p + index * 8ULL, q) ||
        !pointer(read, q + off::material_ref, p) || !pointer(read, p - off::payload_object + off::material_shared, q))
        return "this part is still loading";
    return nullptr;
}

inline void mix(uint64_t& hash, uint64_t value) noexcept {
    hash = (hash ^ value) * 0x100000001B3ULL;
    hash ^= hash >> 29;
}

} // namespace bsx::lua::appearance_live
