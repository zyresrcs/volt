// on("chat", function(m) ... end): every chat line the client receives (offline / -insecure only).
//
// How: engine.dll's IGameEventManager2 (interface "GAMEEVENTSMANAGER002") gets one client-side listener for the game event player_say.
// The server fires that event for every chat line (also the other team's); the client's copy arrives through FireEventClientSide.
// Layout verified in IDA on the build below (engine.dll RVAs):
//   CGameEventManager vtable: 3 AddListener(listener, name, bServerSide) @0x181610, 5 RemoveListener(listener) @0x180300
//   IGameEventListener2 in L4D2 has THREE slots: 0 destructor, 1 FireGameEvent(IGameEvent*), 2 GetEventDebugID() which must return 42
//     (FireEventIntern @0x17F350 calls slot 2 and prints "GameEventListener2 callback in list that should NOT be" when it is not 42)
//   CGameEvent vtable: 1 GetName @0x17E9F0, 6 GetInt(key, def) @0x17E8F0, 9 GetString(key, def) @0x17E940
// Every address is checked before it is used; on another build on("chat") refuses instead of guessing.
//
// The listener only copies the line into a queue; the callbacks run later on the game thread inside LuaTick (ChDrain), so a Lua error or a
// callback that calls off() can never happen inside the engine's event dispatch.
// Callback argument: { userid, index (entity index or 0), name, text, event }.
#include <deque>
#include <map>

struct ChatMsg { int userid; std::string text; std::string ev; };
static std::mutex g_chMx; static std::deque<ChatMsg> g_chQ;
static void* g_chMgr = nullptr; static bool g_chReg = false;
static HMODULE g_chEngine = nullptr;

static const uptr CH_RVA_ADD = 0x181610, CH_RVA_REMOVE = 0x180300, CH_RVA_NAME = 0x17E9F0, CH_RVA_GETINT = 0x17E8F0, CH_RVA_GETSTR = 0x17E940;

typedef int (__thiscall* ChAdd_t)(void*, void*, const char*, bool);
typedef int (__thiscall* ChRem_t)(void*, void*);
typedef const char* (__thiscall* ChName_t)(void*);
typedef int (__thiscall* ChGetInt_t)(void*, const char*, int);
typedef const char* (__thiscall* ChGetStr_t)(void*, const char*, const char*);

// POD only, so __try is legal
static bool ChExtract(void* ev, int* userid, char* text, int tl, char* name, int nl) {
    __try {
        void** vt = *(void***)ev; uptr base = (uptr)g_chEngine;
        if ((uptr)vt[1] != base + CH_RVA_NAME || (uptr)vt[6] != base + CH_RVA_GETINT || (uptr)vt[9] != base + CH_RVA_GETSTR) return false;   // not the engine's CGameEvent
        const char* n = ((ChName_t)vt[1])(ev); const char* t = ((ChGetStr_t)vt[9])(ev, "text", "");
        *userid = ((ChGetInt_t)vt[6])(ev, "userid", 0);
        strncpy_s(name, nl, n ? n : "", _TRUNCATE); strncpy_s(text, tl, t ? t : "", _TRUNCATE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void ChQueue(int userid, const char* text, const char* ev) {
    std::lock_guard<std::mutex> l(g_chMx); if (g_chQ.size() >= 64) g_chQ.pop_front(); g_chQ.push_back({ userid, text, ev });
}

// ---- generic game events: events.listen("weapon_fire", {"userid", "weapon"}[, true]) (true = server-side listener: events the server fires that never reach the client) then on("event", fn(e)) ----
// Every key is read with GetString (the engine formats ints, floats and 64-bit values into text), so e.<key> is always a string; use tonumber().
struct EvSpec { std::vector<std::string> keys; };
struct EvMsg { std::string name; std::vector<std::pair<std::string, std::string>> kv; };
static std::map<std::string, EvSpec> g_evSpec; static std::mutex g_evMx; static std::deque<EvMsg> g_evQ;
static const int EV_MAXKEYS = 8, EV_VAL = 160;
static bool EvExtract(void* ev, char keys[EV_MAXKEYS][40], int nk, char vals[EV_MAXKEYS][EV_VAL]) {   // POD only
    __try {
        void** vt = *(void***)ev; uptr base = (uptr)g_chEngine;
        if ((uptr)vt[9] != base + CH_RVA_GETSTR) return false;
        for (int i = 0; i < nk; i++) { const char* t = ((ChGetStr_t)vt[9])(ev, keys[i], ""); strncpy_s(vals[i], EV_VAL, t ? t : "", _TRUNCATE); }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static void EvQueue(void* ev, const char* name) {
    char keys[EV_MAXKEYS][40] = {}; int nk = 0;
    { std::lock_guard<std::mutex> l(g_evMx); auto it = g_evSpec.find(name); if (it == g_evSpec.end()) return;
      for (auto& k : it->second.keys) if (nk < EV_MAXKEYS) strncpy_s(keys[nk++], 40, k.c_str(), _TRUNCATE); }
    char vals[EV_MAXKEYS][EV_VAL] = {}; if (!EvExtract(ev, keys, nk, vals)) return;
    EvMsg m; m.name = name; for (int i = 0; i < nk; i++) m.kv.push_back({ keys[i], vals[i] });
    std::lock_guard<std::mutex> l(g_evMx); if (g_evQ.size() >= 256) g_evQ.pop_front(); g_evQ.push_back(std::move(m));
}
static void __fastcall ChFire(void* self, void*, void* ev) {
    if (!ev) return; int uid = 0; char text[300] = {}, name[64] = {};
    if (ChExtract(ev, &uid, text, sizeof text, name, sizeof name)) { if (!strcmp(name, "player_say") || !strcmp(name, "player_chat")) ChQueue(uid, text, name); else EvQueue(ev, name); }
}
static int __fastcall ChDebugId(void*, void*) { return 42; }                  // EVENT_DEBUG_ID_INIT, what CGameEventManager expects
static void* __fastcall ChDtor(void* self, void*, unsigned) { return self; }   // never freed: static object
static void* g_chVt[3] = { (void*)ChDtor, (void*)ChFire, (void*)ChDebugId };
static struct { void** vt; } g_chListener = { g_chVt };

static bool ChEnsure(const char** why) {
    if (g_chReg) return true;
    g_chEngine = GetModuleHandleA("engine.dll"); if (!g_chEngine) { *why = "engine.dll not loaded"; return false; }
    auto ci = (CreateInterfaceFn)GetProcAddress(g_chEngine, "CreateInterface"); if (!ci) { *why = "engine CreateInterface missing"; return false; }
    if (!g_chMgr) g_chMgr = ci("GAMEEVENTSMANAGER002", nullptr);
    if (!g_chMgr) { *why = "GAMEEVENTSMANAGER002 not found"; return false; }
    void** vt = VT(g_chMgr); uptr base = (uptr)g_chEngine;
    if (!vt || (uptr)vt[3] != base + CH_RVA_ADD || (uptr)vt[5] != base + CH_RVA_REMOVE) { *why = "event manager layout differs (other game build): not verified"; return false; }
    int ok = 0; static const char* names[] = { "player_say", "player_chat" };
    for (const char* n : names) {
        int r = 0; __try { r = ((ChAdd_t)vt[3])(g_chMgr, &g_chListener, n, false) & 0xFF; } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
        Log("chat: AddListener(%s) -> %d", n, r); if (r) ok++;
    }
    if (!ok) { *why = "no chat event is known to the event manager (load a map and retry)"; return false; }
    g_chReg = true; Log("chat: listener registered (%d event(s))", ok); return true;
}
static void ChRemove() {
    if (!g_chReg || !g_chMgr) return;
    __try { void** vt = VT(g_chMgr); if (vt && (uptr)vt[5] == (uptr)g_chEngine + CH_RVA_REMOVE) ((ChRem_t)vt[5])(g_chMgr, &g_chListener); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g_chReg = false; Log("chat: listener removed");
}
static void ChPlayer(int userid, int* idx, char* name) {   // POD only
    __try {
        int r = ((EngI1_t)VT(g_eng)[9])(g_eng, userid);
        if (r > 0) { unsigned char buf[144] = {}; if (((EngPI_t)VT(g_eng)[8])(g_eng, r, buf) & 0xFF) { buf[8 + 31] = 0; memcpy(name, buf + 8, 32); *idx = r; } }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static void EvDrain();
static void ChDrain() {
    EvDrain();
    std::deque<ChatMsg> q; { std::lock_guard<std::mutex> l(g_chMx); q.swap(g_chQ); }
    if (q.empty() || !L) return;
    for (auto& m : q) {
        std::vector<int> ids; for (auto& c : g_cbs) if (c.ev == "chat") ids.push_back(c.id);
        if (ids.empty()) continue;
        int idx = 0; char nm[33] = {}; ChPlayer(m.userid, &idx, nm);
        lua_newtable(L); int t = lua_gettop(L);
        lua_pushinteger(L, m.userid); lua_setfield(L, t, "userid"); lua_pushinteger(L, idx); lua_setfield(L, t, "index");
        lua_pushstring(L, nm); lua_setfield(L, t, "name"); lua_pushstring(L, m.text.c_str()); lua_setfield(L, t, "text"); lua_pushstring(L, m.ev.c_str()); lua_setfield(L, t, "event");
        for (int id : ids) {                                              // snapshot + lookup, see LuaFire
            int ref = CbRef(id); if (ref == LUA_NOREF) continue;
            lua_rawgeti(L, LUA_REGISTRYINDEX, ref); lua_pushvalue(L, t); std::string err;
            if (!LuaPCall(1, 2000000, &err)) { g_luaErrors++; EmitMsg("error", "callback 'chat' removed: " + err); CbRemove(id); }
        }
        lua_pop(L, 1);
    }
}

static int EvAdd(const char* name, bool server) {   // POD only
    void** vt = VT(g_chMgr); int r = 0;
    __try { r = ((ChAdd_t)vt[3])(g_chMgr, &g_chListener, name, server) & 0xFF; } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
    return r;
}
static int L_ev_listen(lua_State* s) {
    const char* name = luaL_checkstring(s, 1); luaL_checktype(s, 2, LUA_TTABLE);
    const char* why = ""; if (!ChEnsure(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; }
    EvSpec sp; int n = (int)luaL_len(s, 2); if (n > EV_MAXKEYS) return luaL_error(s, "at most %d keys", EV_MAXKEYS);
    for (int i = 1; i <= n; i++) { lua_rawgeti(s, 2, i); const char* k = luaL_checkstring(s, -1); if (strlen(k) > 38) return luaL_error(s, "key too long"); sp.keys.push_back(k); lua_pop(s, 1); }
    bool had; { std::lock_guard<std::mutex> l(g_evMx); had = g_evSpec.count(name) != 0; g_evSpec[name] = sp; }
    if (!had) {
        int r = EvAdd(name, lua_toboolean(s, 3) != 0);
        Log("events: AddListener(%s) -> %d", name, r);
        if (!r) { std::lock_guard<std::mutex> l(g_evMx); g_evSpec.erase(name); lua_pushnil(s); lua_pushstring(s, "the game does not know that event"); return 2; }
    }
    lua_pushboolean(s, 1); return 1;
}
static int L_ev_unlisten(lua_State* s) { std::lock_guard<std::mutex> l(g_evMx); g_evSpec.erase(luaL_checkstring(s, 1)); lua_pushboolean(s, 1); return 1; }   // the engine keeps the listener; events without a spec are ignored
static const luaL_Reg g_evFns[] = { { "listen", L_ev_listen }, { "unlisten", L_ev_unlisten }, { nullptr, nullptr } };
static void ChRegister(lua_State* s) { Reg(s, "events", g_evFns); ExtrasRegister(s); ChamsRegister(s); }
static void EvDrain() {
    std::deque<EvMsg> q; { std::lock_guard<std::mutex> l(g_evMx); q.swap(g_evQ); }
    if (q.empty() || !L) return;
    for (auto& m : q) {
        std::vector<int> ids; for (auto& c : g_cbs) if (c.ev == "event") ids.push_back(c.id);
        if (ids.empty()) continue;
        lua_newtable(L); int t = lua_gettop(L);
        lua_pushstring(L, m.name.c_str()); lua_setfield(L, t, "event");
        for (auto& kv : m.kv) { lua_pushstring(L, kv.second.c_str()); lua_setfield(L, t, kv.first.c_str()); }
        for (int id : ids) {
            int ref = CbRef(id); if (ref == LUA_NOREF) continue;
            lua_rawgeti(L, LUA_REGISTRYINDEX, ref); lua_pushvalue(L, t); std::string err;
            if (!LuaPCall(1, 2000000, &err)) { g_luaErrors++; EmitMsg("error", "callback 'event' removed: " + err); CbRemove(id); }
        }
        lua_pop(L, 1);
    }
}
