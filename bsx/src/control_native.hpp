// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once

#include <functional>
#include <string>

namespace bsx {
class Loader;

// Gives BSX.Control/1 its game side. Places no hook: that happens when a mod first asks for a control.
void attach_native_control(Loader& loader, std::function<std::string()> build_gate);

}  // namespace bsx
