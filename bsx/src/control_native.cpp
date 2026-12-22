// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "control_native.hpp"
#include "camera_native.hpp"
#include "control.hpp"
#include "loader.hpp"
#include "timer_hold.hpp"

#include <utility>

#if defined(_WIN32) && defined(CDAL_HAS_HOOKS)
#include <cdal/cdal.h>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace bsx {
namespace {

ControlManager* g_control = nullptr; // set before the hook exists; the manager lives as long as the process
// Never removed: the game may be inside them.
cdal::hooks::MidHook* g_time_hook = nullptr;
cdal::hooks::MidHook* g_pause_hook = nullptr;
std::size_t g_timer_scale_at = 0; // FrameTimer::Scale, set before g_pause_hook exists

// FrameTimer::Update is about to run "mov rax,[rdi+68h]" and "movzx ecx,byte ptr [rax+58h]", so the
// pointer read here is one the game reads next, whatever BSX does.
constexpr std::size_t kTimerData = 0x68, kTimerMode = 0x58;

// FrameTimer::Update has its first scale in xmm0 and is about to store it. The game divides by the
// stored value afterwards, so it must never become 0.
void scale_time(cdal_context& ctx) {
    const float factor = g_control->time_scale();
    if (factor == 1.0f) return;
    const float game = ctx.xmm0.f32[0];
    if (!std::isfinite(game) || game <= 0.0001f) return;
    ctx.xmm0.f32[0] = (std::min)((std::max)(game * factor, 0.05f), 10.0f);
}

void hold_world(cdal_context& ctx) {
    static TimerHold hold; // this code runs on one thread
    hold.step(g_control->paused(), *reinterpret_cast<std::uint8_t**>(ctx.rdi + kTimerData), kTimerMode, g_timer_scale_at);
}

// Hooks id after checking that the game's code there is still the code the callback was written for;
// -1 in expected is any byte. "" or the reason.
std::string hook_code(std::uint32_t id, const char* name, std::initializer_list<int> expected, void (*callback)(cdal_context&),
                      std::int32_t priority, cdal::hooks::MidHook*& slot) {
    const auto fail = [&](const std::string& why) { return std::string(name) + ": " + why; };
    const auto address = cdal_build_supports(id, 0) ? cdal_address(id) : 0;
    if (!address) return fail("no address on this build");
    std::string why;
    const auto code = cdal::hooks::read_original(address, expected.size(), nullptr, &why);
    if (code.size() != expected.size()) return fail(why.empty() ? "its code can't be read" : why);
    if (!std::equal(expected.begin(), expected.end(), code.begin(), [](int want, int have) { return want < 0 || want == have; }))
        return fail("the game's code there has another shape on this build");
    auto hook = cdal::hooks::MidHook::create(id, callback, {"BSX.Control", priority}, &why);
    if (!hook) return fail(why.empty() ? "hook failed" : why);
    slot = new cdal::hooks::MidHook(std::move(hook));
    return {};
}

std::string install(std::uint32_t control) {
    switch (control) {
        case BSX_CONTROL_TIME_SCALE:
            // vmovss [rbx+0x0C??],xmm0 / vmovaps xmm2,xmm6: xmm0 is the value to change only in this code.
            return hook_code(cdal::ids::FrameTimer::PrimaryScaleStore, "FrameTimer::PrimaryScaleStore",
                             {0xC5, 0xFA, 0x11, 0x83, -1, 0x0C, 0x00, 0x00, 0xC5, 0xF8, 0x28, 0xD6}, &scale_time, 0, g_time_hook);
        case BSX_CONTROL_PAUSE: {
            std::uint64_t scale_at = 0;
            if (!cdal_build_supports(cdal::ids::FrameTimer::Scale, 0) ||
                cdal_value(cdal::ids::FrameTimer::Scale, &scale_at) != CDAL_OK || scale_at <= kTimerMode || scale_at > 0x100)
                return "FrameTimer::Scale has no usable value on this build";
            g_timer_scale_at = static_cast<std::size_t>(scale_at);
            // mov rax,[rdi+68h] / movzx ecx,byte ptr [rax+58h] / cmp cl,1. Last in the chain, so that a
            // mod that sets a speed here can't undo the pause.
            return hook_code(cdal::ids::FrameTimer::Update_AfterOptionalScale, "FrameTimer::Update_AfterOptionalScale",
                             {0x48, 0x8B, 0x47, 0x68, 0x0F, 0xB6, 0x48, 0x58, 0x80, 0xF9, 0x01}, &hold_world, -1000, g_pause_hook);
        }
        case BSX_CONTROL_INPUT: return install_player_input_hooks();
        default: return "BSX can't apply this control";
    }
}

}  // namespace

void attach_native_control(Loader& loader, std::function<std::string()> build_gate) {
    g_control = loader.control();
    g_control->set_game(std::move(build_gate), &install);
}

}  // namespace bsx
#else
namespace bsx {
void attach_native_control(Loader&, std::function<std::string()>) {}
}  // namespace bsx
#endif
