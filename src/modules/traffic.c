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
#include <stdio.h>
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

/* ---- a lane's chain of cars that is shorter than its count (research 56) ----
 * aiPath::UpdateVehicles walks every lane of a road: as many cars as the lane's count
 * says, from the first along each car's next pointer. It does not look at the pointer. If
 * the chain ends early it reads through a null pointer, and that read is outside the
 * handler that turns a fault in one car's update into "Vehicle N biffed.": the game is
 * gone. Seen once (2026-11-22). How a chain gets short is a hypothesis (see research).
 *
 * The two reads are replaced by a call to a few instructions of ours: a pointer that is
 * there is followed as before; at a null pointer the lane is put right (its count and
 * its last car become what the chain really holds), the event is logged and the loop
 * goes on with the next lane. [traffic] LaneGuard=0 leaves the fault to happen.
 * [traffic] TestBreakLane=1 (test aid) cuts one chain short 20 s into a race. */
int traffic_lane_flags; /* 1 = guard, 2 = test aid */
void traffic_check_init(void);                                   /* traffic_check.c: [traffic] CheckLanes */
void traffic_check_repair(const BYTE *road, int lane, int side01);
static LONG g_lanes_fixed;

static int rd_ptr(BYTE **out, const BYTE *at) { *out = NULL; return mem_read(out, at, 4); }

__attribute__((used)) void __cdecl traffic_lane_broken(BYTE *road, int lane, int side, int walked)
{
    BYTE *counts = NULL, *firsts = NULL, *lasts = NULL, *car = NULL, *last = NULL, *old_last = NULL, *back = NULL;
    short count = -1, lanes = -1;
    int i, n_back = 0, joins = 0;
    LONG n = InterlockedIncrement(&g_lanes_fixed);
    traffic_check_repair(road, lane, side);
    if (!rd_ptr(&counts, road + (side ? GAME_ROAD_LANE_COUNTS_B : GAME_ROAD_LANE_COUNTS_A)) || !rd_ptr(&firsts, road + (side ? GAME_ROAD_LANE_FIRST_B : GAME_ROAD_LANE_FIRST_A)) ||
        !rd_ptr(&lasts, road + (side ? GAME_ROAD_LANE_LAST_B : GAME_ROAD_LANE_LAST_A)) || !mem_read(&lanes, road + (side ? GAME_ROAD_LANES_B : GAME_ROAD_LANES_A), 2) ||
        lane < 0 || lane >= lanes || lane > 15 || !mem_read(&count, counts + lane * 2, 2)) {
        if (n <= 10) log_printf("traffic: LANE CHAIN SHORT on a road that cannot be read (%p lane %d side %d): left as it is, the lane is skipped this frame", (void *)road, lane, side);
        return;
    }
    /* the cars the chain really holds: `walked` of them, from the first. For the log (the
     * next time this happens in play is the only evidence of the cause): each one's lane
     * number and road as the car itself has them. */
    {
        char cars[400] = "";
        size_t at = 0;
        BYTE *chain[64];
        int belongs = 0, join = -1;
        rd_ptr(&car, firsts + lane * 4);
        for (i = 0; i < walked && car && i < 64; i++) {
            short its_lane = -1;
            BYTE *its_road = NULL;
            mem_read(&its_lane, car + GAME_AICAR_LANE, 2);
            rd_ptr(&its_road, car + GAME_AICAR_ROAD);
            belongs = its_lane == lane && its_road == road;
            if (at < sizeof(cars) - 60) at += (size_t)snprintf(cars + at, sizeof(cars) - at, " %p(lane %d road %d)", (void *)car, its_lane, road_id(its_road));
            chain[i] = last = car;
            if (!rd_ptr(&car, car + GAME_AICAR_LANE_NEXT + lane * 4)) break;
        }
        if (i < walked && last) i++; /* (the read of its next pointer failed: it still counts as walked) */
        /* how many cars hang behind the lane's last car, and which car of the chain they lead back to */
        rd_ptr(&old_last, lasts + lane * 4);
        for (back = old_last; back && n_back < 64 && join < 0; ) {
            int k;
            for (k = 0; k < i && k < 64; k++) if (chain[k] == back) join = k;
            if (join >= 0) break;
            n_back++;
            if (!rd_ptr(&back, back + GAME_AICAR_LANE_PREV + lane * 4)) break;
        }
        joins = join;
        if (n <= 10 || n % 100 == 0)
            log_printf("traffic: LANE CHAIN SHORT: road %d side %d lane %d counts %d cars, the chain holds %d:%s; behind the lane's last car %p: %d more, %s%d. %s (%ld so far)",
                       road_id(road), side, lane, count, i, cars, (void *)old_last, n_back,
                       join >= 0 ? "leading back to the chain's car number " : old_last ? "not connected to the chain; " : "none; ", join >= 0 ? join : 0,
                       !last ? "Lane emptied" : belongs ? "Count and last car set to what the chain holds" : "The chain's last car is not of this lane: only the count is set",
                       (long)n);
        /* (these arrays were just read through mem_read; the game's own code writes them the same way) */
        *(short *)(counts + lane * 2) = (short)i;
        if (!last) { *(BYTE **)(lasts + lane * 4) = NULL; *(BYTE **)(firsts + lane * 4) = NULL; }
        else if (belongs) *(BYTE **)(lasts + lane * 4) = last;
        /* else: the last car reached has left this lane (it may be chained in another road's
         * lane of the same number, through the same pointer). Making it this lane's last car
         * would have the next car that joins written into that other chain. */
    }
    (void)joins;
}

__attribute__((used)) void __cdecl traffic_lane_test(BYTE *car, BYTE *road, int lane, int side, int walked)
{
    static DWORD first;
    static int done;
    BYTE *counts = NULL, *next = NULL;
    short count = 0;
    DWORD now;
    if (done || walked != 0) return;
    now = GetTickCount();
    if (!first) first = now;
    if (now - first < 20000) return;
    if (!rd_ptr(&counts, road + (side ? GAME_ROAD_LANE_COUNTS_B : GAME_ROAD_LANE_COUNTS_A)) || !mem_read(&count, counts + lane * 2, 2) || count < 3) return;
    if (!rd_ptr(&next, car + GAME_AICAR_LANE_NEXT + lane * 4) || !next) return;
    done = 1;
    log_printf("traffic: TEST AID: road %d side %d lane %d has %d cars; the chain is cut after the first", road_id(road), side, lane, count);
    *(BYTE **)(car + GAME_AICAR_LANE_NEXT + lane * 4) = NULL; /* the car the game is about to read this from */
}

/* In place of "mov edx,[ecx+esi*4+0xA0]" in the first loop (side 0, cars walked at [ebp-0x20]). */
__attribute__((naked)) static void lane_next_a(void)
{
    __asm__("testl %ecx, %ecx\n"
            "jz 1f\n"
            "testl $2, _traffic_lane_flags\n"
            "jz 3f\n"
            "pushal\n"
            "pushl -0x20(%ebp)\n" "pushl $0\n" "pushl %esi\n" "pushl %edi\n" "pushl %ecx\n"
            "call _traffic_lane_test\n"
            "addl $20, %esp\n"
            "popal\n"
            "3: movl 0xa0(%ecx,%esi,4), %edx\n"
            "ret\n"
            "1: testl $1, _traffic_lane_flags\n"
            "jz 3b\n" /* guard off: the read faults as it always did */
            "pushal\n"
            "pushl -0x20(%ebp)\n" "pushl $0\n" "pushl %esi\n" "pushl %edi\n"
            "call _traffic_lane_broken\n"
            "addl $16, %esp\n"
            "popal\n"
            "movl $0x544086, (%esp)\n" /* GAME_UPDATE_VEHICLES_LANE_DONE_A */
            "ret\n");
}

/* The same in the second loop (side 1, cars walked at [ebp-0x2C]). */
__attribute__((naked)) static void lane_next_b(void)
{
    __asm__("testl %ecx, %ecx\n"
            "jz 1f\n"
            "testl $2, _traffic_lane_flags\n"
            "jz 3f\n"
            "pushal\n"
            "pushl -0x2c(%ebp)\n" "pushl $1\n" "pushl %esi\n" "pushl %edi\n" "pushl %ecx\n"
            "call _traffic_lane_test\n"
            "addl $20, %esp\n"
            "popal\n"
            "3: movl 0xa0(%ecx,%esi,4), %edx\n"
            "ret\n"
            "1: testl $1, _traffic_lane_flags\n"
            "jz 3b\n"
            "pushal\n"
            "pushl -0x2c(%ebp)\n" "pushl $1\n" "pushl %esi\n" "pushl %edi\n"
            "call _traffic_lane_broken\n"
            "addl $16, %esp\n"
            "popal\n"
            "movl $0x54412a, (%esp)\n" /* GAME_UPDATE_VEHICLES_LANE_DONE_B */
            "ret\n");
}

static void init_lane_guard(void)
{
    BYTE *site_a = (BYTE *)GAME_UPDATE_VEHICLES_NEXT_A; static const BYTE expect_a[7] = { 0x8B, 0x94, 0xB1, 0xA0, 0x00, 0x00, 0x00 }; /* GAME_UPDATE_VEHICLES_NEXT_A */
    BYTE *site_b = (BYTE *)GAME_UPDATE_VEHICLES_NEXT_B; static const BYTE expect_b[7] = { 0x8B, 0x94, 0xB1, 0xA0, 0x00, 0x00, 0x00 }; /* GAME_UPDATE_VEHICLES_NEXT_B */
    BYTE code[7];
    LONG rel;
    int guard = cfg_int("traffic", "LaneGuard", 1), test = cfg_int("traffic", "TestBreakLane", 0);
    _Static_assert(GAME_UPDATE_VEHICLES_LANE_DONE_A == 0x544086 && GAME_UPDATE_VEHICLES_LANE_DONE_B == 0x54412A, "the addresses written into lane_next_a/b");
    if (!guard && !test) { log_printf("traffic: lanes whose chain of cars is short are left to fault (LaneGuard=0)"); return; }
    if (memcmp(site_a, expect_a, sizeof(expect_a)) != 0 || memcmp(site_b, expect_b, sizeof(expect_b)) != 0) {
        log_printf("traffic: unexpected code in the vehicle update, lanes not guarded");
        return;
    }
    traffic_lane_flags = (guard ? 1 : 0) | (test ? 2 : 0);
    if (test) log_printf("traffic: TEST AID ON: one lane's chain of cars is cut short 20 s into the race");
    code[0] = 0xE8; code[5] = 0x90; code[6] = 0x90;
    rel = (LONG)((BYTE *)lane_next_a - (site_a + 5)); memcpy(code + 1, &rel, 4);
    if (!patch_bytes(site_a, code, sizeof(code))) return;
    rel = (LONG)((BYTE *)lane_next_b - (site_b + 5)); memcpy(code + 1, &rel, 4);
    if (patch_bytes(site_b, code, sizeof(code)))
        log_printf("traffic: a lane whose chain of cars is shorter than its count %s", guard ? "is put right instead of read through" : "is left to fault (LaneGuard=0)");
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
    init_lane_guard();
    if (cfg_int("traffic", "CheckLanes", 0)) traffic_check_init();
}

const mm2_module mod_traffic = { "traffic", 1, init, NULL };
