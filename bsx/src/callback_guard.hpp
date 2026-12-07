// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <bsx/bsx.h>
#include <cstdint>

namespace bsx {
struct CallbackFault {
    std::uint32_t code = 0;
    const void* address = nullptr;
};

// Plain call frames: SEH must unwind here, before reaching the generated game thunk.
// C++ exceptions continue to the dispatcher's ordinary catch boundary.
CallbackFault call_event(bsx_event_fn fn, std::uint32_t event, const void* data, void* user);
CallbackFault call_deferred(void (*fn)(void*), void* user);
CallbackFault call_external_menu_is_open(uint8_t (*fn)(void*), void* user, uint8_t* out_open);
}
