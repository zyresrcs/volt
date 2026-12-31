# CL_Move, the client state, the network channel and the user command

Everything known about how Left 4 Dead 2 builds and sends player input, with the evidence level of each fact.
Build: `engine.dll` TimeDateStamp `0x6AFCB59C`, SizeOfImage `0x73F000` (the one in `L4D2Lua\work`, identical to the installed file).
**checked** = read in IDA and/or tested in the live game. **project** = taken from the user's own internal project (`F:\ZERO L4D2`), not re-checked here.

## 1. Where things are (engine.dll, RVA)

| Thing | RVA | How we know |
|---|---|---|
| `CL_Move(float accumulated_extra_samples, bool bFinalTick)` | `0x7D120` | checked; cdecl, 1291 bytes; the project's signature finds exactly this one (unique) |
| `CL_SendMove` | `0x7CEC0` | checked; in `cl_main.cpp`, builds the `CLC_Move` message; only caller of the message class is this and the constructor `0x4E5B0` |
| Caller of `CL_Move` | `0x18C5F0` (call at `0x18C6AC`) | checked; the only one |
| Client-state getter | `0x82CA0` | checked; `mov eax,[0x4268EC]; add eax,8; retn` |
| Client-state global (a pointer) | `0x4268EC` | checked; `cl = *(engine + 0x4268EC) + 8` |
| `CNetChan::SetChoked` | `0x1B1940` | checked; `++[this+8]; ++[this+0x1C]`; vtable `0x390F5C`, slot 46 (offset `0xB8`) |
| `CLC_Move` vtable | `0x356D34` | checked |

Signature for `CL_Move` (works on any build that keeps the code shape; from the project):
`55 8B EC 81 EC ? ? ? ? A1 ? ? ? ? 33 C5 89 45 FC 56 E8 ? ? ? ? 8B F0 83 7E 68 02 0F 8C`
The first 9 bytes are `push ebp; mov ebp,esp; sub esp,9Ch`, three position-independent instructions, which is why a 5-byte detour can be placed there safely.

## 2. What CL_Move does (read from the decompilation; the flow is right, some conditions are simplified)

1. `cl = getter()`; returns at once unless `cl+0x68 >= 2` (the signon state) and a readiness check (`0x18C4F0`) passes.
2. Decides whether this call is allowed to send a packet (`send`). It does not send when the network channel says it cannot, or when the next-command time `*(double*)(cl+0x70)` is still ahead, or the interface reports it should choke, or `bFinalTick` is false.
3. When `cl+0x68 == 6` (fully connected) it walks the pending command slots and, for each slot that still needs a command, calls `CreateMove` on the client interface (vtable offset `+80`, `(sequence, frametime, active)`), where `frametime` is the host frame time minus `accumulated_extra_samples`. Each call therefore produces **one user command with the current button state**.
4. If `send` is false: calls `netchan->SetChoked()` (vtable `+184`) and increments the **choked-command count `cl+0x4A48`**. If `send` is true: calls `CL_SendMove`.
5. After that it shows the "Connection Problem" warning when the channel has been silent too long.

Calling convention: cdecl `(float, bool)`. IDA also marks `ebx` and `edi` as inputs (it reads them before writing them), so the detour must hand the original the same register values; `multimove.inc` does that.

## 3. The client state ("cl", base = `*(engine+0x4268EC) + 8`)

| Offset | Meaning | Evidence |
|---|---|---|
| `+0x10` | pointer to the network channel | checked (CL_Move calls virtuals on it) |
| `+0x68` | signon state (6 = fully in the game) | checked |
| `+0x70` | double: time of the next command | checked |
| `+0x4A44` | last outgoing command number | checked (used by `CL_SendMove`) |
| `+0x4A48` | choked-command count | checked; read back as 0 in game |

## 4. The network channel (`netchan = *(cl+0x10)`)

| Offset | Meaning | Evidence |
|---|---|---|
| `+0x08` | incremented by `SetChoked` (a sequence number) | checked |
| `+0x10` | a running counter, about 57,000 and rising in a 30-minute session | checked it moves; **role not identified** |
| `+0x1C` | choked-packet counter (incremented by `SetChoked`) | checked |

The pasted snippet's comments (`m_nChokedPackets` at `+0x10`, `m_nOutSequenceNr` at `+0x1C`) are swapped or wrong; the offsets themselves are right.

## 5. The user command (project)

The project's SDK header. The class has a virtual destructor, so the layout is:

| Offset | Field |
|---|---|
| `+0x00` | vtable |
| `+0x04` | `int command_number` |
| `+0x08` | `int tick_count` |
| `+0x0C` | `Vector viewangles` (3 floats) |
| `+0x18` | `float forwardmove` |
| `+0x1C` | `float sidemove` |
| `+0x20` | `float upmove` |
| `+0x24` | `int buttons` |
| `+0x28` | `unsigned char impulse` |
| `+0x2C` | `int weaponselect` |
| `+0x30` | `int weaponsubtype` |
| `+0x34` | `int random_seed` |
| `+0x38` | `short mousedx` |
| `+0x3A` | `short mousedy` |
| `+0x3C` | `bool hasbeenpredicted` |

Offsets are computed from the declaration order and normal alignment; they were not confirmed in IDA.

`CreateMove` is hooked on the **ClientMode** object, vtable index 27: `bool(__fastcall)(void*, void*, float input_sample_frametime, CUserCmd*)`. The same project hooks index 18 (`ShouldDrawFog`) and 37 (`DoPostScreenSpaceEffects`). Our host already hooks a `CreateMove` slot for its own use but does not expose the command to Lua.

## 6. What our host does with it (`multimove.inc`, `net.multimove`)

Calls the original `CL_Move` `n` extra times per frame; before each one writes `netchan+0x10 = -1`, `netchan+0x1C = 255` and `cl+0x4A48 = n`. Measured on a pistol, game window focused: n=2 23 shots/s, 3 60, 4 90, 6 140, 8 177 (normal 1 to 4). Without the three writes the extra calls changed nothing (1 to 3 shots/s, noise). The project's own `CL_Move` detour calls the original 5 more times **without** the writes (its "speedhack"); the writes live separately in its `CreateMove` hook under "Force packet choke experimental". Buttons are ignored while the game window is not the active window.

## 7. Other functions the project locates (client.dll unless noted; RVA in our build)

| Function | Signature found | RVA |
|---|---|---|
| `CalcPlayerView` | unique | `0x20750` |
| `UpdateSpread` | unique | `0x30CBA0` |
| `DrawModels` | unique | `0x144AC0` |
| `AvoidPlayers` | unique | `0x26BD60` |
| `PhysicsRunThink` | unique | `0x166E50` |
| `SetPredictionRandomSeed` | unique | `0x1A0B0` |
| `GetSurvivorSet` | unique | `0x27C7F0` |
| `SharedRandomFloat` | 2 matches (two near-identical functions) | `0x1ACE30` or `0x1ACF00` |
| `CheckForSequenceChange` | 2 matches | `0x193810` or `0x193900` |
| `CL_Move` (engine.dll) | unique | `0x7D120` |

## 8. How the project removes spread (project)

For weapons that use spread, on the tick it fires: save the current spread, call `UpdateSpread`, read the new spread, then subtract `SharedRandomFloat("CTerrorGun::FireBullet HorizSpread", -s, s, 0)` and the `VertSpread` equivalent from the command's view angles (the random seed is first set the way the game does it: `random_seed = MD5_PseudoRandom(command_number) & INT_MAX`, then `SetPredictionRandomSeed(cmd)`), subtract the punch angle, clamp the angles, fix the movement for the new angles, and restore the old spread. It is a per-command correction, so it needs access to the user command. Our `weapon.set_spread(w, 0)` is a different method (zero the weapon's spread value each frame) and does not need it.

## 9. Not known or not done

* What `netchan+0x10` is, and whether the `-1` written there matters (the effect was measured with it written).
* The full set of fields of `CClientState` and the meaning of the second condition in step 2 of section 2.
* A build-independent version of `net.multimove` (it needs the signature plus verified offsets for `cl` and the channel; for now it refuses on any other build).
* User-command access from Lua (silent aim, per-command no-spread, movement correction).

## 10. The user command hook (`usercmd.inc`) and what the reference cheat does in it

* **Where:** `ClientMode::CreateMove`, vtable index 27, `bool(thiscall)(this, float input_sample_frametime, CUserCmd*)`. The object comes from the client.dll signature `89 04 B5 ? ? ? ? E8` (one match, at `0x22863E`): operand = the global array whose first entry is the ClientMode pointer. Our hook calls the original, runs the Lua callbacks, writes back the changed fields, and returns the original bool, or `false` when `cmd.silent` is set (false = the engine does not turn the camera to the command's angles).
* **When the game fills the rest in:** `CInput::CreateMove` (client.dll `0x134260`, `this` = the input object) calls ClientMode first and **afterwards** sets `cmd+0x34 = MD5_PseudoRandom(command_number) & 0x7FFFFFFF`, then builds the checksum. So `random_seed` is 0 inside the hook, and edits made in the hook are what get checksummed and sent. Commands live in a ring of 150 entries, 88 bytes apart (`88 * (n % 150)`).
* **`MD5_PseudoRandom`** is client.dll `0x3DE670`: MD5 of the 4-byte number, returning the **unaligned dword at digest+6** (not digest+12). `ucmd.seed` reimplements it and equals the engine's stored seed on 60 of 60 commands.
* **Command 0** is the temporary command `CInput::ExtraMouseSample` builds to sample the mouse. It is never sent but its return value turns the camera, so editing it makes the view jump. The reference cheat skips it (`if a2[1] == 0`); so does the host.
* **Prediction seed:** `SetPredictionRandomSeed(cmd)` (client.dll `0x1A0B0`) copies `cmd+0x34` to the global at client.dll `0x6BF868` (`-1` for a null command). `SharedRandomFloat(name, min, max, extra)` (client.dll `0x1ACE30`, cdecl, float result) hashes that seed with `name` and draws from it. The integer version, `SharedRandomInt`, has the same first 100 bytes and sits right after it (`0x1ACF00`).

Reference cheat, inside its `CreateMove` (its own addresses; the command is `a5` of `0x101180` and `a2` of `0xFF300`):

| Feature | What it does |
|---|---|
| No spread, no recoil | with `buttons & 0x21 == 1`: write `cmd.random_seed` to the prediction-seed global; `x = weapon+0xD0C` (current spread); `cmd.pitch -= SharedRandomFloat("CTerrorGun::FireBullet HorizSpread", -x, x, 0) + punch.x`; `cmd.yaw -= SharedRandomFloat("...VertSpread", -x, x, 0) + punch.y`; `cmd.roll -= punch.z`. The "no recoil" and "no spread" modes are the same code. |
| Bunny hop | needs jump held and move type walking: in the air clear `IN_JUMP`; on the ground clear it if it was already set on the previous command (so every jump is a fresh press). |
| Auto strafe | zero `forward`; side = +-450 chosen from the mouse's yaw change against `atan(30 / speed)`; above that angle the yaw is steered to the velocity direction. "Storm" mode is a variant. |
| Auto pistol | alternate `IN_ATTACK` on every command while the mouse button is held (weapon types 1 to 6); right button toggles `IN_ATTACK2` for type 8. |
| "TP" | `cmd.tick_count = 0x7FFFFFFF` while a key is held. Needs a remote server (lag compensation); no effect on your own listen server. |
| "Hannibal speed" | `cmd.viewangles.z` set to a huge value (`2096152002` as the float bit pattern). |
| Airstuck, no fall, no smoker damage, lag exploit | all add large values to `netchan+8` (the outgoing sequence number) and patch their own history of it: the server then treats the commands as lost. Only meaningful against a remote server. |
| Fake lag | forces the choked-packet counters (section 4). |
| Rapid fire, speedhack | section 6 (`net.multimove`). |

All of it is skipped when the command is null or `command_number == 0`.
