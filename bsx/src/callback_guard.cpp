// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#include "callback_guard.hpp"

#if defined(_WIN32) && defined(_MSC_VER)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {
int capture_fault(EXCEPTION_POINTERS* info, bsx::CallbackFault* fault) {
    const auto code = info->ExceptionRecord->ExceptionCode;
    // Leave C++ unwinding to catch(...), and debugger/irrecoverable exceptions to Windows.
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_INT_OVERFLOW:
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INVALID_OPERATION:
    case EXCEPTION_FLT_OVERFLOW:
        fault->code = code;
        fault->address = info->ExceptionRecord->ExceptionAddress;
        return EXCEPTION_EXECUTE_HANDLER;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
}
}
#endif

namespace bsx {
CallbackFault call_event(bsx_event_fn fn, std::uint32_t event, const void* data, void* user) {
    CallbackFault fault;
#if defined(_WIN32) && defined(_MSC_VER)
    __try { fn(event, data, user); }
    __except (capture_fault(GetExceptionInformation(), &fault)) {}
#else
    fn(event, data, user);
#endif
    return fault;
}

CallbackFault call_deferred(void (*fn)(void*), void* user) {
    CallbackFault fault;
#if defined(_WIN32) && defined(_MSC_VER)
    __try { fn(user); }
    __except (capture_fault(GetExceptionInformation(), &fault)) {}
#else
    fn(user);
#endif
    return fault;
}

CallbackFault call_external_menu_is_open(uint8_t (*fn)(void*), void* user, uint8_t* out_open) {
    CallbackFault fault;
    uint8_t result = 0;
#if defined(_WIN32) && defined(_MSC_VER)
    __try { result = fn(user); }
    __except (capture_fault(GetExceptionInformation(), &fault)) {}
#else
    result = fn(user);
#endif
    if (out_open) *out_open = result;
    return fault;
}
}
