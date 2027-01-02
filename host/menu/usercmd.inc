// on("createmove", function(cmd) ... end): read and change the user command before it is sent (offline / -insecure only).
//
// Hooks ClientMode::CreateMove (vtable index 27): bool(thiscall)(this, float input_sample_frametime, CUserCmd*). The object is found the way the
// reference projects do it: client.dll signature `89 04 B5 ? ? ? ? E8` (unique here) -> the global that holds the ClientMode pointer. The hook calls the
// original first, then runs the Lua callbacks with a table of the command's fields, and writes back what they changed. The command is finished (and its
// checksum computed) AFTER this function returns, so edits made here are what the engine sends.
//
// Commands numbered 0 (the engine's mouse-sample dummy, never sent) are skipped, as the reference cheat does.
// CUserCmd layout (checked against how the reference cheat reads it: buttons = +0x24, tick = +0x8, seed = +0x34...):
//   +0x04 command_number  +0x08 tick_count  +0x0C viewangles (3 floats)  +0x18 forwardmove  +0x1C sidemove  +0x20 upmove  +0x24 buttons
//   +0x28 impulse (byte)  +0x2C weaponselect  +0x30 weaponsubtype  +0x34 random_seed  +0x38 mousedx (short)  +0x3A mousedy (short)
//
// Also: ucmd.seed(n) = the engine's MD5_PseudoRandom(n) & 0x7FFFFFFF (the per-command random seed), and
//       ucmd.shared_random(name, min, max, seed) = the client's SharedRandomFloat with the prediction seed set to `seed` (what the game uses for spread).
static bool g_ucHooked = false;
static void** g_ucSlot = nullptr; static void* g_ucOrig = nullptr;
static uptr g_ucSetSeed = 0, g_ucRandFloat = 0;
static const int kClientModeCreateMove = 27;

static bool WrSafe(uptr a, const void* p, size_t n) { __try { memcpy((void*)a, p, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

// ---- signature scanner over a loaded module's .text ----
static int HexNib(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static std::vector<int> ParseSig(const char* sig) {
    std::vector<int> out; for (const char* p = sig; *p;) { while (*p == ' ') p++; if (!*p) break; if (*p == '?') { out.push_back(-1); while (*p && *p != ' ') p++; } else { out.push_back(HexNib(p[0]) * 16 + HexNib(p[1])); p += 2; } }
    return out;
}
// Returns the number of matches in the module's executable sections; first = lowest address.
static int ScanModule(const char* mod, const char* sig, uptr* first) {
    HMODULE hm = GetModuleHandleA(mod); if (!hm) return 0; uptr base = (uptr)hm; std::vector<int> pat = ParseSig(sig); if (pat.empty()) return 0;
    IMAGE_DOS_HEADER dos; if (!RdSafe(base, &dos, sizeof dos)) return 0; IMAGE_NT_HEADERS nt; if (!RdSafe(base + dos.e_lfanew, &nt, sizeof nt)) return 0;
    uptr secs = base + dos.e_lfanew + sizeof(DWORD) + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader; int hits = 0; *first = 0;
    for (int i = 0; i < nt.FileHeader.NumberOfSections; i++) {
        IMAGE_SECTION_HEADER sh; if (!RdSafe(secs + i * sizeof sh, &sh, sizeof sh)) continue; if (!(sh.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uptr s = base + sh.VirtualAddress; size_t n = sh.Misc.VirtualSize; if (n < pat.size()) continue;
        if (!Readable(s, n)) continue; const uint8_t* b = (const uint8_t*)s;
        for (size_t k = 0; k + pat.size() <= n; k++) { size_t j = 0; for (; j < pat.size(); j++) if (pat[j] >= 0 && b[k + j] != (uint8_t)pat[j]) break;
            if (j == pat.size()) { if (!hits || s + k < *first) *first = s + k; hits++; } }
    }
    return hits;
}

// ---- MD5_PseudoRandom (engine function at client.dll+0x3DE670): MD5 of the 4-byte little-endian number, returning the dword at digest+6 ----
static uint32_t Md5PseudoRandom(uint32_t seed) {
    static const int S[64] = { 7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22, 5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20, 4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23, 6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21 };
    uint32_t K[64]; for (int i = 0; i < 64; i++) K[i] = (uint32_t)(fabs(sin((double)(i + 1))) * 4294967296.0);
    uint8_t blk[64] = {}; memcpy(blk, &seed, 4); blk[4] = 0x80; uint64_t bits = 32; memcpy(blk + 56, &bits, 8);
    uint32_t M[16]; memcpy(M, blk, 64);
    uint32_t a0 = 0x67452301, b0 = 0xefcdab89, c0 = 0x98badcfe, d0 = 0x10325476, A = a0, B = b0, C = c0, D = d0;
    for (int i = 0; i < 64; i++) {
        uint32_t F; int g;
        if (i < 16) { F = (B & C) | (~B & D); g = i; } else if (i < 32) { F = (D & B) | (~D & C); g = (5 * i + 1) % 16; }
        else if (i < 48) { F = B ^ C ^ D; g = (3 * i + 5) % 16; } else { F = C ^ (B | ~D); g = (7 * i) % 16; }
        F = F + A + K[i] + M[g]; A = D; D = C; C = B; B = B + ((F << S[i]) | (F >> (32 - S[i])));
    }
    uint32_t w1 = b0 + B, w2 = c0 + C;     // digest words 1 and 2 (bytes 4..7 and 8..11)
    return (w1 >> 16) | (w2 << 16);        // the engine returns the unaligned dword at digest+6 (checked against the seeds it really stores)
}

// ---- the hook ----
typedef bool(__thiscall* UcOrig_t)(void*, float, void*);
static bool UcDispatch(uint8_t* cmd, float ft, bool ret);
static bool FL_NOCHOKE_ON_ATTACK = true;   // never hold the packet of a command that fires (net.fakelag(n, false) to allow it)
// ---- fake lag: choke the packet for N commands (net.fakelag) ----
// CL_Move (engine.dll 0x7D120) keeps a local bSendPacket (1 = send this command's packet now, 0 = hold it and count it as choked). Heaven finds it from its CreateMove
// hook by walking three saved-ebp links and subtracting 0x1D: our entry ebp = CInput::CreateMove's frame (e1); *e1 = CHLClient::CreateMove's frame (e2); *e2 = CL_Move's
// frame (e3); bSendPacket = e3 - 0x1D. The return address stored at e2+4 must lie inside CL_Move before anything is written.
static volatile int g_flWhy = 0; static volatile uint32_t g_flDbg[8] = {};
static volatile int g_flAmount = 0, g_flCount = 0; static volatile uint32_t g_hookEbp = 0; static volatile long g_flChoked = 0, g_flSent = 0;
static void FlApply(uint32_t e1, const uint8_t* cmd) {
    int amount = g_flAmount; if (amount <= 0 || g_mmExtra > 0) { g_flCount = 0; g_flWhy = 1; return; }  // off, or multimove owns the choke count
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he || !e1) { g_flWhy = 2; return; } uptr eng = (uptr)he;
    // walk the saved-ebp chain until a frame whose return address lies inside CL_Move: that frame's CALLER link is CL_Move's own ebp (Heaven counts three links; this host
    // hooks CHLClient::CreateMove too, which adds one, so counting is not reliable). bSendPacket = CL_Move's ebp - 0x1D.
    uint32_t e = e1, clmove_ebp = 0, ret = 0; int depth = 0;
    for (; depth < 8 && e; depth++) { uint32_t nxt = 0; if (!RdSafe(e + 4, &ret, 4) || !RdSafe(e, &nxt, 4)) { g_flWhy = 3; return; }
        if (ret >= eng + kClMoveRva && ret < eng + kClMoveRva + 0xE00) { clmove_ebp = nxt; break; } if (nxt <= e || nxt - e > 0x4000) break; e = nxt; }
    g_flDbg[0] = e1; g_flDbg[1] = e; g_flDbg[2] = clmove_ebp; g_flDbg[3] = ret; g_flDbg[6] = (uint32_t)eng; g_flDbg[7] = (uint32_t)depth;
    if (!clmove_ebp) { g_flWhy = 4; return; }                                                              // never reached CL_Move: leave it alone
    uint8_t* p = (uint8_t*)(clmove_ebp - 0x1D); uint8_t cur = 0; if (!RdSafe((uptr)p, &cur, 1) || cur > 1) { g_flWhy = 5; return; }
    g_flWhy = 0;
    int buttons = 0; if (cmd) memcpy(&buttons, cmd + 0x24, 4);
    if (FL_NOCHOKE_ON_ATTACK && (buttons & 1)) { g_flCount = 0; return; }
    if (g_flCount < amount) { WrSafe((uptr)p, "\0", 1); g_flCount++; g_flChoked++; } else { WrSafe((uptr)p, "\1", 1); g_flCount = 0; g_flSent++; }
}
static uint8_t g_ucCache[0x20]; static LONG g_ucCacheFrame = -1; static bool g_ucCacheSilent = false;
static bool __fastcall hkUserCmd(void* self, void*, float ft, uint8_t* cmd) {
    Guard g; uint32_t e1 = g_hookEbp; bool r = ((UcOrig_t)g_ucOrig)(self, ft, cmd);
    if (cmd && g_mmExtra > 0 && g_mmRunNow && g_mmForceFire) { uint32_t b = 0; if (RdSafe((uptr)cmd + 0x24, &b, 4)) { b |= 1; WrSafe((uptr)cmd + 0x24, &b, 4); } }
    if (cmd && L && g_mmExtra > 0 && g_mmRunNow && g_mmLuaOnce && g_ucCacheFrame == g_mmFrameId) {   // a later command of the same frame: copy what Lua decided for the first one
        uint32_t num = 0; RdSafe((uptr)cmd + 4, &num, 4);
        if (num) { WrSafe((uptr)cmd + 0xC, g_ucCache, 0x18); WrSafe((uptr)cmd + 0x24, g_ucCache + 0x18, 4); r = g_ucCacheSilent ? false : r; }
    } else if (cmd && L) {
        uint32_t num0 = 0; RdSafe((uptr)cmd + 4, &num0, 4);
        r = UcDispatch(cmd, ft, r);
        if (num0 && g_mmExtra > 0 && g_mmRunNow && g_mmLuaOnce) { uint8_t cur[0x28]; if (RdSafe((uptr)cmd, cur, 0x28)) { memcpy(g_ucCache, cur + 0xC, 0x18); memcpy(g_ucCache + 0x18, cur + 0x24, 4); g_ucCacheFrame = g_mmFrameId; g_ucCacheSilent = !r; } }
    }
    if (cmd) { uint32_t num = 0; memcpy(&num, cmd + 4, 4); if (num) { g_hvRing[num % 150] = 0; if (g_hvFirst && g_mmHeaven) { g_hvFirst = 0; if (g_mmNoWrites) g_hvRing[num % 150] = (int)g_hvCount; HvSmooth(num); } FlApply(e1, cmd); } }
    return r;
}
__declspec(naked) static bool __fastcall hkUserCmdEntry(void* self, void*, float ft, uint8_t* cmd) { __asm { mov g_hookEbp, ebp
        jmp hkUserCmd } }               // ebp here still belongs to the caller (CInput::CreateMove); ecx, edx and the stack are untouched
static bool UcEnsureHook(const char** why) {
    if (g_ucHooked) return true;
    HMODULE hc = GetModuleHandleA("client.dll"); if (!hc) { *why = "client.dll not loaded"; return false; }
    uptr hit = 0; int n = ScanModule("client.dll", "89 04 B5 ? ? ? ? E8", &hit);
    if (n != 1) { *why = "ClientMode signature not found exactly once in client.dll"; return false; }
    uint32_t arr = 0, cm = 0, vt = 0, fn = 0;
    if (!RdSafe(hit + 3, &arr, 4) || !RdSafe(arr, &cm, 4) || !cm || !RdSafe(cm, &vt, 4) || !RdSafe(vt + 4 * kClientModeCreateMove, &fn, 4)) { *why = "could not read the ClientMode object"; return false; }
    MODULEINFO mi; if (!GetModuleInformation(GetCurrentProcess(), hc, &mi, sizeof mi) || fn < (uptr)mi.lpBaseOfDll || fn >= (uptr)mi.lpBaseOfDll + mi.SizeOfImage) { *why = "ClientMode::CreateMove is not inside client.dll"; return false; }
    void** slot = (void**)(vt + 4 * kClientModeCreateMove);
    if (!Hook((void**)vt, kClientModeCreateMove, (void*)hkUserCmdEntry, &g_ucOrig, &g_ucSlot)) { *why = "could not hook the vtable slot"; return false; }
    (void)slot; g_ucHooked = true; Log("usercmd: ClientMode %#x vtable %#x CreateMove %#x hooked (slot %p)", cm, vt, fn, (void*)g_ucSlot); return true;
}
static void UcRemove() { if (!g_ucHooked) return; Restore(g_ucSlot, g_ucOrig); g_ucHooked = false; Log("usercmd: CreateMove restored"); }

// ---- run the callbacks ----
static void UcSetI(lua_State* s, int t, const char* k, lua_Integer v) { lua_pushinteger(s, v); lua_setfield(s, t, k); }
static void UcSetF(lua_State* s, int t, const char* k, float v) { lua_pushnumber(s, v); lua_setfield(s, t, k); }
static bool UcGetNum(lua_State* s, int t, const char* k, double* out) { lua_getfield(s, t, k); bool ok = lua_isnumber(s, -1) != 0; if (ok) *out = lua_tonumber(s, -1); lua_pop(s, 1); return ok; }
static bool UcDispatch(uint8_t* cmd, float ft, bool ret) {
    bool any = false; for (auto& c : g_cbs) if (c.ev == "createmove") { any = true; break; }
    if (!any) return ret;
    uint8_t raw[0x40]; if (!RdSafe((uptr)cmd, raw, sizeof raw)) return ret;
    { int num; memcpy(&num, raw + 4, 4); if (num == 0) return ret; }   // command 0 is the temporary one the engine builds to sample the mouse; it is never sent, and its angles would turn the camera
    auto I = [&](int o) { int v; memcpy(&v, raw + o, 4); return v; }; auto F = [&](int o) { float v; memcpy(&v, raw + o, 4); return v; };
    short mdx, mdy; memcpy(&mdx, raw + 0x38, 2); memcpy(&mdy, raw + 0x3A, 2);
    lua_newtable(L); int t = lua_gettop(L);
    UcSetI(L, t, "number", I(4)); UcSetI(L, t, "tick", I(8)); UcSetF(L, t, "pitch", F(0xC)); UcSetF(L, t, "yaw", F(0x10)); UcSetF(L, t, "roll", F(0x14));
    UcSetF(L, t, "forward", F(0x18)); UcSetF(L, t, "side", F(0x1C)); UcSetF(L, t, "up", F(0x20)); UcSetI(L, t, "buttons", (unsigned)I(0x24)); UcSetI(L, t, "impulse", raw[0x28]);
    UcSetI(L, t, "weapon", I(0x2C)); UcSetI(L, t, "subtype", I(0x30)); UcSetI(L, t, "seed", I(0x34)); UcSetI(L, t, "mousedx", mdx); UcSetI(L, t, "mousedy", mdy);
    UcSetF(L, t, "frametime", ft); lua_pushboolean(L, 0); lua_setfield(L, t, "silent");
    // the previous command sits 88 bytes earlier in the engine's ring buffer; by now the engine has filled in its seed, which lets a script check ucmd.seed against the real thing
    { uint8_t pv[0x40]; int pn = 0, pseed = 0; if (I(4) % 150 != 0 && RdSafe((uptr)cmd - 88, pv, sizeof pv)) { memcpy(&pn, pv + 4, 4); memcpy(&pseed, pv + 0x34, 4); if (pn == I(4) - 1) { UcSetI(L, t, "prev_number", pn); UcSetI(L, t, "prev_seed", pseed); } } }
    std::vector<int> ids; for (auto& c : g_cbs) if (c.ev == "createmove") ids.push_back(c.id);
    for (int id : ids) {                                               // snapshot + lookup, see LuaFire
        int ref = CbRef(id); if (ref == LUA_NOREF) continue;
        lua_rawgeti(L, LUA_REGISTRYINDEX, ref); lua_pushvalue(L, t); std::string err;
        if (!LuaPCall(1, 2000000, &err)) { g_luaErrors++; EmitMsg("error", "callback 'createmove' removed: " + err); CbRemove(id); }
    }
    // write back only what changed and is a sane value
    uint8_t out[0x40]; memcpy(out, raw, sizeof out); double v;
    auto putF = [&](const char* k, int o) { if (UcGetNum(L, t, k, &v) && std::isfinite(v) && fabs(v) < 1e7) { float f = (float)v; memcpy(out + o, &f, 4); } };
    auto putI = [&](const char* k, int o) { if (UcGetNum(L, t, k, &v) && std::isfinite(v)) { int x = (int)(long long)v; memcpy(out + o, &x, 4); } };
    putI("tick", 8); putF("pitch", 0xC); putF("yaw", 0x10); putF("roll", 0x14); putF("forward", 0x18); putF("side", 0x1C); putF("up", 0x20);
    if (UcGetNum(L, t, "buttons", &v) && std::isfinite(v)) { uint32_t b = (uint32_t)(long long)v; memcpy(out + 0x24, &b, 4); }
    if (UcGetNum(L, t, "impulse", &v) && std::isfinite(v)) out[0x28] = (uint8_t)(int)v;
    putI("weapon", 0x2C); putI("subtype", 0x30); putI("seed", 0x34);
    if (UcGetNum(L, t, "mousedx", &v) && std::isfinite(v)) { short x = (short)(int)v; memcpy(out + 0x38, &x, 2); }
    if (UcGetNum(L, t, "mousedy", &v) && std::isfinite(v)) { short x = (short)(int)v; memcpy(out + 0x3A, &x, 2); }
    lua_getfield(L, t, "silent"); bool silent = lua_toboolean(L, -1) != 0; lua_pop(L, 1); lua_pop(L, 1);   // silent, then the table
    if (memcmp(out + 8, raw + 8, 0x38) != 0) WrSafe((uptr)cmd + 8, out + 8, 0x38);                        // command_number (+4) is never changed
    return silent ? false : ret;                                                                         // false = the engine does not turn the camera to cmd's angles
}

// ---- Lua helpers ----
static int L_ucmd_seed(lua_State* s) { lua_pushinteger(s, (lua_Integer)(Md5PseudoRandom((uint32_t)luaL_checkinteger(s, 1)) & 0x7FFFFFFFu)); return 1; }
static bool UcCallRandom(const char* name, float lo, float hi, uint32_t seed, float* out) {
    uint8_t fake[0x40] = {}; memcpy(fake + 0x34, &seed, 4);
    __try { ((void(__cdecl*)(void*))g_ucSetSeed)(fake); *out = ((float(__cdecl*)(const char*, float, float, int))g_ucRandFloat)(name, lo, hi, 0); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
static int L_ucmd_shared_random(lua_State* s) {
    const char* name = luaL_checkstring(s, 1); float lo = (float)luaL_checknumber(s, 2), hi = (float)luaL_checknumber(s, 3); uint32_t seed = (uint32_t)luaL_checkinteger(s, 4);
    if (!std::isfinite(lo) || !std::isfinite(hi)) return luaL_error(s, "min and max must be finite");
    if (!g_ucSetSeed || !g_ucRandFloat) {
        uptr a = 0, b = 0;
        if (ScanModule("client.dll", "55 8B EC 8B 45 08 85 C0 75 0C C7 05 ? ? ? ? ? ? ? ? 5D", &a) != 1) { lua_pushnil(s); lua_pushstring(s, "SetPredictionRandomSeed not found"); return 2; }
        // two near-identical functions share this prologue (SharedRandomFloat, then SharedRandomInt); the float one has the lower address
        int n = ScanModule("client.dll", "55 8B EC 83 EC 08 A1 ? ? ? ? 53 56 57 8B 7D 14 8D 4D 14 51 89 7D F8 89 45 FC E8 ? ? ? ? 6A 04 8D 55 FC 52 8D 45 14 50 E8 ? ? ? ? 6A 04 8D 4D F8 51 8D 55 14 52 E8 ? ? ? ? 8B 75 08 56 E8 ? ? ? ? 50 8D 45 14 56 50 E8 ? ? ? ? 8D 4D 14 51 E8 ? ? ? ? 8B 15 ? ? ? ? 8B 5D 14 83 C4 30 83 7A 30 00 74 26", &b);
        if (n < 1 || n > 2) { lua_pushnil(s); lua_pushstring(s, "SharedRandomFloat not found"); return 2; }
        g_ucSetSeed = a; g_ucRandFloat = b; Log("ucmd: SetPredictionRandomSeed %p SharedRandomFloat %p (%d match)", (void*)a, (void*)b, n);
    }
    float r = 0; if (!UcCallRandom(name, lo, hi, seed, &r) || !std::isfinite(r)) { lua_pushnil(s); lua_pushstring(s, "call failed"); return 2; }
    lua_pushnumber(s, r); return 1;
}
static int L_net_fakelag(lua_State* s) {   // net.fakelag(n[, keep_shots=true]) -> true | nil, reason ; n = commands to hold before one is sent, 0..14 (0 = off)
    int n = (int)luaL_checkinteger(s, 1); if (n < 0 || n > 14) return luaL_error(s, "n must be 0..14");
    if (lua_gettop(s) >= 2) FL_NOCHOKE_ON_ATTACK = lua_toboolean(s, 2) != 0;
    if (n > 0) { const char* why = ""; if (!UcEnsureHook(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; } HMODULE he = GetModuleHandleA("engine.dll"); const char* w2 = ""; if (!he || (!g_mmInstalled && !MmCheckBuild((uptr)he, &w2))) { lua_pushnil(s); lua_pushstring(s, w2); return 2; } }
    g_flAmount = n; g_flCount = 0; lua_pushboolean(s, 1); return 1;
}
static int L_net_flstats(lua_State* s) { lua_pushinteger(s, g_flAmount); lua_pushinteger(s, (lua_Integer)g_flChoked); lua_pushinteger(s, (lua_Integer)g_flSent); lua_pushinteger(s, g_flWhy);
    lua_newtable(s); for (int i = 0; i < 8; i++) { lua_pushinteger(s, (lua_Integer)g_flDbg[i]); lua_rawseti(s, -2, i + 1); } return 5; }   // amount, choked, sent, why-it-skipped, {e1,e2,e3,ret rva}   // net.fakelag_stats() -> amount, choked, sent
static const luaL_Reg g_ucFns[] = { { "seed", L_ucmd_seed }, { "shared_random", L_ucmd_shared_random }, { nullptr, nullptr } };   // registered as `ucmd` in luahost.inc
static void UcRegister(lua_State* s) { Reg(s, "ucmd", g_ucFns); lua_getglobal(s, "net"); if (lua_istable(s, -1)) { lua_pushcfunction(s, L_net_fakelag); lua_setfield(s, -2, "fakelag"); lua_pushcfunction(s, L_net_flstats); lua_setfield(s, -2, "fakelag_stats"); } lua_pop(s, 1); }
