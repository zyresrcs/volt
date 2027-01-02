// L4D2Lua internal test menu (x86). Offline / self-hosted use only.
// Purpose: in-game test bench for docs/04 items still open (render thread, in-map ConCommand, level change, W2S) and for
// the offline resolver on LIVE modules. Touches: CHLClient vtable slots 20/34, D3D9 Present/Reset vtable slots, the game
// WndProc, 1 ConCommand it registers, and (only after layout verification) cl_mouseenable. Everything is restored on Unload.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <d3d9.h>
#include <share.h>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <atomic>
#include <mutex>
#include <deque>
#include <string>
#include <vector>
#include "../resolver/resolver.hpp"
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx9.h"
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "psapi.lib")
#include <psapi.h>
typedef uintptr_t uptr;

// ---------------- logging ----------------
static FILE* g_log; static HMODULE g_self; static std::mutex g_logMx; static std::deque<std::string> g_lines;
static void Log(const char* f, ...) {
    char b[768]; va_list a; va_start(a, f); _vsnprintf_s(b, sizeof b, _TRUNCATE, f, a); va_end(a);
    std::lock_guard<std::mutex> l(g_logMx);
    char t[800]; _snprintf_s(t, sizeof t, _TRUNCATE, "[%5lu] %s", GetCurrentThreadId(), b);
    g_lines.push_back(t); if (g_lines.size() > 400) g_lines.pop_front();
    if (g_log) { fprintf(g_log, "%s\n", t); fflush(g_log); }
}
static bool SafeRead(const void* p, void* out, size_t n) { __try { memcpy(out, p, n); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
template <class T> static bool Rd(uptr a, T& v) { return SafeRead((void*)a, &v, sizeof(T)); }
static bool SafeWrite32(uptr a, uint32_t v) { __try { *(volatile uint32_t*)a = v; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }
static bool RdStr(uptr a, char* out, size_t n) { for (size_t i = 0; i < n - 1; i++) { char c; if (!Rd(a + i, c)) return false; out[i] = c; if (!c) return true; if ((unsigned char)c < 32 || (unsigned char)c > 126) return false; } out[n - 1] = 0; return true; }
static bool InitImage(rz::Image& im, void* b) { __try { return im.Init(b); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; } }

// ---------------- globals ----------------
typedef void* (*CreateInterfaceFn)(const char*, int*);
typedef int  (__thiscall* I_t)(void*);
typedef bool (__thiscall* B_t)(void*);
typedef void* (__thiscall* P_t)(void*);
typedef void* (__thiscall* PS_t)(void*, const char*);
typedef void (__thiscall* VP_t)(void*, void*);
typedef void (__thiscall* VF_t)(void*, float*);
typedef void* (__thiscall* CtorFn)(void*, const char*, void*, const char*, int, void*);
static void** VT(void* o) { void** v = nullptr; Rd((uptr)o, v); return v; }

static uptr g_cl, g_en, g_vs;
static void *g_hl, *g_eng, *g_cvar, *g_entlist; static void** g_hlvt;
static void *g_origFSN, *g_origCM, *g_origPresent, *g_origReset;
static void** g_slotFSN, **g_slotCM, **g_slotPresent, **g_slotReset;
static uptr g_ctor;
static std::atomic<long> g_inflight{0};
static std::atomic<bool> g_panel{false}, g_scriptMenu{false};   // g_panel: the Volt panel (Insert) is shown; g_scriptMenu: a Lua script asked for the mouse (game.script_menu). g_open = either one: cursor released and input captured
static std::atomic<bool> g_open{false}, g_unload{false}, g_renderDown{false}, g_gameDown{false}, g_unloading{false};
static std::atomic<bool> g_reqResolver{false}, g_reqGame{false}, g_resolverBusy{false};
static DWORD g_tidInit, g_tidFSN, g_tidCM, g_tidPresent, g_tidCmd, g_tidWnd, g_tidFSNother, g_tidPresentOther;
static long g_fsnCalls, g_cmCalls, g_presentCalls, g_swapCalls, g_presentOffThread;
static WNDPROC g_origWndProc; static bool g_imInit;
struct Guard { Guard() { g_inflight++; } ~Guard() { g_inflight--; } };
struct PThread { DWORD tid; long total, recent; }; static PThread g_pt[8]; static int g_ptn; static std::atomic<DWORD> g_renderTid{0}; static std::mutex g_renderMx;


struct Row { std::string name; bool pass; std::string detail; };
static std::mutex g_rowMx; static std::vector<Row> g_resolverRows, g_gameRows;
static void AddRow(std::vector<Row>& v, const char* name, bool pass, const char* f, ...) {
    char b[512]; va_list a; va_start(a, f); _vsnprintf_s(b, sizeof b, _TRUNCATE, f, a); va_end(a);
    std::lock_guard<std::mutex> l(g_rowMx); v.push_back({ name, pass, b }); Log("%s %s : %s", pass ? "PASS" : "FAIL", name, b);
}

// ---------------- live snapshot written by the game thread ----------------
struct Live { bool inGame = false, connected = false; int local = 0, maxcl = 0, hp = 0, team = 0; float org[3] = {}, ang[3] = {}, m[16] = {}; bool matOk = false; };
struct Marker { int idx, hp; float org[3]; };
static std::mutex g_liveMx; static Live g_live; static std::vector<Marker> g_markers;
struct Transition { long frame; bool inGame; bool vtSame, fsnHookIntact, cmHookIntact, entlistSame; int local; uptr ent; };
static std::vector<Transition> g_trans; static bool g_lastIn; static long g_transCount;
static bool g_w2s = false;

// ---------------- cvar helper: cl_mouseenable (layout verified before any write) ----------------
static uptr g_mouseCvar; static bool g_mouseVerified; static int g_mouseSaved = 1;
static void VerifyMouseCvar() {
    void* c = ((PS_t)VT(g_cvar)[10])(g_cvar, "cl_mouseenable"); g_mouseCvar = (uptr)c; g_mouseVerified = false;
    if (!c) { Log("cl_mouseenable not found"); return; }
    uptr nm = 0, parent = 0; char s[64] = ""; float fv = -1; int nv = -1;
    Rd(g_mouseCvar + 0xC, nm); RdStr(nm, s, sizeof s); Rd(g_mouseCvar + 0x1C, parent); Rd(g_mouseCvar + 0x2C, fv); Rd(g_mouseCvar + 0x30, nv);
    g_mouseVerified = !strcmp(s, "cl_mouseenable") && parent == g_mouseCvar && nv == (int)fv && (nv == 0 || nv == 1);
    Log("cl_mouseenable obj=%p name='%s' parent=%p fValue=%.2f nValue=%d -> layout %s", c, s, (void*)parent, fv, nv, g_mouseVerified ? "VERIFIED" : "NOT verified (will not write)");
}
static void SetMouseEnable(int v) {
    if (!g_mouseVerified) return; uint32_t fbits; float f = (float)v; memcpy(&fbits, &f, 4);
    SafeWrite32(g_mouseCvar + 0x2C, fbits); SafeWrite32(g_mouseCvar + 0x30, (uint32_t)v);
}
static HWND g_hwnd;
static void OpenMenu(bool open) {
    if (open == g_open) return;
    if (open) { ClipCursor(nullptr); int nv = 1; Rd(g_mouseCvar + 0x30, nv); g_mouseSaved = nv; SetMouseEnable(0); } else SetMouseEnable(g_mouseSaved);
    g_open = open; Log("menu %s", open ? "opened" : "closed");
}

// ---------------- ConCommand ----------------
alignas(16) static unsigned char g_cmdMem[0x40];
static void __cdecl CmdCb(const void* cc) {
    g_tidCmd = GetCurrentThreadId(); int argc = 0; uptr a1 = 0; char buf[64] = "";
    Rd((uptr)cc, argc); Rd((uptr)cc + 0x40C, a1); if (argc > 1 && a1) RdStr(a1, buf, sizeof buf);
    Log("CMD l4d2menu argc=%d arg1='%s' inGame=%d (callback tid %lu)", argc, buf, ((B_t)VT(g_eng)[26])(g_eng), g_tidCmd);
    if (!strcmp(buf, "unload")) g_unload = true; else { bool o = !g_open; g_panel = o; g_scriptMenu = false; OpenMenu(o); }
}

// ---------------- resolver checks on the LIVE modules (pure memory reads; runs on a worker) ----------------
static rz::BuildId kClientBuild = { 0x963000, 0x6AFCCCAB }, kEngineBuild = { 0x73F000, 0x6AFCB59C };
static DWORD WINAPI ResolverWorker(LPVOID) {
    { std::lock_guard<std::mutex> l(g_rowMx); g_resolverRows.clear(); }
    auto& R = g_resolverRows; DWORD t0 = GetTickCount();
    static rz::Image cl, en, vs;
    bool ok1 = InitImage(cl, (void*)g_cl), ok2 = InitImage(en, (void*)g_en), ok3 = InitImage(vs, (void*)g_vs);
    AddRow(R, "live images parsed", ok1 && ok2 && ok3, "client=%d engine=%d vstdlib=%d (reloc table readable in memory)", ok1, ok2, ok3);
    if (!(ok1 && ok2 && ok3)) { g_resolverBusy = false; return 0; }
    AddRow(R, "build identity client", cl.Build() == kClientBuild, "size=%#x ts=%#x", cl.sizeOfImage, cl.timestamp);
    AddRow(R, "build identity engine", en.Build() == kEngineBuild, "size=%#x ts=%#x", en.sizeOfImage, en.timestamp);
    struct F { const char* n; const char* sig; int slot; unsigned rva; const char* str; } fs[] = {
        { "CreateMove", "55 8B EC 51 56 6A 00 6A 01 8D 4D FF E8 ? ? ? ? 8B 35 ? ? ? ?", 20, 0xA8B30, nullptr },
        { "FrameStageNotify", "55 8B EC 83 EC 18 8B 0D ? ? ? ? ? ? ? 75 08 89 35 ? ? ? ? ? ?", 34, 0xB1C70, "CHLClient::FrameStageNotify" },
        { "ConCommand_ctor", "55 8B EC 8B 45 0C 53 33 DB 56 8B F1 8B 4D 18 80 4E 20 02 89 46 18 8A 46 20", -1, 0x3D3830, nullptr } };
    for (auto& f : fs) {
        rz::FuncSpec s; s.name = f.n; s.sig = f.sig; s.rttiClass = nullptr; s.slot = -1;   /* live vtable slots 20/34 hold our hooks, so the rtti tier is checked separately below */ s.str = f.str; s.pinnedRva = f.rva; s.pinnedBuild = kClientBuild;
        auto all = rz::ResolveAllTiers(cl, s); std::string d; bool agree = true; unsigned first = 0;
        for (auto& t : all) { d += std::string(rz::TierName(t.tier)) + (t.ok ? "=ok " : "=no "); if (t.ok) { if (!first) first = t.rva; else if (t.rva != first) agree = false; } }
        void* live = f.slot == 20 ? g_origCM : f.slot == 34 ? g_origFSN : (void*)(g_cl + f.rva);   // original pointers, the live slot holds our hook
        bool liveOk = first && (uptr)live == g_cl + first;
        AddRow(R, f.n, agree && liveOk && first == f.rva, "%srva=%#x tiers agree=%d matches live vtable/ptr=%d", d.c_str(), first, agree, liveOk);
    }
    // interfaces: CreateInterface result must be among the registration-scan candidates
    struct I { rz::Image* im; uptr base; HMODULE mod; const char* name; void* obj; } is[] = {
        { &cl, g_cl, (HMODULE)g_cl, "VClient016", g_hl }, { &cl, g_cl, (HMODULE)g_cl, "VClientEntityList003", g_entlist },
        { &en, g_en, (HMODULE)g_en, "VEngineClient013", g_eng }, { &vs, g_vs, (HMODULE)g_vs, "VEngineCvar007", g_cvar } };
    for (auto& i : is) {
        auto m = i.im->ScanInterfaces(); auto it = m.find(i.name); bool in = false; size_t n = it == m.end() ? 0 : it->second.size();
        if (n) for (auto& c : it->second) if (i.base + c.instance == (uptr)i.obj) in = true;
        std::string cls = i.im->VtableClass((unsigned)((uptr)VT(i.obj) - i.base));
        AddRow(R, (std::string("iface ") + i.name).c_str(), in, "candidates=%zu live instance in scan=%d rtti=%s", n, in, cls.c_str());
    }
    auto v = cl.RttiVtables(".?AVCHLClient@@"); bool vok = v.size() == 1 && g_cl + v[0] == (uptr)g_hlvt;
    AddRow(R, "RTTI CHLClient == live vtable", vok, "vtables=%zu slots=%u", v.size(), v.empty() ? 0 : cl.VtableSlots(v[0]));
    { bool slotsOk = g_slotFSN == &g_hlvt[34] && g_slotCM == &g_hlvt[20] && vok; auto vt = v.empty() ? 0u : v[0];
      AddRow(R, "rtti slots hold our hooks", slotsOk, "slot34=%p slot20=%p (vtable shows %u code slots before the first hooked slot, expected 20)", (void*)g_slotFSN, (void*)g_slotCM, vt ? cl.VtableSlots(vt) : 0u); }
    AddRow(R, "resolver total time", true, "%lu ms", GetTickCount() - t0);
    g_resolverBusy = false; return 0;
}

// ---------------- game-thread checks / snapshot ----------------
static bool FindOff(uptr table, const char* want, int depth, int* out) {
    if (depth > 8 || !table) return false; uptr props; int n; if (!Rd(table, props) || !Rd(table + 4, n) || n < 0 || n > 4096) return false;
    for (int i = 0; i < n; i++) { uptr p = props + 0x3C * i, nm, dt; int type, off; if (!Rd(p, nm) || !Rd(p + 4, type) || !Rd(p + 0x28, dt) || !Rd(p + 0x2C, off)) return false;
        char s[96]; if (RdStr(nm, s, sizeof s) && !strcmp(s, want) && type != 6) { *out = off; return true; }
        if (type == 6 && dt) { int sub; if (FindOff(dt, want, depth + 1, &sub)) { *out = off + sub; return true; } } }
    return false;
}
static uptr EntOf(int idx) { uptr net = 0; Rd(g_cl + 0x74A574 + 0x28 + (uptr)idx * 8, net); return net ? net - 8 : 0; }
static uptr GetClientClass(void** nv, uptr net) { __try { return (uptr)((P_t)nv[1])((void*)net); } __except (1) { return 0; } }
static void GameChecks() {   // game thread only
    { std::lock_guard<std::mutex> l(g_rowMx); g_gameRows.clear(); } auto& R = g_gameRows;
    bool in = ((B_t)VT(g_eng)[26])(g_eng); int lp = ((I_t)VT(g_eng)[12])(g_eng), mc = ((I_t)VT(g_eng)[21])(g_eng);
    AddRow(R, "engine state", true, "IsInGame=%d local=%d maxclients=%d (tid %lu)", in, lp, mc, GetCurrentThreadId());
    if (!in) { AddRow(R, "need a map", false, "load a level, then press Run game checks again"); return; }
    uptr ent = EntOf(lp), net = ent ? ent + 8 : 0; uptr cc = 0; void** nv = VT((void*)net);
    if (nv) cc = GetClientClass(nv, net);
    char nm[96] = ""; uptr np = 0, rt = 0; Rd(cc + 8, np); RdStr(np, nm, sizeof nm); Rd(cc + 0xC, rt);
    AddRow(R, "local ClientClass", !strcmp(nm, "CTerrorPlayer"), "'%s' recvtable=%p", nm, (void*)rt);
    struct { const char* n; int dump; } t[] = { {"m_iHealth",0xEC},{"m_fFlags",0xF0},{"m_iTeamNum",0xE4},{"m_vecOrigin",0x124},{"m_lifeState",0x147},{"m_nTickBase",0x14CC},{"m_zombieClass",0x1C90} };
    int good = 0; char bad[200] = ""; for (auto& e : t) { int off = -1; if (FindOff(rt, e.n, 0, &off) && off == e.dump) good++; else { strcat_s(bad, e.n); strcat_s(bad, " "); } }
    AddRow(R, "netvar walker vs dump", good == 7, "%d/7 match %s", good, bad);
    int hp = -1, team = -1; float org[3] = {}; Rd(ent + 0xEC, hp); Rd(ent + 0xE4, team); Rd(ent + 0x124, org);
    AddRow(R, "local values", hp > 0 && team >= 1 && team <= 4 && std::isfinite(org[0]) && (org[0] != 0.f || org[1] != 0.f || org[2] != 0.f), "hp=%d team=%d origin=(%.1f %.1f %.1f)  [origin exactly 0,0,0 fails: run again once spawned]", hp, team, org[0], org[1], org[2]);
    void* f = ((PS_t)VT(g_cvar)[10])(g_cvar, "l4d2menu"); AddRow(R, "ConCommand registered", f == (void*)g_cmdMem, "FindCommandBase=%p", f);
    AddRow(R, "cl_mouseenable layout", g_mouseVerified, g_mouseVerified ? "verified, menu will release the mouse" : "not verified: menu will not write; use keyboard nav");
    AddRow(R, "threads", g_tidFSN && g_tidFSN == g_tidCM, "FSN=%lu CreateMove=%lu Present=%lu ConCommand=%lu", g_tidFSN, g_tidCM, g_tidPresent, g_tidCmd);
}
static void UpdateLive() {   // game thread, every few frames
    Live L; B_t isIn = (B_t)VT(g_eng)[26];
    L.inGame = isIn(g_eng); L.connected = ((B_t)VT(g_eng)[27])(g_eng);
    std::vector<Marker> mk;
    if (L.inGame) {
        L.local = ((I_t)VT(g_eng)[12])(g_eng); L.maxcl = ((I_t)VT(g_eng)[21])(g_eng);
        ((VF_t)VT(g_eng)[19])(g_eng, L.ang);
        uptr e = EntOf(L.local); Rd(e + 0xEC, L.hp); Rd(e + 0xE4, L.team); Rd(e + 0x124, L.org);
        L.matOk = SafeRead((void*)(g_en + 0x601F9C), L.m, sizeof L.m);
        if (g_w2s && L.maxcl > 0 && L.maxcl <= 64) for (int i = 1; i <= L.maxcl; i++) { if (i == L.local) continue; uptr x = EntOf(i); if (!x) continue;
            Marker m{ i, 0, {} }; unsigned char life = 1; Rd(x + 0xEC, m.hp); Rd(x + 0x147, life); if (Rd(x + 0x124, m.org) && life == 0 && m.hp > 0 && std::isfinite(m.org[0])) mk.push_back(m); }
    }
    std::lock_guard<std::mutex> l(g_liveMx); g_live = L; g_markers = mk;
}
static void __fastcall hkFSN(void*, void*, int);
static void __fastcall hkCM(void*, void*, int, float, bool);
static void TrackTransition() {
    bool in = ((B_t)VT(g_eng)[26])(g_eng); if (in == g_lastIn) return; g_lastIn = in; g_transCount++;
    Transition t{ g_fsnCalls, in, VT(g_hl) == g_hlvt, g_slotFSN && *g_slotFSN == (void*)hkFSN, g_slotCM && *g_slotCM == (void*)hkCM, true, 0, 0 };
    if (in) { t.local = ((I_t)VT(g_eng)[12])(g_eng); t.ent = EntOf(t.local); }
    { std::lock_guard<std::mutex> l(g_liveMx); g_trans.push_back(t); }
    Log("LEVEL TRANSITION #%ld inGame=%d chlvtable_same=%d fsn_hook_intact=%d cm_hook_intact=%d local=%d ent=%p", g_transCount, in, t.vtSame, t.fsnHookIntact, t.cmHookIntact, t.local, (void*)t.ent);
}

// ---------------- hooks ----------------
static void Restore(void** slot, void* orig) { if (!slot || *slot == orig) return; DWORD o; if (VirtualProtect(slot, 4, PAGE_READWRITE, &o)) { *slot = orig; VirtualProtect(slot, 4, o, &o); } }
static bool Hook(void** vt, int idx, void* hk, void** orig, void*** slotOut) {
    void** slot = &vt[idx]; DWORD o; *orig = *slot; if (!VirtualProtect(slot, 4, PAGE_READWRITE, &o)) return false; *slot = hk; VirtualProtect(slot, 4, o, &o); *slotOut = slot; return true;
}
static void RemoveCursorHooks(); static void BridgeStop();
static DWORD WINAPI UnloadThread(LPVOID) {
    for (int i = 0; i < 400 && !(g_renderDown && g_gameDown); i++) Sleep(10);
    RemoveCursorHooks(); BridgeStop();
    for (int i = 0; i < 400 && g_inflight.load() > 0; i++) Sleep(10);
    Sleep(400); Log("unloading"); if (g_log) { fclose(g_log); g_log = nullptr; } FreeLibraryAndExitThread(g_self, 0); return 0;
}
// Vtable hook on the game's real device (d3d9 functions themselves are already patched by an overlay, so we do not touch them).
struct Inl { void** slot = nullptr; void* orig = nullptr; };
static Inl g_iPresent, g_iReset, g_iSwap;
static bool InstallVtable(Inl& h, void** vt, int idx, void* hook, const char* nm) {
    void** slot = &vt[idx]; DWORD o; h.orig = *slot; Log("vtable hook %s: slot %p originally -> %p", nm, (void*)slot, h.orig);
    if (!VirtualProtect(slot, 4, PAGE_READWRITE, &o)) return false; *slot = hook; VirtualProtect(slot, 4, o, &o); h.slot = slot; return true;
}
static void UninstallInline(Inl& h) { if (!h.slot) return; DWORD o; if (VirtualProtect(h.slot, 4, PAGE_READWRITE, &o)) { *h.slot = h.orig; VirtualProtect(h.slot, 4, o, &o); } h.slot = nullptr; }
// Readable-before-touch probing (SEH alone would consume guard pages).
static bool Readable(uptr a, size_t n) {
    MEMORY_BASIC_INFORMATION mbi; if (!VirtualQuery((void*)a, &mbi, sizeof mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS | PAGE_NOCACHE)) || mbi.Protect == 0) return false;
    return a + n <= (uptr)mbi.BaseAddress + mbi.RegionSize;
}
static bool RdSafe(uptr a, void* out, size_t n) { return Readable(a, n) && SafeRead((void*)a, out, n); }
// The game's IDirect3DDevice9* lives in a global of shaderapidx9.dll (RVA 0xD3EE8, found in IDA: set by the function that calls
// IDirect3D9::CreateDevice with hardware VP + FPU_PRESERVE). Read it with Readable() checks and validate the vtable before use.
static void** FindGameDeviceVtable(void* dummyQI) {
    HMODULE sa = GetModuleHandleA("shaderapidx9.dll"), d9 = GetModuleHandleA("d3d9.dll"); if (!sa || !d9) { Log("device lookup: shaderapidx9=%p d3d9=%p", sa, d9); return nullptr; }
    uptr d9b = (uptr)d9, d9e = d9b + ((PIMAGE_NT_HEADERS)(d9b + ((PIMAGE_DOS_HEADER)d9b)->e_lfanew))->OptionalHeader.SizeOfImage;
    unsigned sz = ((PIMAGE_NT_HEADERS)((uptr)sa + ((PIMAGE_DOS_HEADER)sa)->e_lfanew))->OptionalHeader.SizeOfImage;
    Log("shaderapidx9.dll base=%p size=%#x", sa, sz); if (sz != 0xF8000 && sz < 0xD4000) Log("WARNING: unexpected shaderapidx9 size");
    uptr dev = 0; if (!RdSafe((uptr)sa + 0xD3EE8, &dev, 4) || dev < 0x10000) { Log("device global is empty/unreadable (dev=%p)", (void*)dev); return nullptr; }
    void** vt = nullptr; if (!RdSafe(dev, &vt, 4) || (uptr)vt < 0x10000) { Log("device %p: vtable unreadable", (void*)dev); return nullptr; }
    auto owner = [](void* p, char* out, size_t n) { HMODULE m = nullptr; strcpy_s(out, n, "?");
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)p, &m) && m) { char full[MAX_PATH]; GetModuleFileNameA(m, full, MAX_PATH); const char* b = strrchr(full, '\\'); strcpy_s(out, n, b ? b + 1 : full); } };
    auto isExec = [](void* p) { MEMORY_BASIC_INFORMATION mbi; return VirtualQuery(p, &mbi, sizeof mbi) && mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)); };
    void* f[3] = {}; const int idx[3] = { 0, 16, 17 }; char ow[3][64];
    for (int i = 0; i < 3; i++) { if (!RdSafe((uptr)vt + idx[i] * 4, &f[i], 4)) { Log("device vtable slot %d unreadable", idx[i]); return nullptr; } owner(f[i], ow[i], 64); }
    char vo[64]; owner((void*)vt, vo, 64);
    Log("game device %p, vtable %p (in %s), QueryInterface=%p (%s) Reset=%p (%s) Present=%p (%s); dummy d3d9 QI=%p", (void*)dev, (void*)vt, vo, f[0], ow[0], f[1], ow[1], f[2], ow[2], dummyQI);
    if (!isExec(f[0]) || !isExec(f[1]) || !isExec(f[2])) { Log("vtable slots do not point to executable code: not a COM device"); return nullptr; }
    (void)d9b; (void)d9e;
    return vt;
}
// ---- cursor hooks (IAT of the game's own modules), same technique as VanityLeft4Dead2: the game can no longer recenter/clip the cursor while the menu is open
struct IatPatch { uptr* slot; uptr orig; };
static std::vector<IatPatch> g_iat;
typedef BOOL(WINAPI* SetCursorPosFn)(int, int); static SetCursorPosFn oSetCursorPos;
typedef BOOL(WINAPI* ClipCursorFn)(const RECT*); static ClipCursorFn oClipCursor;
static BOOL WINAPI hkSetCursorPos(int x, int y) { Guard g; return g_open ? TRUE : oSetCursorPos(x, y); }
static BOOL WINAPI hkClipCursor(const RECT* r) { Guard g; return oClipCursor(g_open ? nullptr : r); }
typedef HCURSOR(WINAPI* SetCursorFn)(HCURSOR); static SetCursorFn oSetCursor;
static HCURSOR WINAPI hkSetCursor(HCURSOR c) { Guard g; return oSetCursor(g_open ? nullptr : c); }
static void IatHook(HMODULE mod, const char* fn, void* hook) {
    uptr base = (uptr)mod; auto dos = (PIMAGE_DOS_HEADER)base; auto nt = (PIMAGE_NT_HEADERS)(base + dos->e_lfanew);
    auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT]; if (!dir.VirtualAddress) return;
    for (auto d = (PIMAGE_IMPORT_DESCRIPTOR)(base + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char*)(base + d->Name), "user32.dll")) continue;
        auto orig = (PIMAGE_THUNK_DATA32)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk)); auto thunk = (PIMAGE_THUNK_DATA32)(base + d->FirstThunk);
        for (; orig->u1.AddressOfData; orig++, thunk++) {
            if (orig->u1.Ordinal & IMAGE_ORDINAL_FLAG32) continue;
            if (strcmp(((PIMAGE_IMPORT_BY_NAME)(base + orig->u1.AddressOfData))->Name, fn)) continue;
            DWORD old; VirtualProtect(&thunk->u1.Function, 4, PAGE_READWRITE, &old);
            g_iat.push_back({ (uptr*)&thunk->u1.Function, (uptr)thunk->u1.Function }); thunk->u1.Function = (DWORD)(uptr)hook; VirtualProtect(&thunk->u1.Function, 4, old, &old); } }
}
static void InstallCursorHooks() {
    HMODULE u = GetModuleHandleA("user32.dll"); oSetCursorPos = (SetCursorPosFn)GetProcAddress(u, "SetCursorPos"); oClipCursor = (ClipCursorFn)GetProcAddress(u, "ClipCursor"); oSetCursor = (SetCursorFn)GetProcAddress(u, "SetCursor");
    HMODULE mods[512]; DWORD need = 0; if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &need)) return;
    for (DWORD i = 0; i < need / sizeof(HMODULE) && i < 512; i++) {
        char path[MAX_PATH]; if (!GetModuleFileNameA(mods[i], path, MAX_PATH) || mods[i] == g_self) continue; _strlwr_s(path); if (!strstr(path, "left 4 dead 2")) continue;
        IatHook(mods[i], "SetCursorPos", (void*)hkSetCursorPos); IatHook(mods[i], "ClipCursor", (void*)hkClipCursor); IatHook(mods[i], "SetCursor", (void*)hkSetCursor); }
    Log("cursor hooks installed (%d imports patched)", (int)g_iat.size());
}
static void RemoveCursorHooks() { for (auto& p : g_iat) { DWORD o; if (VirtualProtect(p.slot, 4, PAGE_READWRITE, &o)) { *p.slot = p.orig; VirtualProtect(p.slot, 4, o, &o); } } g_iat.clear(); }
static bool Project(const float* M, const float* p, float W, float H, ImVec2* out);
#include "speed.inc"
#include "entsv.inc"
#include "svall.inc"   // GENERATED table of every server.dll VScript native (sv.<Class>.<Function>)
#include "multimove.inc"   // net.multimove: extra CL_Move calls per frame (hook removed on Unload)
#include "draw.inc"
#include "ui.inc"
#include "aimview.inc"
#include "input.inc"
#include "luahost.inc"
#include "usercmd.inc"   // on("createmove"): the user command, ucmd.*
#include "bones.inc"    // bone.*: client-side bone positions (any server)
#include "extras.inc"    // trace.*, game.mods_online
#include "chams.inc"
#include "chat.inc"
#include "autoload.inc"   // scripts that load by themselves when you are in a map      // on("chat"): chat lines through a game-event listener (removed on Unload)
typedef void (__thiscall* FSN_t)(void*, int);
static void __fastcall hkFSN(void* self, void*, int stage) {
    Guard g; DWORD t = GetCurrentThreadId(); if (!g_tidFSN) g_tidFSN = t; else if (t != g_tidFSN) g_tidFSNother = t; g_fsnCalls++;
    ((FSN_t)g_origFSN)(self, stage);
    if (stage != 5) return;
    if (g_unload && !g_gameDown) {
        OpenMenu(false); LuaClose(); SpeedRestore(); MmRemove(); UcRemove(); ChRemove(); ExtrasRemove(); ChamsRemove(); Restore(g_slotFSN, g_origFSN); Restore(g_slotCM, g_origCM);
        ((VP_t)VT(g_cvar)[7])(g_cvar, (void*)g_cmdMem); Log("game-side teardown done (hooks restored, command unregistered)"); g_gameDown = true;
        if (!g_imInit && !g_renderDown) { UninstallInline(g_iPresent); UninstallInline(g_iReset); UninstallInline(g_iSwap); g_renderDown = true; Log("render side never started: D3D9 hooks restored from the game thread"); CloseHandle(CreateThread(nullptr, 0, UnloadThread, nullptr, 0, nullptr)); }
        return;
    }
    if (g_gameDown) return;
    TrackTransition(); if (g_fsnCalls % 4 == 0) UpdateLive();
    LuaTick();
    if (g_fsnCalls % 1200 == 0) Log("heartbeat: fsn=%ld createmove=%ld present=%ld swapPresent=%ld imgui=%d open=%d renderTid=%lu offThread=%ld", g_fsnCalls, g_cmCalls, g_presentCalls, g_swapCalls, g_imInit, (int)g_open, (unsigned long)g_renderTid.load(), g_presentOffThread);
    if (g_fsnCalls % 1200 == 0) for (int i = 0; i < g_ptn; i++) Log("  present thread %lu: total=%ld", (unsigned long)g_pt[i].tid, g_pt[i].total);
    if (g_fsnCalls == 1500 && g_presentCalls == 0) Log("WARNING: 1500 frames and Present was never called: the game's device uses a vtable we did not hook");
    if (g_reqGame.exchange(false)) GameChecks();
}
typedef void (__thiscall* CM_t)(void*, int, float, bool);
static void __fastcall hkCM(void* self, void*, int seq, float ft, bool active) { Guard g; if (!g_tidCM) g_tidCM = GetCurrentThreadId(); g_cmCalls++; ((CM_t)g_origCM)(self, seq, ft, active); }

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK hkWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Guard g; g_tidWnd = GetCurrentThreadId();
    if (m == WM_KEYDOWN && w == VK_INSERT && !(l & 0x40000000)) { bool o = !g_open; g_panel = o; g_scriptMenu = false; OpenMenu(o); return 0; }
    if (g_open && g_imInit) {
        ImGui_ImplWin32_WndProcHandler(h, m, w, l);
        switch (m) {   // button releases are passed through so the game never keeps a button stuck
            case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_MOUSEWHEEL: case WM_MOUSEMOVE: case WM_KEYDOWN: case WM_KEYUP:
            case WM_CHAR: case WM_SYSKEYDOWN: case WM_INPUT: return 0;
        }
    }
    return CallWindowProcW(g_origWndProc, h, m, w, l);
}

// ---------------- UI ----------------
static bool Project(const float* M, const float* p, float W, float H, ImVec2* out) {
    float w = M[12] * p[0] + M[13] * p[1] + M[14] * p[2] + M[15]; if (w < 0.01f) return false;
    float x = (M[0] * p[0] + M[1] * p[1] + M[2] * p[2] + M[3]) / w, y = (M[4] * p[0] + M[5] * p[1] + M[6] * p[2] + M[7]) / w;
    *out = ImVec2((1 + x) * 0.5f * W, (1 - y) * 0.5f * H); return true;
}
static void Rows(std::vector<Row>& v) {
    std::lock_guard<std::mutex> l(g_rowMx);
    for (auto& r : v) { ImGui::TextColored(r.pass ? ImVec4(0.4f, 1, 0.4f, 1) : ImVec4(1, 0.4f, 0.4f, 1), "%s", r.pass ? "PASS" : "FAIL"); ImGui::SameLine(); ImGui::TextWrapped("%s: %s", r.name.c_str(), r.detail.c_str()); }
}
#include "ui_menu.inc"   // the Volt menu: blur, sidebar, cards (presentation only)
static void DrawMenu() {
    ImGuiIO& io = ImGui::GetIO(); if (g_open && g_panel) DrawBlurBackdrop(io);   // the whole frame, blurred, behind the menu and under any script drawing
    Live L; std::vector<Marker> mk; { std::lock_guard<std::mutex> l(g_liveMx); L = g_live; mk = g_markers; }
    if (g_w2s && L.inGame && L.matOk) { auto* dl = ImGui::GetBackgroundDrawList();
        for (auto& m : mk) { ImVec2 s; if (Project(L.m, m.org, io.DisplaySize.x, io.DisplaySize.y, &s)) { dl->AddCircleFilled(s, 4, IM_COL32(255, 80, 80, 255)); char t[32]; sprintf_s(t, "#%d hp%d", m.idx, m.hp); dl->AddText(ImVec2(s.x + 6, s.y - 6), IM_COL32(255, 255, 255, 255), t); } } }
    DrawQueuedShapes();   // Lua draw.* queue (draw.inc) — independent of the menu being open
    DrawQueuedUi();       // Lua ui.* queue (ui.inc) — real ImGui widgets, independent of the menu being open
    if (!g_open || !g_panel) return;
    DrawVoltMenu(L, io);
}
typedef HRESULT(__stdcall* Present_t)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
typedef HRESULT(__stdcall* Reset_t)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
static thread_local bool g_inPresent;
static void NotePresent(DWORD t) {   // which thread presents the visible frames? the one with the most recent calls draws the menu
    PThread* p = nullptr; for (int i = 0; i < g_ptn; i++) if (g_pt[i].tid == t) p = &g_pt[i];
    if (!p && g_ptn < 8) { p = &g_pt[g_ptn++]; p->tid = t; p->total = p->recent = 0; } if (!p) return; p->total++; p->recent++;
    static long n; if (!g_renderTid) g_renderTid = t;
    if (++n % 120 == 0) { PThread* best = &g_pt[0]; for (int i = 1; i < g_ptn; i++) if (g_pt[i].recent > best->recent) best = &g_pt[i];
        if (best->tid != g_renderTid) { Log("render thread changed %lu -> %lu (recent present counts)", (unsigned long)g_renderTid.load(), best->tid); g_renderTid = best->tid; }
        for (int i = 0; i < g_ptn; i++) g_pt[i].recent = 0; }
}
static void RenderFrame(IDirect3DDevice9* dev, DWORD t) {
    NotePresent(t);
    if (t != g_renderTid) { g_presentOffThread++; return; }   // only the thread that presents the visible frames draws
    std::unique_lock<std::mutex> rl(g_renderMx, std::try_to_lock); if (!rl.owns_lock()) return;   // ImGui is single-threaded
    if (!g_renderDown) {
        if (g_unload) {
            if (g_imInit) { BlurRelease(); ImGui_ImplDX9_Shutdown(); ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); g_imInit = false; }
            if (g_hwnd && g_origWndProc) SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)g_origWndProc);
            UninstallInline(g_iPresent); UninstallInline(g_iReset); UninstallInline(g_iSwap); Log("render-side teardown done"); g_renderDown = true;
            CloseHandle(CreateThread(nullptr, 0, UnloadThread, nullptr, 0, nullptr));
        } else {
            if (!g_imInit) {
                D3DDEVICE_CREATION_PARAMETERS cp; dev->GetCreationParameters(&cp); g_hwnd = cp.hFocusWindow;
                ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
                ImGui::StyleColorsDark(); StyleVolt(); LoadFonts(); ImGui_ImplWin32_Init(g_hwnd); ImGui_ImplDX9_Init(dev);
                g_origWndProc = (WNDPROC)SetWindowLongPtrW(g_hwnd, GWLP_WNDPROC, (LONG_PTR)hkWndProc); g_imInit = true;
                Log("ImGui ready, hwnd=%p, Present on tid %lu", g_hwnd, t);
            }
            ImGuiIO& io = ImGui::GetIO(); io.MouseDrawCursor = g_open;
            // in a map the game can leave an offscreen render target selected at Present: draw to the backbuffer explicitly (as VanityLeft4Dead2 does)
            IDirect3DSurface9 *bb = nullptr, *oldRT = nullptr; D3DVIEWPORT9 oldVp = {}; bool vpOk = SUCCEEDED(dev->GetViewport(&oldVp)); D3DSURFACE_DESC bd = {};
            dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb); dev->GetRenderTarget(0, &oldRT); if (bb) bb->GetDesc(&bd);
            static int rtLogs; if (bb && oldRT != bb && rtLogs < 4) { rtLogs++; D3DSURFACE_DESC dd = {}; if (oldRT) oldRT->GetDesc(&dd); Log("render target differs from backbuffer at Present (rt=%p %ux%u, bb=%p %ux%u): drawing to backbuffer", oldRT, dd.Width, dd.Height, bb, bd.Width, bd.Height); }
            if (bb && oldRT != bb) dev->SetRenderTarget(0, bb);
            DWORD oldSrgb = 0; dev->GetRenderState(D3DRS_SRGBWRITEENABLE, &oldSrgb); dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
            if (bd.Width > 100) { D3DVIEWPORT9 vp = { 0, 0, bd.Width, bd.Height, 0.f, 1.f }; dev->SetViewport(&vp); }
            if (bd.Width > 100) { g_dispW = (int)bd.Width; g_dispH = (int)bd.Height; }
            if (g_open && g_panel) BlurCapture(dev, bb, bd);   // a soft copy of the game frame for the menu background
            DWORD oldSrgbTex = 0; dev->GetSamplerState(0, D3DSAMP_SRGBTEXTURE, &oldSrgbTex); { static bool lg; if (g_open && !lg) { lg = true; Log("stage 0 SRGBTEXTURE was %lu when the menu was drawn (1 = the game left sRGB reads on; the menu forces it off)", (unsigned long)oldSrgbTex); } } dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);   // the game can leave sRGB reads on for stage 0: that darkens every ImGui texture (the blurred backdrop, the font) and sinks the shadows
            ImGui_ImplDX9_NewFrame(); ImGui_ImplWin32_NewFrame(); if (bd.Width > 100) io.DisplaySize = ImVec2((float)bd.Width, (float)bd.Height);
            ImGui::NewFrame(); DrawMenu(); ImGui::EndFrame();
            if (SUCCEEDED(dev->BeginScene())) { ImGui::Render(); ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData()); dev->EndScene(); }
            dev->SetRenderState(D3DRS_SRGBWRITEENABLE, oldSrgb); dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, oldSrgbTex); if (bb && oldRT && oldRT != bb) dev->SetRenderTarget(0, oldRT); if (vpOk) dev->SetViewport(&oldVp);
            if (oldRT) oldRT->Release(); if (bb) bb->Release();
        }
    }
}
static HRESULT __stdcall hkPresent(IDirect3DDevice9* dev, const RECT* a, const RECT* b, HWND c, const RGNDATA* d) {
    Guard g; g_inPresent = true; DWORD t = GetCurrentThreadId(); if (!g_tidPresent) g_tidPresent = t; else if (t != g_tidPresent) g_tidPresentOther = t; g_presentCalls++;
    RenderFrame(dev, t);
    HRESULT hr = ((Present_t)g_iPresent.orig)(dev, a, b, c, d); g_inPresent = false; return hr;
}
static HRESULT __stdcall hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
    Guard g; BlurRelease(); if (g_imInit && !g_renderDown) ImGui_ImplDX9_InvalidateDeviceObjects();
    HRESULT hr = ((Reset_t)g_iReset.orig)(dev, pp); if (SUCCEEDED(hr) && g_imInit && !g_renderDown) ImGui_ImplDX9_CreateDeviceObjects(); return hr;
}
typedef HRESULT(__stdcall* SwapPresent_t)(IDirect3DSwapChain9*, const RECT*, const RECT*, HWND, const RGNDATA*, DWORD);
static HRESULT __stdcall hkSwapPresent(IDirect3DSwapChain9* sc, const RECT* a, const RECT* b, HWND c, const RGNDATA* d, DWORD fl) {
    Guard g; g_swapCalls++;
    if (!g_inPresent) {   // game presents through the swap chain directly
        IDirect3DDevice9* dev = nullptr; if (SUCCEEDED(sc->GetDevice(&dev)) && dev) { DWORD t = GetCurrentThreadId(); if (!g_tidPresent) g_tidPresent = t; else if (t != g_tidPresent) g_tidPresentOther = t; g_presentCalls++; RenderFrame(dev, t); dev->Release(); } }
    return ((SwapPresent_t)g_iSwap.orig)(sc, a, b, c, d, fl);
}
struct D3DFns { void* present = nullptr; void* reset = nullptr; void* scPresent = nullptr; void* qi = nullptr; };
static D3DFns GetD3DFns() {
    D3DFns f; WNDCLASSEXW wc = { sizeof wc, CS_CLASSDC, DefWindowProcW, 0, 0, GetModuleHandleW(nullptr), 0, 0, 0, 0, L"l4d2menu_dummy" }; RegisterClassExW(&wc);
    HWND w = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, 0, 0, wc.hInstance, 0);
    IDirect3D9* d3d = Direct3DCreate9(D3D_SDK_VERSION); Log("Direct3DCreate9=%p d3d9.dll=%p", d3d, GetModuleHandleA("d3d9.dll"));
    if (d3d && w) {
        D3DDISPLAYMODE dm = {}; d3d->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &dm);
        D3DPRESENT_PARAMETERS pp = {}; pp.Windowed = TRUE; pp.SwapEffect = D3DSWAPEFFECT_DISCARD; pp.hDeviceWindow = w; pp.BackBufferWidth = 64; pp.BackBufferHeight = 64; pp.BackBufferFormat = dm.Format;
        IDirect3DDevice9* dev = nullptr; HRESULT hr = d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, w, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &dev); Log("CreateDevice hr=%#lx", (unsigned long)hr);
        if (SUCCEEDED(hr) && dev) { void** vt = *(void***)dev; f.present = vt[17]; f.reset = vt[16]; f.qi = vt[0];
            IDirect3DSwapChain9* sc = nullptr; if (SUCCEEDED(dev->GetSwapChain(0, &sc)) && sc) { f.scPresent = (*(void***)sc)[3]; sc->Release(); }
            Log("d3d9 functions: device Present=%p Reset=%p swapchain Present=%p", f.present, f.reset, f.scPresent); dev->Release(); } }
    if (d3d) d3d->Release(); if (w) DestroyWindow(w); UnregisterClassW(wc.lpszClassName, wc.hInstance); return f;
}
static bool g_cmdRegistered; static HANDLE g_mutex;
static void Abort(int code, const char* why) { if (g_cmdRegistered) { ((VP_t)VT(g_cvar)[7])(g_cvar, (void*)g_cmdMem); g_cmdRegistered = false; } Log("ABORT: %s", why); if (g_mutex) { CloseHandle(g_mutex); g_mutex = nullptr; } if (g_log) { fclose(g_log); g_log = nullptr; } FreeLibraryAndExitThread(g_self, code); }
static DWORD WINAPI Init(LPVOID) {
    g_tidInit = GetCurrentThreadId();
    char path[MAX_PATH]; GetModuleFileNameA(g_self, path, MAX_PATH); strcpy_s(strrchr(path, '.'), 5, ".log"); g_log = _fsopen(path, "w", _SH_DENYNO);
    // no named mutex: LoadLibrary on an already-loaded DLL returns the same module without running DllMain again.
    HMODULE hc = nullptr, he = nullptr, hv = nullptr;
    for (int i = 0; i < 600 && !(hc && he && hv); i++) { hc = GetModuleHandleA("client.dll"); he = GetModuleHandleA("engine.dll"); hv = GetModuleHandleA("vstdlib.dll"); if (!(hc && he && hv)) Sleep(100); }
    if (!(hc && he && hv)) Abort(2, "modules missing");
    g_cl = (uptr)hc; g_en = (uptr)he; g_vs = (uptr)hv;
    rz::Image icl; if (!InitImage(icl, hc)) Abort(2, "client image parse failed");
    // interfaces via CreateInterface; hooks via resolver (signature tier), refuse on disagreement with the vtable
    auto Iface = [](HMODULE m, const char* n) { auto f = (CreateInterfaceFn)GetProcAddress(m, "CreateInterface"); return f ? f(n, nullptr) : nullptr; };
    g_hl = Iface(hc, "VClient016"); g_entlist = Iface(hc, "VClientEntityList003"); g_eng = Iface(he, "VEngineClient013"); g_cvar = Iface(hv, "VEngineCvar007");
    if (!g_hl || !g_entlist || !g_eng || !g_cvar) Abort(2, "interface missing"); g_hlvt = VT(g_hl);
    rz::FuncSpec fsn{}, cm{}, ctor{}; fsn.sig = "55 8B EC 83 EC 18 8B 0D ? ? ? ? ? ? ? 75 08 89 35 ? ? ? ? ? ?"; fsn.str = "CHLClient::FrameStageNotify";
    cm.sig = "55 8B EC 51 56 6A 00 6A 01 8D 4D FF E8 ? ? ? ? 8B 35 ? ? ? ?"; ctor.sig = "55 8B EC 8B 45 0C 53 33 DB 56 8B F1 8B 4D 18 80 4E 20 02 89 46 18 8A 46 20";
    unsigned rF, rC, rK; rz::Tier tF, tC, tK;
    if (!rz::Resolve(icl, fsn, &rF, &tF) || !rz::Resolve(icl, cm, &rC, &tC) || !rz::Resolve(icl, ctor, &rK, &tK)) Abort(3, "resolver could not find FSN/CreateMove/ctor");
    Log("resolved FSN=%#x(%s) CreateMove=%#x(%s) ctor=%#x(%s)", rF, rz::TierName(tF), rC, rz::TierName(tC), rK, rz::TierName(tK));
    int sF = -1, sC = -1; for (int i = 0; i < 89; i++) { if ((uptr)g_hlvt[i] == g_cl + rF) sF = i; if ((uptr)g_hlvt[i] == g_cl + rC) sC = i; }
    Log("derived vtable slots FSN=%d CreateMove=%d", sF, sC); if (sF < 0 || sC < 0) Abort(3, "resolved function not in CHLClient vtable");
    g_ctor = g_cl + rK;
    D3DFns fns = GetD3DFns(); if (!fns.present || !fns.reset) Abort(5, "no D3D9 functions");
    // ConCommand through the verified ctor path, list head restored
    uptr* pHead = (uptr*)(g_cl + 0x888928); uptr saved = *pHead; uptr acc = 0; Rd(g_cl + 0x88892C, acc); if (!acc) Abort(3, "ConVar_Register not done");
    ((CtorFn)g_ctor)(g_cmdMem, "l4d2menu", (void*)CmdCb, "l4d2menu [unload]  (Insert toggles the menu)", 0, nullptr); if (*pHead == (uptr)g_cmdMem) *pHead = saved;
    if (((PS_t)VT(g_cvar)[10])(g_cvar, "l4d2menu") != (void*)g_cmdMem) Abort(3, "command registration failed"); g_cmdRegistered = true;
    VerifyMouseCvar();
    void** gvt = FindGameDeviceVtable(fns.qi); if (!gvt) Abort(5, "game's D3D9 device not found in shaderapidx9 objects");
    bool hp = InstallVtable(g_iPresent, gvt, 17, (void*)hkPresent, "Present"), hr = InstallVtable(g_iReset, gvt, 16, (void*)hkReset, "Reset");
    if (!hp || !hr) { UninstallInline(g_iPresent); UninstallInline(g_iReset); Abort(5, "vtable hooks failed"); }
    g_slotPresent = (void**)1; g_slotReset = (void**)1;
    bool h2 = Hook(g_hlvt, sF, (void*)hkFSN, &g_origFSN, &g_slotFSN), h3 = Hook(g_hlvt, sC, (void*)hkCM, &g_origCM, &g_slotCM);
    Log("hooks: Present=%d Reset=%d FSN=%d CreateMove=%d. READY: press Insert in game, or console `l4d2menu`.", hp, hr, h2, h3);
    InstallCursorHooks(); BridgeStart(); SpeedStart();
    return 0;
}
BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID) { if (reason == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); CloseHandle(CreateThread(nullptr, 0, Init, nullptr, 0, nullptr)); } return TRUE; }
