/* sources:
 * The kept pieces' keys: no two of a million pieces alike share one, and the slots they
 * pick spread over the table. */
#include "../../src/vkr/keyhash.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int cmp(const void *x, const void *y) { uint64_t a = *(const uint64_t *)x, b = *(const uint64_t *)y; return a < b ? -1 : a > b; }

int main(void)
{
    enum { N = 1000000, SLOTS = 262144 };
    uint64_t *keys = malloc(N * sizeof(uint64_t));
    unsigned *fill = calloc(SLOTS, sizeof(unsigned));
    uint32_t w[12];
    float f[12];
    int i, same = 0, worst = 0;
    srand(11);
    for (i = 0; i < N; i++) {
        /* pieces of a city: corners on a grid of 5 cm, mostly the identity placement, small counts */
        int k;
        for (k = 0; k < 6; k++) f[k] = (float)(rand() % 40000 - 20000) * 0.05f;
        f[6] = f[7] = f[8] = 0.0f;
        if (i % 3 == 0) { f[6] = (float)(rand() % 2000); f[8] = (float)(rand() % 2000); }
        memcpy(w, f, 36);
        w[9] = (uint32_t)(3 * (1 + rand() % 400)); w[10] = (uint32_t)(rand() % 3000); w[11] = (uint32_t)(rand() % 4);
        if (i == 1) { memcpy(w, f, 36); w[9] = 6; w[10] = 1; w[11] = 0; } /* two pieces that differ in one bit of one word */
        if (i == 2) { memcpy(w, f, 36); w[9] = 6; w[10] = 1; w[11] = 2; }
        keys[i] = keyhash12(w);
        CHECK(keys[i] != 0, "a key of 0 (the empty slot)");
        fill[keys[i] & (SLOTS - 1)]++;
    }
    CHECK(keys[1] != keys[2], "one bit apart, same key");
    qsort(keys, N, sizeof(uint64_t), cmp);
    for (i = 1; i < N; i++) same += keys[i] == keys[i - 1];
    for (i = 0; i < SLOTS; i++) if ((int)fill[i] > worst) worst = (int)fill[i];
    CHECK(same == 0, "%d keys shared among a million pieces (random inputs alike are not excluded, but this many are)", same);
    CHECK(worst < 20, "one slot is picked by %d pieces of a million (about 4 each on average)", worst);
    free(keys); free(fill);
    if (!fails) printf("ok\n");
    return fails != 0;
}
