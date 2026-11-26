/* Part of module traffic: [traffic] CheckLanes=1, a diagnostic, off by default (research
 * 56). Finds where a lane's chain of cars goes wrong, which LaneGuard only puts right when
 * the walk runs into it.
 *
 * The five functions that change the lane lists and the push onto the list of cars off the
 * map are wrapped (game.h: append, insert at a place, take first, take from the middle,
 * the push). Each call is written into a ring of the last 512, with the road passed in, the
 * car's number in the map's array, the roads and the three lane numbers the car itself
 * holds, the lane's count before and after, and the caller. After each call the lane it
 * touched is checked (lanecheck.h); before an append or insert, whether the car still
 * links on in that lane (the call would cut that chain). A car pushed onto the free list
 * while still on a chain is looked at again at the next sweep (a road being cleared,
 * 0x547C00, takes it off the second lane a moment later). Once a second all roads are
 * swept, for damage done by anything else. The first finding per lane and kind (an event,
 * or damage) is logged ("LANE CHECK") with the chain and the ring's entries for that road
 * and car; later ones are not (they follow from the
 * first). Every read through a game pointer goes through mem_read. */
#include "../core/mm2fix.h"
#include "../core/game.h"
#include "lanecheck.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    DWORD t, caller;
    char op, depth;
    short road, side, lane, slot, own_road, next_road, listed, to, now, before, after;
} ring_entry;

#define RING 512
static ring_entry g_ring[RING];
static LONG g_ring_n;
static CRITICAL_SECTION g_lock;
static int g_depth;
static DWORD g_last_sweep;
static LONG g_findings, g_ops, g_sweeps;
static unsigned g_reported[64]; /* road << 8 | damage << 7 | side << 4 | lane: what was reported */
static int g_nreported;

/* Cars just put on the free list, checked at the next sweep: a road being cleared
 * (0x547C00) frees a car in two lanes at the first and takes it out of the second a moment
 * later, so a check at the push itself would be wrong. */
typedef struct { BYTE *car; uint32_t own, next; } pending_car;
static pending_car g_pending[32];
static int g_npending;

static unsigned long long (__thiscall *real_append)(BYTE *, BYTE *, int, int);
static unsigned long long (__thiscall *real_take_first)(BYTE *, BYTE *, int, int);
static unsigned long long (__thiscall *real_take)(BYTE *, BYTE *, int, int);
static void (__thiscall *real_push)(BYTE *, BYTE *);
static unsigned long long (__thiscall *real_insert)(BYTE *, BYTE *, int, float, int);

static int rd(void *ctx, uint32_t addr, void *dst, size_t n) { (void)ctx; return addr && mem_read(dst, (const void *)(uintptr_t)addr, n); }
static uint32_t u32(const BYTE *at) { uint32_t v = 0; if (at) mem_read(&v, at, 4); return v; }
static short s16(const BYTE *at) { short v = -1; if (at) mem_read(&v, at, 2); return v; }
static short road_no(uint32_t road) { return road ? s16((const BYTE *)(uintptr_t)road + GAME_ROAD_ID) : -1; }
static int side_of(int side) { return side == 1; } /* the game's side 1 is the second set of arrays */

static short slot_of(const BYTE *car)
{
    const BYTE *map = (const BYTE *)GAME_AIMAP_ADDR;  /* the exe's own data */
    uint32_t base = u32(map + GAME_AIMAP_VEHICLES);
    short n = s16(map + GAME_AIMAP_VEHICLE_COUNT);
    uint32_t c = (uint32_t)(uintptr_t)car;
    if (!base || c < base || (c - base) % GAME_AICAR_SIZE || (c - base) / GAME_AICAR_SIZE >= (uint32_t)n) return -1;
    return (short)((c - base) / GAME_AICAR_SIZE);
}

static short lane_count_now(const BYTE *road, int side, int lane)
{
    uint32_t counts = u32(road + LANE_ROAD_COUNTS(side_of(side)));
    return counts && lane >= 0 && lane < LANE_MAX_LANES ? s16((const BYTE *)(uintptr_t)counts + 2 * lane) : -1;
}

static ring_entry *ring_add(char op, const BYTE *road, const BYTE *car, int lane, int side, DWORD caller)
{
    ring_entry *e = &g_ring[(unsigned)InterlockedIncrement(&g_ring_n) % RING];
    memset(e, 0, sizeof(*e));
    e->t = GetTickCount(); e->caller = caller; e->op = op; e->depth = (char)g_depth;
    e->road = road_no((uint32_t)(uintptr_t)road); e->side = (short)side; e->lane = (short)lane;
    e->slot = car ? slot_of(car) : -1;
    if (car) {
        e->own_road = road_no(u32(car + GAME_AICAR_ROAD));
        e->next_road = road_no(u32(car + GAME_AICAR_NEXT_ROAD));
        e->listed = s16(car + GAME_AICAR_LANE_LISTED);
        e->to = s16(car + GAME_AICAR_LANE_TO);
        e->now = s16(car + GAME_AICAR_LANE);
    }
    e->before = road ? lane_count_now(road, side, lane) : -1;
    return e;
}

static int reported(int road, int side, int lane, int damage, int mark)
{
    unsigned key = (unsigned)(road & 0xFFFF) << 8 | (unsigned)(damage ? 0x80 : 0) | (unsigned)(side_of(side) << 4) | (unsigned)(lane & 15);
    int i;
    for (i = 0; i < g_nreported; i++) if (g_reported[i] == key) return 1;
    if (mark && g_nreported < 64) g_reported[g_nreported++] = key;
    return 0;
}

/* The ring's newest 40 entries for one road or one car, printed oldest first. */
static void log_history(short road, short slot)
{
    LONG end = g_ring_n, i, pick[40];
    int n = 0, k;
    char line[900];
    size_t at = 0;
    line[0] = 0;
    for (i = end; i > end - RING && i >= 1 && n < 40; i--) {
        const ring_entry *e = &g_ring[(unsigned)i % RING];
        if (e->road == road || (slot >= 0 && e->slot == slot) || (road >= 0 && e->own_road == road)) pick[n++] = i;
    }
    for (k = n - 1; k >= 0; k--) {
        const ring_entry *e = &g_ring[(unsigned)pick[k] % RING];
        at += (size_t)snprintf(line + at, sizeof(line) - at, " [%lu ms ago %c%s road %d side %d lane %d car %d (its roads %d/%d, lanes listed %d to %d now %d) count %d->%d from %08lx]",
                               (unsigned long)(GetTickCount() - e->t), e->op, e->depth ? " (inside)" : "", e->road, e->side, e->lane, e->slot,
                               e->own_road, e->next_road, e->listed, e->to, e->now, e->before, e->after, (unsigned long)e->caller);
        if (at > sizeof(line) - 200) { log_printf("traffic: LANE CHECK history:%s", line); at = 0; line[0] = 0; }
    }
    if (at) log_printf("traffic: LANE CHECK history:%s", line);
    if (!n) log_printf("traffic: LANE CHECK history: no change of that road or car in the last %d", RING);
}

static void finding(const char *what, const BYTE *road, int side, int lane, int bits, const BYTE *car)
{
    static lane_view v;
    char chain[600];
    size_t at = 0;
    int i, k;
    short id = road_no((uint32_t)(uintptr_t)road), slot = car ? slot_of(car) : -1;
    if (reported(id, side, lane, bits != 0, 1)) return;
    if (InterlockedIncrement(&g_findings) > 16) return;
    chain[0] = 0;
    k = lane_check(rd, NULL, (uint32_t)(uintptr_t)road, side_of(side), lane, &v);
    for (i = 0; i < v.walked && i < 24; i++) {
        const BYTE *c = (const BYTE *)(uintptr_t)v.cars[i];
        at += (size_t)snprintf(chain + at, sizeof(chain) - at, " %d(road %d, lanes %d/%d/%d)", slot_of(c), road_no(u32(c + GAME_AICAR_ROAD)),
                               s16(c + GAME_AICAR_LANE_LISTED), s16(c + GAME_AICAR_LANE_TO), s16(c + GAME_AICAR_LANE));
        if (at > sizeof(chain) - 60) break;
    }
    log_printf("traffic: LANE CHECK %s: road %d side %d lane %d, car %d; problems %#x (now %#x); count %d, chain %d:%s; last car %d",
               what, id, side, lane, slot, bits, k, v.count, v.walked, chain, slot_of((const BYTE *)(uintptr_t)v.last));
    log_history(id, slot);
}

static void check_lane(const char *after, const BYTE *road, int side, int lane, const BYTE *car)
{
    static lane_view v;
    int bits = lane_check(rd, NULL, (uint32_t)(uintptr_t)road, side_of(side), lane, &v);
    if (bits & ~LANE_UNREADABLE) finding(after, road, side, lane, bits, car);
}

/* Once a second, every lane of every road. */
static void sweep(void)
{
    static lane_view v;
    const BYTE *map = (const BYTE *)GAME_AIMAP_ADDR;
    uint32_t roads = u32(map + GAME_AIMAP_ROADS);
    short n = s16(map + GAME_AIMAP_ROAD_COUNT);
    int r, s, l, lanes, bits;
    DWORD now = GetTickCount();
    if (now - g_last_sweep < 1000 || g_depth) return;
    g_last_sweep = now;
    InterlockedIncrement(&g_sweeps);
    for (r = 0; r < g_npending; r++) {
        const pending_car *p = &g_pending[r];
        int held = lane_holding(rd, NULL, p->own, (uint32_t)(uintptr_t)p->car);
        uint32_t where = p->own;
        if (!held) { held = lane_holding(rd, NULL, p->next, (uint32_t)(uintptr_t)p->car); where = p->next; }
        if (held) finding("a car off the map is still on a lane's chain a second later", (const BYTE *)(uintptr_t)where, (held - 1) / 16 ? 1 : -1, (held - 1) % 16, 0, p->car);
    }
    g_npending = 0;
    for (r = 0; r < n && roads; r++) {
        const BYTE *road = (const BYTE *)(uintptr_t)u32((const BYTE *)(uintptr_t)roads + 4 * r);
        for (s = 0; s < 2 && road; s++) {
            lanes = lane_count_of(rd, NULL, (uint32_t)(uintptr_t)road, s);
            for (l = 0; l < lanes && l < LANE_MAX_LANES; l++) {
                bits = lane_check(rd, NULL, (uint32_t)(uintptr_t)road, s, l, &v);
                if (bits & ~LANE_UNREADABLE) finding("found by the once-a-second look (changed by none of the five)", road, s ? 1 : -1, l, bits, NULL);
            }
        }
    }
    if (g_sweeps % 60 == 1)
        log_printf("traffic: lane check: %ld changes followed, %ld looks at every lane, %ld findings", (long)g_ops, (long)g_sweeps, (long)g_findings);
}

static unsigned long long __thiscall my_append(BYTE *road, BYTE *car, int lane, int side)
{
    unsigned long long r;
    ring_entry *e;
    uint32_t next = lane >= 0 && lane < LANE_MAX_LANES ? u32(car + LANE_CAR_NEXT(lane)) : 0;
    EnterCriticalSection(&g_lock);
    InterlockedIncrement(&g_ops);
    sweep();
    e = ring_add('A', road, car, lane, side, (DWORD)(uintptr_t)__builtin_return_address(0));
    {   /* a car back on the map is no longer one to look for */
        int k;
        for (k = 0; k < g_npending; k++) if (g_pending[k].car == car) g_pending[k] = g_pending[--g_npending];
    }
    if (next) finding("an append cuts a chain (the car still links on in this lane number)", road, side, lane, 0, car);
    g_depth++;
    r = real_append(road, car, lane, side);
    g_depth--;
    e->after = lane_count_now(road, side, lane);
    check_lane("after an append", road, side, lane, car);
    LeaveCriticalSection(&g_lock);
    return r;
}

static unsigned long long __thiscall my_insert(BYTE *road, BYTE *car, int lane, float at, int side)
{
    unsigned long long r;
    ring_entry *e;
    int k;
    uint32_t next = lane >= 0 && lane < LANE_MAX_LANES ? u32(car + LANE_CAR_NEXT(lane)) : 0;
    EnterCriticalSection(&g_lock);
    InterlockedIncrement(&g_ops);
    sweep();
    e = ring_add('I', road, car, lane, side, (DWORD)(uintptr_t)__builtin_return_address(0));
    for (k = 0; k < g_npending; k++) if (g_pending[k].car == car) g_pending[k] = g_pending[--g_npending];
    if (next) finding("an insert cuts a chain (the car still links on in this lane number)", road, side, lane, 0, car);
    g_depth++;
    r = real_insert(road, car, lane, at, side);
    g_depth--;
    e->after = lane_count_now(road, side, lane);
    check_lane("after an insert", road, side, lane, car);
    LeaveCriticalSection(&g_lock);
    return r;
}

static unsigned long long take(char op, unsigned long long (__thiscall *real)(BYTE *, BYTE *, int, int), BYTE *road, BYTE *car, int lane, int side, DWORD caller)
{
    unsigned long long r;
    ring_entry *e;
    EnterCriticalSection(&g_lock);
    InterlockedIncrement(&g_ops);
    sweep();
    e = ring_add(op, road, car, lane, side, caller);
    g_depth++;
    r = real(road, car, lane, side);
    g_depth--;
    e->after = lane_count_now(road, side, lane);
    if (lane_find(rd, NULL, (uint32_t)(uintptr_t)road, side_of(side), lane, (uint32_t)(uintptr_t)car) >= 0)
        finding(op == 'P' ? "taking the first car left it on the chain" : "taking a car out left it on the chain", road, side, lane, 0, car);
    check_lane(op == 'P' ? "after taking the first car" : "after taking a car out", road, side, lane, car);
    LeaveCriticalSection(&g_lock);
    return r;
}

static unsigned long long __thiscall my_take_first(BYTE *road, BYTE *car, int lane, int side)
{
    return take('P', real_take_first, road, car, lane, side, (DWORD)(uintptr_t)__builtin_return_address(0));
}

static unsigned long long __thiscall my_take(BYTE *road, BYTE *car, int lane, int side)
{
    return take('R', real_take, road, car, lane, side, (DWORD)(uintptr_t)__builtin_return_address(0));
}

static void __thiscall my_push(BYTE *map, BYTE *car)
{
    uint32_t own = u32(car + GAME_AICAR_ROAD), next = u32(car + GAME_AICAR_NEXT_ROAD); /* read first: the push may clear +0x4C */
    int held;
    EnterCriticalSection(&g_lock);
    InterlockedIncrement(&g_ops);
    sweep();
    ring_add('F', NULL, car, -1, 0, (DWORD)(uintptr_t)__builtin_return_address(0));
    held = lane_holding(rd, NULL, own, (uint32_t)(uintptr_t)car) || lane_holding(rd, NULL, next, (uint32_t)(uintptr_t)car);
    if (held && g_npending < 32) { g_pending[g_npending].car = car; g_pending[g_npending].own = own; g_pending[g_npending].next = next; g_npending++; }
    LeaveCriticalSection(&g_lock);
    real_push(map, car);
}

/* Called by the lane guard when it puts a lane right (before it does): into the ring, and a finding. */
void traffic_check_repair(const BYTE *road, int lane, int side01)
{
    if (!real_append) return;
    EnterCriticalSection(&g_lock);
    ring_add('G', road, NULL, lane, side01 ? 1 : -1, 0);
    finding("the lane guard found the walk running off the chain (before it puts the lane right)", road, side01 ? 1 : -1, lane, LANE_SHORT, NULL);
    LeaveCriticalSection(&g_lock);
}

static void *divert(DWORD fn, const BYTE *expect, size_t len, void *mine)
{
    if (memcmp((void *)fn, expect, len) != 0) { log_printf("traffic: lane check: unexpected code at %p, not installed", (void *)fn); return NULL; }
    return hook_function((void *)fn, mine, len);
}

void traffic_check_init(void)
{
    static const BYTE expect_append[GAME_LANE_FN_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x10 }; /* GAME_LANE_APPEND_FN */
    static const BYTE expect_first[GAME_LANE_FN_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x55, 0x10 }; /* GAME_LANE_TAKE_FIRST_FN */
    static const BYTE expect_take[GAME_LANE_FN_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x10 }; /* GAME_LANE_TAKE_FN */
    static const BYTE expect_insert[GAME_LANE_FN_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x8B, 0x45, 0x14 }; /* GAME_LANE_INSERT_FN */
    static const BYTE expect_push[GAME_AIMAP_FREE_PUSH_PROLOGUE] = { 0x55, 0x8B, 0xEC, 0x56, 0x8B, 0x75, 0x08 }; /* GAME_AIMAP_FREE_PUSH_FN */
    InitializeCriticalSection(&g_lock);
    *(void **)&real_take = divert(GAME_LANE_TAKE_FN, expect_take, sizeof(expect_take), (void *)my_take);
    *(void **)&real_take_first = divert(GAME_LANE_TAKE_FIRST_FN, expect_first, sizeof(expect_first), (void *)my_take_first);
    *(void **)&real_push = divert(GAME_AIMAP_FREE_PUSH_FN, expect_push, sizeof(expect_push), (void *)my_push);
    *(void **)&real_insert = divert(GAME_LANE_INSERT_FN, expect_insert, sizeof(expect_insert), (void *)my_insert);
    if (real_take && real_take_first && real_push && real_insert)
        *(void **)&real_append = divert(GAME_LANE_APPEND_FN, expect_append, sizeof(expect_append), (void *)my_append);
    if (real_append) log_printf("traffic: DIAGNOSTIC: lane check on: every change of a lane's cars is followed and checked (CheckLanes=1)");
}
