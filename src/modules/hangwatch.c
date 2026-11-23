/* hangwatch: when the game has drawn no frame for a while, record where its main thread
 * is: registers and the return addresses on its stack. A diagnostic for hangs, which
 * raise no exception and so never reach crashlog. Needs the telemetry module.
 * Long loads also trip it; the dump is harmless. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <tlhelp32.h>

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
    int i, n = 0, have;
    if (!th) { log_printf("hangwatch: cannot open thread %lu", tid); return; }
    SuspendThread(th);
    c.ContextFlags = CONTEXT_FULL;
    /* While the thread is stopped: only copy. Nothing that takes a lock it may hold (the
     * log's, the loader's): we would wait for it for ever and never let it run again. */
    have = GetThreadContext(th, &c);
    if (have) ReadProcessMemory(GetCurrentProcess(), (void *)c.Esp, words, sizeof(words), &got); /* (fails cleanly on unreadable pages) */
    ResumeThread(th);
    CloseHandle(th);
    if (!have) { log_printf("hangwatch: thread %lu: its registers could not be read", tid); return; }
    log_printf("hangwatch: thread %lu eip=%s", tid, describe_addr((void *)c.Eip, buf, sizeof(buf)));
    log_printf("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx esp=%08lx ebp=%08lx",
               c.Eax, c.Ebx, c.Ecx, c.Edx, c.Esi, c.Edi, c.Esp, c.Ebp);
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

/* The process's oldest thread: the game's main thread. Used before any frame has been
 * drawn, when telemetry cannot name the render thread yet. */
static DWORD oldest_thread(void)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    ULONGLONG best = ~0ULL;
    DWORD tid = 0, pid = GetCurrentProcessId();
    if (snap == INVALID_HANDLE_VALUE) return 0;
    te.dwSize = sizeof(te);
    if (Thread32First(snap, &te)) do {
        HANDLE th;
        FILETIME created, a, b, c;
        if (te.th32OwnerProcessID != pid) continue;
        th = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (!th) continue;
        if (GetThreadTimes(th, &created, &a, &b, &c)) {
            ULONGLONG t = ((ULONGLONG)created.dwHighDateTime << 32) | created.dwLowDateTime;
            if (t < best) { best = t; tid = te.th32ThreadID; }
        }
        CloseHandle(th);
    } while (Thread32Next(snap, &te));
    CloseHandle(snap);
    return tid;
}

static int g_start_dumps;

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
    if (frames == 0) {
        /* Nothing drawn yet: a start that takes over 30 s is stuck. Dump twice, 30 s apart. */
        if (g_start_dumps < 2 && now - g_last_change > 30000u * (DWORD)(g_start_dumps + 1)) {
            log_printf("hangwatch: no frame %lu ms after start", now - g_last_change);
            dump_thread(oldest_thread());
            g_start_dumps++;
        }
        return;
    }
    if (!tid) return;
    /* first dump after the stall time, then one more a minute later to see if it moved */
    if ((!g_dumped_at && now - g_last_change > (DWORD)g_stall_ms) ||
        (g_dumped_at == 1 && now - g_last_change > (DWORD)g_stall_ms + 60000)) {
        log_printf("hangwatch: no frame for %lu ms", now - g_last_change);
        dump_thread(tid);
        g_dumped_at++;
    }
}

const mm2_module mod_hangwatch = { "hangwatch", 1, init, tick };
