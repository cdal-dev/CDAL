// Concurrent publication/cancellation and zero-allocation event delivery.
#include "../src/loader.hpp"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>

static thread_local bool count_allocations = false;
static thread_local unsigned allocations = 0;
void* operator new(std::size_t size) {
    if (count_allocations) ++allocations;
    if (auto* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete[](void* p) noexcept { ::operator delete(p); }
void operator delete[](void* p, std::size_t) noexcept { ::operator delete(p); }

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #c); ++failures; } } while (0)
struct Cookie {
    std::atomic<bool> dead{false};
    std::atomic<unsigned> calls{0}, late{0};
};
void count(uint32_t, const void*, void* user) {
    auto& cookie = *static_cast<Cookie*>(user);
    if (cookie.dead.load()) ++cookie.late;
    ++cookie.calls;
}
void deferred(void* user) { ++*static_cast<unsigned*>(user); }

struct Active {
    std::atomic<unsigned> entered{0}, release{0}, finished{0};
};
void blocking(uint32_t, const void*, void* user) {
    auto& active = *static_cast<Active*>(user);
    const auto bit = 1u << active.entered.fetch_add(1);
    while (!(active.release.load() & bit)) std::this_thread::yield();
    ++active.finished;
}
struct Recursive {
    bsx::Loader& loader;
    bsx_plugin* plugin;
    unsigned calls = 0;
    bsx_result result = BSX_E_ARGS;
};
void recursive(uint32_t event, const void*, void* user) {
    auto& state = *static_cast<Recursive*>(user);
    if (++state.calls == 1) state.loader.send(event, nullptr);
    else state.result = state.loader.unsubscribe(state.plugin, event, recursive);
}

static void check_deferred_order(bsx::Loader& loader, bsx_plugin& ready) {
    bsx_plugin loading;
    loading.name = "loading";
    std::string order;
    auto a = [](void* p) { static_cast<std::string*>(p)->push_back('A'); };
    auto b = [](void* p) { static_cast<std::string*>(p)->push_back('B'); };
    auto c = [](void* p) { static_cast<std::string*>(p)->push_back('C'); };
    CHECK(loader.defer(&loading, a, &order) == BSX_OK);
    CHECK(loader.defer(&ready, b, &order) == BSX_OK);
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(order.empty());
    CHECK(loader.defer(&ready, c, &order) == BSX_OK);
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(order.empty());
    loading.decided = true; loading.state = BSX_PLUGIN_LOADED; loading.ready = true;
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(order == "ABC");
    // Load failure drops the blocked owner's call and releases the rest.
    bsx_plugin failed;
    failed.name = "failed";
    CHECK(loader.defer(&failed, a, &order) == BSX_OK);
    CHECK(loader.defer(&ready, b, &order) == BSX_OK);
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(order == "ABC");
    failed.callbacks_off = true;
    loader.send(BSX_EVENT_FRAME, nullptr);
    CHECK(order == "ABCB" && failed.queued_calls == 0 && ready.queued_calls == 0);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::filesystem::path scratch = argv[1];
    std::filesystem::create_directories(scratch);
    bsx::Config config;
    config.plugin_dir = scratch / "no-plugins"; config.log_path = scratch / "bsx.log";
    config.enable_event = [](uint32_t) { return std::string(); };
    bsx::Loader loader(config); loader.run();
    bsx_plugin stable, changing[2];
    for (auto* p : {&stable, &changing[0], &changing[1]}) {
        p->name = "dispatch-fixture"; p->decided = true; p->state = BSX_PLUGIN_LOADED; p->ready = true;
    }
    Cookie healthy;
    CHECK(loader.subscribe(&stable, BSX_EVENT_STAT_CHANGE, count, &healthy) == BSX_OK);
    CHECK(loader.subscribe(&stable, BSX_EVENT_FRAME, count, &healthy) == BSX_OK);
    unsigned deferred_calls = 0;
    CHECK(loader.defer(&stable, deferred, &deferred_calls) == BSX_OK);
    allocations = 0; count_allocations = true;
    for (int i = 0; i < 10000; ++i) {
        loader.send(BSX_EVENT_STAT_CHANGE, nullptr);
        loader.send(BSX_EVENT_FRAME, nullptr);
    }
    count_allocations = false;
    CHECK(allocations == 0 && healthy.calls == 20000 && deferred_calls == 1);
    std::atomic<bool> start{false}, stop{false};
    std::atomic<unsigned> sending{0}, sent{0}, dispatch_allocations{0}, mutation_errors{0};
    auto send = [&] {
        while (!start.load()) std::this_thread::yield();
        allocations = 0; count_allocations = true;
        unsigned n = 0;
        while (!stop.load()) { loader.send(BSX_EVENT_STAT_CHANGE, nullptr); if (++n == 1) ++sending; }
        count_allocations = false;
        sent += n; dispatch_allocations += allocations;
    };
    std::vector<std::unique_ptr<Cookie>> cookies[2];
    auto mutate = [&](int index) {
        auto* plugin = &changing[index];
        // On a busy PC the senders can start last: without this, every change could be over before the first send.
        while (sending.load() < 2) std::this_thread::yield();
        for (int i = 0; i < 2500; ++i) {
            auto cookie = std::make_unique<Cookie>();
            if (loader.subscribe(plugin, BSX_EVENT_STAT_CHANGE, count, cookie.get()) != BSX_OK) ++mutation_errors;
            if (loader.unsubscribe(plugin, BSX_EVENT_STAT_CHANGE, count) != BSX_OK) ++mutation_errors;
            cookie->dead = true; // data may be released immediately after unsubscribe returns
            cookies[index].push_back(std::move(cookie));
        }
    };
    std::thread first(send), second(send), change1(mutate, 0), change2(mutate, 1);
    start = true;
    change1.join(); change2.join(); stop = true; first.join(); second.join();
    if (sent == 0 || healthy.calls != 20000 + sent.load())
        std::fprintf(stderr, "sent %u, delivered %u\n", sent.load(), healthy.calls.load() - 20000);
    CHECK(sent > 0);
    CHECK(healthy.calls == 20000 + sent.load());
    CHECK(dispatch_allocations == 0 && mutation_errors == 0);
    for (const auto& list : cookies) for (const auto& cookie : list) CHECK(cookie->late == 0);
    CHECK(loader.unsubscribe(&stable, BSX_EVENT_STAT_CHANGE, count) == BSX_OK);
    CHECK(loader.unsubscribe(&stable, BSX_EVENT_FRAME, count) == BSX_OK);
    check_deferred_order(loader, stable);
    Active active;
    CHECK(loader.subscribe(&stable, BSX_EVENT_STAT_CHANGE, blocking, &active) == BSX_OK);
    uint64_t hotkey = 0;
    CHECK(loader.register_hotkey(&stable, 0x74, 0, blocking, &active, "drain", &hotkey) == BSX_OK);
    std::thread blocked1([&] { loader.send(BSX_EVENT_STAT_CHANGE, nullptr); });
    std::thread blocked2([&] { loader.send(BSX_EVENT_STAT_CHANGE, nullptr); });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (active.entered < 2 && std::chrono::steady_clock::now() < deadline) std::this_thread::yield();
    CHECK(active.entered == 2); // distinct senders may overlap, so drain must wait for both
    // Hold the state of one callback inside unsubscribe while both external
    // removers drain. They must wait until the callback itself returns.
    stable.unsubscribing = 1;
    std::atomic<unsigned> removing{0}, removed{0};
    bsx_result removal = BSX_E_ARGS, hotkey_removal = BSX_E_ARGS;
    std::thread remover([&] {
        ++removing;
        removal = loader.unsubscribe(&stable, BSX_EVENT_STAT_CHANGE, blocking);
        ++removed;
    });
    std::thread hotkey_remover([&] {
        ++removing;
        hotkey_removal = loader.remove_hotkey(&stable, hotkey);
        ++removed;
    });
    while (removing < 2) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(!removed);
    active.release = 1;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(!removed);
    stable.unsubscribing = 0;
    active.release = 3;
    blocked1.join(); blocked2.join(); remover.join(); hotkey_remover.join();
    CHECK(removal == BSX_OK && hotkey_removal == BSX_OK && active.finished == 2);
    Recursive recursion{loader, &stable};
    CHECK(loader.subscribe(&stable, BSX_EVENT_STAT_CHANGE, recursive, &recursion) == BSX_OK);
    loader.send(BSX_EVENT_STAT_CHANGE, nullptr);
    loader.send(BSX_EVENT_STAT_CHANGE, nullptr);
    CHECK(recursion.calls == 2 && recursion.result == BSX_OK);
    if (!failures) std::printf("BSX dispatch passed: 20000 hot sends + %u concurrent sends, 5000 subscribe/unsubscribe pairs, zero dispatch allocations/late calls\n", sent.load());
    return failures ? 1 : 0;
}
