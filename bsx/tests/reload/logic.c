/* SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bsx/reload_hook.h>
#ifdef TEST_revision
BSX_RELOAD_MODEL(uint32_t, 2);
#else
BSX_RELOAD_MODEL(uint32_t, 1);
#endif
static int update(uint32_t* value) {
#ifdef TEST_declined
    *value = 999999;
    return 0;
#elif defined(TEST_crash)
    *value = 999999;
    *(volatile int*)(uintptr_t)8 = 1;
    return 1;
#else
    /* Not ready yet: decline until the test says the world is there. */
    if (!GetEnvironmentVariableA("BSX_RELOAD_TEST_READY", NULL, 0)) return 0;
    if (*value == 500000) *(volatile int*)(uintptr_t)8 = 1;
    ++*value;
    return 1;
#endif
}
BSX_RELOAD_EXPORT(update)

#ifdef TEST_valid
// Test-only barrier. Hold a real caller inside the DLL while FRAME tries a swap.
static volatile LONG gate;
BSX_EXPORT LONG test_gate(LONG release) {
    return release ? InterlockedExchange(&gate, 2) : InterlockedCompareExchange(&gate, 0, 0);
}
static int decide(bsx_reload_hook* event) {
    if (event->kind == 2) {
        InterlockedExchange(&gate, 1);
        while (test_gate(0) == 1) Sleep(1);
    }
    if (event->kind == 4) *(volatile int*)(uintptr_t)8 = 1;
    event->result = event->input[0] + 1;
    event->input[0] = 0;
    return event->kind <= 2;
}
BSX_RELOAD_HOOK(decide)
#endif
