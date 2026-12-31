# Volt — Documentación completa (cliente / servidor / puente / host)

Generada el 2026-12-28 a partir del código fuente (Volt + `L4D2Lua/menu`) y verificada contra los binarios
con REA (análisis estático de PE) e IDA (`client.dll`, `engine.dll`). Ámbito del proyecto: Left 4 Dead 2
**offline / `-insecure`** únicamente.

> Nota terminológica: "cliente/servidor" aparece en DOS sentidos distintos en este proyecto.
> 1. **Puente Volt ↔ host**: Volt (Tauri) es el *cliente* TCP; el host DLL dentro del juego es el *servidor* TCP.
> 2. **Juego**: `client.dll`/`engine.dll` (lado cliente) vs `server.dll` (lado servidor, solo existe si tú eres el host de una listen server).

---------------------------------------------------------------------------------------------------

## 1. Componentes

| Componente | Ruta | Arquitectura | Rol |
|---|---|---|---|
| **Volt** (UI) | `F:\Projects\Tauri\Volt` | x64, Tauri 2 + TS/Vite + Rust | Editor Monaco, consola, botones Inject/Run/Unload |
| `volt.exe` | `src-tauri\target\debug\volt.exe` | x86_64 | Binario de Volt (sha256 `f705f374…669a`) |
| **Host DLL** `menu.dll` | `F:\Projects\L4D2Lua\menu\out\menu.dll` | **x86** | Se inyecta en `left4dead2.exe`; contiene Lua 5.4, hooks, ImGui y el servidor TCP (sha256 `1d028b6c…0fab`, 1 083 904 B, sin exports, imagebase `0x10000000`) |
| `injector.exe` | `menu\out\injector.exe` | x86 | Inyector LoadLibraryW (sha256 `885fb454…d568`) |
| Resolver | `L4D2Lua\resolver\resolver.hpp` | — | Resuelve funciones por firma/RTTI/slot y verifica la build |
| Binarios del juego analizados | `L4D2Lua\work\{client,engine,server,vstdlib,shaderapidx9}.dll` + `.i64` | x86 | Bases IDA |

Dependencias (REA `inspect_pe_imports`):
- `menu.dll` importa 7 DLL / 155 funciones: `USER32`(30), `d3d9`(1), `WS2_32`(16), `bcrypt`(1), `KERNEL32`(101), `SHELL32`(2), `IMM32`(4).
  Winsock = servidor TCP, `bcrypt` = RNG del token, `SHELL32` = `SHGetFolderPath` (LOCALAPPDATA), `d3d9` = `Direct3DCreate9`.
- `injector.exe`: solo `KERNEL32` (78 imports). APIs clave: `OpenProcess`, `VirtualAllocEx`, `WriteProcessMemory`, `CreateRemoteThread`, `IsWow64Process`.
- Crates de Volt: `tauri 2`, `tauri-plugin-opener 2`, `serde`, `serde_json` (Cargo.toml). Frontend: `@tauri-apps/api 2`, `@fontsource/inter`, `@fontsource/space-grotesk`, Vite 8, TS 6.

## 2. Arquitectura general

```
┌────────────── Volt (x64, Tauri) ──────────────┐        ┌────────── left4dead2.exe (x86, -insecure) ──────────┐
│ WebView: main.ts / console.ts / luadoc.ts      │        │  menu.dll (host)                                      │
│  └ iframe editor.html (Monaco)                 │        │   ├ Init thread (resolver, hooks, ConCommand)         │
│        │ invoke()            ▲ emit()          │        │   ├ ServerThread  TCP 127.0.0.1:<efímero>  ◄──┐       │
│ Rust: bridge.rs                                │  TCP   │   ├ Game thread (FSN stage 5): TODA la ejecución Lua  │
│   session_loop ──lee session.json──────────────┼───────►│   ├ Render thread (D3D9 Present): ImGui draw/ui       │
│   TcpStream (CLIENTE) ─── JSON por línea ──────┼────────┼───┘                                                   │
│   inject(): powershell + injector.exe ─────────┼─ LoadLibraryW ─► Init()                                       │
└────────────────────────────────────────────────┘        └───────────────────────────────────────────────────────┘
        %LOCALAPPDATA%\L4D2Lua\session.json  {port, token, pid}  (escrito por el host, borrado al descargar)
```

## 3. Volt — lado Rust (`src-tauri/src`)

### 3.1 `main.rs` / `lib.rs`
`run()` crea el Builder de Tauri, carga `tauri_plugin_opener`, en `setup` llama `bridge::start(app_handle)` y registra los comandos:
`inject`, `execute_script`, `reset_lua`, `bridge_connected`, `unload`.

### 3.2 `bridge.rs` (el *cliente* TCP)
- **Constantes**: `CREATE_NO_WINDOW = 0x08000000`, `MAX_SCRIPT_BYTES = 1 MiB`. Estado global: `WRITER: Mutex<Option<TcpStream>>`, `NEXT_ID: AtomicU64` (empieza en 1).
- **`session_loop`** (hilo de fondo, 1 s de intervalo): lee `%LOCALAPPDATA%\L4D2Lua\session.json` → `connect_timeout(127.0.0.1:port, 500 ms)` → `run_connection`.
- **`run_connection`**: `TCP_NODELAY`, guarda un clon como `WRITER`, envía `{"t":"auth","token":…}` y lee líneas JSON. Reenvía al frontend como eventos Tauri:

| Mensaje del host (`t`) | Evento Tauri | Payload |
|---|---|---|
| `hello` | `volt-status` `{connected:true}` + `volt-message` success "Attached to the game (Lua 5.4)" | `build`, `lua` |
| `print` | `volt-message` | `{level,text}` |
| `result` | `volt-result` | `{id,ok,err}` |
| `state` | `volt-state` | `{ingame,maxclients,local}` |

  Al cerrarse el socket: `WRITER=None`; si hubo `hello`, emite `volt-status {connected:false}` y aviso "Disconnected from the game."
- **Comandos Tauri**
  - `bridge_connected() -> bool`.
  - `execute_script(code) -> id`: rechaza vacío o >1 MiB; envía `{"t":"run","id":N,"code":…}`.
  - `reset_lua()`: envía `{"t":"reset"}`.
  - `unload(quit_game)`: envía `{"t":"unload"}`; si `quit_game`, `taskkill /PID <pid> /F` con el PID de `session.json`.
  - `inject()`: ver §3.3.
- `send_line` añade `\n`; si falla la escritura descarta el `WRITER` y devuelve "Connection to the game was lost".

### 3.3 Flujo de `inject()`
1. Si ya hay puente → "Already attached.".
2. `find_game()`: PowerShell `Get-CimInstance Win32_Process` filtrando `left4dead2.exe` (PID + CommandLine).
3. Exige **exactamente 1** proceso y que su línea de comandos contenga `-insecure`.
4. `host_dir()`: `%VOLT_HOST_DIR%` → `<dir de volt.exe>\host` (si existe `menu.dll`) → fallback fijo `F:\Projects\L4D2Lua\menu\out`.
5. Ejecuta `injector.exe <pid> <menu.dll> --confirm-insecure` (sin ventana). Éxito → "Injected into PID N. Waiting for the host to start...". El resto lo hace `session_loop` cuando aparece `session.json`.

### 3.4 Configuración Tauri
- `tauri.conf.json`: id `com.l8z4.volt`, ventana `main` 1000×700 (mín. 700×500), **sin decoraciones**, fondo `#0f0f0f`, `withGlobalTauri: true`, dev `http://localhost:1420`, dist `../dist`.
- Permisos de ventana: close/minimize/maximize/unmaximize/toggle-maximize/start-dragging/is-maximized/set-always-on-top + `core:event` (listen/default).
- `capabilities/default.json`: `core:default`, `opener:default`.
- Perfil release: LTO, `opt-level 3`, `panic=abort`, `strip`.

## 4. Volt — frontend (`src/`)

| Archivo | Función |
|---|---|
| `main.ts` (434 l.) | Barra de título propia (min/max/cerrar/arrastre/doble clic), navegación de 3 vistas (`home`, `editor`, `lua-doc`), toolbar del editor: **Inject, Run, Unload** (izq.) y **Clear, Open, Save** (der.). Open/Save usan File System Access API (`showOpenFilePicker`/`showSaveFilePicker`, filtros `.lua .luau .txt`). Atajos `editor-run`/`editor-save` llegan por `postMessage` desde el iframe Monaco. `Unload` abre `confirmUnload()` (Cancelar / Unload only / Unload + quit game). |
| `console.ts` | Panel de salida + `createStatusPill`; `initBridgeEvents()` escucha `volt-status/message/result/state`; exporta `log`, `isAttached`, `onStatus`. |
| `luadoc.ts` | Vista "Lua API" estática: array `API` agrupado por `scope` `client`/`server`, ejemplo y límites. **Debe mantenerse sincronizado** con `luahost.inc`/`entsv.inc`. |
| `confirm.ts` | Diálogo propio (sin plugin Tauri). |
| `notifications.ts`, `motion.ts`, `styles.css` | Toasts, animaciones, estilos. |
| `public/editor.html` + `public/vs/**` | Monaco (loader.js), fuentes JetBrains Mono. |

Flujo de usuario: Inject → (host levanta TCP, escribe session.json) → `hello` → Run envía `run` → resultado `result` + `print`.

## 5. Protocolo del puente (JSON, un objeto por línea, `\n`)

Transporte: TCP loopback `127.0.0.1:<puerto efímero>`, `listen(1)` (un cliente a la vez), `TCP_NODELAY`, no bloqueante.
Autenticación: token aleatorio de 16 bytes (32 hex) vía `BCryptGenRandom`; debe llegar en el primer mensaje dentro de **5 s** o se cierra.

**Volt → host**

| `t` | Campos | Efecto |
|---|---|---|
| `auth` | `token` | Autentica; responde `hello`. Token malo → cierra la conexión. |
| `run` | `id`, `code` | Encola un Job (máx. 1 MiB, si no `result ok:false "script too large (1 MB limit)"`). |
| `reset` | — | `g_reqReset`: cierra el estado Lua, vacía la cola, emite "Lua state reset". |
| `unload` | — | `g_unload=true` (equivale a `l4d2menu unload`). |
| `ping` | — | Responde `{"t":"pong"}` (Volt actual no lo usa). |

**Host → Volt**: `hello {build:"l4d2lua-host 1", lua:"5.4"}`, `print {level,text}`, `result {id,ok,err}`, `state {ingame,maxclients,local}` (se envía al cambiar, comprobado cada 30 frames), `pong`.

Límites: buffer de entrada máx. 4 MiB (si no, cierra); cola de salida máx. 4000 mensajes; el parser JSON del host es plano (valores string/número/bool) con soporte `\uXXXX` y surrogates. Al conectar se vacía la cola de salida previa.

## 6. Host DLL (`L4D2Lua/menu/menu.cpp` + `*.inc`)

### 6.1 Arranque (`Init`, hilo creado desde `DllMain`)
1. Abre `menu.log` junto a la DLL. **Aborta si la línea de comandos no contiene `-insecure`** (Abort 1).
2. Espera hasta 60 s a `client.dll`, `engine.dll`, `vstdlib.dll`.
3. Interfaces vía `CreateInterface`: `VClient016`, `VClientEntityList003`, `VEngineClient013`, `VEngineCvar007`. Si falta una, aborta (2).
4. Resolver por firma de **FrameStageNotify** (slot 34), **CreateMove** (slot 20) y **ConCommand ctor**; verifica que estén en el vtable de `CHLClient`.
5. Registra el ConCommand `l4d2menu [unload]` (usando el ctor del juego y restaurando la cabeza de lista `g_pConCommandBaseList`, RVA cliente `0x888928`).
6. Hook de vtable del dispositivo D3D9 real (global en `shaderapidx9.dll` RVA `0xD3EE8`): `Present` (slot 17) y `Reset` (slot 16) + `SwapChain::Present`.
7. Hooks IAT de `SetCursorPos/ClipCursor/SetCursor` en módulos de "left 4 dead 2" (para soltar el ratón con el menú abierto).
8. `BridgeStart()` (servidor TCP) y `SpeedStart()`.

Códigos de aborto: 1 sin -insecure, 2 módulos/imagen/interfaz, 3 resolver/ConCommand, 5 D3D9.

### 6.2 Modelo de hilos (regla de oro)
- **Todo el Lua corre en el hilo de juego** (`CHLClient::FrameStageNotify` stage 5), igual que callbacks de ConCommand y CreateMove.
- El hilo TCP solo parsea y encola (`g_in`) / vacía la salida (`g_out`).
- El hilo de render (Present) solo toca estructuras POD: colas `g_uiQ`/`g_drawQ` ya *committeadas* (`CommitUiFrame`/`CommitDrawFrame` tras el evento `frame`) — evita el crash "Missing End()!" de ImGui (ver `docs/L4D2-references.md`).
- `LuaTick` por frame: reset pendiente → hasta 8 jobs → evento `map` al entrar en partida → evento `frame` → commit UI/draw → cada 30 frames `state`.

### 6.3 Sandbox Lua 5.4
Librerías: base, coroutine, table, string, math, utf8. **Sin** io/os/package/debug; `dofile/loadfile/require = nil`. Memoria máx. **64 MB**; presupuesto de instrucciones: **50 000 000** por `run`, **3 000 000** por callback (gancho cada 1000). Un callback que falla se **elimina**. Chunk name `=volt`, modo texto.

### 6.4 Eventos y globales
`print`, `warn`, `on("frame"|"map", fn) -> id`, `off(id)`.

### 6.5 API Lua por ámbito

**CLIENT** (`client.dll`/`engine.dll`; funciona contra cualquier servidor, el servidor remoto puede ignorarlo)

| Tabla | Funciones | Implementación |
|---|---|---|
| `game` | `ingame, local_index, max_clients, frame` | vtable `VEngineClient013`: slot 26 `IsInGame`, 12 `GetLocalPlayer`, 21 `GetMaxClients` |
| `ent` | `valid, health, team, alive, origin, class, flags, zombie_class, active_weapon, velocity` | Lectura SEH-segura de la entidad: tabla de entidades `client+0x74A574 (+0x28 + idx*8) − 8`; offsets `m_iHealth 0xEC`, `m_iTeamNum 0xE4`, `m_fFlags 0xF0`, `m_vecOrigin 0x124`, `m_lifeState 0x147`, `m_zombieClass 0x1C90`, arma activa `0x1084` (EHANDLE &0xFFF); `class` vía ClientClass (`vtable[1]`) |
| `view` | `angles, w2s, screen, punch, set_punch, set_angles` | `GetViewAngles` slot 19, `SetViewAngles` slot 20; matriz de vista `engine+0x601F9C`; punch por netvar `m_vecPunchAngle` (límite ±90) |
| `weapon` | `spread, set_spread` | float en `weapon+0xD0C` (0..90, solo copia cliente) |
| `cvar` | `get, set` | `VEngineCvar007` slot 10 `FindCommandBase`; layout verificado por objeto (`+0xC` nombre, `+0x1C` parent, `+0x2C` float, `+0x30` int) |
| `cmd` | `server(text)` | `IVEngineClient::ServerCmd` slot 6; 1..200 chars, sin `;`/saltos/control |
| `netvar` | `offset(class, prop)` | Recorre RecvTables (`CHLClient` vtable slot 7 = GetAllClasses), profundidad ≤8, caché |
| `speed` | `set(0.1..5), get` | Parchea vtables: cliente `C_TerrorPlayer::GetPlayerMaxSpeed` (RVA `0x26ADD0`, firma `55 8B EC 83 EC 10 56 8B F1 8B 06 8B 90 C0`) y, si hay `server.dll`, `CTerrorPlayer::UpdateMaxSpeed` (RVA `0x30CE40`, campo `m_flMaxspeed @ +0x1FFC`) |
| `input` | `key_down, key_pressed` | `GetAsyncKeyState`, sin tocar memoria del juego |
| `ui` | `clear, begin, finish, text, separator, same_line, button, checkbox, slider_float, slider_int` | ImGui con 1 frame de latencia |
| `draw` | `clear, box, box_filled, line, circle, text` | Overlay ESP por cola |

**SERVER / host-only** (`server.dll`, solo si eres el listen server; build gate `SizeOfImage 0x982000`, `TimeDateStamp 0x6AFCCCA0`)

| Función | Nativa del juego | RVA (server.dll) |
|---|---|---|
| `sv.ready` | resuelve base + verifica build | — |
| `sv.set_health` (0..8000) | `CBaseEntity::SetHealth` thiscall | `0x5AB60` |
| `sv.teleport` | `CBaseEntity::SetOrigin` thiscall(Vector*) | `0x521B0` |
| `sv.set_velocity` (±8000) | `CBaseEntity::SetAbsVelocity` | `0x5E570` |
| `sv.kill` | `CBaseEntity::Kill` | `0x5A170` |
| `sv.get_prop_int / set_prop_int` | `CNetPropManager::Get/SetPropInt` stdcall(ent, name[,val]); `-1` = "no encontrado" | `0x12A380 / 0x12A3A0` |
| (interno) búsqueda de entidad | `CGlobalEntityList::NextEnt` + `CBaseEntity::entindex`; `gEntList` | `0xB4340`, `0x253A0`, `0x7E0760` |

### 6.6 Descarga (`unload`)
Origen: botón Unload, mensaje `unload` o `l4d2menu unload`. En el hilo de juego (stage 5): cierra menú, `LuaClose`, `SpeedRestore`, restaura slots FSN/CreateMove, desregistra el ConCommand → `g_gameDown`. El render desinstala hooks D3D9, destruye ImGui, restaura WndProc → `g_renderDown`. `UnloadThread` quita hooks IAT, para el puente (borra `session.json`), espera operaciones en vuelo y hace `FreeLibraryAndExitThread`. Con "quit game", Volt además hace `taskkill /F` al PID.

### 6.7 Menú de depuración (ImGui)
`Insert` abre/cierra "L4D2Lua test bench": pestañas Status, Game, Threads, Levels, Log; botones "Run resolver checks" y "Run game checks". Libera el ratón escribiendo `cl_mouseenable` (solo con layout verificado).

### 6.8 `injector.exe`
`injector <pid> <dll> --confirm-insecure` (segunda puerta). Comprueba existencia de la DLL, abre el proceso, exige proceso **32-bit (WOW64)**, `VirtualAllocEx`+`WriteProcessMemory` de la ruta, `CreateRemoteThread(LoadLibraryW)`, espera 15 s y devuelve el HMODULE (0 = fallo → exit 1).

## 7. Verificación con IDA (binarios del juego)

`client.dll` (imagebase `0x10000000`):

| Elemento | RVA | Resultado |
|---|---|---|
| `CHLClient::CreateMove` | `0xA8B30` | ✔ Firma `55 8B EC 51 56 6A 00 6A 01 8D 4D FF E8…` coincide |
| `CHLClient::FrameStageNotify` | `0xB1C70` | ✔ Firma `55 8B EC 83 EC 18 8B 0D…` coincide |
| `ConCommand_ctor` | `0x3D3830` | ✔ Firma coincide |
| `C_TerrorPlayer::GetPlayerMaxSpeed` | `0x26ADD0` | ✔ Firma `55 8B EC 83 EC 10 56 8B F1 8B 06 8B 90 C0` coincide (`sub_1026ADD0`) |
| `g_pConCommandBaseList` | `0x888928` | ✔ Nombrado en IDA |
| Tabla de entidades | `0x74A574` | `unk_1074A574` (zona .bss, no cargada en el archivo — normal) |

`engine.dll` — vtable `CEngineClient` en RVA `0x359DEC`:

| Slot | Función | RVA | Uso en el host |
|---|---|---|---|
| 6 | `ServerCmd` | `0x5CE40` | `cmd.server` ✔ |
| 12 | `GetLocalPlayer` | `0x5D030` | `game.local_index` ✔ |
| 19 | `GetViewAngles` | `0x5D130` | `view.angles` ✔ |
| 20 | `SetViewAngles` | `0x5D160` | `view.set_angles` ✔ |
| 21 | `GetMaxClients` | `0x5D290` | `game.max_clients` ✔ |
| 26 | `IsInGame` | `0x5F1A0` | `game.ingame` ✔ |
| 27 | `IsConnected` | `0x5F1B0` | snapshot "Connected" ✔ |

Matriz de vista `engine+0x601F9C`: sin nombre en IDA y fuera de la imagen cargada (.bss), solo verificable en vivo.
`server.dll`: la base IDA no estaba disponible en esta sesión; las direcciones de §6.5 provienen del análisis previo documentado en `docs/L4D2-references.md` (tablas VScript), **no re-verificadas aquí**.

## 8. Pasos y límites de verificación (honestidad)
- REA: solo herramientas estáticas de PE (imports/exports/identidad). Su proveedor de decompilación (Ghidra/IDA) **no está configurado** en REA, así que no hubo decompilación vía REA; se hizo vía `ida-mcp`. `volt.exe` y `menu.dll` se abrieron en REA pero no se analizaron más allá de imports/exports.
- Nada de esto se ha ejecutado contra un juego en vivo en esta sesión (igual que el resto de `docs/L4D2-references.md`).
- Si la build del juego cambia (`client 0x963000/0x6AFCCCAB`, `engine 0x73F000/0x6AFCB59C`, `server 0x982000/0x6AFCCCA0`), el host deshabilita las partes dependientes en vez de arriesgar.

## 8b. Superficie completa del lado servidor (IDA, `server.dll`)
Ver [`L4D2-server-vscript-surface.md`](L4D2-server-vscript-surface.md): **373 funciones** nativas de 22 clases (CBaseEntity 54, CBaseAnimating 24, CNetPropManager 23, CDirector 56, TerrorNavArea 68, CTerrorPlayer 50, CTerrorWeapon 10, CNavMesh 20, CNavLadder 15, CEntities 11, etc.) con su RVA real. Verificado en IDA: todas las direcciones usadas por `sv.*` (`0x5AB60, 0x521B0, 0x5E570, 0x5A170, 0x253A0, 0xB4340, 0x12A380, 0x12A3A0, 0x30CE40`) son inicios de función válidos; `gEntList` = `0x7E0760`.
`client.dll` no tiene tabla VScript (solo hay RTTI), así que el lado cliente se alcanza por interfaces versionadas (`VClient016`, `VEngineClient013`, `VEngineCvar007`), netvars (RecvTables) y las firmas de §7.

## 8c. Bindings generados `sv.<Clase>.<Función>` (2026-12-28)
Archivos: `L4D2Lua/menu/svall.inc` (runtime, a mano), `L4D2Lua/menu/svall_table.inc` (**generado** desde IDA: RVA, convención, tipos, tipo de instancia), `src/luadoc_sv.ts` (documentación generada para la pestaña Lua API). Generador: `gen_sv.py` (scratchpad de la sesión; datos fuente = pseudocódigo Hex-Rays de las 22 funciones de registro + cabecera de cada nativa).

- **373 nativas** descritas y **las 373 invocables** (las 37 que primero quedaron como UNSUPPORTED se resolvieron en IDA, ver abajo). Ninguna probada en vivo.
- **Cómo se resolvieron las 37** (lectura de `retn N`, desensamblado y firma del script): 
  - getters de vector con `retn 0` (`GetOrigin, GetForwardVector, GetVelocity, GetLocal*, GetBaseVelocity, GetAngles, GetLocalAngularVelocity`, `TerrorNavArea.GetCenter`, `CNetPropManager.GetPropVector/GetPropVectorArray`) devuelven un **puntero a un vector interno** (flag 16: se copian 3 floats desde `eax`);
  - thunks virtuales `jmp [eax+X]` (`SetModel, DebugDrawFilled, EyePosition, EyeAngles, HasEverBeenInjured, __KeyValueFrom*`) → vale la firma del script; los de retorno vector usan buffer de salida oculto (flag 8);
  - `TakeDamageEx` (`retn 0x2C` = 11 dwords) → vectores **por valor**; `SetLocalOrigin/Angles` y `FindRandomSpot/TryGetPathableLocationWithin` eran falsos "userpurge" de IDA (los registros `edi/ebx/esi` no son entradas reales: todas se invocan desde una plantilla estándar);
  - `GetHealth` y `TerrorNavArea.GetID` apuntan a funciones ICF-plegadas que IDA muestra como `Concurrency::…` (RVA `0x49F20` y `0x2E2470`);
  - `GetContext` (retorno variant, 16 B con tipo `int16` en +8) y `Convars.SetValue` (variant por valor, 4 dwords) soportados con empaquetado `ScriptVariant_t` (número int/float, booleano, string); `GetEntityHandle` devuelve el handle por buffer de salida; `GetReplaceParm` tenía su firma inline (1 int).
  - Menos seguros: `GetOutputTable` (IDA lo marca con `ebx/esi` como entradas) y los variant (tipos 30/33): interpretación por inferencia.
- **Instancias**: entidades → `self` = índice de entidad (o puntero crudo); `CDirector` = puntero global `server+0x83B1B8`; `CNavMesh` = `server+0x875590`; `CEntities/Convars/CScriptEntityOutputs/CScriptResponseCriteria/CNetPropManager` = objetos estáticos (`+0x8305E9/EB/EA, +0x8345F0, +0x7A1014`); `TerrorNavArea/CNavLadder/Decider/AI_Response` = puntero devuelto por otra llamada.
- **Tipos**: int, bool, float, string, vector/qangle (3 números), `handle` (índice <4096, puntero crudo o nil; retorna puntero como entero → `sv.index(ptr)`). Auxiliares: `sv.index`, `sv.ptr`, `sv.list`.
- **Mecanismo**: trampolín `__asm` que apila los argumentos y llama con ECX=this; soporta thiscall/stdcall/cdecl, retorno `float` (st0) y SEH. **Probado fuera del juego** con funciones locales de cada convención (thiscall, stdcall, cdecl, retorno float, recuperación tras excepción) y 1000 llamadas con argumentos de más y de menos sin corromper la pila (el trampolín guarda y restaura `esp`). Compila limpio (`BUILD OK`, `menu.dll` 1 108 992 B).
- **Sin probar en vivo**: son llamadas nativas crudas; un tipo de argumento incorrecto puede corromper el juego. Prueba primero con funciones inocuas (`sv.CBaseEntity.GetClassname(i)`, `sv.CDirector.IsTankInPlay()`).

## 8d. Expansión del lado cliente (2026-12-28)
- **Host** (`L4D2Lua/menu/clientall.inc`, incluido desde `luahost.inc`): `engine.{time,player_info,player_for_userid,level,level_short,key_for}` (slots 14, 8, 9, 52, 53, 22 de `VEngineClient013`), `cmd.client` (slot 7 `ClientCmd`), `netvar.{classes,props,dump}` (recorre `GetAllClasses` y los RecvTable: todas las clases y propiedades de la build en ejecución), `ent.get/ent.set` (cualquier propiedad de red por nombre; solo copia local del cliente) y `cvar.info/get_string` (ayuda, flags, valor por defecto y cadena del ConVar vivo).
- **Slots verificados en IDA** (`engine.dll`, vtable `CEngineClient` @ `0x359DEC`, 180 slots): el orden coincide con `IVEngineClient013` del SDK 2013 (6 ServerCmd, 7 ClientCmd, 8 GetPlayerInfo [struct de 144 B: nombre@+8, userID@+40, friendsName@+84], 9 GetPlayerForUserID, 14 Time → `Plat_FloatTime`, 52/53 nombre de nivel). Del 28 al 69 el orden del SDK coincide con la forma de cada prototipo (nº de argumentos, tipos, retorno) y varias funciones lo confirman con cadenas propias (`HideLoadingPlaque` @29, `Sound_ExtraUpdate` @35, nombres de nivel @52/53, `RegisterDemoCustomData`/`RecordDemoCustomData` @137/138). Desde el 70 la build de L4D2 se desvía del SDK y los prototipos ya no cuadran, así que solo se nombra lo que tiene evidencia propia. La UI marca cada nombre con su nivel de confianza: IDA, string, shape (SDK + forma del prototipo), SDK (solo orden), wired (usado por Lua). Quedan **31 slots sin nombre** (nivel 0: 70, 71, 76, 99–101, 110, 111, 124, 125, 135, 136, 139–146, 166–172, 176–179); los que son reenvíos simples muestran su cuerpo como pista (`body: …`). Nombrados por el cuerpo de la función: bloque de demo 79–86 (cuatro llamadas a un objeto global `demoplayer` y dos a `demorecorder`), `CheckPoint` @77 y `DrawPortals` @78 (cadenas), `GetTimescale` @88 y `SetOcclusionParameters` @93; pares get/set sobre un mismo global (113/114, 115/116, 153/154) y `nullsub` @120. Tras ellos, los huecos del orden del SDK se rellenaron con evidencia estructural: clases por RTTI (`CSplitScreen` @126–134, `CEngineBugReporter` @157/158, `CXboxSystem` @122/123, `CColorCorrectionTools` @101), el módulo del mezclador (@147–149), cadenas de `Cbuf_AddText` (@103, @107), el trío `SaveAllocMemory`/`SaveFreeMemory`/`GetNetChannelInfo` (@72–74), `DebugDrawPhysCollide` (@75, wireframe), `SolidMoved`/`TriggerMoved`/`ComputeLeavesConnected` (@161–163, por forma y por el `memset` + 'Cannot load corrupted map'). En esta build de L4D2 el slot 91 es `IsLevelMainMenuBackground` (no existe `IsReplay`), así que el bloque 91–98 sigue el SDK sin ese método.
- **Catálogo de consola** (`src/cvars_data.ts`, generado): se leyeron en IDA las llamadas a los constructores de `ConVar` y `ConCommand` en `client.dll` (1 660), `engine.dll` (1 068) y `server.dll` (2 297); tras unir duplicados quedan **4 528** entradas únicas (3 549 variables, 979 comandos) con valor por defecto, flags FCVAR, ayuda y módulo de origen. Algunas ayudas faltan cuando el constructor usado no recibe texto de ayuda.
- **UI de Volt**: pestaña **Console** (`src/cvars.ts`: búsqueda, filtros por tipo/módulo/cheat, clic para copiar la llamada Lua) y la pestaña **Lua API** ampliada (`src/luadoc_cl.ts`: grupos nuevos de cliente, tabla de los 180 slots del motor, `sv.*` con tarjetas). Se corrigió la entrada obsoleta `view.get_angles_raw` (ya no existe en el host).
- **No probado en vivo**: ni los nuevos bindings ni los offsets de `ConVar` usados por `cvar.info` (`help@+0x10, flags@+0x14, default@+0x20, string@+0x24`, de la disposición estándar del SDK 2013).

- **Getters de estado del motor** (`clientall.inc`, `EngRegGetters`): `engine.is_paused`, `timescale`, `is_hltv`, `is_taking_screenshot`, `is_menu_background`, `is_edit_mode`, `is_low_violence`, `is_commentary`, `is_loading_image`, `map_load_failed`, `level_has_water`, `demo()` (tabla con estado y ticks de `CDemoPlayer`/`CDemoRecorder`) y `split_active/split_slot/split_slot_valid/split_player`. Todo lectura. Las llamadas pasan por `SvRawCall` (SEH y `esp` restaurado); los flotantes (`timescale`, `demo().timescale`) vuelven por `st0`. Verificado en IDA: `CDemoPlayer` lee `+0x5D0` (reproduciendo), `+0x578` (tick de inicio) y `fld [ecx+5D8h]` (escala); los booleanos devuelven en `AL`. No ejecutado en vivo.

## 8e. Resultados de la primera ejecución en vivo (2026-12-29, `self_test.lua`)
60 PASS / 2 WARN / 3 FAIL de 65. **Confirmado en el juego**: `engine.level/level_short` (slots 52/53), `engine.player_info` (estructura de 144 B: nombre@+8, userID@+40), `engine.timescale/demo`, el recorrido de RecvTables (`netvar.classes` 287, `props CTerrorPlayer` 790, `m_iHealth`@0xEC), `ent.get` (con ancho en bytes), `cvar.info` (flags 532736 = 0x82100 y valores por defecto correctos: offsets +0x10/+0x14/+0x20/+0x24 verificados), `CDirector` (instancia en `server+0x83B1B8`) y las nativas `sv.*` con `this` = entidad (`GetHealth` coincide con el cliente, `GetMaxClip1` = 15 para la pistola).
**Causa raíz de los fallos de `CNetPropManager`/`CEntities`**: los parámetros y retornos `handle` son *handles de instancia de script*, no punteros. El servidor convierte con `vm->vfn[26](vm, hscript, desc)` (`vm = *(server+0x834630)`) y crea el handle con `CBaseEntity::GetScriptInstance` (`this` = entidad, RVA `0x548A0`). `FindByClassname` sí funcionaba (devolvía un handle válido; el `sv.index(handle)` del test era el error). El host ahora convierte en ambos sentidos (`svall.inc`: `SvEntToHScript`, `SvHScriptToObj`) y `sv.get_prop_int/set_prop_int` se reescribieron con handles. `ent.velocity` ahora prueba también `m_vecVelocity[0..2]`.
**Pendiente**: la posición y los ángulos del cliente (`ent.origin` +0x124, `view.angles`) salen 0,0,0 para el jugador local aunque el servidor da valores reales; `scripts/diag_client_state.lua` recoge los datos para resolverlo.

**Segunda ejecución en vivo (00:18–00:20)**: la posición del cliente coincide con la del servidor (588.00, 5721.71, 2848.03) y con la de los bots, así que `0x124` es correcto y los ceros de la primera ejecución eran transitorios (el cliente aún no había recibido su estado; `self_test.lua` ahora espera ~90 fotogramas tras cargar el mapa). `view.angles` = (19.1, -86.6), con yaw idéntico al del servidor. El arma en mano da (0,0,0) en el cliente por estar acoplada al jugador (posición relativa). En L4D2 la posición viaja por celdas (`m_cellbits`=5, `m_cellX/Y/Z`) y por `cslocaldata/csnonlocaldata.m_vecOrigin`, todas sobre el mismo campo `+0x124`. `ent.get` ahora acepta rutas con punto (`localdata.m_vecVelocity[0]`, offsets +0x100/+0x104/+0x108) e infiere el ancho de las propiedades enteras por la distancia a la siguiente (p. ej. `m_nWaterLevel` +0x146 → 1 byte, antes leía basura).

**Tercera ejecución en vivo (00:29): 69 PASS / 0 WARN / 0 FAIL** (solo lectura, `WRITES=false`). Confirmado además: `sv.get_prop_int` (100) tras llamar a la nativa con `ecx` = objeto `CNetPropManager` (`server+0x7A1014`), como hace el motor; la matriz de vista y el tamaño de pantalla (`view.w2s` de un punto 300 u delante de la cámara cae en 0.500, 0.496 del centro, a 640x480); `ent.get` con ancho inferido y con ruta con punto. Sin verificar todavía: escrituras (`WRITES = true`), `ent.velocity` en movimiento (dio 0,0,0 con el jugador parado) y las nativas que cambian estado (`SetHealth`, `ForceNextStage`, etc.).

## 8f. Volt: editor, biblioteca de scripts, consola y MCP (2026-12-29)
- **Editor** (`public/editor.html` + `apiIndex()` en `luadoc.ts`): la página principal entrega al iframe `window.VOLT_API` (460 funciones documentadas) y Monaco ofrece autocompletado jerárquico (`sv.` → clases → funciones, con plantillas de parámetros), ayuda al pasar el ratón y ayuda de firma con el parámetro activo. Las 373 nativas del servidor llevan el texto de ayuda original de Valve cuando existe.
- **Biblioteca de scripts** (`src-tauri/src/scripts.rs`, botón en la barra del editor): `list_scripts` / `read_script` leen solo nombres planos `.lua/.luau` dentro de `VOLT_SCRIPTS_DIR` → `<volt.exe>\scripts` → `F:\Projects\L4D2Lua\scripts` (sin separadores ni `..`, máx. 1 MB).
- **Consola**: botones Copy (respeta el filtro) y filtro All / Warnings+ / Errors.
- **Puente multicliente** (`luahost.inc`): hasta 8 clientes autenticados, cada uno con su cursor sobre la cola de mensajes; el `hello` solo va al cliente que se autentica. **Servidor MCP** (`L4D2Lua\mcp\volt_mcp.py`, 7 herramientas, ids de ejecución desde 1 000 000 000) para que Claude ejecute Lua y lea la salida; probado contra un host simulado (18 comprobaciones). Pendiente: validarlo en vivo con el host nuevo cargado.

**Verificado en vivo (2026-12-29, host `l4d2lua-host 2`)**: el puente multicliente acepta a Volt y a otro cliente a la vez (log: `client connected (2 total)`, y al desconectar uno `(1 left)`, Volt sigue conectado); una ejecución por el cliente MCP tarda ~0,1 s y `self_test.lua` da 69 PASS / 0 FAIL (73 con `WRITES = true`). Escrituras confirmadas: `sv.CBaseEntity.SetHealth(me, 60)` y `sv.CTerrorWeapon.SetClip1(arma, 5)` se reflejan en el cliente tras unos fotogramas (`ent.health` = 60, `ent.get(arma, "m_iClip1")` = 5) y se restauran (100 y 15). Siguen sin probarse en vivo las nativas que mueven al jugador o al mapa (`SetOrigin`, `SetAbsVelocity`, `Kill`) y las del Director.

**Nativas que cambian el juego, verificadas en vivo (2026-12-29)**: `sv.CBaseEntity.SetOrigin` (+48 u: el servidor y el cliente ven la nueva altura y el jugador aterriza donde estaba), `SetVelocity` (nombre de script de la nativa `SetAbsVelocity`, RVA `0x5E570`; vz = 173 u/s tras pedir 200), `ent.velocity` con valores reales en movimiento (67, -236, 170), `Kill` sobre un infectado común (la entidad desaparece), `CDirector.WarpAllSurvivorsToCheckpoint` (los cuatro supervivientes se mueven ~2 500 u y se devuelven con `SetOrigin` con desviación 0,0) y `ForceNextStage` (no lanza error; sin efecto observable fuera de un final). Lecturas del Director: `GetHighestFlowSurvivor`/`GetLowestFlowSurvivor`/`GetRandomSurvivor` devuelven ya el índice de entidad (conversión de handle). Nota: `GetTimeSinceSpecialZombieKilled` exige un argumento. `scripts/write_test.lua` repite las pruebas reversibles (con `KILL_ONE_INFECTED` y `WARP_TEAM` desactivados por defecto): 8 PASS / 0 FAIL en vivo.

**Incidentes (2026-12-29 00:50 y 00:57): dos caídas de `left4dead2.exe` causadas por una firma mal derivada.** Los volcados de Steam (`C:\Program Files (x86)\Steam\dumps\crash_left4dead2.exe_*.dmp`) muestran una violación de acceso en `server.dll` dentro de la actualización por fotograma del jugador que sigue su área de navegación (`m_lastNavArea`): la tabla virtual del área valía `0x44E60000` (= el `float` 1840.0) y la segunda vez `2375.0`, es decir, una coordenada de esquina. **Causa**: `TerrorNavArea.GetCorner` es `thiscall(this = área, Vector* salida, int esquina)` (worker `s_124840`) y mi generador la derivó como "`this` en la pila", de modo que el área se pasaba como *buffer de salida* y la nativa escribía la esquina sobre los primeros 12 bytes del objeto (su vtable). La primera vez la llamó un barrido por patrón de nombre; la segunda una prueba mía. Mi primer diagnóstico (las nativas que rellenan una tabla de script) era una hipótesis equivocada para esa caída, aunque esas 13 siguen denegadas por precaución. **Arreglo**: `GetCorner` → hidden return (flag 8), `Convars.GetFloat/GetStr` (mismo defecto con el buffer variant de 16 B, habrían escrito sobre el objeto estático) → `VARRET`, `CTerrorPlayer.EyeAngles` → retorno por referencia (RETPTR). No queda ninguna nativa con flag 4 ("this en la pila"). Verificado en vivo: la cabecera del área no cambia tras `GetCorner`, y las cuatro esquinas forman un rectángulo de 105 × 265 que coincide con `GetSizeX/Y` y `GetCenter`; `EyeAngles` (31.8, 82.9) frente a `view.angles` (30.9, 84.1). **Reglas**: (1) auditar siempre las firmas derivadas con flag 4 contra el desensamblado; (2) un parámetro `handle` solo es seguro si es una entidad; (3) nunca barrer nativas por nombre en una partida en curso. Primitivas seguras de diagnóstico: `CBaseEntity.GetHealth(ptr - 0xEC)` lee una palabra en `ptr` y `CTerrorPlayer.SetSenseFlags(ptr - 0x4018, v)` la escribe (almacenamientos/cargas puros).

**Pruebas una por una tras los incidentes (2026-12-29, host con las firmas corregidas): `self_test.lua` = 74 PASS / 0 WARN / 0 FAIL.** Verificado en vivo con una verdad independiente: `Convars.GetFloat/GetStr` (igual que `cvar.get`/`cvar.get_string`, y el objeto estático `server+0x8305EB` queda intacto), `CNetPropManager` tipado (`GetPropType` = integer/Vector, `GetPropFloat` = `GetModelScale`, `GetPropVector` = `GetOrigin`, `GetPropEntity` = `GetActiveWeapon`, `SetPropInt/SetPropFloat` con el mismo valor), `CEntities` (`FindByClassname` itera los 4 jugadores, `FindInSphere` contiene al jugador, `FindByClassnameNearest` = el más cercano por fuerza bruta, `First/Next` recorre 1 287 entidades: 4 jugadores y 30 infectados, igual que el Director), áreas de navegación (ID de ida y vuelta, geometría, `ContainsOrigin`, `GetCorner`) y `EyeAngles`. Defectos hallados y corregidos en el camino: (1) las anulaciones de `CNetPropManager`/`Convars` perdían el objeto de clase en `ECX` (la nativa lanzaba excepción); (2) las entidades solo del servidor (p. ej. `sky_camera`, `entindex()` = 0 y sin edict) se confundían con el mundo y rompían `Next()` (ahora se devuelven como su handle de script y se aceptan de vuelta como argumento y como `self`; el índice 0 es el mundo). `GetPropIntArray` no se probó: `m_iAmmo` es de tipo `integer` en el servidor, no `array`.

## 9. Referencias internas
`docs/L4D2-references.md` (investigación IDA de server.dll/client.dll, bugs, ideas), `L4D2Lua/docs/00..05-*.md`, `L4D2Lua/menu/README.md`, `src/luadoc.ts` (API visible al usuario).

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
