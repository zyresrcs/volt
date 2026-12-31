// autoload.inc — scripts that load by themselves (offline / -insecure).
//
// Which: the scripts you switch on in the menu's Autoload tab. The choice is saved in %LOCALAPPDATA%\L4D2Lua\autoload.txt (one file name per line, in the order they run;
// you can also edit that file by hand). The scripts live in the host's scripts folder: <menu.dll folder>\..\..\scripts (F:\Projects\L4D2Lua\scripts for the normal build).
// When: the first game-thread tick after the host is injected on which you are inside a map, and again whenever the Lua state is a new one (Reset Lua, volt_reset): a script
// that needs a map (most do) is simply held back until you are in one. A script that fails is reported to the Volt output and the next one still runs.
// Runs on the game thread from LuaTick, exactly like a script run from Volt, so the same sandbox and instruction budget apply.
#include <algorithm>
#include <set>

static std::mutex g_alMx; static std::vector<std::string> g_alEnabled; static bool g_alLoaded = false; static std::vector<std::string> g_alRunNow; static lua_State* g_alLastL = nullptr; static bool g_alDone = false;

static std::string AlScriptsDir() {
    char p[MAX_PATH]; GetModuleFileNameA(g_self, p, MAX_PATH); std::string s = p; for (int i = 0; i < 3; i++) { size_t k = s.find_last_of("\\/"); if (k == std::string::npos) break; s.resize(k); }   // dll -> out -> menu -> the L4D2Lua folder
    return s + "\\scripts";
}
static std::string AlListPath() { char lad[MAX_PATH] = {}; SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad); std::string dir = std::string(lad) + "\\L4D2Lua"; CreateDirectoryA(dir.c_str(), nullptr); return dir + "\\autoload.txt"; }
static void AlLoadList() {   // under g_alMx
    g_alEnabled.clear(); FILE* f = nullptr; if (fopen_s(&f, AlListPath().c_str(), "r") || !f) return; char line[512];
    while (fgets(line, sizeof line, f)) { std::string t = line; while (!t.empty() && (t.back() == '\n' || t.back() == '\r' || t.back() == ' ')) t.pop_back(); if (!t.empty() && t[0] != '#') g_alEnabled.push_back(t); }
    fclose(f);
}
static void AlSaveList() {   // under g_alMx
    FILE* f = nullptr; if (fopen_s(&f, AlListPath().c_str(), "w") || !f) return; fputs("# scripts that load by themselves (one file name per line, in this order); edit here or in the menu's Autoload tab\n", f);
    for (auto& n : g_alEnabled) fprintf(f, "%s\n", n.c_str()); fclose(f);
}
static bool AlSafeName(const std::string& n) { return !n.empty() && n.find_first_of("\\/:*?\"<>|") == std::string::npos && n.find("..") == std::string::npos && n.size() > 4 && n.substr(n.size() - 4) == ".lua"; }
static std::vector<std::string> AutoloadScripts() {   // every .lua in the scripts folder (names starting with _ are temporary files and are skipped)
    std::vector<std::string> v; WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((AlScriptsDir() + "\\*.lua").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) { do { std::string n = fd.cFileName; if (n[0] != '_' && AlSafeName(n)) v.push_back(n); } while (FindNextFileA(h, &fd)); FindClose(h); }
    std::sort(v.begin(), v.end()); return v;
}
static bool AutoloadIsOn(const std::string& n) { std::lock_guard<std::mutex> l(g_alMx); if (!g_alLoaded) { AlLoadList(); g_alLoaded = true; } return std::find(g_alEnabled.begin(), g_alEnabled.end(), n) != g_alEnabled.end(); }
static void AutoloadSet(const std::string& n, bool on) {
    if (!AlSafeName(n)) return; std::lock_guard<std::mutex> l(g_alMx); if (!g_alLoaded) { AlLoadList(); g_alLoaded = true; }
    auto it = std::find(g_alEnabled.begin(), g_alEnabled.end(), n); if (on && it == g_alEnabled.end()) g_alEnabled.push_back(n); else if (!on && it != g_alEnabled.end()) g_alEnabled.erase(it); AlSaveList();
}
static void AutoloadRunNow(const std::string& n) { if (AlSafeName(n)) { std::lock_guard<std::mutex> l(g_alMx); g_alRunNow.push_back(n); } }

static void AlRunFile(const std::string& name) {   // game thread
    std::string path = AlScriptsDir() + "\\" + name; FILE* f = nullptr; if (fopen_s(&f, path.c_str(), "rb") || !f) { EmitMsg("error", "autoload: cannot open " + name); return; }
    std::string code; char buf[8192]; size_t n; while ((n = fread(buf, 1, sizeof buf, f)) > 0 && code.size() < (1u << 20)) code.append(buf, n); fclose(f);
    if (!L) LuaInit(); if (!L) return; std::string err; g_luaRuns++;
    int rc = luaL_loadbufferx(L, code.data(), code.size(), ("=" + name).c_str(), "t");
    if (rc != LUA_OK) { const char* m = lua_tostring(L, -1); err = m ? m : "syntax error"; lua_pop(L, 1); } else LuaPCall(0, 50000000, &err);
    if (!err.empty()) { g_luaErrors++; EmitMsg("error", "autoload " + name + ": " + err); Log("autoload %s FAILED: %s", name.c_str(), err.c_str()); } else { EmitMsg("info", "autoload: " + name); Log("autoload %s ok", name.c_str()); }
}
static void AutoloadTick() {   // game thread, once per LuaTick
    std::vector<std::string> now; { std::lock_guard<std::mutex> l(g_alMx); now.swap(g_alRunNow); }
    for (auto& n : now) if (EngIn()) AlRunFile(n); else EmitMsg("error", "autoload: join a map first, then run " + n);
    if (L != g_alLastL) { g_alLastL = L; g_alDone = false; }            // a new Lua state (reset): the list runs again
    if (g_alDone || !EngIn()) return;
    std::vector<std::string> list; { std::lock_guard<std::mutex> l(g_alMx); if (!g_alLoaded) { AlLoadList(); g_alLoaded = true; } list = g_alEnabled; }
    g_alDone = true; if (list.empty()) return;
    if (!L) LuaInit(); g_alLastL = L; Log("autoload: running %d script(s)", (int)list.size());
    for (auto& n : list) if (AlSafeName(n)) AlRunFile(n);
}
