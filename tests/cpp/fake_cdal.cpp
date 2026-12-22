// Stands in for a cdal.dll of some version, for test_loader.cpp.
#include <cstdint>

#define FAKE_EXPORT extern "C" __declspec(dllexport)

#ifdef FAKE_NOT_CDAL
FAKE_EXPORT int some_other_library() { return 1; }
#else
FAKE_EXPORT std::uint32_t cdal_api_version() { return FAKE_API; }
FAKE_EXPORT const char* cdal_library_version() { return FAKE_VERSION; }
FAKE_EXPORT int cdal_init() { return 0; }
#endif
