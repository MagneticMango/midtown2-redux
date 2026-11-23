/* sources:
 * The settings menu's keys (src/modules/vkr_menu.c, taken in whole: its few system calls
 * are replaced here). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

/* what the menu asks of the system */
static unsigned t_now, t_keys;
static int t_saves;
static unsigned menu_now(void) { return t_now; }
static unsigned menu_keys(void) { return t_keys; }
static int menu_write(const char *key, const char *text, const char *path) { (void)key; (void)text; (void)path; t_saves++; return 1; }
static int menu_read(const char *key, const char *path) { (void)key; (void)path; return -1; }
static void log_printf(const char *fmt, ...) { (void)fmt; }
static const char *game_dir(void) { return ""; }
#define MAX_PATH 260
#include "../../src/modules/vkr_menu.c"

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int sw = 0;
static float pct = 0.5f;
static menu_item items[] = {
    { "HEADING", MENU_HEADING, NULL, NULL, 0, 0 },
    { "A SWITCH", MENU_SWITCH, &sw, "Switch", 0, 0 },
    { "A VALUE", MENU_PERCENT, &pct, "Value", 10, 200 },
    { "SAVE AS DEFAULT", MENU_SAVE, NULL, NULL, 0, 0 },
};
#define N 4

/* one look at the keys, 50 ms after the last (the watcher's rhythm) */
static void look(unsigned keys) { t_keys = keys; t_now += 50; menu_tick(items, N); }
static void press(unsigned key) { look(MENU_K_FOCUS | key); look(MENU_K_FOCUS); }
static int percent(void) { return (int)(pct * 100.0f + 0.5f); }

int main(void)
{
    int i;
    look(MENU_K_FOCUS);
    CHECK(!menu_open(), "open at the start");

    /* another program has the keyboard: nothing reacts, and a key still held when the game
     * comes back to the front does not count as pressed */
    look(MENU_K_F9); look(0);
    CHECK(!menu_open(), "F9 opened the menu while another program had the keyboard");
    look(MENU_K_F9); look(MENU_K_FOCUS | MENU_K_F9); look(MENU_K_FOCUS);
    CHECK(!menu_open(), "a key held while the game came to the front counted as pressed");

    press(MENU_K_F9);
    CHECK(menu_open(), "F9 does not open the menu");
    press(MENU_K_RIGHT);
    CHECK(sw == 1, "right on a switch: on");
    press(MENU_K_RETURN);
    CHECK(sw == 0, "Enter on a switch switches it over (was on)");
    press(MENU_K_RETURN);
    CHECK(sw == 1, "Enter on a switch switches it over (was off)");
    press(MENU_K_LEFT);
    CHECK(sw == 0, "left on a switch: off");

    press(MENU_K_DOWN);
    press(MENU_K_RIGHT);
    CHECK(percent() == 60, "right on a value: one step up, got %d", percent());
    press(MENU_K_RETURN);
    CHECK(percent() == 60, "Enter changed a value (%d): it is for switches and for saving", percent());
    press(MENU_K_END); press(MENU_K_PGUP); press(MENU_K_HOME);
    CHECK(percent() == 50 && sw == 1, "End, Page Up, Home: value %d, switch %d", percent(), sw);
    press(MENU_K_PGDN);

    /* with the keyboard elsewhere the open menu changes nothing either */
    look(MENU_K_RIGHT); look(0); look(MENU_K_RETURN); look(0);
    CHECK(percent() == 50, "a value changed while another program had the keyboard");

    /* a key held runs the value after half a second, up to its limit */
    for (i = 0; i < 400; i++) look(MENU_K_FOCUS | MENU_K_RIGHT);
    look(MENU_K_FOCUS);
    CHECK(percent() == 200, "held right: %d, limit 200", percent());

    /* saving: once per press, however long Enter is held; never without the keyboard */
    press(MENU_K_DOWN);
    t_saves = 0;
    for (i = 0; i < 60; i++) look(MENU_K_FOCUS | MENU_K_RETURN);
    look(MENU_K_FOCUS);
    CHECK(t_saves == 2, "one press of Enter held for three seconds wrote the settings %d times (two keys: once)", t_saves / 2);
    look(MENU_K_RETURN); look(0);
    CHECK(t_saves == 2, "saved while another program had the keyboard");

    {   /* the frame rate is in the panel */
        static uint8_t a[400 * 300 * 4], b[400 * 300 * 4];
        menu_draw(a, 400, 300, items, N, NULL, NULL);
        menu_draw(b, 400, 300, items, N, NULL, "60 FPS");
        CHECK(memcmp(a, b, sizeof(a)) != 0, "the status text (frame rate) is not drawn");
    }
    look(MENU_K_FOCUS); /* the game has the keyboard again */
    press(MENU_K_F9);
    CHECK(!menu_open(), "F9 does not close the menu");
    {
        /* the keys the menu is worked with do not reach the game while it is open */
        unsigned char kb[256];
        int was_open = menu_open();
        if (!was_open) press(MENU_K_F9);
        memset(kb, 0, sizeof(kb)); kb[0xC8] = kb[0xCB] = kb[0x1C] = kb[0x39] = kb[0x1E] = 0x80; /* Up, Left, Enter, space, A */
        CHECK(menu_take_keys(kb, sizeof(kb)) == 3, "three of the menu's keys were down");
        CHECK(!kb[0xC8] && !kb[0xCB] && !kb[0x1C], "Up, Left and Enter are the menu's while it is open");
        CHECK(kb[0x39] == 0x80 && kb[0x1E] == 0x80, "the hand brake and the letters stay the game's");
        press(MENU_K_F9); /* shut */
        memset(kb, 0, sizeof(kb)); kb[0xC8] = kb[0xCB] = 0x80;
        CHECK(menu_take_keys(kb, sizeof(kb)) == 0 && kb[0xC8] == 0x80 && kb[0xCB] == 0x80, "with the menu shut every key is the game's");
        CHECK(menu_take_keys(kb, 20) == 0 && menu_take_keys(NULL, 256) == 0, "anything but a keyboard table is left alone");
        if (was_open) press(MENU_K_F9);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
