# Volt Host API Extension

How Volt (Lua script layer) connects to the native host (`menu.dll`), and what would have to be added to the DLL to support new features.

Status legend used below: **[measured]** verified live on the loaded build, **[unverified]** not yet confirmed.

## 1. Extension model

Volt does not touch the game directly. The host injects `menu.dll`, which creates a Lua sandbox and registers global tables whose functions call native code.

**[measured]** The `menu.dll` loaded in the test build does not expose `chams`: the global is `nil`, and `25_chams.lua` disables itself through its `if not chams then` guard. Nothing in this document may assume that `chams.*` is available.

**[unverified]** The extension pattern (a global table backed by native functions, guarded in scripts by a nil check) is inferred from how `25_chams.lua` is written. It is not confirmed by the loaded host. Other builds of `menu.dll` may expose `chams.enable`, `chams.set`, `chams.rule`, `chams.clear`, `chams.rules_clear` and `chams.material`.

Adding a new API would mean:

1. Implement the native function in the DLL.
2. Register it in the Lua state under a new global table.
3. Guard usage in scripts with a nil check, as `25_chams.lua` does.
4. Document it here, with the build it was measured on.

## 2. Hooks provided by the host

The mapping comes from the Volt documentation (`docs/api_client.md` in the release folder). The "Result" column is what was run live on the loaded build (host `l4d2lua-host 2`). A call returning `true` proves the hook installed, not that the screen changed: nobody watched the screen during these runs.

| Hook point | Exposed to Lua as | Result |
| --- | --- | --- |
| `ClientMode::CreateMove` | `on("createmove")` | **[measured]** The callback fires and receives the `cmd` table. The native target itself is **[unverified]** |
| `C_BasePlayer::CalcPlayerView` | `view.no_visual_recoil` | **[measured]** `view.no_visual_recoil(true)` returned `true`. **[observed by the operator]** The effect was visible on screen in a staged 12 s run (no more detail was recorded) |
| `ClientMode::OverrideView` (slot 19), `CAM_ToThirdPerson` / `CAM_ToFirstPerson` | `view.thirdperson` | **[measured]** `view.thirdperson(true, 100, 0, 0)` returned `true`, and the off call ran. **[observed by the operator]** The effect was visible on screen in a staged 8 s run (no more detail was recorded) |
| `CL_Move` (`engine.dll`) | `net.fakelag` | **[measured]** The original DLL refused with `nil, "CL_Move prologue differs (already hooked by something else?)"` once the `multimove` hook was installed. Cause and fix: see "Why `net.fakelag` refuses" below. With the rebuilt DLL it works in both cases |
| `CL_Move` | `net.multimove` | **[measured]** `net.multimove(3, true, true, false)` returned `true, 3`. With a `CSniperRifle` and the weapon clocks rewritten every frame, the clip dropped 7 rounds in 1.0 s. Control run, `CPistol` (semi-automatic), fire bit held 1.0 s, server clip raised to 60 first: without `multimove` the clip dropped by 1 in one run and 0 in another; with `multimove(3, true, true, false)` it dropped by 60 (the whole raised clip) and 52 in two runs. So `multimove` fires many more rounds per second than a held fire bit on a semi-automatic weapon, but the comparison is confounded (the pistol only fires once per press, and one run hit the 60-round cap), so the speed-up factor against an automatic weapon is not measured there.

**Control with an automatic weapon [measured].** `CSMG_Silenced`, fire bit held in `createmove`, server `m_iClip1` raised before each run and restored afterwards (the clip stores at most 208: a request for 2000 read back as 208), `sv.CNetPropManager.GetPropInt(me, "m_iHealth")` was 99 at the start. Held for 1.0 s: without `multimove` the clip dropped by 17 (two runs), and 0 in the other three runs; with `multimove(3, true, true, false)` it dropped by the whole 200 or 208 in all four runs, so those runs were capped and only give a lower bound. **Invalid comparison:** in these fire runs `multimove` stayed on, with the fire bit forced natively, for the fire window plus a 1 s pause, so the runs with `multimove` covered about twice (1 s runs) or five times (0.25 s runs) the time of the plain runs they were compared with. Held for 0.25 s with `multimove` on for the hold plus a 1 s pause: 169, 111 and 106 rounds with `multimove`, against 4, 0 and 0 without. The rates and the factor of "25x to 40x" that were first computed from these runs are **not valid** for the reason above; the corrected measurement is in section 2 under "Corrected `multimove` measurements". **The 0-shot runs are explained [measured].** They are not a `createmove` problem: in 8 consecutive plain runs every window had 30 `createmove` calls, the fire bit was set on all 30, and the weapon fired 16 to 17 rounds each time (first clip drop 0.04 to 0.07 s after the start). The zeros came right after a `multimove` burst: in 4 of 4 pairs of (0.25 s `multimove(3)` burst, then a plain 1 s run) the plain run fired 0 rounds, with `m_flNextPrimaryAttack` unchanged (for example 1457.27 before and after) and about 12 s ahead of `m_nTickBase / 30` (1445.33; assuming 30 ticks per second). Each round fired in a burst pushes the weapon's next-attack clock forward by the weapon's fire interval (about 0.06 s for this SMG, 208 rounds is about 12.5 s), and the clock is not pulled back afterwards, so the weapon cannot fire again until the game time catches up. **Correction [measured]:** the weapon clock is not the only block. Right after a burst the player's `m_flNextAttack` (1783.60) and the weapon's `m_flNextPrimaryAttack` (1783.60) were both about 11.2 s ahead of `m_nTickBase / 30` (1772.40), and 15 s later both had passed. Restoring only the weapon clock (to `tickbase/30`, or to 0.0) left the next run at 0 shots in 6 of 6 tries; restoring the player's `m_flNextAttack` together with the weapon clocks (to `tickbase/30 - 1`) let the next plain run fire in 2 of 2 tries that produced a result. **Fix [measured]:** after a `multimove(3)` burst, setting the player's `m_flNextAttack` and the weapon's `m_flNextPrimaryAttack` and `m_flNextSecondaryAttack` to exactly `m_nTickBase / 30` (server side, with `SetPropFloat`) made the next plain 0.25 s run fire normally in 3 of 3 pairs (4 rounds in 7 to 8 ticks, 0.5 to 0.57 rounds per tick, the same as a run with no burst before it). Using `tickbase/30 - 1` instead gave one run that fired 162 rounds in 7 ticks, so the exact value is the safer one. Practical consequence: a script that uses `multimove` should restore those three clocks when it turns `multimove` off, or the weapon stays blocked for about 0.054 s per round fired (about 11 s after 208 rounds). The 30 ticks per second in `tickbase/30` is an assumption that fit these runs; it was not read from the game.

**Wrapper: `scripts/multimove_guard.lua` [tested only partly].** Defines the global table `MMGuard` with `MMGuard.on(n, seconds, ...)` and `MMGuard.off()`. `on` checks that `sv.CNetPropManager.GetPropInt(me, "m_iHealth") > 0` (it aborts otherwise), saves `m_flNextAttack` of the player and `m_flNextPrimaryAttack` / `m_flNextSecondaryAttack` of the active weapon (looked up with `ent.active_weapon(me)` at that moment), and calls `net.multimove(n, ...)`; with a positive `seconds` it turns itself off after that time. `off` calls `net.multimove(0)` and restores the three clocks: a saved value that was ahead of the current time by more than 0.25 s (the weapon was really on cooldown) is put back as it was; any other value is replaced by the current time. If the active weapon changed since `on`, the saved weapon's clocks are restored too. Both calls print `DONE:mmguard_on` / `DONE:mmguard_off`.
- **Measured while writing it:** `multimove` inflates `m_nTickBase`: in one 0.25 s window `tickbase/30` moved from 3271.43 to 3274.90 (3.5 s). The first version of the wrapper used `tickbase/30` at the time of `off`, which put the clocks about 3 s ahead of real time, and the plain run after it fired 0 rounds in 2 of 2 SMG runs. The wrapper now computes the current time as the `tickbase/30` saved at `on` plus the real time that has passed (`engine.time()`), which is independent of the inflated `tickbase`. The earlier measurement that restoring to `tickbase/30` works was taken several seconds after the burst, when the `tickbase` had resynchronised.
- **Tested with the corrected version:** 4 runs with a `CPistol` in hand (semi-automatic): burst 13 to 16 rounds, then after `off` a plain 0.25 s fire run gave 1, 1, 1 and 0 rounds, which matches what a plain run on that pistol gave before any burst (1 or 0). Clip and `multimove` state (`extra` 0) were restored. **SMG re-test [measured]:** 4 runs with the corrected wrapper and a `CSMG_Silenced` (burst, `MMGuard.off()` after 0.25 s, 0.8 s pause, then a plain 0.25 s fire run); one run is not valid because the operator switched to the pistol during it (the wrapper then restored both weapons, and the plain run gave 0 with the pistol); in the other 3 runs the bursts fired 44, 51 and 44 rounds and the plain run after `off` fired 5 rounds each time, the same as a plain 0.25 s SMG run with no burst before it (4 rounds in 7 ticks earlier), so the weapon was not blocked. Before the fix the same test gave 0 rounds in 2 of 2 SMG runs. A plain 0.25 s run gives about 4 to 5 rounds (about 17 per second), not 16 to 17.
- **Caveats:** (1) the 30 ticks per second is an assumption, not a value read from the game; (2) the game is blocked for about 0.054 s per round fired (about 11 s after 208 rounds) if `multimove` is turned off without restoring the clocks, and nothing warns about it; (3) the real-time estimate assumes `engine.time()` and the game clock run at the same speed. **[measured]** With `cvar.set("host_timescale", 2)` (a CHEAT cvar; `sv_cheats` was 0 and the set still took effect: `cvar.get` read 2.0 and `engine.timescale()` read 2.0, from 1.0 before) the same SMG test gave bursts of 44, 51 and 44 rounds and 5 rounds in the plain 0.25 s run after `off` in 3 of 3 runs, the same as at scale 1, so the wrapper was not affected at scale 2. Other scales were not tested. `host_timescale` was set back to 1 (read back as 1.0 after each run and at the end) and the clip restored to 50. Plain runs that followed plain runs always fired. Not explained: the 5 of 11 count earlier was mostly plain runs placed after a `multimove` run. **Lead for the high factor [hypothesis, not measured]:** with 7 ticks of 4 commands in 0.25 s, 106 to 169 rounds means roughly 4 to 6 rounds per command, and the decompiled `sub_1030C590` has a loop that keeps firing while the weapon's next-attack time is not ahead of the current time, so each command may fire several catch-up rounds. **Update after reading the code (see "Primary-attack loop" in the `client.dll` section): the loop is bounded by the last frame time, so an unbounded catch-up is refuted; the cause of the high factor is open.** **`multimove` scaling with `n` [measured].** 0.25 s window, `CSMG_Silenced`, clip set to 208, clip and clocks restored between runs: the server ticks that passed in the window grew with `n` (about 7 for `n=0`, 19 for `n=1`, 43 for `n=2`, 66 to 79 for `n=3`), and the rounds per server tick stayed about constant for `n>=1` (about 2.6 per tick: 50 in 19 ticks for `n=1`, 112 to 115 in 43 ticks for `n=2`, 200 to 208 in 66 to 79 ticks for `n=3`; the clip cap of 208 was reached at `n=3`), against about 0.57 per tick for a plain run. So the extra rounds come from the extra server ticks that `multimove` makes the player run, not from `n` changing how many rounds each tick fires. `n=1` gave 0 shots in 2 of 3 runs, and `n=0` in 2 of 3, in runs that followed an `n=3` burst whose clocks had not been fully restored. One plain run after a restore with `tickbase/30 - 1` fired 162 rounds in 7 ticks, which fits the catch-up loop in `sub_1030C590` firing every round owed since the clock; this is one run and was not repeated. The clip was restored to 50 after every run and `multimove(0)` was called at the end of each. Clip and clocks were restored afterwards and the game stayed in a map |
| `IGameEventManager2` | `on("chat")` | **[measured]** After `cmd.say("volt chat probe")` the callback received one table: `event = "player_say"`, `index`, `name`, `text`, `userid` |
| Render / draw-model hook | `chams.*` | **[measured]** absent in the original `menu.dll` (`chams` was `nil`). The rebuilt DLL exposes `chams` as a table. **[measured]** on it: `chams.state()` returned `false, ...` before; `chams.enable(true)` returned `true`; `chams.material(1)` returned `1`; `chams.set(4, 255,0,0, 0,0,255, 1.0, 0.6, true)` on a `SurvivorBot` returned `true`; the draw hook was running (`chams.seen()` counted draws for entities 2, 4, 6, 7, 123 and a bucket 2048 in 2 s); `chams.enable(false)` returned `false` and the state went back to off. The game stayed in the map. **[measured on screen]** A 10 s run with `material(1)` (Lit) set bot survivors to red (visible) / blue (0,90,255, behind walls) and the first-person arms and weapon (`CTerrorViewModel`) to violet (190,120,255). A screenshot taken during the run shows the bots tinted dark red with a cyan-blue tint on the part of one bot that overlaps another, and the weapon in deep blue with violet parts. The colours look darker than the values set because the Lit material shades them. Afterwards `chams.enable(false)` returned the state to off. **[measured]** A second 12 s run: `chams.material(2)` returned `2`, and `chams.rule("models/infected/common", 255,255,0, 255,120,0, 1.0, 0.7, true)` returned `true` (30 `Infected` entities existed in the map). `chams.models()` then listed the model paths drawn during the run with draw counts (12 paths, for example `models/infected/hunter.mdl=1094`, `models/infected/smoker.mdl=771`, `models/v_models/v_rifle_AK47.mdl=1326`, `models/weapons/arms/v_arms_coach_new.mdl=1326`). Two behaviours of `chams.models()` explained by the host source (`chams.inc`): model names are only recorded while at least one `chams.rule` exists (`ChMatchRule` returns early when there are none, line 181), which is why the first run without a rule got an empty table; and every call to `chams.models()` returns the list and empties it (line 510), so polling it every frame leaves the final read empty. `chams.seen()` also resets its counters on each read.

**[measured on screen]** `chams.material(2)` (Flat) painted the bot survivors in solid bright green, as set by `chams.set`.

**[measured] `chams.rule` does not colour common infected in this build.** The user reported on screen that survivors were coloured and commons were not. Two diagnostic runs with the rule `models/infected/common` armed:

1. 25 s: the hook recorded 10 model paths (`boomer`, `charger`, `hunter`, three `survivor_*`, two viewmodels, one world weapon) and the entities drawn were survivors, a Hunter, a Boomer and the viewmodel. 17 `Infected` entities existed and none was drawn through the hook.
2. 20 s, counting commons on screen with `view.w2s`: a common was on screen in **2854 of 2854 frames** (up to 13 at once, nearest about 757 units), and the hook recorded **0** draws of a path starting with `models/infected/common`, while the special-infected models were recorded in the same window.

So `chams.set` on an entity index works, and the prefix rule works as far as the matcher goes, but common infected never reach the hooked `DrawModelExecute` with a readable `models/...` name. Two explanations were considered: the common infected do not pass through this `DrawModelExecute` hook at all, or they pass with a model name that `ChModelName` cannot read (it only accepts a string starting with `models/`) and are dropped without being recorded.

To tell them apart, `chams.unreadable()` was added to `chams.inc` (returns `total, by_entity_index, samples`; each sample has `model` pointer, `count`, and the first 64 bytes of the model struct as `hex` and `text`; it resets on every call and only records while a `chams.rule` exists, like `chams.models()`). The DLL was rebuilt (1,293,824 bytes; previous one kept as `menu/out/menu.dll.bak_before_unreadable`) and reloaded.

**[measured]** A 20 s run with the new build: common infected on screen in **3910 of 3910** frames (up to 30 at once, nearest about 414 units), draws of `models/infected/common*` **0**, and unreadable draws **0**. Special-infected models were recorded in the same window.

So the common infected are **not drawn through this hooked `DrawModelExecute` at all**; the name-reading explanation is ruled out. Until a workaround is confirmed, `chams.rule` cannot colour common infected in this build.

**Why (static analysis of `client.dll`, SHA-256 `4d01ed9f...d52d`, strings only, nothing attached to the game).** `client.dll` contains a `CModelRenderSystem` (source file `modelrendersystem.cpp`, RTTI `IModelRenderSystem` / `CModelRenderSystem` / `IClientModelRenderable`) with profiling scopes `SetupPerInstanceColorModulation`, `ComputeModelLODs`, `SetupFlexes`, `SetupLighting`, `SetupFlashlightsAndDecals`, **`SetupInfectedWoundRenderData`**, `DrawModels` and `ComputeTranslucentRenderData`, grouped under "Fast Path Model Rendering". Models that go through this fast path are batched and drawn by the client directly, so they do not reach `IVModelRender::DrawModelExecute` (the function `chams.*` hooks). The infected-specific setup step and the measurements above point to common infected using this path. That attribution comes from names and from the absence of draws; the code that decides which entities take the fast path was not read.

Related console variables (from `volt_cvars`): `cl_modelfastpath` (default `1`, no flags), `cl_colorfastpath` (default `0`), `cl_tlucfastpath` (default `1`), `cl_skipfastpath` (default `0`, CHEAT; "stop all models that go through the model fast path from rendering").

**Workaround [measured]: `cvar.set("cl_modelfastpath", 0)`.**

1. `cmd.client("cl_modelfastpath 0")` returns `true` but **does not change the value** in this setup: `cvar.get` read `1.0` (and `cvar.get_string` read `1`) after waiting 1 s. An earlier 15 s run that used `cmd.client` therefore never disabled the fast path, and its result (0 draws) says nothing about the workaround.
2. With `cvar.set("cl_modelfastpath", 0)` the value read `0.0` at the start and at the end of a 15 s run, and restoring it with `cvar.set("cl_modelfastpath", 1)` read back `1.0`.
3. In that run common infected were on screen in **1116 of 1116** frames (up to 7, nearest about 391 units), and the hook recorded **10,357 draws** of paths starting with `models/infected/common`. The unreadable-name counter stayed at 0.

So turning the fast path off makes the common infected reach `DrawModelExecute`, where `chams.rule` and the model-name matcher can see them. **Not measured:** the on-screen colour of the commons in that run (no screenshot) and the performance cost of running without the fast path. The cvar is not flagged CHEAT, and it must be set back to `1` afterwards or the game keeps the slower path.

**`scripts/25_chams.lua` now does this itself** (`set_fastpath_off`). While chams is on and the "Common infected" layer is enabled it keeps `cl_modelfastpath` at `0`, remembering the previous value (or `1` if it was already `0` when the script started); it restores that value when the layer or chams is turned off and from `VM.restore_chams()` ("Turn everything off"). **[measured]** Loading `00_core.lua`, `05_entities.lua` and `25_chams.lua` and toggling `VM.cfg.chams.common.enabled`: the cvar read `1.0` before, `0.0` with the layer on (and `chams.state()` true), `1.0` after the layer was turned off, `0.0` again when re-enabled, and `1.0` after `VM.restore_chams()`. It still read `1.0` after `volt_reset`. The on-screen colour of commons was not checked in that test. No path starting with `models/infected/common` was drawn in that window, so the rule had nothing to match and its visual effect is **not measured**. The on-screen look of the Flat material was not checked by me either. The local player (index 1) never appears in `seen` in first person, so `chams.set(1, ...)` has nothing to colour |

### Why `net.fakelag` refuses

Found by reading the host source (`menu/multimove.inc`, `menu/usercmd.inc`); the behaviour matches what was measured, but the DLL was not patched or re-run to confirm the fix.

1. `net.fakelag(n)` with `n > 0` calls `MmCheckBuild` directly (`usercmd.inc:180`).
2. `MmCheckBuild` compares the first 9 bytes of `CL_Move` (`engine.dll` + 0x7D120) with the original prologue `55 8B EC 81 EC 9C 00 00 00` (`multimove.inc:156`).
3. Once `net.multimove` has installed its hook, those 9 bytes are a `jmp` to the host's own stub. The hook stays installed after `net.multimove(0)` and is only removed on unload.
4. So the check sees the host's own hook and reports it as "something else". `net.multimove` is not affected because `MmInstall` returns early when `g_mmInstalled` is set (`multimove.inc:167`).

Consequence: in the loaded `menu.dll`, `net.fakelag` works only in a game session where no `net.multimove` or `net.heaven` call has happened yet.

Fix **applied, built and tested** (`usercmd.inc:180`): the check became `(!g_mmInstalled && !MmCheckBuild(...))`, so it is skipped when the host's own hook is already installed (the build was verified when the hook was installed).

**[measured]** With the rebuilt DLL (1,292,800 bytes), loaded into the running game:

| Step | Result |
| --- | --- |
| `net.state().installed` before any `multimove` | `false` |
| `net.fakelag(2)` in the fresh session | `true`; stats `2, 23, 11, 0` (amount, choked, sent, why) after 1.2 s |
| `net.multimove(1, true, false, false)`, then `net.multimove(0)` | `true`; `installed` becomes `true` |
| `net.fakelag(2)` after the hook is installed (the case that failed before) | `true`; stats `2, 47, 23, 0` |

The counters are cumulative. The second pass added 24 choked and 12 sent commands, which is the 2:1 ratio that `fakelag(2)` should give, and `why = 0` means every command was handled, so the stack walk that finds `bSendPacket` works through the host's stub.

The previous DLL was kept as `menu/out/menu.dll.bak_before_fakelag_fix`.

Build note: `menu/build.bat` called `vcvarsall.bat` under `Visual Studio\18\Community`, but the installed edition is `Visual Studio\18\Insiders`. The path in `build.bat` was changed to `Insiders`. Run it by full path (`cmd /c F:\Projects\L4D2Lua\menu\build.bat`); it prints a harmless `vswhere.exe` warning.

The `cmd` table fields are **[measured]**: `buttons`, `forward`, `frametime`, `impulse`, `mousedx`, `mousedy`, `number`, `pitch`, `prev_number`, `prev_seed`, `roll`, `seed`, `side`, `silent`, `subtype`, `tick`, `up`, `weapon`, `yaw`.

Test rules for every row: call `sv.ready()` first, test one native at a time, and restore whatever was changed.

## 3. Host mode vs. remote server

`sv.ready()` tells a script which case it is in.

| Mode | `sv.ready()` | Writes to weapon or player state |
| --- | --- | --- |
| Listen server / own server | `true` | Authoritative, as described by the Volt documentation |
| Remote server | `false` | Client copy only |

**`sv.ready() == true` does not prove you are hosting.** The real check is a server-side read of the local player: `sv.CNetPropManager.GetPropInt(me, "m_iHealth") > 0`, or `sv.CNetPropManager.HasProp(me, "m_iHealth")` returning `true`. If it returns `-1` (or `false`), the server cannot find the local player: either you are in someone else's game, or the host has not re-linked to its own server yet. **[measured]** Right after the host was reloaded, with `sv.ready() == true` and `ingame == true`, `GetPropInt(me, "m_iHealth")` returned `-1`, `sv.CBaseEntity.GetHealth(me)` returned `nil, "self not found"` and `HasProp(weapon, "m_iClip1")` returned `false`, although the operator was hosting; a short time later the same calls returned 100. So a `-1` means "do not write or fire yet", not proof of a remote game. Any script that writes server state should run this check first and stop on `-1`.

**[measured]** In the test session: `sv.ready() == true`, `ingame == true`, local index 1. `m_fFlags` read 129 on both client and server while idle, so the `FL_ONGROUND` bit (value 1) is set on both.

### `m_fFlags` and the `usercmd`

**[measured]** The `cmd` table has no flags field (see the field list in section 2), so `m_fFlags` is not part of the command the client sends in this build.

**[measured]** With the player on the ground (client 129, server 129), `scripts/test_fflags_usercmd.lua` cleared `FL_ONGROUND` in the client copy with `ent.set` inside `on("createmove")` for 20 ticks, twice in a row. The client copy showed the bit cleared in 20 of 20 samples and the server copy in 0 of 20. In host mode the server keeps its own ground flag, so forcing `FL_ONGROUND` on the client cannot change the server's spread state.

A first run started with the player in the air (client 130) and was discarded: the write changed nothing. The script now waits until both copies have the ground bit before it starts.

Measurement limit: a jump by the player during the 20 ticks would also clear the server bit, so a non-zero server count needs a check for a real jump.

## 4. Host-mode examples

**Cheat-flagged cvars [measured and documented].** `cvar.set(name, value)` writes the value directly and ignores the `CHEAT` flag: `host_timescale` (flags `REPLICATED`, `CHEAT`) changed from 1.0 to 2.0 with `sv_cheats` at 0, and `cvar.get` and `engine.timescale()` both read 2.0. The Volt API documentation says the same ("works on cheat-flagged ones"). Two side effects from that documentation: it does not update the string shown by `cvar.get_string` / `cvar.info().string`, and it skips the variable's change callback. `cmd.server(...)` is different: per the documentation, cheat-flagged commands sent that way still need `sv_cheats 1` on that server. `cmd.server("host_timescale 2")` was **not** run here, so that it would have failed is taken from the documentation, not measured. Also measured earlier: `cmd.client("cl_modelfastpath 0")` returned `true` but did not change the value, while `cvar.set` did. A script that touches a cheat-flagged cvar should use `cvar.set`, read the value back with `cvar.get`, and restore the old value when it is done.

**[measured]** `weapon.set_spread(w, 0)` returned `true`, and `weapon.spread(w)` changed from 1.5000002384186 to 0.0. This is the client copy. As host, the server is documented to use that copy.

**[measured]** On the active weapon (`CPistol`, entity index 482), `m_iClip1` and `m_iClip2` exist as integers and `m_flNextPrimaryAttack` exists as a float. `m_flSpread` does **not** exist through `sv.CNetPropManager`, so spread cannot be written by netprop name. Use `weapon.set_spread` instead.

```lua
if sv.ready() then
    local me = game.local_index()
    local weapon_handle = ent.active_weapon(me)

    if weapon_handle then
        weapon.set_spread(weapon_handle, 0)
        sv.CNetPropManager.SetPropInt(weapon_handle, "m_iClip1", 30)
    end
end
```

**[measured]** `sv.CNetPropManager.SetPropInt` changes the server's real state in host mode. On the active weapon (`CSMG_Silenced`, index 535) `m_iClip1` read 50 from the server getter, 51 right after `SetPropInt(w, "m_iClip1", 51)`, and 50 again after restoring it. An earlier attempt that lowered a clip of 0 proved nothing and was discarded.

The active weapon changes during play (`CPistol` 482 earlier, `CSMG_Silenced` 535 here), so scripts must look it up every time with `ent.active_weapon`.

## 5. Possible DLL extensions (client prediction only)

**[unverified]** These would only affect local prediction and drawing, not server results. Function names in `client.dll` have not been found for this build and must be dumped before any hook is written.

| Hook | Purpose |
| --- | --- |
| Weapon fire-bullet function | Align predicted bullet direction with the crosshair |
| Weapon / player spread getter | Return 0 for local prediction |

There is no `m_flSpread` netprop on `CPistol` in this build, so any spread handling has to go through `weapon.set_spread` or a hook on the native getter.

## 6. Measured offsets (`CTerrorPlayer`, from `netvar.props`)

**[measured]** These replace the values taken from public references, which do not match this build.

| Field | Offset |
| --- | --- |
| `m_iHealth` | 236 |
| `m_fFlags` | 240 |
| `m_vecOrigin` | 292 |
| `m_lifeState` | 327 |
| `m_vecViewOffset[0]` | 244 |
| `m_vecViewOffset[1]` | 248 |
| `m_vecViewOffset[2]` | 252 |
| `m_vecPunchAngle` | 4612 |

`m_vecViewOffset` and `m_vecPunchAngle` were read with `netvar.offset("CTerrorPlayer", name)`. **[measured]** `m_vecPunchAngle` 4612 is correct: reading `ent.peek(me, 4612, "f")` (and +4, +8) matched `ent.get(me, "m_vecPunchAngle")`, and `view.punch()` matched both (8 of 8 nonzero samples in one run). With a `CPistol` the value was 0.0 before firing and the sum of absolute components reached 2.0 after a shot, so it changes when the weapon fires; no nested-table adjustment is needed.

Record the game build number alongside these values and re-measure after any game update.

### `client.dll` function locations (static, from the file on disk)

Source: IDA string search, cross-references and pseudo-code on `left4dead2/bin/client.dll` (SHA-256 `4d01ed9f...d52d`, image base 0x10000000). Nothing was attached to the game. The three functions below were decompiled and read; the names are inferred from the strings and calls inside them, and the pseudo-code was not compared with a running game, so names and signatures remain **[unverified]**.

| Address | What the pseudo-code shows | Evidence |
| --- | --- | --- |
| `sub_1030C590` (size 0x60C, `thiscall`, `ecx` = weapon) | The gun's primary-attack routine, not the bullet function itself. It bails out with the strings `IsHoldingFireButton() && !IsFullyAutomatic()`, `IsFirePreventedUntilButtonRelease()` and `m_iClip1 <= 0`; decrements the clip (`this[609]`); draws two random values with the labels `CTerrorGun::FireBullet HorizSpread` / `VertSpread` and adds them to a view-kick vector (so these two strings label the recoil kick, not the bullet spread); then, in a loop that catches up on the next-attack time (`this[600]` against the global time), calls `sub_102F6150` once per shot. | Decompiled |
| `sub_102F5CE0` (size 0x462, `thiscall`, `ecx` = player) | The per-shot bullet routine. Gets the weapon-info object with `sub_1030F340`, reads the pellets-per-shot count at `info+2520` (multiplied by a cvar), and loops over the pellets. For every pellet after the first it calls `sub_101ACE30` with the label `CTerrorPlayer::FireBullet Spread` (range `-s..s`) and `CTerrorPlayer::FireBullet SpreadDir` (range `0..180`), builds an offset from `cos`/`sin` and adds it to the aim direction (`a6`), using `info+3116` (`PelletScatterPitch`) and `info+3120` (`PelletScatterYaw`) as the scatter size and aspect ratio. Each pellet then goes through `sub_10360230` and `sub_102F5480`. The first pellet gets no random offset. | Decompiled |
| `sub_10312BC0` (size 0x58D, `thiscall`) | Reads the weapon script file into the weapon-info object. It is the parser, not a runtime spread function: one call per key with the field offset it fills. | Decompiled |

Weapon-info fields filled by `sub_10312BC0` (offsets from the start of the weapon-info object; key names are the script-file names):

| Offset | Key | Offset | Key |
| --- | --- | --- | --- |
| 3076 | `VerticalPunch` | 3116 | `PelletScatterPitch` |
| 3080 | `HorizontalPunch` | 3120 | `PelletScatterYaw` |
| 3084 | `HorizontalPunchDirChance` | 3128 | `ReloadDuration` |
| 3088 | `SpreadPerShot` | 3144 | `PenetrationNumLayers` |
| 3092 | `MaxSpread` | 3148 | `PenetrationPower` |
| 3096 | `SpreadDecay` | 3152 | `PenetrationMaxDistance` |
| 3100 | `MinDuckingSpread` | 3156 | `CharacterPenetrationMaxDistance` |
| 3104 | `MinStandingSpread` | 3160 | `GainRange` |
| 3108 | `MinInAirSpread` | 3112 | `MaxMovementSpread` |

What this changes for the host API: the spread numbers live in a per-weapon-type info object read once from the weapon scripts, not in the weapon entity, and a pellet's random offset is drawn inside `sub_102F5CE0` from named random calls. Whether `weapon.set_spread` edits that object or something else is not established here. The mechanism by which `sub_101ACE30` turns a label and an index into a number (for example a seeded shared-random function) was not read.

#### Primary-attack loop (`client.dll` `sub_1030C590`, `server.dll` `sub_103E9440`) [read from pseudo-code, not measured]

The server copy of the gun's primary attack (`server.dll` SHA-256 `6c543884...c9950`; found through the string `IsHoldingFireButton() && !IsFullyAutomatic()` at 0x106D5E9C, function `sub_103E9440`, size 0x9C3) has the same structure as the `client.dll` one, so the reading below applies to the server, where the clip measurements were taken. Names of the globals are inferred from use: `gpGlobals` is `dword_107F7690` on the server and `off_106C49A8` on the client, `+12` is used as the current time and `+16` as a lag limit (the layout of the standard Source globals, not verified in this binary).
- **Clip check:** `m_iClip1 > 0` is tested once at the top (otherwise the function ends with the reason string `m_iClip1 <= 0`). The first round's clip decrement happens before the loop; inside the loop a round is fired while a per-call counter is not greater than the current clip, and the clip is decremented once for every round after the first.
- **Catch-up loop:** in the path used when the weapon is fully automatic (the branch that is not the single-shot case), the function first limits how far behind the clock can be: if `curtime - m_flNextPrimaryAttack` is greater than the value at `gpGlobals+16`, it sets `m_flNextPrimaryAttack = curtime - gpGlobals[+16]`. Then, while `curtime >= m_flNextPrimaryAttack`, it fires a round through the per-round function, plays the effect, adds the fire interval (`vfunc` at +1808 on the server, +1780 on the client) to `m_flNextPrimaryAttack`, and repeats. So the number of rounds per call is about `gpGlobals[+16] / interval + 1`, not unlimited: with a 30 tick frame time (0.033 s) and this SMG's 0.054 s interval that is 1 round per call, and 3 rounds would need a frame time of about 0.11 s.
- **Exit conditions:** the clock catching up with `curtime`, or the per-call counter exceeding the clip. There is no separate iteration cap.
- **Not the per-round function:** `client.dll` `sub_102F6150` is `FireTerrorBullets`: it looks up the weapon info as `weapon_%s`, plays the fire effects and animation, and calls the bullet routine `sub_102F5CE0`. It does not change `m_flNextPrimaryAttack` or the clip; both are changed by the loop above. The per-round call on the server is `sub_103C7990` and was not read.
- **Host side:** reading `menu/multimove.inc`, the host sends `n + 1` commands per frame with the same buttons and bumps the outgoing sequence number so that the server rewinds the player's `m_nTickBase` (`AdjustPlayerTimeBase`) before the burst; it does not rewrite the weapon clocks. (An earlier note in this document said that the clocks are rewritten every frame; that applies to the test scripts that did it, not to `multimove`.)
- **What `multimove` does, from `menu/multimove.inc` (read, not run):** `MmStub` replaces `CL_Move`. With `n > 0` and the gate open (`MmGate`, no rate limit by default), it runs `n` extra calls of the original `CL_Move` and then the real one, so each frame sends `n + 1` user commands with the same buttons. Before each extra call `MmPrepare` writes `netchan+0x10 = -1`, `netchan+0x1C = 255` and the client's choked-command count `cl+0x4A48 = min(n, 14)`. `MmBump` adds `g_mmBump` to the outgoing sequence number once per burst; `g_mmBump` is 0 unless the seventh argument of `net.multimove` (or `net.bump`) sets it, and none of the tests here set it, so the server was **not** asked to rewind `m_nTickBase`. The file's own comment says the player's clock "runs (n + 1) times faster". The weapon clocks are never written by the host.
- **Corrected `multimove` measurements [measured].** Earlier figures in this document for the `multimove` rate (a factor of 25x to 40x, 2.6 rounds per tick, 3.6 to 7.7 rounds per `createmove` call, and a rate that grew faster than the window) came from runs where `multimove` stayed on, with the fire bit forced, for the fire window plus a 0.8 to 1 s pause, while the `createmove` and tick counts covered only the fire window. They are not valid. The runs below count rounds, `createmove` calls and `m_nTickBase` ticks over exactly the time `multimove` is on (`MMGuard.on(n, seconds, true, true, false)`, bump 0), with a `CSMG_Silenced` held the whole time, clip 208 before each run, restored after, `bump` and `extra` reset to 0 after each run. Every row is the same in all three runs unless a range is shown.

| `n` | window | rounds | `createmove` calls | ticks seen |
| --- | --- | --- | --- | --- |
| 3 | 0.06 s | 12 | 8 | 14 |
| 3 | 0.12 s | 18 to 25 | 12 to 16 | 27 to 40 |
| 3 | 0.25 s | 44 to 51 | 28 to 32 | 79 to 92 |
| 3 | 0.5 s | 96 | 60 | 183 |
| 2 | 0.5 s | 52 | 45 | 99 |
| 1 | 0.5 s | 23 | 30 | 43 |

From the 0.5 s rows: rounds per second were 46, 104 and 192 for `n` = 1, 2 and 3 (about 2.7x, 6.1x and 11.3x the 17 per second of a plain run), ticks per command 1.43, 2.2 and 3.05, and rounds per tick 0.53, 0.53 and 0.52, the same as a plain run (0.57, 4 rounds in 7 ticks). The ticks run per second were about 2.9x, 6.6x and 12.2x normal, close to `0.75 x (n + 1)^2`. The rounds grow in proportion to the window (12, about 22, about 47 and 96 for 0.06, 0.12, 0.25 and 0.5 s), so the earlier "faster than the window" reading was an artifact. Consistent with this, the bursts in the wrapper test (0.25 s, `n = 3`: 44, 51, 44 rounds) match the table. **Reading:** the weapon fires at its normal rate per server tick; the factor comes from how many ticks the server runs for the commands it receives, about `0.75 x (n + 1)` ticks per command on top of the `n + 1` commands. Why the server runs that many ticks per command is **[unverified]**, because Volt does not expose the server's own count of commands run; a possible cause is that it treats the extra commands in a packet as commands to replay (the host writes the netchannel counters and a choked count before every extra call), but the server's own count of commands run was not read.
- **Test of the `bump` argument [measured].** `MMGuard.on(3, 0.12, true, true, false, 14, 0, bump)` with a `CSMG_Silenced` held the whole time, clip 208 before each run, three runs per value, `bump` reset to 0 afterwards (`net.multimove(0, true, true, false, 14, 0, 0)`). `bump = 0`: 18, 18 and 25 rounds, with 12, 12 and 16 `createmove` calls and 27, 27 and 40 server ticks seen. `bump = 3`: 19, 14 and 19 rounds, with 16, 12 and 16 calls and 40, 27 and 40 ticks. The ranges overlap and the ticks seen were the same, so `bump = 3` made no measurable difference to the rounds or to the ticks run. It does not show that the clock is not the cause: there is no evidence here that the bump rewound `m_nTickBase` at all (the tick counts did not fall), so the test cannot separate "the clock is not the cause" from "the bump did nothing". A first attempt with a pistol in hand was discarded (semi-automatic weapon, and two runs gave a clip reading that did not correspond to shots).
- **Verdict on the hypothesis "unbounded catch-up in one command":** refuted by the code as read, since the lag is clamped to `gpGlobals[+16]`. The corrected measurements (section 2, "Corrected `multimove` measurements") show the weapon fires about 0.52 rounds per server tick at every `n`, the same as without `multimove` (0.57), so nothing unusual happens in the attack routine; the factor comes from the number of ticks the server runs, not from catch-up firing.

Other spread strings found: `m_flBaseSpread` (0x10598404), `m_SpreadSpeed` (0x10598430), `z_minigun_spread` (0x105fa9e4), `z_gun_debug_spread` (0x1060999c) and `upgrade_laser_sight_spread_factor` (0x10609978).

## 7. Pending verification

0. Checklist before any test that writes server state: (a) `game.ingame()` is true; (b) `sv.ready()` is true; (c) `sv.CNetPropManager.GetPropInt(me, "m_iHealth") > 0`; (d) the operator confirms they host the game. If (c) gives `-1`, wait and re-read, and do not fire or write.
1. Verify the `client.dll` names and argument lists above against a running build (they come from reading pseudo-code only).
2. The fakelag ping as the game shows it (scoreboard or HUD): not readable from Volt, so the effect stays **observed, not quantified**. Counters from a 10 s `net.fakelag(3)` window: `stats` went from choked 215 / sent 69 to 414 / 134 (so 199 choked and 65 sent in the window, about 3.1 to 1); `net.state()` read `nc10` 28900 to 29200 and `nc1c` 0 to 1 and `choked_cmds` 0 to 1 (those two are instantaneous values); after `net.fakelag(0)` the counters stopped growing.
3. `net.multimove` speed-up: measured with an automatic `CSMG_Silenced` (section 2, "Corrected `multimove` measurements"): about 2.7x, 6.1x and 11.3x a plain run for `n` = 1, 2 and 3, with the weapon firing at its normal rate per server tick. Still open: why the server runs about `0.75 x (n + 1)` ticks per command (the host's netchannel writes are the lead; the server's own command count was not read).
4. `menu.dll` builds: only the rebuilt DLL exposes `chams.*`; the original does not, and no other builds were available to test. Closed as far as the available files allow.

<!-- source by l8z4 -->
