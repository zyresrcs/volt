# Release checklist

Volt is a Tauri app that drives a host DLL inside Left 4 Dead 2. A release is the app plus the host files and the AI docs.

## What ships

| Item | Where it comes from | Where it goes |
|---|---|---|
| `volt.exe` (portable) | `npm run tauri build -- --no-bundle` in this folder | the install folder |
| `.msi` installer | `npm run tauri build -- --bundles msi --config src-tauri/tauri.release.conf.json` (needs `release\menu.dll` and `release\injector.exe` first) | the installer also copies both files next to `volt.exe` |
| `menu.dll`, `injector.exe` | `L4D2Lua\menu\out` (build the host first, x86) | next to `volt.exe` (Volt looks there before the development path) |
| Saved scripts | the user's | `<install>\scripts`, else `%LOCALAPPDATA%\Volt\scripts` (created on first use) |
| MCP server + docs | `L4D2Lua\mcp` (`volt_mcp.py`, `docs\`) | optional; the Settings > AI / MCP section shows the register command and downloads the docs |

## Before building

1. Bump the version in `package.json`, `src-tauri/Cargo.toml` and `src-tauri/tauri.conf.json`.
2. Regenerate the AI docs if the API changed: `node scripts/gen-mcp-docs.cjs` (writes `L4D2Lua\mcp\docs`). `docs/ai-guide.md` is the single source of the guide.
3. Run the host self test in game (`L4D2Lua\tests\self_test.lua`, expect 0 FAIL) and `python L4D2Lua\mcp\test_mcp.py`.
4. `npx tsc --noEmit` and `cargo check` must be clean.
5. Settings > AI / MCP: check the Download buttons produce the guide, API docs, console catalog and the single-file bundle.

## Known limits to state in the release notes

- Offline / self-hosted only: the host DLL refuses to load unless the game runs with `-insecure`.
- Server natives (`sv.*`) need a listen server you host; client commands work anywhere in the game.
- The host and the game are 32-bit; Volt itself is 64-bit.
- Windows only.
