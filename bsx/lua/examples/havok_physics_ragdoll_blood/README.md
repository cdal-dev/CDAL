# Havok Physics, Ragdoll & Blood Control

Flagship BSX Lua API 9 showcase mod (`havok_physics_ragdoll_blood`) providing a 6-tab BSX Overlay workbench for live Havok physics, destructible ruins, active ragdoll motors and collisions, blood and gore tuning, combat death/animation control, test-arena actor spawning, and shareable JSON profiles.

## Tabs & Features

1. **Blood & Gore** (`ui_blood.lua`, open BSX Overlay with `F10` by default):
   - Master **Enable Havok Physics, Ragdoll & Blood Control** switch (disabling, pausing, or unloading clears spawned blood/spatter and restores blood, physics, ragdolls, and pacify state back to vanilla).
   - **Body Blood & Wounds**: decal lifetime, fade speed, max body decals (`6..32`, up to 24 simultaneous GPU slots), **Wounds Per Hit (`1..5`)**, **Player Attacker Spatter** (close-range enemy blood spatter onto Kliff with intensity, duration `15..300s`, and **Clean Player Blood** button), and `Player-Only` / `NPC-Only` filters.
   - **Ground Pools, Wall Splatters & Corpse Bleeding**: **Unlimited Blood Pools** (bypasses the vanilla 5-pool eviction cap), **Spawn Blood on Hits & Kills** (raycast-snapped floor pools and directional wall splatters), **Spawned Blood Size (`0.15..2.5`)**, **Corpse Bleed-Out Pools** under settled corpses, smoke-free **Arterial Spray Bursts**, **Bloody Footprints**, **Max Spawned Pools (`32..256`)**, **Clear Spawned Blood** button, plus pool/splatter size and lifetime, droplet count, spray velocity, gravity, simulation speed, opacity, and all-surface projection.
   - **Weapon Blood & Dripping**: **Weapon Blood Duration (`0.5..10.0x`)** and **Weapon Blood Opacity (`0.5..3.0x`)**.
   - **Blood Visuals & Crispness** (runtime, no `.paz` archive patching): **Blood Look Preset** (`Custom / Vanilla`, `Deep Arterial Crimson`, `Dark Coagulated`, `Fresh Glossy Gore`), **Crisp Blood Decals (No Coarse VRS)** to render native 1K/2K PBR normal and specular maps at full pixel rate, **Body Wound Scale**, **Body Stain Contrast**, **Body Edge Sharpness**, and **Blood Color Tint R / G / B**.
2. **Destruction & Havok Powers** (`ui_destruction.lua`):
   - Breakability and persistence: persistent ruins, full-physics Havok debris, one-hit prop destruction (preserving unbreakable static geometry), no small-debris culling, **Unlock Disabled Destructibles** (`OFF`, `Safe World Props (No Doors/Quest)`, `All Fractured (Sandbox)` with runtime fracture-geometry verification), prop damage multiplier, fragility (`0..10`), easy shatter, chain-reaction scaling, contact break sensitivity, lifetime/fade/distance scales, and piece cap (`100..500,000`).
   - Per-debris Havok material and dynamics: scatter force, mass (kg), density, restitution (bounciness), friction, per-chunk gravity, linear/angular damping, and linear/angular speed caps.
   - World Havok and powers: global world gravity, NPC capsule collision toggle, live **Physics Vortex** tornado, **Break Radius (12m)**, **Blast ALL Bodies (16m)**, **Anti-Grav Pulse (16m)**, and **Wake Nearby Physics (16m)**.
3. **Ragdoll Motors & Collisions** (`ui_ragdoll.lua`):
   - Quick ragdoll sub-presets (**Realistic Heavy**, **Cinematic Launch**, **Native Ragdolls**).
   - Joints, gravity, and momentum: instant free-fall deaths, never-freeze corpses, unclamped launch speed, per-ragdoll gravity and damping, death launch / impulse / horizontal / upward lift / velocity / transition blend scaling, corpse persistence (`10..600s`), and max dead bodies (`10..200`).
   - Active muscle motors: overall stiffness, joint spring `Tau`, damping, max torque force, and hierarchical pose-tracking gain.
   - Hit impulse mode (`Directional`, `Limb-Whip`, `Spin-Less`), directional/point bone-tree falloff, and **Head/Limb Whip Test**.
   - Collisions and human bowling: corpse piling, debris hitting ragdolls/NPCs, launched corpses hitting NPCs, and bowling trip speed threshold, plus direct player and nearest-NPC ragdoll/launch/blast test triggers.
4. **Combat, Deaths & Anim Control** (`ui_combat.lua`):
   - Realistic deaths and finishers: Frame-0 death ragdolls, Remove Kill Animations (pure Havok death physics), Bypass Downed Fatal Bleed-Out, kill slow-mo and camera cut suppression, hit-reaction reduction modes (`0..3`), duration and pushback scales, and finisher grab disabling.
   - Attack feel and hitstop: separate player and NPC hitstop scales, player attack/recovery speed, NPC hit-reaction speed, attack cancel window scale, and toggles to suppress combat camera lock and forced attack rotation.
   - Active-ragdoll living hit flinches (`upper_additive_pulse`, `upper_body_spring`, `lower_body_spring`, `limbs_spring`, full pulse/spring) and native `ProcessFall` living trips on heavy hits or sprint shoulder-checks (with AI stand-up recovery).
5. **Test Arena & Spawner** (`ui_arena.lua`):
   - Single-click direct **Go to Test Area** sky teleport with automatic streaming settle and **Return From Test Area** return-point memory (the sky platform sits at `Y=1300` in the developer test sublevel `cd_actiontestlevel`; if the floor is not loaded, the settle loop stops cleanly).
   - Actor spawner (`Passive` punching bag, `Hostile` enemy, or `Friendly` ally) with count/distance controls, quick-spawn buttons, cleanup controls, and global **Pacify All Nearby Enemies** toggle.
   - Destructible Prop & Structure Spawner: 5 curated real prefab categories (`Crates & Barrels`, `Towers & Structures`, `Fences & Barricades`, `Carts & Siege`, `Pots & Furniture`) plus a searchable `Live Game Catalog` browser (`game.world.list_destructible_props`), Prop Count/Scale/Distance sliders, `Remove Last Prop` / `Clear All Props`, and one-click structures (**Wooden Watchtower**, **Crate Pyramid**, **Explosive Barrels**, **Siege Catapult**, **Barricade Wall**).
6. **Profiles** (`ui_profiles.lua` + `profiles.lua`):
   - Global profile manager covering all 124 Blood, Destruction, World Havok, Ragdoll, Collision, and Combat settings across Tabs 1-4.
   - Seeds 8 built-in profiles into `data/profiles/` on first run (`Brutal Physical`, `1-Hit Demolition`, `Havok Chaos Zero-G`, `Euphoria Muscle`, `Heavy Realistic Ruins`, `Carnage + Ruins`, `Demolition Chaos`, `Realistic Physics (All)`). Every built-in default can be edited, renamed, duplicated, exported, or permanently deleted (deleted defaults stay deleted across restarts unless **Restore Defaults** is clicked).
   - **Auto-Load on Click** (enabled by default) immediately loads and applies any clicked profile across Tabs 1-4; turning it off lets you browse profiles and click **Load Selected** manually.
   - Live `Active: <Name> (saved|modified)` tracking with one-click **Save Changes** (in-place, preserving ID, list order, and Startup flag), **Revert Active**, **Save Over Selected**, **Create New**, editable **Profile Name** and **Notes**, **Set/Clear Startup** auto-load, **Refresh Built-ins**, and **Reset All Vanilla**.
   - Shareable JSON export and import: **Export File (.json)** (writes `data/exports/<slug>.json` and copies JSON to the clipboard), **Copy JSON**, **Import Clipboard**, and **Import Folder** (`data/imports/`). Strict schema validation clamps out-of-range values, ignores unknown keys, and accepts both `havok_physics_ragdoll_blood.profile.v1` and legacy `blood_physics_lab.profile.v1` JSON files.

## Installation & Approval

1. Copy the `havok_physics_ragdoll_blood` folder into `<game>\bin64\BSX\scripts\havok_physics_ragdoll_blood\`.
2. Approve the script because `script.json` sets `"changes": true`:
   - In BSX Overlay (`F10`), approve **Havok Physics, Ragdoll & Blood Control** on the Scripts tab, or
   - Run `python -m cdal_tools bsx-approve "<game>\bin64" havok_physics_ragdoll_blood --yes`.
3. Enable **Gameplay Changes** in the approval prompt or set `ServerCommands=1` under `[Lua]` in `BSX/plugins/BSX.Lua.dll.ini`. This is required to apply profiles and change gameplay on every tab. Load a save before applying a profile. If a section fails, check the message in Profiles or `bsx.log`, correct the reported problem and click **Load Selected** again. Other sections may already have applied.

## How the controls interact

Use the script and BSX Lua from the same package. After an update, approve the script again. Existing profiles keep their saved lift and material values.

- **Blood** - A hit bleeds only when the target loses health. Petting a dog or horse, picking up an animal or grabbing someone draws no blood unless it takes health. Hits on dead bodies still bleed. A hit on an enemy with no health left counts as a killing hit. Player-Only and NPC-Only leave unidentified decals unchanged and suspend the global Wounds Per Hit override. NPC-Only also suspends player spatter. Turn both filters off to resume the saved settings. Ground Pool Lifetime controls spawned pools from 15 to 300 seconds, with a 60-second minimum for corpse pools. At 1 the floor pool timer is 45 seconds. Above 5 the timer grows more slowly. Splatter Lifetime controls directional splashes, including walls. Particle expiry or eviction can shorten visible effects.
- **Debris** - Test on freshly broken props. Persistent Destruction puts a floor on lifetime and draw distance. The piece cap still applies. Set Mass to `-1` to use Density. Friction and restitution share one material. Changing one shows the other property's default if needed (friction 0.5, restitution 0). Set either to `-1` to restore native materials on new debris. Blast and Vortex respect existing body speed caps.
- **Ragdolls** - Upward Lift displays the added velocity in m/s. Older profiles and the Lua API store four units per m/s. Native Ragdolls resets only Tab 3. Flinches need lost health too. Bowling trips, Heavy-Hit Trips and Sprint-Bump Trips ask the game to knock the NPC over. The game can refuse, for example while the NPC is already falling. `bsx.log` says for the first eight whether the game accepted them. The fall is the game's own move: arms and legs are loose, but the hips follow an animation. Bowling counts debris, corpses and NPCs that are thrown, never the arms and legs of the NPC itself. Flinch Impulse tapers toward the head and chest limits.
- **Combat** - Reduce Hit Reactions mode 3 forces reaction duration and pushback to zero. Suppress Hitstop Slow-Mo set to All Combat forces both hitstop scales to zero. Choose another mode to resume the stored values. Sprint-Bump Trips needs NPC Collision on Tab 2. Enemies Only requires aggro toward the player.
- **Arena** - Remove Last and Clear All affect only this script's spawns. Pause clears props and retains actors. Unload and reload request cleanup of both, even with a full queue. If the game reuses an ID, the new actor does not inherit the previous spawn's passive mode. Wait for Return to confirm your arrival. If it times out, try Return again. Changing saves or going to the title screen cancels retries and clears the old return point.

## Profile Data Folder

User profiles and shared files live inside this script's sandboxed `data/` folder (excluded from script approval hashes):

- `data/profiles/<id>.json`: saved profile definitions
- `data/profiles_index.json`: profile ordering, first-run seed marker, and optional startup profile ID
- `data/exports/<slug>.json`: exported shareable profile files
- `data/imports/`: drop `.json` profile files here (ASCII filenames only) and click **Import Folder** in the `Profiles` tab
