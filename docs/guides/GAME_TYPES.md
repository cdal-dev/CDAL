# Game classes with named fields

CDAL has classes such as `Actor`, `StatEntry` and `InventoryItem` with named, typed fields. In C++ you write `actor.key()`, and in a BSX Lua script `actor:read("key")`, instead of adding an offset to an address.

Each field asks CDAL for its offset on the game build that is running. When a patch moves a field, the CDAL database changes and your mod doesn't have to be built again.

[Every class and field](../reference/game_types.md), with the IDs each one needs.

## In C++

1. Include `cdal/game.hpp`. It needs C++17 and nothing else, and works with every `cdal.dll` your mod already supports.
2. Name every ID the feature reads in its `require()`, as you always do. The comment above each accessor gives the names. Enrollment and the port check read your `require()`, not the accessors.
3. Check the result before you use it.

```cpp
#include <cdal/game.hpp>

namespace ids = cdal::ids;
namespace game = cdal::game;

cdal::Feature health{"My Mod", "Show health"};

bool start() {
    return health.require({ids::WorldSystem::sInstance, ids::WorldSystem::ActorManager,
                           ids::ClientActorManager::ControlledActor, ids::Actor::Components,
                           ids::ActorComponents::Status, ids::pa::ClientStatusActorComponent::vftable,
                           ids::CommonStatusActorComponent::StatContainer, ids::StatusComponent::StatEntries,
                           ids::StatEntry::Stride, ids::StatEntry::Current});
}

// On the game's thread, in a hook or a BSX FRAME event.
void show(std::size_t stat_index) {
    const auto actor = game::WorldSystem::instance().actor_manager().controlled_actor();
    const auto status = actor.components().status();
    if (status.vtable() != cdal::address(ids::pa::ClientStatusActorComponent::vftable)) return;
    if (const auto hp = status.stat_container().stat_entry(stat_index).current().get())
        draw(*hp / 1000.0);
}
```

### What you get back

| Accessor | Gives | When something is missing |
|---|---|---|
| A plain value, such as `actor.key()` | `Field<T>`: `get()`, `value_or(x)`, `set(x)`, `ptr()` | An empty field. `get()` gives nothing and `set()` returns false. |
| A pointer to another object, such as `actor.components()` | That class, or a plain `Object` for a class that has no fields here | A null object. Every accessor of a null object is empty too, so you can write a chain and check the end. |
| An array of pointers, such as `holder.buckets()` | `PointerArray<C>`, for a range `for` or `[i]` | An empty array. Single entries can be null. |
| A list of records, such as `stats.stat_entry(i)` | Record `i` | A null object when the list is missing. The index is not checked, because CDAL doesn't know the length. |
| `Class::instance()` | The game's one object of that class | A null object, for example before the world exists. |

"Missing" means that a pointer on the way is null, that you called it before `cdal::init()`, or that this game build has no value for the ID.

## In BSX Lua

`game.object` needs `"lua_api": 10`. It only reads, so a script needs no approval for it.

```lua
-- script.json: "lua_api": 10, "needs_ids": ["WorldSystem::sInstance", "WorldSystem::ActorManager",
--   "ClientActorManager::ControlledActor", "Actor::Components", "ActorComponents::Status",
--   "pa::ClientStatusActorComponent::vftable", "CommonStatusActorComponent::DeadFlag"]
bsx.every(1000, function()
    local world = game.object("WorldSystem")
    if not world then return end
    local dead, why = world:read("actor_manager.controlled_actor.components.status.dead_flag")
    if dead == nil then bsx.log(why) elseif dead ~= 0 then bsx.log("dead") end
end)
```

| Call | Gives |
|---|---|
| `game.object(class)` | The game's one object of that class, such as `"WorldSystem"` |
| `game.object(class, address)` | The object at an address you have, for example `game.object("Actor", game.player())` |
| `o:read("field")`, `o:read("a.b.c")` | A value or another object. Dots follow several fields. |
| `o:count("list")`, `o:at("list", i)` | The length of a list, and its entry `i`. The first is 0. |
| `for i, entry in o:each("list") do` | Every entry of a list of pointers. Null ones are skipped. |
| `o.address`, `o.class` | The address, for `mem`, and the class name |

Every call gives `nil` and a reason when something is missing, except `each`, which then has no entries. If you forgot IDs in `needs_ids`, the reason names all of them. The class of an actor component is checked for you. Unsigned 64-bit values come back as decimal text, like `mem.read_u64`, and vectors as `{x, y, z}`.

## What it doesn't do

- **It doesn't check that a pointer still points to a living object.** Actors and items go away at any time. Get the pointer again each frame, on the game's thread, and keep the key instead of the pointer.
- **It takes no lock.** The comment on a class says when the game uses one.
- **It doesn't check the class of an actor component.** Actors of another kind can have a different component in the same place. In C++, compare `vtable()` with the ID the comment names, as in the example.
- **`set()` in C++ only writes memory.** The game may calculate the value again or keep a second copy. Use the game's own functions for stats and items.

For the player's position, health and server commands without any of this, use [`BSX.World/1`](BSX_INTEGRATION.md) in C++ and the [`game` helpers](../../bsx/lua/README.md) in Lua.

## Which classes there are

The set is small on purpose: the world, actors and their components, health and other stats, the transform, the camera, and items. A field is only there when CDAL has an [offset ID](../reference/ids.md) for it. If you need another one, [request the ID](REQUEST_IDS.md) and say which class it belongs to.

Class and field names can still change before CDAL 1.0, as ID names can.

Maintainers: [add a class or a field](../maintainers/MAINTAINING.md#adding-a-game-class-or-a-field).
