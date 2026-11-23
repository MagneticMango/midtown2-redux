/* The settings menu of the renderer (module vkr): a panel drawn over the picture, opened
 * with F9. Not a module of its own: vkr.c owns the settings and hands them over as a
 * table (vkr_menu.h).
 *
 * Keys while it is open: Page Up / Page Down choose a line, Home raises or switches on,
 * End lowers or switches off or, on the line "save as default", saves. (The arrow keys
 * steer the car, and the game cannot be kept from seeing them.) A change holds until the
 * game ends; saving writes all settings to mm2fix-graphics.ini beside the game, which is
 * read at every start after mm2fix.ini and wins over it. Deleting that file brings
 * mm2fix.ini's values back.
 *
 * The panel is drawn into the picture of the game's 2D layer, which the renderer puts
 * over the scene anyway. The letters are our own 5x7 dot patterns. */
#include "../core/mm2fix.h"
#include "vkr_menu.h"
#include <stdio.h>
#include <string.h>

static int g_open, g_line = -1;
static DWORD g_saved_at; /* when the settings were last saved: the line says so for a moment */

int menu_open(void) { return g_open; }

static int key_hit(int vk, int *was)
{
    SHORT state = GetAsyncKeyState(vk);
    int down = (state & 0x8000) != 0, hit = (down || (state & 1)) && !*was; /* (the low bit: pressed and let go between two looks) */
    *was = down;
    return hit;
}

static int selectable(const menu_item *it) { return it->kind != MENU_HEADING; }

static int shown(const menu_item *it) /* a switch as 0 or 1; a value in percent, or in centimetres for one in metres */
{
    return it->kind == MENU_SWITCH ? *(int *)it->value : (int)(*(float *)it->value * 100.0f + 0.5f);
}

static void defaults_path(char *path, size_t size) { snprintf(path, size, "%smm2fix-graphics.ini", game_dir()); }

static void save_all(const menu_item *items, int n)
{
    char path[MAX_PATH], text[32];
    int i, ok = 1;
    defaults_path(path, sizeof(path));
    for (i = 0; i < n; i++) {
        if (!items[i].key || !items[i].value) continue;
        snprintf(text, sizeof(text), "%d", shown(&items[i]));
        if (!WritePrivateProfileStringA("vkr", items[i].key, text, path)) ok = 0;
    }
    if (ok) g_saved_at = GetTickCount() | 1;
    log_printf("vkr: menu: settings %s as the default (%s)", ok ? "saved" : "NOT saved", path);
}

void menu_load(menu_item *items, int n)
{
    char path[MAX_PATH];
    int i, found = 0;
    defaults_path(path, sizeof(path));
    for (i = 0; i < n; i++) {
        int v;
        if (!items[i].key || !items[i].value) continue;
        v = (int)GetPrivateProfileIntA("vkr", items[i].key, -1, path);
        if (v < 0) continue;
        found++;
        if (items[i].kind == MENU_SWITCH) *(int *)items[i].value = v != 0;
        else *(float *)items[i].value = (float)(v > items[i].max ? items[i].max : v) / 100.0f;
    }
    if (found) log_printf("vkr: menu: %d saved settings read from %s", found, path);
}

static void change(menu_item *it, int up)
{
    if (it->kind == MENU_SAVE) return;
    if (it->kind == MENU_SWITCH) *(int *)it->value = up ? 1 : 0;
    else {
        int v = (int)(*(float *)it->value * 100.0f + 0.5f) + (up ? it->step : -it->step);
        if (v < 0) v = 0;
        if (v > it->max) v = it->max;
        *(float *)it->value = (float)v / 100.0f;
    }
    log_printf("vkr: menu: %s set to %d", it->key ? it->key : it->label, shown(it));
}

void menu_tick(menu_item *items, int n)
{
    static int f9, pgup, pgdn, home, end;
    static DWORD held_since, last_step;
    int i;
    if (key_hit(VK_F9, &f9)) { g_open = !g_open; log_printf("vkr: menu %s", g_open ? "opened" : "closed"); }
    /* (the keys are read even while it is closed, so that a key held when it opens does not count) */
    {
        int up = key_hit(VK_PRIOR, &pgup), down = key_hit(VK_NEXT, &pgdn), more = key_hit(VK_HOME, &home), less = key_hit(VK_END, &end);
        {   /* Home or End held: after half a second the value runs */
            DWORD now = GetTickCount();
            if (more || less) held_since = last_step = now;
            else if ((home || end) && now - held_since > 500 && now - last_step > 70) { last_step = now; more = home; less = end && !home; }
        }
        if (!g_open || n <= 0) return;
        if (g_line < 0 || g_line >= n || !selectable(&items[g_line])) for (g_line = 0; g_line < n - 1 && !selectable(&items[g_line]); g_line++) {}
        if (up) for (i = g_line - 1; i >= 0; i--) if (selectable(&items[i])) { g_line = i; break; }
        if (down) for (i = g_line + 1; i < n; i++) if (selectable(&items[i])) { g_line = i; break; }
        if ((more || less) && items[g_line].kind == MENU_SAVE) { if (held_since == last_step) save_all(items, n); return; } /* a key press, not a held key */
        if (more) change(&items[g_line], 1);
        if (less) change(&items[g_line], 0);
    }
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

void menu_draw(uint8_t *rgba, int w, int h, const menu_item *items, int n, const char *note)
{
    canvas c = { rgba, w, h, h >= 900 ? 2 : 1 };
    int s = c.s, line = 10 * s, wide = 46 * 6 * s + 16 * s, x0 = 12 * s, y0 = 10 * s, i, y;
    int tall = (n + 4) * line + 10 * s;
    if (!g_open || !rgba) return;
    if (tall > h - y0) tall = h - y0;
    fill(&c, x0, y0, x0 + wide, y0 + tall, 12, 16, 24, 255);
    text(&c, x0 + 8 * s, y0 + 6 * s, "MM2FIX GRAPHICS", 255, 210, 90);
    y = y0 + 6 * s + line + 4 * s;
    for (i = 0; i < n && y + line < y0 + tall - line; i++, y += line) {
        const menu_item *it = &items[i];
        char value[24] = "";
        if (it->kind == MENU_HEADING) { text(&c, x0 + 8 * s, y + s, it->label, 120, 170, 230); continue; }
        if (i == g_line) fill(&c, x0 + 4 * s, y - s, x0 + wide - 4 * s, y + 8 * s, 40, 92, 165, 255);
        if (it->kind == MENU_SAVE) snprintf(value, sizeof(value), "%s", g_saved_at && GetTickCount() - g_saved_at < 2500 ? "SAVED" : "PRESS HOME");
        else if (it->kind == MENU_SWITCH) snprintf(value, sizeof(value), "%s", *(int *)it->value ? "ON" : "OFF");
        else snprintf(value, sizeof(value), "%d %s", (int)(*(float *)it->value * 100.0f + 0.5f), it->kind == MENU_CM ? "CM" : "%");
        text(&c, x0 + 16 * s, y, it->label, 235, 235, 235);
        text(&c, x0 + wide - 8 * s - (int)strlen(value) * 6 * s, y, value, 255, 255, 255);
    }
    text(&c, x0 + 8 * s, y0 + tall - line - 2 * s, note ? note : "PGUP/PGDN: LINE   HOME/END: CHANGE   F9: CLOSE", 150, 160, 175);
}
