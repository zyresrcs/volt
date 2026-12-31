// entsv.inc — direct server-side entity actions, by calling CBaseEntity's OWN native methods (not raw memory
// writes). Resolved against server.dll build 0x982000/0x6AFCCCA0, the same build speed.inc already targets.
//
// Where these addresses came from: server.dll (retail) still ships Valve's VScript registration tables with
// plain-text class/method names and real function pointers (see Volt/docs/L4D2-references.md, "server.dll
// VScript registration tables"). That gave:
//   - CBaseEntity::SetHealth        RVA 0x5AB60   __thiscall(this, int newHealth)
//   - CBaseEntity::SetOrigin        RVA 0x521B0   __thiscall(this, const Vector*)   (calls the real virtual
//                                                  teleport at vtable slot 118, not a raw position write)
//   - CBaseEntity::SetAbsVelocity   RVA 0x5E570   __thiscall(this, const Vector*)
//   - CBaseEntity::Kill             RVA 0x5A170   __thiscall(this)
//   - CBaseEntity::entindex         RVA 0x253A0   __thiscall(this) -> int
//   - CGlobalEntityList::NextEnt    RVA 0xB4340   __thiscall(gEntList, prevEnt) -> next entity or null
//   - gEntList (the global list)    RVA 0x7E0760  (used AS the thiscall receiver for NextEnt, not dereferenced)
//   - CNetPropManager::GetPropInt   RVA 0x12A380  __stdcall(entity, const char* propName) -> int
//   - CNetPropManager::SetPropInt   RVA 0x12A3A0  __stdcall(entity, const char* propName, int value) -> int
//     These are Valve's OWN generic get/set-by-property-name primitives (see "server.dll VScript registration
//     tables" in Volt/docs/L4D2-references.md) — read/write ANY networked int property by name, no offset
//     hunting needed. sv.set_prop_int/get_prop_int below expose these directly.
//
// IMPORTANT: these addresses and signatures were read from IDA pseudocode of the server.dll sitting in
// L4D2Lua/work/, not verified against a running game. The build-identity check below (same gate speed.inc
// uses) stops any of this from running against a server.dll it wasn't checked on, but a wrong *signature*
// (wrong arg count/type) on the right build would still misbehave. Verify with the probe / live log before
// relying on this for anything you can't afford to get wrong.
//
// Only touches server.dll, so only does anything when you are also the server (listen server / -insecure
// self-hosted), matching this project's existing scope.
//
// Included BEFORE luahost.inc (see menu.cpp) so its L_sv_* functions exist when luahost.inc's LuaInit()
// registers them. Lua headers are included here directly (they have their own include guards) instead of
// relying on luahost.inc's include order.
#include "lua.h"
#include "lauxlib.h"
static int SvCheckIdx(lua_State* s, int a) { return (int)luaL_checkinteger(s, a); }

typedef int(__thiscall* SvSetHealth_t)(void*, int);
typedef int(__thiscall* SvSetOrigin_t)(void*, const float*);
typedef void(__thiscall* SvSetVel_t)(void*, const float*);
typedef void(__thiscall* SvKill_t)(void*);
typedef int(__thiscall* SvEntIndex_t)(void*);
typedef void* (__thiscall* SvNextEnt_t)(void*, void*);
typedef int(__stdcall* SvGetPropInt_t)(void*, const char*);
typedef int(__stdcall* SvSetPropInt_t)(void*, const char*, int);

static std::atomic<bool> g_svInited{ false };
static uptr g_svBase;
static void* g_svEntList;
static SvSetHealth_t g_svSetHealth; static SvSetOrigin_t g_svSetOrigin; static SvSetVel_t g_svSetVel;
static SvKill_t g_svKill; static SvEntIndex_t g_svEntIndex; static SvNextEnt_t g_svNextEnt;
static SvGetPropInt_t g_svGetPropInt; static SvSetPropInt_t g_svSetPropInt;

static void SvInit() {
    if (g_svInited.exchange(true)) return;
    HMODULE h = GetModuleHandleA("server.dll"); if (!h) { Log("entsv: server.dll not loaded"); return; }
    rz::Image im; if (!InitImage(im, h)) { Log("entsv: could not parse server.dll image"); return; }
    if (!(im.Build() == rz::BuildId{ 0x982000, 0x6AFCCCA0 })) { Log("entsv: server.dll build differs from the one analysed (size=%#x ts=%#x); server entity actions disabled", im.sizeOfImage, im.timestamp); return; }
    uptr base = (uptr)h; g_svBase = base;
    g_svEntList   = (void*)(base + 0x7E0760);
    g_svNextEnt   = (SvNextEnt_t)(base + 0xB4340);
    g_svEntIndex  = (SvEntIndex_t)(base + 0x253A0);
    g_svSetHealth = (SvSetHealth_t)(base + 0x5AB60);
    g_svSetOrigin = (SvSetOrigin_t)(base + 0x521B0);
    g_svSetVel    = (SvSetVel_t)(base + 0x5E570);
    g_svKill      = (SvKill_t)(base + 0x5A170);
    g_svGetPropInt = (SvGetPropInt_t)(base + 0x12A380);
    g_svSetPropInt = (SvSetPropInt_t)(base + 0x12A3A0);
    Log("entsv: server.dll resolved at base %p (build verified %#x/%#x)", (void*)base, im.sizeOfImage, im.timestamp);
}

// Walks the live entity list (bounded) looking for entindex() == idx. O(n), but the list is at most ~2048
// entries and this only runs from Lua on the game thread (see luahost.inc's threading note).
static void* SvEntByIndex(int idx) {
    if (!g_svInited) SvInit();
    if (!g_svBase || idx < 0 || idx > 2048) return nullptr;   // index 0 is the world entity (needed so CEntities.First()/Next() chains convert correctly)
    void* e = nullptr;
    for (int guard = 0; guard < 2100; guard++) {
        __try { e = g_svNextEnt(g_svEntList, e); } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
        if (!e) break;
        int ei = -1; __try { ei = g_svEntIndex(e); } __except (EXCEPTION_EXECUTE_HANDLER) { continue; }
        if (ei == idx) return e;
    }
    return nullptr;
}

static int L_sv_ready(lua_State* s) { if (!g_svInited) SvInit(); lua_pushboolean(s, g_svBase != 0); return 1; }
static int L_sv_set_health(lua_State* s) {
    int idx = SvCheckIdx(s, 1); long hp = (long)luaL_checkinteger(s, 2);
    if (hp < 0 || hp > 8000) return luaL_error(s, "health must be within 0..8000");
    void* e = SvEntByIndex(idx); if (!e) { lua_pushboolean(s, 0); return 1; }
    bool ok = true; __try { g_svSetHealth(e, (int)hp); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
static int L_sv_teleport(lua_State* s) {
    int idx = SvCheckIdx(s, 1);
    float v[3] = { (float)luaL_checknumber(s, 2), (float)luaL_checknumber(s, 3), (float)luaL_checknumber(s, 4) };
    for (float f : v) if (!std::isfinite(f)) return luaL_error(s, "coordinates must be finite");
    void* e = SvEntByIndex(idx); if (!e) { lua_pushboolean(s, 0); return 1; }
    bool ok = true; __try { g_svSetOrigin(e, v); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
static int L_sv_set_velocity(lua_State* s) {
    int idx = SvCheckIdx(s, 1);
    float v[3] = { (float)luaL_checknumber(s, 2), (float)luaL_checknumber(s, 3), (float)luaL_checknumber(s, 4) };
    for (float f : v) if (!std::isfinite(f) || fabsf(f) > 8000.f) return luaL_error(s, "velocity components must be finite and within +-8000");
    void* e = SvEntByIndex(idx); if (!e) { lua_pushboolean(s, 0); return 1; }
    bool ok = true; __try { g_svSetVel(e, v); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
static int L_sv_kill(lua_State* s) {
    int idx = SvCheckIdx(s, 1);
    void* e = SvEntByIndex(idx); if (!e) { lua_pushboolean(s, 0); return 1; }
    bool ok = true; __try { g_svKill(e); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
// Generic read/write by networked property NAME (CNetPropManager — see the header comment). Works for any
// int-sized prop on any entity, e.g. "m_fFlags", "m_iHealth", "m_iClip1" — not just the fixed ones above.
// CAVEAT: GetPropInt returns -1 both on failure (prop not found) AND as a legitimate value for some props
// (e.g. an invalid EHANDLE like m_hGroundEntity when nothing is there) — get_prop_int below can't tell these
// apart and treats -1 as "not found" (nil). Fine for most int props (health, flags, flags, clip sizes...),
// just don't rely on it for a prop where -1 is itself meaningful.
static int L_sv_get_prop_int(lua_State* s) {
    int idx = SvCheckIdx(s, 1); const char* name = luaL_checkstring(s, 2);
    void* e = SvEntByIndex(idx); if (!e || !g_svGetPropInt) { lua_pushnil(s); return 1; }
    int v = 0; bool ok = true; __try { v = g_svGetPropInt(e, name); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    if (!ok || v == -1) { lua_pushnil(s); return 1; }   // -1 is CNetPropManager's own "not found" return
    lua_pushinteger(s, v); return 1;
}
static int L_sv_set_prop_int(lua_State* s) {
    int idx = SvCheckIdx(s, 1); const char* name = luaL_checkstring(s, 2); int value = (int)luaL_checkinteger(s, 3);
    void* e = SvEntByIndex(idx); if (!e || !g_svSetPropInt) { lua_pushboolean(s, 0); return 1; }
    bool ok = true; __try { g_svSetPropInt(e, name, value); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    lua_pushboolean(s, ok); return 1;
}
