# Volt — Full documentation (client / server / bridge / host)

Generated on 2026-12-28 from the source code (Volt + `L4D2Lua/menu`) and checked against the binaries
with REA (static PE analysis) and IDA (`client.dll`, `engine.dll`). Project scope: Left 4 Dead 2,
**offline / self-hosted** use only.

> Terminology note: "client/server" is used in TWO different senses in this project.
> 1. **Volt ↔ host bridge**: Volt (Tauri) is the TCP *client*; the host DLL inside the game is the TCP *server*.
> 2. **The game**: `client.dll`/`engine.dll` (client side) vs `server.dll` (server side, which only exists if you are the host of a listen server).

---------------------------------------------------------------------------------------------------

## 1. Components

| Component | Path | Architecture | Role |
|---|---|---|---|
| **Volt** (UI) | `F:\Projects\Tauri\Volt` | x64, Tauri 2 + TS/Vite + Rust | Monaco editor, console, Inject/Run/Unload buttons |
| `volt.exe` | `src-tauri\target\debug\volt.exe` | x86_64 | Volt binary (sha256 `f705f374…669a`) |
| **Host DLL** `menu.dll` | `F:\Projects\L4D2Lua\menu\out\menu.dll` | **x86** | Injected into `left4dead2.exe`; contains Lua 5.4, hooks, ImGui and the TCP server (sha256 `1d028b6c…0fab`, 1,083,904 B, no exports, imagebase `0x10000000`) |
| `injector.exe` | `menu\out\injector.exe` | x86 | LoadLibraryW injector (sha256 `885fb454…d568`) |
| Resolver | `L4D2Lua\resolver\resolver.hpp` | — | Resolves functions by signature/RTTI/slot and checks the build |
| Analysed game binaries | `L4D2Lua\work\{client,engine,server,vstdlib,shaderapidx9}.dll` + `.i64` | x86 | IDA databases |

Dependencies (REA `inspect_pe_imports`):
- `menu.dll` imports 7 DLLs / 155 functions: `USER32`(30), `d3d9`(1), `WS2_32`(16), `bcrypt`(1), `KERNEL32`(101), `SHELL32`(2), `IMM32`(4).
  Winsock = TCP server, `bcrypt` = token RNG, `SHELL32` = `SHGetFolderPath` (LOCALAPPDATA), `d3d9` = `Direct3DCreate9`.
- `injector.exe`: only `KERNEL32` (78 imports). Key APIs: `OpenProcess`, `VirtualAllocEx`, `WriteProcessMemory`, `CreateRemoteThread`, `IsWow64Process`.
- Volt crates: `tauri 2`, `tauri-plugin-opener 2`, `serde`, `serde_json` (Cargo.toml). Frontend: `@tauri-apps/api 2`, `@fontsource/inter`, `@fontsource/space-grotesk`, Vite 8, TS 6.

## 2. Overall architecture

```
┌────────────── Volt (x64, Tauri) ──────────────┐        ┌────────── left4dead2.exe (x86)            ──────────┐
│ WebView: main.ts / console.ts / luadoc.ts      │        │  menu.dll (host)                                      │
│  └ iframe editor.html (Monaco)                 │        │   ├ Init thread (resolver, hooks, ConCommand)         │
│        │ invoke()            ▲ emit()          │        │   ├ ServerThread  TCP 127.0.0.1:<ephemeral>  ◄──┐     │
│ Rust: bridge.rs                                │  TCP   │   ├ Game thread (FSN stage 5): ALL Lua execution      │
│   session_loop ──reads session.json────────────┼───────►│   ├ Render thread (D3D9 Present): ImGui draw/ui       │
│   TcpStream (CLIENT) ─── JSON per line ────────┼────────┼───┘                                                   │
│   inject(): powershell + injector.exe ─────────┼─ LoadLibraryW ─► Init()                                       │
└────────────────────────────────────────────────┘        └───────────────────────────────────────────────────────┘
        %LOCALAPPDATA%\L4D2Lua\session.json  {port, token, pid}  (written by the host, deleted on unload)
```

## 3. Volt — Rust side (`src-tauri/src`)

### 3.1 `main.rs` / `lib.rs`
`run()` creates the Tauri Builder, loads `tauri_plugin_opener`, calls `bridge::start(app_handle)` in `setup` and registers the commands:
`inject`, `execute_script`, `reset_lua`, `bridge_connected`, `unload`.

### 3.2 `bridge.rs` (the TCP *client*)
- **Constants**: `CREATE_NO_WINDOW = 0x08000000`, `MAX_SCRIPT_BYTES = 1 MiB`. Global state: `WRITER: Mutex<Option<TcpStream>>`, `NEXT_ID: AtomicU64` (starts at 1).
- **`session_loop`** (background thread, 1 s interval): reads `%LOCALAPPDATA%\L4D2Lua\session.json` → `connect_timeout(127.0.0.1:port, 500 ms)` → `run_connection`.
- **`run_connection`**: `TCP_NODELAY`, stores a clone as `WRITER`, sends `{"t":"auth","token":…}` and reads JSON lines. Forwards them to the frontend as Tauri events:

| Host message (`t`) | Tauri event | Payload |
|---|---|---|
| `hello` | `volt-status` `{connected:true}` + `volt-message` success "Attached to the game (Lua 5.4)" | `build`, `lua` |
| `print` | `volt-message` | `{level,text}` |
| `result` | `volt-result` | `{id,ok,err}` |
| `state` | `volt-state` | `{ingame,maxclients,local}` |

  When the socket closes: `WRITER=None`; if a `hello` had been received, it emits `volt-status {connected:false}` and the notice "Disconnected from the game."
- **Tauri commands**
  - `bridge_connected() -> bool`.
  - `execute_script(code) -> id`: rejects empty or >1 MiB; sends `{"t":"run","id":N,"code":…}`.
  - `reset_lua()`: sends `{"t":"reset"}`.
  - `unload(quit_game)`: sends `{"t":"unload"}`; if `quit_game`, `taskkill /PID <pid> /F` with the PID from `session.json`.
  - `inject()`: see §3.3.
- `send_line` appends `\n`; if the write fails it drops the `WRITER` and returns "Connection to the game was lost".

### 3.3 `inject()` flow
1. If a bridge already exists → "Already attached.".
2. `find_game()`: PowerShell `Get-CimInstance Win32_Process` filtering `left4dead2.exe` (PID + CommandLine).
3. Requires **exactly 1** `left4dead2.exe` process.
4. `host_dir()`: `%VOLT_HOST_DIR%` → `<dir of volt.exe>\host` (if `menu.dll` exists) → fixed fallback `F:\Projects\L4D2Lua\menu\out`.
5. Runs `injector.exe <pid> <menu.dll> --confirm-insecure` (no window). On success → "Injected into PID N. Waiting for the host to start...". The rest is done by `session_loop` when `session.json` appears.

### 3.4 Tauri configuration
- `tauri.conf.json`: id `com.l8z4.volt`, window `main` 1000×700 (min 700×500), **no decorations**, background `#0f0f0f`, `withGlobalTauri: true`, dev `http://localhost:1420`, dist `../dist`.
- Window permissions: close/minimize/maximize/unmaximize/toggle-maximize/start-dragging/is-maximized/set-always-on-top + `core:event` (listen/default).
- `capabilities/default.json`: `core:default`, `opener:default`.
- Release profile: LTO, `opt-level 3`, `panic=abort`, `strip`.

## 4. Volt — frontend (`src/`)

| File | Function |
|---|---|
| `main.ts` (434 lines) | Custom title bar (min/max/close/drag/double-click), navigation between 3 views (`home`, `editor`, `lua-doc`), editor toolbar: **Inject, Run, Unload** (left) and **Clear, Open, Save** (right). Open/Save use the File System Access API (`showOpenFilePicker`/`showSaveFilePicker`, filters `.lua .luau .txt`). The `editor-run`/`editor-save` shortcuts arrive by `postMessage` from the Monaco iframe. `Unload` opens `confirmUnload()` (Cancel / Unload only / Unload + quit game). |
| `console.ts` | Output panel + `createStatusPill`; `initBridgeEvents()` listens to `volt-status/message/result/state`; exports `log`, `isAttached`, `onStatus`. |
| `luadoc.ts` | Static "Lua API" view: `API` array grouped by `scope` `client`/`server`, example and limits. **Must be kept in sync** with `luahost.inc`/`entsv.inc`. |
| `confirm.ts` | Custom dialog (no Tauri plugin). |
| `notifications.ts`, `motion.ts`, `styles.css` | Toasts, animations, styles. |
| `public/editor.html` + `public/vs/**` | Monaco (loader.js), JetBrains Mono fonts. |

User flow: Inject → (host starts TCP, writes session.json) → `hello` → Run sends `run` → `result` + `print` come back.

## 5. Bridge protocol (JSON, one object per line, `\n`)

Transport: loopback TCP `127.0.0.1:<ephemeral port>`, `listen(1)` (one client at a time), `TCP_NODELAY`, non-blocking.
Authentication: random 16-byte token (32 hex characters) from `BCryptGenRandom`; it must arrive in the first message within **5 s** or the connection is closed.

**Volt → host**

| `t` | Fields | Effect |
|---|---|---|
| `auth` | `token` | Authenticates; replies `hello`. Bad token → closes the connection. |
| `run` | `id`, `code` | Queues a Job (max 1 MiB, otherwise `result ok:false "script too large (1 MB limit)"`). |
| `reset` | — | `g_reqReset`: closes the Lua state, empties the queue, emits "Lua state reset". |
| `unload` | — | `g_unload=true` (same as `l4d2menu unload`). |
| `ping` | — | Replies `{"t":"pong"}` (the current Volt does not use it). |

**Host → Volt**: `hello {build:"l4d2lua-host 1", lua:"5.4"}`, `print {level,text}`, `result {id,ok,err}`, `state {ingame,maxclients,local}` (sent when it changes, checked every 30 frames), `pong`.

Limits: input buffer max 4 MiB (otherwise it closes); output queue max 4000 messages; the host's JSON parser is flat (string/number/bool values) with `\uXXXX` and surrogate support. On connect, the previous output queue is emptied.

## 6. Host DLL (`L4D2Lua/menu/menu.cpp` + `*.inc`)

### 6.1 Startup (`Init`, thread created from `DllMain`)
1. Opens `menu.log` next to the DLL. It does not check how the game was started.
2. Waits up to 60 s for `client.dll`, `engine.dll`, `vstdlib.dll`.
3. Interfaces via `CreateInterface`: `VClient016`, `VClientEntityList003`, `VEngineClient013`, `VEngineCvar007`. If one is missing, it aborts (2).
4. Resolver by signature for **FrameStageNotify** (slot 34), **CreateMove** (slot 20) and the **ConCommand ctor**; checks that they are in the `CHLClient` vtable.
5. Registers the ConCommand `l4d2menu [unload]` (using the game's ctor and restoring the list head `g_pConCommandBaseList`, client RVA `0x888928`).
6. Vtable hook of the real D3D9 device (global in `shaderapidx9.dll` RVA `0xD3EE8`): `Present` (slot 17) and `Reset` (slot 16) + `SwapChain::Present`.
7. IAT hooks of `SetCursorPos/ClipCursor/SetCursor` in "left 4 dead 2" modules (to release the mouse while the menu is open).
8. `BridgeStart()` (TCP server) and `SpeedStart()`.

Abort codes: 2 modules/image/interface, 3 resolver/ConCommand, 5 D3D9.

### 6.2 Thread model (golden rule)
- **All Lua runs on the game thread** (`CHLClient::FrameStageNotify` stage 5), the same as ConCommand and CreateMove callbacks.
- The TCP thread only parses and enqueues (`g_in`) / drains the output (`g_out`).
- The render thread (Present) only touches POD structures: the `g_uiQ`/`g_drawQ` queues, already *committed* (`CommitUiFrame`/`CommitDrawFrame` after the `frame` event) — this avoids ImGui's "Missing End()!" crash (see `docs/L4D2-references.md`).
- `LuaTick` per frame: pending reset → up to 8 jobs → `map` event on entering a game → `frame` event → commit UI/draw → every 30 frames `state`.

### 6.3 Lua 5.4 sandbox
Libraries: base, coroutine, table, string, math, utf8. **No** io/os/package/debug; `dofile/loadfile/require = nil`. Max memory **64 MB**; instruction budget: **50,000,000** per `run`, **3,000,000** per callback (hook every 1000). A callback that fails is **removed**. Chunk name `=volt`, text mode.

### 6.4 Events and globals
`print`, `warn`, `on("frame"|"map", fn) -> id`, `off(id)`.

### 6.5 Lua API by scope

**CLIENT** (`client.dll`/`engine.dll`; works against any server, the remote server may ignore it)

| Table | Functions | Implementation |
|---|---|---|
| `game` | `ingame, local_index, max_clients, frame` | `VEngineClient013` vtable: slot 26 `IsInGame`, 12 `GetLocalPlayer`, 21 `GetMaxClients` |
| `ent` | `valid, health, team, alive, origin, class, flags, zombie_class, active_weapon, velocity` | SEH-safe entity read: entity table `client+0x74A574 (+0x28 + idx*8) − 8`; offsets `m_iHealth 0xEC`, `m_iTeamNum 0xE4`, `m_fFlags 0xF0`, `m_vecOrigin 0x124`, `m_lifeState 0x147`, `m_zombieClass 0x1C90`, active weapon `0x1084` (EHANDLE &0xFFF); `class` via ClientClass (`vtable[1]`) |
| `view` | `angles, w2s, screen, punch, set_punch, set_angles` | `GetViewAngles` slot 19, `SetViewAngles` slot 20; view matrix `engine+0x601F9C`; punch through the `m_vecPunchAngle` netvar (limit ±90) |
| `weapon` | `spread, set_spread` | float at `weapon+0xD0C` (0..90, client copy only) |
| `cvar` | `get, set` | `VEngineCvar007` slot 10 `FindCommandBase`; layout verified per object (`+0xC` name, `+0x1C` parent, `+0x2C` float, `+0x30` int) |
| `cmd` | `server(text)` | `IVEngineClient::ServerCmd` slot 6; 1..200 chars, no `;`/line breaks/control characters |
| `netvar` | `offset(class, prop)` | Walks the RecvTables (`CHLClient` vtable slot 7 = GetAllClasses), depth ≤8, cached |
| `speed` | `set(0.1..5), get` | Patches vtables: client `C_TerrorPlayer::GetPlayerMaxSpeed` (RVA `0x26ADD0`, signature `55 8B EC 83 EC 10 56 8B F1 8B 06 8B 90 C0`) and, if `server.dll` exists, `CTerrorPlayer::UpdateMaxSpeed` (RVA `0x30CE40`, field `m_flMaxspeed @ +0x1FFC`) |
| `input` | `key_down, key_pressed` | `GetAsyncKeyState`, without touching game memory |
| `ui` | `clear, begin, finish, text, separator, same_line, button, checkbox, slider_float, slider_int` | ImGui with 1 frame of latency |
| `draw` | `clear, box, box_filled, line, circle, text` | Queue-based ESP overlay |

**SERVER / host-only** (`server.dll`, only if you are the listen server; build gate `SizeOfImage 0x982000`, `TimeDateStamp 0x6AFCCCA0`)

| Function | Game native | RVA (server.dll) |
|---|---|---|
| `sv.ready` | resolves the base + checks the build | — |
| `sv.set_health` (0..8000) | `CBaseEntity::SetHealth` thiscall | `0x5AB60` |
| `sv.teleport` | `CBaseEntity::SetOrigin` thiscall(Vector*) | `0x521B0` |
| `sv.set_velocity` (±8000) | `CBaseEntity::SetAbsVelocity` | `0x5E570` |
| `sv.kill` | `CBaseEntity::Kill` | `0x5A170` |
| `sv.get_prop_int / set_prop_int` | `CNetPropManager::Get/SetPropInt` stdcall(ent, name[,val]); `-1` = "not found" | `0x12A380 / 0x12A3A0` |
| (internal) entity lookup | `CGlobalEntityList::NextEnt` + `CBaseEntity::entindex`; `gEntList` | `0xB4340`, `0x253A0`, `0x7E0760` |

### 6.6 Unload (`unload`)
Source: the Unload button, the `unload` message or `l4d2menu unload`. On the game thread (stage 5): closes the menu, `LuaClose`, `SpeedRestore`, restores the FSN/CreateMove slots, unregisters the ConCommand → `g_gameDown`. The render thread uninstalls the D3D9 hooks, destroys ImGui, restores WndProc → `g_renderDown`. `UnloadThread` removes the IAT hooks, stops the bridge (deletes `session.json`), waits for in-flight operations and calls `FreeLibraryAndExitThread`. With "quit game", Volt also runs `taskkill /F` on the PID.

### 6.7 Debug menu (ImGui)
`Insert` opens/closes the "L4D2Lua test bench": tabs Status, Game, Threads, Levels, Log; buttons "Run resolver checks" and "Run game checks". It releases the mouse by writing `cl_mouseenable` (only with a verified layout).

### 6.8 `injector.exe`
`injector <pid> <dll> --confirm-insecure` (required argument; it no longer checks how the game was started). Checks that the DLL exists, opens the process, requires a **32-bit (WOW64)** process, `VirtualAllocEx`+`WriteProcessMemory` of the path, `CreateRemoteThread(LoadLibraryW)`, waits 15 s and returns the HMODULE (0 = failure → exit 1).

## 7. Verification with IDA (game binaries)

`client.dll` (imagebase `0x10000000`):

| Item | RVA | Result |
|---|---|---|
| `CHLClient::CreateMove` | `0xA8B30` | ✔ Signature `55 8B EC 51 56 6A 00 6A 01 8D 4D FF E8…` matches |
| `CHLClient::FrameStageNotify` | `0xB1C70` | ✔ Signature `55 8B EC 83 EC 18 8B 0D…` matches |
| `ConCommand_ctor` | `0x3D3830` | ✔ Signature matches |
| `C_TerrorPlayer::GetPlayerMaxSpeed` | `0x26ADD0` | ✔ Signature `55 8B EC 83 EC 10 56 8B F1 8B 06 8B 90 C0` matches (`sub_1026ADD0`) |
| `g_pConCommandBaseList` | `0x888928` | ✔ Named in IDA |
| Entity table | `0x74A574` | `unk_1074A574` (.bss area, not loaded from the file — normal) |

`engine.dll` — `CEngineClient` vtable at RVA `0x359DEC`:

| Slot | Function | RVA | Use in the host |
|---|---|---|---|
| 6 | `ServerCmd` | `0x5CE40` | `cmd.server` ✔ |
| 12 | `GetLocalPlayer` | `0x5D030` | `game.local_index` ✔ |
| 19 | `GetViewAngles` | `0x5D130` | `view.angles` ✔ |
| 20 | `SetViewAngles` | `0x5D160` | `view.set_angles` ✔ |
| 21 | `GetMaxClients` | `0x5D290` | `game.max_clients` ✔ |
| 26 | `IsInGame` | `0x5F1A0` | `game.ingame` ✔ |
| 27 | `IsConnected` | `0x5F1B0` | "Connected" snapshot ✔ |

View matrix `engine+0x601F9C`: unnamed in IDA and outside the loaded image (.bss), can only be verified live.
`server.dll`: the IDA database was not available in this session; the addresses in §6.5 come from the earlier analysis documented in `docs/L4D2-references.md` (VScript tables), **not re-verified here**.

## 8. Verification steps and limits (honesty)
- REA: only static PE tools (imports/exports/identity). Its decompilation provider (Ghidra/IDA) **is not configured** in REA, so there was no decompilation through REA; it was done through `ida-mcp`. `volt.exe` and `menu.dll` were opened in REA but not analysed beyond imports/exports.
- None of this has been run against a live game in this session (same as the rest of `docs/L4D2-references.md`).
- If the game build changes (`client 0x963000/0x6AFCCCAB`, `engine 0x73F000/0x6AFCB59C`, `server 0x982000/0x6AFCCCA0`), the host disables the dependent parts instead of taking the risk.

## 8b. Full server-side surface (IDA, `server.dll`)
See [`L4D2-server-vscript-surface.md`](L4D2-server-vscript-surface.md): **373 native functions** in 22 classes (CBaseEntity 54, CBaseAnimating 24, CNetPropManager 23, CDirector 56, TerrorNavArea 68, CTerrorPlayer 50, CTerrorWeapon 10, CNavMesh 20, CNavLadder 15, CEntities 11, etc.) with their real RVAs. Checked in IDA: every address used by `sv.*` (`0x5AB60, 0x521B0, 0x5E570, 0x5A170, 0x253A0, 0xB4340, 0x12A380, 0x12A3A0, 0x30CE40`) is a valid function start; `gEntList` = `0x7E0760`.
`client.dll` has no VScript table (only RTTI), so the client side is reached through versioned interfaces (`VClient016`, `VEngineClient013`, `VEngineCvar007`), netvars (RecvTables) and the signatures in §7.

## 8c. Generated `sv.<Class>.<Function>` bindings (2026-12-28)
Files: `L4D2Lua/menu/svall.inc` (runtime, hand-written), `L4D2Lua/menu/svall_table.inc` (**generated** from IDA: RVA, convention, types, instance type), `src/luadoc_sv.ts` (generated documentation for the Lua API tab). Generator: `gen_sv.py` (session scratchpad; source data = Hex-Rays pseudocode of the 22 registration functions + the header of each native).

- **373 natives** described and **all 373 callable** (the 37 that were first left as UNSUPPORTED were resolved in IDA, see below). None tested live.
- **How the 37 were resolved** (reading `retn N`, disassembly and the script signature):
  - vector getters with `retn 0` (`GetOrigin, GetForwardVector, GetVelocity, GetLocal*, GetBaseVelocity, GetAngles, GetLocalAngularVelocity`, `TerrorNavArea.GetCenter`, `CNetPropManager.GetPropVector/GetPropVectorArray`) return a **pointer to an internal vector** (flag 16: 3 floats are copied from `eax`);
  - virtual thunks `jmp [eax+X]` (`SetModel, DebugDrawFilled, EyePosition, EyeAngles, HasEverBeenInjured, __KeyValueFrom*`) → the script signature is valid; those returning a vector use a hidden output buffer (flag 8);
  - `TakeDamageEx` (`retn 0x2C` = 11 dwords) → vectors **by value**; `SetLocalOrigin/Angles` and `FindRandomSpot/TryGetPathableLocationWithin` were false "userpurge" calls from IDA (the `edi/ebx/esi` registers are not real inputs: all of them are called from a standard template);
  - `GetHealth` and `TerrorNavArea.GetID` point to ICF-folded functions that IDA shows as `Concurrency::…` (RVA `0x49F20` and `0x2E2470`);
  - `GetContext` (variant return, 16 B with an `int16` type at +8) and `Convars.SetValue` (variant by value, 4 dwords) supported with `ScriptVariant_t` packing (int/float number, boolean, string); `GetEntityHandle` returns the handle through an output buffer; `GetReplaceParm` had its signature inline (1 int).
  - Less certain: `GetOutputTable` (IDA marks it with `ebx/esi` as inputs) and the variants (types 30/33): interpretation by inference.
- **Instances**: entities → `self` = entity index (or raw pointer); `CDirector` = global pointer `server+0x83B1B8`; `CNavMesh` = `server+0x875590`; `CEntities/Convars/CScriptEntityOutputs/CScriptResponseCriteria/CNetPropManager` = static objects (`+0x8305E9/EB/EA, +0x8345F0, +0x7A1014`); `TerrorNavArea/CNavLadder/Decider/AI_Response` = pointer returned by another call.
- **Types**: int, bool, float, string, vector/qangle (3 numbers), `handle` (index <4096, raw pointer or nil; returns a pointer as an integer → `sv.index(ptr)`). Helpers: `sv.index`, `sv.ptr`, `sv.list`.
- **Mechanism**: an `__asm` trampoline that pushes the arguments and calls with ECX=this; supports thiscall/stdcall/cdecl, `float` return (st0) and SEH. **Tested outside the game** with local functions of each convention (thiscall, stdcall, cdecl, float return, recovery after an exception) and 1000 calls with too many and too few arguments without corrupting the stack (the trampoline saves and restores `esp`). Compiles cleanly (`BUILD OK`, `menu.dll` 1,108,992 B).
- **Not tested live**: these are raw native calls; a wrong argument type can corrupt the game. Try harmless functions first (`sv.CBaseEntity.GetClassname(i)`, `sv.CDirector.IsTankInPlay()`).

## 8d. Client-side expansion (2026-12-28)
- **Host** (`L4D2Lua/menu/clientall.inc`, included from `luahost.inc`): `engine.{time,player_info,player_for_userid,level,level_short,key_for}` (slots 14, 8, 9, 52, 53, 22 of `VEngineClient013`), `cmd.client` (slot 7 `ClientCmd`), `netvar.{classes,props,dump}` (walks `GetAllClasses` and the RecvTables: every class and property of the running build), `ent.get/ent.set` (any networked property by name; local client copy only) and `cvar.info/get_string` (help, flags, default value and string of the live ConVar).
- **Slots verified in IDA** (`engine.dll`, `CEngineClient` vtable @ `0x359DEC`, 180 slots): the order matches the 2013 SDK's `IVEngineClient013` (6 ServerCmd, 7 ClientCmd, 8 GetPlayerInfo [144 B struct: name@+8, userID@+40, friendsName@+84], 9 GetPlayerForUserID, 14 Time → `Plat_FloatTime`, 52/53 level name). From 28 to 69 the SDK order matches the shape of each prototype (argument count, types, return) and several functions confirm it with their own strings (`HideLoadingPlaque` @29, `Sound_ExtraUpdate` @35, level names @52/53, `RegisterDemoCustomData`/`RecordDemoCustomData` @137/138). From 70 on, the L4D2 build deviates from the SDK and the prototypes no longer fit, so only what has its own evidence is named. The UI marks each name with its confidence level: IDA, string, shape (SDK + prototype shape), SDK (order only), wired (used by Lua). **31 slots remain unnamed** (level 0: 70, 71, 76, 99–101, 110, 111, 124, 125, 135, 136, 139–146, 166–172, 176–179); the ones that are simple forwarders show their body as a hint (`body: …`). Named from the function body: demo block 79–86 (four calls to a global `demoplayer` object and two to `demorecorder`), `CheckPoint` @77 and `DrawPortals` @78 (strings), `GetTimescale` @88 and `SetOcclusionParameters` @93; get/set pairs on the same global (113/114, 115/116, 153/154) and `nullsub` @120. After those, the gaps in the SDK order were filled with structural evidence: classes by RTTI (`CSplitScreen` @126–134, `CEngineBugReporter` @157/158, `CXboxSystem` @122/123, `CColorCorrectionTools` @101), the mixer module (@147–149), `Cbuf_AddText` strings (@103, @107), the trio `SaveAllocMemory`/`SaveFreeMemory`/`GetNetChannelInfo` (@72–74), `DebugDrawPhysCollide` (@75, wireframe), `SolidMoved`/`TriggerMoved`/`ComputeLeavesConnected` (@161–163, by shape and by the `memset` + 'Cannot load corrupted map'). In this L4D2 build slot 91 is `IsLevelMainMenuBackground` (there is no `IsReplay`), so the 91–98 block follows the SDK without that method.
- **Console catalog** (`src/cvars_data.ts`, generated): the calls to the `ConVar` and `ConCommand` constructors were read in IDA in `client.dll` (1,660), `engine.dll` (1,068) and `server.dll` (2,297); after merging duplicates **4,528** unique entries remain (3,549 variables, 979 commands) with default value, FCVAR flags, help text and source module. Some help texts are missing when the constructor used does not take a help string.
- **Volt UI**: **Console** tab (`src/cvars.ts`: search, filters by type/module/cheat, click to copy the Lua call) and the expanded **Lua API** tab (`src/luadoc_cl.ts`: new client groups, table of the 180 engine slots, `sv.*` with cards). The obsolete entry `view.get_angles_raw` was fixed (it no longer exists in the host).
- **Not tested live**: neither the new bindings nor the `ConVar` offsets used by `cvar.info` (`help@+0x10, flags@+0x14, default@+0x20, string@+0x24`, from the standard 2013 SDK layout).

- **Engine state getters** (`clientall.inc`, `EngRegGetters`): `engine.is_paused`, `timescale`, `is_hltv`, `is_taking_screenshot`, `is_menu_background`, `is_edit_mode`, `is_low_violence`, `is_commentary`, `is_loading_image`, `map_load_failed`, `level_has_water`, `demo()` (table with the state and ticks of `CDemoPlayer`/`CDemoRecorder`) and `split_active/split_slot/split_slot_valid/split_player`. All read-only. The calls go through `SvRawCall` (SEH and `esp` restored); floats (`timescale`, `demo().timescale`) come back through `st0`. Checked in IDA: `CDemoPlayer` reads `+0x5D0` (playing), `+0x578` (start tick) and `fld [ecx+5D8h]` (scale); booleans are returned in `AL`. Not run live.

## 8e. Results of the first live run (2026-12-29, `self_test.lua`)
60 PASS / 2 WARN / 3 FAIL out of 65. **Confirmed in the game**: `engine.level/level_short` (slots 52/53), `engine.player_info` (144 B structure: name@+8, userID@+40), `engine.timescale/demo`, the RecvTable walk (`netvar.classes` 287, `props CTerrorPlayer` 790, `m_iHealth`@0xEC), `ent.get` (with width in bytes), `cvar.info` (flags 532736 = 0x82100 and correct default values: offsets +0x10/+0x14/+0x20/+0x24 verified), `CDirector` (instance at `server+0x83B1B8`) and the `sv.*` natives with `this` = entity (`GetHealth` matches the client, `GetMaxClip1` = 15 for the pistol).
**Root cause of the `CNetPropManager`/`CEntities` failures**: the `handle` parameters and returns are *script instance handles*, not pointers. The server converts with `vm->vfn[26](vm, hscript, desc)` (`vm = *(server+0x834630)`) and creates the handle with `CBaseEntity::GetScriptInstance` (`this` = entity, RVA `0x548A0`). `FindByClassname` did work (it returned a valid handle; the test's `sv.index(handle)` was the mistake). The host now converts in both directions (`svall.inc`: `SvEntToHScript`, `SvHScriptToObj`) and `sv.get_prop_int/set_prop_int` were rewritten with handles. `ent.velocity` now also tries `m_vecVelocity[0..2]`.
**Pending**: the client's position and angles (`ent.origin` +0x124, `view.angles`) come out as 0, 0, 0 for the local player even though the server gives real values; `scripts/diag_client_state.lua` collects the data to resolve it.

**Second live run (00:18–00:20)**: the client position matches the server's (588.00, 5721.71, 2848.03) and the bots', so `0x124` is correct and the zeros of the first run were transient (the client had not yet received its state; `self_test.lua` now waits ~90 frames after loading the map). `view.angles` = (19.1, -86.6), with a yaw identical to the server's. The weapon in hand gives (0, 0, 0) on the client because it is attached to the player (relative position). In L4D2 the position travels in cells (`m_cellbits`=5, `m_cellX/Y/Z`) and through `cslocaldata/csnonlocaldata.m_vecOrigin`, all on the same `+0x124` field. `ent.get` now accepts dotted paths (`localdata.m_vecVelocity[0]`, offsets +0x100/+0x104/+0x108) and infers the width of integer properties from the distance to the next one (e.g. `m_nWaterLevel` +0x146 → 1 byte, before it read garbage).

**Third live run (00:29): 69 PASS / 0 WARN / 0 FAIL** (read-only, `WRITES=false`). Also confirmed: `sv.get_prop_int` (100) after calling the native with `ecx` = the `CNetPropManager` object (`server+0x7A1014`), as the engine does; the view matrix and the screen size (`view.w2s` of a point 300 u in front of the camera lands at 0.500, 0.496 from the centre, at 640x480); `ent.get` with inferred width and with a dotted path. Not yet verified: writes (`WRITES = true`), `ent.velocity` while moving (it gave 0, 0, 0 with the player standing still) and the natives that change state (`SetHealth`, `ForceNextStage`, etc.).

## 8f. Volt: editor, script library, console and MCP (2026-12-29)
- **Editor** (`public/editor.html` + `apiIndex()` in `luadoc.ts`): the main page hands the iframe `window.VOLT_API` (460 documented functions) and Monaco offers hierarchical autocomplete (`sv.` → classes → functions, with parameter templates), hover help and signature help with the active parameter. The 373 server natives carry Valve's original help text when it exists.
- **Script library** (`src-tauri/src/scripts.rs`, button in the editor bar): `list_scripts` / `read_script` read only flat `.lua/.luau` names inside `VOLT_SCRIPTS_DIR` → `<volt.exe>\scripts` → `F:\Projects\L4D2Lua\scripts` (no separators or `..`, max 1 MB).
- **Console**: Copy buttons (respects the filter) and an All / Warnings+ / Errors filter.
- **Multi-client bridge** (`luahost.inc`): up to 8 authenticated clients, each with its own cursor over the message queue; `hello` only goes to the client that authenticates. **MCP server** (`L4D2Lua\mcp\volt_mcp.py`, 7 tools, run ids starting at 1,000,000,000) so Claude can run Lua and read the output; tested against a simulated host (18 checks). Pending: validate it live with the new host loaded.

**Verified live (2026-12-29, host `l4d2lua-host 2`)**: the multi-client bridge accepts Volt and another client at the same time (log: `client connected (2 total)`, and when one disconnects `(1 left)`, Volt stays connected); a run through the MCP client takes ~0.1 s and `self_test.lua` gives 69 PASS / 0 FAIL (73 with `WRITES = true`). Writes confirmed: `sv.CBaseEntity.SetHealth(me, 60)` and `sv.CTerrorWeapon.SetClip1(weapon, 5)` show up on the client after a few frames (`ent.health` = 60, `ent.get(weapon, "m_iClip1")` = 5) and are restored (100 and 15). Still not tested live: the natives that move the player or the map (`SetOrigin`, `SetAbsVelocity`, `Kill`) and the Director ones.

**Game-changing natives, verified live (2026-12-29)**: `sv.CBaseEntity.SetOrigin` (+48 u: the server and the client see the new height and the player lands where they were), `SetVelocity` (script name of the native `SetAbsVelocity`, RVA `0x5E570`; vz = 173 u/s after asking for 200), `ent.velocity` with real values while moving (67, -236, 170), `Kill` on a common infected (the entity disappears), `CDirector.WarpAllSurvivorsToCheckpoint` (the four survivors move ~2,500 u and are put back with `SetOrigin` with a deviation of 0.0) and `ForceNextStage` (throws no error; no observable effect outside a finale). Director reads: `GetHighestFlowSurvivor`/`GetLowestFlowSurvivor`/`GetRandomSurvivor` now return the entity index (handle conversion). Note: `GetTimeSinceSpecialZombieKilled` requires an argument. `scripts/write_test.lua` repeats the reversible tests (with `KILL_ONE_INFECTED` and `WARP_TEAM` disabled by default): 8 PASS / 0 FAIL live.

**Incidents (2026-12-29 00:50 and 00:57): two `left4dead2.exe` crashes caused by a wrongly derived signature.** The Steam dumps (`C:\Program Files (x86)\Steam\dumps\crash_left4dead2.exe_*.dmp`) show an access violation in `server.dll` inside the per-frame update of the player that tracks its navigation area (`m_lastNavArea`): the area's virtual table was `0x44E60000` (= the `float` 1840.0) and the second time `2375.0`, that is, a corner coordinate. **Cause**: `TerrorNavArea.GetCorner` is `thiscall(this = area, Vector* output, int corner)` (worker `s_124840`) and my generator derived it as "`this` on the stack", so the area was passed as the *output buffer* and the native wrote the corner over the first 12 bytes of the object (its vtable). The first time it was called by a sweep by name pattern; the second by a test of mine. My first diagnosis (the natives that fill a script table) was a wrong hypothesis for that crash, although those 13 remain denied as a precaution. **Fix**: `GetCorner` → hidden return (flag 8), `Convars.GetFloat/GetStr` (same defect with the 16 B variant buffer, they would have written over the static object) → `VARRET`, `CTerrorPlayer.EyeAngles` → return by reference (RETPTR). No native is left with flag 4 ("this on the stack"). Verified live: the area header does not change after `GetCorner`, and the four corners form a 105 × 265 rectangle that matches `GetSizeX/Y` and `GetCenter`; `EyeAngles` (31.8, 82.9) against `view.angles` (30.9, 84.1). **Rules**: (1) always audit derived signatures with flag 4 against the disassembly; (2) a `handle` parameter is only safe if it is an entity; (3) never sweep natives by name in a running game. Safe diagnostic primitives: `CBaseEntity.GetHealth(ptr - 0xEC)` reads a word at `ptr` and `CTerrorPlayer.SetSenseFlags(ptr - 0x4018, v)` writes it (pure stores/loads).

**One-by-one tests after the incidents (2026-12-29, host with the corrected signatures): `self_test.lua` = 74 PASS / 0 WARN / 0 FAIL.** Verified live against an independent truth: `Convars.GetFloat/GetStr` (same as `cvar.get`/`cvar.get_string`, and the static object `server+0x8305EB` stays intact), typed `CNetPropManager` (`GetPropType` = integer/Vector, `GetPropFloat` = `GetModelScale`, `GetPropVector` = `GetOrigin`, `GetPropEntity` = `GetActiveWeapon`, `SetPropInt/SetPropFloat` with the same value), `CEntities` (`FindByClassname` iterates the 4 players, `FindInSphere` contains the player, `FindByClassnameNearest` = the nearest by brute force, `First/Next` walks 1,287 entities: 4 players and 30 infected, the same as the Director), navigation areas (ID round trip, geometry, `ContainsOrigin`, `GetCorner`) and `EyeAngles`. Defects found and fixed along the way: (1) the `CNetPropManager`/`Convars` overrides lost the class object in `ECX` (the native threw an exception); (2) server-only entities (e.g. `sky_camera`, `entindex()` = 0 and no edict) were confused with the world and broke `Next()` (they are now returned as their script handle and accepted back as an argument and as `self`; index 0 is the world). `GetPropIntArray` was not tested: `m_iAmmo` is of type `integer` on the server, not `array`.

## 9. Internal references
`docs/L4D2-references.md` (IDA research of server.dll/client.dll, bugs, ideas), `L4D2Lua/docs/00..05-*.md`, `L4D2Lua/menu/README.md`, `src/luadoc.ts` (the API visible to the user).

## 8g. Verification wave: Director, navigation mesh, player state (live, one native at a time)

Each native was called alone, on a live offline map, with a restorable change and a cross-check against an independent source.

**Handle model for nav objects (changed in host build 2).** Natives that return a nav area, ladder, decider or response now return the *script handle* (an integer), exactly what the engine passes between natives. It is accepted back as an argument (`IsConnected(area, adj, dir)`, `NavAreaTravelDistance(a, b, max)`) and as `self` (`sv.TerrorNavArea.*(area, ...)`); the host converts it with the class's own script descriptor (`SvClassDesc`). A value that is not a valid handle for the class is refused (`self is not a valid script handle for this class`) instead of being dereferenced. `sv.object(handle, "TerrorNavArea")` returns the C++ pointer for diagnostics only (integrity guards read it with `GetHealth(ptr - 0xEC)`).

| Group | Result |
|---|---|
| CDirector getters | identity checks pass (map name equals `engine.level_short()`, game mode equals `mp_gamemode`, survivor set, flow span/speed). `GetMapNumber` is 0-based. |
| `GetClosestSurvivor(x,y,z,a,b)` | equals a brute-force nearest survivor for 4 probes near each survivor and one far point, repeated 3 times. The two booleans are filter flags stored in the query and did not change the result with everyone alive. |
| `Set/GetHoldoutCooldownEndTime` | not a defect: the setter only works while the holdout cooldown timer is running (the game prints "trying to set new Cooldown time, but timer isnt running" otherwise), so on c1m1 the getter correctly stays 0. |
| CNavMesh | `GetNavAreaCount`, `GetNearestNavArea`, `GetNavArea`, `NavAreaTravelDistance` (0 to itself; neighbour distance equals the straight line), `NavAreaBuildPath`: pass. `FindNavAreaAlongRay` returns the area only when the ray *starts inside* an area (that is how the engine walks the ray). `GetLadderCount` is 0 on c1m1, so ladder natives are untested on this map. |
| TerrorNavArea | adjacency is symmetric (every neighbour is distinct and `IsConnected`), `ComputeDirection` separates the four sides, `IsOverlappingOrigin`, `GetCorner` integrity guard, `GetID` round trip: pass. |
| CTerrorPlayer | `SetHealthBuffer` (client netvar follows, restored), `UseAdrenaline` (turns the flag on; it expires in real time), `TryGetPathableLocationWithin` (point within the radius and on the mesh), `Extinguish`, `SetReviveCount` (0, 1, 2 toggles `IsOnThirdStrike`, restored), `SnapEyeAngles` (server eye angles equal the request, restored): pass. |

Testing notes: measure durations with `engine.time()`, not frame counts (the game ran at about 600 fps, so 220 frames is 0.4 s); read the server side (`CNetPropManager.GetPropInt`, `EyeAngles`) rather than the client netvar right after a write, because the client lags by a network tick and the player's mouse moves the view.

### 8h. State-changing CTerrorPlayer natives (live, restored each time)

| Native | Evidence |
|---|---|
| `GiveItem`, `SwitchToItem`, `DropItem` | SMG appears and becomes the active weapon, drop returns control to the pistol. `SwitchToItem` returns `false` even on success: do not rely on its return value. |
| `GiveAmmo(n)` | reserve 100 -> 125 (a full reserve stays capped, so test with a reduced one). |
| `GiveUpgrade(id)` / `RemoveUpgrade(id)` | act on the **active weapon**: server `m_upgradeBitVec` goes 0 -> `1<<id` and back to 0. The client copy lags, so read it server-side. |
| `Stagger(x,y,z)` | on a survivor bot: server `m_staggerTimer` set, bot pushed 116 units, control bot 0. Argument is the source position. |
| `ReviveFromIncap` | clears `IsIncapacitated`; leaves 1 hp, 30 temp health and revive count +1 (restore them). |
| `HitWithVomit` | sets `IsIT` on the target. |

**Rule: `CTerrorPlayer` natives take players only.** Calling one on a common infected is a type confusion (it happened once in testing, with no visible effect, but it is not safe). `GiveAmmo` on a pistol is a no-op (infinite reserve). Not tested: `ReviveByDefib` (needs a dead survivor).

### 8i. Navigation writes and ladders (live)

Restored after each step, on the area under the player (c1m1): `SetAttributes`/`RemoveAttributes`, `Set/RemoveSpawnAttributes`, `MarkAsBlocked` + `UnblockArea`, `Disconnect` + `ConnectTo` (re-reading `IsConnected` each time) all round-trip. `MarkAsDamaging(s)` sets `IsDamaging`. `SetPlaceName` could not be verified (`GetPlaceName` returned nil on that area).

Ladders (c8m1_apartment, 15 ladders): `GetLadderByID`, `GetID`, `GetBottomOrigin`/`GetTopOrigin`, `GetLength` (equals the distance between the ends), `GetPosAtHeight`, `GetBottomArea`, `GetLadderEntity` (func_simpleladder), `FindLadderAlongRay` and `IsConnectedLadder` pass.

**`CBaseEntity.Kill` on a survivor bot deletes the entity at once** (no death model, `ent.valid` false on the next frame, the character is gone from the team). It is not a way to test `ReviveByDefib`, which needs a real death (damage) and its death model.

**`ReviveByDefib` verified.** `CBaseEntity.TakeDamage(bot, 1000.0, 0, attacker)` kills a bot properly (entity stays, `IsDead` true, a `survivor_death_model` appears); `CTerrorPlayer.ReviveByDefib(bot)` then brings it back alive with 50 hp. Use `TakeDamage`, not `Kill`, to test death-related natives.

### 8j. Remaining CDirector natives (c8m1_apartment)

`ResetMobTimer`, `ResetSpecialTimers`, `ClearCachedBotQueries`, `PlayMegaMobWarningSounds`, `UserDefinedEvent1..4`, `L4D1SurvivorGiveItem`, `Register/UnregisterForbiddenTarget` (on a common infected) and `WarpAllSurvivorsToBattlefield` all run without error and leave the director healthy (map name and infected count unchanged). Their bodies were read in IDA first: each sets a timer or flag, bumps a counter or fires an `info_director` output. Only "runs cleanly" is established for them: no visible effect was measured (the warp moved nobody on this map, which is not a battlefield). `WarpAllSurvivorsToFinale` was not called.

### 8k. `nav.*` helpers, SetPlaceName, engine slots

**`nav.*` (Lua, defined in `svall.inc` as `kNavPrelude`) replaces the 13 refused natives.** `nav.adjacent`, `nav.walk`, `nav.all_areas`, `nav.in_radius`, `nav.with_attributes` and `nav.ladders` walk the mesh with natives that work (`GetAdjacentCount/Area`, `GetDistanceSquaredToPoint`, `GetLadderByID`). Verified live: `all_areas` lists each area once (1080 of 1196 reachable from the start, the rest are not connected by adjacency), `in_radius` equals a brute-force filter (142 = 142, 89 = 89), `ladders` returns all 15. `self_test.lua` checks the last two (80 PASS, 0 WARN, 0 FAIL).

**`SetPlaceName`** only accepts a name that already exists in the map's place list (IDA: it looks the string up and ignores unknown ones; `GetPlaceName` returns the place at index `area+0x94`). The maps tested have no place data (no area has a name), so the round trip cannot be shown there; this is a limit of the maps, not a defect.

**Engine slots.** `engine.dll` was reopened and the 31 unnamed slots re-read. Only slot 124 gets a name (`RequestScreenshot`, it sets the screenshot flags and copies the file name). The other 30 are forwarders to routines without strings; each now carries a factual description (what it forwards to, which globals it touches) and stays unnamed rather than getting a guessed name.

Still untested: `WarpAllSurvivorsToFinale` (needs a finale map), `GetPropIntArray` on arrays other than `m_iAmmo`.

### 8l. UI pass: settings, resizable output, MCP docs

* **Settings** (`src/settings.ts`) are flat preference rows grouped by section, not cards: window, output, editor, AI / MCP, data. New options: density, confirm-before-unload, output text size / history (200, 600, 2000) / follow / wrap, editor font size / wrap / minimap. Editor options reach Monaco through `window.ApplyEditorOptions` in `public/editor.html` and only change layout; the Monaco theme is untouched.
* **Output panel** can be resized by dragging its top edge (pointer capture, so the drag survives crossing the editor iframe); double-click resets to 190 px; the height is saved in settings.
* **Notification badge**: white bold number on the red dot (it was gray on red and unreadable).
* **MCP docs**: `scripts/gen-mcp-docs.cjs` transpiles Volt's own doc data and writes `L4D2Lua/mcp/docs` (client, server and engine reference as markdown, the cvar catalog as JSON). The MCP server serves them through `volt_api`, `volt_api_section`, `volt_cvars`, `volt_guide` and as `volt://docs/*` resources. `test_mcp.py` covers all of it (29 checks).

### 8m. Script list, save-to-folder, terminal, release prep

* The script "library" menu is gone. `src/files.ts` shows the scripts folder next to the editor; `save_script` / `delete_script` / `scripts_path` (Rust, `scripts.rs`) only touch that folder (plain `.lua` names, 1 MB cap, no separators). Save never uses a file picker: a new script asks for a name, an existing name asks before replacing. Dirty state is the editor text compared with what was last read or written.
* Only `norecoil_nospread.lua` ships in `scripts`. The previous scripts (including `self_test.lua`) were moved to `L4D2Lua\tests`; `volt_run_file` searches both folders.
* `src/terminal.ts` + `src/dock.ts`: Output and Terminal share a dock. A command whose catalog row has source bit 4 only (server.dll) is *host only*: it is refused when no map is loaded and is sent with `cmd.server`; everything else uses `cmd.client`. Replies are the game's own `print` lines captured for 700 ms after each command.
* Release: `docs/RELEASE.md`; Settings > AI / MCP downloads the guide, API docs, console catalog or all of it as one file (`src/docexport.ts`, the same code that feeds the MCP docs).

### 8n. What an existing L4D2 cheat DLL does for rapid fire / speed (static analysis, nothing executed)

Hook `CL_Move` (engine.dll, `0x7D120` in the build in `work/`; its only caller `0x18C5F0`, it calls `CL_SendMove` `0x7CEC0`). While the key is held the detour calls the original `N` more times per frame, and each pass writes `netchan+0x10 = -1`, `netchan+0x1C = 255` and `cl+0x4A50` (client-state choked-command count; `cl+0x4A48` in our build, the object base differs by 8) so the commands are batched and sent together. `netchan = *(cl+16)`; `netchan+0x1C` is the choked-packet counter (`SetChoked`, vtable slot 46, does `++[+8]; ++[+0x1C]`). The DLL's own offsets do not match this build; `CL_Move` takes values in `bl`/`edi`, so it cannot be called from Lua without a register-preserving detour. Not implemented.

Measured on the listen server: moving `m_nTickBase` forward each frame is kept by the server but only raised a pistol from 4 to 5 shots/s; the limit is not the weapon's `m_flNextPrimaryAttack`.

`cvar.set` writes the numeric value only: `cvar.get` / `cvar.info().value` follow it, `get_string` / `info().string` do not. The terminal prints the numeric value for numeric variables.

The coverage table against that DLL's menu is section 11 of `ai-guide.md`.

### 8o. `net.multimove` (the CL_Move technique, implemented and measured)

`multimove.inc` patches the first 9 bytes of `CL_Move` (`engine.dll + 0x7D120`: `push ebp; mov ebp,esp; sub esp,9Ch`, three position-independent instructions) with a `jmp` to a naked stub; the 9 bytes are copied to a trampoline that jumps back to `+9`. With `net.multimove(n)` set, the stub saves all registers (`pushad`), then `n` times: writes the state (`MmPrepare`), reloads `ebx/esi/edi/ebp` from the saved frame (CL_Move reads `ebx`/`edi` as compiler-chosen inputs), pushes copies of the two cdecl arguments and calls the trampoline; then restores everything and tail-jumps to the real call. The reference cheat's writes, done before every extra call: `netchan+0x10 = -1`, `netchan+0x1C = 255`, `cl+0x4A48 = n` with `cl = *(engine+0x4268EC) + 8` and `netchan = *(cl+16)`.

Safety: install refuses unless `engine.dll` has TimeDateStamp `0x6AFCB59C`, SizeOfImage `0x73F000`, the exact prologue bytes, the `call` to the client-state getter at `+0x14`, and the getter reading the expected global. Install, change and removal all happen on the game thread (Lua runs there), the only thread that calls `CL_Move`. Unload restores the 9 bytes from the game-thread teardown (checked in the live process: hooked bytes `e9 .. 90 90 90 90`, restored `55 8b ec 81 ec 9c 00 00 00`). The 64-byte trampoline is not freed.

Measured (pistol, 3 s per level, game window focused): without the writes the extra calls changed nothing (1.0 to 2.7 shots/s, noise); with them, n=2 gave 23 shots/s, n=3 60, n=4 90, n=6 140, n=8 177, with up to 9 shots in one frame. **Button input is ignored while the game window is not the active window** (a measurement with Discord in front gave 0 shots at every level, including the baseline).

Correction to 8n: the pasted offsets (`+0x10`, `+0x1C`) are correct for this build; `+0x1C` is the choked-packet counter and `+0x10` is a running counter (about 57,000 and rising) whose role is not identified.

Full reference for `CL_Move`, the client state, the network channel, the user command and the signatures from the user's internal project: `docs/CL_Move.md`.

### 8p. `on("createmove")`, `ucmd.*`, and a crash found on the way

`usercmd.inc` hooks `ClientMode::CreateMove` and exposes the command to Lua (fields, write-back, `silent`), plus `ucmd.seed` and `ucmd.shared_random` (see `docs/CL_Move.md` section 10). Scripts built on it, all in `scripts/`: `norecoil_nospread.lua`, `bhop.lua`, `autopistol.lua`, `aimbot.lua`, `speedhack.lua`, `airstuck.lua`, `rapidfire.lua`. Measured in game: command seeds equal the engine's on 60 of 60; no spread applied about 2.5 degrees of correction per shot with a pistol (bullet impact not measured); aimbot angles within 0.001 degrees of the head in 59 of 59 commands; bunny hop 6 jumps in 4 s against 1; auto pistol 7.7 shots/s against 0.3; speedhack 2.2 times the distance at n=2; airstuck holds you nearly still with a drift of about 14 units/s.

**Crash (game closed, dump 16:11:59):** access violation in `menu.dll+0x2068A`, inside `std::vector::erase` called from `LuaFire`. A test script's `frame` callback called `off()` on two other callbacks and then raised an error; `LuaFire` then erased by the index it had before the callback ran and read past the end of `g_cbs`. Not related to the CL_Move hook. Fixed: `LuaFire` and the `createmove` dispatcher walk a snapshot of callback ids and look each one up again (`CbRef`, `CbRemove`). Regression test: a callback that removes two others and itself and then errors; the game survives and the message is reported.

Other findings: `ent.get(w, "m_bInReload")` reads 4 bytes and returned `16842752` for a bool; pass a width of 1. Key input only counts while the game window is in front (see 8o).
