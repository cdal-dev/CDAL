// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <atomic>
#include <chrono>

namespace bsx::overlay {
// A deadline, not a join/cancellation of a driver or third-party call. Once
// cancelled, a late discovery result can never make the overlay ready again.
class Startup {
public:
    using Clock = std::chrono::steady_clock;
    const Clock::time_point began = Clock::now();
    std::chrono::milliseconds before_frame{120000}, after_frame{30000};

    // A later factory callback must not hide a creation already observed.
    enum class Step { queued, pinning, subscribing, reshade, dxgi, exports, factory,
                      factory_hooks, creation, later_frame, queue, swap_hooks, present };
    std::atomic<Step> step{Step::queued};
    void advance(Step next) {
        auto current = step.load();
        while (current < next && !step.compare_exchange_weak(current, next)) {}
    }

    bool pending() const { return pending(state_.load()); }
    bool ready() const { return state_.load() == State::ready; }
    // Only the bound FRAME thread writes this timestamp. Publish it together
    // with the phase change so a watchdog polling the old phase cannot win late.
    void first_frame(Clock::time_point now) {
        auto expected = State::before_frame;
        if (state_.load() != expected || now >= began + before_frame) return;
        first_frame_ = now;
        state_.compare_exchange_strong(expected, State::after_frame);
    }
    bool complete(Clock::time_point now = Clock::now()) {
        auto state = state_.load();
        // ReShade can finish on either side of the first FRAME.
        while (pending(state) && now < deadline(state)) {
            if (state_.compare_exchange_strong(state, State::ready)) return true;
        }
        return false;
    }
    void cancel() { state_ = State::cancelled; }
    const char* expire(Clock::time_point now) {
        auto state = state_.load();
        if (!pending(state) || now < deadline(state) ||
            !state_.compare_exchange_strong(state, State::cancelled)) return nullptr;
        return state == State::before_frame ? "before first FRAME" : "after first FRAME";
    }
private:
    enum class State { before_frame, after_frame, ready, cancelled };
    std::atomic<State> state_{State::before_frame};
    Clock::time_point first_frame_{};
    static bool pending(State state) {
        return state == State::before_frame || state == State::after_frame;
    }
    Clock::time_point deadline(State state) const {
        return state == State::before_frame ? began + before_frame : first_frame_ + after_frame;
    }
};
}
