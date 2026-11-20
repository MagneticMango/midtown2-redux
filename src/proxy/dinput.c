/* dinput.dll stand-in: the game imports exactly one function from DINPUT.dll, so a DLL of
 * that name in the game folder is loaded with the game and can carry mm2fix. The call is
 * passed on to the system's real dinput.dll. */
#include <windows.h>
#include <string.h>

typedef HRESULT (WINAPI *create_fn)(HINSTANCE, DWORD, void **, void *);

HRESULT WINAPI DirectInputCreateA(HINSTANCE inst, DWORD version, void **out, void *outer)
{
    static create_fn real;
    if (!real) {
        char path[MAX_PATH];
        HMODULE sys;
        GetSystemDirectoryA(path, sizeof(path) - 12);
        lstrcatA(path, "\\dinput.dll");
        sys = LoadLibraryA(path);
        if (sys) real = (create_fn)GetProcAddress(sys, "DirectInputCreateA");
        if (!real) return E_FAIL;
    }
    return real(inst, version, out, outer);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        char path[MAX_PATH], *slash;
        DisableThreadLibraryCalls(inst);
        GetModuleFileNameA(inst, path, sizeof(path) - 12);
        slash = strrchr(path, '\\');
        if (slash) {
            lstrcpyA(slash + 1, "mm2fix.dll");
            LoadLibraryA(path);
        }
    }
    return TRUE;
}
