// Minimal x86 LoadLibraryW injector. Usage: injector.exe <pid> <dll> --confirm-insecure
// The wrapper script (inject-probe.ps1) verifies the target's command line contains -insecure; the flag is a second gate.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
int wmain(int argc, wchar_t** argv) {
    if (argc < 4 || wcscmp(argv[3], L"--confirm-insecure")) { puts("usage: injector <pid> <dll> --confirm-insecure"); return 2; }
    DWORD pid = wcstoul(argv[1], nullptr, 10);
    wchar_t full[MAX_PATH]; GetFullPathNameW(argv[2], MAX_PATH, full, nullptr);
    if (GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) { printf("dll not found\n"); return 2; }
    HANDLE p = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!p) { printf("OpenProcess failed: %lu\n", GetLastError()); return 1; }
    BOOL wow = FALSE; IsWow64Process(p, &wow);
    if (!wow) { printf("target is not a 32-bit process on 64-bit Windows; refusing\n"); return 1; }
    SIZE_T n = (wcslen(full) + 1) * sizeof(wchar_t);
    void* mem = VirtualAllocEx(p, nullptr, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!mem || !WriteProcessMemory(p, mem, full, n, nullptr)) { printf("alloc/write failed: %lu\n", GetLastError()); return 1; }
    HANDLE t = CreateRemoteThread(p, nullptr, 0, (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), mem, 0, nullptr);
    if (!t) { printf("CreateRemoteThread failed: %lu\n", GetLastError()); return 1; }
    WaitForSingleObject(t, 15000); DWORD code = 0; GetExitCodeThread(t, &code);
    printf("LoadLibraryW returned module handle 0x%08lX (0 = failed)\n", code);
    VirtualFreeEx(p, mem, 0, MEM_RELEASE); CloseHandle(t); CloseHandle(p);
    return code ? 0 : 1;
}
