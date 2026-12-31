// net.multimove(n): run the engine's CL_Move n extra times every frame (offline / -insecure only).
//
// This is the technique a known L4D2 cheat uses for "rapid fire" and "speedhack": every extra CL_Move builds one more user command
// with the current buttons, so a single frame sends (n + 1) commands to the server and the player's own clock runs (n + 1) times faster.
// Found by static analysis (see docs/ARCHITECTURE.md 8n):
//   CL_Move            engine.dll + 0x7D120   cdecl(float accumulated_extra_samples, bool bFinalTick), only caller is 0x18C5F0
//   client state       *(engine.dll + 0x4268EC) + 8   ("cl"); netchannel = *(cl + 16); choked-command count = cl + 0x4A48
//   per extra call the reference cheat also writes netchan+0x10 = -1, netchan+0x1C = 255 (choked-packet counter) and the choked count = n
//
// Safety: it refuses to install unless engine.dll is EXACTLY the build this was verified against (build stamp, image size, the bytes of
// CL_Move's first instructions, the call to the client-state getter and the global it reads). The 9 bytes it overwrites are three
// position-independent instructions, copied to a trampoline. Install, set and remove all run on the game thread (Lua runs there),
// which is the only thread that calls CL_Move, so the patch is never executed half-written. Removed on Unload.
static const uint32_t kEngStamp = 0x6AFCB59C, kEngImage = 0x73F000;
static const uint32_t kClMoveRva = 0x7D120, kClGetterRva = 0x82CA0, kClGlobalRva = 0x4268EC;
static const uint8_t  kClMovePrologue[9] = { 0x55, 0x8B, 0xEC, 0x81, 0xEC, 0x9C, 0x00, 0x00, 0x00 };   // push ebp; mov ebp,esp; sub esp,9Ch

static uptr g_mmFn = 0, g_mmClGlobal = 0;
static uint8_t* g_mmTramp = nullptr;
static void* g_mmOrig = nullptr;                    // trampoline entry, called by the stub
static bool g_mmInstalled = false;
static volatile LONG g_mmChokeCap = 14;   // a usercmd packet carries at most 15 new commands (4 bits): a choked count above that makes the server drop the packet
static volatile LONG g_mmExtra = 0, g_mmLeft = 0, g_mmWrites = 1, g_mmForceFire = 0, g_mmLuaOnce = 0, g_mmFrameId = 0;   // ForceFire: the fire bit is set natively on every command; LuaOnce: Lua sees only the first command of a frame, the others copy its result
static const int kMmMax = 100;   // Heaven's slider goes 1..100

// Same state writes the reference cheat does before every extra call. Each one is a guarded store.
static void __cdecl MmPrepare() {
    if (!g_mmWrites) return;
    uint32_t clp = 0; if (!RdSafe(g_mmClGlobal, &clp, 4) || !clp) return;
    uptr cl = (uptr)clp + 8; uint32_t nc = 0; if (!RdSafe(cl + 16, &nc, 4) || !nc) return;
    SafeWrite32(nc + 0x10, 0xFFFFFFFFu); SafeWrite32(nc + 0x1C, 255); SafeWrite32(cl + 0x4A48, (uint32_t)(g_mmExtra < g_mmChokeCap ? g_mmExtra : g_mmChokeCap));
}

// Entered in place of CL_Move. Stack at entry: [esp] return, [esp+4] float, [esp+8] bool. All registers are saved and restored around the
// extra calls because CL_Move reads ebx/edi (compiler-chosen inputs) and we must hand it the same register state every time.
static volatile LONG g_mmBump = 0;   // added to the outgoing sequence number once per burst: the server counts the gap (minus the choked value we write) as dropped commands, and AdjustPlayerTimeBase rewinds the player's clock by that many ticks before it runs the burst
static void __cdecl MmBump() {
    LONG k = g_mmBump; if (k == 0) return;
    uint32_t clp = 0; if (!RdSafe(g_mmClGlobal, &clp, 4) || !clp) return;
    uint32_t nc = 0; if (!RdSafe((uptr)clp + 8 + 16, &nc, 4) || !nc) return;
    uint32_t v = 0; if (!RdSafe(nc + 8, &v, 4)) return;
    SafeWrite32(nc + 8, v + (uint32_t)k);
}
// Heaven's normal rapid fire, copied: `value` calls of CL_Move in total, before each one netchan+0x10 = -1, netchan+0x1C = 255 and the choked-command count = value (NOT capped), and CL_RunPrediction (engine.dll + 0x80DA0, no arguments) after each one.
static volatile LONG g_mmHeaven = 0, g_mmNoWrites = 0; static void* g_mmPredFn = nullptr;
static bool UcEnsureHook(const char** why);   // usercmd.inc
// ---- Heaven's SPEEDHACK bookkeeping (its CreateMove hook sub_10101180 + RunCommand wrapper sub_100FFAA0) ----
// The first command of every burst remembers how many extra commands follow it (g_hvRing[command_number % 150]); the prediction (CPrediction::RunCommand, vtable slot 18,
// client.dll RVA 0x17B4D0, player + 5324 = m_nTickBase) then runs that command with the tick base moved back by that count, so the client's own clock advances one tick per
// frame instead of one per command (this is what keeps weapons and movement prediction from running ahead). On the same first command Heaven also stores
// (interp * count + 1) * frametime in the local player (+16) and copies it into the interpolation amount (+36) of every interpolated variable (vector at +24, count at +36):
// the local player's own position is smoothed over the whole burst instead of jumping.
static bool HvWr(uptr a, const void* v, size_t n) { __try { memcpy((void*)a, v, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static int g_hvRing[150]; static volatile LONG g_hvFirst = 0, g_hvCount = 0; static float g_hvInterp = 1.0f; static volatile LONG g_hvShiftOn = 1;
static void** g_hvSlot = nullptr; static void* g_hvOrig = nullptr; static bool g_hvHooked = false;
typedef void(__thiscall* RunCmd_t)(void*, void*, void*, void*);
static void __fastcall hkRunCmd(void* self, void*, void* player, void* ucmd, void* mh) {
    Guard g;
    if (player && ucmd && g_mmHeaven && g_mmNoWrites) { uint32_t num = 0; int tb = 0; if (RdSafe((uptr)ucmd + 4, &num, 4) && num) { int sh = g_hvRing[num % 150]; if (g_hvShiftOn && sh > 0 && RdSafe((uptr)player + 5324, &tb, 4)) { uint32_t nv = (uint32_t)(tb - sh); HvWr((uptr)player + 5324, &nv, 4); } } }
    ((RunCmd_t)g_hvOrig)(self, player, ucmd, mh);
}
static void HvSmooth(uint32_t cmdnum) {
    if (!g_cl) return; uint32_t lp = 0, gl = 0; if (!RdSafe(g_cl + 0x726BD8, &lp, 4) || !lp || !RdSafe(g_cl + 0x6C49A8, &gl, 4) || !gl) return;
    float ft = 0; if (!RdSafe(gl + 28, &ft, 4) || !(ft > 0.f && ft < 1.f)) return;
    float v = ft; if (g_mmHeaven && g_mmNoWrites) v = (g_hvInterp * (float)g_hvCount + 1.0f) * ft;
    HvWr(lp + 16, &v, 4); HvWr(lp + 20, &cmdnum, 4);
    uint32_t vec = 0; int n = 0; if (!RdSafe(lp + 24, &vec, 4) || !vec || !RdSafe(lp + 36, &n, 4) || n < 0 || n > 256) return;
    for (int i = 0; i < n; i++) { uint32_t w = 0; if (RdSafe(vec + 12 * i + 8, &w, 4) && w) HvWr(w + 36, &v, 4); }
}
static bool HvInstall(const char** why) {
    if (g_hvHooked) return true;
    HMODULE hc = GetModuleHandleA("client.dll"); if (!hc) { *why = "client.dll not loaded"; return false; }
    auto ci = (CreateInterfaceFn)GetProcAddress(hc, "CreateInterface"); void* pred = ci ? ci("VClientPrediction001", nullptr) : nullptr; if (!pred) { *why = "VClientPrediction001 not found"; return false; }
    void** vt = VT(pred); if (!vt || (uptr)vt[18] != (uptr)hc + 0x17B4D0) { *why = "CPrediction::RunCommand not where expected (other client.dll build)"; return false; }
    if (!Hook(vt, 18, (void*)hkRunCmd, &g_hvOrig, &g_hvSlot)) { *why = "could not hook RunCommand"; return false; }
    g_hvHooked = true; Log("speedhack: CPrediction::RunCommand %p hooked", g_hvOrig); return true;
}
static void HvRemove() { if (!g_hvHooked) return; Restore(g_hvSlot, g_hvOrig); g_hvHooked = false; Log("speedhack: RunCommand restored"); }
static void __cdecl MmPrepareH() {
    if (g_mmNoWrites) return;
    uint32_t clp = 0; if (!RdSafe(g_mmClGlobal, &clp, 4) || !clp) return;
    uptr cl = (uptr)clp + 8; uint32_t nc = 0; if (!RdSafe(cl + 16, &nc, 4) || !nc) return;
    SafeWrite32(nc + 0x10, 0xFFFFFFFFu); SafeWrite32(nc + 0x1C, 255); SafeWrite32(cl + 0x4A48, (uint32_t)g_mmExtra);
}
static void __cdecl MmPredict() { if (!g_mmPredFn) return; __try { ((void (__cdecl*)())g_mmPredFn)(); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static volatile LONG g_mmRunNow = 0;
static volatile LONG g_mmGateHz = 0;   // the extra commands run at most this many times per second (the server consumes a fixed number of commands per tick, running them every frame only costs CPU)
static LONG __cdecl MmGate() {
    static LARGE_INTEGER freq = {}, last = {}; LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LONG hz = g_mmGateHz; if (hz <= 0) { g_mmRunNow = 1; return 1; }
    long long gap = freq.QuadPart / hz; if (now.QuadPart - last.QuadPart >= gap * 90 / 100) { last = now; g_mmRunNow = 1; return 1; }
    g_mmRunNow = 0; return 0;
}
__declspec(naked) static void MmStub() {
    __asm {
        mov eax, g_mmExtra
        test eax, eax
        jle pass
        cmp g_mmHeaven, 0
        jne heaven
        pushad                      // frame: edi esi ebp esp ebx edx ecx eax | ret | arg1 | arg2
        call MmGate
        test eax, eax
        jz skipx
        inc g_mmFrameId
        mov eax, g_mmExtra
        mov g_mmLeft, eax
        call MmBump
    again:
        call MmPrepare
        mov edi, [esp]
        mov esi, [esp + 4]
        mov ebp, [esp + 8]
        mov ebx, [esp + 16]
        push dword ptr [esp + 40]   // arg2
        push dword ptr [esp + 40]   // arg1 (the offset moved by the first push)
        call g_mmOrig
        add esp, 8
        dec g_mmLeft
        jnz again
    skipx:
        popad
    pass:
        jmp g_mmOrig                // the real call, with the caller's own registers and stack
    heaven:
        pushad
        mov eax, g_mmExtra
        mov g_mmLeft, eax
        mov g_hvCount, eax
        mov g_hvFirst, 1
        call MmBump
    hagain:
        call MmPrepareH
        mov edi, [esp]
        mov esi, [esp + 4]
        mov ebp, [esp + 8]
        mov ebx, [esp + 16]
        push dword ptr [esp + 40]
        push dword ptr [esp + 40]
        call g_mmOrig
        add esp, 8
        call MmPredict
        dec g_mmLeft
        jnz hagain
        popad
        ret
    }
}

static bool MmCheckBuild(uptr eng, const char** why) {
    IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS nt;
    if (!RdSafe(eng, &dos, sizeof dos) || dos.e_magic != IMAGE_DOS_SIGNATURE) { *why = "engine.dll header unreadable"; return false; }
    if (!RdSafe(eng + dos.e_lfanew, &nt, sizeof nt)) { *why = "engine.dll header unreadable"; return false; }
    if (nt.FileHeader.TimeDateStamp != kEngStamp || nt.OptionalHeader.SizeOfImage != kEngImage) { *why = "engine.dll is not the build this was verified against"; return false; }
    uint8_t pro[9]; if (!RdSafe(eng + kClMoveRva, pro, 9) || memcmp(pro, kClMovePrologue, 9)) { *why = "CL_Move prologue differs (already hooked by something else?)"; return false; }
    uint8_t call[5]; if (!RdSafe(eng + kClMoveRva + 0x14, call, 5) || call[0] != 0xE8) { *why = "CL_Move call layout differs"; return false; }
    int32_t rel; memcpy(&rel, call + 1, 4);
    if ((uptr)(eng + kClMoveRva + 0x14 + 5 + rel) != eng + kClGetterRva) { *why = "client-state getter not where expected"; return false; }
    uint8_t g[5]; uint32_t addr; if (!RdSafe(eng + kClGetterRva, g, 5) || g[0] != 0xA1) { *why = "client-state getter differs"; return false; }
    memcpy(&addr, g + 1, 4);
    if (addr != (uint32_t)(eng + kClGlobalRva)) { *why = "client-state global not where expected"; return false; }
    return true;
}

static bool MmInstall(const char** why) {
    if (g_mmInstalled) return true;
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) { *why = "engine.dll not loaded"; return false; }
    uptr eng = (uptr)he;
    if (!MmCheckBuild(eng, why)) return false;
    g_mmFn = eng + kClMoveRva; g_mmClGlobal = eng + kClGlobalRva;
    g_mmTramp = (uint8_t*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_mmTramp) { *why = "could not allocate the trampoline"; return false; }
    memcpy(g_mmTramp, kClMovePrologue, 9);
    g_mmTramp[9] = 0xE9; int32_t back = (int32_t)((g_mmFn + 9) - ((uptr)g_mmTramp + 14)); memcpy(g_mmTramp + 10, &back, 4);
    FlushInstructionCache(GetCurrentProcess(), g_mmTramp, 16);
    g_mmOrig = g_mmTramp;

    DWORD old; if (!VirtualProtect((void*)g_mmFn, 9, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(g_mmTramp, 0, MEM_RELEASE); g_mmTramp = nullptr; *why = "could not unprotect CL_Move"; return false; }
    uint8_t patch[9] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90 };
    int32_t rel = (int32_t)((uptr)&MmStub - (g_mmFn + 5)); memcpy(patch + 1, &rel, 4);
    memcpy((void*)g_mmFn, patch, 9);
    VirtualProtect((void*)g_mmFn, 9, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)g_mmFn, 9);
    g_mmInstalled = true; Log("multimove: CL_Move hooked at %p, trampoline %p", (void*)g_mmFn, (void*)g_mmTramp);
    return true;
}

static void MmRemove() {
    g_mmExtra = 0; g_mmHeaven = 0; HvRemove();
    if (!g_mmInstalled) return;
    DWORD old; if (VirtualProtect((void*)g_mmFn, 9, PAGE_EXECUTE_READWRITE, &old)) {
        memcpy((void*)g_mmFn, kClMovePrologue, 9); VirtualProtect((void*)g_mmFn, 9, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)g_mmFn, 9);
    }
    g_mmInstalled = false; Log("multimove: CL_Move restored");
    // the trampoline is left allocated on purpose: it costs 64 bytes and removes any chance of freeing code something still returns into
}

// net.multimove(n[, writes[, force_fire[, lua_once]]]) -> true, n | nil, reason     n = 0 turns it off (the hook stays installed but passes straight through)
//   force_fire: every command of the frame gets the fire button natively (no Lua per command). lua_once: on('createmove') callbacks run for the first command of the frame only and the angles / movement / buttons they produced are copied to the other commands of that frame (n + 1 Lua calls become 1).
static int L_net_multimove(lua_State* s) {
    int n = (int)luaL_checkinteger(s, 1);
    if (n < 0 || n > kMmMax) return luaL_error(s, "n must be between 0 and %d", kMmMax);
    if (n == 0 && g_mmHeaven) { lua_pushboolean(s, 1); lua_pushinteger(s, 0); return 2; }   // net.multimove(0) from another script must not switch off a running net.heaven; turn that one off with net.heaven(0)
    if (lua_gettop(s) >= 2) g_mmWrites = lua_toboolean(s, 2) ? 1 : 0;
    if (lua_gettop(s) >= 6) { int hz = (int)luaL_checkinteger(s, 6); if (hz < 0) hz = 0; if (hz > 1000) hz = 1000; g_mmGateHz = hz; }
    if (lua_gettop(s) >= 5) { int cap = (int)luaL_checkinteger(s, 5); if (cap < 0) cap = 0; if (cap > 100) cap = 100; g_mmChokeCap = cap; }
    if (lua_gettop(s) >= 7) { int b = (int)luaL_checkinteger(s, 7); if (b < 0) b = 0; if (b > 2000) b = 2000; g_mmBump = b; }
    g_mmHeaven = 0; g_mmForceFire = lua_gettop(s) >= 3 && lua_toboolean(s, 3) ? 1 : 0; g_mmLuaOnce = lua_gettop(s) >= 4 && lua_toboolean(s, 4) ? 1 : 0;
    if (n > 0 && !g_mmInstalled) { const char* why = ""; if (!MmInstall(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; } }
    g_mmExtra = n; lua_pushboolean(s, 1); lua_pushinteger(s, n); return 2;
}
// net.state() -> { installed, extra, writes, cl, netchan, choked_cmds, nc10, nc1c } | nil   read-only diagnostics
static int L_net_state(lua_State* s) {
    lua_newtable(s);
    lua_pushboolean(s, g_mmInstalled); lua_setfield(s, -2, "installed");
    lua_pushinteger(s, g_mmExtra); lua_setfield(s, -2, "extra");
    lua_pushboolean(s, g_mmWrites); lua_setfield(s, -2, "writes");
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) return 1;
    uptr glob = (uptr)he + kClGlobalRva; uint32_t clp = 0;
    if (!RdSafe(glob, &clp, 4) || !clp) return 1;
    uptr cl = (uptr)clp + 8; uint32_t nc = 0, v = 0;
    lua_pushinteger(s, (lua_Integer)cl); lua_setfield(s, -2, "cl");
    if (RdSafe(cl + 0x4A48, &v, 4)) { lua_pushinteger(s, (int)v); lua_setfield(s, -2, "choked_cmds"); }
    if (RdSafe(cl + 16, &nc, 4) && nc) {
        lua_pushinteger(s, (lua_Integer)nc); lua_setfield(s, -2, "netchan");
        if (RdSafe(nc + 0x10, &v, 4)) { lua_pushinteger(s, (int)v); lua_setfield(s, -2, "nc10"); }
        if (RdSafe(nc + 0x1C, &v, 4)) { lua_pushinteger(s, (int)v); lua_setfield(s, -2, "nc1c"); }
    }
    return 1;
}
// net.bump(k) -> old, new | nil   adds k to the netchannel's outgoing sequence number (netchan+8). The server reads the gap as k dropped packets and rewinds this player's clock by k ticks (AdjustPlayerTimeBase counts dropped commands); a following multimove burst of k commands brings the clock back to the real tick, so the weapon timers never end up ahead of it. This is the "recharge" half of Heaven's Polaris double tap.
static int L_net_bump(lua_State* s) {
    int k = (int)luaL_checkinteger(s, 1); if (k < -2000 || k > 2000) return luaL_error(s, "k must be between -2000 and 2000");
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) return 0;
    uint32_t clp = 0; if (!RdSafe((uptr)he + kClGlobalRva, &clp, 4) || !clp) return 0;
    uint32_t nc = 0; if (!RdSafe((uptr)clp + 8 + 16, &nc, 4) || !nc) return 0;
    uint32_t v = 0; if (!RdSafe(nc + 8, &v, 4)) return 0;
    SafeWrite32(nc + 8, v + (uint32_t)k); lua_pushinteger(s, (int)v); lua_pushinteger(s, (int)(v + (uint32_t)k)); return 2;
}
// net.heaven(value) -> true | nil, reason    Heaven's rapid fire loop (see MmPrepareH). value 0 = off. Uses the same CL_Move hook as net.multimove (do not use both at once).
static int L_net_heaven(lua_State* s) {
    int v = (int)luaL_checkinteger(s, 1); if (v < 0 || v > 100) return luaL_error(s, "value must be between 0 and 100");
    { int b = (int)luaL_optinteger(s, 2, 0); if (b < 0) b = 0; if (b > 2000) b = 2000; g_mmBump = b; }
    g_mmNoWrites = lua_toboolean(s, 3) ? 1 : 0; g_hvInterp = (float)luaL_optnumber(s, 4, 1.0); g_hvShiftOn = lua_isnone(s, 5) ? 1 : lua_toboolean(s, 5);   // third argument true: Heaven's SPEEDHACK variant (no netchannel writes, only CL_Move + CL_RunPrediction)
    if (v > 0) {
        if (!g_mmInstalled) { const char* why = ""; if (!MmInstall(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; } }
        if (!g_mmPredFn) { HMODULE he = GetModuleHandleA("engine.dll"); uint8_t pro[4]; if (!he || !RdSafe((uptr)he + 0x80DA0, pro, 4) || pro[0] != 0x55 || pro[1] != 0x8B || pro[2] != 0xEC) { lua_pushnil(s); lua_pushstring(s, "CL_RunPrediction not where expected"); return 2; } g_mmPredFn = (void*)((uptr)he + 0x80DA0); }
        if (g_mmNoWrites) { const char* why2 = ""; if (!HvInstall(&why2)) { lua_pushnil(s); lua_pushstring(s, why2); return 2; } if (!UcEnsureHook(&why2)) { lua_pushnil(s); lua_pushstring(s, why2); return 2; } }
        g_mmHeaven = 1; g_mmForceFire = 0; g_mmLuaOnce = 0; g_mmExtra = v;
    } else { g_mmExtra = 0; g_mmHeaven = 0; }
    lua_pushboolean(s, 1); return 1;
}
static const luaL_Reg g_netFns[] = { { "heaven", L_net_heaven }, { "multimove", L_net_multimove }, { "state", L_net_state }, { "bump", L_net_bump }, { nullptr, nullptr } };   // registered as `net` in luahost.inc
