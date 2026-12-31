// L4D2Lua resolver (x86, header-only). Works on any module image laid out in memory as the loader would
// (live module, or a file mapped into a buffer with relocations applied). Everything is RVA-based.
// Tiers: RTTI->vtable(+slot), masked signature, string xref, pinned RVA (only if build identity matches).
// Read-only: it never writes to the image.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <algorithm>

namespace rz {
typedef uint32_t u32;

struct Section { std::string name; u32 va, size, chars; };
struct BuildId { u32 sizeOfImage, timestamp; bool operator==(const BuildId& o) const { return sizeOfImage == o.sizeOfImage && timestamp == o.timestamp; } };

struct Pattern {
    std::vector<int> b;                       // -1 = wildcard
    bool Parse(const char* s) {
        b.clear();
        while (*s) {
            while (*s == ' ') s++;
            if (!*s) break;
            if (*s == '?') { b.push_back(-1); while (*s == '?') s++; continue; }
            char t[3] = { s[0], s[1], 0 };
            if (!isxdigit((unsigned char)t[0]) || !isxdigit((unsigned char)t[1])) return false;
            b.push_back((int)strtoul(t, nullptr, 16)); s += 2;
        }
        return !b.empty() && b.front() >= 0;   // trailing wildcards allowed
    }
    std::string ToString() const {
        std::string r; char t[4];
        for (size_t i = 0; i < b.size(); i++) { if (i) r += ' '; if (b[i] < 0) r += '?'; else { sprintf_s(t, "%02X", b[i]); r += t; } }
        return r;
    }
};

class Image {
public:
    const uint8_t* base = nullptr;
    u32 pref = 0, sizeOfImage = 0, timestamp = 0;
    std::vector<Section> secs;
    std::vector<uint8_t> isReloc;             // per image byte: part of a HIGHLOW fixup
    u32 textVa = 0, textSize = 0;

    bool Init(const void* b) {
        base = (const uint8_t*)b;
        auto dos = (const IMAGE_DOS_HEADER*)base;
        if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
        auto nt = (const IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
        if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC) return false;
        pref = nt->OptionalHeader.ImageBase; sizeOfImage = nt->OptionalHeader.SizeOfImage; timestamp = nt->FileHeader.TimeDateStamp;
        auto sh = IMAGE_FIRST_SECTION(nt);
        for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
            Section s; s.name.assign((const char*)sh[i].Name, strnlen((const char*)sh[i].Name, 8));
            s.va = sh[i].VirtualAddress; s.size = std::max<u32>(sh[i].Misc.VirtualSize, sh[i].SizeOfRawData); s.chars = sh[i].Characteristics;
            if (s.va >= sizeOfImage) continue;
            if (s.va + s.size > sizeOfImage) s.size = sizeOfImage - s.va;
            secs.push_back(s);
            if (s.name == ".text" || (!textVa && (s.chars & IMAGE_SCN_MEM_EXECUTE))) { textVa = s.va; textSize = s.size; }
        }
        isReloc.assign(sizeOfImage, 0);
        auto& rd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
        u32 off = 0;
        while (rd.VirtualAddress && off + 8 <= rd.Size) {
            auto blk = (const IMAGE_BASE_RELOCATION*)(base + rd.VirtualAddress + off);
            if (blk->SizeOfBlock < 8) break;
            u32 n = (blk->SizeOfBlock - 8) / 2; auto ent = (const WORD*)(blk + 1);
            for (u32 i = 0; i < n; i++)
                if ((ent[i] >> 12) == IMAGE_REL_BASED_HIGHLOW) {
                    u32 r = blk->VirtualAddress + (ent[i] & 0xFFF);
                    if (r + 4 <= sizeOfImage) for (int k = 0; k < 4; k++) isReloc[r + k] = 1;
                }
            off += blk->SizeOfBlock;
        }
        return textVa != 0;
    }
    BuildId Build() const { return { sizeOfImage, timestamp }; }
    bool In(u32 rva, u32 n = 1) const { return rva < sizeOfImage && n <= sizeOfImage - rva; }
    const uint8_t* P(u32 rva) const { return base + rva; }
    u32 U32(u32 rva) const { u32 v = 0; if (In(rva, 4)) memcpy(&v, base + rva, 4); return v; }
    u32 Abs(u32 rva) const { return (u32)(uintptr_t)base + rva; }
    bool ToRva(u32 abs, u32* rva) const { u32 r = abs - (u32)(uintptr_t)base; if (r >= sizeOfImage) return false; *rva = r; return true; }
    const Section* SecOf(u32 rva) const { for (auto& s : secs) if (rva >= s.va && rva < s.va + s.size) return &s; return nullptr; }
    bool InText(u32 rva) const { return rva >= textVa && rva < textVa + textSize; }
    bool IsCode(const Section& s) const { return (s.chars & IMAGE_SCN_MEM_EXECUTE) != 0; }

    // ---- masked pattern scan over .text. Returns up to `max` match RVAs.
    std::vector<u32> Scan(const Pattern& p, size_t max = 64) const {
        std::vector<u32> out; if (p.b.empty() || p.b[0] < 0 || p.b.size() > textSize) return out;
        const uint8_t* t = base + textVa; size_t last = textSize - p.b.size();
        for (size_t i = 0; i <= last; i++) {
            const uint8_t* q = (const uint8_t*)memchr(t + i, p.b[0], last - i + 1);
            if (!q) break; i = q - t;
            size_t k = 1; while (k < p.b.size() && (p.b[k] < 0 || p.b[k] == t[i + k])) k++;
            if (k == p.b.size()) { out.push_back(textVa + (u32)i); if (out.size() >= max) break; }
        }
        return out;
    }
    // ---- shortest unique pattern at rva; relocated dwords and E8/E9/0F8x rel32 are wildcards.
    bool AutoSig(u32 rva, Pattern* out, size_t minLen = 8, size_t maxLen = 160) const {
        if (!InText(rva)) return false;
        maxLen = std::min<size_t>(maxLen, textVa + textSize - rva);
        std::vector<int> m(maxLen);
        for (size_t i = 0; i < maxLen; i++) m[i] = isReloc[rva + i] ? -1 : base[rva + i];
        for (size_t i = 0; i + 5 <= maxLen;) {
            uint8_t c = base[rva + i];
            if (m[i] >= 0 && (c == 0xE8 || c == 0xE9)) { for (int k = 1; k <= 4; k++) m[i + k] = -1; i += 5; }
            else if (m[i] >= 0 && c == 0x0F && i + 6 <= maxLen && (base[rva + i + 1] & 0xF0) == 0x80) { for (int k = 2; k <= 5; k++) m[i + k] = -1; i += 6; }
            else i++;
        }
        for (size_t len = minLen; len <= maxLen; len++) {
            if (m[len - 1] < 0) continue;
            Pattern p; p.b.assign(m.begin(), m.begin() + len);
            if (p.b[0] < 0) return false;
            auto r = Scan(p, 2);
            if (r.size() == 1 && r[0] == rva) { *out = p; return true; }
        }
        return false;
    }

    // ---- RTTI
    std::string VtableClass(u32 vt) const {          // vtable rva -> ".?AVName@@"
        u32 col = 0; if (!ToRva(U32(vt - 4), &col) || !In(col, 16) || U32(col) != 0) return "";
        u32 td = 0; if (!ToRva(U32(col + 12), &td) || !In(td + 8, 8)) return "";
        const char* s = (const char*)(base + td + 8); size_t n = 0;
        while (td + 8 + n < sizeOfImage && s[n] && n < 256) n++;
        return std::string(s, n);
    }
    std::vector<u32> RttiVtables(const std::string& mangled) const {   // every vtable whose COL names the class (primary and secondary-base)
        std::vector<u32> out;
        std::string needle = mangled; needle.push_back('\0');
        std::vector<u32> tds;
        for (auto& s : secs) {
            const uint8_t* a = base + s.va; const uint8_t* e = a + s.size;
            for (auto it = a; (it = std::search(it, e, needle.begin(), needle.end())) != e; ++it)
                if (it - a >= 8) tds.push_back(s.va + (u32)(it - a) - 8);
        }
        for (u32 td : tds) {
            u32 tabs = Abs(td);
            for (auto& s : secs) {
                if (IsCode(s)) continue;
                for (u32 p = s.va; p + 16 <= s.va + s.size; p += 4) {
                    if (U32(p) != tabs || p < 12) continue;
                    u32 col = p - 12;
                    if (U32(col) != 0) continue;     // any subobject offset: secondary-base vtables are valid interface vtables
                    u32 cabs = Abs(col);
                    for (auto& s2 : secs) {
                        if (IsCode(s2)) continue;
                        for (u32 q = s2.va; q + 8 <= s2.va + s2.size; q += 4)
                            if (U32(q) == cabs) { u32 vt = q + 4; u32 f; if (ToRva(U32(vt), &f) && InText(f)) out.push_back(vt); }
                    }
                }
            }
        }
        std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }
    u32 VtableSlots(u32 vt) const { u32 n = 0, f; while (ToRva(U32(vt + 4 * n), &f) && InText(f)) n++; return n; }
    int SlotOf(u32 vt, u32 funcRva) const { u32 n = VtableSlots(vt); for (u32 i = 0; i < n; i++) { u32 f; ToRva(U32(vt + 4 * i), &f); if (f == funcRva) return (int)i; } return -1; }

    // ---- interface registrations: 68 <name> 68 <createFn> B9 <obj> E8 <rel32>
    struct IfaceCand { u32 regRva, createFn, instance; };   // instance 0 if createFn is not "mov eax, imm; ret"
    std::map<std::string, std::vector<IfaceCand>> ScanInterfaces() const {
        std::map<std::string, std::vector<IfaceCand>> out;
        const uint8_t* t = base + textVa;
        for (u32 i = 0; i + 20 <= textSize; i++) {
            if (t[i] != 0x68 || t[i + 5] != 0x68 || t[i + 10] != 0xB9 || t[i + 15] != 0xE8) continue;
            u32 nm, fn; memcpy(&nm, t + i + 1, 4); memcpy(&fn, t + i + 6, 4);
            u32 nr, fr; if (!ToRva(nm, &nr) || !ToRva(fn, &fr) || !InText(fr)) continue;
            std::string name; bool good = false;
            for (u32 k = 0; k < 64 && In(nr + k); k++) { char c = (char)base[nr + k]; if (!c) { good = k > 3; break; } if (c < 0x20 || c > 0x7e) break; name.push_back(c); }
            if (!good || !isdigit((unsigned char)name.back())) continue;
            IfaceCand c{ textVa + i, fr, 0 };
            if (base[fr] == 0xB8 && base[fr + 5] == 0xC3) { u32 inst; ToRva(U32(fr + 1), &inst) ? c.instance = inst : 0; }
            out[name].push_back(c);
        }
        return out;
    }

    // ---- string xref
    std::vector<u32> FindString(const char* s) const {   // exact C string, preceded by NUL
        std::vector<u32> out; std::string n = std::string("\0", 1) + s; n.push_back('\0');
        for (auto& sec : secs) {
            if (IsCode(sec)) continue;
            const uint8_t* a = base + sec.va; const uint8_t* e = a + sec.size;
            for (auto it = a; (it = std::search(it, e, n.begin(), n.end())) != e; ++it) out.push_back(sec.va + (u32)(it - a) + 1);
        }
        return out;
    }
    std::vector<u32> XrefsTo(u32 rva) const {            // push imm32 / mov r32, imm32 in .text
        std::vector<u32> out; u32 a = Abs(rva); const uint8_t* t = base + textVa;
        for (u32 i = 0; i + 5 <= textSize; i++) {
            uint8_t c = t[i]; if (c != 0x68 && (c < 0xB8 || c > 0xBF)) continue;
            u32 v; memcpy(&v, t + i + 1, 4); if (v == a) out.push_back(textVa + i);
        }
        return out;
    }
    u32 FuncStart(u32 rva, u32 maxBack = 0x4000) const { // nearest 55 8B EC after int3 padding / ret (heuristic)
        for (u32 d = 0; d < maxBack && rva >= textVa + d + 4; d++) {
            u32 p = rva - d; const uint8_t* q = base + p;
            if (q[0] == 0x55 && q[1] == 0x8B && q[2] == 0xEC && (q[-1] == 0xCC || q[-1] == 0xC3 || q[-1] == 0x90 || q[-3] == 0xC2)) return p;
        }
        return 0;
    }
};

// ---------------- resolution with tier reporting ----------------
enum class Tier { Sig, Rtti, StringXref, Pinned };
inline const char* TierName(Tier t) { switch (t) { case Tier::Sig: return "sig"; case Tier::Rtti: return "rtti-slot"; case Tier::StringXref: return "string-xref"; default: return "pinned"; } }

struct FuncSpec {
    const char* name;
    const char* sig = nullptr;             // masked pattern
    const char* rttiClass = nullptr;       // ".?AVCHLClient@@"
    int slot = -1;                         // vtable slot hint (layout assumption)
    const char* str = nullptr;             // unique string referenced by the function
    u32 pinnedRva = 0; BuildId pinnedBuild{ 0, 0 };
};
struct TierResult { Tier tier; bool ok; u32 rva; std::string note; };

inline std::vector<TierResult> ResolveAllTiers(const Image& im, const FuncSpec& f) {
    std::vector<TierResult> r;
    { TierResult t{ Tier::Sig, false, 0, "no sig" };
      if (f.sig) { Pattern p; if (!p.Parse(f.sig)) t.note = "bad pattern"; else { auto m = im.Scan(p, 4);
          if (m.size() == 1) { t.ok = true; t.rva = m[0]; t.note = "unique"; } else t.note = m.empty() ? "no match" : "ambiguous"; } }
      r.push_back(t); }
    { TierResult t{ Tier::Rtti, false, 0, "no class/slot" };
      if (f.rttiClass && f.slot >= 0) { auto v = im.RttiVtables(f.rttiClass);
          if (v.size() != 1) t.note = v.empty() ? "class not found" : "multiple vtables";
          else if ((u32)f.slot >= im.VtableSlots(v[0])) t.note = "slot out of range";
          else { u32 fr; if (im.ToRva(im.U32(v[0] + 4 * f.slot), &fr)) { t.ok = true; t.rva = fr; t.note = "vtable rva " + std::to_string(v[0]); } } }
      r.push_back(t); }
    { TierResult t{ Tier::StringXref, false, 0, "no string" };
      if (f.str) { auto s = im.FindString(f.str);
          if (s.size() != 1) t.note = s.empty() ? "string not found" : "string not unique";
          else { auto x = im.XrefsTo(s[0]); u32 fn = 0; bool same = !x.empty();
              for (u32 a : x) { u32 st = im.FuncStart(a); if (!st || (fn && st != fn)) same = false; fn = st; }
              if (same) { t.ok = true; t.rva = fn; t.note = std::to_string(x.size()) + " xref(s), one function"; } else t.note = x.empty() ? "no xref" : "xrefs span functions"; } }
      r.push_back(t); }
    { TierResult t{ Tier::Pinned, false, 0, "no pinned rva" };
      if (f.pinnedRva) { if (!(im.Build() == f.pinnedBuild)) t.note = "REFUSED: build identity differs from pinned build"; else { t.ok = true; t.rva = f.pinnedRva; t.note = "build identity matches"; } }
      r.push_back(t); }
    return r;
}
// First tier that answers, in order sig, rtti, string, pinned. Sets *used.
inline bool Resolve(const Image& im, const FuncSpec& f, u32* rva, Tier* used) {
    for (auto& t : ResolveAllTiers(im, f)) if (t.ok) { *rva = t.rva; *used = t.tier; return true; }
    return false;
}
} // namespace rz
