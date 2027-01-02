# BSX Lua action timing and visual abilities

This experimental Lua API 10 feature requires BSX Lua `0.8.0` (CDAL `0.10.0`) or newer. Earlier hosts through `0.7.2` accept manifests through API 9. Existing scripts keep their behavior until they opt in. The bundled scripts ([Action Inspector](../../bsx/lua/examples/action_inspector), [Arc Beacon](../../bsx/lua/examples/arc_beacon) and [Attack Warning](../../bsx/lua/examples/attack_warning)) are experimental API 10 reference testbeds for verifying these host primitives, not finished showcase mods.

## Reference examples (experimental)

1. Enable Live Game Reads (`[Lua] SnapshotProvider=1`). Copy [Action Inspector](../../bsx/lua/examples/action_inspector) into `BSX/scripts/` and enter a world. Compare the two layers in `BSX/bsx.log` while starting, chaining and interrupting an attack. Skill keys appear on a separate line only for attributed hit observations with a known skill. Hit observations need CombatEvents. This script needs no Changes approval.
2. Copy the full [Arc Beacon](../../bsx/lua/examples/arc_beacon) folder including `impact.lua`. Enable Keys and approve Changes. Face open space and tap **O**. After a quarter second, listen for a launch sound and look for a bolt leaving the right hand. It bursts on contact or at the range limit. Try again with a hostile moving in front of you within 24 metres. Tap again during charge or flight to cancel. A successful launch starts a 1.5 second cooldown.
3. Copy [Attack Warning](../../bsx/lua/examples/attack_warning) and approve Changes. Let an enemy attack you. A red light should appear over it as the attack starts and go out when the attack ends. `BSX/bsx.log` names each attack and counts the enemies around you. Without approval only the log lines remain. This script needs a BSX Lua newer than `0.9.0`.

To change the button, set `Hotkey` in [Arc Beacon's settings.ini](../../bsx/lua/examples/arc_beacon/settings.ini) to a free button such as `mouse4`, `mouse5` or `mouse3` (scroll-wheel click) and reload the script. Changing this setting keeps the script approval. BSX observes input, so the game can also act on a bound button.

Arc Beacon uses the game's loaded lightning particles for the hand, flight and impact. Availability varies with the scene. The overlay supplies controls and messages. No custom particles or sound files are required.

### Arc Beacon testbed controls

Open **BSX Overlay → Mods → Arc Beacon**. Changes apply on the next cast. Use **Save INI** to keep them.

- **Damage and knockback** is off by default. Set either damage slider to zero to disable that part. A zero radius disables splash.
- **Direct hit recoil** (`Knockback`) controls the brief upper-body reaction at contact. **Finishing push** (`FinishingPush`, default 65) requests a dynamic ragdoll and a shove at the chest when the matching server result shows HP fell to zero. Set either slider to zero to disable that reaction. The two impulses together are capped at 100. Splash finishes push outward from the burst at 55% strength.
- **Game sound effects** plays an electric shot and requests the game's thunder explosion (`sfx_expl_thunder`) at the burst. A new accepted impact stops the previous one from this script. If needed, BSX requests the game sound bank. Arc Beacon tries two other thunder impacts on failure. **Alternate lightning effects** prefers a second projectile and burst when available. Gameplay Changes (`[Lua] ServerCommands=1`) is required for game audio and combat changes. No Native approval is required.
- **Flight** controls speed, range, aim assist, tracking and actor contact radius. Set aim assist to zero for manual shots. Homing follows one eligible actor. If the actor is lost, the flight stops. Manual shots can still meet an enemy along the way.
- A burst can affect the direct actor once and up to eight other eligible enemies within the radius, including at the range limit. Each is checked again for hostility, distance and line of sight. A cancelled or interrupted flight has no burst. The player and known allies are excluded.

HP and impulse requests can affect a save. Test a moving enemy and then two enemies close together. Watch for steering, an impact burst, HP change and a reaction. For a final hit, use a fresh enemy. Compare the health bar and the death event. Enemies already stuck at zero server HP from an earlier test may still appear alive. Each observation can also reflect other combat.

Check `BSX/bsx.log` for `Visual requested`, `Native flight sample`, `Game sound` and `Native burst`. The resource paths and sound names help identify what actually loaded. A Wwise playing ID cannot establish audibility. If the shot flies straight, check faction, aggro, aim and range.

Compare `Server direct` or `Server splash` with `Finishing push`, `Observed HP` and `Death event`. Check `pass=requested` for a status update requested when the server takes the command or `pass=periodic` for the timer fallback. `wait_ms` measures the time from queuing damage to calling the HP routine. The time after `at` includes the wait for Lua to read the result. A fall request lasts up to six seconds to cover a delayed death animation. The game still decides when and whether the enemy dies. Arc Beacon checks for a death event for up to eight seconds after a hit that depleted HP. It never uses that event to push the same body again. Direct hits also sample client HP after about 0.22 and 1 second.

For offline testing, run `bsx-lua-run examples/action_inspector --mock-world --fast --seconds 1` from `bsx/lua/`. The runner simulates transitions on two layers. For `examples/attack_warning`, leave out `--fast` and use `--seconds 3`: it uses timers, which run on real time. In-game timing, actual hand alignment, effect availability and collision coverage still need checking.

## Play a game sound

For a one-shot effect with a known bank, enable Changes and ServerCommands. During gameplay, call `local id, detail = game.audio.post_banked("sfx_expl_thunder", "sfx_expl_thunder")`. Use lowercase `sfx_` names of up to 127 letters, digits and underscores. For a delayed weather thunderclap, use `game.audio.post_banked("env_oneshot_thunder_2d_common", "env_oneshot_thunder_2d")`. This does not change the weather. Omit the file extension. Leave the bank in the game installation.

BSX tries the resident event first. If Wwise returns zero and the event appears absent, BSX requests the bank and retries once. The first request may take longer. A playing ID means Wwise accepted the event. On failure check `detail` for the bank status or reason. BSX keeps up to eight bank slots across scripts per world, delays failed loads for 15 seconds and releases its own references on reset. Use `game.audio.stop(id)` only for your own valid playing IDs.

## Request player damage

Use the `snapshots`, `combat` and `server_commands` bundles on an approved Changes script with Live Game Reads and Gameplay Changes enabled. Use a fresh hostile target with clear sight. Repeat those checks for each splash target. Submit one request per eligible actor.

- `game.combat.damage_actor(actor_key, hp, source_key)` takes a distinct target, a positive whole number of HP up to 100000 and the key of the character being played (for example `shot.source_key`). Success returns a ticket for this script load. On refusal it returns `nil, reason`. The queue checks both actors again, caps the request at remaining stored HP and leaves the outcome to the game.
- `game.combat.damage_result(ticket)` returns a table with `actor_key` and `state`. Poll `pending` on later frames. BSX first requests a status update for this target without advancing the regeneration clock. If that path is unavailable or cannot claim a record, the next periodic update can take the request. If no eligible update arrives within 1.5 seconds, `no_scope` means the request expired without touching HP. `applied` means stored HP decreased. `rejected` means it did not decrease. `stale`, `unavailable` and `fault` do not establish the outcome. Log `fault_stage` when available. HP may already have changed. Read `before_hp`, `after_hp` in displayed HP and `dead_flag` when present. A missing or expired ticket returns `nil, reason`. Never automatically retry a fault or timeout.
- To display outgoing damage, use `bsx.on("combat_damage", fn)` as in [Combat Meter](../../bsx/lua/cookbook/dps_meter). Each confirmed direct or splash loss that rounds to at least 1 HP can produce one event. `amount` is the rounded loss, so a 25 HP spell against an enemy with 5 HP left reports 5. `raw_delta` is the measured change in thousandths. When triggering spells from damage, return early for `e.is_ability` to avoid a loop. A receipt can still arrive if the event queue dropped a notification.
- This call supplies an attacker for the HP change. It cannot guarantee a native skill hit, death, loot, or kill credit. Observe `death` separately. `game.stats.add_actor` can finish a target too, but names no attacker, so the game doesn't credit that kill to the player.

## Choose a trigger

Declare `"lua_api": 10` and `"uses": ["snapshots"]` for actions, targeting and visual shots. Call these helpers from game-thread callbacks in a ready world. A refused read returns `nil, reason`.

- `game.combat.action(layer)` reads layer 0 by default or layer 1 of the controlled actor. That is [Kliff, also while Damiane or Oongka is played](../../bsx/lua/README.md#kliff-damiane-and-oongka). A third argument reads [another actor](#see-an-enemy-attack-coming). It copies `actor_key`, `layer`, `elapsed`, `duration`, `progress` (0 to 1), `attack` and `recovery`. Attack means the clip contains an attack tag. Recovery indicates a matching tag window at this sample. The layer numbers have no guaranteed body-part mapping.
- `game.combat.action(0, true)` also returns `windows`, up to 64 copied records with `tag`, `start_time`, `end_time` and `active`. Compare these values to `elapsed` on the same layer. The existing animation classifier groups `0x0C`, `0x0D`, `0x13` and `0x14` as attack tags. Its recovery test uses `0x0A`, `0x0C`, `0x0D`, `0x0F` and `0x10`. Treat raw tags as experimental observations.
- `game.combat.watch_actions(layer, fn)` calls `fn(phase, sample)` on observed transitions of Kliff's actions. `enter` and `exit` follow the attack flag, `restart` means that another attack clip followed directly (the time moved backwards, or the clip has another length) and `recovery` means the window opened. Each frame emits at most one phase in that order. The first valid sample after a gap, actor change, script pause or world change establishes a baseline. Use the returned handle's `:off()` to unsubscribe. Registration follows `bsx.on` limits.
- A sample can miss short windows. It cannot identify a skill, an exact release, a successful cancel or a landed hit. Keep `hit`, `attack_hit` and `combat_damage` separate and check each event's own attribution.
- Add `"inventory"` and `"definitions"` to `uses` for `game.equipment.has_item(item_key, slot_tag)`. Pass the positive serialized definition key from `game.item_info(row).key`. Omit the slot tag to check all equipped slots. A completed check returns true or false. A required row that has not loaded returns nil and a reason. Check for explicit true before starting or releasing an equipment-bound ability.

## See an enemy attack coming

These two need a BSX Lua newer than `0.9.0`. Check `if game.combat.watch_attacks then` first.

```lua
game.combat.watch_attacks(function(phase, attack)
    if phase == "enter" then bsx.log("Attack from "..attack.actor_key) end
end, {radius=12})
```

- `game.combat.watch_attacks(fn, options)` follows the attack animations of the closest enemies around the player. `enter` means an attack animation started, `restart` that the next one followed directly, `recovery` that its dangerous part is over and `exit` that the animation ended. Every `enter` gets one `exit`, also when the enemy dies or walks away. A world change or a script pause drops them without a call, so clean up in `world_ready` too if you keep something per enemy. With `[Lua] SnapshotProvider=0` nothing can be seen, and the call returns `nil` and the reason.
- The sample has the fields of `game.combat.action`, plus `x`, `y`, `z` and `distance` from the player. On `exit`, `ended` is `"done"`, `"gone"` or `"unreadable"`.
- Options: `radius` (1 to 60 metres, default 15), `limit` (1 to 16 enemies, default 8), `layer` (0 or 1), `hostile` and `use_aggro` as in [targeting](#select-a-target), and `interval` (seconds between reads, default 0.03).
- For one actor, call `game.combat.action(layer, include_windows, actor)` with a key or an actor table from `game.actors()`. An actor outside the snapshot returns `nil, "actor not in the actor snapshot"`.
- `recovery` comes at the end of the last window with the tag `0x13`, `0x14` or `0x1F` (the game's names: AttackApproach, EvadeAttackApproach and CheckWeaponTrajectory), or in one of the player's cancel windows. Read the windows with `game.combat.action(layer, true, attack.actor_key)` on `enter` to know when a blow can land, and compare them with `elapsed`: clip time doesn't run at the speed of real time.
- **Sword attacks of human enemies and a wolf's bites are seen, thrown rocks are not.** The animation of a throw carries no tag at all, so nothing here tells it from standing or walking. Bosses are not checked yet. An attack that starts does not have to hit.
- Quick attacks can leave no time to react. A wolf's bite takes 0.67 seconds, and in more than half of them `enter` came when 0.40 of those were over.
- Many bandits are neutral to the player by faction until they attack. Pass `use_aggro=true` to see them.

## Select a target

```lua
local target, reason = game.targeting.acquire{
    max_distance=24, max_age_ms=150, require_lock=true
}
if not target then bsx.log(reason) return end
bsx.log("Selected actor "..target.key)
```

By default the helper skips same-faction actors and normal actors without a usable faction before checking the nearest 16 candidates from `game.actors(256)`, breaking distance ties by key. It requires a living player and another living normal or child actor with finite positions. An enemy that just took its killing blow (`dying` in `game.actors()`) no longer counts as living, although `dead` follows seconds later. The default range is 35 metres (0.01 to 500). Both the actor snapshot and any required target observation must be at most 250 ms old by default (0 to 500). API 10 adds `age_ms` to `game.actors()`.

- Set `actor_key` to restrict the search to one actor. `require_lock=true` requires a recent matching `game.world.target()` observation. The engine can change targets between samples. A failed restriction ends the search.
- With `hostile=true` (default), a shared known faction is excluded. Normal actors require agreement 0, 1 or 2. Set `use_aggro=true` to also consider a neutral or unknown normal actor that `game.actors.has_aggro` says is after the player: it targets the player right now or has the player on its aggro list. That can last: a bandit still targeted a player who was 144 metres away for 21 seconds, so set your own `max_distance`. In BSX Lua `0.9.0` that check only knew the lists, which the game leaves empty for many enemies. Known allies remain excluded. So are neutral or unknown creatures that the game's own table marks as no fighters (`battle_order_type` 3 in `game.actors()`): pigeons, insects, small animals and deer can target the player without being able to fight. Snakes carry that mark too, and a few tame animals don't. On a game build without a value for it, only insects are left out. Child actors require observed aggro towards the player.
- Set `aim_angle` to a half-angle from 0 to 90 degrees around forward aim to rank the candidates by alignment, then distance. Zero disables automatic selection. An omitted angle keeps nearest-first selection.
- With `line_of_sight=true` (default), a segment one metre above both positions must be clear or hit the candidate. A refused ray ends the query. Disable these filters only for uses that allow friendly or obscured targets.
- Results contain `key`, `source_key`, `x,y,z`, `distance`, `sequence` and `age_ms`. Reacquire by key before applying any separate effect. Never substitute player coordinates for a missing target.

### Everyone near a point

`game.targeting.around{x=x, y=y, z=z, radius=6}` lists the living enemies near any point, closest first: an impact, a trap, a companion. Leave out `x`, `y` and `z` to search around the player. It needs a BSX Lua newer than `0.9.0`.

- Each entry has `key`, `x`, `y`, `z`, `distance` from the point, `kind`, `character_name` and `faction`. The list has `source_key` (the player), `sequence`, `age_ms` and `truncated`.
- An empty list means that nobody was found. `nil, reason` means that the search could not run.
- Options: `radius` (0.1 to 200 metres, default 10), `limit` (1 to 64, default 16), `hostile` (default true) and `use_aggro` as above, `line_of_sight` (default false here) and `max_age_ms`.
- `truncated` is true when `limit` was reached, or after 64 hostility checks or 32 rays. Allies and harmless animals without a faction use up none of them. The actor snapshot holds the 256 actors closest to the player, so a point far away can miss some.

## Charge, release or channel

```lua
local cast = assert(game.abilities.new{charge_time=0.25, cooldown=1.5})
-- Call cast:begin() once from your trigger. While charging, call this on FRAME.
local function try_release()
    local accepted, why = cast:release(function(elapsed)
        local target, reason = game.targeting.acquire{max_distance=24}
        if not target then return nil, reason end
        bsx.log("Ready for actor "..target.key)
        return true
    end)
    if accepted == nil then bsx.log(why) end
    return accepted  -- false while waiting, true once accepted, nil on refusal
end
```

Timing uses monotonic real seconds. Set `max_duration` (0.01 to 300, default 30) above `charge_time` (default 0). A channel uses `channel_interval` (at least 0.016, at most the duration) and `:tick(request)` instead of `:release(request)`. Each poll performs at most one request. A channel never catches up missed ticks. Call `:cancel()` when the trigger ends.

Only a callback returning **true** starts or extends the cooldown (0 to 3600, default 0). Exceptions and refusals terminate the cast. Check both the protected call and the actual result if using `pcall`. A queued change may still fail later. The controller never spends resources or rolls back a callback's side effects. Cancellation and script pause invalidate an active cast and keep earned cooldowns. Changing worlds clears both. Track player identity and equipment in your own request if the ability depends on them.

## Light a spell

`game.lights` gives a script its own point lights, which fade and end by themselves. They need Changes approval and a BSX Lua newer than `0.9.0`. The three Photo Studio lights (`game.photo.set_light`) are shared by all scripts, so leave those to photo tools.

```lua
local light, why = game.lights.spawn{x=x, y=y+1, z=z, r=120, g=170, b=255,
                                     intensity=25, range=8, duration=0.6, fade_out=0.4}
if not light then bsx.log(why) end
```

- `spawn` needs `x`, `y` and `z`. Optional: `r`, `g`, `b` (0 to 255, default white), `intensity` (0 to 150, default 12), `range` (0.5 to 50 metres, default 10), `softness` (0.01 to 3, default 0.35), `duration` (0.05 to 300 seconds, default 1), `fade_in` (default 0) and `fade_out` (default 0.25, or half of a shorter duration). Both fades are part of the duration. A misspelled option is refused.
- To let a light follow something, call `light:set{x=x, y=y, z=z}` on `frame`. `set` also takes the color, `intensity`, `range` and `softness`, and leaves the rest as it is.
- `light:stop(fade)` ends it early, `light:alive()` tells whether it is still on and `game.lights.stop_all(fade)` ends all lights of this script.
- A script can have 8 lights at a time, all scripts together 24. Each one costs drawing time, so keep `range` and `duration` small. In daylight a light is hard to see, so try it at night first.
- Lights also end when the script stops or is paused and when the world changes. `game.lights.available()` is false on a game build where BSX can't add lights.

## Move a visual

`game.projectiles.launch_vfx{path=path, socket=name, speed=30}` requires Changes approval. It supports the same `actor_key`, `require_lock`, `max_distance` and `max_age_ms` restrictions. Actor selection always requires hostility and visibility. The socket must match. Speed is 1 to 250 metres per second. The straight path to the sampled position plus one metre must fit the range and take at most ten seconds.

By default an empty search refuses the launch. Set `fallback_forward=true` to send a visual from the socket along the camera heading for up to `max_distance` instead. A downward camera angle gives level flight at socket height. Upward aim is preserved. If the camera provides no usable direction, the helper uses the controlled actor's heading. This requires a fresh snapshot and a living player. A failed visibility query, missing direction, `actor_key` or `require_lock=true` prevents fallback. A forward visual has `shot.target_key == 0` and `shot.fallback_reason` explains the empty search. It follows the same collision and lifetime checks.

Pass `use_aggro` and `aim_angle` as for selection. Set `hit_radius` (0.05 to 2 metres) to test the travelled segment against spheres centred a metre above living hostile actor positions. The native ray takes priority. Set `homing=true` to follow the original actor, using a default radius of 0.8 metres. The travel budget is then the full range at the chosen speed, limited to ten seconds. These options require fresh actor snapshots and the same `shot.source_key`. Actor spheres approximate contact and cannot establish the game's hitboxes.

Poll `shot:step()` every FRAME. Pending preparation has a 250 ms limit. Once flying, each step checks the travelled segment. A gap over 250 ms, effect loss, a refused operation or a changed session closes the shot with `nil, reason`. A native lifetime limit also bounds abandoned visuals. Call `shot:cancel()` to stop only this effect.

| Result | Meaning |
|---|---|
| `"pending"`, `"flying"` | Poll again next frame. |
| `"contact", hit` | Read the segment's actual `hit.actor_key` and coordinates. Zero means no identified actor. The intended `shot.target_key` can differ. |
| `"proximity", point` | The segment crossed an estimated actor sphere. Recheck `point.actor_key` before applying any changes. |
| `"miss", point` | The endpoint was reached without a collision. Use `point.x,y,z` for a burst. The key is zero. |

This helper moves a client effect. It creates no native projectile, authorizes no damage and does not guarantee visibility on screen. See the [API types](../../bsx/lua/types/bsx.lua) and [combat research](../research/COMBAT_MAPPING.md) for the observation limits.
