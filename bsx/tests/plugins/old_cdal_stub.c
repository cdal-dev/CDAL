/* Minimal stub mimicking an outdated cdal.dll missing newer exports. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

__declspec(dllexport) const char* cdal_library_version(void) {
    return "0.1.0";
}

/* The loading thread's error mode while Windows loaded this DLL. */
static DWORD mode_at_load = 0;
__declspec(dllexport) unsigned stub_mode_at_load(void) { return mode_at_load; }

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)instance;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) mode_at_load = GetThreadErrorMode();
    return TRUE;
}
