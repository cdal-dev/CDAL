# World state (IDs 320-334)

These contracts are **checked offline** on 1.0.0.2976, 1.0.0.3392, 1.0.0.3424, 1.0.0.3446 and 1.0.0.3460. Stored values are `resolved`, not verified in game. The names describe the inspected behavior; names without RTTI support are identified as inferred in the catalog. These IDs do not add BSX Lua functions.

| ID | Name | Checked use |
|---|---|---|
| 320 | `FieldTime::DecodeProgressMilliseconds` | Convert the internal progress counter into calendar fields in a caller-owned snapshot. |
| 321 | `FieldTime::EncodeProgressMilliseconds` | Convert normalized calendar fields to that counter. |
| 322 | `FieldTime::RequestTimeChange` | Native manager request, including actor scope, staged work and event dispatch. Six ABI slots; read the contract below. |
| 323 | `UiControlManager::GetMenuTimeScale` | Select the first applicable UI speed, including a script override. |
| 324 | `WeatherController::SetTriggerOverride` | Add/remove a native weather override by its 16-byte identity key. |
| 325 | `FrameLoop::TimerData` | Pointer offset in the frame owner: `0x60` on 2976, `0x68` later. |
| 326 | `FrameTimer::Mode` | Byte offset in timer data: `0x50` / `0x58`. |
| 327 | `FrameTimer::Scale` | Float offset: `0x54` / `0x5C`. |
| 328 | `FrameTimer::GameDelta` | Composed game delta float: `0x64` / `0x6C`. |
| 329 | `FrameTimer::RawDelta` | Float copied before scaling: `0x6C` / `0x74`. |
| 330 | `FrameTimer::UnscaledDelta` | Secondary delta float: `0x68` / `0x70`; still affected by timer mode. |
| 331 | `WorldSystem::RenderManager` | Pointer offset `0xE0` in the dereferenced world object. |
| 332 | `RenderManager::WeatherState` | Weather-state pointer offset: `0xF68` / `0xF70`. |
| 333 | `GameClock::GetMilliseconds` | Realm-sensitive clock stamp; not UTC or an unconditional wall clock. |
| 334 | `ClientActor::GetCutsceneHandle` | Copy a client actor's 64-bit handle under the native scope. |

For each feature, require every ID it uses, guard each pointer, and follow the owning game thread and object lifetime. An ID resolving does not establish any of those conditions.

## Field-time snapshot and requests

IDs 224/225 point directly at inline **32-byte** snapshots. Do not dereference them as pointers. The checked layout is:

| Offset | Type | Meaning |
|---|---|---|
| `0x00` | `uint32_t` | Day counter; epoch is not identified. |
| `0x04`, `0x08`, `0x0C` | `uint32_t` each | Hour, minute, second. |
| `0x10` | `uint32_t` | Millisecond within the second. |
| `0x14` | `uint8_t` | Day counter modulo 7; weekday names are not established. |
| `0x15` | byte | Meaning unknown; preserve it. |
| `0x16` | `uint16_t` | Progress speed multiplier. |
| `0x18` | `uint64_t` | Last realm clock stamp. |

**Checked:** a progress day is 75,600,000 units. If `T` is displayed milliseconds since midnight, encoding adds `T/2` below 03:00, `T-5,400,000` from 03:00 until 21:00, or `(T+64,800,000)/2` from 21:00, to `day*75,600,000`. Integer division truncates. The decoder writes only the calendar fields and weekday, preserving speed, stamp and byte `0x15`. This encodes faster nighttime progression; changing hour by adding linear milliseconds to the progress counter is wrong at those boundaries.

`FieldTime::GetTime` (136) takes a live field/common-field object in RCX and writable 32-byte output in RDX, returning the output pointer. It can use a field-table override; otherwise it selects a realm snapshot and may extrapolate a local copy. Raw global bytes can therefore differ from its result. It calls the field's virtual method and clock code; it is not a pure buffer read. Setting `FieldTime::Tick`'s delta to zero does not establish a clock freeze.

**Checked request ABI:** `FieldTime::RequestTimeChange` takes manager RCX (the `FieldTime::Tick` owner), snapshot RDX, bypass-actor-path byte R8B, a homed but otherwise unused R9B slot, entry stack byte `[RSP+0x28]` selecting the staged branch, and `uint32_t [RSP+0x30]` used as that branch's request key. There is no useful success/completion return. Its actor scope can route through actor requests, staged work and events; only its no-scoped-actor branch copies directly to the realm global. **Inferred integration requirement:** a future time helper must prepare a current stamp, preserve speed, use a valid manager and the correct TLS realm, and follow native ownership. Flags, completion timing and thread suitability need live probes before offering scripted writes.

## Weather state and native override

**Checked:** follow `WorldSystem::sInstance` once, then the pointer members named by IDs 331 and 332, to obtain the intensity-getter object. Rain/snow can apply temperature attenuation. Dust clamps its base term to 0..60, then may take the maximum with another term; the final value is not universally clamped to 60. **The getters are not null-safe:** their null branches select low addresses which they still dereference.

IDs 1330/1331 identify the two climate floats added at the start of the dust getter on 2976/3392/3424/3446/3460/3462/3479. Their separately guarded, unclamped sum is exposed by the safe Lua API-3 `game.weather.dust_base_unclamped()`; it is not the native getter's final result. Declare both IDs and the complete world-to-climate path. The read evidence (`bsx/lua/READS_CONTRACT.md`) records the per-build instructions and missing live checks.

**Checked:** ID 324 uses a different controller. Its native `TriggerEventHandler_GameWeather` callers use `[root]+0x70`; no new singleton locator is supplied. Arguments are controller RCX, readable trigger record RDX, readable 16-byte key R8 and enable byte R9B, with no stack arguments. Enabling reads float fields `+0x28` precipitation, `+0x2C` humidity, `+0x30` cloudiness, `+0x34` wind direction in degrees and `+0x38` wind speed; reflection accessors establish these names on all five builds. It copies them into an allocated 40-byte keyed entry, converting direction to radians, and refreshes interpolation endpoints. Disabling removes the first matching key. No useful return or range checks are supplied.

**Inferred integration requirement:** use a live controller and a unique owned key, add once, remove once, preserve the native base entry, and perform changes on the trigger's owning thread. The routine does not prevent duplicate keys or synchronize its list. Valid ranges, precedence with native triggers and visible completion still need an in-game probe. This is a parameter override, not a checked `set_weather("rain")` API.

## Pause, menu and cutscene observations

**Checked:** `FrameTimer::Update` (140) composes several sources. Mode 1 scales game/secondary deltas; mode 2 zeros them; mode 3 supplies `Scale/60` for one update and then becomes mode 2. Earlier world/UI/gameplay scaling and later threshold/override logic remain relevant. `RawDelta` is a pre-scaling copy, while `UnscaledDelta` still follows timer modes. Neither a zero delta nor a timer mode establishes why the game stopped.

**Checked:** ID 323 walks the UI list and chooses the first eligible non-1.0 speed, considering a script virtual result before the descriptor speed. It does not count every open menu, and returning 1.0 does not prove there is none. It can invoke script code. Preserve its behavior when implementing slow motion rather than forcing all UI speeds to one value.

**Checked:** ID 334 takes the live client actor in RCX and writable `uint64_t` output in RDX; it returns the output pointer. The `AICondition_IsCutScenePlaying` evaluator calls the client actor's virtual slot (127 on 2976, 140 later) and tests the handle's low 29 bits. The corresponding server actor slot returns zero. The getter acquires/releases a native scope and assumes valid dependencies. **Inferred:** nonzero low bits indicate the cutscene condition for this client actor; coverage of dialogues, transitions and every cinematic requires observation. These signals together still do not prove it is safe to mutate the world.

**Checked (offline, 1.0.0.3999, two runs):** the actor-level getter and its vtable slots were removed. The game reads the handle through a stage reference: `Actor::CallTransformSyncSlot40` (5714) fills it, the referenced stage object's vtable slot 9 returns the `ClientSequencerStageManager`, `ReadLockScope::Acquire` (319) on `[manager+8]`, `ClientSequencerStageManager::GetCutsceneHandle` (6324) copies `manager+0x2C0`, the lock is released through its vtable `+0x20` with `DL=1`, and `ClientTransformSyncActorComponent::StageRef_Release` (6326) releases the reference. The same steps exist on 1.0.0.3850 ([PF-120](../pitfalls/README.md#pf-120-queuerequest-took-a-result-pointer-and-frame-event-vtables-lost-their-rtti-names-on-1003999)). BSX reads it that way (`bsx/lua/cutscene_handle.hpp`).
