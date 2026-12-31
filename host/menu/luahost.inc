// Lua 5.4 host + loopback TCP bridge for Volt. Included by menu.cpp (shares its helpers: Rd, EntOf, g_live, Log...).
// Threading: the TCP thread only parses lines and queues work. ALL Lua runs on the game thread (FrameStageNotify stage 5),
// the same thread as ConCommand callbacks and CreateMove, so scripts see the same consistent game state.
// Protocol: one JSON object per line over 127.0.0.1:<ephemeral>. Session file %LOCALAPPDATA%\L4D2Lua\session.json holds port + token.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <map>
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")

// ---------------- outbox (any thread -> TCP thread) ----------------
static std::mutex g_outMx; static std::deque<std::string> g_out; static unsigned long long g_outBase = 0;   // g_outBase = sequence number of g_out.front(); each client keeps its own cursor
static void JEsc(std::string& o, const std::string& s) {
    for (unsigned char c : s) {
        switch (c) { case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\r': o += "\\r"; break; case '\t': o += "\\t"; break;
            default: if (c < 0x20) { char b[8]; sprintf_s(b, "\\u%04x", c); o += b; } else o += (char)c; }
    }
}
static void EmitRaw(const std::string& line) { std::lock_guard<std::mutex> l(g_outMx); g_out.push_back(line); while (g_out.size() > 4000) { g_out.pop_front(); g_outBase++; } }
static void EmitMsg(const char* level, const std::string& text) { std::string o = "{\"t\":\"print\",\"level\":\""; o += level; o += "\",\"text\":\""; JEsc(o, text); o += "\"}"; EmitRaw(o); }
static void EmitResult(long id, bool ok, const std::string& err) { std::string o = "{\"t\":\"result\",\"id\":" + std::to_string(id) + ",\"ok\":" + (ok ? "true" : "false") + ",\"err\":\""; JEsc(o, err); o += "\"}"; EmitRaw(o); }

// ---------------- tiny JSON object parser (flat objects; string/number/bool values) ----------------
static bool JParse(const std::string& s, std::map<std::string, std::string>& out) {
    size_t i = 0, n = s.size(); auto ws = [&] { while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++; };
    auto str = [&](std::string& r) -> bool {
        if (i >= n || s[i] != '"') return false; i++; r.clear();
        while (i < n && s[i] != '"') {
            if (s[i] == '\\' && i + 1 < n) { i++; char c = s[i++];
                switch (c) { case 'n': r += '\n'; break; case 'r': r += '\r'; break; case 't': r += '\t'; break; case 'b': r += '\b'; break; case 'f': r += '\f'; break;
                    case 'u': { if (i + 4 > n) return false; unsigned cp = (unsigned)strtoul(s.substr(i, 4).c_str(), nullptr, 16); i += 4;
                        if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= n && s[i] == '\\' && s[i + 1] == 'u') { unsigned lo = (unsigned)strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16); if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); i += 6; } }
                        if (cp < 0x80) r += (char)cp; else if (cp < 0x800) { r += (char)(0xC0 | (cp >> 6)); r += (char)(0x80 | (cp & 63)); }
                        else if (cp < 0x10000) { r += (char)(0xE0 | (cp >> 12)); r += (char)(0x80 | ((cp >> 6) & 63)); r += (char)(0x80 | (cp & 63)); }
                        else { r += (char)(0xF0 | (cp >> 18)); r += (char)(0x80 | ((cp >> 12) & 63)); r += (char)(0x80 | ((cp >> 6) & 63)); r += (char)(0x80 | (cp & 63)); } break; }
                    default: r += c; } }
            else r += s[i++];
        }
        if (i >= n) return false; i++; return true; };
    ws(); if (i >= n || s[i] != '{') return false; i++;
    for (;;) { ws(); if (i < n && s[i] == '}') return true; std::string k, v; if (!str(k)) return false; ws(); if (i >= n || s[i] != ':') return false; i++; ws();
        if (i < n && s[i] == '"') { if (!str(v)) return false; } else { size_t b = i; while (i < n && s[i] != ',' && s[i] != '}') i++; v = s.substr(b, i - b); while (!v.empty() && v.back() == ' ') v.pop_back(); }
        out[k] = v; ws(); if (i < n && s[i] == ',') { i++; continue; } if (i < n && s[i] == '}') return true; return false; }
}

// ---------------- inbound queue (TCP thread -> game thread) ----------------
struct Job { long id; std::string code; };
static std::mutex g_inMx; static std::deque<Job> g_in; static std::atomic<bool> g_reqReset{ false };
static std::atomic<bool> g_clientUp{ false }; static std::atomic<int> g_port{ 0 };
static std::atomic<long> g_luaRuns{ 0 }, g_luaErrors{ 0 }; static std::atomic<size_t> g_luaMem{ 0 };

// ---------------- Lua state (game thread only) ----------------
static lua_State* L; static size_t g_memUsed, g_memCap = 64u << 20; static long g_budget;
struct Cb { int id; std::string ev; int ref; };
static std::vector<Cb> g_cbs; static int g_nextCb = 1; static long g_lastSentState = -1; static std::atomic<int> g_dispW{ 1280 }, g_dispH{ 720 };

static void* LAlloc(void*, void* p, size_t os, size_t ns) {
    size_t base = p ? os : 0;
    if (!ns) { if (p) { g_memUsed -= os; free(p); } return nullptr; }
    if (g_memUsed - base + ns > g_memCap) return nullptr;
    void* np = realloc(p, ns); if (np) g_memUsed = g_memUsed - base + ns; return np;
}
static void LHook(lua_State* s, lua_Debug*) { g_budget -= 1000; if (g_budget <= 0) luaL_error(s, "script exceeded its instruction budget"); }
static int LMsgH(lua_State* s) { const char* m = lua_tostring(s, 1); luaL_traceback(s, s, m ? m : "(error object is not a string)", 1); return 1; }
static int LPrintImpl(lua_State* s, const char* level) {
    int n = lua_gettop(s); std::string o; for (int i = 1; i <= n; i++) { size_t l; const char* t = luaL_tolstring(s, i, &l); if (i > 1) o += '\t'; o.append(t, l); lua_pop(s, 1); }
    EmitMsg(level, o); Log("lua: %s", o.c_str()); return 0;
}
static int L_print(lua_State* s) { return LPrintImpl(s, "info"); }
static int L_warn(lua_State* s) { return LPrintImpl(s, "warn"); }

// --- engine / entity readers (SEH inside, never mixed with Lua calls) ---
static bool EntInt(int idx, int off, int* v) { uptr e = EntOf(idx); return e && Rd(e + off, *v); }
static bool EntByte(int idx, int off, unsigned char* v) { uptr e = EntOf(idx); return e && Rd(e + off, *v); }
static bool EntVec(int idx, int off, float* v) { uptr e = EntOf(idx); return e && Rd(e + off, *(float(*)[3])v); }
static bool EngIn() { return ((B_t)VT(g_eng)[26])(g_eng); }
static int EngLocal() { return ((I_t)VT(g_eng)[12])(g_eng); }
static int EngMax() { return ((I_t)VT(g_eng)[21])(g_eng); }
static bool EntClassName(int idx, char* out, size_t n) {
    uptr e = EntOf(idx); if (!e) return false; uptr net = e + 8; void** nv = VT((void*)net); if (!nv) return false; uptr cc = 0;
    __try { cc = (uptr)((P_t)nv[1])((void*)net); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    uptr np = 0; return cc && Rd(cc + 8, np) && RdStr(np, out, n);
}
static int checkIdx(lua_State* s, int a) { int i = (int)luaL_checkinteger(s, a); return i; }
static int L_ingame(lua_State* s) { lua_pushboolean(s, EngIn()); return 1; }
static int L_localidx(lua_State* s) { lua_pushinteger(s, EngIn() ? EngLocal() : 0); return 1; }
static int L_maxcl(lua_State* s) { lua_pushinteger(s, EngIn() ? EngMax() : 0); return 1; }
static int L_frame(lua_State* s) { lua_pushinteger(s, g_fsnCalls); return 1; }
static int L_valid(lua_State* s) { int i = checkIdx(s, 1); lua_pushboolean(s, EngIn() && i > 0 && i < 2048 && EntOf(i) != 0); return 1; }
static int L_health(lua_State* s) { int v, i = checkIdx(s, 1); if (EngIn() && EntInt(i, 0xEC, &v)) lua_pushinteger(s, v); else lua_pushnil(s); return 1; }
static int L_team(lua_State* s) { int v, i = checkIdx(s, 1); if (EngIn() && EntInt(i, 0xE4, &v)) lua_pushinteger(s, v); else lua_pushnil(s); return 1; }
static int L_flags(lua_State* s) { int v, i = checkIdx(s, 1); if (EngIn() && EntInt(i, 0xF0, &v)) lua_pushinteger(s, v); else lua_pushnil(s); return 1; }
static int L_zclass(lua_State* s) { int v, i = checkIdx(s, 1); if (EngIn() && EntInt(i, 0x1C90, &v)) lua_pushinteger(s, v); else lua_pushnil(s); return 1; }
static int L_alive(lua_State* s) { unsigned char v; int i = checkIdx(s, 1); if (EngIn() && EntByte(i, 0x147, &v)) lua_pushboolean(s, v == 0); else lua_pushnil(s); return 1; }
static int L_origin(lua_State* s) { float v[3]; int i = checkIdx(s, 1); if (EngIn() && EntVec(i, 0x124, v) && std::isfinite(v[0])) { for (int k = 0; k < 3; k++) lua_pushnumber(s, v[k]); return 3; } lua_pushnil(s); return 1; }
static int L_class(lua_State* s) { char b[96]; int i = checkIdx(s, 1); if (EngIn() && EntClassName(i, b, sizeof b)) lua_pushstring(s, b); else lua_pushnil(s); return 1; }
static int L_angles(lua_State* s) { float a[3] = {}; if (!EngIn()) { lua_pushnil(s); return 1; } ((VF_t)VT(g_eng)[19])(g_eng, a); for (int k = 0; k < 3; k++) lua_pushnumber(s, a[k]); return 3; }
static int L_screen(lua_State* s) { lua_pushinteger(s, g_dispW); lua_pushinteger(s, g_dispH); return 2; }
static int L_w2s(lua_State* s) {
    float p[3] = { (float)luaL_checknumber(s, 1), (float)luaL_checknumber(s, 2), (float)luaL_checknumber(s, 3) }, M[16];
    if (!EngIn() || !SafeRead((void*)(g_en + 0x601F9C), M, sizeof M)) { lua_pushnil(s); return 1; }
    ImVec2 o; if (!Project(M, p, (float)g_dispW, (float)g_dispH, &o)) { lua_pushnil(s); return 1; }
    lua_pushnumber(s, o.x); lua_pushnumber(s, o.y); return 2;
}

// --- netvar lookup (runtime RecvTable walk, same as the verified walker) and a guarded write of the local player's view punch ---
static std::map<std::string, int> g_nvCache;
static bool NetvarOffset(const char* cls, const char* prop, int* out) {
    std::string key = std::string(cls) + "::" + prop; auto it = g_nvCache.find(key); if (it != g_nvCache.end()) { *out = it->second; return it->second >= 0; }
    int off = -1; uptr c = (uptr)((P_t)g_hlvt[7])(g_hl); int n = 0;
    while (c && n++ < 2000) { uptr np = 0, rt = 0, nx = 0; char s[96]; if (!Rd(c + 8, np) || !RdStr(np, s, sizeof s)) break;
        if (!strcmp(s, cls)) { Rd(c + 0xC, rt); FindOff(rt, prop, 0, &off); break; } if (!Rd(c + 0x10, nx)) break; c = nx; }
    g_nvCache[key] = off; *out = off; return off >= 0;
}
static bool LocalPunchAddr(uptr* a) {
    int off; if (!EngIn() || !NetvarOffset("CTerrorPlayer", "m_vecPunchAngle", &off)) return false;
    uptr e = EntOf(EngLocal()); if (!e) return false; *a = e + off; return true;
}
static int L_nvoffset(lua_State* s) { int off; if (NetvarOffset(luaL_checkstring(s, 1), luaL_checkstring(s, 2), &off)) lua_pushinteger(s, off); else lua_pushnil(s); return 1; }
// Best-effort: not verified against the live game. m_vecVelocity may not exist as a networked prop at all
// for the local player (some engines only replicate it for OTHER players' prediction, not your own) — tries
// a second common name before giving up. Returns nil rather than a wrong value if neither resolves.
static int L_velocity(lua_State* s) {
    int i = checkIdx(s, 1); if (!EngIn()) { lua_pushnil(s); return 1; }
    int off;
    if (!NetvarOffset("CTerrorPlayer", "m_vecVelocity", &off) && !NetvarOffset("CTerrorPlayer", "m_vecAbsVelocity", &off)) {
        // the local player's velocity is networked as three separate floats named "m_vecVelocity[0]", "[1]", "[2]" (DT_LocalPlayerExclusive)
        int o0, o1, o2;
        if (NetvarOffset("CTerrorPlayer", "m_vecVelocity[0]", &o0) && NetvarOffset("CTerrorPlayer", "m_vecVelocity[1]", &o1) && NetvarOffset("CTerrorPlayer", "m_vecVelocity[2]", &o2)) {
            float v3[3]; uptr e = EntOf(i);
            if (e && Rd(e + o0, v3[0]) && Rd(e + o1, v3[1]) && Rd(e + o2, v3[2]) && std::isfinite(v3[0]) && std::isfinite(v3[1]) && std::isfinite(v3[2])) { for (int k = 0; k < 3; k++) lua_pushnumber(s, v3[k]); return 3; }
        }
        lua_pushnil(s); return 1;
    }
    float v[3]; if (EntVec(i, off, v) && std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2])) { for (int k = 0; k < 3; k++) lua_pushnumber(s, v[k]); return 3; }
    lua_pushnil(s); return 1;
}
static int L_punch(lua_State* s) {
    uptr a; float v[3]; if (!LocalPunchAddr(&a) || !Rd(a, *(float(*)[3])v) || !std::isfinite(v[0])) { lua_pushnil(s); return 1; }
    for (int k = 0; k < 3; k++) lua_pushnumber(s, v[k]); return 3;
}
static int L_setpunch(lua_State* s) {
    float v[3] = { (float)luaL_checknumber(s, 1), (float)luaL_checknumber(s, 2), (float)luaL_checknumber(s, 3) };
    for (float f : v) if (!std::isfinite(f) || fabsf(f) > 90.f) return luaL_error(s, "punch values must be finite and within +-90");
    uptr a; float cur[3]; if (!LocalPunchAddr(&a) || !Rd(a, *(float(*)[3])cur) || !std::isfinite(cur[0]) || fabsf(cur[0]) > 360.f) { lua_pushboolean(s, 0); return 1; }   // refuse unless the current value looks like a real angle
    bool ok = true; for (int k = 0; k < 3; k++) { uint32_t b; memcpy(&b, &v[k], 4); ok &= SafeWrite32(a + 4 * k, b); } lua_pushboolean(s, ok); return 1;
}

// --- cvar access (ConVar layout verified per object before any write, same check as cl_mouseenable) ---
static bool CvarObj(const char* name, uptr* obj) {
    void* c = ((PS_t)VT(g_cvar)[10])(g_cvar, name); if (!c) return false; uptr o = (uptr)c, np = 0, parent = 0; char s[96] = ""; float fv = 0; int nv = 0;
    if (!Rd(o + 0xC, np) || !RdStr(np, s, sizeof s) || strcmp(s, name) || !Rd(o + 0x1C, parent) || parent != o || !Rd(o + 0x2C, fv) || !Rd(o + 0x30, nv) || !std::isfinite(fv) || nv != (int)fv) return false;
    *obj = o; return true;
}
static int L_cvarget(lua_State* s) { uptr o; float f; if (CvarObj(luaL_checkstring(s, 1), &o) && Rd(o + 0x2C, f)) lua_pushnumber(s, f); else lua_pushnil(s); return 1; }
static int L_cvarset(lua_State* s) {
    const char* n = luaL_checkstring(s, 1); float f = (float)luaL_checknumber(s, 2); uptr o;
    if (!std::isfinite(f)) return luaL_error(s, "cvar value must be finite");
    if (!CvarObj(n, &o)) { lua_pushboolean(s, 0); return 1; }
    uint32_t b; memcpy(&b, &f, 4); lua_pushboolean(s, SafeWrite32(o + 0x2C, b) && SafeWrite32(o + 0x30, (uint32_t)(int)f)); return 1;
}
// --- weapon spread: float at weapon+0xD0C (client-side copy, updated every frame by the gun think, clamped 0..90; found in IDA, see docs) ---
static uptr ActiveWeapon(int idx) { int h = 0; uptr e = EntOf(idx); if (!e || !Rd(e + 0x1084, h) || h == -1) return 0; return EntOf(h & 0xFFF); }
static int L_activeweapon(lua_State* s) { int i = checkIdx(s, 1); if (!EngIn()) { lua_pushnil(s); return 1; } int h = 0; uptr e = EntOf(i); if (e && Rd(e + 0x1084, h) && h != -1 && EntOf(h & 0xFFF)) lua_pushinteger(s, h & 0xFFF); else lua_pushnil(s); return 1; }
static int L_spread(lua_State* s) { int i = checkIdx(s, 1); float f; uptr w = EngIn() ? EntOf(i) : 0; if (w && Rd(w + 0xD0C, f) && std::isfinite(f) && f >= 0.f && f <= 90.f) lua_pushnumber(s, f); else lua_pushnil(s); return 1; }
static int L_setspread(lua_State* s) {
    int i = checkIdx(s, 1); float v = (float)luaL_checknumber(s, 2); if (!std::isfinite(v) || v < 0.f || v > 90.f) return luaL_error(s, "spread must be within 0..90");
    uptr w = EngIn() ? EntOf(i) : 0; float cur; if (!w || !Rd(w + 0xD0C, cur) || !std::isfinite(cur) || cur < 0.f || cur > 90.f) { lua_pushboolean(s, 0); return 1; }   // only touch it if it looks like a real spread value
    uint32_t b; memcpy(&b, &v, 4); lua_pushboolean(s, SafeWrite32(w + 0xD0C, b)); return 1;
}

// --- server console command through IVEngineClient::ServerCmd (engine vtable slot 6, confirmed statically). One command per call, no chaining. ---
static int L_cmdserver(lua_State* s) {
    size_t n; const char* c = luaL_checklstring(s, 1, &n);
    if (n == 0 || n > 200) return luaL_error(s, "command must be 1..200 characters");
    for (size_t i = 0; i < n; i++) if (c[i] == ';' || c[i] == '\n' || c[i] == '\r' || (unsigned char)c[i] < 0x20) return luaL_error(s, "one plain command per call (no ';' or newlines)");
    if (!EngIn()) { lua_pushboolean(s, 0); return 1; }
    ((void(__thiscall*)(void*, const char*, bool))VT(g_eng)[6])(g_eng, c, true); Log("cmd.server: %s", c); lua_pushboolean(s, 1); return 1;
}

static int L_speedset(lua_State* s) {
    float m = (float)luaL_checknumber(s, 1); if (!std::isfinite(m) || m < 0.1f || m > 5.0f) return luaL_error(s, "speed multiplier must be within 0.1..5");
    g_speedMul = m; lua_pushboolean(s, g_spSrv && g_spCli && !g_spPatches.empty()); return 1;
}
static int L_speedget(lua_State* s) { lua_pushnumber(s, g_speedMul); return 1; }
static bool UcEnsureHook(const char** why); static void UcRegister(lua_State* s);   // usercmd.inc
static bool ChEnsure(const char** why); static void ChDrain(); static void ChRegister(lua_State* s); static void AutoloadTick();                      // chat.inc
static int L_on(lua_State* s) {
    const char* ev = luaL_checkstring(s, 1); luaL_checktype(s, 2, LUA_TFUNCTION);
    if (strcmp(ev, "frame") && strcmp(ev, "map") && strcmp(ev, "createmove") && strcmp(ev, "chat") && strcmp(ev, "event")) return luaL_error(s, "unknown event '%s' (use \"frame\", \"map\", \"createmove\", \"chat\" or \"event\")", ev);
    if (!strcmp(ev, "createmove")) { const char* why = ""; if (!UcEnsureHook(&why)) return luaL_error(s, "createmove unavailable: %s", why); }
    if (!strcmp(ev, "chat") || !strcmp(ev, "event")) { const char* why = ""; if (!ChEnsure(&why)) return luaL_error(s, "chat unavailable: %s", why); }
    lua_pushvalue(s, 2); int ref = luaL_ref(s, LUA_REGISTRYINDEX); g_cbs.push_back({ g_nextCb, ev, ref }); lua_pushinteger(s, g_nextCb++); return 1;
}
static int L_off(lua_State* s) {
    int id = (int)luaL_checkinteger(s, 1); for (size_t i = 0; i < g_cbs.size(); i++) if (g_cbs[i].id == id) { luaL_unref(s, LUA_REGISTRYINDEX, g_cbs[i].ref); g_cbs.erase(g_cbs.begin() + i); lua_pushboolean(s, 1); return 1; }
    lua_pushboolean(s, 0); return 1;
}
static void Reg(lua_State* s, const char* tbl, const luaL_Reg* fns) { luaL_newlib(s, fns); lua_setglobal(s, tbl); }
#include "clientall.inc"   // engine.*, cmd.client, netvar.classes/props/dump, ent.get/set, cvar.info/get_string
static void BnRegister(lua_State* s);   // bones.inc (included below, needs SvRawCall)

static void LuaClose() {
    if (!L) return; for (auto& c : g_cbs) luaL_unref(L, LUA_REGISTRYINDEX, c.ref); g_cbs.clear(); lua_close(L); L = nullptr; g_memUsed = 0; g_luaMem = 0;
}
static void LuaInit() {
    LuaClose(); L = lua_newstate(LAlloc, nullptr); if (!L) { EmitMsg("error", "could not create Lua state"); return; }
    static const luaL_Reg libs[] = { { LUA_GNAME, luaopen_base }, { LUA_COLIBNAME, luaopen_coroutine }, { LUA_TABLIBNAME, luaopen_table }, { LUA_STRLIBNAME, luaopen_string },
        { LUA_MATHLIBNAME, luaopen_math }, { LUA_UTF8LIBNAME, luaopen_utf8 }, { nullptr, nullptr } };   // no io / os / package / debug
    for (const luaL_Reg* l = libs; l->func; l++) { luaL_requiref(L, l->name, l->func, 1); lua_pop(L, 1); }
    lua_pushnil(L); lua_setglobal(L, "dofile"); lua_pushnil(L); lua_setglobal(L, "loadfile"); lua_pushnil(L); lua_setglobal(L, "require");
    lua_pushcfunction(L, L_print); lua_setglobal(L, "print"); lua_pushcfunction(L, L_warn); lua_setglobal(L, "warn");
    lua_pushcfunction(L, L_on); lua_setglobal(L, "on"); lua_pushcfunction(L, L_off); lua_setglobal(L, "off");
    static const luaL_Reg game[] = { { "ingame", L_ingame }, { "local_index", L_localidx }, { "max_clients", L_maxcl }, { "frame", L_frame }, { nullptr, nullptr } };
    static const luaL_Reg ent[] = { { "valid", L_valid }, { "health", L_health }, { "team", L_team }, { "alive", L_alive }, { "origin", L_origin }, { "class", L_class }, { "flags", L_flags }, { "zombie_class", L_zclass }, { "active_weapon", L_activeweapon }, { "velocity", L_velocity }, { nullptr, nullptr } };
    static const luaL_Reg cv[] = { { "get", L_cvarget }, { "set", L_cvarset }, { nullptr, nullptr } };
    static const luaL_Reg cm[] = { { "server", L_cmdserver }, { nullptr, nullptr } };
    static const luaL_Reg sp[] = { { "set", L_speedset }, { "get", L_speedget }, { nullptr, nullptr } };
    static const luaL_Reg wp[] = { { "spread", L_spread }, { "set_spread", L_setspread }, { nullptr, nullptr } };
    static const luaL_Reg view[] = { { "angles", L_angles }, { "w2s", L_w2s }, { "screen", L_screen }, { "punch", L_punch }, { "set_punch", L_setpunch }, { "set_angles", L_view_set_angles }, { nullptr, nullptr } };
    static const luaL_Reg nv[] = { { "offset", L_nvoffset }, { nullptr, nullptr } };
    static const luaL_Reg sv[] = { { "ready", L_sv_ready }, { "set_health", L_sv_set_health }, { "teleport", L_sv_teleport }, { "set_velocity", L_sv_set_velocity }, { "kill", L_sv_kill }, { "get_prop_int", L_sv_get_prop_int }, { "set_prop_int", L_sv_set_prop_int }, { nullptr, nullptr } };
    static const luaL_Reg dr[] = { { "clear", L_draw_clear }, { "box", L_draw_box }, { "box_filled", L_draw_box_filled }, { "line", L_draw_line }, { "circle", L_draw_circle }, { "text", L_draw_text }, { "esp", L_draw_esp }, { "world_line", L_draw_world_line }, { "world_text", L_draw_world_text }, { "world_circle", L_draw_world_circle }, { nullptr, nullptr } };
    static const luaL_Reg ui[] = { { "clear", L_ui_clear }, { "begin", L_ui_begin }, { "finish", L_ui_end }, { "text", L_ui_text }, { "separator", L_ui_separator }, { "same_line", L_ui_same_line }, { "button", L_ui_button }, { "checkbox", L_ui_checkbox }, { "slider_float", L_ui_slider_float }, { "slider_int", L_ui_slider_int }, { "input_text", L_ui_input_text }, { "combo", L_ui_combo }, { "color", L_ui_color }, { "text_colored", L_ui_text_colored }, { nullptr, nullptr } };
    static const luaL_Reg in[] = { { "key_down", L_input_key_down }, { "key_pressed", L_input_key_pressed }, { nullptr, nullptr } };
    Reg(L, "game", game); Reg(L, "ent", ent); Reg(L, "view", view); Reg(L, "netvar", nv); Reg(L, "cvar", cv); Reg(L, "cmd", cm); Reg(L, "speed", sp); Reg(L, "weapon", wp); Reg(L, "sv", sv); Reg(L, "draw", dr); Reg(L, "ui", ui); Reg(L, "input", in);
    SvAllRegister(L);   // sv.<Class>.<Function> for every server.dll VScript native (svall.inc)
    Reg(L, "net", g_netFns);
    UcRegister(L); ChRegister(L);   // ucmd.seed / ucmd.shared_random (usercmd.inc)
    ClientAllRegister(L); BnRegister(L);   // engine.*, cmd.client, netvar.classes/props/dump, ent.get/set, cvar.info (clientall.inc)
    lua_sethook(L, LHook, LUA_MASKCOUNT, 1000);
    EmitMsg("info", "Lua 5.4 ready (sandbox: no io/os/package/debug, 64 MB, instruction budget per run)");
}
// returns true on success; error text in err
static bool LuaPCall(int nargs, long budget, std::string* err) {
    int base = lua_gettop(L) - nargs; lua_pushcfunction(L, LMsgH); lua_insert(L, base); g_budget = budget;
    int rc = lua_pcall(L, nargs, 0, base); lua_remove(L, base);
    if (rc != LUA_OK) { const char* m = lua_tostring(L, -1); *err = m ? m : "error"; lua_pop(L, 1); g_luaMem = g_memUsed; return false; }
    g_luaMem = g_memUsed; return true;
}
static void LuaRun(const Job& j) {
    if (!L) LuaInit(); if (!L) { EmitResult(j.id, false, "Lua state unavailable"); return; }
    g_luaRuns++; std::string err;
    int rc = luaL_loadbufferx(L, j.code.data(), j.code.size(), "=volt", "t");
    if (rc != LUA_OK) { const char* m = lua_tostring(L, -1); err = m ? m : "syntax error"; lua_pop(L, 1); }
    else if (!LuaPCall(0, 50000000, &err)) {}
    if (!err.empty()) { g_luaErrors++; EmitMsg("error", err); EmitResult(j.id, false, err); } else EmitResult(j.id, true, "");
}
// A callback may call off() (on itself or on others) or on() while it runs, so the list can change under us: walk a snapshot of ids and look each one
// up again before using it. (Erasing by a stale index read past the end of the vector once: a callback removed two others and then raised an error.)
static void CbRemove(int id) { for (size_t k = 0; k < g_cbs.size(); k++) if (g_cbs[k].id == id) { luaL_unref(L, LUA_REGISTRYINDEX, g_cbs[k].ref); g_cbs.erase(g_cbs.begin() + k); return; } }
static int CbRef(int id) { for (auto& c : g_cbs) if (c.id == id) return c.ref; return LUA_NOREF; }
static void LuaFire(const char* ev) {
    if (!L) return;
    std::vector<int> ids; for (auto& c : g_cbs) if (c.ev == ev) ids.push_back(c.id);
    for (int id : ids) {
        int ref = CbRef(id); if (ref == LUA_NOREF) continue;            // removed by an earlier callback in this pass
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref); std::string err;
        if (!LuaPCall(0, 3000000, &err)) { g_luaErrors++; EmitMsg("error", std::string("callback '") + ev + "' removed: " + err); CbRemove(id); }
    }
}
static void LuaStateMsg() {
    bool in = EngIn(); long key = (in ? 1 : 0) | (g_clientUp ? 2 : 0) | ((long)(in ? EngMax() : 0) << 8);
    if (key == g_lastSentState) return; g_lastSentState = key;
    std::string o = "{\"t\":\"state\",\"ingame\":" + std::string(in ? "true" : "false") + ",\"maxclients\":" + std::to_string(in ? EngMax() : 0) + ",\"local\":" + std::to_string(in ? EngLocal() : 0) + "}"; EmitRaw(o);
}
// called on the game thread from FSN stage 5
static bool g_prevInForMap;
static void LuaTick() {
    if (g_reqReset.exchange(false)) { LuaClose(); { std::lock_guard<std::mutex> l(g_inMx); g_in.clear(); } EmitMsg("info", "Lua state reset"); }
    for (int n = 0; n < 8; n++) { Job j; { std::lock_guard<std::mutex> l(g_inMx); if (g_in.empty()) break; j = std::move(g_in.front()); g_in.pop_front(); } LuaRun(j); }
    if (g_fsnCalls % 8 == 0) g_localIdx = EngIn() ? EngLocal() : 0;
    ChDrain();   // chat lines queued by the event listener (chat.inc)
    NameReqDrain();   // a name the menu asked for (clientall.inc)
    AutoloadTick();   // scripts that load by themselves (autoload.inc)
    bool in = EngIn(); if (in != g_prevInForMap) { g_prevInForMap = in; if (in) LuaFire("map"); }
    if (in) { LuaFire("frame"); CommitUiFrame(); CommitDrawFrame(); }
    else { g_drawBuild.clear(); CommitDrawFrame(); g_uiBuild.clear(); CommitUiFrame(); }   // not in a map: nothing a script drew may linger over the menu   // atomically publish this tick's ui.*/draw.* queues (ui.inc/draw.inc) — see their header comments for why this can't be per-call
    if (g_fsnCalls % 30 == 0) LuaStateMsg();
}

// ---------------- TCP bridge ----------------
static std::atomic<bool> g_srvStop{ false }, g_srvDone{ false }; static std::string g_token, g_sessionPath;
static std::string RandHex(int bytes) { unsigned char b[32] = {}; BCryptGenRandom(nullptr, b, bytes, BCRYPT_USE_SYSTEM_PREFERRED_RNG); std::string r; char h[4]; for (int i = 0; i < bytes; i++) { sprintf_s(h, "%02x", b[i]); r += h; } return r; }
static bool SendAll(SOCKET s, const std::string& d) { size_t o = 0; while (o < d.size()) { int n = send(s, d.data() + o, (int)(d.size() - o), 0); if (n <= 0) { if (WSAGetLastError() == WSAEWOULDBLOCK) { Sleep(2); continue; } return false; } o += n; } return true; }
static bool HandleLine(const std::string& line, bool* authed, SOCKET cs) {   // false = close the connection
    std::map<std::string, std::string> m; if (!JParse(line, m)) return true; const std::string t = m["t"];
    if (!*authed) { if (t == "auth" && m["token"] == g_token) { *authed = true; g_clientUp = true; g_lastSentState = -1;
            SendAll(cs, std::string("{\"t\":\"hello\",\"build\":\"l4d2lua-host 2\",\"lua\":\"" LUA_VERSION_MAJOR "." LUA_VERSION_MINOR "\"}\n")); Log("bridge: client authenticated"); return true; }
        Log("bridge: bad auth, closing"); return false; }
    if (t == "run") { Job j{ atol(m["id"].c_str()), m["code"] }; if (j.code.size() > (1u << 20)) { EmitResult(j.id, false, "script too large (1 MB limit)"); return true; } std::lock_guard<std::mutex> l(g_inMx); g_in.push_back(std::move(j)); }
    else if (t == "reset") g_reqReset = true;
    else if (t == "unload") g_unload = true;   // same effect as typing "l4d2menu unload" in console (see CmdCb); UnloadThread (menu.cpp) handles teardown
    else if (t == "ping") EmitRaw("{\"t\":\"pong\"}");
    return true;
}
struct BClient { SOCKET s; bool authed; std::string buf; DWORD t0; unsigned long long cursor; };
static DWORD WINAPI ServerThread(LPVOID) {
    WSADATA wsa; if (WSAStartup(MAKEWORD(2, 2), &wsa)) { Log("bridge: WSAStartup failed"); g_srvDone = true; return 0; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); a.sin_port = 0;
    if (ls == INVALID_SOCKET || bind(ls, (sockaddr*)&a, sizeof a) || listen(ls, 4)) { Log("bridge: bind/listen failed %d", WSAGetLastError()); g_srvDone = true; return 0; }
    int al = sizeof a; getsockname(ls, (sockaddr*)&a, &al); g_port = ntohs(a.sin_port); g_token = RandHex(16);
    char lad[MAX_PATH]; if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, lad))) { std::string dir = std::string(lad) + "\\L4D2Lua"; CreateDirectoryA(dir.c_str(), nullptr); g_sessionPath = dir + "\\session.json";
        FILE* f = nullptr; if (!fopen_s(&f, g_sessionPath.c_str(), "w") && f) { fprintf(f, "{\"port\":%d,\"token\":\"%s\",\"pid\":%lu}", (int)g_port, g_token.c_str(), GetCurrentProcessId()); fclose(f); } }
    Log("bridge: listening on 127.0.0.1:%d, session file %s (up to 8 clients: Volt, the MCP server, ...)", (int)g_port, g_sessionPath.c_str());
    std::vector<BClient> cl;
    while (!g_srvStop) {
        fd_set rs; FD_ZERO(&rs); FD_SET(ls, &rs); for (auto& c : cl) FD_SET(c.s, &rs);
        timeval tv = { 0, 20000 }; int sr = select(0, &rs, nullptr, nullptr, &tv); if (sr < 0) { Sleep(5); sr = 0; }
        if (sr > 0 && FD_ISSET(ls, &rs)) {
            SOCKET cs = accept(ls, nullptr, nullptr);
            if (cs != INVALID_SOCKET) {
                if (cl.size() >= 8) closesocket(cs);
                else { u_long nb = 1; ioctlsocket(cs, FIONBIO, &nb); int nd = 1; setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, (char*)&nd, sizeof nd);
                    unsigned long long tail; { std::lock_guard<std::mutex> l(g_outMx); tail = g_outBase + g_out.size(); }
                    cl.push_back({ cs, false, std::string(), GetTickCount(), tail }); Log("bridge: client connected (%d total)", (int)cl.size()); }
            }
        }
        for (size_t i = 0; i < cl.size();) {
            BClient& c = cl[i]; bool drop = false;
            if (sr > 0 && FD_ISSET(c.s, &rs)) {
                char tmp[8192]; int n = recv(c.s, tmp, sizeof tmp, 0);
                if (n == 0 || (n < 0 && WSAGetLastError() != WSAEWOULDBLOCK)) drop = true; else if (n > 0) c.buf.append(tmp, n);
                if (!drop && c.buf.size() > (4u << 20)) drop = true;
                size_t p; while (!drop && (p = c.buf.find('\n')) != std::string::npos) { std::string line = c.buf.substr(0, p); c.buf.erase(0, p + 1); if (!HandleLine(line, &c.authed, c.s)) drop = true; }
            }
            if (!drop && !c.authed && GetTickCount() - c.t0 > 5000) drop = true;
            if (!drop && c.authed) {
                std::vector<std::string> batch;
                { std::lock_guard<std::mutex> l(g_outMx); if (c.cursor < g_outBase) c.cursor = g_outBase; unsigned long long end = g_outBase + g_out.size(); for (; c.cursor < end; c.cursor++) batch.push_back(g_out[(size_t)(c.cursor - g_outBase)]); }
                for (auto& m : batch) if (!SendAll(c.s, m + "\n")) { drop = true; break; }
            }
            if (drop) { closesocket(c.s); cl.erase(cl.begin() + i); Log("bridge: client disconnected (%d left)", (int)cl.size()); } else i++;
        }
        bool any = false; for (auto& c : cl) any = any || c.authed; g_clientUp = any;
    }
    for (auto& c : cl) closesocket(c.s);
    closesocket(ls); g_clientUp = false; if (!g_sessionPath.empty()) DeleteFileA(g_sessionPath.c_str()); WSACleanup(); g_srvDone = true; return 0;
}
static void BridgeStart() { CloseHandle(CreateThread(nullptr, 0, ServerThread, nullptr, 0, nullptr)); }
static void BridgeStop() { g_srvStop = true; for (int i = 0; i < 300 && !g_srvDone; i++) Sleep(10); }
