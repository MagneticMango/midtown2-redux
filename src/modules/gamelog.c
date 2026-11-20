/* gamelog: copy the game's own debug output into mm2fix.log.
 * The engine reports through OutputDebugStringA, which nobody sees without a debugger. */
#include "../core/mm2fix.h"
#include <string.h>

static void (WINAPI *real_ods)(const char *);
static int g_passthrough;
static char g_line[900];
static size_t g_len;
static CRITICAL_SECTION g_lock;

static void WINAPI my_ods(const char *s)
{
    if (s) {
        EnterCriticalSection(&g_lock);
        for (; *s; s++) {
            if (*s == '\n' || g_len == sizeof(g_line) - 1) {
                g_line[g_len] = 0;
                if (g_len) log_printf("game: %s", g_line);
                g_len = 0;
            } else if (*s != '\r') {
                g_line[g_len++] = *s;
            }
        }
        LeaveCriticalSection(&g_lock);
    }
    if (g_passthrough && real_ods) real_ods(s);
}

static void init(void)
{
    InitializeCriticalSection(&g_lock);
    g_passthrough = cfg_int("gamelog", "PassThrough", 1);
    real_ods = patch_import("KERNEL32.dll", "OutputDebugStringA", my_ods);
    if (!real_ods) log_printf("gamelog: OutputDebugStringA import not found");
}

const mm2_module mod_gamelog = { "gamelog", 1, init, NULL };
