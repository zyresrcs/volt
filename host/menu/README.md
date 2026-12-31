# menu (in-game test bench)
Internal ImGui menu (D3D9 Present hook) for the open live items in docs/04. Gated: refuses to run unless the process has `-insecure`.
Build: `cmd.exe /c build.bat` (PowerShell). ImGui is taken from F:\Projects\VanityLeft4Dead2\imgui (not copied).
Run: start L4D2 with `-insecure`, load a map, then `.\inject-menu.ps1` (needs out\injector.exe; copy from ..\probe\out or run ..\probe\build.bat).
Keys: Insert toggles. Console: `l4d2menu` toggles, `l4d2menu unload` unloads.
Tabs: Status (resolver tiers on LIVE modules), Game (netvars, view matrix, W2S markers), Threads (Present vs FSN vs CreateMove vs ConCommand),
Levels (hook/vtable state across map changes), Log. Not yet run in the game: results go to menu.log next to the DLL.

## Results (2026-12-28, first live run)
- Resolver tiers on live modules: PASS (sig/string/pinned agree with the original vtable pointers; ifaces in scan; RTTI CHLClient matches).
- Game checks: netvar walker 7/7, CTerrorPlayer, cl_mouseenable layout verified.
- Render thread: in the main menu Present runs on the game thread; in a map it runs on a separate thread (mat_queue_mode). Draw only from the dominant Present thread.
- The game's IDirect3DDevice9* is the global at shaderapidx9.dll+0xD3EE8; d3d9 functions are already inline-patched by another overlay, so hook the device vtable (slots 16/17), not the functions.
- Mouse: IAT-hook SetCursorPos/ClipCursor/SetCursor in the game's modules while the menu is open (cl_mouseenable=0 alone does not stop recentering).

## Lua host + Volt bridge (phase 3, first cut)
`luahost.inc` (included by menu.cpp) embeds Lua 5.4.7 (third_party/lua, built as C++ into out\lua54.lib by build.bat) and a loopback TCP bridge.
- Lua runs ONLY on the game thread (FSN stage 5). Sandbox: base/coroutine/table/string/math/utf8, no io/os/package/debug, no dofile/loadfile/require; 64 MB cap; instruction budget per run (50M) and per frame callback (3M).
- API: print, warn, on("frame"|"map", fn) / off(id), game.{ingame,local_index,max_clients,frame}, ent.{valid,health,team,alive,origin,class,flags,zombie_class}(i), view.{angles,w2s,screen}.
- Bridge: DLL listens on 127.0.0.1:<ephemeral> and writes %LOCALAPPDATA%\L4D2Lua\session.json {port, token, pid}. One JSON object per line.
  client->game: {"t":"auth","token"}, {"t":"run","id","code"}, {"t":"reset"}, {"t":"ping"}
  game->client: {"t":"hello"}, {"t":"print","level","text"}, {"t":"result","id","ok","err"}, {"t":"state","ingame","maxclients","local"}, {"t":"pong"}
- Volt (F:\Projects\Tauri\Volt) reads the session file, connects, and shows output/state/errors. Its `inject` command only targets a single left4dead2.exe started with -insecure and runs out\injector.exe with out\menu.dll.
- Not yet verified in the game. Lua print/exec path, budget hook and reconnect are the things to test first.
