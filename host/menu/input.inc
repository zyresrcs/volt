// input.inc — input.key_down(name) / input.key_pressed(name): lets scripts react to a keybind, e.g. toggle
// the aimbot on a key press, without needing a ui.* checkbox for everything.
//
// Much simpler than draw.inc/ui.inc: this is a pure READ, using Win32's own GetAsyncKeyState — it does not
// touch game memory or any game-side structure at all, so it needs no module resolution, no build-identity
// gate, and no render-thread/game-thread split. Safe to call from any thread; called here from the game
// thread (Lua's only thread) like everything else in this file.
//
// key_pressed is edge-triggered (true only on the frame the key transitions from up to down), tracked per
// key NAME in a small map so unrelated keys don't interfere with each other's edge state.
#include <map>
#include "lua.h"
#include "lauxlib.h"

static int KeyNameToVk(const char* name) {
    std::string n = name; for (auto& c : n) c = (char)tolower((unsigned char)c);
    if (n.size() == 1) {
        char c = n[0];
        if (c >= 'a' && c <= 'z') return 'A' + (c - 'a');
        if (c >= '0' && c <= '9') return c;
    }
    static const std::map<std::string, int> names = {
        { "mouse1", VK_LBUTTON }, { "mouse2", VK_RBUTTON }, { "mouse3", VK_MBUTTON }, { "mouse4", VK_XBUTTON1 }, { "mouse5", VK_XBUTTON2 },
        { "shift", VK_SHIFT }, { "ctrl", VK_CONTROL }, { "control", VK_CONTROL }, { "alt", VK_MENU }, { "space", VK_SPACE },
        { "tab", VK_TAB }, { "enter", VK_RETURN }, { "return", VK_RETURN }, { "escape", VK_ESCAPE }, { "esc", VK_ESCAPE },
        { "backspace", VK_BACK }, { "capslock", VK_CAPITAL },
        { "insert", VK_INSERT }, { "delete", VK_DELETE }, { "del", VK_DELETE }, { "home", VK_HOME }, { "end", VK_END },
        { "pageup", VK_PRIOR }, { "pagedown", VK_NEXT },
        { "up", VK_UP }, { "down", VK_DOWN }, { "left", VK_LEFT }, { "right", VK_RIGHT },
        { "f1", VK_F1 }, { "f2", VK_F2 }, { "f3", VK_F3 }, { "f4", VK_F4 }, { "f5", VK_F5 }, { "f6", VK_F6 },
        { "f7", VK_F7 }, { "f8", VK_F8 }, { "f9", VK_F9 }, { "f10", VK_F10 }, { "f11", VK_F11 }, { "f12", VK_F12 },
    };
    auto it = names.find(n); return it == names.end() ? -1 : it->second;
}

static int L_input_key_down(lua_State* s) {
    const char* name = luaL_checkstring(s, 1); int vk = KeyNameToVk(name);
    if (vk < 0) return luaL_error(s, "unknown key name '%s'", name);
    lua_pushboolean(s, (GetAsyncKeyState(vk) & 0x8000) != 0); return 1;
}
static std::map<std::string, bool> g_keyWasDown;   // game-thread-only (Lua's only thread), no lock needed
static int L_input_key_pressed(lua_State* s) {
    const char* name = luaL_checkstring(s, 1); int vk = KeyNameToVk(name);
    if (vk < 0) return luaL_error(s, "unknown key name '%s'", name);
    bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    bool& was = g_keyWasDown[name];   // keyed by the script's own name string, not vk, so e.g. "ctrl" and "control" track separately (harmless)
    bool pressed = down && !was; was = down;
    lua_pushboolean(s, pressed); return 1;
}
