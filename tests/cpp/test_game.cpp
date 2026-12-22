// cdal/game.hpp against a made-up database: accessors take their offsets from it, and everything missing is empty.
// First as a mod would include it, with windows.h and its min and max macros around.
#ifdef _WIN32
#include <windows.h>
#endif
#include <cdal/game.hpp>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <type_traits>
#include <vector>

namespace game = cdal::game;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); \
            ++failures; \
        } \
    } while (false)

// A block of memory that stands in for one game object.
struct Block {
    alignas(8) unsigned char bytes[0x200]{};
    template <class T>
    void put(std::size_t at, T v) {
        std::memcpy(bytes + at, &v, sizeof v);
    }
};

static_assert(std::is_same_v<decltype(game::Actor().key()), game::Field<std::uint32_t>>);
static_assert(std::is_same_v<decltype(game::StatEntry().current()), game::Field<std::int64_t>>);
static_assert(std::is_base_of_v<game::CommonTransformSyncActorComponent, game::ClientTransformSyncActorComponent>);

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::filesystem::path dir = argv[1];
    std::ifstream f(dir / "fixture.exe", std::ios::binary);
    std::vector<unsigned char> img{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};

    Block actor, components, status, container, entries, world, manager;
    const game::Actor a(actor.bytes);

    // Before cdal::init() nothing has an offset. That isn't remembered.
    CHECK(!a.key() && !a.key().get() && a.key().value_or(7) == 7 && !a.components());
    CHECK(!game::WorldSystem::instance());

    cdal::Options opt;
    opt.directory = dir / "game";
    opt.module_base = img.data();
    opt.module_size = img.size();
    CHECK(cdal::init(opt));
    CHECK(cdal::build() == "fixture-1.0");

    actor.put(0x14, std::uint32_t{0x1234});
    actor.put(0x30, components.bytes);
    components.put(0x08, status.bytes);
    status.put(0x10, container.bytes);
    container.put(0x18, entries.bytes);
    entries.put(0x20, std::int64_t{2500});
    entries.put(0x40 + 0x20, std::int64_t{-7});

    CHECK(a && a.ptr() == actor.bytes && a == game::Actor(actor.bytes) && a != game::Actor());
    CHECK(a.key().get() == 0x1234u);
    CHECK(a.key().set(99) && a.key().value_or(0) == 99);
    const auto stats = a.components().status().stat_container();
    CHECK(stats.ptr() == container.bytes);
    CHECK(stats.stat_entry(0).current().get() == 2500);
    CHECK(stats.stat_entry(1).current().get() == -7);
    CHECK(game::StatEntry::stride() == 0x40);
    CHECK(a.vtable() == 0);

    // No value for the ID on this build, a null pointer on the way, and no object at all.
    CHECK(!a.control_token() && !a.control_token().set(1));
    CHECK(!stats.stat_entry(0).maximum());
    CHECK(game::InventoryItem::stride() == 0);
    CHECK(!a.components().transform_sync().transform_snapshot());
    components.put(0x08, static_cast<void*>(nullptr));
    CHECK(!a.components().status().stat_container().stat_entry(3).current());
    CHECK(!game::Actor().components().status().dead_flag());

    // The global holds a pointer to the object.
    img.at(0x2F00) = 0;
    CHECK(!game::WorldSystem::instance());
    const void* w = world.bytes;
    std::memcpy(img.data() + 0x2F00, &w, sizeof w);
    world.put(0x38, manager.bytes);
    manager.put(0x28, actor.bytes);
    CHECK(game::WorldSystem::instance().actor_manager().controlled_actor() == a);

    // An array of pointers: null entries stay, and nothing is read past the end.
    Block holder, bag0, bag2;
    void* const bags[] = {bag0.bytes, nullptr, bag2.bytes};
    bag2.put(0x0, std::uint16_t{12});
    holder.put(0x08, static_cast<const void*>(bags));
    holder.put(0x10, std::uint32_t{3});
    const auto buckets = game::InventoryHolder(holder.bytes).buckets();
    CHECK(buckets.size() == 3 && !buckets.empty() && !buckets[1] && !buckets[3]);
    CHECK(buckets[2].tag().get() == std::uint16_t{12});  // offset 0 is an offset like any other
    std::size_t seen = 0, bags_found = 0;
    for (const auto bag : buckets) {
        ++seen;
        bags_found += bag ? 1u : 0u;
    }
    CHECK(seen == 3 && bags_found == 2);
    holder.put(0x08, static_cast<const void*>(nullptr));
    CHECK(game::InventoryHolder(holder.bytes).buckets().empty());
    CHECK(game::InventoryHolder().buckets().empty());
    for (const auto bag : game::InventoryHolder().buckets()) seen += bag ? 100u : 10u;
    CHECK(seen == 3);

    // A part of an object, a base class, and a field of three floats.
    Block sync;
    sync.put(0x08, actor.bytes);
    const game::ClientTransformSyncActorComponent t(sync.bytes);
    CHECK(t.owner() == a);
    CHECK(t.transform_snapshot().ptr() == sync.bytes + 0x18);
    CHECK(t.transform_snapshot().relative_frame().ptr() == sync.bytes + 0x28);
    Block view;
    view.put(0x24, game::Vec3{1.0f, 2.0f, 3.0f});
    const auto p = game::ViewRenderer(view.bytes).camera_position().get();
    CHECK(p && p->x == 1.0f && p->y == 2.0f && p->z == 3.0f);

    if (!failures) std::puts("game type tests passed");
    return failures ? 1 : 0;
}
