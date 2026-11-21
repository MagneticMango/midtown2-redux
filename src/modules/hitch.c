/* hitch: a test aid that makes the game stutter on purpose (off by default).
 *
 * Every [hitch] EveryMs (default 1000) the thread that draws the game is held for
 * [hitch] Ms (default 250). The game then sees one long frame, as on a slow or busy
 * machine, but only while a file named mm2fix.hitch exists in the game folder, so that a
 * test can get through the menus first. Nothing in the game is changed; only its timing. Used to provoke faults that
 * depend on how far things move in one frame (research finding 43). */
#include "../core/mm2fix.h"
#include <stdio.h>

static int g_ms, g_every;
static DWORD g_last;
static LONG g_count;
static char g_trigger[MAX_PATH];

static void tick(void)
{
    DWORD now = GetTickCount(), tid = telemetry_render_thread();
    HANDLE th;
    if (!tid || now - g_last < (DWORD)g_every) return;
    g_last = now;
    if (GetFileAttributesA(g_trigger) == INVALID_FILE_ATTRIBUTES) return;
    th = OpenThread(THREAD_SUSPEND_RESUME, FALSE, tid);
    if (!th) return;
    /* Nothing between suspend and resume may take a lock the held thread could own. */
    if (SuspendThread(th) != (DWORD)-1) { Sleep(g_ms); ResumeThread(th); g_count++; }
    CloseHandle(th);
    if (g_count == 1 || g_count % 100 == 0) log_printf("hitch: %ld stutters of %d ms so far", (long)g_count, g_ms);
}

static void init(void)
{
    g_ms = cfg_int("hitch", "Ms", 250);
    g_every = cfg_int("hitch", "EveryMs", 1000);
    if (g_ms < 1) g_ms = 1;
    if (g_every < 100) g_every = 100;
    snprintf(g_trigger, sizeof(g_trigger), "%smm2fix.hitch", game_dir());
    log_printf("hitch: TEST AID ON: holding the game for %d ms every %d ms while mm2fix.hitch exists", g_ms, g_every);
}

const mm2_module mod_hitch = { "hitch", 0, init, tick };
