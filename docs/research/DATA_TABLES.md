# Reading a row of a game data table

The game keeps its definitions in tables: `ItemInfo` for items, `CharacterInfo` for characters, `MissionInfo` for missions, and so on. A row is one item or one mission. With three kinds of ID a mod can read a field of a row without knowing how the table is laid out:

| Kind of ID | Example | What it gives |
|---|---|---|
| The table's pointer | `MissionInfoManager::sInstance` (4265) | An address that holds the pointer to the table; null until the game has loaded it |
| The row lookup | `MissionInfo::Lookup` (6693) | The row for a row number |
| A field | `MissionInfo::LimitTime` | The byte offset of the field in the row |

**Checked** means offline, in the code of 1.0.0.3999, 1.0.0.4014 and 1.0.0.4090. Each field is read from the game's own loader and from a second place that uses it. Nothing on this page was run in game.

## Example

```cpp
#include <cdal/cdal.hpp>
#include <cdal/functions.hpp>
#include <cdal/ids.hpp>
#include <cstring>

namespace ids = cdal::ids;

// after require({ids::MissionInfoManager::sInstance, ids::MissionInfo::Lookup, ids::MissionInfo::LimitTime}):
int mission_time_limit(std::uint16_t row_number) {
    static const cdal::Relocation<cdal::function_t<ids::MissionInfo::Lookup>> lookup{ids::MissionInfo::Lookup};
    static const auto limit_time = *cdal::value(ids::MissionInfo::LimitTime);

    void* table = *cdal::ptr<void**>(ids::MissionInfoManager::sInstance);
    if (!table || row_number == 0xFFFF) return -1;           // 0xFFFF means "no row"
    const auto* row = static_cast<const std::uint8_t*>(lookup(table, row_number));
    if (!row) return -1;
    std::int16_t seconds = 0;
    std::memcpy(&seconds, row + limit_time, sizeof seconds);
    return seconds;
}
```

## Rules

1. **Look the row up each time.** The game loads rows when they are first asked for and unloads those it hasn't used for a while. A kept pointer can point at freed memory.
2. **A row number is not a key.** Fields such as `MissionInfo::ParentQuest` hold row numbers, and row numbers move when the game or a mod adds rows. What stays the same is the key in the row: for items and stats that is `DefinitionRow::Key` (452).
3. **Read, don't write.** Every part of the game that uses the table shares the row.
4. **The lookup takes a lock.** Which threads may call it is not established. Call it where the game itself does, or from a hook on a function that already works with that table.
5. **Take the pointer and the type from the ID's description.** It names the table's pointer (`sInstance` or `sTable`), the size of the field and what a value of "none" looks like. The meaning is taken from the game's own field name.

## Finding what there is

- `cdal-studio ids MissionInfo` lists the lookup and every field that has an ID. [ids.md](../reference/ids.md) has the same.
- `python -m cdal_tools fields <exe> <word>` lists every field the tool can read out of the game, also those without an ID yet. [Request one](../guides/REQUEST_IDS.md) when your mod needs it.
- In BSX Lua, list the IDs in `needs_ids` and use `cdal.address` and `cdal.value`. Calling a lookup needs the native tier. The names of items, stats and characters have their own functions ([BSX Lua guide](../../bsx/lua/README.md)).
