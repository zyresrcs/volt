// Offline resolver tests: maps DLLs from disk into a buffer (relocations applied) and runs rz:: on them.
// Needs no running game. Usage: test_resolver.exe "<L4D2 dir>"
#include "resolver.hpp"
#include <cstdio>
#include <set>
using namespace rz;
#include "expected.inc"

static int g_pass, g_fail, g_info;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("FAIL  "); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define INFO(...) do { g_info++; printf("info  "); printf(__VA_ARGS__); printf("\n"); } while (0)

static std::string g_dir;
static uint8_t* MapFromDisk(const char* mod) {
    for (const char* sub : { "\\left4dead2\\bin\\", "\\bin\\" }) {
        std::string p = g_dir + sub + mod; FILE* f = nullptr;
        if (fopen_s(&f, p.c_str(), "rb") || !f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        std::vector<uint8_t> file(n); fread(file.data(), 1, n, f); fclose(f);
        auto dos = (IMAGE_DOS_HEADER*)file.data(); auto nt = (IMAGE_NT_HEADERS32*)(file.data() + dos->e_lfanew);
        uint8_t* buf = (uint8_t*)VirtualAlloc(nullptr, nt->OptionalHeader.SizeOfImage, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        memcpy(buf, file.data(), nt->OptionalHeader.SizeOfHeaders);
        auto sh = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
            if (sh[i].SizeOfRawData && sh[i].PointerToRawData < (DWORD)n)
                memcpy(buf + sh[i].VirtualAddress, file.data() + sh[i].PointerToRawData, std::min<DWORD>(sh[i].SizeOfRawData, n - sh[i].PointerToRawData));
        long long delta = (long long)(uintptr_t)buf - (long long)nt->OptionalHeader.ImageBase;
        auto& rd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC]; DWORD off = 0;
        while (rd.VirtualAddress && off + 8 <= rd.Size) {
            auto blk = (IMAGE_BASE_RELOCATION*)(buf + rd.VirtualAddress + off); if (blk->SizeOfBlock < 8) break;
            auto ent = (WORD*)(blk + 1);
            for (DWORD i = 0; i < (blk->SizeOfBlock - 8) / 2; i++) if ((ent[i] >> 12) == IMAGE_REL_BASED_HIGHLOW) *(DWORD*)(buf + blk->VirtualAddress + (ent[i] & 0xFFF)) += (DWORD)delta;
            off += blk->SizeOfBlock;
        }
        return buf;
    }
    return nullptr;
}
struct Mod { uint8_t* buf = nullptr; Image im; std::map<std::string, std::vector<Image::IfaceCand>> ifs; };
static std::map<std::string, Mod> g_mods;
static Mod* Get(const char* m) {
    auto it = g_mods.find(m); if (it != g_mods.end()) return it->second.buf ? &it->second : nullptr;
    Mod& x = g_mods[m]; x.buf = MapFromDisk(m);
    if (!x.buf || !x.im.Init(x.buf)) { x.buf = nullptr; return nullptr; }
    x.ifs = x.im.ScanInterfaces(); return &x;
}
static const char* TN(const std::vector<TierResult>& r, Tier t) { for (auto& x : r) if (x.tier == t) return x.ok ? "ok" : "no"; return "?"; }

static void TestInterfaces() {
    printf("== interfaces + RTTI round trip (dump vs resolver)\n");
    int ambiguous = 0;
    for (auto& e : kIfaces) {
        Mod* m = Get(e.mod); CHECK(m, "%s: could not map", e.mod); if (!m) continue;
        auto it = m->ifs.find(e.name);
        CHECK(it != m->ifs.end(), "%s!%s: no registration found", e.mod, e.name); if (it == m->ifs.end()) continue;
        bool has = false; for (auto& c : it->second) has |= (c.instance == e.inst);
        CHECK(has, "%s!%s: dump instance %#x not among %zu candidates", e.mod, e.name, e.inst, it->second.size());
        if (it->second.size() > 1) { ambiguous++; INFO("%s!%s has %zu registrations pushing this name; name alone cannot pick the instance", e.mod, e.name, it->second.size()); }
        if (e.vt) {
            std::string cls = m->im.VtableClass(e.vt);
            CHECK(!cls.empty(), "%s!%s: vtable %#x has no RTTI", e.mod, e.name, e.vt);
            if (!cls.empty()) { auto v = m->im.RttiVtables(cls); CHECK(std::find(v.begin(), v.end(), e.vt) != v.end(), "%s!%s: %s does not map back to %#x", e.mod, e.name, cls.c_str(), e.vt); }
        }
    }
    INFO("%d interface(s) had more than one registration for their name", ambiguous);
}

static const char* kCreateMoveSig = "55 8B EC 51 56 6A 00 6A 01 8D 4D FF E8 ? ? ? ? 8B 35 ? ? ? ?";
static const char* kFsnSig = "55 8B EC 83 EC 18 8B 0D ? ? ? ? ? ? ? 75 08 89 35 ? ? ? ? ? ?";
static const char* kCtorSig = "55 8B EC 8B 45 0C 53 33 DB 56 8B F1 8B 4D 18 80 4E 20 02 89 46 18 8A 46 20";

static void TestTiers() {
    printf("== client.dll: tiers agree with each other and with pinned RVAs\n");
    Mod* m = Get("client.dll"); if (!m) { CHECK(0, "client.dll not mapped"); return; }
    BuildId pin = { 0x963000, 0 }; for (auto& k : kMods) if (!strcmp(k.mod, "client.dll")) pin = { k.size, k.ts };
    struct { const char* n; const char* sig; int slot; u32 rva; const char* str; } F[] = {
        { "CreateMove", kCreateMoveSig, 20, 0xA8B30, nullptr }, { "FrameStageNotify", kFsnSig, 34, 0xB1C70, "CHLClient::FrameStageNotify" }, { "ConCommand_ctor", kCtorSig, -1, 0x3D3830, nullptr } };
    for (auto& f : F) {
        FuncSpec s; s.name = f.n; s.sig = f.sig; s.rttiClass = f.slot >= 0 ? ".?AVCHLClient@@" : nullptr; s.slot = f.slot; s.str = f.str; s.pinnedRva = f.rva; s.pinnedBuild = pin;
        auto all = ResolveAllTiers(m->im, s);
        printf("   %-17s sig:%s rtti:%s str:%s pinned:%s\n", f.n, TN(all, Tier::Sig), TN(all, Tier::Rtti), TN(all, Tier::StringXref), TN(all, Tier::Pinned));
        for (auto& t : all) if (t.ok) CHECK(t.rva == f.rva, "%s: tier %s gave %#x, expected %#x", f.n, TierName(t.tier), t.rva, f.rva);
        CHECK(all[0].ok, "%s: signature tier failed (%s)", f.n, all[0].note.c_str());
        // AutoSig reproduces a unique signature at the pinned rva
        Pattern p; bool ok = m->im.AutoSig(f.rva, &p); CHECK(ok, "%s: AutoSig failed", f.n);
        if (ok) { auto r = m->im.Scan(p, 2); CHECK(r.size() == 1 && r[0] == f.rva, "%s: AutoSig not unique", f.n); INFO("AutoSig %s (%zu bytes): %s", f.n, p.b.size(), p.ToString().c_str()); }
        // derive slot dynamically from the RTTI vtable
        if (f.slot >= 0) { auto v = m->im.RttiVtables(".?AVCHLClient@@"); CHECK(v.size() == 1, "CHLClient vtables: %zu", v.size());
            if (v.size() == 1) { int sl = m->im.SlotOf(v[0], f.rva); CHECK(sl == f.slot, "%s: derived slot %d, expected %d", f.n, sl, f.slot); INFO("%s derived slot %d, vtable %#x, %u slots", f.n, sl, v[0], m->im.VtableSlots(v[0])); } }
    }
    // string xref: try candidates, informational only (strings may be absent in this build)
    for (const char* s : { "CHLClient::FrameStageNotify", "%s curStage:%d", "cmd %s" }) {
        auto st = m->im.FindString(s); size_t nx = 0; u32 fn = 0;
        if (st.size() == 1) { auto x = m->im.XrefsTo(st[0]); nx = x.size(); if (nx) fn = m->im.FuncStart(x[0]); }
        INFO("string \"%s\": %zu occurrence(s), %zu xref(s), first function %#x", s, st.size(), nx, fn);
    }
}

static void TestDrift() {
    printf("== drift simulation (resolver must fall back or refuse, and say which tier)\n");
    Mod* m = Get("client.dll"); if (!m) return;
    BuildId good = m->im.Build();
    u32 rva; Tier t;
    { FuncSpec s{}; s.name = "CreateMove"; s.sig = kCreateMoveSig; s.rttiClass = ".?AVCHLClient@@"; s.slot = 20; s.pinnedRva = 0xA8B30 + 0x10; s.pinnedBuild = good;
      bool ok = Resolve(m->im, s, &rva, &t);
      CHECK(ok && t == Tier::Sig && rva == 0xA8B30, "shifted pinned RVA: expected sig to win with 0xA8B30");
      auto all = ResolveAllTiers(m->im, s); CHECK(all[3].ok && all[3].rva != all[0].rva, "shifted pinned should disagree with sig"); INFO("shifted pin: answered by %s, pinned tier disagrees as expected", ok ? TierName(t) : "none"); }
    { std::string bad = kCreateMoveSig; bad.replace(bad.find("8D 4D"), 2, "8E");     // corrupt a fixed byte
      FuncSpec s{}; s.name = "CreateMove"; s.sig = bad.c_str(); s.rttiClass = ".?AVCHLClient@@"; s.slot = 20; s.pinnedRva = 0xA8B30; s.pinnedBuild = good;
      auto all = ResolveAllTiers(m->im, s); bool ok = Resolve(m->im, s, &rva, &t);
      CHECK(!all[0].ok, "corrupted signature must not match"); CHECK(ok && t == Tier::Rtti && rva == 0xA8B30, "corrupt sig: expected fallback to rtti-slot");
      INFO("corrupted sig byte: sig=%s, fell back to %s", all[0].note.c_str(), ok ? TierName(t) : "none"); }
    { FuncSpec s{}; s.name = "CreateMove"; s.pinnedRva = 0xA8B30; s.pinnedBuild = { good.sizeOfImage, good.timestamp + 1 };
      bool ok = Resolve(m->im, s, &rva, &t); auto all = ResolveAllTiers(m->im, s);
      CHECK(!ok, "wrong build identity: pinned RVA must be refused"); INFO("wrong build: %s", all[3].note.c_str()); }
    { FuncSpec s{}; s.name = "CreateMove"; s.sig = kCreateMoveSig; s.pinnedRva = 0xA8B30; s.pinnedBuild = { good.sizeOfImage + 0x1000, good.timestamp };
      bool ok = Resolve(m->im, s, &rva, &t); CHECK(ok && t == Tier::Sig, "wrong build + valid sig: sig should still answer"); }
    { FuncSpec s{}; s.name = "x"; s.slot = 9999; s.rttiClass = ".?AVCHLClient@@"; auto all = ResolveAllTiers(m->im, s); CHECK(!all[1].ok, "slot out of range must fail"); }
}

int main(int argc, char** argv) {
    g_dir = argc > 1 ? argv[1] : "C:\\Program Files (x86)\\Steam\\steamapps\\common\\Left 4 Dead 2";
    for (auto& k : kMods) { Mod* m = Get(k.mod); if (!m) { CHECK(0, "%s missing", k.mod); continue; }
        CHECK(m->im.sizeOfImage == k.size && m->im.timestamp == k.ts, "%s: build identity %#x/%#x != expected %#x/%#x", k.mod, m->im.sizeOfImage, m->im.timestamp, k.size, k.ts); }
    TestInterfaces(); TestTiers(); TestDrift();
    printf("\n%d passed, %d failed, %d info lines\n", g_pass, g_fail, g_info);
    return g_fail != 0;
}
