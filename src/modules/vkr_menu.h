/* The renderer's settings menu (vkr_menu.c). */
#ifndef VKR_MENU_H
#define VKR_MENU_H
#include <stdint.h>

enum { MENU_HEADING, MENU_SWITCH /* int: 0 or 1 */, MENU_PERCENT /* float: 1.0 = 100 % */, MENU_CM /* float in metres, shown in centimetres */,
       MENU_SAVE /* the line that saves everything as the default */,
       MENU_COLUMN /* a heading that starts another column of the panel (the "Enhanced options", research 83) */,
       MENU_CHOICE /* int: one of `codes`, shown by its name in `names` (a value not among them: as itself) */,
       MENU_SIZE   /* int[2]: a width and height, one of the pairs in `codes`; saved as `key` and `key2` (research 106) */ };

#define MENU_ABSENT (-32768) /* what reading the saved defaults gives for a key that is not there */

typedef struct {
    const char *label; /* capital letters, digits and : . % - + / ( ) , only */
    int kind;
    void *value;       /* int * for a switch, float * otherwise */
    const char *key;   /* the setting's key in [vkr], in mm2fix.ini and in the saved defaults */
    int step, max;     /* for values: in percent or centimetres */
    /* (the fields from here on may be left out: zero) */
    const char *section; /* where the setting is saved: NULL = [vkr] */
    const char *key2;    /* MENU_SIZE: the key of the height (key: the width) */
    const int *codes;    /* MENU_CHOICE: the values; MENU_SIZE: width, height, width, height ... */
    const char *const *names; /* their names, capital letters as for labels */
    int count;           /* how many choices */
    const char *note;    /* the bottom line while this line is chosen */
    int save_now;        /* saved the moment it changes: it takes effect only at the next start */
} menu_item;

/* the keys the menu knows, as bits; MENU_K_FOCUS: the game has the keyboard (without it none counts) */
enum { MENU_K_F9 = 1, MENU_K_UP = 2, MENU_K_DOWN = 4, MENU_K_LEFT = 8, MENU_K_RIGHT = 16, MENU_K_PGUP = 32, MENU_K_PGDN = 64,
       MENU_K_HOME = 128, MENU_K_END = 256, MENU_K_RETURN = 512, MENU_K_FOCUS = 1u << 31 };

/* Reads the keys (F9 opens and closes; see vkr_menu.c) and changes the settings. Call it regularly. */
void menu_tick(menu_item *items, int n);
int menu_open(void);
/* The text a line shows as its value (ON, 60 %, 4X, 1920X1080 ...). */
void menu_value(const menu_item *it, char *text, int size);
/* A notice drawn in the panel in orange, above its bottom line, until taken away (NULL):
 * settings changed that apply only later (research 106). Up to two lines, split by '\n'.
 * The text is copied. */
void menu_set_notice(const char *text);
/* The chosen line's note (NULL: none): what the menu's bottom line says while it is chosen. */
const char *menu_note(const menu_item *items, int n);
/* The keyboard as the game is about to see it (DirectInput's table of 256 keys, one byte
 * each): while the menu is open, the keys the menu is worked with are taken out, so that
 * the arrows do not also drive the car. Returns how many pressed keys were taken out. */
int menu_take_keys(unsigned char *keys, unsigned size);
/* The saved defaults (mm2fix-graphics.ini beside the game, written by the menu's save line)
 * replace what mm2fix.ini said. Call once after the settings were read. */
void menu_load(menu_item *items, int n);
/* Draws the panel into a picture of w x h pixels (r, g, b, a per pixel). Nothing if the menu is closed.
 * `note`: the bottom line instead of the usual hint; `status`: beside the title (the frame rate). */
void menu_draw(uint8_t *rgba, int w, int h, const menu_item *items, int n, const char *note, const char *status);
/* The mouse, in the same picture's pixels (mx < 0: not over the picture): the line under it
 * is chosen, the left button raises, switches or saves, the right button lowers. Call it
 * before menu_draw, which also draws the pointer there. */
void menu_mouse(menu_item *items, int n, int w, int h, int mx, int my, int left, int right);

/* vkr_keys.c: keeps the menu's keys from the game while the menu is open. Call once at start. */
void vkr_keys_init(void);

#endif
