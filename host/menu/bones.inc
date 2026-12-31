// bones.inc — bone.* : bone positions from the CLIENT's own model, so they work on any server (sv.CBaseAnimating.* only works when you host).
//
// bone.lookup(i, name) -> index | nil     name e.g. "ValveBiped.Bip01_Head1" (exact, case-insensitive), read from the entity's studiohdr
// bone.origin(i, index) -> x, y, z | nil  world position of the bone this frame
// bone.count(i) -> n | nil, bone.name(i, index) -> string | nil
//
// How (client.dll, IDA): C_BaseAnimating + 0x934 = CStudioHdr*, whose first member is the studiohdr_t* (SetupBones: v23[589], *v29).
//   studiohdr_t: numbones @0x9C, boneindex @0xA0; mstudiobone_t is 0xD8 bytes (checked live: sznameindex repeats every 54 dwords), sznameindex (int, relative to the bone) @0.
//   IClientRenderable = entity + 4; its vtable slot 13 = SetupBones(matrix3x4_t* out, int maxBones, int boneMask, float currentTime) (thiscall, 4 stack args),
//   client.dll 0x1003C380 in the analysed build. The entity's own vtable is walked, so an override is honoured.
//   A bone's world position is the translation column of its matrix (row 0..2, column 3 = floats 3, 7, 11).
static bool BnStudio(uptr e, uptr* hdr) { uptr c = 0, h = 0; if (!Rd(e + 0x934, c) || !c || !Rd(c, h) || !h) return false; *hdr = h; return true; }
static bool BnBoneName(uptr hdr, int b, char* out, int n) {
    int nb = 0, bi = 0; if (!Rd(hdr + 0x9C, nb) || !Rd(hdr + 0xA0, bi) || b < 0 || b >= nb || nb > 512 || bi <= 0) return false;
    uptr bone = hdr + bi + (uptr)b * 0xD8; int so = 0; if (!Rd(bone, so) || so <= 0 || so > 0x2000000) return false;
    return RdStr(bone + so, out, n);
}
static bool BnSetup(uptr e, float* m /* 128 * 12 floats */) {
    uptr rend = e + 4; void** vt = VT((void*)rend); if (!vt) return false;
    void* fn = nullptr; if (!Rd((uptr)vt + 13 * 4, fn) || !fn || (uptr)fn < g_cl || (uptr)fn > g_cl + 0x1000000) return false;
    float t = 0; __try { t = ((EngF_t)VT(g_eng)[14])(g_eng); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    uint32_t tb; memcpy(&tb, &t, 4);
    uint32_t a[4] = { (uint32_t)(uptr)m, 128, 0x7FF00, tb }; uint32_t eax = 0; float f = 0;
    return SvRawCall(fn, 1, (uint32_t)rend, a, 4, 0, &eax, &f) && (eax & 0xFF);
}
static int L_bone_count(lua_State* s) { int i = (int)luaL_checkinteger(s, 1); uptr e = EngIn() ? EntOf(i) : 0, h; int nb; if (e && BnStudio(e, &h) && Rd(h + 0x9C, nb) && nb > 0 && nb <= 512) lua_pushinteger(s, nb); else lua_pushnil(s); return 1; }
static int L_bone_name(lua_State* s) { int i = (int)luaL_checkinteger(s, 1), b = (int)luaL_checkinteger(s, 2); uptr e = EngIn() ? EntOf(i) : 0, h; char n[128]; if (e && BnStudio(e, &h) && BnBoneName(h, b, n, sizeof n)) lua_pushstring(s, n); else lua_pushnil(s); return 1; }
static int L_bone_lookup(lua_State* s) {
    int i = (int)luaL_checkinteger(s, 1); const char* want = luaL_checkstring(s, 2); uptr e = EngIn() ? EntOf(i) : 0, h; int nb = 0;
    if (!e || !BnStudio(e, &h) || !Rd(h + 0x9C, nb) || nb <= 0 || nb > 512) { lua_pushnil(s); return 1; }
    for (int b = 0; b < nb; b++) { char n[128]; if (BnBoneName(h, b, n, sizeof n) && !_stricmp(n, want)) { lua_pushinteger(s, b); return 1; } }
    lua_pushnil(s); return 1;
}
static int L_bone_origin(lua_State* s) {
    int i = (int)luaL_checkinteger(s, 1), b = (int)luaL_checkinteger(s, 2); uptr e = EngIn() ? EntOf(i) : 0, h; int nb = 0;
    if (!e || b < 0 || b >= 128 || !BnStudio(e, &h) || !Rd(h + 0x9C, nb) || b >= nb) { lua_pushnil(s); return 1; }
    __declspec(align(16)) static float m[128 * 12]; memset(m, 0, sizeof m);
    if (!BnSetup(e, m)) { lua_pushnil(s); return 1; }
    float x = m[b * 12 + 3], y = m[b * 12 + 7], z = m[b * 12 + 11];
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || (x == 0.f && y == 0.f && z == 0.f)) { lua_pushnil(s); return 1; }
    lua_pushnumber(s, x); lua_pushnumber(s, y); lua_pushnumber(s, z); return 3;
}
static int L_bone_raw(lua_State* s) {   // bone.raw(i, off, n) -> n dwords at studiohdr+off (debug)
    int i = (int)luaL_checkinteger(s, 1), off = (int)luaL_checkinteger(s, 2), n = (int)luaL_optinteger(s, 3, 8); uptr e = EngIn() ? EntOf(i) : 0, h;
    if (!e || !BnStudio(e, &h) || n < 1 || n > 64) { lua_pushnil(s); return 1; }
    for (int k = 0; k < n; k++) { int v = 0; if (!Rd(h + off + 4 * k, v)) return k; lua_pushinteger(s, v); } return n;
}
// bone.seq(i [, n]) -> label, activity name, numlocalseq   (n defaults to the entity's current m_nSequence netvar)
//   studiohdr_t: numlocalseq @0xBC, localseqindex @0xC0; mstudioseqdesc_t is 0xD4 bytes: szlabelindex @4, szactivitynameindex @8 (both relative to the descriptor).
//   Sequences that come from an $includemodel live in another model: then it returns nil, nil, numlocalseq.
static int L_bone_seq(lua_State* s) {
    int i = (int)luaL_checkinteger(s, 1); uptr e = EngIn() ? EntOf(i) : 0, h; int nl = 0, li = 0, n = 0;
    if (!e || !BnStudio(e, &h) || !Rd(h + 0xBC, nl) || !Rd(h + 0xC0, li) || li <= 0) { lua_pushnil(s); return 1; }
    if (lua_isnoneornil(s, 2)) { if (!Rd(e + (uptr)0, n)) {} int off = -1; if (!NetvarOffset("CTerrorPlayer", "m_nSequence", &off) || off <= 0) { lua_pushnil(s); return 1; } if (!Rd(e + off, n)) { lua_pushnil(s); return 1; } } else n = (int)luaL_checkinteger(s, 2);
    if (n < 0 || n >= nl) { lua_pushnil(s); lua_pushnil(s); lua_pushinteger(s, nl); return 3; }
    uptr d = h + li + (uptr)n * 0xD4; int lo = 0, ao = 0; char a[128] = {}, b[128] = {};
    bool okA = Rd(d + 4, lo) && lo > 0 && lo < 0x2000000 && RdStr(d + lo, a, sizeof a), okB = Rd(d + 8, ao) && ao > 0 && ao < 0x2000000 && RdStr(d + ao, b, sizeof b);
    if (okA) lua_pushstring(s, a); else lua_pushnil(s); if (okB) lua_pushstring(s, b); else lua_pushnil(s); lua_pushinteger(s, nl); return 3;
}
static const luaL_Reg g_bnFns[] = { { "seq", L_bone_seq }, { "raw", L_bone_raw }, { "lookup", L_bone_lookup }, { "origin", L_bone_origin }, { "count", L_bone_count }, { "name", L_bone_name }, { nullptr, nullptr } };
static void BnRegister(lua_State* s) { Reg(s, "bone", g_bnFns); }
