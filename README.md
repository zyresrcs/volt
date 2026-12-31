# Volt

**Volt** is a small desktop app for writing and running Lua scripts inside **Left 4 Dead 2**, offline only (`-insecure`).

It has an editor with autocomplete for the whole API, a searchable API reference, a console catalog, and a live output panel. The app talks to a Lua 5.4 host DLL loaded into the game over a local connection.

```
Volt (Tauri, x64)  --TCP 127.0.0.1-->  menu.dll (x86, inside left4dead2.exe)
 editor / console / docs                Lua host + engine, client and server bindings
```

---

## Features

Current implemented features include:

* Editor with Lua highlighting and autocomplete, hover and parameter hints for the whole API.
* API reference for the Client, Server and Engine families, searchable.
* Console catalog of 4528 console variables and commands found in the game binaries; click a row to copy the Lua call.
* Output panel and terminal: filter by level, copy what is visible, run console commands or `lua <code>`.
* Script library: open, save, rename, duplicate, categories and autoload.
* Inject and detach from the app (unload only, or unload and quit the game).
* Settings for the window (always on top, opacity, density), output, editor layout and the optional AI / MCP section.
* Scripts run on the game thread inside a sandbox: Lua 5.4 without `io`, `os`, `package` or `debug`, 64 MB of memory and an instruction budget per run.

---

## Quick Start

1. Start Left 4 Dead 2 with `-insecure` and load a map.
2. Open Volt, go to the **Editor** and press **Inject**. The status turns green.
3. Write a script and press **Run** (`Ctrl+Enter`). The output appears in the panel below.
4. Press the **power** button to detach.

Install with `Volt_x.y.z_x64_en-US.msi`, or unzip `Volt_x.y.z_x64_portable.zip` and run `volt.exe`. Keep `menu.dll` and `injector.exe` next to `volt.exe`.

Requires Windows 10 or 11 (x64) and the WebView2 runtime, which comes with Windows. The game and the host DLL are 32-bit; Volt itself is 64-bit.

---

## Downloads

Each release has:

| File | Content |
|---|---|
| `Volt_x.y.z_x64_en-US.msi` | Installer (Volt, `menu.dll`, `injector.exe`) |
| `Volt_x.y.z_x64_portable.zip` | `volt.exe`, `menu.dll` and `injector.exe`, no install |
| `Volt_x.y.z_mcp.zip` | Optional MCP server and API docs, so an AI assistant can run Lua in the game |

## Source

| Folder | What |
|---|---|
| `src/`, `src-tauri/`, `public/` | The Volt app (TypeScript + Vite frontend, Rust + Tauri backend) |
| `host/menu/` | Source of `menu.dll` (the Lua host and bindings) and `injector.cpp` (the `injector.exe` loader) |
| `host/resolver/` | Signature, string and vtable resolver used by the host |
| `host/third_party/lua/` | Lua 5.4.7, built as C++ into `lua54.lib` |

Build the app: `npm install`, then `npm run tauri build -- --no-bundle` for a portable `volt.exe` (or `npm run tauri dev`). It builds on its own; `menu.dll` and `injector.exe` are only needed at run time, next to `volt.exe`.

Build the MSI: put `menu.dll` and `injector.exe` in a `release/` folder at the project root, then `npm run tauri build -- --bundles msi --config src-tauri/tauri.release.conf.json`.

Build the host (x86, MSVC): `host/menu/build.bat`. It expects Dear ImGui, which is not included, and its paths are those of the author's machine; edit the `IM`, `LUA` and Visual Studio lines at the top. The injector is one file: `cl /O2 /MT injector.cpp`.

---

## Notes

* Offline and self-hosted use only. Server natives (`sv.*`) need a listen server that you host.
* Entities are always **indexes**, never cached pointers.
* Several offsets and techniques (CL_Move, rapid fire, fake lag, name tricks) were obtained by reading the DLLs of two other L4D2 cheats, **Heaven** and **Supremacy**, with IDA. Their binaries and my notes on them are not included. Addresses belong to the builds that were analysed.
* Not affiliated with Valve, and nothing made with it should be used on VAC-secured servers.

---

## Showcase

![Editor](assets/editor.png)

![Home](assets/home.png)

![Lua API](assets/api.png)

![Console](assets/console.png)

![Settings](assets/settings.png)

---

## Socials

<div align="center">

  <a href="https://discord.com/invite/cs7Jhuqaxd">
    <img src="assets/ic--baseline-discord.png" width="35" height="35" alt="Discord">
  </a>
  &nbsp;
  <a href="https://github.com/zyresrcs">
    <img src="assets/mdi--github.png" width="35" height="35" alt="GitHub">
  </a>
  &nbsp;
  <a href="https://www.roblox.com/users/10701483053/profile">
    <img src="assets/simple-icons--roblox.png" width="35" height="35" alt="Roblox">
  </a>

</div>

---

<p align="center">
  Thanks for checking out <strong>Volt</strong>.
</p>

<p align="center">
  src by l8z4
</p>
