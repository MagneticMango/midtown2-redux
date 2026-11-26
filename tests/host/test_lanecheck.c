/* sources:
 * A lane's chain of cars checked against its count, last car and back pointers (research 56). */
#include "../../src/modules/lanecheck.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* A made-up memory: addresses 0x1000 on. */
#define BASE 0x1000u
static unsigned char mem[0x4000];
static int rd(void *ctx, uint32_t addr, void *dst, size_t n)
{
    (void)ctx;
    if (addr < BASE || addr + n > BASE + sizeof(mem)) return 0;
    memcpy(dst, mem + (addr - BASE), n);
    return 1;
}
static void w32(uint32_t addr, uint32_t v) { memcpy(mem + (addr - BASE), &v, 4); }
static void w16(uint32_t addr, short v) { memcpy(mem + (addr - BASE), &v, 2); }

#define ROAD 0x1000u
#define COUNTS 0x1200u
#define FIRSTS 0x1220u
#define LASTS 0x1240u
#define CAR(i) (0x2000u + 0x1A0u * (uint32_t)(i))

/* Side 0 with two lanes; lane 1 holds the given cars in order, with its count. */
static void lane1(const int *cars, int n, short count)
{
    int i;
    memset(mem, 0, sizeof(mem));
    w16(ROAD + 0x38, 2);
    w32(ROAD + 0x84, COUNTS); w32(ROAD + 0x88, FIRSTS); w32(ROAD + 0x8C, LASTS);
    w16(COUNTS + 2, count);
    w32(FIRSTS + 4, n ? CAR(cars[0]) : 0);
    w32(LASTS + 4, n ? CAR(cars[n - 1]) : 0);
    for (i = 0; i < n; i++) {
        w32(CAR(cars[i]) + 0xA4, i + 1 < n ? CAR(cars[i + 1]) : 0);
        w32(CAR(cars[i]) + 0x94, i ? CAR(cars[i - 1]) : 0);
    }
    w16(ROAD + 0x9C, 0); /* side 1: no lanes */
}

int main(void)
{
    static lane_view v;
    int three[3] = { 0, 1, 2 }, r;

    lane1(three, 3, 3);
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK(r == 0 && v.walked == 3 && v.count == 3, "a sound lane: %#x, %d of %d", r, v.walked, v.count);
    CHECK(lane_find(rd, NULL, ROAD, 0, 1, CAR(2)) == 2 && lane_find(rd, NULL, ROAD, 0, 1, CAR(5)) == -1, "finding a car");
    CHECK(lane_holding(rd, NULL, ROAD, CAR(1)) == 2 && lane_holding(rd, NULL, ROAD, CAR(7)) == 0, "the lane holding a car: side 0 lane 1");

    lane1(NULL, 0, 0);
    CHECK(lane_check(rd, NULL, ROAD, 0, 1, &v) == 0, "an empty lane is sound");
    CHECK(lane_check(rd, NULL, ROAD, 0, 2, &v) == LANE_UNREADABLE, "a lane the road does not have");
    CHECK(lane_check(rd, NULL, ROAD, 1, 0, &v) == LANE_UNREADABLE, "a side with no lanes");

    /* research 56's state: count 2, the chain holds one car */
    lane1(three, 1, 2);
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK((r & LANE_SHORT) && v.walked == 1, "a short chain: %#x, %d", r, v.walked);

    /* a car cut out of the middle but still pointed at by the car before (reading a):
     * 0 -> 1 -> (end), 2 left behind as the lane's last car, count 2 */
    lane1(three, 3, 2);
    w32(CAR(1) + 0xA4, 0);
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK(r == LANE_LAST, "a removed car still on the chain, the old last car behind it: %#x", r);

    /* a car of the chain that another chain took (reading b): its back pointer is not the car before */
    lane1(three, 3, 3);
    w32(CAR(1) + 0x94, CAR(9));
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK((r & LANE_BACK) && v.bad_at == 1, "a car whose previous car is elsewhere: %#x at %d", r, v.bad_at);

    /* a first car with a previous car */
    lane1(three, 3, 3);
    w32(CAR(0) + 0x94, CAR(9));
    CHECK(lane_check(rd, NULL, ROAD, 0, 1, &v) & LANE_FIRST_BACK, "a first car with a previous car");

    /* a loop: 2 leads back to 0; the walk stops */
    lane1(three, 3, 3);
    w32(CAR(2) + 0xA4, CAR(0));
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK((r & LANE_LOOP) && v.walked <= 11, "a loop is found and the walk ends: %#x after %d", r, v.walked);
    CHECK(lane_find(rd, NULL, ROAD, 0, 1, CAR(7)) == -1, "finding in a loop ends");

    /* a chain that goes on into another road's cars after the count */
    lane1(three, 3, 2);
    w32(LASTS + 4, CAR(1));
    r = lane_check(rd, NULL, ROAD, 0, 1, &v);
    CHECK((r & LANE_LONG) && v.walked == 3, "a chain longer than its count: %#x, %d", r, v.walked);

    /* a car that cannot be read */
    lane1(three, 2, 3);
    w32(CAR(1) + 0xA4, 0x99999999u);
    CHECK(lane_check(rd, NULL, ROAD, 0, 1, &v) & LANE_UNREADABLE, "an unreadable car");

    if (!fails) printf("ok\n");
    return fails != 0;
}
