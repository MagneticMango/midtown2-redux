/* mm2launch.exe: start midtown2.exe with mm2fix.dll loaded, without replacing any DLL the
 * game imports and without touching the exe. The game is created suspended, the DLL is
 * loaded into it, then it runs. Arguments are passed through. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int fail(const char *what)
{
    char msg[300];
    snprintf(msg, sizeof(msg), "%s (error %lu)", what, GetLastError());
    MessageBoxA(NULL, msg, "mm2launch", MB_ICONERROR);
    return 1;
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, char *args, int show)
{
    char dir[MAX_PATH], exe[MAX_PATH], dll[MAX_PATH], cmd[2048], *slash;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    void *remote;
    HANDLE thread;
    DWORD code = 0;
    (void)inst; (void)prev; (void)show;

    GetModuleFileNameA(NULL, dir, sizeof(dir));
    slash = strrchr(dir, '\\');
    if (slash) slash[1] = 0;
    snprintf(exe, sizeof(exe), "%smidtown2.exe", dir);
    snprintf(dll, sizeof(dll), "%smm2fix.dll", dir);
    snprintf(cmd, sizeof(cmd), "\"%s\" %s", exe, args ? args : "");

    /* Under Wine the game's DirectMusic set-up never returns when a race loads (it waits
     * inside dmusic -> winmm -> mmdevapi). Until that is fixed properly, run without
     * DirectMusic there; sound effects stay. [wine] NoMusic=0 in mm2fix.ini turns this off. */
    if (GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version")) {
        char ini[MAX_PATH];
        snprintf(ini, sizeof(ini), "%smm2fix.ini", dir);
        if (GetPrivateProfileIntA("wine", "NoMusic", 1, ini) && !strstr(cmd, "-nomusic") && !strstr(cmd, "-noaudio"))
            strncat(cmd, " -nomusic", sizeof(cmd) - strlen(cmd) - 1);
    }

    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (!CreateProcessA(exe, cmd, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, dir, &si, &pi))
        return fail("Cannot start midtown2.exe next to mm2launch.exe");

    /* kernel32 sits at the same address in every 32-bit process of a session, so our own
     * LoadLibraryA address is valid in the game. */
    remote = VirtualAllocEx(pi.hProcess, NULL, sizeof(dll), MEM_COMMIT, PAGE_READWRITE);
    if (!remote || !WriteProcessMemory(pi.hProcess, remote, dll, strlen(dll) + 1, NULL) ||
        !(thread = CreateRemoteThread(pi.hProcess, NULL, 0, (LPTHREAD_START_ROUTINE)LoadLibraryA, remote, 0, NULL))) {
        TerminateProcess(pi.hProcess, 1);
        return fail("Cannot load mm2fix.dll into the game");
    }
    WaitForSingleObject(thread, INFINITE);
    GetExitCodeThread(thread, &code); /* LoadLibraryA's return: 0 means the DLL did not load */
    CloseHandle(thread);
    if (!code) {
        TerminateProcess(pi.hProcess, 1);
        SetLastError(ERROR_MOD_NOT_FOUND);
        return fail("mm2fix.dll did not load");
    }
    ResumeThread(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    return (int)code;
}
