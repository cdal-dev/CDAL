// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <functional>
#include <string>

namespace bsx {
class Loader;

// Connects BSX.World/1 to the running game. Nothing is hooked here: the actor list hook is placed on the
// first FRAME after a plugin asks for the service.
void attach_native_world(Loader& loader, bool enabled, bool world_ready_events,
                         std::function<std::string()> build_gate);

}  // namespace bsx
