/* crashlog: record every hardware exception in the game process, with registers, the
 * faulting address and a stack trace, before the game's own handler or the OS sees it.
 * A diagnostic, not a fix: it changes nothing about how the exception is handled. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "crashlog_policy.h"

static LONG g_count;
static crash_policy g_policy;
static CRITICAL_SECTION g_policy_lock;
static volatile LONG g_self_test; /* the test's own exception is under way: carry on after it */

static BOOL is_fatal_kind(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION: case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW: case EXCEPTION_IN_PAGE_ERROR:
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: case EXCEPTION_FLT_DIVIDE_BY_ZERO:
    case EXCEPTION_FLT_INVALID_OPERATION: case EXCEPTION_DATATYPE_MISALIGNMENT:
        return TRUE;
    }
    return FALSE;
}

static void walk(DWORD frame, DWORD esp);

static LONG WINAPI on_exception(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *r = ep->ExceptionRecord;
    CONTEXT *c = ep->ContextRecord;
    char buf[300];
    long times;
    int write;

    if (!is_fatal_kind(r->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
    if (mem_read_under_way()) return EXCEPTION_CONTINUE_SEARCH; /* a guarded read that is being refused: no fault of anyone's, and our own walk below makes such reads */
    InterlockedIncrement(&g_count);
    EnterCriticalSection(&g_policy_lock);
    write = crash_policy_ask(&g_policy, (unsigned long)(ULONG_PTR)r->ExceptionAddress, &times);
    LeaveCriticalSection(&g_policy_lock);
    if (!write) { /* the same place again: every 100th time one line, so that the count is in the log */
        if (times > 0 && times % 100 == 0) log_printf("EXCEPTION again at %s: %ld times so far (recorded in full the first %d)", describe_addr(r->ExceptionAddress, buf, sizeof(buf)), times, CRASH_PER_PLACE);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    log_printf("EXCEPTION #%ld code=%08lx at %s thread=%lu", g_count, r->ExceptionCode,
               describe_addr(r->ExceptionAddress, buf, sizeof(buf)), GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        log_printf("  %s address %08lx", r->ExceptionInformation[0] == 0 ? "read of" :
                   r->ExceptionInformation[0] == 1 ? "write to" : "execute at",
                   (unsigned long)r->ExceptionInformation[1]);
    log_printf("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx",
               c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi);
    log_printf("  eip=%08lx esp=%08lx ebp=%08lx efl=%08lx", c->Eip, c->Esp, c->Ebp, c->EFlags);

    walk(c->Ebp, c->Esp);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void walk(DWORD frame, DWORD esp)
{
    char buf[300];
    DWORD pair[2], word;
    int i, n;
    /* Frame-pointer walk. The game is built with frame pointers in most functions. */
    /* (read with the guard: at a fault the frame pointer may point anywhere) */
    for (i = 0; i < 24 && mem_read(pair, (const void *)(ULONG_PTR)frame, 8); i++) {
        DWORD ret = pair[1], next = pair[0];
        log_printf("  frame %2d: return %s", i, describe_addr((void *)ret, buf, sizeof(buf)));
        if (next <= frame) break;
        frame = next;
    }
    /* Stack scan: any word that points into the game's code. Catches frames the walk
     * misses; also lists stale values, so read it as hints. */
    for (i = 0, n = 0; i < 256 && n < 32 && mem_read(&word, (const void *)(ULONG_PTR)(esp + (DWORD)i * 4), 4); i++) {
        if (word >= GAME_TEXT_START && word < GAME_TEXT_END) {
            log_printf("  stack+%03x: %08lx", i * 4, word);
            n++;
        }
    }
}

/* [crashlog] SelfTest=1 (the smoke test): one exception raised on purpose at start, to show
 * that a record is written at all. Every test that says "no EXCEPTION record" rests on that. */
static LONG WINAPI after_self_test(EXCEPTION_POINTERS *ep)
{
    (void)ep;
    return g_self_test ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}

static void init(void)
{
    InitializeCriticalSection(&g_policy_lock);
    AddVectoredExceptionHandler(1, on_exception);
    if (cfg_int("crashlog", "SelfTest", 0)) {
        ULONG_PTR args[2] = { 0, 0x24 }; /* "read of address 0x24" */
        void *h = AddVectoredExceptionHandler(0, after_self_test); /* called last: lets the program go on */
        g_self_test = 1;
        RaiseException(EXCEPTION_ACCESS_VIOLATION, 0, 2, args);
        g_self_test = 0;
        RemoveVectoredExceptionHandler(h);
        log_printf("crashlog: self-test: the record above was raised on purpose (%ld exception so far)", g_count);
        {   /* and the walk over a stack that cannot be read (a fault with a wild frame pointer): it must end, without a record of its own */
            BYTE *wild = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_NOACCESS);
            long before = mem_read_refused();
            if (wild) { walk((DWORD)(ULONG_PTR)wild + 16, (DWORD)(ULONG_PTR)wild + 64); VirtualFree(wild, 0, MEM_RELEASE); }
            log_printf("crashlog: self-test: walk over unreadable memory ended, %ld reads refused, %ld exception so far", mem_read_refused() - before, g_count);
        }
    }
}

const mm2_module mod_crashlog = { "crashlog", 1, init, NULL };
