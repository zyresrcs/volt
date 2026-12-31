# Volt guide for an AI assistant

Read this first. It explains what every part does, how to use it safely and the traps already found. The reference lists are separate: `volt_api` (functions), `volt_cvars` (console variables and commands) and `volt_api_section` (a whole section).

## 1. What this is

Volt runs Lua scripts inside Left 4 Dead 2. A small host DLL (`menu.dll`) is injected into `left4dead2.exe`. It embeds a sandboxed Lua 5.4 and executes your code on the **game thread** once per frame (stage 5 of FrameStageNotify). You talk to it through a loopback TCP bridge (`127.0.0.1`, per-session token in `%LOCALAPPDATA%\L4D2Lua\session.json`). The Volt app and this MCP server are two clients of the same host; both can be attached at once.

Scope: **offline / self-hosted only.** The DLL only loads into a game started with `-insecure`. Never suggest using it on a server you do not own.

## 2. Tools you have

| Tool | Use |
|---|---|
| `volt_status` | First call. Shows whether the bridge is connected, the host build, whether a map is loaded, the max player slots and the local player index. |
| `volt_inject` | Inject the host into the running game (needs exactly one `left4dead2.exe`, started with `-insecure`). |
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

**Client scripting API** (always available): `print`, `warn`, `on("frame"|"map"|"createmove"|"chat", fn)`, `off`, `game.*`, `ent.*`, `netvar.*`, `cvar.*`, `cmd.*`, `engine.*`, `view.*`, `input.*`, `ui.*`, `draw.*`, `nav.*`. It reads the client's copy of the world. `ent.get(i, "m_iHealth")` reads a networked property by name from the client entity; `ent.set` only changes the local copy (a remote server keeps the real value; on your own listen server the server value wins on the next update).

**Server natives** `sv.<Class>.<Function>` (only while hosting a listen server): 360 functions of server.dll's VScript surface (`CBaseEntity`, `CTerrorPlayer`, `CDirector`, `CNavMesh`, `TerrorNavArea`, `CNavLadder`, `Convars`, `CEntities`, `CNetPropManager`...). They change the real game state.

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

1. Start with `volt_status`. If `ingame` is false, nothing in `sv.*` will work yet.
2. Prefer reads. When you must write, change one thing, read it back from the server side, then restore the original value in the same script.
3. Test **one native at a time**. Never loop over native names to "see what happens": two game crashes were caused by calling natives with a wrong signature.
4. Never call `sv.*` with guessed argument shapes. If a function is not in `volt_api`, it is not wired.
5. Keep scripts finite. The host has an instruction budget per run; long work belongs in an `on("frame")` callback that does a slice per frame and calls `off(id)` when done.
6. Always remove callbacks you register (`off(id)`) or call `volt_reset` at the end.
7. Use `print` for results; end a script with a recognisable marker line so you know it finished (`print("DONE:mytest")`).
8. Do not run destructive things on the user's session (killing the team, warping everyone) unless asked, and restore positions afterwards with `SetOrigin`.
9. Do not edit or overwrite `menu.dll` while it is loaded; unload first (`volt_unload`), replace, then `volt_inject`.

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

## 11. Feature map: what the big L4D2 cheat menus offer, and what Volt gives you

Compared against the full menu of an existing L4D2 cheat DLL (about 600 options). Status: **ok** = works here and was checked in game; **recipe** = the pieces exist but the script was not run; **no** = not possible with this host; **not provided** = left out on purpose (it acts on other players or hides from detection). Everything here is for offline, `-insecure` use.

| Feature | How to do it here | Status |
|---|---|---|
| No recoil and no spread | `scripts/norecoil_nospread.lua`, the cheat's own method: in `on("createmove")` subtract `ucmd.shared_random("CTerrorGun::FireBullet HorizSpread"/"VertSpread", -s, s, ucmd.seed(cmd.number))` (s = `weapon.spread(w)`) and the view punch from the command's angles while the fire button is down. The seed matches the engine's on every command checked; the corrections were measured (about 2.5 degrees on average for a pistol). Where the bullets land was not measured. Zeroing `weapon.set_spread` on the client, as an older script did, does not change what the server uses | ok |
| Rapid fire | `scripts/rapidfire.lua` v2, built on `net.multimove(n)` (Heaven's normal Rapid Fire, see `HEAVEN-SUPREMACY-ANALYSIS.md`). Hold the fire bit on EVERY command (flipping it gave 0 shots) and write the weapon's `m_flNextPrimaryAttack` / `m_flNextSecondaryAttack` and the player's `m_flNextAttack` back to `m_nTickBase/30` every frame and for 0.5 s after release (otherwise the weapon stays locked for minutes). Measured on a pistol: VALUE 3 60 shots/s, 8 240, **20 420**, 40 419, 60 122, 100 34. Game window must be active | ok |
| Speedhack as the cheat does it | `scripts/speedhack.lua`: `net.multimove(n)` while a key is held; the player's clock and movement run `n + 1` times faster (n=2: 2.2 times the distance in 2 s) | ok |
| Speedhack (whole world) | `cvar.set("host_timescale", 2)`; the variable is cheat-flagged and affects enemies too. Read it back with `cvar.get` | ok (value set and read back) |
| Aimbot, silent aim | `scripts/aimbot.lua` v2: `on("createmove")`, head then chest bone (`sv.CBaseAnimating.GetBoneOrigin`), **line-of-sight check with `trace.visible`**, priority fov / dist / special, smoothing, silent (`cmd.silent`), lead, recoil, autoshoot, FOV circle. Checked on a bot: final angles within 0.001 degrees of the head bone. Triggerbot v2 (`scripts/triggerbot.lua`: `trace.entity` clips the view ray against the target's hitboxes and `trace.line` checks the map, hit groups selectable; head 1, chest 2, stomach 3 detected on a bot), auto clicker (`scripts/autoclicker.lua`, 15 clicks/s max = 30 commands/s) | ok |
| Silent aim, movement correction | `cmd.silent = true` sends the angles without turning the camera; rotate `cmd.forward`/`cmd.side` by the yaw change to keep the keys pointing the same way (the scripts do) | ok |
| ESP / wallhack, spectator list | `scripts/esp.lua`: boxes, names, health bars, distance, snaplines for survivors, special infected, tank, witch and commons; colour = visible or behind a wall (`trace.visible`); settings window; F7 hides it; spectator list from `m_iObserverMode` / `m_hObserverTarget` (the way Heaven does it). Drawn with `draw.esp` (world-anchored, projected when the frame is presented: `view.w2s` in a frame callback is one frame old and made boxes trail the camera). Several scripts can draw at once (the first one in a frame clears the shared queue). The client glow cannot be switched on by writing `m_Glow.*` (accepted, never drawn): see the analysis doc | ok |
| Glow (survivors, special infected, commons, witch, tank, weapons) | `ent.set(i, "m_Glow.m_iGlowType", 3)`, `m_Glow.m_glowColorOverride` (packed colour), `m_Glow.m_nGlowRange` (0 = unlimited) on the client copy. Writes were accepted and stayed set; the on-screen result was not checked | recipe |
| Chams, hand/weapon/screen chams, custom materials and textures, custom models, particles | Needs the material system and render hooks | no |
| Fullbright, fog, field of view, viewmodel field of view, aspect ratio, hide viewmodel/HUD, third person | Variables: `mat_fullbright`, `fog_override` + `fog_enable`/`fog_color`/`fog_start`/`fog_end`/`fog_maxdensity`, `fov_desired`, `viewmodel_fov`, `r_aspectratio`, `r_drawviewmodel`, `cl_drawhud`, `c_thirdpersonshoulder` + `cam_idealdist` | ok for `fov_desired`, `viewmodel_fov`, `mat_fullbright`, `r_drawviewmodel`, `cam_idealdist`, `sv_gravity`, `host_timescale` (set and read back); the rest exist in the catalog |
| Night mode, sky colour, custom skybox, world colour | Not checked | no |
| Kill sound, hit sound | `events.listen("player_death", {...})` + `on("event")` would carry them (the listener works, `player_say` is checked live); `weapon_fire` never arrived with either listener type, other events were not tried | untested |
| Bunny hop and auto strafe | `scripts/bhop.lua` (the cheat's logic): press jump only on the tick you touch the ground, release in the air; in the air set forward 0 and side +-450 from how the mouse turns. Measured: 6 jumps in 4 s with the key held, against 1 by default. The strafe gain needs mouse turning and was not measured | ok |
| Auto pistol | `scripts/autopistol.lua`: flip the fire bit on alternate commands while the key is held. A held fire bit on a pistol gave 0.3 shots/s, with the script 7.7 | ok |
| Teleport, noclip, god mode | `sv.CBaseEntity.SetOrigin` (checked), commands `noclip` and `god` (cheat-flagged, host) | ok |
| Airstuck | `scripts/airstuck.lua`: gravity 0 and velocity 0 each frame while the key is held. It holds you nearly still but you still drift down about 14 units per second. The cheat's own version skips the network sequence number, which only works against a remote server | recipe, approximate |
| No fall / no smoker / no hang damage | Damage cannot be intercepted; use `god` | no |
| Walkbot on the navigation mesh | `nav.*`, `sv.CNavMesh.NavAreaBuildPath`, `NavAreaTravelDistance`, then `cmd.client("+forward")` and `view.set_angles` | recipe |
| Script manager, editor, console, config manager | Volt itself: script list, editor, Output and Terminal | ok |
| Fake lag, lag exploit, choke, charger turn | Writing the network channel is not exposed | no |
| Chat spy | `scripts/chatspy.lua`: `on("chat", fn(m))` with `m.name`, `m.text`, `m.userid`, `m.index`, `m.event`. The host registers a client-side listener for the game events `player_say` / `player_chat` (`menu/chat.inc`, layout checked in IDA, refuses on another build); callbacks run on the game thread, never inside the engine's dispatch. The listener registered on a build check; a real chat line has not been seen yet | recipe, registers |
| Chat spammer | `scripts/chatspam.lua`: `say` / `say_team` through `cmd.client` every `INTERVAL` s | recipe |
| Name stealer | `scripts/namesteal.lua`, the method of Heaven and Supremacy (read in their DLLs): `setinfo name "<name>"` + zero-width space (U+200B; Supremacy alternates one and two), on a key or every `AUTO` s, modes everyone / enemies / teammates. `name "x"` is ignored in this build, `setinfo name` works. An exact copy is renamed `(1)Name` by the engine. Tested with bots | ok |
| Name effects (yellow, vertical) | `scripts/namefx.lua` + host `cmd.set_name(s)` (allows carriage return and chat colour bytes 1..7, which `cmd.client` refuses). Carriage returns in the name make the chat line yellow instead of the team colour (`\r\r\rName`); one character per line with `\r` between letters stacks the name vertically (`Z\r\r\ry\r\r\r...`). Both seen on screen. Supremacy's "Name Spam" is the same trick (Plain / Vertical); Heaven's "silent" steal (`SILENT` in `namesteal.lua`) sends `cmd.say` of 100 `\r` 0.08 s after the rename, which pushes the "changed name to" notice out of the chat (checked on screen) | ok |
| Coloured chat lines | `scripts/chatcolor.lua` + host `sv.client_print(dest, text[, player])`: the server's `UTIL_ClientPrintAll` / `UTIL_ClientPrint` (server.dll RVA 0x207C60 / 0x207CC0, what VScript's `ClientPrint` calls; prologues checked before every call). dest 1 notify, 2 console, 3 chat, 4 centre. The chat colour bytes `\x01` beige, `\x03` green, `\x04` orange, `\x05` olive survive (a normal `say` strips them). Shows as a server line, not as a message from you. Chat to everyone and to one player seen on screen; centre not seen | ok |
| Anti-aim (HvH) | `scripts/antiaim.lua`: the angles the server sees differ from the camera (jitter / spin / back / sideways, pitch down / up / zero), camera untouched (silent), movement keys rotated, stands down while you shoot or use. Checked: server eye angles (89, -72.2) while the camera stayed (0.5, 72.8) | ok |
| Fake lag | `scripts/fakelag.lua` + `net.fakelag(n)` (Heaven's method: clear CL_Move's bSendPacket for n commands). Verified: 72 held / 18 sent with n=4, choked count cycling 0..4. Off while rapid fire runs | ok |
| Hit log | `scripts/hitlog.lua` from `player_hurt_concise` (`player_hurt` and `weapon_fire` do not arrive) | ok |
| Mods Online | `game.mods_online(true)`: Heaven's one byte engine.dll patch (RVA 0x5596F, 0x5D to 0x5E). Patch and restore verified, visible effect not verified | ok (effect unverified) |
| Anti-OBS | Heaven has a second ESP config that differs on a screen capture. Not implemented: it hides the overlay from recordings. F7 in esp.lua is a plain hide key | not provided |


### The in-game menu
`Insert` opens the Volt menu, drawn by `menu/ui_menu.inc`. Look = the Volt app's own theme (`src/styles.css`): a flat `#0f0f0f` panel, label text `rgb(100,100,100)`, hairlines `rgba(255,255,255,.07)`, fills `.05`, 6-8 px radii, the bolt with a white bottom half and a grey top half, status pills like the app's `.status-pill` (tinted fill, plain text), no accent colours and no boxed cards. The WHOLE game frame behind it is blurred very lightly (a Kawase blur of the backbuffer at half size, strength `game.menu_blur(on, amount)`, default 0.3); it is drawn first so scripts' shapes stay on top. The game leaves `D3DSAMP_SRGBTEXTURE` on for sampler 0 at Present (logged: 1), which sinks the shadows of every ImGui texture (the blurred backdrop looked far darker than the real frame); the menu forces it off before drawing and restores it after. Tabs: Checks, Game, Names, Autoload (a switch per script of the scripts folder: the switched-on ones run by themselves, in order, the first tick you are inside a map after injecting and again after a Lua reset; saved in %LOCALAPPDATA%\\L4D2Lua\\autoload.txt, one file name per line, editable by hand; 'run' starts one now; implemented in menu/autoload.inc), see also Names (yellow / vertical / plain name, six style transforms (spaced, dotted, fullwidth, circled, reversed with U+202E, invisible with U+3164 - whether the glyphs show depends on the game's chat font, not verified) and "Restore my name" which asks Steam for the persona name; chat colour bytes \x01-\x07 in a name do nothing, only the carriage return gives the yellow line and it also costs one blank chat line per CR, minimum 1), Threads, Levels, Log, About; the search box filters rows. It adapts to the game window size. Presentation only: the data are the same snapshots the old test bench used. `BeginChild` must always be paired with `EndChild` even when it returns false (an assert in imgui.cpp killed the game once because of that).

### The user command in Lua

`on("createmove", function(cmd) ... end)` runs once per command, after the game fills it in and before it is sent, with `cmd` a table: `number`, `tick`, `pitch`, `yaw`, `roll`, `forward`, `side`, `up`, `buttons`, `impulse`, `weapon`, `subtype`, `seed`, `mousedx`, `mousedy`, `frametime`, `silent`. Change the fields and the changes are sent. Button bits: 1 attack, 2 jump, 4 duck, 8 forward, 16 back, 32 use, 512 move left, 1024 move right, 2048 attack2, 8192 reload. `cmd.seed` is 0 at that point (the engine fills it in after the hook): use `ucmd.seed(cmd.number)`. Commands numbered 0 are the engine's mouse-sample dummies and are skipped. A callback may remove callbacks and may fail; failing removes only that callback. Details of the engine side: `docs/CL_Move.md`.

Two facts that matter when you write scripts:

* Buttons (`+attack`, `+jump`...) sent with `cmd.client` only reach the game while the **game window is the active window**; with another window in front they are ignored. Check this first when a firing or movement test shows zero.
* `cvar.set` writes the **numeric** value and skips the change callback; `cvar.get` and `cvar.info(name).value` follow it, but `cvar.get_string` and `cvar.info(name).string` keep the old text. Use `cmd.client("name value")` when you need the engine's normal path.
* Many of these variables are cheat-flagged: on a listen server you host, run `sv_cheats 1` first.


## 12. The script kit (scripts/ + Z) and its menu

Rebuilt from Heaven's and Supremacy's logic (see `HEAVEN-SUPREMACY-ANALYSIS.md`). Source in `L4D2Lua/work/src/*.lua`; `python work/build_scripts.py` writes `scripts/*.lua` (every script gets the shared `prelude.lua` in front because the sandbox has no `dofile`). All of them are in the autoload list (`%LOCALAPPDATA%\L4D2Lua\autoload.txt`), `zmenu.lua` last.

| Script | What it does | Checked live |
|---|---|---|
| `bhop.lua` | bunny hop (jump only on the ground command) + auto strafe from the mouse | loads; logic not measured this time |
| `silentaim.lua` | silent aim: head/chest bone (`sv.CBaseAnimating.GetBoneOrigin`), wall check `trace.visible`, fov, priority, smoothing when not silent, auto shoot | command angles 0.05 deg from the head of a bot treated as enemy, `silent` true, camera unchanged |
| `stealnames.lua` | name stealer (all / enemies / team, auto, ZWSP alternate, silent via 100 CR), yellow / vertical / plain name, restore | steal + restore seen in the chat |
| `spammessage.lua` | chat spam: messages separated by `|`, interval, newlines, team, random | line seen in the chat |
| `chatspy.lua` | `on("chat")` to a line in YOUR chat only (`sv.client_print`, like Heaven), an on-screen log, the console | `[spy]` line seen in the chat |
| `rapidfire.lua` | Heaven's rapid fire: `net.multimove(value)` 1..100, fire bit held, weapon timers rewritten from `m_nTickBase / 30` | ~75 shots/s counted from the client clip (older server-side measure: 420/s at 20) |
| `esp.lua` | boxes, health bars, names, distance, snaplines; survivors / specials / tank / witch / commons; **ghost infected** (`m_isGhost`) as its own group; spectator list | survivors seen on screen; the ghost group could not be exercised (no ghost infected offline) |
| `thirdperson.lua` | Heaven's third person (host `view.thirdperson`, sliders forward / right / up) | camera behind the player seen on screen |
| `antiaim.lua` | silent anti-aim (back / jitter / spin / sideways / random, pitch down / up / zero) + fake lag | server eye (89, 130.4) vs camera (16.8, -49.6); fake lag 24 held / 6 sent |
| `zmenu.lua` | the script menu | opened with Home, checkboxes, tabs, combo and text box worked |

**`Z`** (the prelude): `Z.reg(id, defaults)` settings table kept across reruns, `Z.update(cfg)` key + mode (hold / toggle / always), `Z.hook(id, event, fn)` one callback per script and event (a rerun replaces it), `Z.section(tab, id, title, fn)` adds controls to the menu, `Z.ui.*` widget helpers (check, slider, combo, key, mode, color, text), `Z.fixmove(cmd, deltaYaw)` movement correction, `Z.cut`, `Z.panic()`. The first script loaded clears the draw queue once per frame. Settings are not saved between sessions (the sandbox has no files).

**Menus.** Insert = the Volt panel (Checks, Game, Names, Autoload, Levels...). **Home = the script menu** (its own key, changeable in its Settings tab): drawn by `ui.*`, the host releases the mouse with `game.script_menu(true)` and draws no panel or blur. Insert closes whichever is open.

Added later: `triggerbot.lua` (trace.entity hit groups, delay), `autoclicker.lua`, `speedhack.lua` (net.multimove), `hitlog.lua` (player_hurt_concise), `misc.lua` (fov, viewmodel fov, aspect ratio, fullbright, mods online), and Supremacy's anti tracker inside `stealnames.lua` (random name every 0.5 s). Checked live: fov / fullbright set and restored, speedhack multimove 2, anti tracker name changes and the restore. Triggerbot and hit log load but were not fired at an enemy.

**Volt scripts panel.** Right-click a script: run in game, load automatically (writes `%LOCALAPPDATA%\L4D2Lua\autoload.txt`, the same file the host reads), category (stored in `%LOCALAPPDATA%\Volt\categories.json`), rename, duplicate, delete. Right-click a category header: load / run all, delete the category. Right-click the empty area: new script / new category. The list re-reads the folder, the categories and the autoload file by itself every 1.5 s (no refresh button). The scripts of the kit start in the category Main.

Third person, state after more testing: the camera and the viewmodel hide work; the local player's own MODEL is still not drawn in this build (UpdateVisibility is called every frame, `ShouldDraw` returns true for the local player like for the bots, the gate that stops the draw was not found). `esp.lua` therefore draws a bone skeleton (`ValveBiped.Bip01_*` through `sv.CBaseAnimating.GetBoneOrigin`, lines with `draw.world_line`) on every player including yourself in third person. Triggerbot checked live against a bot treated as enemy (silent aim on it): 15 of 30 commands carried the fire bit. Hit log: `player_hurt_concise` did not arrive in the last test because TakeDamage did not change the bot's health on the test map (tumtara), so it stays unverified this time.


**Rapid fire, measured again (pistol, 585 fps without it).** Server shots/s by `net.multimove(n, true, true, true)`: n=4 90 shots (545 fps), 8 239 (514), 12 360 (464), 16 **419 (441 fps)**, 20 418 (385 fps). The plateau is 419 = 14 commands per server tick x 30: the server processes about 14 user commands per tick from one packet, so more extra commands only cost frames. `rapidfire.lua` now defaults to 16. The frame cost is mostly the server firing 419 bullets/s; the Lua cost was cut with `force_fire` (fire bit set natively on every command) and `lua_once` (one Lua dispatch per frame instead of n + 1: 324 fps -> 385 fps at n=20). Not exceeded: no way found to get more than ~14 processed commands per tick.

**Speedhack.** Heaven has two: its own in `ClientMode::CreateMove` (counter = max(value, 0.06 / tick interval + 0.5), i.e. at least 2, it also scales a frame-time field of the player by (interp * count + 1)) and "Hannibal Speed" in the CL_Move hook (counter += value, nothing else). `speedhack.lua` follows Heaven's: `net.multimove(max(value, 2), true, false, true)`. The frame-time field scaling was not reproduced (its meaning was not worked out). Measured with forward held for 1.2 s: 9 units, n=2 46 units, n=4 155 units.

**Aimbot additions.** No spread / no recoil, from Heaven's CreateMove (when the fire bit is set: pitch -= HorizSpread + punch.x, yaw -= VertSpread + punch.y, roll -= punch.z; spread from `weapon.spread`, seed `ucmd.seed(cmd.number)`). Checked: 30 commands, average 1.18 deg correction, silent. Target lead (`predict`, `lead` seconds) for fast targets: the server hits the hitbox where the target is one tick later. The jockey misses could not be tested (z_spawn did nothing on this map), the lead is the fix for a fast, jumping target but it is unverified on a real jockey.

**Round 3 (rapid fire, speedhack, aimbot).** Rapid fire: the real reason it felt slow was the magazine (15 rounds go in ~36 ms at 419 shots/s and the reload interrupts), so `rapidfire.lua` now keeps the clip full while it fires (`ammo`, default on). Capping the choked-command count written per packet (`net.multimove(..., cap)`) did not raise the 14-commands-per-tick limit: n=24/32 stayed at 419 shots/s and n=48 dropped to 172. Speedhack: the old Heaven-style one (extra commands) stutters and desyncs weapons; `speedhack.lua` now defaults to `method = "smooth"`, which writes the game's own `m_flLaggedMovementValue` (the adrenaline multiplier, client and server agree): measured 196 u/s at 1.0 and 440 u/s at 2.0. `speed.set` (speed.inc) did nothing in this session (m_flMaxspeed stayed 220), so it is not used. Aimbot: the default key is now `none` (always on while the master checkbox is on) because a held Alt may never have reached the game; no spread / no recoil no longer depend on the aim key (they apply to every shot while the aimbot checkbox is on). The silent aim itself was re-verified on a bot (command angles 24.63 deg yaw, camera 4.51 deg, silent).

**Round 4.** Jockey: its skeleton has no `ValveBiped.Bip01_*` bones (`LookupBone` returns -1; bones 0..10 are the body, bone 4 is the highest = head), so the aimbot fell back to origin + 62 and shot over it. `silentaim.lua` now uses the highest bone of the skeleton when the head bone is missing (chest = halfway to the feet). Anti-aim: the aimbot measured its FOV from the command angles, which anti-aim had already turned 180 degrees, so it found no target; it now uses `view.angles()`, and anti-aim stands down on commands where the aimbot has a target (`Z.aim_frame`). The FOV circle drew with an invalid radius for FOV above 90, the error removed the aimbot's frame callback (so `c.on` never updated again): every `Z.hook` callback now runs in `pcall` and prints the error (at most once per 2 s) instead of being removed, and the circle is clamped. No recoil now also zeroes the camera punch every frame (`view.set_punch(0,0,0)`, the visual part, like Heaven's NoVisualRecoil) besides subtracting the punch from the command. Speedhack `smooth` goes to 10: open floor 1.0 = 221 u/s, 4.0 = 357, 6.0 = 607, 10.0 = 1081. Test setup on tumtara: buttons `Spawner_btn_ci-si_*` (CBaseButton, e.g. entity 534 = jockey); move next to it with `sv.CBaseEntity.SetOrigin`, aim at it and send the use bit (32) from a createmove callback. Verified: two jockeys (650 hp) went to 93 hp in 4 s with the aimbot (autoshoot, no spread, no recoil) and anti-aim spin on.

**Round 5: Heaven's no spread / no recoil, ragebot, slow rapid fire.**
Heaven's logic (`sub_10101180`, its CreateMove hook, two copies of the same block): with the fire bit set and the use bit clear, not reloading (`CBaseCombatWeapon::m_bInReload`), not hanging from a ledge or a tongue, it writes the command's seed into the engine's prediction seed, reads `X = *(float*)(weapon + 0xD0C)` (what `weapon.spread` reads) and does `cmd.pitch -= SharedRandomFloat("CTerrorGun::FireBullet HorizSpread", -X, X, 0) + punch.x`, `cmd.yaw -= SharedRandomFloat("... VertSpread", -X, X, 0) + punch.y`, `cmd.roll -= punch.z`, punch = the local player's `m_vecPunchAngle` (player + 0x1204). `NoRecoil` has no code behind its flag; `NoVisualRecoil` is a separate small function. `silentaim.lua` already did the same; what made it fail: it only ran inside the target branch, then only while the aim key was held, and finally the visual-recoil line zeroed the punch before the correction read it. Now the real punch is remembered (decayed over 0.2 s) and used. Measured with the server's `bullet_impact` event (`events.listen("bullet_impact", {"userid","x","y","z"}, true)`, server side works, the client side never delivers) at 270 impacts per run, rapid fire n=6, pistol, 1376 units from a wall: plain 1.49 deg rms, no spread only 0.39 deg, no spread + no recoil 0.35 deg. The remainder is the spread that grows with each of the many commands per frame, the client copy of the spread only updates once per frame.
`ragebot.lua` (tab Ragebot): 180 degree FOV, hitscan over head / chest / stomach+pelvis / limbs taking the first visible point, multipoint around the head, lead for moving targets, priority (threat, closest, lowest health, fov), target lock, silent aim, auto shoot (alternating fire bit for semi-auto weapons), auto reload, stop while shooting, no spread, no recoil, optional rapid fire only while there is a target, draws the target. Checked: it killed a jockey (325 hp) in under 4 s with a pistol. `rapidfire.lua` has a slow mode: `limit` + `rate` (shots per second): measured rate 15 -> 24 shots/s, 40 -> 45, 100 -> 90, 200 -> 225.


**Round 6.** No recoil (the part that moves the camera): `view.set_punch` every frame did not stop the kick, because the game adds the punch again when it builds the camera. Heaven hooks `C_BasePlayer::CalcPlayerView` and zeroes the punch only during that call: `view.no_visual_recoil(on)` does the same (signature `55 8B EC 83 EC 1C 53 56 8B F1 8B 0D ? ? ? ? 8B 01 8B 50 38 57 FF D2 84 C0 75 0D`, 8-byte inline hook). Measured with a fixed world point projected each frame while firing: 10.2 px of vertical movement without it, 0.0 px with it. The bullets' punch is still read with `view.punch()` for the no spread correction. Ragebot rapid fire never ran: it checked `game.frame() - tgt_frame <= 2` but commands (and so target picks) happen 30 times per second while frames run at 400+, and it did not unlock the weapon timers; it is time-based now (target seen in the last 0.25 s), unlocks the timers and keeps the magazine full. Rapid fire: the real limit is 15 new commands per packet (4 bits), so the useful maximum is 14 extra commands: default 14. Extra 'gate' (net.multimove 6th argument, runs the extras at most N times per second) gave no fps gain, and turning tracers, decals, muzzle flash and shell ejection off while firing gave none either (408/430/425/418 fps); the cost is the server processing 419 bullets per second, not Lua or effects. Anti-aim: yaw static / back / jitter / random jitter / spin (30..5000 deg/s) / sway / sideways switch / 3-way / random, pitch down / up / zero / jitter / random / sine, optional 'relative to the nearest enemy', 'only while standing', pause while using; every mode produced different server eye angles while the camera stayed put.

**Round 7.** Ragebot: with "Stop moving when a target is found" on, rapid fire now waits until the measured horizontal speed (distance over the last 0.1 s) is below 25 u/s; the stop option and "Ignore commons for rapid fire" sit right above the rapid fire block in the menu. `rapidfire.lua` has "Ignore commons": no extra commands while the crosshair ray (trace.entity against every common infected, walls checked with trace.line) hits a common infected. Checked on a jockey while walking forward: extra commands only appeared on frames where the measured speed was under 25 u/s (first at 16 u/s). The common-infected part could not be run, there were none on the map.

**Round 8 (ragebot horde and freeze).** `ragebot.lua`: "Freeze" (autostop) now blocks the movement keys on every command (forward, side, up zero, jump bit cleared) for as long as it is frozen plus `release` seconds after the last target (default 0.6 s, shared by specials and horde), so the extra commands of the rapid fire cannot accumulate movement and teleport you at the end. Horde mode counts alive commons within `horde_range` of you every 0.1 s; with `horde_count` or more, `horde_freeze` and `horde_rapid` are separate switches. Checked with 27 commons alive, forward 450 and side 200 held by another script: 1513 commands while frozen carried 0 movement, the ragebot went through the horde (27 -> 12 in 6 s). The release delay itself was not observed (targets never ran out in the test).

Horde mode counts only commons that pass `trace.visible` from your eye to a point 55 units above their feet (`horde_visible`, on by default) and the count can be 1 ("commons needed" 1..40), so it freezes as soon as a single common can be shot. Checked: 22 commons in range, none visible -> the ragebot did not freeze; the positive case (a visible common) was not on screen during the test.

**Round 9.** FOV circle of `silentaim.lua`: it used `tan(fov) / tan(fov_desired / 2) * h / 2 * 0.9`, which assumes the game's vertical FOV; with `fov_desired` 140 on 1366x768 the circle was 27 px for a 12 degree FOV while a point 12 degrees to the side projects 63 px away (2.3x). It is now drawn from the engine's own projection (`view.w2s` of a point `fov` degrees off in yaw), so the circle is the real selection area. Heaven's no spread: all of its variants (`NoSpread`, `NoSpreadHannibal`, `NoSpreadLegit`, `EnableNoSpread`, the `StormAim` aimbot's and the "psilent" state machine that sends the shot in a choked command) use the same `SharedRandomFloat` correction of the command angles; there is no second mechanism in the DLL (`EnableFireBulletsNoSpread` has no code behind its flag). Measured once more with the server's `bullet_impact` event under rapid fire: 1.49 deg rms plain, 0.39 deg with no spread (mean aim error 0.00 deg). What is left is the spread that grows with each command inside one frame; the weapon's spread value (`weapon + 0xD0C`) is only refreshed once per frame. A single-shot measurement could not be completed (no impact events in that setup).

**Round 10 (ragebot target filters).** Sections in the Ragebot tab: filters `Human players` / `Bots` (a player is a bot when its class contains "Bot" or `m_fFlags & 256`: humans 129, bots 385), then mode **all** (Special infected, Tank, Survivors) or **selected** (tick the infected types smoker..tank and/or individual players by name, survivors or infected). Commons and witch stay in their own section. Survivors count as targets only when ticked (they include your own bots). Checked on the three survivor bots: all + survivors off -> no target; all + survivors on -> Ellis; bots off -> nobody; selected Rochelle -> Rochelle; selected nobody -> nobody (autoshoot was off in the test).

**Round 11 (horde).** Horde mode now has hysteresis: it starts at `horde_count` visible commons and only ends when `horde_leave` (default 2) or fewer are left, so it keeps freezing / firing until the horde is almost gone. With `horde_reload` the infinite magazine is switched off while the horde mode is active (the standalone rapid fire is told through `Z.rage_horde_reload`), the ragebot reloads when the clip is empty and the rapid fire keeps running during the reload: measured on a pistol, reload 2.18 s normally and 0.06 s with the extra commands and the timer unlock running (the weapon finishes the reload when `m_flNextPrimaryAttack` is reached, which the unlock keeps at "now"). The wall check checkbox (`vis`) moved to the top of the target section. The hysteresis itself was not run (no commons were alive in the test map).


**Round 12.** `trace.line` now also returns the material name of the hit face and its surface props index (`trace_t.surface`: name pointer at +0x3C, surfaceProps at +0x40). Wallbang in the ragebot and the aimbot (`wallbang`, material checkboxes wood / glass / plaster / cardboard / fence / plastic, `wb_max` walls, `wb_thick` units): the visibility test walks through hits whose material is ticked, finding where the ray leaves the solid by tracing 1-unit segments every 2 units; static props (`**studio**`) always block. Checked on the map: plaster walls that block a plain visibility test let a point 120 units behind through, a static prop did not. Important: ordinary L4D2 bullets do NOT go through these walls (no penetration cvars exist), so this only changes which targets are chosen; a shot at something behind a wall will hit the wall. Auto pistol (both scripts): with a semi-automatic weapon (pistol, magnum, shotguns, sniper) held fire alternates the fire bit every command; checked: 16 of 31 commands carried it on a pistol and 30 of 30 on an SMG (automatic, left alone).

**Round 13 (the wall that was not a wall).** The wall check (`trace.visible` / `trace.line`, mask 0x400B with a filter that refuses every entity) only sees brushes and static props, so walls built from entities (`CDynamicProp` crates and buildings, doors, `CFuncBrush`, physics props) did not block anything and the ragebot kept aiming at a witch behind one: the ray from the user's screenshot reported "visible" while `trace.entity` (ClipRayToEntity) hit a CDynamicProp at fraction 0.84. Both aimbots now also test the ray against every solid prop-like entity near it (`prop_check`, default on, also used by the horde count): a list of entities whose class contains Prop / Door / Brush / Barricade and whose `m_Collision.m_nSolidType` is not 0 is rebuilt once per second, each with its ABSOLUTE origin from `sv.CBaseEntity.GetOrigin` (the client `ent.origin` of a parented prop is relative to its parent: it said (-154, -176, -140) for a prop that really stands at (-2283, -5605, -63)) and a bounding sphere from `m_Collision.m_vecMins/m_vecMaxs`; only the few props whose sphere touches the segment get a `trace.entity` test. Checked on the exact segment of the screenshot: 205 solid props in the list, 9 near the ray, 1 hit at 0.85, so the witch is now behind a wall.

**Round 14.** The rapid fire "slow speed" stopped when the Speedhack tab was enabled and in use: the rapid fire gave way to it (`speed_busy`) and the speedhack kept writing its own `m_flLaggedMovementValue` every frame. Now the rapid fire wins while it fires (`Z.rapid_slow` tells the speedhack script to leave the value alone) and the speedhack value comes back when the rapid fire stops. Checked: speedhack 2.0 always on + rapid fire slow 0.3 -> 0.3 while firing, 2.0 after releasing.

**Round 15.** Name stealer (`stealnames.lua`, tab Names): lists every connected player, bots included, as buttons; a click calls `Z.steal_name(name)`, which sets that exact name (zero-width suffix added so it can duplicate a name that is in use, silent notice optional). Checked: stealing "Rochelle" and restoring the own name. Ragebot / aimbot targets: Witch and Tank are dropped as soon as the SERVER health (`sv.CBaseEntity.GetHealth`) is 0 or less, the client entity lingers for a while after death; Tank rocks (`CTankRock`, checkbox `rocks` in both scripts) are targets aimed at their origin with velocity lead measured between picks (client class name `CTankRock`; no tank was on the map, so rock shooting is untested). Ragebot: `fast` (default on) picks the target every 20 ms in the frame hook instead of once per command, `tracer` draws a line from the screen centre to the target with `draw.line` + `view.w2s`. Zombie reaction time: no cvar speeds it up (`z_vision_range*`, `z_notice_*` and `sb_*` only change what zombies see or notice), so nothing was changed for it. A Godmode tab (map-wide pills / adrenaline ESP, nav-mesh fetch run with doors, rapid fire and taking the item, team knock down and revive) was built and tested, then removed at the user's request. Useful facts from it: pill and adrenaline pickups are `CWeaponSpawn` entities named `weapon_pain_pills_spawn` / `weapon_adrenaline_spawn`; `sv.CNetPropManager.SetPropInt(bot, "m_isIncapacitated", 1)` + `SetHealth(bot, 300)` incapacitates a bot and `sv.CTerrorPlayer.ReviveFromIncap` gets it up; `SwitchToItem(me, "weapon_pain_pills")` plus the fire bit consumes pills; entity ids change when the map reloads.

**Round 16 (menu).** `zmenu.lua` rewritten: status line (fps, number of enabled features), tab buttons marked with `*` when something in that tab is on, a search box that lists matching sections from every tab, every section collapsible (the section title is its fold button; state in `Z.cfg.menu.collapsed`), Settings tab with accent colour, menu key, collapse/expand all, panic button and the list of loaded scripts with on/off. New `visuals.lua`: custom crosshair (arm length, gap, thickness, dot, colour), watermark, speedometer, big health number (tab Camera); item ESP for pills, adrenaline, medkits, throwables, gas cans, ammo, other weapons (tab ESP); remove fog / shadows / particles / static props through cvars restored when switched off (tab Misc); duck in the air (tab Movement). Note: `string.format("%d", x)` fails on floats from the engine (fps, speed, health): use `%.0f`. The ragebot tracer now uses `draw.world_line` from a point 40 units in front of the eye (the `view.w2s` version lagged one frame behind the camera). Checked live: menu opens with tabs, search and folding; crosshair, watermark and item ESP draw.

**Round 17 (ragebot smart targeting).** New options in `ragebot.lua`: `save_team` (a special that holds a survivor, found with the `m_tongueVictim / m_pounceVictim / m_carryVictim / m_pummelVictim / m_jockeyVictim` handles through `sv.CNetPropManager.GetPropEntity`, gets -5e9 on its score), `boomer_min` (boomers closer than N units are skipped so the bile does not land on you), `witch_startled` (skips a witch whose `m_rage` is below 0.01), `shove` + `shove_range` (fire bit 2048 once per 0.9 s while the target is closer than the range, not for tank rocks), `aim_detect` + `aim_angle` + `aim_range` (every 50 ms: infected players whose `sv.CTerrorPlayer.EyeAngles` point within the angle of your eye and that can see you; draws "AIMED AT BY <class> <metres>" near the top and a circle on each), `info` (class, health, distance and hitbox of the current target under the crosshair). Not run live: the game was on the main menu when the test started, and none of the netprop names (`m_rage`, the victim handles) was confirmed on a special infected, they are read through `pcall` so a wrong name only disables that option.
