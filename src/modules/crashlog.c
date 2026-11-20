/* crashlog: record every hardware exception in the game process, with registers, the
 * faulting address and a stack trace, before the game's own handler or the OS sees it.
 * A diagnostic, not a fix: it changes nothing about how the exception is handled. */
#include "../core/mm2fix.h"
#include "../core/game.h"

static LONG g_count;

static BOOL readable(const void *p, size_t len)
{
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return FALSE;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return FALSE;
    return (const BYTE *)p + len <= (const BYTE *)mbi.BaseAddress + mbi.RegionSize;
}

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

static LONG WINAPI on_exception(EXCEPTION_POINTERS *ep)
{
    EXCEPTION_RECORD *r = ep->ExceptionRecord;
    CONTEXT *c = ep->ContextRecord;
    char buf[300];
    DWORD *sp, frame;
    int i, n;

    if (!is_fatal_kind(r->ExceptionCode)) return EXCEPTION_CONTINUE_SEARCH;
    if (InterlockedIncrement(&g_count) > 40) return EXCEPTION_CONTINUE_SEARCH; /* keep the log bounded */

    log_printf("EXCEPTION #%ld code=%08lx at %s thread=%lu", g_count, r->ExceptionCode,
               describe_addr(r->ExceptionAddress, buf, sizeof(buf)), GetCurrentThreadId());
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
        log_printf("  %s address %08lx", r->ExceptionInformation[0] == 0 ? "read of" :
                   r->ExceptionInformation[0] == 1 ? "write to" : "execute at",
                   (unsigned long)r->ExceptionInformation[1]);
    log_printf("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx",
               c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi);
    log_printf("  eip=%08lx esp=%08lx ebp=%08lx efl=%08lx", c->Eip, c->Esp, c->Ebp, c->EFlags);

    /* Frame-pointer walk. The game is built with frame pointers in most functions. */
    frame = c->Ebp;
    for (i = 0; i < 24 && readable((void *)frame, 8); i++) {
        DWORD ret = ((DWORD *)frame)[1], next = ((DWORD *)frame)[0];
        log_printf("  frame %2d: return %s", i, describe_addr((void *)ret, buf, sizeof(buf)));
        if (next <= frame) break;
        frame = next;
    }
    /* Stack scan: any word that points into the game's code. Catches frames the walk
     * misses; also lists stale values, so read it as hints. */
    sp = (DWORD *)c->Esp;
    for (i = 0, n = 0; i < 256 && n < 32 && readable(sp + i, 4); i++) {
        if (sp[i] >= GAME_TEXT_START && sp[i] < GAME_TEXT_END) {
            log_printf("  stack+%03x: %08lx", i * 4, sp[i]);
            n++;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static void init(void)
{
    AddVectoredExceptionHandler(1, on_exception);
}

const mm2_module mod_crashlog = { "crashlog", 1, init, NULL };
