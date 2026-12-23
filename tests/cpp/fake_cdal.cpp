// Stands in for a cdal.dll of some version, for test_loader.cpp.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>

#define FAKE_EXPORT extern "C" __declspec(dllexport)

#ifdef FAKE_NOT_CDAL
FAKE_EXPORT int some_other_library() { return 1; }
#else
FAKE_EXPORT std::uint32_t cdal_api_version() { return FAKE_API; }
FAKE_EXPORT const char* cdal_library_version() { return FAKE_VERSION; }
FAKE_EXPORT int cdal_init() { return 0; }

// The loading thread's error mode while Windows loaded this DLL.
static DWORD mode_at_load = 0;
FAKE_EXPORT std::uint32_t fake_mode_at_load() { return mode_at_load; }
BOOL WINAPI DllMain(HINSTANCE, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) mode_at_load = ::GetThreadErrorMode();
    return TRUE;
}
#endif
