# L4D2 references for Volt / the Lua host

## Client vs. server, at a glance

Everything below (and in `luadoc.ts`) falls into exactly one of two buckets, decided by
**which module it touches**, not by what it's for:

- **Client** — touches only `client.dll` / `engine.dll`. Works the same whether you're a
  regular client on someone else's server or hosting yourself. A server you don't own
  decides how much it trusts a client-side change (it can just correct or ignore it).
  This is where ESP, the movement-timing glitches (bunnyhop/surf), ESP-style reads
  (`ent.*`, `view.*`), ESP drawing, ESP-adjacent no-recoil/no-spread, and the client half
  of `speed.*` live.
- **Server / host-only** — touches `server.dll`, which is only loaded in your process at
  all if you're the one hosting (a listen server started with `-insecure`). As a plain
  client connected to someone else's server, `server.dll` isn't in your address space, so
  anything in this bucket is a guaranteed no-op there. This is where `sv.*`, the proposed
  `ent.get_prop`/`set_prop` (`CNetPropManager`), `CTerrorWeapon`/`CDirector`/`CTerrorPlayer`
  native calls, and the server half of `speed.*` (the part that stops rubber-banding) live.

| | Client (any server) | Server (host-only, `-insecure` listen server) |
|---|---|---|
| **Implemented, compiled** | `game.*`, `ent.*` (reads, incl. `velocity` best-effort), `view.*` (incl. `set_angles`, the aimbot primitive), `weapon.spread`/`set_spread`, `cvar.*`, `cmd.server`, `netvar.offset`, `speed.*` (client half always; server half only while hosting), `draw.*` (ESP overlay), `ui.*` (interactive ImGui windows), `input.*` (keybinds) | `sv.ready/set_health/teleport/set_velocity/kill/get_prop_int/set_prop_int` (`entsv.inc`) |
| **Documented, not implemented** | surf timing scripts, triggerbot/trace | `CNetPropManager`'s float/vector/string/entity variants (int is now wired, see `sv.get_prop_int`/`set_prop_int`), `weapon.set_clip1/2`, `director.warp_*`/`force_next_stage`, `nav.*` |



Research notes gathered from GitHub on 2026-12-28. Scope: offline / `-insecure` only.
Nothing here was run or verified against the local game build. Signatures and offsets
change with game updates, so treat every pattern as a candidate to confirm with
`L4D2Dumper` / `lzdump`.

## Sources worth using

| Repo | What it gives | Use in Volt |
|---|---|---|
| [SilvDev/Left4DHooks](https://github.com/SilvDev/Left4DHooks) (81★) | `sourcemod/gamedata/left4dhooks.l4d2.txt`: 271 named signatures, 123 offsets, 22 addresses. `left4dhooks.inc`: 313 documented natives. | Best catalogue of server-side functions and director/nav/weapon data. Candidate source for new `director.*`, `nav.*`, `weapon.*` bindings and for `luadoc.ts` entries. |
| [sd805/l4d2vr](https://github.com/sd805/l4d2vr) (491★, C++, active) | `L4D2VR/offsets.h`: client/server/engine/materialsystem signatures with a sig-scan fallback (`sigscanner.h`), hooks in `hooks.cpp`, SDK structs in `sdk/` (usercmd, trace, vector). | Reference for sig-scan-with-fallback-offset design, usercmd hooks, trace and `DrawModelExecute`/`VGui_Paint` hook points. |
| [L4D2Scripters/vslib](https://github.com/L4D2Scripters/vslib) (47★) and [samisalreadytaken/vs_library](https://github.com/samisalreadytaken/vs_library) (87★, MIT) | Squirrel VScript helper libraries (Entity, Player, Timer, HUD, FileIO, Utils). | API-shape inspiration: what scripters expect to have (timers, HUD text, entity wrappers). |
| [FortyTwoFortyTwo/VScript](https://github.com/FortyTwoFortyTwo/VScript), [Source2ZE/LuaUnlocker](https://github.com/Source2ZE/LuaUnlocker) | Exposing VScript / Lua through SourceMod / Metamod. | Design reference for exposing the engine script VM. |
| [Miuwiki/Source-L4D2-Reference](https://github.com/Miuwiki/Source-L4D2-Reference) | Entity info, networking, hl2sdk analysis notes (Chinese). | Entity and netvar reference. |
| [ValveSoftware/source-sdk-2013](https://github.com/ValveSoftware/source-sdk-2013) (10k★) | Public Source SDK. | Class layouts (`CBaseEntity`, `CBasePlayer`, `IVEngineClient`, `IVDebugOverlay`) that L4D2 shares in large part. |
| [SteamTracking/GameTracking](https://github.com/SteamTracking/GameTracking) | Dumped game files and diffs per update. | Spot game updates that break signatures. |
| Cheat-style repos: [VMpc/L4D2-Cheat](https://github.com/VMpc/L4D2-Cheat), [Xenial-PC/Left4Dead2Internal](https://github.com/Xenial-PC/Left4Dead2Internal), [dimacotorobai/Left4Dead2InternalHack](https://github.com/dimacotorobai/Left4Dead2InternalHack) | Small, hard-coded offsets, 2023-era or Linux-only. | Low value. They show typical `CBaseEntity` offsets only. Prefer netvars resolved at runtime (which Volt already does). |

Skipped on purpose:
- `3kh0/left-4-dead-2` and `dreadcraftteam/left4dead2_src` host leaked Valve source. Not fetched.
- `Viewpivitalizes/Left-4-Dead-2-helper-2026` looks like a download-bait repo (generic "Hack 2026" description, no code language). Not fetched.

## Signatures from l4d2vr (current as of 2026-12-28, Windows x86, unverified locally)

Format: module, pattern (`?` is a wildcard).

- `client.dll` `ClientFireTerrorBullets`: `55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 08 8B 4D 10`
- `client.dll` `CalcViewModelView`: `55 8B EC 83 EC 48 A1 ? ? ? ? 33 C5 89 45 FC 8B 45 10 8B 10`
- `client.dll` `WriteUsercmdDeltaToBuffer`: `55 8B EC 83 EC 60 0F 57 C0 8B 55 0C`
- `client.dll` `g_pClientMode`: `89 04 B5 ? ? ? ? E8` (+3)
- `server.dll` `ProcessUsercmds`: `55 8B EC B8 ? ? ? ? E8 ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 0C 8B 55 08`
- `server.dll` `EyePosition`: `55 8B EC 56 8B F1 8B 86 ? ? ? ? C1 E8 0B A8 01 74 05 E8 ? ? ? ? 8B 45 08 F3`
- `server.dll` `CBaseEntity_entindex`: `8B 41 28 85 C0 75 01 C3 8B 0D ? ? ? ? 2B 41 58 C1 F8 04 C3`
- `engine.dll` `DrawModelExecute`: `55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 8B 45 10 56 8B 75 08 57 8B`
- `engine.dll` `VGui_Paint`: `55 8B EC E8 ? ? ? ? 8B 10 8B C8 8B 52 38`

Full list: `L4D2VR/offsets.h` in the repo. Left4DHooks uses `\x2A` as the wildcard in its gamedata.

## Left4DHooks gamedata worth mining

Signatures (selection, names as in the gamedata file):
- Director / spawning: `ZombieManager::SpawnSpecial`, `SpawnTank`, `SpawnWitch`, `SpawnMob`, `GetRandomPZSpawnPosition`, `CDirector::IsTankInPlay`, `CDirector::GetFurthestSurvivorFlow`, `CDirector::ForceNextStage`, globals `TheDirector`, `TheZombieManager`.
- Navigation: `CNavMesh::GetNearestNavArea`, `TerrorNavArea::FindRandomSpot`, `NavAreaTravelDistance`, `NavAreaBuildPath`, `CNavArea::IsConnected` / `IsBlocked` / `GetZ`, globals `TheNavMesh`, `TheNavAreas`.
- Player state: `CTerrorPlayer::Fling`, `OnStaggered`, `OnRevived`, `OnIncapacitatedAsSurvivor`, `TakeOverBot`, `SetClass`, `RoundRespawn`, `GetFlowDistance`, `WarpToValidPositionIfStuck`.
- Weapons / melee: `GetWeaponInfo`, `CMeleeWeaponInfoStore::GetMeleeWeaponInfo`, `CTerrorMeleeWeapon::StartMeleeSwing`, `CTerrorWeapon::OnSwingStart`.
- Script VM: `g_pScriptVM`, `CSquirrelVM::GetValue`, `CDirector::GetScriptValueInt` / `Float` / `Vector` / `String`. Useful if the Lua host should call into the game's Squirrel VM.
- Misc: `GiveNamedItem`, `CVEngineServer::CreateFakeClient`, `CGlobalEntityList::FindEntityByClassnameNearest`.

Offsets of interest: `m_iShovePenalty`, `m_fNextShoveTime`, `m_preIncapacitatedHealth`, `m_flow`, `m_intensity`, `m_fMapMaxFlowDistance`, `m_iTankCount`, `m_iWitchCount`, per-SI `*SpawnTimer` / `*DeathTimer`, and weapon-info attributes (damage, clip size, spread, penetration, cycle time, reload duration).

## Candidate Lua API additions (not implemented)

Modelled on the Left4DHooks natives; names below are proposals, not existing bindings.

- `director.*`: `tank_count()`, `witch_count()`, `mob_timer()`, `flow_percent("tank"|"witch")`, `is_tank_in_play()`, `furthest_survivor_flow()`.
- `nav.*`: `nearest_area(x, y, z)`, `area_center(id)`, `area_flags(id)`, `travel_distance(a, b)`, `is_reachable(a, b)`, `random_spot(id)`.
- `weapon.*` (extends the existing `weapon.spread`): `clip(w)`, `damage(w)`, `cycle_time(w)`, `reload_duration(w)`, `id(w)`.
- `ent.*`: `temp_health(i)`, `set_temp_health(i, v)`, `reserve_ammo(i)`, `set_reserve_ammo(i, v)`, `flow(i)`, `shove_penalty(i)`.
- `spawn.*`: `special(class, x, y, z)`, `tank(...)`, `witch(...)`, `mob()`.
- `vscript.exec(code)`: run Squirrel in the game VM (Left4DHooks exposes `L4D2_ExecVScriptCode`).
- `timer.after(seconds, fn)` / `timer.every(seconds, fn)`: shape borrowed from vslib's `Timer.nut`.

## server.dll VScript registration tables (IDA, 2026-12-28) — the big find

Build: `server.dll`, SizeOfImage `0x982000`, TimeDateStamp `0x6AFCCCA0` — same build
already used in `docs/05-speed.md`, so every RVA below lines up with the existing
speed-hack hooks.

Opened `L4D2Lua/work/server.dll` in IDA (via the `ida-mcp` plugin's existing database)
and used the IDA Domain Python API. No decompiler was available through REA itself
(no Ghidra/IDA provider configured there) — this used the separate `ida-mcp` connector,
which had a prepared IDA database for this exact binary.

Method: debug/RTTI strings like `CTerrorPlayer`, `CDirector` are still present as plain
text in `server.dll` (Valve ships retail with VScript registration debug data intact).
Each class has one function that registers its VScript-exposed methods into a table:
script name, internal name, help text, and — critically — **a pointer to the real
native implementation**. All 22 of those registration functions share one helper
(`sub_10038C70`, "add script function slot"), so every caller of that helper is a
registration function; decompiling all 22 gives the (almost) complete server-side
VScript API surface with real addresses, for free, no manual signature hunting needed.

This is a much stronger foundation than hand-written signatures: Valve's own build
already names and exposes nearly everything a cheat would want.

### `CNetPropManager` (RVA `0x1022C2A0`) — generic get/set by **property name**, no offsets

```
GetPropInt / SetPropInt        (entity, propertyName[, value])
GetPropFloat / SetPropFloat
GetPropVector / SetPropVector
GetPropEntity / SetPropEntity
GetPropString / SetPropString
Get/SetPropIntArray, FloatArray, VectorArray, EntityArray, StringArray
GetPropArraySize, HasProp, GetPropType
```
Implementations start at RVA `0x1012A380` (`GetPropInt`) and `0x1012A3A0` (`SetPropInt`),
both `__stdcall(entity_ptr, const char* propertyName[, value])`, each a thin wrapper
calling a shared worker (`0x101297E0` family) with a trailing flags arg (0 for the
scalar form). **This means Volt's `netvar.offset` dance may not even be necessary**:
if these functions can be called directly (signature-resolved, not through the Squirrel
VM), `ent.get_prop(i, "m_iHealth")` / `ent.set_prop(i, "m_iClip1", 999)` work by prop
*name* for any networked class, matching what Left4DHooks' gamedata offsets target
manually. Not yet tested against a live game — the calling convention above is read
from pseudocode, not verified at runtime.

### `CBaseEntity` (RVA `0x1006C3C0`) — 54 methods, selection

```
SetHealth(this, int)             RVA 0x1005AB60  __thiscall(this, newHealth)
                                  writes this+0xEC, then calls vtable[131](this) to
                                  mark the netprop dirty (NetworkStateChanged-style).
                                  0xEC matches the public CBaseEntity::m_iHealth offset
                                  used by the small cheat repos in this doc's first half.
SetMaxHealth, GetHealth, GetMaxHealth
SetOrigin(this, Vector*)         RVA 0x100521B0  __thiscall, calls vtable[118] —
                                  real teleport, not a raw position write.
SetAbsVelocity(this, Vector*)    RVA 0x1005E570  __thiscall(this, vel[3]); writes
                                  this+0x260, clears a flag at this+0x138 bit 0x1000,
                                  calls 0x1006EE20(4) first. Fling / knockback primitive.
SetAbsAngles(this, QAngle*)      RVA 0x10063870  __thiscall; does a real transform
                                  recompute (too complex to hand-roll — call this).
ApplyAbsVelocityImpulse, ApplyLocalAngularVelocityImpulse
GetVelocity/SetVelocity, GetOrigin/SetOrigin, GetAngles/SetAngles (non-abs variants)
Kill(this)                       RVA 0x1005A170
GetEntityIndex (entindex)        RVA 0x100253A0
TakeDamage / TakeDamageEx        RVA 0x10059BC0 / 0x10059C30
GetClassname, GetName, GetOwnerEntity, GetMoveParent
```

### `CTerrorWeapon` (RVA `0x103F2D60`) — 10 methods

```
Clip1 / SetClip1   RVA 0x101D0CC0 / 0x103F0720 — SetClip1 writes this+5140 directly
                   (internal field offset, build-specific; different from the
                   networked SendProp offset Left4DHooks documents).
Clip2 / SetClip2   RVA 0x103ED5E0 / 0x103F0770
GetMaxClip1/2, GetDefaultClip1/2
GiveDefaultAmmo    RVA 0x1004CB30
Reload             RVA 0x103ECE40
```

### `CDirector` (RVA `0x10273220`) — 56 methods, selection

```
IsTankInPlay, GetPendingMobCount, GetCommonInfectedCount, GetFurthestSurvivorFlow
ForceNextStage                      RVA 0x1025BE40
WarpAllSurvivorsToCheckpoint        RVA 0x1025BE60   instant map-section skip
WarpAllSurvivorsToBattlefield       RVA 0x1025BE70
WarpAllSurvivorsToFinale            RVA 0x1025BE80
GetHighestFlowSurvivor / GetLowestFlowSurvivor / GetClosestSurvivor / GetRandomSurvivor
GetClosestCharacterWhoIsIT, GetClosestActivePipeBomb
IsFinale, IsFinaleEscapeInProgress, IsFinaleWon, IsFinaleVehicleReady
RegisterForbiddenTarget / UnregisterForbiddenTarget
GetTimeSinceSpecialZombieKilled
```

### `CEntities` (RVA `0x1022BEE0`) — iteration/search, 11 methods

```
First, Next, FindByClassname, FindByName, FindInSphere, FindByTarget, FindByModel,
FindByNameNearest, FindByNameWithin, FindByClassnameNearest, FindByClassnameWithin
```
This is the live, walkable entity list — an alternative to a hand-rolled entity-list
scan, if the game's own iterator can be called safely from the Lua host's thread.

### `CNavMesh` (RVA `0x104A6BB0`, 20 methods) / `CNavLadder` (RVA `0x1049F050`, 15 methods)

```
GetNavAreaByID, GetNearestNavArea, GetAllAreas, GetAreasWithAttributes,
NavAreaBuildPath, NavAreaTravelDistance, GetNavAreasInRadius, FindNavAreaAlongRay,
GetObstructingEntities, RegisterAvoidanceObstacle / UnregisterAvoidanceObstacle
CNavLadder: GetBottomOrigin/TopOrigin, GetBottomArea/TopArea, IsConnected, GetLength
```
Matches/extends the Left4DHooks nav natives documented above, with concrete addresses
for this build instead of SourceMod gamedata signatures.

### `CTerrorPlayer` (RVA `0x10330790`, 47 methods) — full dump, selection not already covered above

```
SnapEyeAngles(this, angles)   RVA 0x10169650   Valve's own "set view angles" —
                               candidate aimbot primitive if callable directly: no
                               need to hook GetPlayerMaxSpeed-style getters, just call
                               this with the desired angles.
GiveAmmo (ScriptGivePrimaryAmmo)    RVA 0x102FB1C0
GiveItem / GiveItemWithSkin         RVA 0x102FA4B0 / 0x1030C390
SetHealthBuffer / GetHealthBuffer   RVA 0x10315710 / 0x102FDDE0   (temp HP / pills)
ReviveFromIncap (OnRevived)         RVA 0x102FDE50
ReviveByDefib                       RVA 0x1031F940
UseAdrenaline (speed effect, no HP) RVA 0x10318870
Stagger (ScriptStaggerPlayer)       RVA 0x1032D840
SwitchToItem / DropItem             RVA 0x102FBE50 / 0x102FBE10
SetSenseFlags / GetSenseFlags       RVA 0x102FA4A0 / 0x102FA490   (bot AI sense bits)
GetSpecialInfectedDominatingMe      RVA 0x102FDFB0
IsIncapacitated / IsDying / IsDead / IsGhost / IsOnFire / IsStaggering / IsFiringWeapon
TryGetPathableLocationWithin        RVA 0x103228A0
GetLastKnownArea                    RVA 0x102FA470
```

### Other classes registered (not dumped in detail)

`CBaseCombatCharacter`, `CBaseFlex`, `CBaseAnimating`, `CBaseTrigger`,
`CEnvEntityMaker`, `CPointScriptTemplate`, `CPointScriptUseTarget`, `CScriptConvarAccessor`
(a VScript-facing convar accessor, separate from `cvar.get/set`), `CScriptEntityOutputs`,
`CScriptResponseCriteria`, `CRuleScriptBridge`, `AI_ResponseScriptWrapper`,
`CInfoItemPosition`. Lower priority for a cheat executor; listed for completeness.

### Implemented (2026-12-29): `sv.*` Lua bindings using these addresses

Added `L4D2Lua/menu/entsv.inc` (new file) and wired it into `menu.cpp` + `luahost.inc`.
It resolves `server.dll` at runtime (`GetModuleHandleA` + the same build-identity gate
`speed.inc` already uses: SizeOfImage `0x982000`, TimeDateStamp `0x6AFCCCA0`), then calls
**the game's own native methods** directly — not raw memory writes:

```
sv.ready() -> bool
sv.set_health(i, hp) -> bool        -- CBaseEntity::SetHealth,      RVA 0x5AB60
sv.teleport(i, x, y, z) -> bool     -- CBaseEntity::SetOrigin,      RVA 0x521B0 (real teleport)
sv.set_velocity(i, x, y, z) -> bool -- CBaseEntity::SetAbsVelocity, RVA 0x5E570
sv.kill(i) -> bool                  -- CBaseEntity::Kill,           RVA 0x5A170
```

Entity lookup by index walks the live entity list via `CGlobalEntityList::NextEnt`
(RVA `0xB4340`, thiscall with `gEntList` at RVA `0x7E0760` as the receiver) matching
`CBaseEntity::entindex` (RVA `0x253A0`) — found the same way, by decompiling
`CEntities::First`/`Next`'s registration-table entries back to their real implementation.

**Compiles clean** (`menu/build.bat` → `BUILD OK`, `out/menu.dll`, 2026-12-29). **Not run
against a live game** — no way to launch/attach to the actual game process from this
session. Before relying on `sv.*` for anything: load a map on a listen server with
`-insecure`, call `sv.ready()`, then try `sv.teleport` on yourself first (easiest to see
go wrong safely) before `sv.kill`/`sv.set_health` on anything else. `luadoc.ts` was
updated to document the new table for Volt's editor.

Only `CBaseEntity`-level methods were wired up (health/origin/velocity/kill, works on
any entity). `CTerrorWeapon::SetClip1/2` and the `CTerrorPlayer`/`CDirector` methods
documented above are not yet wired up — they'd need entity-type checks (confirm the
entity at that index really is a weapon/player) before it's safe to call a
class-specific method on it. Natural next step if `sv.*` above tests out fine.

### Caveats

- None of this was run against a live game from this session — it's read from IDA
  pseudocode of the `server.dll` sitting in `L4D2Lua/work/`, not verified with the probe.
- Several "implementation" addresses are themselves thin thunks calling a shared worker
  (e.g. `GetPropInt` → `sub_101297E0`) — the thunk is almost certainly still callable
  directly and is what's listed above, but double-check with a breakpoint/log before
  wiring it into the host.
- Calling convention matters and is mixed: some are `__thiscall(entity, args...)`,
  `GetPropInt`/`SetPropInt` read as `__stdcall(entity, name[, value])` — confirm with
  the probe before writing the C++ thunk in `menu/luahost.inc`.
- These are VScript-registration-table addresses, i.e. the *native* C++ function Valve
  wired up for Squirrel to call — not Squirrel bytecode. Calling them from the Lua host
  does not need `g_pScriptVM` at all for most of them (only `vscript.exec` from the
  earlier proposal needs the VM).
- `client.dll` was not opened in IDA *this* round (only `server.dll` had a prepared
  database) — client-side prediction/view code was still best sourced from `l4d2vr`'s
  `offsets.h` (first half of this doc) at the time. Update 2026-12-29: `client.dll` was
  opened in a later session — see "client.dll: ESP and the aimbot lead" below.

## client.dll: ESP (implemented) and the aimbot lead (found, not wired) — 2026-12-29

Build: `client.dll`, SizeOfImage `0x963000`, TimeDateStamp `0x6AFCCCAB` (same build
`docs/05-speed.md` already targets client-side).

### ESP — implemented and compiled

Volt/the Lua host already had everything ESP needs to *read*: `ent.origin`, `ent.health`,
`ent.alive`, `ent.team`, `view.w2s`. What was missing was somewhere to *draw*. The menu's
debug bench already runs an ImGui + D3D9 `Present` hook for its own UI (`DrawMenu()`,
`ImGui::GetBackgroundDrawList()`), so added `L4D2Lua/menu/draw.inc`: a small
mutex-guarded queue Lua fills (`draw.box/box_filled/line/circle/text`) and the existing
Present hook drains every frame, independent of the debug menu being open. No game
memory is written — this is pure reads (already-existing bindings) + pure rendering.

**Compiles clean** (`BUILD OK`). Scripted and tested the *build*, not the *visuals* —
no way to launch the game from this session to confirm boxes land in the right place
on screen; the math (`view.w2s`) was already in place and used for W2S debug markers
before this change, so risk here is low, but still unverified live.

### Aimbot primitive: first attempt was wrong, corrected by reading `CreateMove` in full

First attempt (2026-12-29, same day): same registration-table trick doesn't apply here
(no VScript on the client side — checked; `C_TerrorPlayer` has exactly one data xref, an
RTTI type descriptor, no registration table). Found the global `g_pInput` (already named
by a prior IDA session) pointing to a static `CCSInput` object (vtable symbol
`??_7CCSInput@@6B@` at RVA `0x5A3B7C` — still named "CCSInput" in the binary, a
Counter-Strike-era class name Source engine code reuses). Walked its vtable, found slot
3 = `CreateMove` (confirmed: `CHLClient::CreateMove`, the function this project already
hooks, calls straight into it) and slot 31 = a function copying 3 floats from
`obj + 204*slot + 52 + 128..136` — read, by shape, as `GetViewAngles`. Wired that offset
up as `view.set_angles` and shipped it with the unknowns spelled out instead of claiming
it was tested.

**That offset was wrong.** Asked to finish reading `CreateMove` in full (not just "the
right function by shape") turned up the actual source: `CreateMove` calls
`engine->GetViewAngles()` — the exact same call `view.angles()` already makes, on the
exact same `g_eng` object this whole codebase already resolves — and copies *that* into
both the outgoing usercmd and a CInput-side cache (which is what slot 31 above was
actually reading: the cache, not the source). The offset at `+128` was never the lever;
it's downstream of the real one.

**The real lever, confirmed:** opened `engine.dll` in IDA (same build already used for
the resolver's `kEngineBuild`) and found `IVEngineClient::GetViewAngles` at vtable slot
19 (offset 76) and `SetViewAngles` right next to it at slot 20 (offset 80) — reading
`CEngineClient::SetViewAngles`'s own decompiled body: it rejects NaN/Inf (with a
`Warning()` call, same intent as the finite-check `view.set_angles` already did),
normalizes each component, and writes the exact struct field `GetViewAngles` reads from.
This is Valve's own validated public setter, not a guessed offset — and `CreateMove` was
directly traced calling the getter half of the exact same object (`dword_10735E3C`,
offset 76) to build the viewangles it sends to the server.

**Why this is higher confidence than the first attempt:**
- `g_eng` is the same object `cmd.server`, `game.ingame()`, `view.angles()` etc. already
  use — resolved via the *versioned* interface `"VEngineClient013"`; the menu already
  refuses to start at all (`Abort(2, "interface missing")`) if that version doesn't
  match, so the vtable layout is pinned by Valve's own interface-versioning contract,
  not by a raw RVA read off one analysed build.
- No new module resolution or build-identity gate needed — reuses `g_eng`, already
  resolved at startup.

**Implemented:** `L4D2Lua/menu/aimview.inc` now just calls `VT(g_eng)[20]`
(`SetViewAngles`) after the same finite/sanity checks `view.set_punch` already uses.
`view.get_angles_raw()` was dropped — it's redundant now that `view.angles()` is
confirmed to already read the real, relevant value. **Compiles clean.**

**Still not run against a live game from this session.** Reading `CreateMove` and
`SetViewAngles` in full removed the *"is this even the right thing to write"* unknown,
but not the practical one: whether the camera actually snaps the way the numbers
suggest, and whether writing from Lua's thread lands before the next `CreateMove` call
without a race (see the existing "Threads" debug tab / `g_tidFSN` vs `g_tidCM`).
`L4D2Lua/scripts/test_esp_aim.lua` exercises both the ESP (`draw.*`) and this aimbot
primitive together, with the aimbot starting disabled (`AIMBOT_ENABLED = false`) so the
ESP boxes can be confirmed first.

## `ui.*` — interactive ImGui windows for scripts (2026-12-29)

Added `L4D2Lua/menu/ui.inc`: real `ImGui::Begin/Button/Checkbox/SliderFloat/SliderInt`
etc., callable from Lua, not just the `draw.*` screen-space overlay. Same thread split
as `draw.inc` (Lua only ever runs on the game thread, per `luahost.inc`'s own threading
rule, which this project is deliberate about and has a debug tab to verify) — but
widgets need something shapes don't: a *result* (was it clicked, what's the new value),
and the actual `ImGui::Button()` call only happens later, on the render thread.

Design: a mutex-guarded command queue (what to draw this frame, built by Lua, drained by
the render thread every `Present`, same as `draw.*`) plus a mutex-guarded results map
(per-widget-id outcome from the *last* real render pass, written by the render thread,
read by Lua). A script passes a stable string id per widget and gets back last frame's
result — one frame of latency on a click/drag showing up in the return value, not
perceptible at normal frame rates, and a tradeoff shapes (`draw.*`) never needed because
they have no result to report. `lua_State` itself is never touched from the render
thread — it only touches the small POD queue/results structures, preserving this
project's existing thread-safety invariant exactly.

API: `ui.clear/begin/finish/text/separator/same_line/button/checkbox/slider_float/slider_int`
(`finish`, not `end` — `end` is a reserved word in Lua, caught before it shipped).

### Live bug, found by the person testing this, fixed same session: "Missing End()!" crash

First version of the design above described "a mutex-guarded command queue... same as
`draw.*`" — meaning every individual `ui.*` call (`ui.begin`, `ui.checkbox`, ...,
`ui.finish`) locked a mutex and pushed straight into the one shared queue the render
thread reads. Running `test_ui.lua` live crashed immediately with an ImGui assertion,
`Missing End()!` (`imgui.cpp:11483`) — a real screenshot of the actual crash dialog.

Root cause: ImGui requires every `Begin` to have its matching `End` **in the same render
pass**. With one shared queue updated by individual locked pushes, the render thread's
`Present` hook could grab the queue at any point between `ui.begin()` and `ui.finish()`
within the game thread's own per-tick sequence of calls — seeing an open window with no
matching close, which ImGui hard-asserts on. Confirmed exactly this: the screenshot shows
part of the window already rendered (the "FOV" slider, "...s=0" text) before the crash.

Fix: `ui.*` calls now append to a **game-thread-only build buffer** (`g_uiBuild`, no lock
at all — only Lua, always the game thread, ever touches it). Once per tick, *after* the
`"frame"` event finishes firing, `CommitUiFrame()` atomically replaces the committed
queue (`g_uiQ`, what the render thread reads) with the now-complete build buffer, under
one lock. The render thread can now only ever see a fully-built, balanced command list.

Second related risk caught while fixing the first, before it could cause the exact same
crash a different way: a script that *errors* between `ui.begin()` and `ui.finish()`
(any Lua runtime error aborts the rest of that `on("frame", ...)` callback) would leave
`g_uiBuild` with an unmatched `Begin` — same assert, triggered by a script bug instead of
a race. Fixed with a depth counter (`g_uiDepth`, incremented by `ui.begin`, decremented
by `ui.finish`): `CommitUiFrame()` auto-appends any missing `End()`s before publishing if
the count is still positive, logging a warning, so a buggy script can never crash the
host this way — its window just doesn't render that tick instead.

Applied the identical build-buffer-then-commit fix to `draw.inc` too, for consistency —
`draw.*` shapes have no pairing invariant so the equivalent race there was a cosmetic
flicker risk at worst, not a crash, but it's the same bug class and the same one-line fix.

**Compiles clean**, bug reproduced and fixed in the same session it shipped.
`L4D2Lua/scripts/test_ui.lua` is a standalone demo (checkbox, slider, button, text) to
confirm the library itself works before wiring widgets into `test_esp_aim.lua`'s
ESP/aimbot toggles.

## `sv.get_prop_int` / `sv.set_prop_int` — CNetPropManager finally wired up, and a real auto-bhop (2026-12-29)

The first version of `cheat_menu.lua`'s auto-bhop used `ent.velocity()` (added this session)
+ `sv.set_velocity` to nudge the player upward whenever grounded with space held — a crude
jump assist, not real bunnyhop. Called out live: real bhop/autohop techniques clear the
player's ground state (`FL_ONGROUND`, bit `0x1` of `m_fFlags`) each tick instead, which is
what actually stops ground friction from killing air-strafe speed between jumps — closer to
a frame-perfect manual jump than a velocity push.

Implementing that properly meant finally wiring up `CNetPropManager` — found back in the
first `server.dll` IDA pass ("server.dll VScript registration tables" above) but left
undone at the time. Added to `entsv.inc`:

```
CNetPropManager::GetPropInt   RVA 0x12A380   __stdcall(entity, const char* propName) -> int
CNetPropManager::SetPropInt   RVA 0x12A3A0   __stdcall(entity, const char* propName, int value)
```

Exposed as `sv.get_prop_int(i, name)` / `sv.set_prop_int(i, name, value)` — Valve's own
get/set-by-property-**name** primitive, so no offset hunting for `m_fFlags` or anything
else int-sized. One caveat documented in `entsv.inc`: `GetPropInt` returns `-1` both on
failure and as a legitimate value for some props (an unset `EHANDLE` is `-1`) — this
binding can't tell those apart, so it treats `-1` as "not found" (`nil`). Fine for flags/
health/clip-size style props, not for ones where `-1` is itself meaningful.

Auto-bhop now: while space is held and `sv.get_prop_int(me, "m_fFlags")` has `FL_ONGROUND`
set, clear that bit via `sv.set_prop_int` every tick. Host-only (needs `server.dll`
loaded, i.e. you're the listen server) — same as everything else that touches `m_fFlags`
via `CNetPropManager`. **Compiles clean.** Not run live from this session.

This also means the "documented, not implemented" `ent.get_prop`/`set_prop` item from the
very first `server.dll` pass is partly done now — the int path specifically; float/vector/
string/entity variants of `CNetPropManager` are still just addresses in the doc above, not
wired to Lua.

## `input.*` — keybinds, and a real `unload` button in Volt (2026-12-29)

### `input.key_down` / `input.key_pressed`

Added `L4D2Lua/menu/input.inc`: `input.key_down(name)` (level, true while held) and
`input.key_pressed(name)` (edge-triggered, true only the frame it goes from up to down —
the usual shape for a toggle). Much simpler than `draw.*`/`ui.*`: this is a pure read via
Win32's own `GetAsyncKeyState`, touches no game memory or game-side structure at all, so
it needs no module resolution, no build-identity gate, and no render-thread split —
callable directly from the game thread like everything else. **Compiles clean.**

`test_esp_aim.lua` was updated to toggle its aimbot with **F6** (`input.key_pressed`)
instead of editing a boolean and re-running the script. Picked F6 over Insert on purpose
— Insert already opens/closes the menu's own debug window (`menu.cpp`'s `WndProc` hook).

### `unload` — stop the injection from Volt itself, optionally closing the game too

Added a power-icon button to the editor toolbar (`main.ts`) and a new bridge command.
Clicking it asks (a small in-page confirm dialog, `confirm.ts` — no extra Tauri plugin
dependency) **Cancel / Unload only / Unload + quit game**:

- **Unload only** sends `{"t":"unload"}` over the existing TCP bridge; `luahost.inc`'s
  `HandleLine` sets `g_unload = true`, the exact same effect as typing
  `l4d2menu unload` in the game's own console (`CmdCb` in `menu.cpp`) — `UnloadThread`
  then does its existing teardown (waits for the render/game threads, removes hooks,
  `FreeLibraryAndExitThread`).
- **Unload + quit game** does the above, then force-closes `left4dead2.exe` itself via
  `taskkill /PID <pid> /F` from the **Rust side** (`bridge.rs`), using the PID the host
  DLL already writes to `session.json`. Deliberately *not* done by having the DLL call an
  engine "quit" command from inside the game (that would need a verified calling
  convention for `IVEngineClient::ClientCmd` this project hasn't tested live — `cmd.server`
  already uses the neighboring `ServerCmd` slot successfully, but `ClientCmd`'s exact
  signature wasn't confirmed the same way). Killing the process from the outside needs no
  such guess, and can't leave the game in a bad state either way: Windows tears down all
  of a process's memory and handles on exit regardless of what any in-process cleanup
  code did or didn't finish.

Both `cargo check` (Rust side) and `menu/build.bat` (C++ side) pass clean. Not run live
from this session (same caveat as everything else marked "compiles clean" in this doc).

## Engine exploits / glitches (2026-12-28 web search, not GitHub)

Looked for exploit catalogues to turn into Lua scripts. Skipped one category on purpose:
**anti-cheat bypass (VAC bypass) repos** found on GitHub (`danielkrupinski/VAC-Bypass` and
forks, 665★) are about evading detection on live, non-`-insecure` servers — out of scope
for this project and not fetched or documented further.

What's left is mostly Source-engine movement/physics quirks, documented on Valve's own
wiki, not GitHub code. None of this was verified in L4D2 specifically; some pages are
general Source engine (could differ per branch/build):

- [Valve Developer Wiki: Exploits](https://developer.valvesoftware.com/wiki/Exploits) — general catalogue (prop boosting/climbing, vehicle "enter clipping" that skips a trigger, etc).
- [Bunnyhopping](https://developer.valvesoftware.com/wiki/Bunnyhopping) / [Bunnyhop](https://developer.valvesoftware.com/wiki/Bunnyhop) — speed-preserving jump timing; a scripted autohop only needs reliable per-tick jump timing, no memory write (see `input.*` below).
- [Surf](https://developer.valvesoftware.com/wiki/Surf) / [Surfing](https://developer.valvesoftware.com/wiki/Surfing) — strafing into a slope to gain speed; relevant if Volt ever adds a strafe-assist (auto-surf wish-angle calc using `view.angles`).
- [Left 4 Dead Wiki: Bugs](https://left4dead.fandom.com/wiki/Bugs) — L4D/L4D2-specific bug list (unmaintained, but closest to game-specific).
- speedrun.com L4D2 guides/forums — mention a "speedglitch" and a "god mode glitch" triggered by voting during a map load; no technical writeup found, would need more digging on speedrun.com itself.

Takeaway: most "exploits" here are movement-timing tricks a script can automate
client-side (bunnyhop timer, auto-strafe for surf) rather than memory-write cheats, and
the vote/map-load god-mode glitch is a lead worth chasing further on speedrun.com if
wanted, not confirmed here.

## Editor ideas (Volt side)

- Generate Monaco completions and hover from the `API` array in `src/luadoc.ts`, so docs and editor share one source. [Metastruct/gmod-monaco](https://github.com/Metastruct/gmod-monaco) is a working reference.
- StyLua WASM formatter ([arnoson/stylua-wasm](https://github.com/arnoson/stylua-wasm)) on a shortcut.
- Optional Vim mode ([brijeshb42/monaco-vim](https://github.com/brijeshb42/monaco-vim), MIT).
- Multiple tabs, autosave, snippets folder, hot reload on save.
