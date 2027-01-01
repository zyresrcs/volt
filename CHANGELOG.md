# Changelog

## 0.1.3

### Added
- Run from URL: a new button in the editor toolbar downloads a `.lua` file from an https link and runs it in the game. It is the closest thing to `loadstring(game:HttpGet(url))()`; the download is done by the app, never by the Lua script.

### Changed
- The in-game menu is flatter: square corners, square toggles, a solid panel and no background blur by default (`game.menu_blur(true)` turns it back on).
- The About page of the in-game menu no longer mentions `-insecure`.

## 0.1.2

### Added
- Themes: Settings has a new Themes tab with 21 ready-made palettes (17 dark, 4 light). A theme recolours the whole interface and the code editor.
- Your own themes: create and edit a theme with 15 colour pickers and a live code preview, delete it, copy a share code (`volt-theme:...`) and import one from a code.
- Changelog on the Home screen, next to the Volt logo. It reads this file from GitHub and falls back to the copy bundled in the app. The "From GitHub" label opens the file in the browser.
- The script list can be resized by dragging its right edge (double-click resets the width). The resizers now share one style: a small handle that grows on hover and while dragging.
- A reminder with a "Join now" button that opens the Discord invite. It shows a few seconds after the app starts and then every 5 minutes.
- MCP server and API reference as a separate download (`Volt_0.1.2_mcp.zip`; same content as the 0.1.1 download).

### Changed
- The editor area is one flat surface in the UI colour. Panels have no borders or gaps; only the resizers separate them. The editor itself uses the same colour.
- Notifications use the UI colour.
- Pressing a notification pop-up now opens the notification list.
- Right-click is disabled everywhere except the script list and the editor.

### Fixed
- Buttons that open a link did nothing: the window was not allowed to open links. `opener:default` is now part of the capabilities in `tauri.conf.json`.

## 0.1.1

### Added
- Bone API for scripts: `bone.count`, `bone.name`, `bone.lookup`, `bone.origin`, `bone.seq`, `bone.raw`. Bone positions come from the client's own model, so they work on any server.
- AI guide rule: the assistant now asks whether a script is for the host (listen server, `sv.*` works) or for a server you join (client API only).
- Source for the host DLL, injector and resolver (`host/`), plus a README with screenshots.
- MCP server and API reference as a separate download (`Volt_0.1.1_mcp.zip`).

### Changed
- The injector and the host no longer require `-insecure`. Use is still meant for offline / self-hosted games only, and the texts in the app, the API reference and the docs now say so instead of asking for `-insecure`.
- The in-game menu label no longer mentions `-insecure` (`menu.dll` rebuilt with the Visual Studio 18 Insiders toolchain; not tested in game yet).
- API reference: descriptions reworded to explain each technique without naming other tools or scripts.
- AI guide: removed the sections that covered other cheats and the script kit; corrected the function counts (373 server natives, 121 client entries, 180 engine slots).
- MSI builds use `src-tauri/tauri.release.conf.json` so a clean checkout builds without the `release/` folder. See `docs/RELEASE.md`.

### Fixed
- Clean checkouts failed to build with "resource path `..\release\injector.exe` doesn't exist".

## 0.1.0
- First version: editor, console, API reference, bridge to the Lua 5.4 host DLL.
