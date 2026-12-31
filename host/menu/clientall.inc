#include <algorithm>
// clientall.inc — more CLIENT-side Lua bindings (client.dll / engine.dll), all verified against the analysed builds in IDA:
//   engine.*   thin wrappers over VEngineClient013 slots (client IVEngineClient, same object as g_eng)
//   cmd.client ClientCmd (slot 7)
//   netvar.*   enumerate EVERY client class / RecvTable property at runtime (netvar.classes/props/dump)
//   ent.get / ent.set   read / write ANY networked property of an entity by NAME (local client copy only)
//   cvar.info / cvar.get_string   metadata + string value of a ConVar (layout verified like cvar.get)
// Threading: Lua = game thread only (same rule as luahost.inc). Nothing here runs from another thread.
// A remote server you don't host still owns the real game state: ent.set only changes the local client copy.
// Included after luahost.inc's helpers (needs EntOf, Rd, RdStr, VT, g_eng, g_hl, g_hlvt, EngIn, CvarObj, EmitMsg).
typedef void* (__thiscall* EngP1_t)(void*, int);
typedef int   (__thiscall* EngI1_t)(void*, int);
typedef int   (__thiscall* EngPI_t)(void*, int, void*);
typedef int   (__thiscall* EngCS_t)(void*, const char*);
typedef const char* (__thiscall* EngSv_t)(void*);
typedef float (__thiscall* EngF_t)(void*);
typedef const char* (__thiscall* EngKB_t)(void*, const char*);

static bool CStr(uptr p, std::string& out) {
    out.clear(); if (!p) return false;
    for (int i = 0; i < 2048; i++) { char c; if (!Rd(p + i, c)) return false; if (!c) return true; out += c; }
    return true;
}
// ---- engine.* (VEngineClient013 vtable slots; slot numbers confirmed in IDA, see docs/ARCHITECTURE.md) ----
static int L_eng_time(lua_State* s) { float t = 0; __try { t = ((EngF_t)VT(g_eng)[14])(g_eng); } __except (EXCEPTION_EXECUTE_HANDLER) { lua_pushnil(s); return 1; } lua_pushnumber(s, t); return 1; }
// slot 8: bool GetPlayerInfo(int ent_index(1-based), player_info_s* out[144]); name = char[32] @+8, userID = int @+40, friendsName = char[32] @+84
static int L_eng_playerinfo(lua_State* s) {
    int i = (int)luaL_checkinteger(s, 1); if (!EngIn() || i < 1 || i > 128) { lua_pushnil(s); return 1; }
    unsigned char buf[144] = {}; int ok = 0;
    __try { ok = ((EngPI_t)VT(g_eng)[8])(g_eng, i, buf) & 0xFF; } __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
    if (!ok) { lua_pushnil(s); return 1; }
    buf[8 + 31] = 0; buf[84 + 31] = 0; lua_pushstring(s, (const char*)buf + 8); lua_pushinteger(s, *(int*)(buf + 40)); lua_pushstring(s, (const char*)buf + 84); return 3;
}
static int L_eng_userid2idx(lua_State* s) { int u = (int)luaL_checkinteger(s, 1); int r = 0; if (!EngIn()) { lua_pushnil(s); return 1; }
    __try { r = ((EngI1_t)VT(g_eng)[9])(g_eng, u); } __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; } if (r > 0) lua_pushinteger(s, r); else lua_pushnil(s); return 1; }
static const char* EngStrCall(int slot, const char* arg, bool hasArg) {   // POD-only so __try is legal
    const char* p = nullptr;
    __try { p = hasArg ? ((EngKB_t)VT(g_eng)[slot])(g_eng, arg) : ((EngSv_t)VT(g_eng)[slot])(g_eng); } __except (EXCEPTION_EXECUTE_HANDLER) { p = nullptr; }
    return p;
}
static int PushEngStr(lua_State* s, const char* p) { std::string t; if (CStr((uptr)p, t) && !t.empty()) lua_pushstring(s, t.c_str()); else lua_pushnil(s); return 1; }
static int L_eng_level(lua_State* s) { return PushEngStr(s, EngStrCall(52, nullptr, false)); }
static int L_eng_level_short(lua_State* s) { return PushEngStr(s, EngStrCall(53, nullptr, false)); }
static int L_eng_keyfor(lua_State* s) { return PushEngStr(s, EngStrCall(22, luaL_checkstring(s, 1), true)); }
// slot 7: ClientCmd(const char*) — runs a console command locally, one plain command per call (same rules as cmd.server)
static int L_cmd_client(lua_State* s) {
    size_t n; const char* c = luaL_checklstring(s, 1, &n);
    if (n == 0 || n > 200) return luaL_error(s, "command must be 1..200 characters");
    for (size_t i = 0; i < n; i++) if (c[i] == ';' || c[i] == '\n' || c[i] == '\r' || (unsigned char)c[i] < 0x20) return luaL_error(s, "one plain command per call (no ';' or newlines)");
    bool ok = true; __try { ((EngCS_t)VT(g_eng)[7])(g_eng, c); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    Log("cmd.client: %s", c); lua_pushboolean(s, ok); return 1;
}
// cmd.set_name(name): `setinfo name "<name>"` with the characters L4D2 name tricks need and cmd.client refuses: carriage return (13, stacks the name
// vertically / pushes the name-change notice) and the chat colour bytes 1..7. Refused: quote, semicolon, line feed, NUL, over 31 bytes.
static int L_cmd_set_name(lua_State* s) {
    size_t n; const char* c = luaL_checklstring(s, 1, &n);
    if (n == 0 || n > 120) return luaL_error(s, "name must be 1..120 bytes");
    for (size_t i = 0; i < n; i++) { unsigned char ch = (unsigned char)c[i]; if (ch == '"' || ch == ';' || ch == '\n' || ch == 0 || false) return luaL_error(s, "name has a character that would break the command"); }
    char full[160]; memcpy(full, "setinfo name \"", 14); memcpy(full + 14, c, n); full[14 + n] = '"'; full[15 + n] = 0;
    bool ok = true; __try { ((EngCS_t)VT(g_eng)[7])(g_eng, full); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    Log("cmd.set_name: %zu bytes", n); lua_pushboolean(s, ok); return 1;
}
// ---- name requests from the menu (render thread -> game thread) ----
// The menu is drawn on the render thread but ClientCmd must run on the game thread: the menu queues the new name here and LuaTick (game thread) sends it.
static std::mutex g_nrMx; static std::string g_nrName, g_nrOriginal; static bool g_nrPending = false, g_nrRestore = false;
static void NameRequest(const std::string& n, bool restore = false) { std::lock_guard<std::mutex> l(g_nrMx); g_nrName = n; g_nrRestore = restore; g_nrPending = true; }
static bool ReadMyName(char* out) {   // POD only: the local player's current name from GetPlayerInfo
    unsigned char buf[144] = {}; bool ok = false;
    __try { int me = ((I_t)VT(g_eng)[12])(g_eng); ok = (((EngPI_t)VT(g_eng)[8])(g_eng, me, buf) & 0xFF) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    if (!ok) return false; buf[8 + 31] = 0; memcpy(out, buf + 8, 32); out[32] = 0; return true;
}
static bool ReadSteamName(char* out, size_t cap) {   // POD only: the Steam persona name = the name the game uses by default (steam_api.dll flat API, loaded by the game)
    HMODULE h = GetModuleHandleA("steam_api.dll"); if (!h) return false;
    typedef void* (__cdecl* Friends_t)(); typedef const char* (__cdecl* Persona_t)(void*);
    Friends_t f = (Friends_t)GetProcAddress(h, "SteamAPI_SteamFriends_v017"); Persona_t g = (Persona_t)GetProcAddress(h, "SteamAPI_ISteamFriends_GetPersonaName"); if (!f || !g) return false;
    bool ok = false; __try { void* fr = f(); const char* nm = fr ? g(fr) : nullptr; if (nm && *nm) { strncpy_s(out, cap, nm, _TRUNCATE); ok = true; } } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    return ok;
}
static bool SetNameNow(const char* c, size_t n) {   // the same checks and command as cmd.set_name
    if (n == 0 || n > 120) return false;
    for (size_t i = 0; i < n; i++) { unsigned char ch = (unsigned char)c[i]; if (ch == '"' || ch == ';' || ch == '\n' || ch == 0 || false) return false; }
    char full[160]; memcpy(full, "setinfo name \"", 14); memcpy(full + 14, c, n); full[14 + n] = '"'; full[15 + n] = 0;
    bool ok = true; __try { ((EngCS_t)VT(g_eng)[7])(g_eng, full); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; } Log("menu name: %zu bytes", n); return ok;
}
static void NameReqDrain() {   // called from LuaTick (game thread)
    std::string n; bool rs; { std::lock_guard<std::mutex> l(g_nrMx); if (!g_nrPending) return; n = g_nrName; rs = g_nrRestore; g_nrPending = false; }
    if (!EngIn()) return;
    if (g_nrOriginal.empty()) { char nm[40] = {}; if (ReadMyName(nm)) g_nrOriginal = nm; }   // fallback only: the name at the first change (may already be a modified one)
    if (rs) { char sn[160] = {}; if (ReadSteamName(sn, sizeof sn)) n = sn; else n = g_nrOriginal; Log("menu name: restore -> %s", n.c_str()); }   // Steam's persona name is the real original
    if (!n.empty()) SetNameNow(n.c_str(), n.size());
}
// cmd.say(text[, team]): `say "<text>"` / `say_team "<text>"`, same character rules as cmd.set_name (allows carriage return and bytes 1..7, which cmd.client
// refuses). Heaven's "silent name steal" sends 100 carriage returns this way to push the rename notice out of the chat. Up to 120 bytes.
static int L_cmd_say(lua_State* s) {
    size_t n; const char* c = luaL_checklstring(s, 1, &n); bool team = lua_toboolean(s, 2) != 0;
    if (n == 0 || n > 120) return luaL_error(s, "text must be 1..120 bytes");
    for (size_t i = 0; i < n; i++) { unsigned char ch = (unsigned char)c[i]; if (ch == '"' || ch == ';' || ch == '\n' || ch == 0 || false) return luaL_error(s, "text has a character that would break the command"); }
    char full[180]; int h = team ? 10 : 5; memcpy(full, team ? "say_team \"" : "say \"", h); memcpy(full + h, c, n); full[h + n] = '"'; full[h + n + 1] = 0;
    bool ok = true; __try { ((EngCS_t)VT(g_eng)[7])(g_eng, full); } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
    Log("cmd.say: %zu bytes%s", n, team ? " (team)" : ""); lua_pushboolean(s, ok); return 1;
}
// sv.client_print(dest, text[, player]): the server's UTIL_ClientPrintAll / UTIL_ClientPrint (what VScript's ClientPrint calls), found in IDA in server.dll
// (RVA 0x207C60 / 0x207CC0, both cdecl; they send the "TextMsg" user message). dest: 1 notify, 2 console, 3 chat, 4 center. Printed by the server, so the
// chat colour bytes work (\x01 beige, \x03 green, \x04 orange, \x05 olive) and it shows for the player(s) as a server line, not as a say from you.
// Listen server only; both prologues are checked before the call. player = entity index of a connected player; omitted = everyone.
static int L_sv_client_print(lua_State* s) {
    int dest = (int)luaL_checkinteger(s, 1); size_t n; const char* t = luaL_checklstring(s, 2, &n); int who = (int)luaL_optinteger(s, 3, 0);
    if (dest < 1 || dest > 4) return luaL_error(s, "dest must be 1 notify, 2 console, 3 chat or 4 center");
    if (n == 0 || n > 200) return luaL_error(s, "text must be 1..200 bytes");
    if (!g_svInited) SvInit(); if (!g_svBase) { lua_pushnil(s); lua_pushstring(s, "server.dll not ready (not hosting, or build differs)"); return 2; }
    static const uint8_t sigAll[10] = { 0x55,0x8B,0xEC,0x83,0xEC,0x20,0x8D,0x4D,0xE0,0xE8 }, sigOne[12] = { 0x55,0x8B,0xEC,0x83,0xEC,0x20,0x56,0x8B,0x75,0x08,0x85,0xF6 };
    uint8_t b[12] = {}; uint32_t eax = 0; float f = 0;
    if (who == 0) {
        if (!RdSafe(g_svBase + 0x207C60, b, 10) || memcmp(b, sigAll, 10)) { lua_pushnil(s); lua_pushstring(s, "UTIL_ClientPrintAll not where expected (other server.dll build)"); return 2; }
        uint32_t a[6] = { (uint32_t)dest, (uint32_t)(uptr)t, 0, 0, 0, 0 };
        lua_pushboolean(s, SvRawCall((void*)(g_svBase + 0x207C60), 0, 0, a, 6, 0, &eax, &f)); return 1;
    }
    if (who < 1 || who > EngMax() || !EngIn() || EntOf(who) == 0) return luaL_error(s, "player must be the entity index of a connected player");
    void* p = SvEntByIndex(who); if (!p) return luaL_error(s, "player entity not found on the server");
    if (!RdSafe(g_svBase + 0x207CC0, b, 12) || memcmp(b, sigOne, 12)) { lua_pushnil(s); lua_pushstring(s, "UTIL_ClientPrint not where expected (other server.dll build)"); return 2; }
    uint32_t a[7] = { (uint32_t)(uptr)p, (uint32_t)dest, (uint32_t)(uptr)t, 0, 0, 0, 0 };
    lua_pushboolean(s, SvRawCall((void*)(g_svBase + 0x207CC0), 0, 0, a, 7, 0, &eax, &f)); return 1;
}
// ent.peek(i, offset [, kind]) / ent.poke(i, offset, value [, kind]) — read/write the CLIENT copy of an entity by byte offset. kind: "i" int32 (default), "f" float,
// "b" byte, "s" int16. Offset 0..0x4000 and 4-byte alignment for i/f. Local only (the server keeps the real value), range- and SEH-checked, nothing is allocated.
// Meant for netvars that ent.get cannot resolve by name on bot classes, e.g. the glow block on any entity: 636 m_iGlowType, 640 m_nGlowRange, 644 m_nGlowRangeMin,
// 648 m_glowColorOverride (r | g<<8 | b<<16), 652 m_bFlashing.
static bool PkWrite(uptr a, const void* p, size_t n) { __try { memcpy((void*)a, p, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int EntPeekPoke(lua_State* s, bool write) {
    int i = (int)luaL_checkinteger(s, 1); int off = (int)luaL_checkinteger(s, 2); int vi = write ? 3 : -1; const char* k = luaL_optstring(s, write ? 4 : 3, "i");
    if (off < 0 || off > 0x4000) return luaL_error(s, "offset must be 0..0x4000");
    char kind = k[0]; if (kind != 'i' && kind != 'f' && kind != 'b' && kind != 's') return luaL_error(s, "kind must be i, f, b or s");
    if ((kind == 'i' || kind == 'f') && (off & 3)) return luaL_error(s, "offset must be 4-byte aligned");
    if (!EngIn() || i < 1 || i >= 2048) { lua_pushnil(s); return 1; }
    uptr e = EntOf(i); if (!e) { lua_pushnil(s); return 1; } uptr a = e + off;
    if (!write) {
        if (kind == 'i') { int v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } }
        else if (kind == 'f') { float v; if (Rd(a, v)) { lua_pushnumber(s, v); return 1; } }
        else if (kind == 'b') { unsigned char v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } }
        else { short v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } }
        lua_pushnil(s); return 1;
    }
    bool ok = false;
    if (kind == 'i') { int v = (int)luaL_checkinteger(s, vi); ok = PkWrite(a, &v, 4); }
    else if (kind == 'f') { float v = (float)luaL_checknumber(s, vi); ok = std::isfinite(v) && PkWrite(a, &v, 4); }
    else if (kind == 'b') { unsigned char v = (unsigned char)luaL_checkinteger(s, vi); ok = PkWrite(a, &v, 1); }
    else { short v = (short)luaL_checkinteger(s, vi); ok = PkWrite(a, &v, 2); }
    lua_pushboolean(s, ok); return 1;
}
static int L_ent_peek(lua_State* s) { return EntPeekPoke(s, false); }
static int L_ent_poke(lua_State* s) { return EntPeekPoke(s, true); }
// ---- netvar enumeration (RecvTable walk; RecvProp = 0x3C bytes: name@0 type@4 stringBuf@0xC dataTable@0x28 offset@0x2C) ----
static const char* kRecvType[] = { "int", "float", "vector", "vectorxy", "string", "array", "datatable", "int64" };
static bool EntRecvTable(int idx, uptr* rt) {
    uptr e = EntOf(idx); if (!e) return false; uptr net = e + 8; void** nv = VT((void*)net); if (!nv) return false; uptr cc = 0;
    __try { cc = (uptr)((P_t)nv[1])((void*)net); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    return cc && Rd(cc + 0xC, *rt) && *rt;
}
static bool FindPropT(uptr table, const char* want, int depth, int base, int* off, int* type, int* sbuf, const std::string& path = std::string()) {
    // `want` matches the property's own name ("m_vecVelocity[0]") or its dotted path as listed by netvar.props ("localdata.m_vecVelocity[0]")
    if (depth > 8 || !table) return false; uptr props; int n; if (!Rd(table, props) || !Rd(table + 4, n) || n < 0 || n > 4096) return false;
    for (int i = 0; i < n; i++) { uptr p = props + 0x3C * i, nm, dt; int ty, o, sb; if (!Rd(p, nm) || !Rd(p + 4, ty) || !Rd(p + 0x28, dt) || !Rd(p + 0x2C, o) || !Rd(p + 0xC, sb)) return false;
        char nmb[96]; if (!RdStr(nm, nmb, sizeof nmb)) continue;
        if (ty != 6 && (!strcmp(nmb, want) || (path + nmb) == want)) { *off = base + o; *type = ty; *sbuf = sb; return true; }
        if (ty == 6 && dt) { std::string np = path; if (strcmp(nmb, "baseclass")) { np += nmb; np += "."; } if (FindPropT(dt, want, depth + 1, base + o, off, type, sbuf, np)) return true; } }
    return false;
}
// Integer width is not stored in a RecvProp (it lives in the proxy function), so it is inferred from the layout: the distance to the next
// property of the same class. e.g. m_nWaterLevel +0x146 is followed by m_lifeState +0x147 -> 1 byte. Cached per table.
static void CollectOffsets(uptr table, int depth, int base, std::vector<int>& v) {
    if (depth > 8 || !table || v.size() > 20000) return; uptr props; int n; if (!Rd(table, props) || !Rd(table + 4, n) || n < 0 || n > 4096) return;
    for (int i = 0; i < n; i++) { uptr p = props + 0x3C * i, dt; int ty, o; if (!Rd(p + 4, ty) || !Rd(p + 0x28, dt) || !Rd(p + 0x2C, o)) return;
        if (ty == 6 && dt) CollectOffsets(dt, depth + 1, base + o, v); else v.push_back(base + o); }
}
static int GuessIntWidth(uptr table, int off) {
    static std::map<uptr, std::vector<int>> cache; auto it = cache.find(table);
    if (it == cache.end()) { std::vector<int> v; CollectOffsets(table, 0, 0, v); std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); it = cache.emplace(table, std::move(v)).first; }
    auto& v = it->second; auto nx = std::upper_bound(v.begin(), v.end(), off); int gap = nx == v.end() ? 4 : (*nx - off);
    return gap >= 4 ? 4 : (gap >= 2 ? 2 : 1);
}
static uptr FindClassTable(const char* cls) {
    uptr c = (uptr)((P_t)g_hlvt[7])(g_hl); int n = 0;
    while (c && n++ < 2000) { uptr np = 0, rt = 0, nx = 0; char b[96]; if (!Rd(c + 8, np) || !RdStr(np, b, sizeof b)) break; if (!strcmp(b, cls)) { Rd(c + 0xC, rt); return rt; } if (!Rd(c + 0x10, nx)) break; c = nx; }
    return 0;
}
static void EnumProps(lua_State* s, uptr table, int depth, int base, const std::string& path, int* k) {
    if (depth > 8 || !table || *k > 6000) return; uptr props; int n; if (!Rd(table, props) || !Rd(table + 4, n) || n < 0 || n > 4096) return;
    for (int i = 0; i < n; i++) { uptr p = props + 0x3C * i, nm, dt; int ty, o; if (!Rd(p, nm) || !Rd(p + 4, ty) || !Rd(p + 0x28, dt) || !Rd(p + 0x2C, o)) return;
        char nmb[96]; if (!RdStr(nm, nmb, sizeof nmb)) continue;
        if (ty == 6 && dt) { std::string np = path; if (strcmp(nmb, "baseclass")) { np += nmb; np += "."; } EnumProps(s, dt, depth + 1, base + o, np, k); continue; }
        lua_newtable(s); std::string full = path + nmb; lua_pushstring(s, full.c_str()); lua_setfield(s, -2, "name"); lua_pushinteger(s, base + o); lua_setfield(s, -2, "offset");
        lua_pushstring(s, (ty >= 0 && ty < 8) ? kRecvType[ty] : "?"); lua_setfield(s, -2, "type"); lua_rawseti(s, -2, ++(*k)); }
}
static int L_nv_classes(lua_State* s) {
    if (!g_hl) { lua_pushnil(s); return 1; } lua_newtable(s); uptr c = (uptr)((P_t)g_hlvt[7])(g_hl); int n = 0, k = 0;
    while (c && n++ < 2000) { uptr np = 0, nx = 0; char b[96]; if (!Rd(c + 8, np) || !RdStr(np, b, sizeof b)) break; lua_pushstring(s, b); lua_rawseti(s, -2, ++k); if (!Rd(c + 0x10, nx)) break; c = nx; }
    return 1;
}
static int L_nv_props(lua_State* s) {
    uptr rt = FindClassTable(luaL_checkstring(s, 1)); if (!rt) { lua_pushnil(s); return 1; } lua_newtable(s); int k = 0; EnumProps(s, rt, 0, 0, "", &k); return 1;
}
static int L_nv_dump(lua_State* s) {   // netvar.dump([class]) -> prints "class.prop  +0xOFF  type" to the Output panel (one message per class)
    auto one = [&](const char* cls) { uptr rt = FindClassTable(cls); if (!rt) return; lua_newtable(s); int k = 0; EnumProps(s, rt, 0, 0, "", &k);
        std::string o = std::string("== ") + cls + " (" + std::to_string(k) + " props)\n";
        for (int i = 1; i <= k && o.size() < 60000; i++) { lua_rawgeti(s, -1, i); lua_getfield(s, -1, "name"); lua_getfield(s, -2, "offset"); lua_getfield(s, -3, "type");
            char ln[256]; _snprintf_s(ln, sizeof ln, _TRUNCATE, "  %-56s +0x%X  %s\n", lua_tostring(s, -3), (unsigned)lua_tointeger(s, -2), lua_tostring(s, -1)); o += ln; lua_pop(s, 4); }
        lua_pop(s, 1); EmitMsg("info", o); };
    if (lua_gettop(s) >= 1 && !lua_isnil(s, 1)) { one(luaL_checkstring(s, 1)); return 0; }
    uptr c = (uptr)((P_t)g_hlvt[7])(g_hl); int n = 0;
    while (c && n++ < 2000) { uptr np = 0, nx = 0; char b[96]; if (!Rd(c + 8, np) || !RdStr(np, b, sizeof b)) break; one(b); if (!Rd(c + 0x10, nx)) break; c = nx; }
    return 0;
}
// ---- ent.get / ent.set by property name ----
static bool EntProp(lua_State* s, int idx, const char* name, uptr* addr, int* type, int* sbuf, int* widthOut = nullptr) {
    uptr rt; int off = -1; if (!EngIn() || !EntRecvTable(idx, &rt) || !FindPropT(rt, name, 0, 0, &off, type, sbuf)) return false;
    uptr e = EntOf(idx); if (!e) return false; *addr = e + off; if (widthOut) *widthOut = GuessIntWidth(rt, off); return true;
}
static int L_ent_get(lua_State* s) {   // ent.get(i, prop [, bytes=4 for ints]) -> int | float | x,y,z | string | nil
    int i = (int)luaL_checkinteger(s, 1); const char* nm = luaL_checkstring(s, 2); int bytes = (int)luaL_optinteger(s, 3, 0); uptr a; int ty, sb, gw = 4;
    if (!EntProp(s, i, nm, &a, &ty, &sb, &gw)) { lua_pushnil(s); return 1; }
    if (bytes == 0) bytes = gw;   // not given: infer from the layout
    if (ty == 0 || ty == 7) { if (bytes == 1) { unsigned char v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } } else if (bytes == 2) { unsigned short v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } } else if (ty == 7) { long long v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } } else { int v; if (Rd(a, v)) { lua_pushinteger(s, v); return 1; } } }
    else if (ty == 1) { float f; if (Rd(a, f) && std::isfinite(f)) { lua_pushnumber(s, f); return 1; } }
    else if (ty == 2 || ty == 3) { float v[3] = {}; int cnt = ty == 2 ? 3 : 2; bool ok = true; for (int k = 0; k < cnt; k++) ok = ok && Rd(a + 4 * k, v[k]) && std::isfinite(v[k]); if (ok) { for (int k = 0; k < cnt; k++) lua_pushnumber(s, v[k]); return cnt; } }
    else if (ty == 4) { std::string t; if (CStr(a, t)) { lua_pushstring(s, t.c_str()); return 1; } }
    lua_pushnil(s); return 1;
}
static int L_ent_set(lua_State* s) {   // ent.set(i, prop, value [, bytes = inferred]) / vectors: ent.set(i, prop, x, y, z) -> bool. Local client copy only.
    int i = (int)luaL_checkinteger(s, 1); const char* nm = luaL_checkstring(s, 2); uptr a; int ty, sb, gw = 4;
    if (!EntProp(s, i, nm, &a, &ty, &sb, &gw)) { lua_pushboolean(s, 0); return 1; }
    bool ok = false;
    if (ty == 0) { int bytes = (int)luaL_optinteger(s, 4, gw); int v = (int)luaL_checkinteger(s, 3);
        if (bytes == 4) ok = SafeWrite32(a, (uint32_t)v);
        else { uint32_t cur; uptr al = a & ~3u; if (Rd(al, cur)) { int sh = (int)((a - al) * 8); uint32_t mask = (bytes == 1 ? 0xFFu : 0xFFFFu) << sh; cur = (cur & ~mask) | (((uint32_t)v << sh) & mask); ok = SafeWrite32(al, cur); } } }
    else if (ty == 1) { float f = (float)luaL_checknumber(s, 3); if (!std::isfinite(f)) return luaL_error(s, "value must be finite"); uint32_t b; memcpy(&b, &f, 4); ok = SafeWrite32(a, b); }
    else if (ty == 2 || ty == 3) { int cnt = ty == 2 ? 3 : 2; ok = true; float v[3]; for (int k = 0; k < cnt; k++) { v[k] = (float)luaL_checknumber(s, 3 + k); if (!std::isfinite(v[k])) return luaL_error(s, "value must be finite"); }
        for (int k = 0; k < cnt; k++) { uint32_t b; memcpy(&b, &v[k], 4); ok = ok && SafeWrite32(a + 4 * k, b); } }
    lua_pushboolean(s, ok); return 1;
}
// ---- cvar metadata (ConCommandBase: name@0xC help@0x10 flags@0x14; ConVar: parent@0x1C default@0x20 string@0x24 — same verified object check as cvar.get) ----
static int L_cvar_info(lua_State* s) {
    uptr o; const char* n = luaL_checkstring(s, 1); if (!CvarObj(n, &o)) { lua_pushnil(s); return 1; }
    lua_newtable(s); lua_pushstring(s, n); lua_setfield(s, -2, "name"); uptr p = 0; int fl = 0; std::string t;
    if (Rd(o + 0x10, p) && CStr(p, t)) { lua_pushstring(s, t.c_str()); lua_setfield(s, -2, "help"); }
    if (Rd(o + 0x14, fl)) { lua_pushinteger(s, fl); lua_setfield(s, -2, "flags"); }
    if (Rd(o + 0x20, p) && CStr(p, t)) { lua_pushstring(s, t.c_str()); lua_setfield(s, -2, "default"); }
    if (Rd(o + 0x24, p) && CStr(p, t)) { lua_pushstring(s, t.c_str()); lua_setfield(s, -2, "string"); }
    float f; if (Rd(o + 0x2C, f)) { lua_pushnumber(s, f); lua_setfield(s, -2, "value"); }
    return 1;
}
static int L_cvar_getstr(lua_State* s) { uptr o, p = 0; std::string t; if (CvarObj(luaL_checkstring(s, 1), &o) && Rd(o + 0x24, p) && CStr(p, t)) lua_pushstring(s, t.c_str()); else lua_pushnil(s); return 1; }

// ---- engine state getters (read-only). Slots/semantics verified in IDA (docs/ARCHITECTURE.md §8d): the demo block calls CDemoPlayer / CDemoRecorder on two
//      global objects, 85 and 88 return a float in st0, the bool getters return in AL. Calls go through SvRawCall (SEH-guarded, esp restored). ----
static bool EngSlotCall(int slot, const uint32_t* a, int n, bool wantF, uint32_t* eax, float* f) { return SvRawCall(VT(g_eng)[slot], 1, (uint32_t)(uptr)g_eng, a, n, wantF ? 1 : 0, eax, f); }
// upvalue 1 = slot, upvalue 2 = kind: 0 bool, 1 int, 2 float, 3 int(int arg), 4 bool(int arg)
static int L_eng_get(lua_State* s) {
    int slot = (int)lua_tointeger(s, lua_upvalueindex(1)), kind = (int)lua_tointeger(s, lua_upvalueindex(2));
    uint32_t a[1] = {}; int n = 0; if (kind >= 3) { a[0] = (uint32_t)(int)luaL_checkinteger(s, 1); n = 1; }
    uint32_t eax = 0; float f = 0; if (!EngSlotCall(slot, a, n, kind == 2, &eax, &f)) { lua_pushnil(s); return 1; }
    switch (kind) {
    case 0: case 4: lua_pushboolean(s, (eax & 0xFF) != 0); break;
    case 2: if (std::isfinite(f)) lua_pushnumber(s, f); else lua_pushnil(s); break;
    default: lua_pushinteger(s, (int)eax); break;
    }
    return 1;
}
static int L_eng_demo(lua_State* s) {   // engine.demo() -> { playing, recording, timedemo, record_tick, play_tick, play_start_tick, play_total_ticks, timescale }
    struct F { const char* k; int slot, kind; } fs[] = { {"playing",79,0},{"recording",80,0},{"timedemo",81,0},{"record_tick",82,1},{"play_tick",83,1},{"play_start_tick",84,1},{"play_total_ticks",86,1},{"timescale",85,2} };
    lua_newtable(s);
    for (auto& e : fs) { uint32_t eax = 0; float f = 0; if (!EngSlotCall(e.slot, nullptr, 0, e.kind == 2, &eax, &f)) continue;
        if (e.kind == 0) lua_pushboolean(s, (eax & 0xFF) != 0); else if (e.kind == 2) lua_pushnumber(s, std::isfinite(f) ? f : 0.0); else lua_pushinteger(s, (int)eax); lua_setfield(s, -2, e.k); }
    return 1;
}
static void EngRegGetters(lua_State* s) {
    struct G { const char* name; int slot, kind; } gs[] = {
        {"is_paused",87,0},{"is_hltv",90,0},{"is_taking_screenshot",89,0},{"is_menu_background",91,0},{"is_edit_mode",97,0},{"is_low_violence",117,0},{"is_commentary",164,0},
        {"map_load_failed",115,0},{"level_has_water",159,0},{"is_loading_image",28,0},{"timescale",88,2},
        {"split_active",131,0},{"split_slot",126,1},{"split_player",130,3},{"split_slot_valid",132,4} };
    lua_getglobal(s, "engine");
    for (auto& g : gs) { lua_pushinteger(s, g.slot); lua_pushinteger(s, g.kind); lua_pushcclosure(s, L_eng_get, 2); lua_setfield(s, -2, g.name); }
    lua_pushcfunction(s, L_eng_demo); lua_setfield(s, -2, "demo");
    lua_pop(s, 1);
}
static void ClientAllRegister(lua_State* s) {
    static const luaL_Reg eng[] = { { "time", L_eng_time }, { "player_info", L_eng_playerinfo }, { "player_for_userid", L_eng_userid2idx }, { "level", L_eng_level }, { "level_short", L_eng_level_short }, { "key_for", L_eng_keyfor }, { nullptr, nullptr } };
    Reg(s, "engine", eng);
    EngRegGetters(s);
    lua_getglobal(s, "cmd"); lua_pushcfunction(s, L_cmd_client); lua_setfield(s, -2, "client"); lua_pushcfunction(s, L_cmd_set_name); lua_setfield(s, -2, "set_name"); lua_pushcfunction(s, L_cmd_say); lua_setfield(s, -2, "say"); lua_pop(s, 1);
    lua_getglobal(s, "sv"); lua_pushcfunction(s, L_sv_client_print); lua_setfield(s, -2, "client_print"); lua_pop(s, 1);
    lua_getglobal(s, "netvar"); lua_pushcfunction(s, L_nv_classes); lua_setfield(s, -2, "classes"); lua_pushcfunction(s, L_nv_props); lua_setfield(s, -2, "props"); lua_pushcfunction(s, L_nv_dump); lua_setfield(s, -2, "dump"); lua_pop(s, 1);
    lua_getglobal(s, "ent"); lua_pushcfunction(s, L_ent_peek); lua_setfield(s, -2, "peek"); lua_pushcfunction(s, L_ent_poke); lua_setfield(s, -2, "poke"); lua_pushcfunction(s, L_ent_get); lua_setfield(s, -2, "get"); lua_pushcfunction(s, L_ent_set); lua_setfield(s, -2, "set"); lua_pop(s, 1);
    lua_getglobal(s, "cvar"); lua_pushcfunction(s, L_cvar_info); lua_setfield(s, -2, "info"); lua_pushcfunction(s, L_cvar_getstr); lua_setfield(s, -2, "get_string"); lua_pop(s, 1);
}
