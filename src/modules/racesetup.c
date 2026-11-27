/* racesetup: a test aid that sets the race's settings without the Races page (off by
 * default). The game keeps what the Races page chose (time of day, weather, the densities
 * of traffic, pedestrians, police and opponents) only in memory, in its session state
 * (GAME_STATE_PTR; the car and the city are saved in players/player0.sav, which the
 * profiles under work/profiles carry). With this module the values given under
 * [racesetup] are written into that state while the game is in its menus, so that one
 * click on Quick Race starts the race as wanted (scripts/race.sh); before, each test
 * clicked through the Races page (about 23 s).
 *
 *   Time        -1 leave as it is, else 0 morning ... 3 night (the game's numbers)
 *   Weather     -1 leave, 0 clear, 1 cloudy, 2 foggy, 3 raining
 *   Cops, Traffic, Pedestrians    percent, -1 leave (the floats at +0x10, +0x08, +0x0C;
 *               +0x14, which mm2hook calls the opponents' density, held 8.0: a count, left alone)
 *
 * An empty file "mm2fix.statedump" in the game folder logs the state's first 0x60 bytes. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <stdio.h>
#include <string.h>

static int g_time = -1, g_weather = -1, g_density[3] = { -1, -1, -1 }; /* traffic, pedestrians, cops */
static char g_dump[MAX_PATH];
static int g_written;

static void dump(void)
{
    DWORD state = 0;
    BYTE b[0x60];
    char line[0x60 * 3 + 1];
    int i;
    if (!mem_read(&state, (const void *)GAME_STATE_PTR, 4) || !state || !mem_read(b, (const void *)(ULONG_PTR)state, sizeof(b))) { log_printf("racesetup: the session state is not readable"); return; }
    for (i = 0; i < (int)sizeof(b); i++) snprintf(line + i * 3, 4, "%02x ", b[i]);
    log_printf("racesetup: session state at %08lx: %s", state, line);
}

static void tick(void)
{
    DWORD state = 0;
    BYTE b[0x60];
    int changed = 0, k;
    if (GetFileAttributesA(g_dump) != INVALID_FILE_ATTRIBUTES) { DeleteFileA(g_dump); dump(); }
    if (!mem_read(&state, (const void *)GAME_STATE_PTR, 4) || !state || !mem_read(b, (const void *)(ULONG_PTR)state, sizeof(b))) return;
    /* (readable: the object is the game's, allocated at start and kept; written in its place) */
    for (k = 0; k < 3; k++)
        if (g_density[k] >= 0) {
            float want = (float)g_density[k] / 100.0f, *at = (float *)(ULONG_PTR)(state + GAME_STATE_TRAFFIC + 4 * k);
            if (*at != want) { *at = want; changed = 1; }
        }
    if (g_time >= 0 && *(int *)(ULONG_PTR)(state + GAME_STATE_TIME) != g_time) { *(int *)(ULONG_PTR)(state + GAME_STATE_TIME) = g_time; changed = 1; }
    if (g_weather >= 0 && *(int *)(ULONG_PTR)(state + GAME_STATE_WEATHER) != g_weather) { *(int *)(ULONG_PTR)(state + GAME_STATE_WEATHER) = g_weather; changed = 1; }
    if (changed && g_written < 20) {
        g_written++;
        log_printf("racesetup: session state set: time %d, weather %d, traffic %d %%, pedestrians %d %%, cops %d %%",
                   g_time, g_weather, g_density[0], g_density[1], g_density[2]);
    }
}

static void init(void)
{
    g_time = cfg_int("racesetup", "Time", -1);
    g_weather = cfg_int("racesetup", "Weather", -1);
    g_density[0] = cfg_int("racesetup", "Traffic", -1);
    g_density[1] = cfg_int("racesetup", "Pedestrians", -1);
    g_density[2] = cfg_int("racesetup", "Cops", -1);
    snprintf(g_dump, sizeof(g_dump), "%smm2fix.statedump", game_dir());
    log_printf("racesetup: TEST AID ON: time %d, weather %d, traffic %d, pedestrians %d, cops %d (-1: as the game has it)",
               g_time, g_weather, g_density[0], g_density[1], g_density[2]);
}

const mm2_module mod_racesetup = { "racesetup", 0, init, tick };
