/* The settings menu of the renderer (module vkr): a panel drawn over the picture, opened
 * with F9. Not a module of its own: vkr.c owns the settings and hands them over as a
 * table (vkr_menu.h).
 *
 * While it is open: the arrow keys up and down choose a line, right raises or switches
 * on, left lowers or switches off; Enter switches a switch over and, on the line "save as
 * default", saves. Keys count only while the game has the keyboard.
 * Page Up / Page Down and Home / End do the same. The mouse works too: the line under
 * the pointer is chosen, the left button raises, switches or saves, the right button
 * lowers (the menu draws its own pointer, as the game hides the system's in a race).
 * The game sees the arrow keys as well: the car steers while the menu is used with them. A change holds until the
 * game ends; saving writes all settings to mm2fix-graphics.ini beside the game, which is
 * read at every start after mm2fix.ini and wins over it. Deleting that file brings
 * mm2fix.ini's values back.
 *
 * The panel is drawn into the picture of the game's 2D layer, which the renderer puts
 * over the scene anyway. The letters are our own 5x7 dot patterns. */
#include "vkr_menu.h"
#include <stdio.h>
#include <string.h>

/* What the menu asks of the system: the time, the keys, the saved settings. The host test
 * (tests/host/test_menu.c) brings its own. */
#ifndef HOST_TEST
#include "../core/mm2fix.h"
static unsigned menu_now(void) { return GetTickCount(); }
/* The keys that are down, and whether the game has the keyboard at all. Without it no key
 * counts: until research 63 the menu, F8 and F10 reacted to keys typed into other programs. */
static unsigned menu_keys(void)
{
    static const struct { int vk; unsigned bit; } map[] = {
        { VK_F9, MENU_K_F9 }, { VK_UP, MENU_K_UP }, { VK_DOWN, MENU_K_DOWN }, { VK_LEFT, MENU_K_LEFT }, { VK_RIGHT, MENU_K_RIGHT },
        { VK_PRIOR, MENU_K_PGUP }, { VK_NEXT, MENU_K_PGDN }, { VK_HOME, MENU_K_HOME }, { VK_END, MENU_K_END }, { VK_RETURN, MENU_K_RETURN } };
    unsigned keys = 0;
    int i;
    for (i = 0; i < (int)(sizeof(map) / sizeof(map[0])); i++)
        if (GetAsyncKeyState(map[i].vk) & 0x8001) keys |= map[i].bit; /* (the low bit: pressed and let go between two looks) */
    return game_has_focus() ? keys | MENU_K_FOCUS : 0;
}
static int menu_write(const char *section, const char *key, const char *text, const char *path) { return WritePrivateProfileStringA(section, key, text, path) != 0; }
static int menu_read(const char *section, const char *key, const char *path) { return (int)GetPrivateProfileIntA(section, key, MENU_ABSENT, path); }
#endif

static int g_open, g_line = -1;
static int g_mx = -1, g_my = -1; /* the pointer, in the picture's pixels; -1 = none */
static unsigned g_saved_at; /* when the settings were last saved: the line says so for a moment */
static char g_notice[2][100]; /* menu_set_notice: its lines */

void menu_set_notice(const char *text)
{
    const char *nl = text ? strchr(text, '\n') : NULL;
    g_notice[0][0] = g_notice[1][0] = 0;
    if (!text) return;
    snprintf(g_notice[0], sizeof(g_notice[0]), "%.*s", nl ? (int)(nl - text) : (int)strlen(text), text);
    if (nl) snprintf(g_notice[1], sizeof(g_notice[1]), "%s", nl + 1);
}
static int notice_lines(void) { return (g_notice[0][0] != 0) + (g_notice[1][0] != 0); }

int menu_open(void) { return g_open; }

int menu_take_keys(unsigned char *keys, unsigned size)
{
    /* DirectInput's numbers for: Up, Down, Left, Right, Page Up, Page Down, Home, End, Enter, Enter of the number pad */
    static const unsigned char ours[] = { 0xC8, 0xD0, 0xCB, 0xCD, 0xC9, 0xD1, 0xC7, 0xCF, 0x1C, 0x9C };
    unsigned i;
    int taken = 0;
    if (!g_open || !keys || size < 256) return 0;
    for (i = 0; i < sizeof(ours); i++) { if (keys[ours[i]] & 0x80) taken++; keys[ours[i]] = 0; }
    return taken;
}

static int selectable(const menu_item *it) { return it->kind != MENU_HEADING && it->kind != MENU_COLUMN; }

/* Which column and row of the panel an item is on: a MENU_COLUMN item starts a column (as its heading). */
static void place(const menu_item *items, int i, int *col, int *row)
{
    int c = 0, r = 0, k;
    for (k = 0; k <= i; k++) {
        if (items[k].kind == MENU_COLUMN && k > 0) { c++; r = 0; }
        if (k < i) r++;
    }
    *col = c; *row = r;
}
static void extent(const menu_item *items, int n, int *cols, int *rows)
{
    int i, c, r;
    *cols = 1; *rows = 0;
    for (i = 0; i < n; i++) { place(items, i, &c, &r); if (c + 1 > *cols) *cols = c + 1; if (r + 1 > *rows) *rows = r + 1; }
}

static int is_choice(const menu_item *it) { return it->kind == MENU_CHOICE || it->kind == MENU_SIZE; }

static int shown(const menu_item *it) /* a switch as 0 or 1, a choice as its value (a size: its width); a value in percent, or in centimetres for one in metres */
{
    return it->kind == MENU_SWITCH || is_choice(it) ? *(int *)it->value : (int)(*(float *)it->value * 100.0f + 0.5f);
}

/* which of a choice line's choices it has (-1: none) */
static int choice_index(const menu_item *it)
{
    const int *v = (const int *)it->value;
    int i;
    for (i = 0; i < it->count; i++)
        if (it->kind == MENU_SIZE ? it->codes[2 * i] == v[0] && it->codes[2 * i + 1] == v[1] : it->codes[i] == v[0]) return i;
    return -1;
}

void menu_value(const menu_item *it, char *text, int size)
{
    int k;
    if (it->kind == MENU_SAVE) snprintf(text, (size_t)size, "%s", g_saved_at && menu_now() - g_saved_at < 2500 ? "SAVED" : "ENTER OR CLICK");
    else if (it->kind == MENU_SWITCH) snprintf(text, (size_t)size, "%s", *(int *)it->value ? "ON" : "OFF");
    else if (is_choice(it) && (k = choice_index(it)) >= 0) snprintf(text, (size_t)size, "%s", it->names[k]);
    else if (it->kind == MENU_SIZE) snprintf(text, (size_t)size, "%dX%d", ((int *)it->value)[0], ((int *)it->value)[1]);
    else if (it->kind == MENU_CHOICE) snprintf(text, (size_t)size, "%d", *(int *)it->value);
    else snprintf(text, (size_t)size, "%d %s", (int)(*(float *)it->value * 100.0f + 0.5f), it->kind == MENU_CM ? "CM" : "%");
}

const char *menu_note(const menu_item *items, int n) { return g_line >= 0 && g_line < n ? items[g_line].note : NULL; }

static void defaults_path(char *path, size_t size) { snprintf(path, size, "%smm2fix-graphics.ini", game_dir()); }

static int save_one(const menu_item *it, const char *path)
{
    char text[32];
    const char *section = it->section ? it->section : "vkr";
    int ok;
    snprintf(text, sizeof(text), "%d", shown(it));
    ok = menu_write(section, it->key, text, path);
    if (it->kind == MENU_SIZE && it->key2) {
        snprintf(text, sizeof(text), "%d", ((int *)it->value)[1]);
        ok = menu_write(section, it->key2, text, path) && ok;
    }
    return ok;
}

static void save_all(const menu_item *items, int n)
{
    char path[MAX_PATH];
    int i, ok = 1;
    defaults_path(path, sizeof(path));
    for (i = 0; i < n; i++) {
        if (!items[i].key || !items[i].value) continue;
        if (!save_one(&items[i], path)) ok = 0;
    }
    if (ok) g_saved_at = menu_now() | 1;
    log_printf("vkr: menu: settings %s as the default (%s)", ok ? "saved" : "NOT saved", path);
}

void menu_load(menu_item *items, int n)
{
    char path[MAX_PATH];
    int i, found = 0;
    defaults_path(path, sizeof(path));
    for (i = 0; i < n; i++) {
        const char *section = items[i].section ? items[i].section : "vkr";
        int v;
        if (!items[i].key || !items[i].value) continue;
        v = menu_read(section, items[i].key, path);
        if (v == MENU_ABSENT) continue;
        if (items[i].kind == MENU_SIZE) { /* both or neither */
            int h = items[i].key2 ? menu_read(section, items[i].key2, path) : MENU_ABSENT;
            if (h == MENU_ABSENT) continue;
            ((int *)items[i].value)[0] = v; ((int *)items[i].value)[1] = h;
        } else if (items[i].kind == MENU_CHOICE) *(int *)items[i].value = v;
        else if (v < 0) continue;
        else if (items[i].kind == MENU_SWITCH) *(int *)items[i].value = v != 0;
        else *(float *)items[i].value = (float)(v > items[i].max ? items[i].max : v) / 100.0f;
        found++;
    }
    if (found) log_printf("vkr: menu: %d saved settings read from %s", found, path);
}

static void change(menu_item *it, int up)
{
    char text[32];
    if (it->kind == MENU_SAVE) return;
    if (it->kind == MENU_SWITCH) *(int *)it->value = up ? 1 : 0;
    else if (is_choice(it)) {
        int k = choice_index(it), *v = (int *)it->value;
        if (it->count <= 0) return;
        if (k < 0) k = up ? 0 : it->count - 1; /* a value not among the choices: to the first or the last */
        else if (up && k + 1 < it->count) k++;
        else if (!up && k > 0) k--;
        if (it->kind == MENU_SIZE) { v[0] = it->codes[2 * k]; v[1] = it->codes[2 * k + 1]; }
        else v[0] = it->codes[k];
    } else {
        int v = (int)(*(float *)it->value * 100.0f + 0.5f) + (up ? it->step : -it->step);
        if (v < 0) v = 0;
        if (v > it->max) v = it->max;
        *(float *)it->value = (float)v / 100.0f;
    }
    menu_value(it, text, sizeof(text));
    log_printf("vkr: menu: %s set to %s", it->key ? it->key : it->label, text);
    if (it->save_now && it->key) {
        char path[MAX_PATH];
        defaults_path(path, sizeof(path));
        log_printf("vkr: menu: %s %s (it applies at the next start)", it->key, save_one(it, path) ? "saved at once" : "NOT saved");
    }
}

void menu_tick(menu_item *items, int n)
{
    static unsigned was = ~0u, held_since, last_step;
    unsigned keys = menu_keys(), now = menu_now(), hit, run = 0;
    int i, up, down, more, less, enter;
    if (!(keys & MENU_K_FOCUS)) { was = ~0u; return; } /* the keyboard is elsewhere; and a key still down when it comes back was not pressed for us */
    hit = keys & ~was;
    was = keys;
    if (hit & MENU_K_F9) { g_open = !g_open; log_printf("vkr: menu %s", g_open ? "opened" : "closed"); }
    if (!g_open || n <= 0) return;
    /* a key that raises or lowers, held: after half a second the value runs */
    if (hit & (MENU_K_RIGHT | MENU_K_HOME | MENU_K_LEFT | MENU_K_END)) held_since = last_step = now;
    else if ((keys & (MENU_K_RIGHT | MENU_K_HOME | MENU_K_LEFT | MENU_K_END)) && now - held_since > 500 && now - last_step >= 50) { last_step = now; run = 1; }
    up = (hit & (MENU_K_UP | MENU_K_PGUP)) != 0; down = (hit & (MENU_K_DOWN | MENU_K_PGDN)) != 0;
    more = (hit & (MENU_K_RIGHT | MENU_K_HOME)) != 0; less = (hit & (MENU_K_LEFT | MENU_K_END)) != 0;
    enter = (hit & MENU_K_RETURN) != 0;
    if (g_line < 0 || g_line >= n || !selectable(&items[g_line])) for (g_line = 0; g_line < n - 1 && !selectable(&items[g_line]); g_line++) {}
    if (up) for (i = g_line - 1; i >= 0; i--) if (selectable(&items[i])) { g_line = i; break; }
    if (down) for (i = g_line + 1; i < n; i++) if (selectable(&items[i])) { g_line = i; break; }
    if (items[g_line].kind == MENU_SAVE) { if (enter || more) save_all(items, n); return; } /* a press, never a held key */
    if (items[g_line].kind == MENU_SWITCH) { /* Enter switches over; right on, left off */
        if (enter) change(&items[g_line], !*(int *)items[g_line].value);
        else if (more || less) change(&items[g_line], more);
        return;
    }
    if (run && is_choice(&items[g_line])) return; /* choices step once per press */
    if (run) { more = (keys & (MENU_K_RIGHT | MENU_K_HOME)) != 0; less = !more; }
    if (more) change(&items[g_line], 1);
    else if (less) change(&items[g_line], 0);
}

/* Where things are in a picture h pixels high: shared by the drawing and the mouse. */
typedef struct { int s, line, wide, x0, y0, tall, first, cols, col_wide; } layout;
static layout lay_out(int h, const menu_item *items, int n)
{
    layout l;
    int rows;
    extent(items, n, &l.cols, &rows);
    l.s = h >= 900 ? 2 : 1;
    l.line = 10 * l.s; l.col_wide = 46 * 6 * l.s + 16 * l.s; l.wide = l.col_wide * l.cols; l.x0 = 12 * l.s; l.y0 = 10 * l.s;
    l.tall = (rows + 4 + (notice_lines() ? notice_lines() + 1 : 0)) * l.line + 10 * l.s;
    if (l.tall > h - l.y0) l.tall = h - l.y0;
    l.first = l.y0 + 6 * l.s + l.line + 4 * l.s;
    return l;
}

void menu_mouse(menu_item *items, int n, int w, int h, int mx, int my, int left, int right)
{
    static int left_was, right_was;
    static unsigned held_since, last_step;
    layout l = lay_out(h, items, n);
    unsigned now = menu_now();
    int click_l = left && !left_was, click_r = right && !right_was, i, held = 0;
    (void)w;
    left_was = left; right_was = right;
    g_mx = mx; g_my = my;
    if (!g_open || mx < 0) return;
    if (click_l || click_r) held_since = last_step = now;
    else if ((left || right) && now - held_since > 500 && now - last_step > 70) { last_step = now; click_l = left; click_r = right && !left; held = 1; } /* held: the value runs */
    if (mx < l.x0 || mx >= l.x0 + l.wide || my < l.first - l.s) return;
    {
        int col = (mx - l.x0) / l.col_wide, row = (my - (l.first - l.s)) / l.line, c, r;
        if (l.first + (row + 1) * l.line >= l.y0 + l.tall - l.line) return;
        for (i = 0; i < n; i++) { place(items, i, &c, &r); if (c == col && r == row) break; }
    }
    if (i >= n || !selectable(&items[i])) return;
    g_line = i;
    if (!click_l && !click_r) return;
    if (items[i].kind == MENU_SAVE) { if (held_since == last_step) save_all(items, n); return; }
    if (items[i].kind == MENU_SWITCH && click_l) { change(&items[i], !*(int *)items[i].value); return; } /* the left button switches over */
    if (held && is_choice(&items[i])) return; /* choices step once per click */
    change(&items[i], click_l);
}

/* ---- drawing ---- */
static const char g_chars[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:.%-+/><(),";
static const unsigned char g_glyphs[][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 },
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E },
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 },
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E },
    { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C }, { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F },
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E },
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 },
    { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E }, { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E },
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 },
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F },
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F },
    { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E }, { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E },
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E },
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C },
    { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }, { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 },
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00 },
    { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }, { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }, { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 },
    { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 }, { 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08 },
};

typedef struct { uint8_t *px; int w, h, s; } canvas;

static void fill(const canvas *c, int x0, int y0, int x1, int y1, unsigned r, unsigned g, unsigned b, unsigned a)
{
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > c->w) x1 = c->w;
    if (y1 > c->h) y1 = c->h;
    for (y = y0; y < y1; y++) {
        uint8_t *p = c->px + ((size_t)y * c->w + x0) * 4;
        for (x = x0; x < x1; x++, p += 4) { p[0] = (uint8_t)r; p[1] = (uint8_t)g; p[2] = (uint8_t)b; p[3] = (uint8_t)a; }
    }
}

static void text(const canvas *c, int x, int y, const char *t, unsigned r, unsigned g, unsigned b)
{
    for (; *t; t++, x += 6 * c->s) {
        char ch = *t >= 'a' && *t <= 'z' ? (char)(*t - 32) : *t;
        const char *at = strchr(g_chars, ch);
        const unsigned char *gl = g_glyphs[at && *at ? at - g_chars : 0];
        int row, col;
        for (row = 0; row < 7; row++)
            for (col = 0; col < 5; col++)
                if (gl[row] & (0x10 >> col)) fill(c, x + col * c->s, y + row * c->s, x + (col + 1) * c->s, y + (row + 1) * c->s, r, g, b, 255);
    }
}

void menu_draw(uint8_t *rgba, int w, int h, const menu_item *items, int n, const char *note, const char *status)
{
    layout l = lay_out(h, items, n);
    canvas c = { rgba, w, h, l.s };
    int s = l.s, line = l.line, wide = l.wide, x0 = l.x0, y0 = l.y0, tall = l.tall, cw = l.col_wide, i, y, col, row, cx;
    if (!g_open || !rgba) return;
    fill(&c, x0, y0, x0 + wide, y0 + tall, 12, 16, 24, 255);
    text(&c, x0 + 8 * s, y0 + 6 * s, "MM2FIX GRAPHICS", 255, 210, 90);
    if (status) text(&c, x0 + wide - 8 * s - (int)strlen(status) * 6 * s, y0 + 6 * s, status, 150, 230, 150); /* the frame rate */
    for (i = 0; i < n; i++) {
        const menu_item *it = &items[i];
        char value[24] = "";
        place(items, i, &col, &row);
        y = l.first + row * line; cx = x0 + col * cw;
        if (y + line >= y0 + tall - line) continue;
        if (it->kind == MENU_COLUMN) { text(&c, cx + 8 * s, y + s, it->label, 255, 210, 90); continue; }
        if (it->kind == MENU_HEADING) { text(&c, cx + 8 * s, y + s, it->label, 120, 170, 230); continue; }
        if (i == g_line) fill(&c, cx + 4 * s, y - s, cx + cw - 4 * s, y + 8 * s, 40, 92, 165, 255);
        menu_value(it, value, sizeof(value));
        text(&c, cx + 16 * s, y, it->label, 235, 235, 235);
        text(&c, cx + cw - 8 * s - (int)strlen(value) * 6 * s, y, value, 255, 255, 255);
    }
    if (!note) note = menu_note(items, n); /* the chosen line's note */
    for (i = 0; i < 2; i++) /* the notice: above the bottom line */
        if (g_notice[i][0]) text(&c, x0 + 8 * s, y0 + tall - (notice_lines() - i + 1) * line - 2 * s, g_notice[i], 255, 150, 40);
    text(&c, x0 + 8 * s, y0 + tall - line - 2 * s, note ? note : "ARROWS OR MOUSE (LEFT + / RIGHT -)   F9: CLOSE", 150, 160, 175);
    if (g_mx >= 0 && g_my >= 0) { /* our own pointer: an arrow head with a dark edge */
        for (i = 0; i < 9 * s; i++) {
            int span = i < 6 * s ? i + 1 : 9 * s - i;
            fill(&c, g_mx - 1, g_my + i - 1, g_mx + span + 1, g_my + i + 2, 0, 0, 0, 255);
        }
        for (i = 0; i < 9 * s; i++) {
            int span = i < 6 * s ? i + 1 : 9 * s - i;
            fill(&c, g_mx, g_my + i, g_mx + span, g_my + i + 1, 255, 255, 255, 255);
        }
    }
}
