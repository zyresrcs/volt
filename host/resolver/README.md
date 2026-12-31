# resolver (phase 2)
`resolver.hpp` header-only, x86, read-only. Works on a live module or a file mapped into a buffer with relocations applied.
Tiers: signature (`Scan`, `AutoSig`), RTTI vtable + slot (`RttiVtables`, `SlotOf`), string xref (`FindString`, `XrefsTo`, `FuncStart`),
pinned RVA (refused unless SizeOfImage+TimeDateStamp match). `ResolveAllTiers` reports every tier; `Resolve` returns the first that answers and which one.
`ScanInterfaces` returns ALL registrations per name (server.dll ServerGameTags001 has 132 -> do not pick by name alone; match the RTTI vtable).
Build: `cmd.exe /c build.bat` (PowerShell). Run: `out\test_resolver.exe ["<L4D2 dir>"]`. `gen_expected.py` regenerates `expected.inc` from the dump.
Findings: RTTI COL offset can be non-zero for interface vtables (secondary bases), so the class->vtable map must not require offset 0.
Pattern strings may end in wildcards. The string "CHLClient::FrameStageNotify" resolves FSN (0xB1C70) uniquely.
