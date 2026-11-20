/* focus: wake the game when it has been left paused after losing focus.
 *
 * The game pauses itself while it is not the active application: its window procedure
 * sets a flag on WM_ACTIVATEAPP(FALSE) and the message loop then blocks until
 * WM_ACTIVATEAPP(TRUE) clears it. Under Wine (seen in gamescope) the second message can
 * fail to arrive when the other window closes, and the game stays frozen on its last
 * frame although it is in front again.
 *
 * Every tick: if the game is paused this way and no other application's window is in the
 * foreground, hand it the activation message it is waiting for. With
 * [focus] RunInBackground=1 the game is woken even while another application is in front. */
#include "../core/mm2fix.h"
#include "../core/game.h"

static int g_background;
static int g_paused_ticks;
static DWORD g_last_flags = 0xFFFFFFFF;

static void tick(void)
{
    HWND hwnd = *(HWND *)GAME_HWND_ADDR;
    DWORD flags = *(volatile DWORD *)GAME_PUMP_FLAGS_ADDR;
    HWND fg;
    DWORD fg_pid = 0;
    int ours;
    if (!hwnd) return;
    if ((flags & GAME_PUMP_INACTIVE) != (g_last_flags & GAME_PUMP_INACTIVE) && g_last_flags != 0xFFFFFFFF)
        log_printf("focus: game %s (flags %#lx)", (flags & GAME_PUMP_INACTIVE) ? "paused: not the active application" : "active again",
                   (unsigned long)flags);
    g_last_flags = flags;
    if (!(flags & GAME_PUMP_INACTIVE)) {
        g_paused_ticks = 0;
        return;
    }
    fg = GetForegroundWindow();
    if (fg) GetWindowThreadProcessId(fg, &fg_pid);
    ours = !fg || fg == GetDesktopWindow() || fg_pid == GetCurrentProcessId();
    if (!ours && !g_background) {
        g_paused_ticks = 0;
        return;
    }
    /* Give the system half a second to deliver the message itself, then every second. */
    if (++g_paused_ticks % 20 == 10) {
        log_printf("focus: still paused with %s in front, sending the activation", ours ? "no other application" : "another application");
        if (ours) SetForegroundWindow(hwnd);
        PostMessageA(hwnd, WM_ACTIVATEAPP, TRUE, 0);
    }
}

static void init(void)
{
    g_background = cfg_int("focus", "RunInBackground", 0);
}

const mm2_module mod_focus = { "focus", 1, init, tick };
