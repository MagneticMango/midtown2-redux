/* The cars of one lane of a road, checked (research 56, [traffic] CheckLanes): plain code
 * over a function that reads memory, so that tests/host/test_lanecheck.c can run it on a
 * made-up road. In the game the reader is mem_read.
 *
 * A road has two sides. Per side: the number of lanes (short), then three arrays with one
 * entry per lane: how many cars (short), the first car, the last car. The cars of a lane
 * are chained through the car itself: next at car +0xA0 + 4 * lane, previous at car +0x90
 * + 4 * lane (lanes 0 to 3). Side 1 is the second set (the game's "side == 1"). */
#ifndef MM2FIX_LANECHECK_H
#define MM2FIX_LANECHECK_H

#include <stddef.h>
#include <stdint.h>

typedef int (*lane_reader)(void *ctx, uint32_t addr, void *dst, size_t n);

#define LANE_ROAD_LANES(side) ((side) ? 0x9Cu : 0x38u)
#define LANE_ROAD_COUNTS(side) ((side) ? 0xE8u : 0x84u)
#define LANE_ROAD_FIRST(side) ((side) ? 0xECu : 0x88u)
#define LANE_ROAD_LAST(side) ((side) ? 0xF0u : 0x8Cu)
#define LANE_CAR_NEXT(lane) (0xA0u + 4u * (uint32_t)(lane))
#define LANE_CAR_PREV(lane) (0x90u + 4u * (uint32_t)(lane))
#define LANE_MAX_LANES 4
#define LANE_MAX_WALK 300

/* What is wrong with a lane (bits). */
enum {
    LANE_UNREADABLE = 1,     /* the road's arrays or a car could not be read */
    LANE_SHORT = 2,          /* the chain ends before the count is reached: the fault of research 56 */
    LANE_LONG = 4,           /* the chain goes on after the count */
    LANE_LAST = 8,           /* the lane's last car is not where the chain ends */
    LANE_BACK = 16,          /* a car's previous pointer is not the car before it */
    LANE_LOOP = 32,          /* the chain comes back to a car it has passed */
    LANE_FIRST_BACK = 64,    /* the first car has a previous car */
};

typedef struct {
    int count;               /* the lane's count */
    int walked;              /* cars on the chain from the first (at most count + 8 or LANE_MAX_WALK) */
    uint32_t first, last;    /* the lane's first and last car */
    uint32_t cars[LANE_MAX_WALK];
    int bad_at;              /* where LANE_BACK or LANE_LOOP was found, else -1 */
} lane_view;

static inline int lane_rd32(lane_reader rd, void *ctx, uint32_t addr, uint32_t *v)
{
    *v = 0;
    return rd(ctx, addr, v, 4);
}

/* The number of lanes on one side, or -1. */
static inline int lane_count_of(lane_reader rd, void *ctx, uint32_t road, int side)
{
    short n = -1;
    if (!road || !rd(ctx, road + LANE_ROAD_LANES(side), &n, 2)) return -1;
    return n;
}

/* Walk one lane; returns the bits of what is wrong (0: a sound lane). */
static inline int lane_check(lane_reader rd, void *ctx, uint32_t road, int side, int lane, lane_view *v)
{
    uint32_t counts, firsts, lasts, car, prev, back;
    short count = -1;
    int limit, i, k, bad = 0, lanes = lane_count_of(rd, ctx, road, side);
    v->count = -1; v->walked = 0; v->first = v->last = 0; v->bad_at = -1;
    if (lanes < 0 || lane < 0 || lane >= lanes || lane >= LANE_MAX_LANES) return LANE_UNREADABLE;
    if (!lane_rd32(rd, ctx, road + LANE_ROAD_COUNTS(side), &counts) || !lane_rd32(rd, ctx, road + LANE_ROAD_FIRST(side), &firsts) ||
        !lane_rd32(rd, ctx, road + LANE_ROAD_LAST(side), &lasts) || !rd(ctx, counts + 2u * (uint32_t)lane, &count, 2) ||
        !lane_rd32(rd, ctx, firsts + 4u * (uint32_t)lane, &v->first) || !lane_rd32(rd, ctx, lasts + 4u * (uint32_t)lane, &v->last))
        return LANE_UNREADABLE;
    v->count = count;
    limit = count + 8;
    if (limit > LANE_MAX_WALK) limit = LANE_MAX_WALK;
    if (limit < 8) limit = 8;
    prev = 0;
    for (car = v->first, i = 0; car && i < limit; i++) {
        for (k = 0; k < i; k++)
            if (v->cars[k] == car) { bad |= LANE_LOOP; if (v->bad_at < 0) v->bad_at = i; break; }
        if (bad & LANE_LOOP) break;
        v->cars[i] = car;
        if (!lane_rd32(rd, ctx, car + LANE_CAR_PREV(lane), &back)) return bad | LANE_UNREADABLE;
        if (i == 0 && back) bad |= LANE_FIRST_BACK;
        if (i > 0 && back != prev) { bad |= LANE_BACK; if (v->bad_at < 0) v->bad_at = i; }
        prev = car;
        if (!lane_rd32(rd, ctx, car + LANE_CAR_NEXT(lane), &car)) return bad | LANE_UNREADABLE;
    }
    v->walked = i;
    if (i < count) bad |= LANE_SHORT;
    if (i > count) bad |= LANE_LONG;
    if (!(bad & LANE_LOOP) && (i ? prev : 0) != v->last) bad |= LANE_LAST;
    return bad;
}

/* Where `car` is on the lane's chain from its first car (bounded), or -1. */
static inline int lane_find(lane_reader rd, void *ctx, uint32_t road, int side, int lane, uint32_t car)
{
    uint32_t firsts, at;
    int i, lanes = lane_count_of(rd, ctx, road, side);
    if (!car || lanes < 0 || lane < 0 || lane >= lanes || lane >= LANE_MAX_LANES) return -1;
    if (!lane_rd32(rd, ctx, road + LANE_ROAD_FIRST(side), &firsts) || !lane_rd32(rd, ctx, firsts + 4u * (uint32_t)lane, &at)) return -1;
    for (i = 0; at && i < LANE_MAX_WALK; i++) {
        if (at == car) return i;
        if (!lane_rd32(rd, ctx, at + LANE_CAR_NEXT(lane), &at)) return -1;
    }
    return -1;
}

/* Any lane of either side of `road` whose chain holds `car`: returns side * 16 + lane + 1,
 * or 0. */
static inline int lane_holding(lane_reader rd, void *ctx, uint32_t road, uint32_t car)
{
    int side, lane, n;
    for (side = 0; side < 2; side++) {
        n = lane_count_of(rd, ctx, road, side);
        for (lane = 0; lane < n && lane < LANE_MAX_LANES; lane++)
            if (lane_find(rd, ctx, road, side, lane, car) >= 0) return side * 16 + lane + 1;
    }
    return 0;
}

#endif
