// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <functional>
#include <string>

namespace bsx {
class Loader;

// Attaches the lazy CDAL-backed camera hook and controlled-player pose backend
// to loader's CameraManager. Installs zero hooks at call time; hooks install on
// demand when a plugin or BSX.Lua uses BSX.Camera/1.
void attach_native_camera(Loader& loader, bool require_world_ready,
                          std::function<std::string()> build_gate);

// Places the two hooks that stop the player's movement and actions, if they aren't there yet. They act
// while a camera lease or BSX_CONTROL_INPUT asks for it. FRAME thread only. "" or the reason.
std::string install_player_input_hooks();

}  // namespace bsx
