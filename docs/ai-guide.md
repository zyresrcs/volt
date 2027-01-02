# Volt guide for an AI assistant

Read this first. It explains what every part does, how to use it safely and the traps already found. The reference lists are separate: `volt_api` (functions), `volt_cvars` (console variables and commands) and `volt_api_section` (a whole section).

## 1. What this is

Volt runs Lua scripts inside Left 4 Dead 2. A small host DLL (`menu.dll`) is injected into `left4dead2.exe`. It embeds a sandboxed Lua 5.4 and executes your code on the **game thread** once per frame (stage 5 of FrameStageNotify). You talk to it through a loopback TCP bridge (`127.0.0.1`, per-session token in `%LOCALAPPDATA%\L4D2Lua\session.json`). The Volt app and this MCP server are two clients of the same host; both can be attached at once.

Scope: **offline / self-hosted only.** The injector does not check how the game was started (no `-insecure` requirement), so this rule is yours to keep: never suggest using it on a server you do not own.

## 2. Tools you have

| Tool | Use |
|---|---|
| `volt_status` | First call. Shows whether the bridge is connected, the host build, whether a map is loaded, the max player slots and the local player index. |
| `volt_inject` | Inject the host into the running game (needs exactly one `left4dead2.exe` running). |
| `volt_run` | Run a Lua chunk. Returns ok/error plus every line printed meanwhile. |
| `volt_run_file` | Run a script by name from `F:\Projects\L4D2Lua\scripts` (saved user scripts) or `F:\Projects\L4D2Lua\tests` (for example `self_test.lua`). |
| `volt_output` | Tail of everything the game printed, including output of callbacks that outlive a run. |
| `volt_reset` | Drop the Lua state (all globals and callbacks). |
| `volt_unload` | Unload the host. `quit_game=true` also kills the game: only if the user asked. |
| `volt_guide` | This document (by topic). |
| `volt_api` | Search the function reference. |
| `volt_api_section` | List sections or read one whole section. |
| `volt_cvars` | Search the 4,528 console variables and commands with defaults, flags and help. |

## 3. The three API families

> **Ask first: host or server?** Before you write any script, ask the user where it will run. **Host** means a listen server they run themselves: the server engine (`server.dll`) is in the same process, so `sv.*` natives work. **Server** means a game they join: only the client engine (`client.dll`) is there, so only the client API works and `sv.*` does nothing. They are different engines with different data, so a script for one is not valid for the other. If the user does not say, ask; do not guess.

**Client scripting API** (always available): `print`, `warn`, `on("frame"|"map"|"createmove"|"chat", fn)`, `off`, `game.*`, `ent.*`, `netvar.*`, `cvar.*`, `cmd.*`, `engine.*`, `view.*`, `input.*`, `ui.*`, `draw.*`, `nav.*`. It reads the client's copy of the world. `ent.get(i, "m_iHealth")` reads a networked property by name from the client entity; `ent.set` only changes the local copy (a remote server keeps the real value; on your own listen server the server value wins on the next update).

**Server natives** `sv.<Class>.<Function>` (only while hosting a listen server): 373 natives of server.dll's VScript surface (`CBaseEntity`, `CTerrorPlayer`, `CDirector`, `CNavMesh`, `TerrorNavArea`, `CNavLadder`, `Convars`, `CEntities`, `CNetPropManager`...). They change the real game state.

**Engine interface** `engine.*`: wrappers over the client engine's vtable (`VEngineClient013`): time, level name, player info, demo state, pause, split screen. The full 180-slot table is in `api_engine.md`; 31 slots are unnamed because their bodies give no evidence.

## 4. Calling conventions you must respect

* **Entities** are passed as their entity index (an integer) as the first argument `self`: `sv.CBaseEntity.GetHealth(i)`. `0` is the world.
* **`CTerrorPlayer` natives take players only** (survivors, infected players, bots with a player entity). Never call them with a common infected or any other entity: that is a type confusion.
* **Vectors** are passed as three numbers and returned as three numbers: `x, y, z = sv.CBaseEntity.GetOrigin(i)`; `sv.CBaseEntity.SetOrigin(i, x, y, z)`.
* **Handles.** Natives that return an entity return its index. Natives that return a navigation area, ladder or similar return a **script handle** (an integer). Pass that same integer back as an argument or as `self` (`sv.TerrorNavArea.GetCenter(area)`, `sv.CNavMesh.NavAreaTravelDistance(a, b, 5000.0)`). Do not do arithmetic on it. An invalid handle is refused with a message, not dereferenced.
* **Natives return `nil, "reason"`** when refused or unavailable (`refused:`, `unsupported:`, `Director not ready (load a map)`). Check for `nil`.
* **Server-only entities** (for example `sky_camera`) have no networked index: you get a raw handle you can pass back, but `ent.*` does not know them.
* **Booleans** are real booleans; **floats** need a decimal point in your head (`1000.0`), Lua converts them either way.
* Strings returned by natives are copied; you never hold engine memory.

## 5. Things that look like bugs but are not

* Right after a map (re)loads, the client's `origin` and `view.angles` read `0,0,0` for a while. Wait about 90 frames after the `map` event.
* The client copy of a server value lags by a network tick. After a write with `sv.*`, read it back with the **server** getter (`sv.CNetPropManager.GetPropInt`, `sv.CTerrorPlayer.EyeAngles`) in the same call, not with `ent.get`.
* Measure durations with `engine.time()`, not frame counts: the game can run at 600 fps.
* `CDirector.SetHoldoutCooldownEndTime` only has an effect while the holdout timer is running.
* `SwitchToItem` returns `false` even when it worked: check the active weapon instead.
* `GiveAmmo` does nothing for a pistol (infinite reserve) and a full reserve stays capped; lower the reserve first to see it.
* `GiveUpgrade(id)` / `RemoveUpgrade(id)` act on the **active weapon**: `m_upgradeBitVec` gets bit `1<<id`.
* `CBaseEntity.Kill` on a survivor bot deletes it outright (no death model). To kill something properly use `sv.CBaseEntity.TakeDamage(i, 1000.0, 0, attacker)`; then `sv.CTerrorPlayer.ReviveByDefib(i)` can bring a survivor back.
* `FindNavAreaAlongRay` returns an area only when the ray **starts inside** an area.
* `GetPlaceName` is `nil` on maps without place data; `SetPlaceName` only accepts names already in the map's place list.
* `sv.CTerrorPlayer.Stagger` pushes players away from the point you pass (a position, not a direction).

## 6. Refused natives and their replacements

Thirteen natives fill a VScript table object that Lua cannot build; passing anything else would corrupt memory, so the host refuses them. Use the Lua helpers instead (all in `nav.*`):

| Refused | Use |
|---|---|
| `CNavMesh.GetAllAreas`, `GetNavAreasFromBuildPath`... | `nav.all_areas([start[, limit]])` |
| `TerrorNavArea.GetAdjacentAreas` | `nav.adjacent(area[, dir])` |
| `CNavMesh.GetNavAreasInRadius` | `nav.in_radius(x, y, z, radius)` |
| `CNavMesh.GetAreasWithAttributes` | `nav.with_attributes(mask)` |
| `CNavMesh.GetAllLadders` | `nav.ladders()` |

## 7. Working rules for live testing

The user is usually **playing** while you test. Be conservative.

1. **Ask whether the script is for the host (listen server) or for a server they join** (see section 3). Write only for that target.
2. Start with `volt_status`. If `ingame` is false, nothing in `sv.*` will work yet.
3. Prefer reads. When you must write, change one thing, read it back from the server side, then restore the original value in the same script.
4. Test **one native at a time**. Never loop over native names to "see what happens": two game crashes were caused by calling natives with a wrong signature.
5. Never call `sv.*` with guessed argument shapes. If a function is not in `volt_api`, it is not wired.
6. Keep scripts finite. The host has an instruction budget per run; long work belongs in an `on("frame")` callback that does a slice per frame and calls `off(id)` when done.
7. Always remove callbacks you register (`off(id)`) or call `volt_reset` at the end.
8. Use `print` for results; end a script with a recognisable marker line so you know it finished (`print("DONE:mytest")`).
9. Do not run destructive things on the user's session (killing the team, warping everyone) unless asked, and restore positions afterwards with `SetOrigin`.
10. Do not edit or overwrite `menu.dll` while it is loaded; unload first (`volt_unload`), replace, then `volt_inject`.

## 8. Recipes

Read the local player:
```lua
local me = game.local_index()
print(sv.CBaseEntity.GetHealth(me), sv.CBaseEntity.GetOrigin(me))
```

All survivors and their health:
```lua
for i = 1, game.max_clients() do
  if ent.valid(i) and sv.CBaseEntity.GetClassname(i) == "player" then
    print(i, sv.CBaseEntity.GetHealth(i))
  end
end
```

Nearest nav area and its neighbours:
```lua
local x, y, z = sv.CBaseEntity.GetOrigin(game.local_index())
local area = sv.CNavMesh.GetNearestNavArea(x, y, z, 300.0, false, false)
print(sv.TerrorNavArea.GetID(area), #nav.adjacent(area))
```

Draw something every frame:
```lua
local id = on("frame", function() ui.clear(); ui.begin("w", "Hello"); ui.text("hi"); ui.finish() end)
-- later: off(id)
```

Find a console variable and read it: `volt_cvars` with `query="sv_gravity"`, then `print(cvar.get_string("sv_gravity"))`.

Run the regression test: `volt_run_file` with `name="self_test.lua"` (it lives in `F:\Projects\L4D2Lua\tests`; saved user scripts are in `scripts`); it is read-only and prints `---- N PASS, N WARN, N FAIL ----`.

## 9. Console variables and commands

`volt_cvars` searches the catalog (client.dll, engine.dll and server.dll static constructors). Each row has `name`, `kind` (`var` or `command`), `default`, `flags` (FCVAR names: `CHEAT` needs `sv_cheats 1`; `HIDDEN`/`DEVELOPMENTONLY` are not shown in the game's own console), `help` and `from` (which module defines it). Run a command with `cmd.client("name args")` (one plain command per call, no `;` or newlines); `cmd.server` sends it to the server.

## 10. Where the facts come from

Everything was derived from IDA on the user's own `server.dll`, `client.dll` and `engine.dll` and then checked live against the running game. The reference marks the evidence level for engine slots. If a function is missing from the reference, do not assume it exists.

## 11. The in-game menu and the user command

### The in-game menu
`Insert` opens the Volt menu, drawn by `menu/ui_menu.inc`. Look = the Volt app's own theme (`src/styles.css`): a flat `#0f0f0f` panel, label text `rgb(100,100,100)`, hairlines `rgba(255,255,255,.07)`, fills `.05`, 6-8 px radii, the bolt with a white bottom half and a grey top half, status pills like the app's `.status-pill` (tinted fill, plain text), no accent colours and no boxed cards. The WHOLE game frame behind it is blurred very lightly (a Kawase blur of the backbuffer at half size, strength `game.menu_blur(on, amount)`, default 0.3); it is drawn first so scripts' shapes stay on top. The game leaves `D3DSAMP_SRGBTEXTURE` on for sampler 0 at Present (logged: 1), which sinks the shadows of every ImGui texture (the blurred backdrop looked far darker than the real frame); the menu forces it off before drawing and restores it after. Tabs: Checks, Game, Names, Autoload (a switch per script of the scripts folder: the switched-on ones run by themselves, in order, the first tick you are inside a map after injecting and again after a Lua reset; saved in %LOCALAPPDATA%\\L4D2Lua\\autoload.txt, one file name per line, editable by hand; 'run' starts one now; implemented in menu/autoload.inc), see also Names (yellow / vertical / plain name, six style transforms (spaced, dotted, fullwidth, circled, reversed with U+202E, invisible with U+3164 - whether the glyphs show depends on the game's chat font, not verified) and "Restore my name" which asks Steam for the persona name; chat colour bytes \x01-\x07 in a name do nothing, only the carriage return gives the yellow line and it also costs one blank chat line per CR, minimum 1), Threads, Levels, Log, About; the search box filters rows. It adapts to the game window size. Presentation only: the data are the same snapshots the old test bench used. `BeginChild` must always be paired with `EndChild` even when it returns false (an assert in imgui.cpp killed the game once because of that).

### The user command in Lua

`on("createmove", function(cmd) ... end)` runs once per command, after the game fills it in and before it is sent, with `cmd` a table: `number`, `tick`, `pitch`, `yaw`, `roll`, `forward`, `side`, `up`, `buttons`, `impulse`, `weapon`, `subtype`, `seed`, `mousedx`, `mousedy`, `frametime`, `silent`. Change the fields and the changes are sent. Button bits: 1 attack, 2 jump, 4 duck, 8 forward, 16 back, 32 use, 512 move left, 1024 move right, 2048 attack2, 8192 reload. `cmd.seed` is 0 at that point (the engine fills it in after the hook): use `ucmd.seed(cmd.number)`. Commands numbered 0 are the engine's mouse-sample dummies and are skipped. A callback may remove callbacks and may fail; failing removes only that callback. Details of the engine side: `docs/CL_Move.md`.

Two facts that matter when you write scripts:

* Buttons (`+attack`, `+jump`...) sent with `cmd.client` only reach the game while the **game window is the active window**; with another window in front they are ignored. Check this first when a firing or movement test shows zero.
* `cvar.set` writes the **numeric** value and skips the change callback; `cvar.get` and `cvar.info(name).value` follow it, but `cvar.get_string` and `cvar.info(name).string` keep the old text. Use `cmd.client("name value")` when you need the engine's normal path.
* Many of these variables are cheat-flagged: on a listen server you host, run `sv_cheats 1` first.

## 12. Chams

`chams.*` colours models through a hook of `IVModelRender::DrawModelExecute`. Call `chams.enable(true)` once, then every frame call `chams.clear()` and `chams.set(index, vr,vg,vb, hr,hg,hb, va, ha, through_walls)` for each entity to colour (the entry expires after 400 ms). Use `chams.rule("models/infected/common", ...)` for models that are not matched by entity index. Facts that matter:

* Players are matched by entity index; special infected classes are named `Hunter`, `Smoker`, `Charger` and so on, so use `ent.team` and `ent.zombie_class`, not the class name.
* Common infected skip `DrawModelExecute` while the engine's fast path is on. `cvar.set("cl_modelfastpath", 0)` makes them reach the hook (measured: 10,357 draws); set it back to its old value when chams is off.
* The viewmodel arms and the held weapon are `CTerrorViewModel` entities: pass their index to colour them.
* `chams.material(1)` lit, `chams.material(2)` flat. The behind-wall pass is always flat and translucent.
* `chams.unreadable()` reports the models the hook could not read a path for.
* Needs the host built from `menu/chams.inc`; a host without it has no `chams` table. Removed on Unload.
