// svall.inc — generic Lua bindings for EVERY native Valve registers for VScript in server.dll (373 entries, 22 classes).
// The table (svall_table.inc) is GENERATED from IDA: native RVA, calling convention, arg/return types, instance kind.
// Lua: sv.<Class>.<Function>(self?, args...)   e.g. sv.CBaseEntity.GetHealth(i), sv.CDirector.ForceNextStage(), sv.CNetPropManager.GetPropFloat(i, "m_flFoo")
//   - entity/pointer classes: first Lua argument is `self` (entity index, or a raw pointer returned by another sv call).
//   - 'handle' arguments accept an entity index, an entity pointer, another object pointer, or nil; entities are converted to VScript handles automatically.
//     'handle' returns come back as an entity INDEX, or a C++ pointer for nav areas / ladders, or the raw script handle if nothing matches.
//   - vector / qangle arguments take 3 consecutive numbers; vector returns give 3 numbers.
// Same gate as entsv.inc (server.dll build 0x982000/0x6AFCCCA0). Same threading rule: Lua = game thread only. Every call is SEH-guarded,
// but wrong argument types can still corrupt the game: these are raw native calls, UNTESTED LIVE. Host-only (-insecure listen server).
// Included after entsv.inc (needs SvInit/SvEntByIndex/g_svBase) and before luahost.inc's LuaInit.
#include "svall_table.inc"

static uptr SvPtrArg(lua_State* s, int i) {
    if (lua_isnoneornil(s, i)) return 0;
    lua_Integer v = luaL_checkinteger(s, i);
    if (v > 0 && v < 4096) return (uptr)SvEntByIndex((int)v);
    return (uptr)(uint32_t)v;
}
// Raw call. esp is saved and restored around the call, so a wrong stack-arg count can no longer corrupt the stack (mode kept for the table). thisp goes in ECX (ignored by non-thiscall).
static bool SvRawCall(void* fn, int mode, uint32_t thisp, const uint32_t* a, int n, int wantF, uint32_t* oeax, float* ost0) {
    uint32_t r = 0; float f = 0.f; bool ok = true;
    __try {
        __asm {
            push esi
            push edi
            mov edi, esp
            mov esi, a
            mov ecx, n
            lea esi, [esi + ecx * 4]
        L1: test ecx, ecx
            jz L2
            sub esi, 4
            push dword ptr[esi]
            dec ecx
            jmp L1
        L2: mov ecx, thisp
            mov eax, fn
            call eax
            mov esp, edi
            mov r, eax
            cmp wantF, 0
            je L4
            fstp dword ptr f
        L4: pop edi
            pop esi
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    *oeax = r; *ost0 = f; return ok;
}
static bool SvReadCStr(uptr p, std::string& out) {
    out.clear(); if (!p) return false;
    for (int i = 0; i < 4096; i++) { char c; if (!Rd(p + i, c)) return false; if (!c) return true; out += c; }
    return true;
}

// ---- VScript handle (HSCRIPT) <-> C++ object conversion. Found in IDA (server.dll 0x982000/0x6AFCCCA0), confirmed by the 2026-12-29 live self test:
//   every native with a `handle` parameter/return works on script INSTANCE handles, not raw pointers. The server itself converts with
//     vm = *(server+0x834630);  obj = vm->vfn[26](vm, hscript, <ScriptClassDesc getter>(0))   (CSquirrelVM::GetInstanceValue)
//     hscript = CBaseEntity::GetScriptInstance(entity)                                          (thiscall, RVA 0x548A0, creates it on demand)
//   ScriptClassDesc getters: CBaseEntity 0x6C3C0, TerrorNavArea 0x2F3780, CNavLadder 0x49F050, Decider 0x2C4A90, AI_Response 0x2C4BF0.
static uptr SvCallEax(uptr rva, int mode, uptr thisp, const uint32_t* a, int n) {
    uint32_t eax = 0; float f = 0; if (!g_svBase) return 0;
    return SvRawCall((void*)(g_svBase + rva), mode, (uint32_t)thisp, a, n, 0, &eax, &f) ? (uptr)eax : 0;
}
static int SvEntIdx(uptr p) { int ei = -1; if (!p || !g_svEntIndex) return -1; __try { ei = g_svEntIndex((void*)p); } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; } return ei; }
static bool SvIsEntityPtr(uptr p) { int ei = SvEntIdx(p); return ei >= 0 && ei < 4096 && (uptr)SvEntByIndex(ei) == p; }   // 0 = the world entity
static uptr SvEntToHScript(uptr ent) { return ent ? SvCallEax(0x548A0, 1, ent, nullptr, 0) : 0; }
static uptr SvHScriptToObj(uptr hs, uptr descRva) {
    uptr vm = 0; if (!hs || !g_svBase || !Rd(g_svBase + 0x834630, vm) || !vm) return 0;
    uptr desc = SvCallEax(descRva, 2, 0, nullptr, 0); if (!desc) return 0;
    uptr vt = 0, fn = 0; if (!Rd(vm, vt) || !vt || !Rd(vt + 4 * 26, fn) || !fn) return 0;
    uint32_t a[2] = { (uint32_t)hs, (uint32_t)desc }; uint32_t eax = 0; float f = 0;
    return SvRawCall((void*)fn, 1, (uint32_t)vm, a, 2, 0, &eax, &f) ? (uptr)eax : 0;
}
static uptr SvClassDesc(const char* cls) {
    if (!strcmp(cls, "TerrorNavArea")) return 0x2F3780; if (!strcmp(cls, "CNavLadder")) return 0x49F050;
    if (!strcmp(cls, "Decider")) return 0x2C4A90; if (!strcmp(cls, "AI_Response")) return 0x2C4BF0; return 0x6C3C0;
}
static int L_svall_call(lua_State* s) {
    const SvFnDesc& d = g_svTable[(int)lua_tointeger(s, lua_upvalueindex(1))];
    if (!g_svInited) SvInit();
    if (!g_svBase) { lua_pushnil(s); lua_pushstring(s, "server.dll not ready (not hosting, or build differs)"); return 2; }
    if (d.flags & 128) { lua_pushnil(s); lua_pushstring(s, "refused: this native fills a VScript table object, which cannot be built from Lua; passing anything else corrupts memory. Use the Lua helpers instead: nav.all_areas / nav.adjacent / nav.in_radius / nav.with_attributes / nav.ladders"); return 2; }
    if (d.flags & 1) { lua_pushnil(s); lua_pushstring(s, "unsupported: signature could not be derived reliably (see docs)"); return 2; }
    int ai = 1; uptr self = 0;
    if (d.kind == 4) {   // TerrorNavArea / CNavLadder / Decider / AI_Response: `self` is the script handle returned by another native
        self = SvPtrArg(s, ai++); uptr o = self >= 4096 ? SvHScriptToObj(self, SvClassDesc(d.cls)) : 0;
        if (!o) { lua_pushnil(s); lua_pushstring(s, "self is not a valid script handle for this class"); return 2; }
        self = o;
    } else if (d.kind == 0) { self = SvPtrArg(s, ai++); if (!self) { lua_pushnil(s); lua_pushstring(s, "self not found"); return 2; }
        if (d.kind == 0 && self >= 4096 && !SvIsEntityPtr(self)) { uptr o = SvHScriptToObj(self, 0x6C3C0); if (o) self = o; } }   // a server-only entity comes back as its script handle
    else if (d.kind == 1) { uptr p = 0; if (!Rd(g_svBase + 0x83B1B8, p) || !p) { lua_pushnil(s); lua_pushstring(s, "Director not ready (load a map)"); return 2; } self = p; }
    else if (d.kind == 2) { uptr p = 0; if (!Rd(g_svBase + 0x875590, p) || !p) { lua_pushnil(s); lua_pushstring(s, "NavMesh not ready (load a map)"); return 2; } self = p; }
    else if (d.kind == 3) self = g_svBase + d.srv;
    uint32_t st[40]; int n = 0; float vbuf[8][3]; int nv = 0; float outv[3] = {};
    if (d.flags & 4) st[n++] = (uint32_t)self;
    float outv4[4] = {}; uint32_t varOut[4] = {}; uint32_t handleOut = 0;
    if (d.flags & 8) st[n++] = (uint32_t)(uptr)outv;
    if (d.flags & 32) st[n++] = (uint32_t)(uptr)varOut;     // hidden ScriptVariant_t return (16 bytes: value @0, type int16 @8)
    if (d.flags & 64) st[n++] = (uint32_t)(uptr)&handleOut; // hidden handle return
    for (int k = 0; k < d.nargs; k++, ai++) {
        switch (d.args[k]) {
        case 5: st[n++] = (uint32_t)(int)luaL_checkinteger(s, ai); break;
        case 6: st[n++] = lua_toboolean(s, ai) ? 1u : 0u; break;
        case 1: { float f = (float)luaL_checknumber(s, ai); uint32_t b; memcpy(&b, &f, 4); st[n++] = b; break; }
        case 31: st[n++] = (uint32_t)(uptr)luaL_checkstring(s, ai); break;
        case 32: { uptr p = SvPtrArg(s, ai); st[n++] = (uint32_t)((p && SvIsEntityPtr(p)) ? SvEntToHScript(p) : p); break; }
        case 3: case 40: {
            float v[3] = { (float)luaL_checknumber(s, ai), (float)luaL_checknumber(s, ai + 1), (float)luaL_checknumber(s, ai + 2) }; ai += 2;
            for (float f : v) if (!std::isfinite(f)) return luaL_error(s, "vector components must be finite");
            if (d.flags & 2) { for (float f : v) { uint32_t b; memcpy(&b, &f, 4); st[n++] = b; } }
            else { memcpy(vbuf[nv], v, 12); st[n++] = (uint32_t)(uptr)vbuf[nv]; nv++; }
            break; }
        case 33: {   // ScriptVariant_t by value (4 dwords): number (int/float), boolean or string
            uint32_t val = 0; uint16_t ty = 0;
            if (lua_type(s, ai) == LUA_TSTRING) { val = (uint32_t)(uptr)lua_tostring(s, ai); ty = 31; }
            else if (lua_type(s, ai) == LUA_TBOOLEAN) { val = lua_toboolean(s, ai) ? 1u : 0u; ty = 6; }
            else if (lua_isinteger(s, ai)) { val = (uint32_t)(int)lua_tointeger(s, ai); ty = 5; }
            else { float f = (float)luaL_checknumber(s, ai); memcpy(&val, &f, 4); ty = 1; }
            st[n++] = val; st[n++] = 0; st[n++] = (uint32_t)ty; st[n++] = 0; break; }
        default: return luaL_error(s, "unsupported argument type %d", d.args[k]);
        }
    }
    uint32_t eax = 0; float f0 = 0; bool wantF = d.ret == 1;
    bool ok = SvRawCall((void*)(g_svBase + d.rva), d.mode, (uint32_t)self, st, n, wantF ? 1 : 0, &eax, &f0);
    if (!ok) { lua_pushnil(s); lua_pushstring(s, "native call raised an exception"); return 2; }
    if (d.flags & 16) {   // native returned a pointer to an internal Vector/QAngle: copy 3 floats out of it
        float v[3]; if (!eax || !Rd((uptr)eax, v) || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) { lua_pushnil(s); return 1; }
        for (int k = 0; k < 3; k++) lua_pushnumber(s, v[k]); return 3;
    }
    if (d.flags & 32) {   // ScriptVariant_t out buffer
        unsigned ty = (varOut[2] & 0xFFFF);
        if (ty == 1) { float f; memcpy(&f, &varOut[0], 4); lua_pushnumber(s, f); }
        else if (ty == 5) lua_pushinteger(s, (int)varOut[0]);
        else if (ty == 6) lua_pushboolean(s, varOut[0] != 0);
        else if (ty == 31) { std::string t; if (SvReadCStr((uptr)varOut[0], t)) lua_pushlstring(s, t.data(), t.size()); else lua_pushnil(s); }
        else lua_pushnil(s);
        return 1;
    }
    if (d.flags & 64) { if (handleOut) lua_pushinteger(s, (lua_Integer)handleOut); else lua_pushnil(s); return 1; }
    switch (d.ret) {
    case 0: lua_pushboolean(s, 1); return 1;
    case 6: lua_pushboolean(s, (eax & 0xFF) != 0); return 1;
    case 1: lua_pushnumber(s, f0); return 1;
    case 3: case 40: for (int k = 0; k < 3; k++) lua_pushnumber(s, std::isfinite(outv[k]) ? outv[k] : 0.0); return 3;
    case 31: { std::string t; if (SvReadCStr(eax, t)) lua_pushlstring(s, t.data(), t.size()); else lua_pushnil(s); return 1; }
    case 32: {
        if (!eax) { lua_pushnil(s); return 1; }
        uptr obj = SvHScriptToObj(eax, 0x6C3C0);                       // entity? -> its index
        if (obj) { int ei = SvEntIdx(obj);
            if (ei > 0 && ei < 4096) lua_pushinteger(s, ei);              // networked entity: its index
            else if (ei == 0 && (uptr)SvEntByIndex(0) == obj) lua_pushinteger(s, (lua_Integer)obj);   // the world entity: pointer (SvIsEntityPtr knows it)
            else lua_pushinteger(s, (lua_Integer)eax);                     // server-only entity (entindex() is 0 or invalid, e.g. sky_camera): keep the script handle; it is accepted back as an argument and as `self`
            return 1; }
        // not an entity: nav areas, ladders, responses... stay as their script handle. That is what the engine passes between natives (IsConnected(area), NavAreaTravelDistance(a, b), ...)
        lua_pushinteger(s, (lua_Integer)eax); return 1; }
    default: lua_pushinteger(s, (int)eax); return 1;
    }
}
static int L_svall_index(lua_State* s) {   // sv.index(ptr) -> entity index | nil  (CBaseEntity::entindex on the pointer)
    uptr p = (uptr)(uint32_t)luaL_checkinteger(s, 1); if (!g_svInited) SvInit(); if (!g_svBase || !p) { lua_pushnil(s); return 1; }
    int ei = -1; bool ok = true; __try { ei = g_svEntIndex((void*)p); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    if (ok && ei > 0 && ei < 4096) lua_pushinteger(s, ei); else lua_pushnil(s); return 1;
}
static int L_svall_object(lua_State* s) {   // sv.object(handle[, class = "CBaseEntity"]) -> C++ pointer | nil   (diagnostics: lets a script read the object with GetHealth(ptr - 0xEC))
    uptr h = (uptr)(uint32_t)luaL_checkinteger(s, 1); const char* c = luaL_optstring(s, 2, "CBaseEntity"); if (!g_svInited) SvInit();
    uptr o = h >= 4096 ? SvHScriptToObj(h, SvClassDesc(c)) : 0; if (o) lua_pushinteger(s, (lua_Integer)o); else lua_pushnil(s); return 1;
}
static int L_svall_ptr(lua_State* s) { void* e = SvEntByIndex((int)luaL_checkinteger(s, 1)); if (e) lua_pushinteger(s, (lua_Integer)(uptr)e); else lua_pushnil(s); return 1; }
static int L_svall_list(lua_State* s) {   // sv.list() -> array of "Class.Function" strings, supported ones only
    lua_newtable(s); int k = 1; for (int i = 0; i < g_svTableN; i++) if (!(g_svTable[i].flags & 1)) { std::string t = std::string(g_svTable[i].cls) + "." + g_svTable[i].name; lua_pushstring(s, t.c_str()); lua_rawseti(s, -2, k++); } return 1;
}

// get/set by property NAME. Same call path as the generic sv.CNetPropManager.* natives (which the live test confirmed): the script-handle conversion
// plus ECX = the CNetPropManager object (server+0x7A1014), exactly what the engine's own binding passes. A direct C++ call left ECX undefined.
static int SvNetPropCall(int idx, const char* name, int rvaNative, bool hasValue, int value, uint32_t* eax) {
    if (!g_svInited) SvInit(); void* e = SvEntByIndex(idx); if (!e || !g_svBase) return 0;
    uptr hs = SvEntToHScript((uptr)e); if (!hs) return 0;
    uint32_t a[3] = { (uint32_t)hs, (uint32_t)(uptr)name, (uint32_t)value }; float f = 0;
    return SvRawCall((void*)(g_svBase + rvaNative), 1, (uint32_t)(g_svBase + 0x7A1014), a, hasValue ? 3 : 2, 0, eax, &f) ? 1 : 0;
}
static int L_sv_get_prop_int2(lua_State* s) {
    int idx = (int)luaL_checkinteger(s, 1); const char* name = luaL_checkstring(s, 2); uint32_t eax = 0;
    if (!SvNetPropCall(idx, name, 0x12A380, false, 0, &eax) || (int)eax == -1) { lua_pushnil(s); return 1; }   // -1 = "not found" (also a legal value for a few props)
    lua_pushinteger(s, (int)eax); return 1;
}
static int L_sv_set_prop_int2(lua_State* s) {
    int idx = (int)luaL_checkinteger(s, 1); const char* name = luaL_checkstring(s, 2); int value = (int)luaL_checkinteger(s, 3); uint32_t eax = 0;
    lua_pushboolean(s, SvNetPropCall(idx, name, 0x12A3A0, true, value, &eax)); return 1;
}

// Pure-Lua helpers that replace the natives which fill VScript tables (denied, see flags 128): they walk the navigation mesh with the natives that do work.
static const char* kNavPrelude = R"LUA(
nav = nav or {}
local M, A, L = sv.CNavMesh, sv.TerrorNavArea, sv.CNavLadder
-- nav.adjacent(area[, dir]) -> list of neighbour handles (all four directions, or only `dir` 0..3)
function nav.adjacent(area, dir)
  local out = {}
  for d = (dir or 0), (dir or 3) do
    for i = 0, (A.GetAdjacentCount(area, d) or 0) - 1 do local a = A.GetAdjacentArea(area, d, i); if a then out[#out + 1] = a end end
  end
  return out
end
-- nav.walk(start, visit[, limit]) -> number visited. Breadth-first over adjacency; visit(area) returns false to not expand that area's neighbours.
function nav.walk(start, visit, limit)
  limit = limit or 100000
  local seen, queue, head, n = { [start] = true }, { start }, 1, 0
  while head <= #queue and n < limit do
    local a = queue[head]; head = head + 1; n = n + 1
    if visit(a) ~= false then
      for _, b in ipairs(nav.adjacent(a)) do if not seen[b] then seen[b] = true; queue[#queue + 1] = b end end
    end
  end
  return n
end
-- nav.all_areas([start[, limit]]) -> list of handles reachable by adjacency from `start` (default: the area under the local player)
function nav.all_areas(start, limit)
  if not start then local x, y, z = sv.CBaseEntity.GetOrigin(game.local_index()); start = M.GetNearestNavArea(x, y, z, 600.0, false, false) end
  local out = {}; if not start then return out end
  nav.walk(start, function(a) out[#out + 1] = a end, limit); return out
end
-- nav.in_radius(x, y, z, radius[, limit[, fast]]) -> list of areas whose closest point lies within `radius` of the point.
-- Exact by default: it walks every area reachable from the nearest one and keeps those inside the radius. With fast = true it stops exploring 400 units
-- past the radius, which is quicker but misses areas that can only be reached by a longer way round.
function nav.in_radius(x, y, z, r, limit, fast)
  local start = M.GetNearestNavArea(x, y, z, r + 300.0, false, false); local out = {}; if not start then return out end
  local r2, far2 = r * r, (r + 400) * (r + 400)
  nav.walk(start, function(a)
    local d2 = A.GetDistanceSquaredToPoint(a, x, y, z)
    if d2 <= r2 then out[#out + 1] = a end
    if fast then return d2 <= far2 end
  end, limit)
  return out
end
-- nav.with_attributes(mask[, start[, limit]]) -> areas that have any of the attribute bits
function nav.with_attributes(mask, start, limit)
  local out = {}
  for _, a in ipairs(nav.all_areas(start, limit)) do if (A.GetAttributes(a) & mask) ~= 0 then out[#out + 1] = a end end
  return out
end
-- nav.ladders() -> list of ladder handles (ids are small; scans 1..2047)
function nav.ladders()
  local out, want = {}, M.GetLadderCount() or 0
  for id = 1, 2047 do if #out >= want then break end local l = M.GetLadderByID(id); if l then out[#out + 1] = l end end
  return out
end
)LUA";
// Adds sv.<Class>.<Function> closures into the existing global `sv` table (created by Reg(L,"sv",...)). Call after Reg.
static void SvAllRegister(lua_State* s) {
    lua_getglobal(s, "sv"); if (!lua_istable(s, -1)) { lua_pop(s, 1); return; }
    lua_pushcfunction(s, L_svall_index); lua_setfield(s, -2, "index"); lua_pushcfunction(s, L_svall_ptr); lua_setfield(s, -2, "ptr"); lua_pushcfunction(s, L_svall_list); lua_setfield(s, -2, "list"); lua_pushcfunction(s, L_svall_object); lua_setfield(s, -2, "object");
    lua_pushcfunction(s, L_sv_get_prop_int2); lua_setfield(s, -2, "get_prop_int"); lua_pushcfunction(s, L_sv_set_prop_int2); lua_setfield(s, -2, "set_prop_int");   // override the raw-pointer versions of entsv.inc
    for (int i = 0; i < g_svTableN; i++) {
        const SvFnDesc& d = g_svTable[i];
        lua_getfield(s, -1, d.cls);
        if (!lua_istable(s, -1)) { lua_pop(s, 1); lua_newtable(s); lua_pushvalue(s, -1); lua_setfield(s, -3, d.cls); }
        lua_pushinteger(s, i); lua_pushcclosure(s, L_svall_call, 1); lua_setfield(s, -2, d.name);
        lua_pop(s, 1);
    }
    lua_pop(s, 1);
    if (luaL_dostring(s, kNavPrelude) != LUA_OK) { Log("nav prelude failed: %s", lua_tostring(s, -1)); lua_pop(s, 1); }
}
