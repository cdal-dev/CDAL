// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Stops the game's frame timer for BSX_CONTROL_PAUSE and puts it back. Plain memory, so the tests can
// run it without a game.
#pragma once

#include <cstdint>
#include <cstring>

namespace bsx {

// Used only by the hook in FrameTimer::Update, right before the game reads mode and scale.
class TimerHold {
public:
    // timer is the game's live timer data. In mode 1 the game multiplies the frame's time by scale.
    void step(bool hold, std::uint8_t* timer, std::size_t mode_at, std::size_t scale_at) noexcept {
        if (!hold && !timer_) return;
        std::uint8_t mode = 0;
        float scale = 0.0f;
        std::memcpy(&mode, timer + mode_at, sizeof mode);
        std::memcpy(&scale, timer + scale_at, sizeof scale);
        const bool ours = timer_ == timer && mode == kMode && scale == kScale;
        if (!hold) {
            timer_ = nullptr;
            if (ours) write(timer, mode_at, scale_at, mode_, scale_); // else someone changed it since: theirs stays
            return;
        }
        if (ours) return;
        timer_ = timer;
        mode_ = mode;
        scale_ = scale;
        write(timer, mode_at, scale_at, kMode, kScale);
    }

private:
    static constexpr std::uint8_t kMode = 1;
    static constexpr float kScale = 0.0f;

    static void write(std::uint8_t* timer, std::size_t mode_at, std::size_t scale_at, std::uint8_t mode, float scale) noexcept {
        std::memcpy(timer + mode_at, &mode, sizeof mode);
        std::memcpy(timer + scale_at, &scale, sizeof scale);
    }

    std::uint8_t* timer_ = nullptr; // set while the world is held
    std::uint8_t mode_ = 0;
    float scale_ = 1.0f;
};

}  // namespace bsx
