// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
// game.lights: short-lived point lights that belong to the script that made them. This part keeps the list and the
// fades and knows nothing of Windows or the game, so the offline run and the tests use the same code. Times are
// seconds on one steady clock that the caller passes in; the caller locks.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace bsx::lua::script_lights {

inline constexpr std::size_t max_per_script = 8;
inline constexpr std::size_t max_total = 24;

struct Spec {
    float pos[3]{};
    uint8_t r = 255, g = 255, b = 255;
    float intensity = 12.0f, range = 10.0f, softness = 0.35f;
    float duration = 1.0f, fade_in = 0.0f, fade_out = 0.25f;
};

// Only the fields that are set change. The light's end and its fades stay as they were.
struct Change {
    bool has_pos = false, has_r = false, has_g = false, has_b = false;
    bool has_intensity = false, has_range = false, has_softness = false;
    float pos[3]{};
    uint8_t r = 255, g = 255, b = 255;
    float intensity = 12.0f, range = 10.0f, softness = 0.35f;
};

struct Light {
    uint64_t id = 0, owner = 0; // owner: one load of one script, never reused
    Spec spec{};
    double start = 0.0, end = 0.0;
    float peak = 1.0f;          // below 1 when a fade was replaced before the light was at full strength

    float level(double now) const noexcept {
        if (!id || now >= end) return 0.0f;
        double v = peak;
        const double age = (std::max)(0.0, now - start);
        if (spec.fade_in > 0.0f) v *= (std::min)(1.0, age / spec.fade_in);
        if (spec.fade_out > 0.0f) v *= (std::min)(1.0, (end - now) / spec.fade_out);
        return static_cast<float>(v);
    }
};

class Pool {
public:
    enum class Add { Ok, ScriptFull, Full };

    Add add(uint64_t owner, const Spec& spec, double now, uint64_t& id) noexcept {
        std::size_t own = 0;
        Light* room = nullptr;
        for (auto& l : lights_) {
            if (l.id && now >= l.end) l = {};
            if (!l.id) { if (!room) room = &l; }
            else if (l.owner == owner) ++own;
        }
        if (own >= max_per_script) return Add::ScriptFull;
        if (!room) return Add::Full;
        *room = {++last_id_, owner, spec, now, now + spec.duration, 1.0f};
        id = room->id;
        return Add::Ok;
    }

    bool change(uint64_t owner, uint64_t id, const Change& c, double now) noexcept {
        Light* l = find(owner, id, now);
        if (!l) return false;
        auto& s = l->spec;
        if (c.has_pos) std::copy(std::begin(c.pos), std::end(c.pos), std::begin(s.pos));
        if (c.has_r) s.r = c.r;
        if (c.has_g) s.g = c.g;
        if (c.has_b) s.b = c.b;
        if (c.has_intensity) s.intensity = c.intensity;
        if (c.has_range) s.range = c.range;
        if (c.has_softness) s.softness = c.softness;
        return true;
    }

    // Fades from the present strength. Never makes a light last longer than it would have.
    bool stop(uint64_t owner, uint64_t id, float fade, double now) noexcept {
        Light* l = find(owner, id, now);
        if (l) fade_out(*l, fade, now);
        return l != nullptr;
    }

    bool alive(uint64_t owner, uint64_t id, double now) noexcept { return find(owner, id, now) != nullptr; }

    uint32_t stop_owner(uint64_t owner, float fade, double now) noexcept {
        uint32_t n = 0;
        for (auto& l : lights_) {
            if (!l.id || l.owner != owner) continue;
            if (now < l.end) ++n;
            fade_out(l, fade, now);
        }
        return n;
    }

    void clear() noexcept { lights_.fill({}); }

    // What to draw now, with the fades already in `intensity`. The count is 0 once every light has ended.
    struct Shown { std::array<Spec, max_total> lights{}; std::size_t count = 0; bool any = false; };
    Shown shown(double now) noexcept {
        Shown out;
        for (auto& l : lights_) {
            if (!l.id) continue;
            if (now >= l.end) { l = {}; continue; }
            out.any = true;
            const float level = l.level(now);
            if (level <= 0.0f || l.spec.intensity <= 0.0f) continue;
            auto& s = out.lights[out.count++] = l.spec;
            s.intensity *= level;
        }
        return out;
    }

private:
    Light* find(uint64_t owner, uint64_t id, double now) noexcept {
        if (!id) return nullptr;
        for (auto& l : lights_) if (l.id == id && l.owner == owner) return now < l.end ? &l : nullptr;
        return nullptr;
    }
    static void fade_out(Light& l, float fade, double now) noexcept {
        if (fade <= 0.0f) { l = {}; return; }
        if (now + fade >= l.end) return;
        l.peak = l.level(now);
        l.spec.fade_in = 0.0f;
        l.spec.fade_out = fade;
        l.end = now + fade;
    }

    std::array<Light, max_total> lights_{};
    uint64_t last_id_ = 0;
};

} // namespace bsx::lua::script_lights
