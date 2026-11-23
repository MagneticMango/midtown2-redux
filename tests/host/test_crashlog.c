/* sources:
 * Which exceptions get a record: a fault at a new place is written down however many
 * faults came before it at other places. */
#include "../../src/modules/crashlog_policy.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    static crash_policy p;
    long times;
    int i, written = 0;
    /* the game's own caught fault, a thousand times at one place */
    for (i = 0; i < 1000; i++) written += crash_policy_ask(&p, 0x54A0D3, &times);
    CHECK(written == CRASH_PER_PLACE, "%d records of one repeating fault", written);
    CHECK(times == 1000 && p.counted_only == 1000 - CRASH_PER_PLACE, "times %ld, counted only %ld", times, p.counted_only);
    /* then the one that ends the game, somewhere else: it must be written */
    CHECK(crash_policy_ask(&p, 0x5440C5, &times) == 1 && times == 1, "the fault at a new place was not recorded");
    /* many different places: each written, until the total that only stops a runaway */
    for (i = 0, written = 0; i < 2000; i++) written += crash_policy_ask(&p, 0x600000ul + (unsigned long)i, &times);
    CHECK(written == CRASH_TOTAL - CRASH_PER_PLACE - 1, "%d records of 2000 different places", written);
    if (!fails) printf("ok\n");
    return fails != 0;
}
