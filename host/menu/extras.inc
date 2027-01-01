// extras.inc — trace.* (line of sight against the map) and game.mods_online(on).  Offline / -insecure only.
//
// trace.line(x1,y1,z1, x2,y2,z2 [, mask]) -> fraction, startsolid, endx, endy, endz, surface material name, surface props index
// trace.visible(x1,y1,z1, x2,y2,z2)       -> true when nothing in the map blocks the line (entities are ignored: only brushes, displacements, static props)
//   Calls IEngineTrace::TraceRay of the engine ("EngineTraceClient003"). Layout checked in IDA on engine.dll build 0x6AFCB59C:
//     CEngineTrace vtable slot 5 = TraceRay(Ray_t*, mask, ITraceFilter*, trace_t*), engine.dll RVA 0x1797A0 (thiscall, 4 stack args)
//     Ray_t (SDK layout): start @0, delta @0x10, startoffset @0x20, extents @0x30, worldaxis* @0x40, IsRay @0x44, IsSwept @0x45
//     trace_t: startpos @0, endpos @0xC, plane @0x18, fraction @0x2C, contents @0x30, allsolid @0x36, startsolid @0x37
//     ITraceFilter: slot 0 ShouldHitEntity(IHandleEntity*, int), slot 1 GetTraceType() (the engine compares it with 2 = entities only)
//   The filter here refuses every entity, so the result is the world only. Default mask 0x400B = MASK_SOLID_BRUSHONLY (solid | window | grate | moveable).
//   The address of TraceRay is compared with the expected RVA before every first use; another build -> it refuses and says why.
//
// game.mods_online(on): Heaven's "Enable Mods Online". It patches ONE byte of engine.dll, at RVA 0x5596F, inside CBaseClientState::ProcessServerInfo:
//   `movzx ecx, byte ptr [edi+5Dh]` (the "vanilla" key of the OnLevelLoadingServerInfo UI event) becomes `[edi+5Eh]`. Original byte 0x5D, patched 0x5E.
//   Checked before writing (the three bytes in front must be 0F B6 4F, the byte must be 0x5D or already 0x5E). What it changes on screen was not verified.
static void* g_trace = nullptr;
typedef void (__thiscall* TrRay_t)(void*, void*, unsigned, void*, void*);
static bool __fastcall TrShould(void*, void*, void*, int) { return false; }
static int __fastcall TrType(void*, void*) { return 0; }
static void* g_trFiltVt[2] = { (void*)TrShould, (void*)TrType };
static struct { void** vt; } g_trFilter = { g_trFiltVt };

static bool TrEnsure(const char** why) {
    if (g_trace) return true;
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) { *why = "engine.dll not loaded"; return false; }
    auto ci = (CreateInterfaceFn)GetProcAddress(he, "CreateInterface"); if (!ci) { *why = "engine CreateInterface missing"; return false; }
    void* t = ci("EngineTraceClient003", nullptr); if (!t) { *why = "EngineTraceClient003 not found"; return false; }
    void** vt = VT(t); if (!vt || (uptr)vt[5] != (uptr)he + 0x1797A0) { *why = "TraceRay not where expected (other engine.dll build)"; return false; }
    g_trace = t; Log("trace: EngineTraceClient003 at %p, TraceRay %p", t, vt[5]); return true;
}
// POD only (SEH)
static bool TrRun(const float* a, const float* b, unsigned mask, float* out, char* surf = nullptr, int* props = nullptr) {
    __declspec(align(16)) uint8_t ray[0x50]; __declspec(align(16)) uint8_t tr[0x140];
    memset(ray, 0, sizeof ray); memset(tr, 0, sizeof tr);
    float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    memcpy(ray, a, 12); memcpy(ray + 0x10, d, 12);
    ray[0x44] = 1; ray[0x45] = (d[0] != 0 || d[1] != 0 || d[2] != 0) ? 1 : 0;
    __try { ((TrRay_t)VT(g_trace)[5])(g_trace, ray, mask, &g_trFilter, tr); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    float fr; memcpy(&fr, tr + 0x2C, 4); if (!(fr >= 0.f && fr <= 1.f)) return false;
    out[0] = fr; out[1] = tr[0x37] ? 1.f : 0.f; out[2] = tr[0x36] ? 1.f : 0.f; memcpy(out + 3, tr + 0x0C, 12);
    if (surf) { surf[0] = 0; uptr np = 0; memcpy(&np, tr + 0x3C, 4); if (np) RdStr(np, surf, 48); }   // trace_t.surface.name: the material of the face that was hit
    if (props) { short sp = 0; memcpy(&sp, tr + 0x40, 2); *props = sp; }
    return true;
}
static int TrLua(lua_State* s, bool visible) {
    float a[3], b[3]; for (int i = 0; i < 3; i++) { a[i] = (float)luaL_checknumber(s, 1 + i); b[i] = (float)luaL_checknumber(s, 4 + i); }
    for (int i = 0; i < 3; i++) if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || fabsf(a[i]) > 65536.f || fabsf(b[i]) > 65536.f) return luaL_error(s, "coordinates must be finite and within +-65536");
    unsigned mask = (unsigned)luaL_optinteger(s, 7, 0x400B);
    const char* why = ""; if (!TrEnsure(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; }
    float o[6]; char sn[48] = {}; int sp = 0; if (!TrRun(a, b, mask, o, sn, &sp)) { lua_pushnil(s); lua_pushstring(s, "trace failed"); return 2; }
    if (visible) { lua_pushboolean(s, o[0] >= 0.999f && o[1] == 0.f); return 1; }
    lua_pushnumber(s, o[0]); lua_pushboolean(s, o[1] != 0.f); lua_pushnumber(s, o[3]); lua_pushnumber(s, o[4]); lua_pushnumber(s, o[5]); lua_pushstring(s, sn); lua_pushinteger(s, sp); return 7;
}

// trace.entity(i, x1,y1,z1, x2,y2,z2 [, mask]) -> fraction, hitgroup, hitbox | nil, reason
//   IEngineTrace::ClipRayToEntity (vtable slot 3, engine.dll RVA 0x179E0.. see below): the ray is clipped against ONE entity's collision model, including its hitboxes when
//   mask has CONTENTS_HITBOX (0x40000000). Default mask 0x46004003 = MASK_SHOT. fraction < 1 means the ray hits that entity. hitgroup: 1 head, 2 chest, 3 stomach, 4 left arm,
//   5 right arm, 6 left leg, 7 right leg (0 = none). trace_t layout after the base fields: hitgroup @0x44, hitbox @0x50 (checked against a live bot, see docs).
//   CEngineTrace slot 3 is a 4-argument wrapper that fetches the entity's collideable and calls slot 4 ClipRayToCollideable; its address is compared before the first use.
typedef void (__thiscall* TrClip_t)(void*, void*, unsigned, void*, void*);
static bool TrRunEnt(void* entity, const float* a, const float* b, unsigned mask, float* out) {   // POD only
    __declspec(align(16)) uint8_t ray[0x50]; __declspec(align(16)) uint8_t tr[0x140];
    memset(ray, 0, sizeof ray); memset(tr, 0, sizeof tr);
    float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
    memcpy(ray, a, 12); memcpy(ray + 0x10, d, 12); ray[0x44] = 1; ray[0x45] = 1;
    __try { ((TrClip_t)VT(g_trace)[3])(g_trace, ray, mask, entity, tr); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    float fr; memcpy(&fr, tr + 0x2C, 4); if (!(fr >= 0.f && fr <= 1.f)) return false;
    int hg, hb; memcpy(&hg, tr + 0x44, 4); memcpy(&hb, tr + 0x50, 4);
    out[0] = fr; out[1] = (float)hg; out[2] = (float)hb; return true;
}
static int L_trace_entity(lua_State* s) {
    int i = (int)luaL_checkinteger(s, 1); float a[3], b[3];
    for (int k = 0; k < 3; k++) { a[k] = (float)luaL_checknumber(s, 2 + k); b[k] = (float)luaL_checknumber(s, 5 + k); if (!std::isfinite(a[k]) || !std::isfinite(b[k]) || fabsf(a[k]) > 65536.f || fabsf(b[k]) > 65536.f) return luaL_error(s, "coordinates must be finite and within +-65536"); }
    unsigned mask = (unsigned)luaL_optinteger(s, 8, 0x46004003);
    const char* why = ""; if (!TrEnsure(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; }
    void** vt = VT(g_trace); HMODULE he = GetModuleHandleA("engine.dll");
    if (!vt || (uptr)vt[3] != (uptr)he + 0x1779E0 || (uptr)vt[4] != (uptr)he + 0x17A030) { lua_pushnil(s); lua_pushstring(s, "ClipRayToEntity not where expected (other engine.dll build)"); return 2; }
    if (!EngIn() || i < 1 || i >= 2048) { lua_pushnil(s); lua_pushstring(s, "not in a map or bad index"); return 2; }
    uptr e = EntOf(i); if (!e) { lua_pushnil(s); lua_pushstring(s, "no such client entity"); return 2; }
    float o[3]; if (!TrRunEnt((void*)e, a, b, mask, o)) { lua_pushnil(s); lua_pushstring(s, "trace failed"); return 2; }
    lua_pushnumber(s, o[0]); lua_pushinteger(s, (lua_Integer)o[1]); lua_pushinteger(s, (lua_Integer)o[2]); return 3;
}
static int L_trace_line(lua_State* s) { return TrLua(s, false); }
static int L_trace_visible(lua_State* s) { return TrLua(s, true); }
static const luaL_Reg g_trFns[] = { { "line", L_trace_line }, { "visible", L_trace_visible }, { "entity", L_trace_entity }, { nullptr, nullptr } };

static int L_game_mods_online(lua_State* s) {
    bool on = lua_toboolean(s, 1) != 0;
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) { lua_pushnil(s); lua_pushstring(s, "engine.dll not loaded"); return 2; }
    uptr a = (uptr)he + 0x5596F; uint8_t pre[3] = {}, cur = 0;
    if (!RdSafe(a - 3, pre, 3) || pre[0] != 0x0F || pre[1] != 0xB6 || pre[2] != 0x4F || !RdSafe(a, &cur, 1) || (cur != 0x5D && cur != 0x5E)) { lua_pushnil(s); lua_pushstring(s, "the instruction is not where expected (other engine.dll build)"); return 2; }
    uint8_t want = on ? 0x5E : 0x5D; DWORD old;
    if (cur != want) { if (!VirtualProtect((void*)a, 1, PAGE_EXECUTE_READWRITE, &old)) { lua_pushnil(s); lua_pushstring(s, "could not unprotect"); return 2; }
        *(volatile uint8_t*)a = want; VirtualProtect((void*)a, 1, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)a, 1); Log("mods_online: %s", on ? "patched (0x5E)" : "restored (0x5D)"); }
    lua_pushboolean(s, on); return 1;
}
static bool g_blurEnabled = false; static float g_blurAmount = 0.30f;   // game.menu_blur(on[, amount]): the blurred backdrop of the menu (ui_menu.inc); amount 0..1, 1 = strong, default 0.3
static int L_game_menu_blur(lua_State* s) { g_blurEnabled = lua_toboolean(s, 1) != 0; if (lua_gettop(s) >= 2) { float a = (float)luaL_checknumber(s, 2); g_blurAmount = a < 0.f ? 0.f : a > 1.f ? 1.f : a; } lua_pushboolean(s, g_blurEnabled); lua_pushnumber(s, g_blurAmount); return 2; }
// view.thirdperson(on[, forward, right, up]) -> true | nil, reason: Heaven's third person, in the two parts Heaven has.
//  1. The client's own CInput functions CAM_ToThirdPerson (client.dll RVA 0x12DE30, CInput vtable slot 32) and CAM_ToFirstPerson (0x12DEA0, slot 33), called with ECX = g_pInput
//     (*(client.dll + 0x6E2F04)): they flip the camera flag, which draws your own model and hides the viewmodel. L4D2 has no "thirdperson" console command.
//  2. A hook of ClientMode::OverrideView (vtable slot 19, as Heaven's hook sub_100FE740): after the game fills the CViewSetup (origin @60, angles @72) the camera is moved to
//     origin - forward * F + right * R + up * U, cut short by a world trace (mask 0x400B) so it does not end inside a wall.
// view.camera_offset(forward, right, up) changes the three numbers while it is on. The first bytes of both functions and the vtable slots are compared with what IDA showed before calling.
static int CallThis(uptr fn, uptr self) { __try { ((void(__fastcall*)(void*, void*))fn)((void*)self, nullptr); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
// Heaven also calls client.dll +0x488F0 (C_BaseEntity::UpdateVisibility, "c_baseentity.cpp") on the local player every frame while its third person is on: after the camera flag flips the game must
// decide again whether your own model is drawn; without it only the viewmodel arms showed. The local player is *(client.dll + 0x726BD8).
static int CallVis(uptr fn, uptr self) { __try { ((void(__fastcall*)(void*, void*))fn)((void*)self, nullptr); return 1; } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; } }
static void TpVisibility() {
    HMODULE hc = GetModuleHandleA("client.dll"); if (!hc) return; uptr fn = (uptr)hc + 0x488F0, lp = 0; static const uint8_t sig[8] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x2C, 0xA1, 0x70 }; uint8_t cur[8] = {};
    static int logs; bool ok = RdSafe(fn, cur, 8) && memcmp(cur, sig, 8) == 0 && RdSafe((uptr)hc + 0x726BD8, &lp, 4) && lp;
    if (logs < 3) { logs++; Log("thirdperson: UpdateVisibility %s (fn %p bytes %02x %02x %02x local %p)", ok ? "callable" : "NOT callable", (void*)fn, cur[0], cur[1], cur[2], (void*)lp); }
    if (!ok) return; int r = CallVis(fn, lp); if (logs < 4 && !r) { logs = 4; Log("thirdperson: UpdateVisibility faulted"); }
}
static bool g_tpOn = false; static float g_tpF = 120.f, g_tpR = 0.f, g_tpU = 0.f; static void* g_tpOrig = nullptr; static void** g_tpSlot = nullptr; static bool g_tpHooked = false;
typedef void(__thiscall* OvView_t)(void*, void*);
static void TpMove(void* vs) {   // POD + SEH only
    float o[3], a[3]; if (!RdSafe((uptr)vs + 60, o, 12) || !RdSafe((uptr)vs + 72, a, 12)) return;
    for (int i = 0; i < 3; i++) if (!std::isfinite(o[i]) || !std::isfinite(a[i])) return;
    float p = a[0] * 0.01745329252f, y = a[1] * 0.01745329252f, sp = sinf(p), cp = cosf(p), sy = sinf(y), cy = cosf(y);
    float F[3] = { cp * cy, cp * sy, -sp }, R[3] = { sy, -cy, 0 }, U[3] = { sp * cy, sp * sy, cp };
    float cam[3]; for (int i = 0; i < 3; i++) cam[i] = o[i] - F[i] * g_tpF + R[i] * g_tpR + U[i] * g_tpU;
    const char* why = ""; if (TrEnsure(&why)) { float t[6]; if (TrRun(o, cam, 0x400B, t) && t[0] < 1.f) { float k = t[0] * 0.92f; for (int i = 0; i < 3; i++) cam[i] = o[i] + (cam[i] - o[i]) * k; } }
    __try { memcpy((void*)((uptr)vs + 60), cam, 12); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
static const char* TpCam(bool on);
static void __fastcall hkOverrideView(void* self, void*, void* vs) { Guard g; ((OvView_t)g_tpOrig)(self, vs); if (g_tpOn && vs) { TpCam(true); TpVisibility(); TpMove(vs); } }   // Heaven calls CAM_ToThirdPerson EVERY frame before UpdateVisibility: the game resets the camera flag on its own

static bool TpHook(const char** why) {
    if (g_tpHooked) return true;
    uptr hit = 0; if (ScanModule("client.dll", "89 04 B5 ? ? ? ? E8", &hit) != 1) { *why = "ClientMode signature not found exactly once in client.dll"; return false; }
    uint32_t arr = 0, cm = 0, vt = 0, fn = 0; HMODULE hc = GetModuleHandleA("client.dll");
    if (!RdSafe(hit + 3, &arr, 4) || !RdSafe(arr, &cm, 4) || !cm || !RdSafe(cm, &vt, 4) || !RdSafe(vt + 4 * 19, &fn, 4)) { *why = "could not read the ClientMode object"; return false; }
    MODULEINFO mi; if (!hc || !GetModuleInformation(GetCurrentProcess(), hc, &mi, sizeof mi) || fn < (uptr)mi.lpBaseOfDll || fn >= (uptr)mi.lpBaseOfDll + mi.SizeOfImage) { *why = "ClientMode::OverrideView is not inside client.dll"; return false; }
    if (!Hook((void**)vt, 19, (void*)hkOverrideView, &g_tpOrig, &g_tpSlot)) { *why = "could not hook the vtable slot"; return false; }
    g_tpHooked = true; Log("thirdperson: ClientMode %#x OverrideView %#x hooked", cm, fn); return true;
}
static const char* TpCam(bool on) {   // CAM_ToThirdPerson / CAM_ToFirstPerson; nullptr = done, else the reason
    HMODULE hc = GetModuleHandleA("client.dll"); if (!hc) return "client.dll not loaded";
    static const uint8_t to3[8] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C, 0x56, 0x6A }, to1[8] = { 0x6A, 0xFF, 0xE8, 0x39, 0x36, 0x00, 0x00, 0x33 };
    uptr a = (uptr)hc + (on ? 0x12DE30 : 0x12DEA0); uint8_t cur[8] = {}; if (!RdSafe(a, cur, 8) || memcmp(cur, on ? to3 : to1, 8) != 0) return "the camera function is not where expected (other client.dll build)";
    uptr inp = 0; if (!RdSafe((uptr)hc + 0x6E2F04, &inp, 4) || !inp) return "g_pInput is not set yet (load a map first)";
    uptr vt = 0, slot = 0; if (!RdSafe(inp, &vt, 4) || !vt || !RdSafe(vt + (on ? 32 : 33) * 4, &slot, 4) || slot != a) return "CInput vtable does not point at the camera function (other build)";
    return CallThis(a, inp) ? nullptr : "the call faulted";
}
static int L_view_thirdperson(lua_State* s) {
    bool on = lua_toboolean(s, 1) != 0; const char* why = "";
    if (lua_gettop(s) >= 4) { g_tpF = (float)luaL_checknumber(s, 2); g_tpR = (float)luaL_checknumber(s, 3); g_tpU = (float)luaL_checknumber(s, 4); }
    if (on && !TpHook(&why)) { lua_pushnil(s); lua_pushstring(s, why); return 2; }
    const char* e = TpCam(on); if (e) { lua_pushnil(s); lua_pushstring(s, e); return 2; }
    g_tpOn = on; TpVisibility(); lua_pushboolean(s, on); return 1;
}
static int L_view_camera_offset(lua_State* s) { g_tpF = (float)luaL_checknumber(s, 1); g_tpR = (float)luaL_checknumber(s, 2); g_tpU = (float)luaL_checknumber(s, 3); return 0; }
// view.no_visual_recoil(on) -> true | nil, reason: Heaven's "Remove Visual Recoil" (sub_100FE4E0). It hooks C_BasePlayer::CalcPlayerView (client.dll, found by the signature
// 55 8B EC 83 EC 1C 53 56 8B F1 8B 0D ? ? ? ? 8B 01 8B 50 38 57 FF D2 84 C0 75 0D, thiscall(player, eyeOrigin&, eyeAngles&, fov&)): for the local player the
// netvar m_vecPunchAngle is set to 0 while the game computes the camera and put back afterwards, so the screen does not kick but the punch itself (which the server uses) is untouched.
static bool g_nvrOn = false, g_nvrHooked = false; static uptr g_nvrFn = 0; static uint8_t* g_nvrTramp = nullptr; static int g_nvrOff = -1;
typedef void(__thiscall* Cpv_t)(void*, void*, void*, void*);
static bool NvrZero(uptr a, float* save) { __try { memcpy(save, (void*)a, 12); float z[3] = { 0, 0, 0 }; memcpy((void*)a, z, 12); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static void NvrPut(uptr a, const float* save) { __try { memcpy((void*)a, save, 12); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
static void __fastcall hkCalcPlayerView(void* self, void*, void* a, void* b, void* c) {
    Guard g; float save[3]; bool zeroed = false; uptr pa = 0;
    if (g_nvrOn && g_nvrOff > 0 && self && EngIn() && (uptr)self == EntOf(EngLocal())) { pa = (uptr)self + g_nvrOff; zeroed = NvrZero(pa, save); }
    ((Cpv_t)g_nvrTramp)(self, a, b, c);
    if (zeroed) NvrPut(pa, save);
}
static int L_view_no_visual_recoil(lua_State* s) {
    bool on = lua_toboolean(s, 1) != 0;
    if (on && !g_nvrHooked) {
        uptr hit = 0; if (ScanModule("client.dll", "55 8B EC 83 EC 1C 53 56 8B F1 8B 0D ? ? ? ? 8B 01 8B 50 38 57 FF D2 84 C0 75 0D", &hit) != 1) { lua_pushnil(s); lua_pushstring(s, "CalcPlayerView signature not found exactly once"); return 2; }
        static const uint8_t pro[8] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C, 0x53, 0x56 }; uint8_t cur[8]; if (!RdSafe(hit, cur, 8) || memcmp(cur, pro, 8)) { lua_pushnil(s); lua_pushstring(s, "CalcPlayerView prologue differs"); return 2; }
        if (!NetvarOffset("CTerrorPlayer", "m_vecPunchAngle", &g_nvrOff)) { lua_pushnil(s); lua_pushstring(s, "m_vecPunchAngle not found"); return 2; }
        g_nvrTramp = (uint8_t*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE); if (!g_nvrTramp) { lua_pushnil(s); lua_pushstring(s, "no memory for the trampoline"); return 2; }
        memcpy(g_nvrTramp, pro, 8); g_nvrTramp[8] = 0xE9; int32_t back = (int32_t)((hit + 8) - ((uptr)g_nvrTramp + 13)); memcpy(g_nvrTramp + 9, &back, 4); FlushInstructionCache(GetCurrentProcess(), g_nvrTramp, 16);
        DWORD old; if (!VirtualProtect((void*)hit, 8, PAGE_EXECUTE_READWRITE, &old)) { lua_pushnil(s); lua_pushstring(s, "could not unprotect CalcPlayerView"); return 2; }
        uint8_t patch[8] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90 }; int32_t rel = (int32_t)((uptr)&hkCalcPlayerView - (hit + 5)); memcpy(patch + 1, &rel, 4); memcpy((void*)hit, patch, 8);
        VirtualProtect((void*)hit, 8, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)hit, 8); g_nvrFn = hit; g_nvrHooked = true; Log("no_visual_recoil: CalcPlayerView %p hooked", (void*)hit);
    }
    g_nvrOn = on; lua_pushboolean(s, on); return 1;
}
static void NvrRemove() { g_nvrOn = false; if (!g_nvrHooked) return; static const uint8_t pro[8] = { 0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x1C, 0x53, 0x56 }; DWORD old; if (VirtualProtect((void*)g_nvrFn, 8, PAGE_EXECUTE_READWRITE, &old)) { memcpy((void*)g_nvrFn, pro, 8); VirtualProtect((void*)g_nvrFn, 8, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)g_nvrFn, 8); } g_nvrHooked = false; Log("no_visual_recoil: CalcPlayerView restored"); }
// game.script_menu(on) -> bool: release the mouse for the script menu (a Lua script draws it with ui.*) without opening the Volt panel; the cursor and clicks go to ImGui until it is switched off or Insert is pressed
static int L_game_script_menu(lua_State* s) { bool on = lua_toboolean(s, 1) != 0; g_scriptMenu = on; if (!on && g_panel) { lua_pushboolean(s, 1); return 1; } if (on) g_panel = false; OpenMenu(on); lua_pushboolean(s, g_open.load()); return 1; }
static void ExtrasRegister(lua_State* s) { lua_getglobal(s, "view"); lua_pushcfunction(s, L_view_thirdperson); lua_setfield(s, -2, "thirdperson"); lua_pushcfunction(s, L_view_camera_offset); lua_setfield(s, -2, "camera_offset"); lua_pushcfunction(s, L_view_no_visual_recoil); lua_setfield(s, -2, "no_visual_recoil"); lua_pop(s, 1); Reg(s, "trace", g_trFns); lua_getglobal(s, "game"); lua_pushcfunction(s, L_game_mods_online); lua_setfield(s, -2, "mods_online"); lua_pushcfunction(s, L_game_menu_blur); lua_setfield(s, -2, "menu_blur"); lua_pushcfunction(s, L_game_script_menu); lua_setfield(s, -2, "script_menu"); lua_pop(s, 1); }
static void ExtrasRemove() {   // on Unload: put the byte back, give the camera back
    NvrRemove();
    if (g_tpOn) { g_tpOn = false; TpCam(false); } if (g_tpHooked) { Restore(g_tpSlot, g_tpOrig); g_tpHooked = false; }
    HMODULE he = GetModuleHandleA("engine.dll"); if (!he) return; uptr a = (uptr)he + 0x5596F; uint8_t cur = 0, pre[3] = {};
    if (RdSafe(a - 3, pre, 3) && pre[0] == 0x0F && pre[1] == 0xB6 && pre[2] == 0x4F && RdSafe(a, &cur, 1) && cur == 0x5E) { DWORD old; if (VirtualProtect((void*)a, 1, PAGE_EXECUTE_READWRITE, &old)) { *(volatile uint8_t*)a = 0x5D; VirtualProtect((void*)a, 1, old, &old); FlushInstructionCache(GetCurrentProcess(), (void*)a, 1); Log("mods_online: restored on unload"); } }
}
