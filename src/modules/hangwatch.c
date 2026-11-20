/* hangwatch: when the game has drawn no frame for a while, record where its main thread
 * is: registers and the return addresses on its stack. A diagnostic for hangs, which
 * raise no exception and so never reach crashlog. Needs the telemetry module.
 * Long loads also trip it; the dump is harmless. */
#include "../core/mm2fix.h"
#include "../core/game.h"

static LONG g_last_frames;
static DWORD g_last_change, g_dumped_at;
static int g_stall_ms;

static void dump_thread(DWORD tid)
{
    HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, tid);
    CONTEXT c;
    char buf[300];
    DWORD words[512];
    SIZE_T got = 0;
    int i, n = 0;
    if (!th) { log_printf("hangwatch: cannot open thread %lu", tid); return; }
    SuspendThread(th);
    c.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(th, &c)) {
        log_printf("hangwatch: thread %lu eip=%s", tid, describe_addr((void *)c.Eip, buf, sizeof(buf)));
        log_printf("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx esp=%08lx ebp=%08lx",
                   c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Esp, c.Ebp);
        /* Copy the stack while the thread is stopped; ReadProcessMemory fails cleanly on
         * unreadable pages. */
        ReadProcessMemory(GetCurrentProcess(), (void *)c.Esp, words, sizeof(words), &got);
    }
    ResumeThread(th);
    CloseHandle(th);
    for (i = 0; i < (int)(got / 4) && n < 40; i++) {
        MEMORY_BASIC_INFORMATION mbi;
        if (words[i] < 0x10000) continue;
        /* any word pointing into executable memory: a likely return address */
        if (!VirtualQuery((void *)words[i], &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) continue;
        if (!(mbi.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) continue;
        log_printf("  stack+%03x: %s", i * 4, describe_addr((void *)words[i], buf, sizeof(buf)));
        n++;
    }
}

static void init(void)
{
    g_stall_ms = cfg_int("hangwatch", "StallSeconds", 10) * 1000;
    g_last_change = GetTickCount();
}

static void tick(void)
{
    LONG frames = telemetry_frames();
    DWORD now = GetTickCount(), tid = telemetry_render_thread();
    if (frames != g_last_frames) {
        if (g_dumped_at) log_printf("hangwatch: frames resumed after %lu ms", now - g_last_change);
        g_last_frames = frames;
        g_last_change = now;
        g_dumped_at = 0;
        return;
    }
    if (!tid || frames == 0) return;
    /* first dump after the stall time, then one more a minute later to see if it moved */
    if ((!g_dumped_at && now - g_last_change > (DWORD)g_stall_ms) ||
        (g_dumped_at == 1 && now - g_last_change > (DWORD)g_stall_ms + 60000)) {
        log_printf("hangwatch: no frame for %lu ms", now - g_last_change);
        dump_thread(tid);
        g_dumped_at++;
    }
}

const mm2_module mod_hangwatch = { "hangwatch", 1, init, tick };
