/* warp: a test aid that puts the player's car somewhere else (off by default; needs
 * module scene, which tells it the car).
 *
 * Write "x y z" or "x y z degrees" (the car is also turned about the vertical; metres, the game's world coordinates as in mm2fix.status) into a file
 * named mm2fix.warp in the game folder (scripts/ctl.sh <run> warp x y z). At the next
 * frame the car's position is replaced, in the game's thread, while the car is drawn.
 * Where the car keeps its position was not read from the code: the object behind the
 * car's model (model + 0x1C, its placement at + 0x1D4, both from the draw function
 * 0x4CE040) is searched for every copy of the position the model is drawn at, and each
 * copy is replaced. The offsets found are logged. Speed and direction stay as they are:
 * stand still before using it. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

static int g_on;
static char g_file[MAX_PATH];
static volatile LONG g_pending;
static float g_to[3], g_turn; /* where to, and how far to turn the car about the vertical (degrees) */

static void tick(void)
{
    FILE *f;
    float p[4] = { 0, 0, 0, 0 };
    if (g_pending || GetFileAttributesA(g_file) == INVALID_FILE_ATTRIBUTES) return;
    f = fopen(g_file, "r");
    if (!f) return;
    if (fscanf(f, "%f %f %f %f", &p[0], &p[1], &p[2], &p[3]) >= 3) { memcpy(g_to, p, 12); g_turn = p[3]; g_pending = 1; }
    fclose(f);
    DeleteFileA(g_file);
}

/* Called by module scene in the game's thread, with the model of the player's car about to be drawn. */
void warp_player_car(void *model)
{
    BYTE *car = NULL;
    static BYTE seen[GAME_CAR_SEARCH]; /* the car's object as mem_read found it */
    float old[3];
    char found[200];
    int off, n = 0, len = 0;
    if (!g_on || !g_pending) return;
    g_pending = 0;
    if (!mem_read(&car, (BYTE *)model + GAME_CARMODEL_CAR, 4) || !car || !mem_read(seen, car, GAME_CAR_SEARCH)) { log_printf("warp: the car's object is not readable"); return; }
    memcpy(old, seen + GAME_CAR_PLACEMENT + 0x24, 12);
    found[0] = 0;
    for (off = 0; off + 12 <= GAME_CAR_SEARCH; off += 4) {
        if (memcmp(seen + off, old, 12)) continue;
        memcpy(car + off, g_to, 12);
        if (g_turn != 0.0f && off >= 0x24) {
            /* The nine numbers before a position are taken as the three axes of a placement
             * when each has length one: each axis is turned about the vertical. */
            float *m = (float *)(car + off - 0x24), c = cosf(g_turn * 0.0174533f), s = sinf(g_turn * 0.0174533f);
            int k, ok = 1;
            for (k = 0; k < 3; k++) { float l = m[k * 3] * m[k * 3] + m[k * 3 + 1] * m[k * 3 + 1] + m[k * 3 + 2] * m[k * 3 + 2]; if (l < 0.98f || l > 1.02f) ok = 0; }
            for (k = 0; k < 3 && ok; k++) { float x = m[k * 3], z = m[k * 3 + 2]; m[k * 3] = c * x + s * z; m[k * 3 + 2] = -s * x + c * z; }
        }
        n++;
        if (len < (int)sizeof(found) - 12) len += snprintf(found + len, sizeof(found) - (size_t)len, " +0x%X", off);
        off += 8;
    }
    log_printf("warp: the car moved from %.1f %.1f %.1f to %.1f %.1f %.1f; %d copies of its position replaced, at%s",
               old[0], old[1], old[2], g_to[0], g_to[1], g_to[2], n, found);
}

static void init(void)
{
    g_on = 1;
    snprintf(g_file, sizeof(g_file), "%smm2fix.warp", game_dir());
    log_printf("warp: TEST AID ON: the player's car goes where mm2fix.warp says");
}

const mm2_module mod_warp = { "warp", 0, init, tick };
