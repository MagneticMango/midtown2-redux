/* traffic: a traffic car taken off the map at the end of a road is looked up as if it
 * stood in an intersection.
 *
 * Each traffic car remembers where on the map it is: a number (car +0xDC) and what the
 * number means (car +0xDE: 1 = a road, 3 = an intersection). While it is in an
 * intersection it hangs in that intersection's list of cars; while on a road, in the list
 * of one section of that road.
 *
 * When a car reaches the end of a road, the next road is not among the roads kept alive
 * around the player and the car cannot turn round (no lanes the other way), the game
 * takes it off the map (in the function at 0x56DDB0). Everywhere else the game checks the
 * kind first and only then takes the car out of an intersection's list. Here the check is
 * missing: the number is used as an intersection number whatever it is. For a car on a
 * road it is a road number. San Francisco has 379 roads and 214 intersections, so
 *   - a road number below 214 names some unrelated intersection: the car is not in its
 *     list and nothing happens;
 *   - a road number from 214 on names no intersection: the game prints "Returning a NULL
 *     Intersection" and reads through the null pointer (0x54A0D3). The car is then never
 *     handed back to the pool of free cars.
 * Research finding 43.
 *
 * The module replaces the two calls. A car in an intersection is taken out of that
 * intersection's list as before. A car on a road is taken out of its road section's list
 * instead ([traffic] LeaveRoad=0: left in it, which is what the game has always done for
 * low road numbers). [traffic] Guard=0 keeps the game's own behaviour and only logs, to
 * reproduce the fault. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include <string.h>

typedef void *(__thiscall *lookup_fn)(void *aimap, int index);
typedef void (__thiscall *inter_remove_fn)(void *intersection, void *car);
typedef void (__thiscall *road_remove_fn)(void *road, void *car, int section, int side);

static int g_guard, g_leave_road, g_log_all, g_test_on_road;
static LONG g_events, g_on_road, g_would_fault;

/* A road's number, or -1 when the pointer does not lead to readable memory. */
static short road_id(const BYTE *road) { short id = -1; return road && mem_read(&id, road + GAME_ROAD_ID, 2) ? id : -1; }

/* Test aid ([traffic] TestOnRoad=1): the fault needs a car that is taken off the map while
 * its place already reads "on the next road". That is rare in play, so this moves the
 * car's place on to its next road the way the game's own place tracking (0x568410) does
 * it: out of the intersection's list, into the list of the road's first section. What
 * runs afterwards is untouched. */
static int test_move_to_next_road(void *aimap, BYTE *car)
{
    BYTE *next = *(BYTE **)(car + GAME_AICAR_NEXT_ROAD), *road;
    short id = -1, sections = 0, n_roads = *(short *)((BYTE *)aimap + GAME_AIMAP_ROAD_COUNT);
    short side = *(short *)(car + GAME_AICAR_NEXT_SIDE);
    void *inter;
    /* (the car and the map are what the game is working on in this call; what the car points to is read through mem_read) */
    if (*(short *)(car + GAME_AICAR_PLACE_KIND) != GAME_PLACE_INTERSECTION || !next || !mem_read(&id, next + GAME_ROAD_ID, 2)) return 0;
    if (id < 0 || id >= n_roads) return 0;
    road = ((lookup_fn)GAME_AIMAP_ROAD_FN)(aimap, id);
    if (road != next || !mem_read(&sections, road + GAME_ROAD_SECTION_COUNT, 2) || sections < 2) return 0;
    inter = ((lookup_fn)GAME_AIMAP_INTERSECTION_FN)(aimap, *(short *)(car + GAME_AICAR_PLACE_INDEX));
    if (!inter) return 0;
    ((inter_remove_fn)GAME_INTERSECTION_REMOVE_CAR_FN)(inter, car);
    *(short *)(car + GAME_AICAR_PLACE_KIND) = GAME_PLACE_ROAD;
    *(short *)(car + GAME_AICAR_PLACE_INDEX) = id;
    *(short *)(car + GAME_AICAR_PLACE_SECTION) = 1;
    *(short *)(car + GAME_AICAR_PLACE_SIDE) = side;
    ((road_remove_fn)GAME_ROAD_ADD_CAR_FN)(road, car, 1, side); /* same signature as the removal */
    return 1;
}

static void __thiscall despawn_leave_map(void *aimap, int index, BYTE *car)
{
    int moved = g_test_on_road && test_move_to_next_road(aimap, car);
    short kind = *(short *)(car + GAME_AICAR_PLACE_KIND);
    short n_inter = *(short *)((BYTE *)aimap + GAME_AIMAP_INTERSECTION_COUNT);
    short n_roads = *(short *)((BYTE *)aimap + GAME_AIMAP_ROAD_COUNT);
    short section = *(short *)(car + GAME_AICAR_PLACE_SECTION);
    short side = *(short *)(car + GAME_AICAR_PLACE_SIDE);
    LONG n = InterlockedIncrement(&g_events);
    int bad = kind != GAME_PLACE_INTERSECTION;
    int fault;
    if (moved) index = *(short *)(car + GAME_AICAR_PLACE_INDEX); /* what the game's code would read now */
    fault = index < 0 || index >= n_inter;
    if (bad) InterlockedIncrement(&g_on_road);
    if (fault) InterlockedIncrement(&g_would_fault);
    if (fault || bad || g_log_all || n <= 20 || n % 100 == 0) {
        /* For the log only: the road the car came along, the road it was to take next (see
         * game.h). Pointers are checked before use. */
        BYTE *from = *(BYTE **)(car + GAME_AICAR_ROAD), *next = *(BYTE **)(car + GAME_AICAR_NEXT_ROAD);
        log_printf("traffic: car %p leaves the map: came along road %d, next road %d, place kind %d number %d section %d side %d "
                   "(%d intersections, %d roads)%s%s; so far %ld cars, %ld not in an intersection, %ld beyond the intersections",
                   (void *)car,
                   road_id(from),
                   road_id(next),
                   kind, index, section, side, n_inter, n_roads,
                   moved ? " (moved there by the test aid)" : "",
                   fault ? (g_guard ? " FAULT AVOIDED" : " FAULT FOLLOWS") : "",
                   (long)n, (long)g_on_road, (long)g_would_fault);
    }

    if (!g_guard) { /* the game's own two calls, unchanged */
        void *inter = ((lookup_fn)GAME_AIMAP_INTERSECTION_FN)(aimap, index);
        ((inter_remove_fn)GAME_INTERSECTION_REMOVE_CAR_FN)(inter, car);
        return;
    }
    if (kind == GAME_PLACE_INTERSECTION) {
        if (!fault) {
            void *inter = ((lookup_fn)GAME_AIMAP_INTERSECTION_FN)(aimap, index);
            if (inter) ((inter_remove_fn)GAME_INTERSECTION_REMOVE_CAR_FN)(inter, car);
        }
    } else if (kind == GAME_PLACE_ROAD && g_leave_road && index >= 0 && index < n_roads) {
        BYTE *road = ((lookup_fn)GAME_AIMAP_ROAD_FN)(aimap, index);
        /* The section lists have one entry per cross-section of the road. */
        short sections = 0;
        if (road && mem_read(&sections, road + GAME_ROAD_SECTION_COUNT, 2) && section >= 0 && section < sections)
            ((road_remove_fn)GAME_ROAD_REMOVE_CAR_FN)(road, car, section, side);
    }
}

static void init(void)
{
    /* call 0x534880; mov ecx,eax; call 0x54A0D0 */
    static const BYTE expect[12] = { 0xE8, 0x63, 0x65, 0xFC, 0xFF, 0x8B, 0xC8, 0xE8, 0xAC, 0xBD, 0xFD, 0xFF };
    BYTE *site = (BYTE *)GAME_AICAR_DESPAWN_LEAVE_CALL;
    BYTE code[12];
    LONG rel = (LONG)((BYTE *)despawn_leave_map - (site + 5));
    g_guard = cfg_int("traffic", "Guard", 1);
    g_leave_road = cfg_int("traffic", "LeaveRoad", 1);
    g_log_all = cfg_int("traffic", "LogAll", 0);
    g_test_on_road = cfg_int("traffic", "TestOnRoad", 0);
    if (g_test_on_road) log_printf("traffic: TEST AID ON: cars about to leave the map are first moved on to their next road");
    if (memcmp(site, expect, sizeof(expect)) != 0) {
        log_printf("traffic: unexpected code at %p, not patching", (void *)site);
        return;
    }
    code[0] = 0xE8;
    memcpy(code + 1, &rel, 4);
    memset(code + 5, 0x90, 7);
    if (patch_bytes(site, code, sizeof(code)))
        log_printf("traffic: leaving the map at a road's end %s (LeaveRoad=%d)",
                   g_guard ? "checks what the car's map number means" : "only logged, game behaviour unchanged",
                   g_leave_road);
}

const mm2_module mod_traffic = { "traffic", 1, init, NULL };
