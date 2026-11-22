#include "mm2fix.h"
#include "game.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

static const mm2_module *const modules[] = { &mod_crashlog, &mod_gamelog, &mod_cpuspeed, &mod_traffic, &mod_zbuffer, &mod_display, &mod_telemetry, &mod_hangwatch, &mod_heap, &mod_focus, &mod_pad, &mod_hud, &mod_audio, &mod_perf, &mod_scene, &mod_vkr,
    /* after vkr, so that it still sees the draws vkr withholds (hooks installed last are called first) */
    &mod_d3dtrace, &mod_where, &mod_hitch, &mod_warp };
#define NMODULES (sizeof(modules) / sizeof(modules[0]))
static BOOL active[NMODULES];

static char g_dir[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_log_lock;

const char *game_dir(void) { return g_dir; }

/* A copy out of the game's memory that fails instead of faulting. For every read our
 * code reaches by following the game's own pointers (lists, tables): asking the system
 * beforehand whether an address is readable proved unreliable (research 49: three
 * faults in the texture list walk), so the read itself is the test. A fault inside the
 * copy loop is caught by a handler that lets the function go on at its "failed" exit;
 * one thread at a time. */
static volatile LONG g_guard_busy;
static volatile DWORD g_guard_tid;
static void *volatile g_guard_resume;
static volatile LONG g_guard_refused;
static volatile int g_guard_never;
long mem_read_refused(void) { return g_guard_refused; }

static LONG CALLBACK guard_handler(EXCEPTION_POINTERS *x)
{
    if (x->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && g_guard_resume && g_guard_tid == GetCurrentThreadId()) {
        x->ContextRecord->Eip = (DWORD)(ULONG_PTR)g_guard_resume;
        InterlockedIncrement((LONG *)&g_guard_refused);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

__attribute__((noinline, optimize("O1", "no-tree-loop-distribute-patterns")))
int mem_read(void *dst, const void *src, size_t n)
{
    static LONG installed;
    volatile int ok = 0;
    volatile size_t i;
    if ((ULONG_PTR)src < 0x10000 || (ULONG_PTR)src + n < (ULONG_PTR)src) return 0;
    if (!InterlockedExchange(&installed, 1)) AddVectoredExceptionHandler(1, guard_handler); /* in front of the handler that logs exceptions */
    while (InterlockedCompareExchange((LONG *)&g_guard_busy, 1, 0)) Sleep(0);
    g_guard_resume = &&failed;
    if (g_guard_never) goto *g_guard_resume; /* (tells the compiler that the label is reached by more than falling into it) */
    g_guard_tid = GetCurrentThreadId();
    for (i = 0; i < n; i++) ((volatile BYTE *)dst)[i] = ((const volatile BYTE *)src)[i];
    ok = 1;
failed:
    g_guard_tid = 0;
    g_guard_busy = 0;
    return ok;
}

void log_open(void)
{
    char path[MAX_PATH];
    InitializeCriticalSection(&g_log_lock);
    snprintf(path, sizeof(path), "%smm2fix.log", g_dir);
    g_log = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
}

void log_printf(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    DWORD written;
    int n;
    if (g_log == INVALID_HANDLE_VALUE) return;
    n = snprintf(buf, sizeof(buf), "%8lu ", (unsigned long)GetTickCount());
    va_start(ap, fmt);
    n += vsnprintf(buf + n, sizeof(buf) - n - 2, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 3) n = sizeof(buf) - 3;
    buf[n++] = '\r'; buf[n++] = '\n';
    EnterCriticalSection(&g_log_lock);
    WriteFile(g_log, buf, n, &written, NULL);
    LeaveCriticalSection(&g_log_lock);
}

int cfg_int(const char *section, const char *key, int fallback)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%smm2fix.ini", g_dir);
    return (int)GetPrivateProfileIntA(section, key, fallback, path);
}

BOOL patch_bytes(void *addr, const void *bytes, size_t len)
{
    DWORD old;
    if (!VirtualProtect(addr, len, PAGE_EXECUTE_READWRITE, &old)) return FALSE;
    memcpy(addr, bytes, len);
    VirtualProtect(addr, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), addr, len);
    return TRUE;
}

/* Several modules may hook the same vtable slot, and the game recreates its Direct3D
 * device (same vtable) on every resolution change. Remember every hook installed so that
 * each replacement goes into a slot's chain exactly once. */
static struct { void **slot; void *replacement; } g_vhooks[256];
static int g_nvhooks;

void *patch_vtable(void **vtable, int index, void *replacement)
{
    void **slot = &vtable[index];
    void *prev;
    int i;
    for (i = 0; i < g_nvhooks; i++)
        if (g_vhooks[i].slot == slot && g_vhooks[i].replacement == replacement) return NULL;
    if (g_nvhooks == (int)(sizeof(g_vhooks) / sizeof(g_vhooks[0]))) return NULL;
    prev = *slot;
    patch_bytes(slot, &replacement, sizeof(void *));
    g_vhooks[g_nvhooks].slot = slot;
    g_vhooks[g_nvhooks].replacement = replacement;
    g_nvhooks++;
    return prev;
}

void *hook_function(void *target, void *replacement, size_t stolen)
{
    /* Trampoline: the function's first `stolen` bytes, then a jump back to the rest. */
    BYTE *tramp = VirtualAlloc(NULL, stolen + 5, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    BYTE jmp[5];
    if (!tramp || stolen < 5) return NULL;
    memcpy(tramp, target, stolen);
    tramp[stolen] = 0xE9;
    *(DWORD *)(tramp + stolen + 1) = (DWORD)(((BYTE *)target + stolen) - (tramp + stolen + 5));
    jmp[0] = 0xE9;
    *(DWORD *)(jmp + 1) = (DWORD)((BYTE *)replacement - ((BYTE *)target + 5));
    if (!patch_bytes(target, jmp, sizeof(jmp))) return NULL;
    return tramp;
}

void *patch_import(const char *dll, const char *func, void *replacement)
{
    BYTE *base = (BYTE *)GetModuleHandleA(NULL);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    IMAGE_IMPORT_DESCRIPTOR *imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir->VirtualAddress);
    for (; imp->Name; imp++) {
        IMAGE_THUNK_DATA *names, *slots;
        if (lstrcmpiA((const char *)base + imp->Name, dll) != 0) continue;
        names = (IMAGE_THUNK_DATA *)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        slots = (IMAGE_THUNK_DATA *)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            IMAGE_IMPORT_BY_NAME *ibn;
            if (names->u1.Ordinal & IMAGE_ORDINAL_FLAG) continue;
            ibn = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            if (strcmp((const char *)ibn->Name, func) == 0) {
                void *prev = (void *)slots->u1.Function;
                patch_bytes(&slots->u1.Function, &replacement, sizeof(void *));
                return prev;
            }
        }
    }
    return NULL;
}

const char *describe_addr(const void *addr, char *buf, size_t len)
{
    MEMORY_BASIC_INFORMATION mbi;
    char mod[MAX_PATH];
    const char *name;
    if (!VirtualQuery(addr, &mbi, sizeof(mbi)) || !mbi.AllocationBase ||
        !GetModuleFileNameA((HMODULE)mbi.AllocationBase, mod, sizeof(mod))) {
        snprintf(buf, len, "%p", addr);
        return buf;
    }
    name = strrchr(mod, '\\');
    name = name ? name + 1 : mod;
    snprintf(buf, len, "%p %s+0x%lx", addr, name, (unsigned long)((const BYTE *)addr - (const BYTE *)mbi.AllocationBase));
    return buf;
}

static DWORD WINAPI watcher(void *unused)
{
    (void)unused;
    for (;;) {
        size_t i;
        for (i = 0; i < NMODULES; i++)
            if (active[i] && modules[i]->tick) modules[i]->tick();
        Sleep(50);
    }
    return 0;
}

static BOOL is_supported_game(void)
{
    MEMORY_BASIC_INFORMATION mbi;
    const char *p = (const char *)GAME_BUILD_STRING_ADDR;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return FALSE;
    if (mbi.AllocationBase != (void *)GetModuleHandleA(NULL)) return FALSE;
    return memcmp(p, GAME_BUILD_STRING, sizeof(GAME_BUILD_STRING)) == 0;
}

static void start(void)
{
    char *slash;
    size_t i;
    GetModuleFileNameA(NULL, g_dir, sizeof(g_dir));
    slash = strrchr(g_dir, '\\');
    if (slash) slash[1] = 0;
    log_open();
    log_printf("mm2fix loaded (built %s %s)", __DATE__, __TIME__);
    if (!is_supported_game()) {
        /* Unknown exe: every address we know would be wrong. Touch nothing. */
        log_printf("not midtown2.exe build 3393: no patches applied");
        return;
    }
    log_printf("game build 3393 recognised");
    for (i = 0; i < NMODULES; i++) {
        active[i] = cfg_int(modules[i]->name, "Enabled", modules[i]->enabled_by_default) != 0;
        log_printf("module %s: %s", modules[i]->name, active[i] ? "on" : "off");
        if (active[i] && modules[i]->init) modules[i]->init();
    }
    CloseHandle(CreateThread(NULL, 0, watcher, NULL, 0, NULL));
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void *reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        start();
    }
    return TRUE;
}
