/* sources:
 * The frame's list of small lights: nearest first, a lamp only once. */
#include "../../src/modules/smalllights.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main(void)
{
    small_light list[MAX_SMALL_LIGHTS + 1];
    uint32_t n = 0, i;
    float cam[3] = { 0, 0, 0 }, a[3] = { 10, 1.6f, 0 }, a_mirror[3] = { 10.05f, 1.6f, 0.02f }, b[3] = { 10.4f, 1.6f, 0 }, c[3] = { 5, 1, 0 }, far_[3] = { 500, 0, 0 };
    CHECK(small_add(list, &n, 90.0f, a, cam, 7, 0, 0, 30, 1, 0) == 1 && n == 1, "the first lamp");
    /* the same lamp once more, as the mirror's view draws it (a police car's lamps, chase log of 2026-11-24) */
    CHECK(small_add(list, &n, 90.0f, a_mirror, cam, 8, 0, 0, 30, 1, 1) == 0 && n == 1, "the same lamp from another view is not a second light");
    CHECK(list[0].color[0] == 7.0f, "the first glow's strength stands");
    CHECK(small_add(list, &n, 90.0f, b, cam, 0, 0, 8, 30, 1, 0) == 1 && n == 2, "the next lamp on the bar, 40 cm on, is another light");
    CHECK(small_add(list, &n, 90.0f, a, cam, 5, 0, 0, 14, 0, 0) == 1 && n == 3, "a second glow at the same place in the same view is kept, as before");
    CHECK(small_add(list, &n, 90.0f, c, cam, 5, 0, 0, 14, 0, 0) == 1 && list[0].d < list[1].d, "nearest first");
    CHECK(small_add(list, &n, 90.0f, far_, cam, 5, 0, 0, 14, 0, 0) == 0, "too far");
    for (i = 0; i < 40; i++) { float p[3] = { 20.0f + (float)i, 0, 0 }; small_add(list, &n, 90.0f, p, cam, 1, 1, 1, 14, 0, 0); }
    CHECK(n == MAX_SMALL_LIGHTS, "never more than the list holds: %u", n);
    for (i = 1; i < n; i++) CHECK(list[i - 1].d <= list[i].d, "in order at %u", i);
    CHECK(list[0].pos[0] == 5.0f, "the nearest stays");
    if (!fails) printf("ok\n");
    return fails != 0;
}
