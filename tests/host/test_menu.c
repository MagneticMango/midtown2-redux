/* sources:
 * The settings menu's keys (src/modules/vkr_menu.c, taken in whole: its few system calls
 * are replaced here). */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

#include "../../src/modules/vkr_menu.h"

/* what the menu asks of the system */
static unsigned t_now, t_keys;
static int t_saves;
static unsigned menu_now(void) { return t_now; }
static unsigned menu_keys(void) { return t_keys; }
/* the saved defaults: a small store of section, key, value */
static struct { char section[16], key[32]; int v; } t_store[64];
static int t_nstore;
static int menu_write(const char *section, const char *key, const char *text, const char *path)
{
    int i;
    (void)path; t_saves++;
    for (i = 0; i < t_nstore && (strcmp(t_store[i].section, section) || strcmp(t_store[i].key, key)); i++) {}
    if (i == t_nstore && t_nstore < 64) t_nstore++;
    snprintf(t_store[i].section, sizeof(t_store[i].section), "%s", section);
    snprintf(t_store[i].key, sizeof(t_store[i].key), "%s", key);
    t_store[i].v = atoi(text);
    return 1;
}
static int menu_read(const char *section, const char *key, const char *path)
{
    int i;
    (void)path;
    for (i = 0; i < t_nstore; i++) if (!strcmp(t_store[i].section, section) && !strcmp(t_store[i].key, key)) return t_store[i].v;
    return MENU_ABSENT;
}
static int stored(const char *section, const char *key) { return menu_read(section, key, ""); }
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
    {   /* a second column (research 83: the "Enhanced options"): drawn beside the first, the mouse
         * finds its lines, and the keys go down into it from the first column's last line */
        static int sw1, sw2;
        static float v1 = 0.5f;
        static menu_item two[] = {
            { "LOOK", MENU_HEADING, NULL, NULL, 0, 0 },
            { "FIRST SWITCH", MENU_SWITCH, &sw1, "First", 0, 0 },
            { "FIRST VALUE", MENU_PERCENT, &v1, "FirstValue", 10, 200 },
            { "ENHANCED OPTIONS", MENU_COLUMN, NULL, NULL, 0, 0 },
            { "SECOND SWITCH", MENU_SWITCH, &sw2, "Second", 0, 0 },
        };
        static uint8_t a[700 * 300 * 4];
        int x, any = 0, n2 = (int)(sizeof(two) / sizeof(two[0]));
        if (!menu_open()) press(MENU_K_F9);
        CHECK(menu_open(), "the menu did not open");
        menu_draw(a, 700, 300, two, n2, NULL, NULL);
        /* (scale 1 below 900 pixels: a column is 46 letters of 6 pixels and 16 more wide, from x 12) */
        for (x = 12 + 292 + 20; x < 12 + 2 * 292 - 20 && !any; x++) any = a[(40 * 700 + x) * 4 + 3] != 0;
        CHECK(any, "nothing drawn where the second column stands");
        /* its switch: column 1, row 1 (the column's heading is row 0); lines from y 29, 10 pixels each */
        sw2 = 0;
        menu_mouse(two, n2, 700, 300, 12 + 292 + 60, 29 + 10 + 4, 1, 0); menu_mouse(two, n2, 700, 300, 12 + 292 + 60, 29 + 10 + 4, 0, 0);
        CHECK(sw2 == 1 && sw1 == 0, "a click on the second column's switch: second %d, first %d", sw2, sw1);
        menu_mouse(two, n2, 700, 300, 12 + 60, 29 + 10 + 4, 1, 0); menu_mouse(two, n2, 700, 300, 12 + 60, 29 + 10 + 4, 0, 0);
        CHECK(sw1 == 1 && sw2 == 1, "a click on the first column's switch: first %d, second %d", sw1, sw2);
        menu_mouse(two, n2, 700, 300, -1, -1, 0, 0);
        /* keys: from the first value, down lands on the second column's switch */
        menu_mouse(two, n2, 700, 300, 12 + 60, 29 + 2 * 10 + 4, 0, 0); /* (the pointer chooses the line) */
        menu_mouse(two, n2, 700, 300, -1, -1, 0, 0);
#define PRESS2(k) do { t_keys = MENU_K_FOCUS | (k); t_now += 50; menu_tick(two, n2); t_keys = MENU_K_FOCUS; t_now += 50; menu_tick(two, n2); } while (0)
        PRESS2(MENU_K_DOWN); PRESS2(MENU_K_LEFT);
        CHECK(sw2 == 0, "down from the first column's last line and left: the second column's switch is still %d", sw2);
        PRESS2(MENU_K_F9);
#undef PRESS2
    }
    {   /* a line of named choices (edge smoothing): steps through them, never runs when held,
         * Enter changes nothing; it is saved the moment it changes (it applies at the next
         * start, research 106), and its note is the bottom line while it is chosen */
        static int msaa = 4;
        static const int codes[] = { 1, 2, 4, 8 };
        static const char *const names[] = { "OFF", "2X", "4X", "8X" };
        static menu_item ch[] = {
            { "EDGE SMOOTHING (MSAA)", MENU_CHOICE, &msaa, "Msaa", 0, 0, NULL, NULL, codes, names, 4, "APPLIES AT THE NEXT START", 1 },
        };
        char text[32];
#define PRESS1(k) do { t_keys = MENU_K_FOCUS | (k); t_now += 50; menu_tick(ch, 1); t_keys = MENU_K_FOCUS; t_now += 50; menu_tick(ch, 1); } while (0)
        if (!menu_open()) PRESS1(MENU_K_F9);
        CHECK(menu_open(), "the menu did not open");
        menu_value(&ch[0], text, sizeof(text));
        CHECK(!strcmp(text, "4X"), "4 samples shown as %s", text);
        PRESS1(MENU_K_RIGHT);
        CHECK(msaa == 8, "right: the next choice, got %d", msaa);
        CHECK(stored("vkr", "Msaa") == 8, "a line that applies at the next start is saved at once: %d", stored("vkr", "Msaa"));
        PRESS1(MENU_K_RIGHT);
        CHECK(msaa == 8, "right on the last choice stays: %d", msaa);
        PRESS1(MENU_K_RETURN);
        CHECK(msaa == 8, "Enter changed a choice: %d", msaa);
        for (i = 0; i < 4; i++) PRESS1(MENU_K_LEFT);
        CHECK(msaa == 1, "left four times: the first choice, got %d", msaa);
        menu_value(&ch[0], text, sizeof(text));
        CHECK(!strcmp(text, "OFF"), "1 sample shown as %s", text);
        for (i = 0; i < 80; i++) { t_keys = MENU_K_FOCUS | MENU_K_RIGHT; t_now += 50; menu_tick(ch, 1); }
        PRESS1(0);
        CHECK(msaa == 2, "held right for four seconds: one step only (a choice does not run), got %d", msaa);
        CHECK(menu_note(ch, 1) && !strcmp(menu_note(ch, 1), "APPLIES AT THE NEXT START"), "the chosen line's note");
        msaa = 3;   /* a value mm2fix.ini set that is not among the choices */
        menu_value(&ch[0], text, sizeof(text));
        CHECK(!strcmp(text, "3"), "a value not among the choices shown as itself: %s", text);
        PRESS1(MENU_K_RIGHT);
        CHECK(msaa == 1, "right from a value not among the choices: the first, got %d", msaa);
        msaa = 3; PRESS1(MENU_K_LEFT);
        CHECK(msaa == 8, "left from a value not among the choices: the last, got %d", msaa);
        /* the mouse: left raises, right lowers, one step per click */
        menu_mouse(ch, 1, 700, 300, 60, 29 + 4, 0, 0);
        menu_mouse(ch, 1, 700, 300, 60, 29 + 4, 0, 1); menu_mouse(ch, 1, 700, 300, 60, 29 + 4, 0, 0);
        CHECK(msaa == 4, "a right click: one choice down, got %d", msaa);
        for (i = 0; i < 40; i++) { t_now += 100; menu_mouse(ch, 1, 700, 300, 60, 29 + 4, 1, 0); }
        menu_mouse(ch, 1, 700, 300, 60, 29 + 4, 0, 0); menu_mouse(ch, 1, 700, 300, -1, -1, 0, 0);
        CHECK(msaa == 8, "the left button held: one step only, got %d", msaa);
        /* read back at the next start */
        msaa = 1; t_nstore = 0;
        menu_write("vkr", "Msaa", "2", "");
        menu_load(ch, 1);
        CHECK(msaa == 2, "the saved choice read back: %d", msaa);
        PRESS1(MENU_K_F9);
#undef PRESS1
    }
    {   /* the notice (the owner, 2026-11-29: a changed setting that applies only after a restart or
         * at the next race must say so in the menu): drawn in the panel, in its own colour, and the
         * panel grows by its lines so that nothing else is covered */
        static uint8_t a[700 * 400 * 4], b[700 * 400 * 4];
        int x, y, orange = 0;
        if (!menu_open()) press(MENU_K_F9);
        menu_set_notice(NULL);
        menu_draw(a, 700, 400, items, N, NULL, NULL);
        menu_set_notice("RESTART THE GAME FOR THE NEW EDGE SMOOTHING\nTHE NEW RACE RESOLUTION COMES WITH THE NEXT RACE");
        menu_draw(b, 700, 400, items, N, NULL, NULL);
        CHECK(memcmp(a, b, sizeof(a)) != 0, "the notice is not drawn");
        for (y = 0; y < 400; y++) for (x = 0; x < 700; x++) {
            const uint8_t *p = b + ((size_t)y * 700 + x) * 4;
            if (p[0] == 255 && p[1] == 150 && p[2] == 40) orange++;
        }
        CHECK(orange > 200, "the notice is not in its own colour (%d pixels)", orange);
        for (y = 0; y < 60; y++) for (x = 0; x < 700; x++)   /* the lines above it are where they were */
            if (memcmp(a + ((size_t)y * 700 + x) * 4, b + ((size_t)y * 700 + x) * 4, 4)) { CHECK(0, "the notice moved what is drawn at %d,%d", x, y); y = 60; break; }
        menu_set_notice(NULL);
        memset(b, 0, sizeof(b));
        menu_draw(b, 700, 400, items, N, NULL, NULL);
        CHECK(memcmp(a, b, sizeof(a)) == 0, "the notice stays after it was taken away");
        if (menu_open()) press(MENU_K_F9);
    }
    {   /* the race's size: saved as [display] Width and Height (the keys of mm2fix.ini), -1 for
         * the game's own setting, 0 for the screen's; a size set in mm2fix.ini that is no choice
         * is shown as itself and survives saving */
        static int size[2] = { 0, 0 };
        static const int sizes[] = { -1, -1, 1280, 720, 1920, 1080, 2560, 1440, 3840, 2160, 0, 0 };
        static const char *const names[] = { "GAME SETTING", "1280X720", "1920X1080", "2560X1440", "3840X2160", "SCREEN" };
        static menu_item sz[] = {
            { "RACE RESOLUTION", MENU_SIZE, size, "Width", 0, 0, "display", "Height", sizes, names, 6, "APPLIES AT THE NEXT RACE", 0 },
            { "SAVE AS DEFAULT", MENU_SAVE, NULL, NULL, 0, 0 },
        };
        char text[32];
#define PRESS3(k) do { t_keys = MENU_K_FOCUS | (k); t_now += 50; menu_tick(sz, 2); t_keys = MENU_K_FOCUS; t_now += 50; menu_tick(sz, 2); } while (0)
        t_nstore = 0;
        if (!menu_open()) PRESS3(MENU_K_F9);
        CHECK(menu_open(), "the menu did not open");
        PRESS3(MENU_K_UP);   /* (the first line: the line chosen before may be this table's second) */
        menu_value(&sz[0], text, sizeof(text));
        CHECK(!strcmp(text, "SCREEN"), "0x0 shown as %s", text);
        PRESS3(MENU_K_LEFT);
        CHECK(size[0] == 3840 && size[1] == 2160, "left from the screen's: 3840x2160, got %dx%d", size[0], size[1]);
        CHECK(stored("display", "Width") == MENU_ABSENT, "a line that applies in this game is saved only by the save line");
        for (i = 0; i < 6; i++) PRESS3(MENU_K_LEFT);
        CHECK(size[0] == -1 && size[1] == -1, "left to the end: the game's own setting, got %dx%d", size[0], size[1]);
        menu_value(&sz[0], text, sizeof(text));
        CHECK(!strcmp(text, "GAME SETTING"), "-1 shown as %s", text);
        PRESS3(MENU_K_DOWN); PRESS3(MENU_K_RETURN);
        CHECK(stored("display", "Width") == -1 && stored("display", "Height") == -1, "saved as [display] Width -1, Height -1: %d %d", stored("display", "Width"), stored("display", "Height"));
        size[0] = 7; size[1] = 7;
        menu_load(sz, 2);
        CHECK(size[0] == -1 && size[1] == -1, "-1 read back (not taken for a missing key): %dx%d", size[0], size[1]);
        size[0] = 1600; size[1] = 1200;   /* set in mm2fix.ini */
        menu_value(&sz[0], text, sizeof(text));
        CHECK(!strcmp(text, "1600X1200"), "a size that is no choice shown as %s", text);
        PRESS3(MENU_K_RETURN);
        size[0] = size[1] = 0;
        menu_load(sz, 2);
        CHECK(size[0] == 1600 && size[1] == 1200, "a size that is no choice survives saving: %dx%d", size[0], size[1]);
        PRESS3(MENU_K_UP); PRESS3(MENU_K_RIGHT);
        CHECK(size[0] == -1 && size[1] == -1, "right from a size that is no choice: the first, got %dx%d", size[0], size[1]);
        PRESS3(MENU_K_F9);
#undef PRESS3
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
