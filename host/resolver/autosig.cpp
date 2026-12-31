// autosig <module path> <rva hex> : prints the shortest unique masked signature at an RVA (mapped from disk, relocations applied)
#include "resolver.hpp"
#include <cstdio>
using namespace rz;
int main(int argc, char** argv) {
    if (argc < 3) { puts("usage: autosig <dll> <rva>"); return 2; }
    FILE* f = nullptr; if (fopen_s(&f, argv[1], "rb") || !f) { puts("cannot open"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET); std::vector<uint8_t> file(n); fread(file.data(), 1, n, f); fclose(f);
    auto dos = (IMAGE_DOS_HEADER*)file.data(); auto nt = (IMAGE_NT_HEADERS32*)(file.data() + dos->e_lfanew);
    uint8_t* buf = (uint8_t*)VirtualAlloc(nullptr, nt->OptionalHeader.SizeOfImage, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    memcpy(buf, file.data(), nt->OptionalHeader.SizeOfHeaders); auto sh = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) if (sh[i].SizeOfRawData) memcpy(buf + sh[i].VirtualAddress, file.data() + sh[i].PointerToRawData, std::min<DWORD>(sh[i].SizeOfRawData, n - sh[i].PointerToRawData));
    long long delta = (long long)(uintptr_t)buf - (long long)nt->OptionalHeader.ImageBase; auto& rd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC]; DWORD off = 0;
    while (rd.VirtualAddress && off + 8 <= rd.Size) { auto blk = (IMAGE_BASE_RELOCATION*)(buf + rd.VirtualAddress + off); if (blk->SizeOfBlock < 8) break; auto ent = (WORD*)(blk + 1);
        for (DWORD i = 0; i < (blk->SizeOfBlock - 8) / 2; i++) if ((ent[i] >> 12) == IMAGE_REL_BASED_HIGHLOW) *(DWORD*)(buf + blk->VirtualAddress + (ent[i] & 0xFFF)) += (DWORD)delta; off += blk->SizeOfBlock; }
    Image im; im.Init(buf); u32 rva = (u32)strtoul(argv[2], nullptr, 16); Pattern p;
    if (!im.AutoSig(rva, &p, 12, 200)) { puts("no unique signature"); return 1; }
    printf("build size=%#x ts=%#x\nsig(%zu): %s\n", im.sizeOfImage, im.timestamp, p.b.size(), p.ToString().c_str()); return 0;
}
