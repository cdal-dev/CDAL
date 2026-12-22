// A standalone mod as BSX.Events/1 sees one: its own module, with callbacks BSX never loaded.
#include <bsx/bsx.h>
#include <stdexcept>

namespace {
int frames = 0, saves = 0, deferred_calls = 0;
bool crash = false;
void fault() {
#if defined(_WIN32) && defined(_MSC_VER)
    *reinterpret_cast<volatile int*>(1) = 42;
#else
    throw std::runtime_error("portable C++ fixture; hardware SEH requires MSVC");
#endif
}
void on_event(uint32_t event, const void* data, void*) {
    if (event == BSX_EVENT_FRAME) ++frames;
    if (event == BSX_EVENT_SAVE_LOAD && static_cast<const bsx_save_load_event*>(data)->flags == BSX_EVENT_FLAG_REPLAYED) ++saves;
    if (crash) fault();
}
void on_deferred(void*) { ++deferred_calls; }
}
extern "C" BSX_EXPORT bsx_event_fn mod_callback() { return on_event; }
extern "C" BSX_EXPORT void (*mod_deferred())(void*) { return on_deferred; }
extern "C" BSX_EXPORT int mod_frames() { return frames; }
extern "C" BSX_EXPORT int mod_replays() { return saves; }
extern "C" BSX_EXPORT int mod_deferred_calls() { return deferred_calls; }
extern "C" BSX_EXPORT void mod_crash_next() { crash = true; }
