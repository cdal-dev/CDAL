// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <algorithm>

namespace bsx::lua {

struct TerrainRayHit {
    bool hit = false;
    float distance = 0.0f;
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

// Where a ray first goes from above the terrain to below it, at most max_dist metres away. The game's collision
// shapes can miss the terrain, so game.world.raycast() looks for both and takes the nearer one.
// (fx, fy, fz) is a unit vector. height(x, z, y) gives the terrain height, or false where there is none.
template <class Height>
TerrainRayHit terrain_ray(float ox, float oy, float oz, float fx, float fy, float fz, float max_dist, Height&& height) {
    float prev_t = std::min(0.5f, max_dist);
    bool prev_above = false;
    float ground = 0.0f;
    if (height(ox + fx * prev_t, oz + fz * prev_t, ground)) prev_above = oy + fy * prev_t > ground;
    for (float t = std::min(1.5f, max_dist); t > prev_t;) {
        if (height(ox + fx * t, oz + fz * t, ground)) {
            const bool above = oy + fy * t > ground;
            if (prev_above && !above) {
                float lo = prev_t, hi = t, hit_y = ground;
                for (int i = 0; i < 8; ++i) {
                    const float mid = 0.5f * (lo + hi);
                    float mid_y = 0.0f;
                    if (height(ox + fx * mid, oz + fz * mid, mid_y) && oy + fy * mid <= mid_y) {
                        hi = mid;
                        hit_y = mid_y;
                    } else {
                        lo = mid;
                    }
                }
                return {true, hi, ox + fx * hi, hit_y, oz + fz * hi};
            }
            prev_above = above;
            prev_t = t;
        }
        if (t >= max_dist) break;
        t = std::min(max_dist, t + std::clamp(t * 0.015f, 0.5f, 3.0f));
    }
    return {};
}

}  // namespace bsx::lua
