// Player-only movement speed multiplier, found by reverse engineering (see docs/05-speed.md).
//
// SERVER (server.dll build 0x982000/0x6AFCCCA0): CTerrorPlayer::UpdateMaxSpeed at RVA 0x30CE40 (a virtual, slot found via RTTI, 518 in this build) calls the
//   non-virtual GetPlayerMaxSpeed and stores the result in m_flMaxspeed (this+0x1FFC), which replicates to the client. Hook: run the original, then scale that
//   field for the local player only. Player identity = entity handle at this+232, index = handle & 0xFFF (L4D2 uses 12 entity bits).
// CLIENT (client.dll build 0x963000/0x6AFCCCAB): C_TerrorPlayer::GetPlayerMaxSpeed at RVA 0x26ADD0 (virtual, slot 341 here). Returns the same base value
//   (220 for a survivor); scaled for the local player so client prediction agrees with the server (no rubber banding).
// Both functions are located by signature + RTTI at runtime; the server field offsets are only used when the server.dll build identity matches.
static std::atomic<float> g_speedMul{ 1.0f };
static std::atomic<int> g_localIdx{ 0 };
struct SpeedPatch { void** slot; void* orig; };
static std::vector<SpeedPatch> g_spPatches; static std::atomic<bool> g_spSrv{ false }, g_spCli{ false }, g_spStop{ false }; static std::atomic<bool> g_spDone{ false };
static void* g_origSrv; static void* g_origCli;

typedef void(__thiscall* SrvUpd_t)(void*);
static void __fastcall hkSrvUpd(void* self, void*) {
    Guard g; ((SrvUpd_t)g_origSrv)(self);
    float m = g_speedMul; if (m == 1.0f) return;
    uptr s = (uptr)self; uint32_t h = 0; float cur = 0;
    if (!Rd(s + 232, h) || h == 0xFFFFFFFFu || (int)(h & 0xFFF) != g_localIdx || g_localIdx <= 0) return;
    if (!Rd(s + 8188, cur) || !std::isfinite(cur) || cur < 1.f || cur > 2000.f) return;     // only touch something that looks like a real max speed
    float nv = cur * m; if (nv > 2000.f) nv = 2000.f; uint32_t b; memcpy(&b, &nv, 4); SafeWrite32(s + 8188, b);
}
typedef float(__thiscall* CliMax_t)(void*);
static float __fastcall hkCliMax(void* self, void*) {
    Guard g; float r = ((CliMax_t)g_origCli)(self); float m = g_speedMul; int li = g_localIdx;
    if (m != 1.0f && li > 0 && (uptr)self == EntOf(li) && std::isfinite(r) && r > 0.f && r < 2000.f) { r *= m; if (r > 2000.f) r = 2000.f; }
    return r;
}

static int PatchClasses(rz::Image& im, uptr base, unsigned funcRva, const char* const* classes, int n, void* hook, void** origOut, const char* tag) {
    int patched = 0; uptr fnAbs = base + funcRva;
    for (int c = 0; c < n; c++) for (unsigned vt : im.RttiVtables(classes[c])) {
        int slot = im.SlotOf(vt, funcRva); if (slot < 0) continue;
        void** sl = (void**)(base + vt + 4 * slot); if ((uptr)*sl != fnAbs) continue; DWORD o;
        if (!VirtualProtect(sl, 4, PAGE_READWRITE, &o)) continue; *origOut = (void*)fnAbs; *sl = hook; VirtualProtect(sl, 4, o, &o);
        g_spPatches.push_back({ sl, (void*)fnAbs }); patched++; Log("speed(%s): %s vtable %#x slot %d patched", tag, classes[c], vt, slot);
    }
    return patched;
}
static void InstallSpeedClient() {
    HMODULE h = GetModuleHandleA("client.dll"); if (!h || g_spCli) return; rz::Image im; if (!InitImage(im, h)) return;
    if (!(im.Build() == rz::BuildId{ 0x963000, 0x6AFCCCAB })) { Log("speed: client.dll build differs from the one analysed, client hook skipped"); g_spCli = true; return; }
    rz::Pattern p; p.Parse("55 8B EC 83 EC 10 56 8B F1 8B 06 8B 90 C0"); auto m = im.Scan(p, 4);
    if (m.size() != 1) { Log("speed: client GetPlayerMaxSpeed signature matched %zu times, skipped", m.size()); g_spCli = true; return; }
    static const char* cls[] = { ".?AVC_TerrorPlayer@@", ".?AVC_SurvivorBot@@", ".?AVC_Tank@@", ".?AVC_Boomer@@", ".?AVC_Smoker@@", ".?AVC_Hunter@@", ".?AVC_Charger@@", ".?AVC_Spitter@@", ".?AVC_Jockey@@" };
    int n = PatchClasses(im, (uptr)h, m[0], cls, 9, (void*)hkCliMax, &g_origCli, "client"); g_spCli = true; Log("speed: client hook patched %d vtable(s)", n);
}
static void InstallSpeedServer() {
    HMODULE h = GetModuleHandleA("server.dll"); if (!h || g_spSrv) return; rz::Image im; if (!InitImage(im, h)) return;
    if (!(im.Build() == rz::BuildId{ 0x982000, 0x6AFCCCA0 })) { Log("speed: server.dll build differs from the one analysed (field offsets would be wrong), server hook skipped"); g_spSrv = true; return; }
    rz::Pattern p; p.Parse("55 8B EC 51 56 8B F1 E8 ? ? ? ? D9 55 FC D9 86"); auto m = im.Scan(p, 4);
    if (m.size() != 1) { Log("speed: server UpdateMaxSpeed signature matched %zu times, skipped", m.size()); g_spSrv = true; return; }
    static const char* cls[] = { ".?AVCTerrorPlayer@@", ".?AV?$NextBotPlayer@VCTerrorPlayer@@@@", ".?AVSurvivorBot@@", ".?AVBossZombiePlayerBot@@", ".?AVBoomer@@", ".?AVCharger@@", ".?AVHunter@@", ".?AVJockey@@", ".?AVSmoker@@", ".?AVSpitter@@", ".?AVTank@@" };
    int n = PatchClasses(im, (uptr)h, m[0], cls, 11, (void*)hkSrvUpd, &g_origSrv, "server"); g_spSrv = true; Log("speed: server hook patched %d vtable(s)", n);
}
static DWORD WINAPI SpeedInstallThread(LPVOID) {
    for (int i = 0; i < 1200 && !g_spStop && !(g_spSrv && g_spCli); i++) { InstallSpeedClient(); InstallSpeedServer(); if (!(g_spSrv && g_spCli)) Sleep(100); }
    g_spDone = true; return 0;
}
static void SpeedStart() { CloseHandle(CreateThread(nullptr, 0, SpeedInstallThread, nullptr, 0, nullptr)); }
static void SpeedRestore() {   // game thread (teardown): put the original function pointers back
    g_speedMul = 1.0f; g_spStop = true;
    for (auto& p : g_spPatches) { DWORD o; if (VirtualProtect(p.slot, 4, PAGE_READWRITE, &o)) { *p.slot = p.orig; VirtualProtect(p.slot, 4, o, &o); } } g_spPatches.clear();
}
