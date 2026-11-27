/* freeze: stop the game where it is, without the pause menu (research 98).
 *
 * F7 (or an empty file "mm2fix.freeze" in the game folder) sets the game's own pause flag, the
 * one its pause menu sets, but opens no menu: cars, people, the clock and the camera stand
 * still while the game goes on drawing the frame, so a picture with an effect on and one with
 * it off (F8, F9, F10, or the switch files) show exactly the same moment (the owner,
 * 2026-11-27: "I want a way to make exact comparison pictures between effects on and off").
 * F7 again lets the game run. A pause the game's own menu set is left alone (F7 does not undo
 * it); when the menu clears the flag, the freeze is over as well.
 *
 * The game's follow camera still eases on while paused, by fractions of a millimetre: our renderer
 * holds its view meanwhile (vkr_state.inc, hold_view) and its clock (water, wind, rain rings)
 * stands, so two frozen pictures are the same to the capture's noise (research 98). The game's
 * own renderer (F10) shows the easing.
 *
 * The flag is the byte at GAME_ROOT_PAUSED (src/core/game.h: how it was found). */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <stdio.h>

static const BYTE expect_root[] = { 0xB9, 0x38, 0x17, 0x66, 0x00 }; /* at GAME_ROOT_USE: mov ecx, the root object */
static int g_ok, g_frozen, g_key_was_down;

int freeze_active(void) { return g_frozen; }

static void set_paused(BYTE on)
{
    *(volatile BYTE *)GAME_ROOT_PAUSED = on;
}

static void tick(void)
{
    char path[MAX_PATH];
    int down, press;
    BYTE paused;
    if (!g_ok) return;
    down = (GetAsyncKeyState(VK_F7) & 0x8000) != 0;
    press = down && !g_key_was_down;
    g_key_was_down = down;
    snprintf(path, sizeof(path), "%smm2fix.freeze", game_dir());
    if (DeleteFileA(path)) press = 1;
    paused = *(volatile BYTE *)GAME_ROOT_PAUSED;
    if (g_frozen && !paused) { g_frozen = 0; log_printf("freeze: the game runs again (its pause menu ended the freeze)"); }
    if (!press) return;
    if (g_frozen) {
        set_paused(0); g_frozen = 0;
        log_printf("freeze: the game runs again");
    } else if (!paused) {
        set_paused(1); g_frozen = 1;
        log_printf("freeze: the game frozen (its pause flag set, no menu); F7 again to go on");
    } else
        log_printf("freeze: the game is paused by its own menu: left as it is");
}

static void init(void)
{
    if (memcmp((const void *)GAME_ROOT_USE, expect_root, sizeof(expect_root)) != 0) {
        log_printf("freeze: the code at %08x is not as expected: not installed", (unsigned)GAME_ROOT_USE);
        return;
    }
    g_ok = 1;
    log_printf("freeze: F7 (or the file mm2fix.freeze) freezes the game without its menu");
}

const mm2_module mod_freeze = { "freeze", 1, init, tick };
