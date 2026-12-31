# Changelog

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
