// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>
#include <cmath>

namespace bsx::lua {

// Angles use game.camera.pose()'s signed forward vector, with +Y up.
struct FreeCamDirection {
    float yaw = 0.0f;
    float pitch = 0.0f;

    static bool from_vector(double x, double y, double z, FreeCamDirection& out) noexcept {
        const double horizontal = std::hypot(x, z);
        if (!std::isfinite(horizontal) || !std::isfinite(y) ||
            (horizontal == 0.0 && y == 0.0)) return false;
        out.yaw = horizontal == 0.0 ? 0.0f : static_cast<float>(std::atan2(x, z));
        out.pitch = static_cast<float>(std::atan2(y, horizontal));
        return true;
    }

    void basis(float* forward, float* right, float* up) const noexcept {
        const float sy = std::sin(yaw), cy = std::cos(yaw);
        const float sp = std::sin(pitch), cp = std::cos(pitch);
        forward[0] = sy * cp; forward[1] = sp; forward[2] = cy * cp;
        right[0] = cy; right[1] = 0.0f; right[2] = -sy;
        up[0] = -sy * sp; up[1] = cp; up[2] = -cy * sp;
    }
};

// Restore once against the next native view. Follow subsequent native input
// deltas so a bookmark never pins mouse look or accumulates pitch at a pole.
struct FreeCamAim {
    FreeCamDirection view{}, previous{};
    bool active = false;
    bool have_previous = false;

    void restore(FreeCamDirection direction) noexcept {
        view = direction;
        active = true;
        have_previous = false;
    }

    void apply(float* matrix, float sign, float* forward, float* right, float* up) noexcept {
        FreeCamDirection native;
        if (!active || !FreeCamDirection::from_vector(forward[0], forward[1], forward[2], native)) return;
        if (std::hypot(forward[0], forward[2]) < 1e-5f)
            native.yaw = std::atan2(-right[2], right[0]);
        if (have_previous) {
            constexpr float pi = 3.14159265358979323846f;
            view.yaw = std::remainder(view.yaw + (native.yaw - previous.yaw), 2.0f * pi);
            view.pitch = std::clamp(view.pitch + (native.pitch - previous.pitch), -pi * 0.5f, pi * 0.5f);
        }
        previous = native;
        have_previous = true;
        // The game's matrix can differ from the API basis on either horizontal
        // axis. Preserve both signs before the existing roll/translation pass.
        const float right_sign = matrix[0] * right[0] + matrix[4] * right[1] + matrix[8] * right[2] < 0 ? -1.0f : 1.0f;
        view.basis(forward, right, up);
        for (int i = 0; i < 3; ++i) {
            matrix[i * 4] = right[i] * right_sign;
            matrix[i * 4 + 1] = up[i];
            matrix[i * 4 + 2] = forward[i] * sign;
        }
    }
};

} // namespace bsx::lua
