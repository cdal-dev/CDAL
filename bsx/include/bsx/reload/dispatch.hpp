// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cstdint>

namespace bsx_reload_detail {
// Private to the resident plugin. A rejected trial can still run the old
// implementation with its original input in this same FRAME.
using Dispatch = int (*)(int (*update)(void*), void*, bool trial, char slot, uint64_t generation);
bool ready(uint32_t revision, uint32_t bytes, uint32_t alignment);
int run(void* data, uint32_t revision, uint32_t bytes, uint32_t alignment, Dispatch dispatch);
}
