/* sources: src/modules/vkr_ground.c
 * The ground maps (joints of pavements, lanes of roads) on pictures made up here. */
#include "../../src/modules/vkr_ground.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint8_t *picture(int w, int h, int grey)
{
    uint8_t *p = malloc((size_t)w * h * 4);
    memset(p, grey, (size_t)w * h * 4);
    return p;
}
static void row(uint8_t *p, int w, int y, int grey) { memset(p + (size_t)y * w * 4, grey, (size_t)w * 4); }
static void column(uint8_t *p, int w, int h, int x, int grey) { int y; for (y = 0; y < h; y++) memset(p + ((size_t)y * w + x) * 4, grey, 4); }

/* the deepest place of the map (blue: 255 = the surface) */
static int deepest(const uint8_t *m, int mw, int mh)
{
    int i, lo = 255;
    for (i = 0; i < mw * mh; i++) if (m[i * 4 + 2] < lo) lo = m[i * 4 + 2];
    return lo;
}

int main(void)
{
    static const int sizes[] = { 32, 64, 128, 256, 512 };
    char what[64];
    int i, mw, mh;

    /* a joint as dark in a large picture as in a small one is cut as deep */
    for (i = 0; i < 5; i++) {
        int n = sizes[i];
        uint8_t *p = picture(n, n, 170), *m;
        row(p, n, n / 2, 60); column(p, n, n, n / 3, 60);
        m = ground_map(p, n, n, "swalk_test", &mw, &mh, what, sizeof(what));
        CHECK(m != NULL, "%d: no map", n);
        if (m) {
            CHECK(!strcmp(what, "joints: 1 across, 1 along"), "%d: %s", n, what);
            CHECK(deepest(m, mw, mh) <= 12, "%d: the joint is cut only to %d of 255 (0 = full depth)", n, deepest(m, mw, mh));
        }
        free(m); free(p);
    }
    {   /* a joint lying on the picture's edge (its last and its first row) is one joint: the picture repeats */
        uint8_t *p = picture(128, 128, 170), *m;
        row(p, 128, 127, 60); row(p, 128, 0, 70);
        m = ground_map(p, 128, 128, "swalk_edge", &mw, &mh, what, sizeof(what));
        CHECK(m != NULL, "edge: no map");
        if (m) CHECK(!strcmp(what, "joints: 1 across, 0 along"), "edge: %s", what);
        free(m); free(p);
    }
    {   /* a road picture taller than wide: a broad painted band at the top, grey below it.
         * The road's usual grey is that of all rows, not of the first `width` rows. */
        uint8_t *p = picture(128, 256, 77), *m;
        int y;
        for (y = 0; y < 100; y++) row(p, 128, y, 230);
        m = ground_map(p, 128, 256, "r1_tall", &mw, &mh, what, sizeof(what));
        CHECK(m != NULL, "tall road: no map");
        if (m) CHECK(!strcmp(what, "2 lanes"), "tall road: %s", what);
        free(m); free(p);
    }
    {   /* wider than tall */
        uint8_t *p = picture(256, 64, 170), *m;
        row(p, 256, 20, 60); column(p, 256, 64, 100, 60);
        m = ground_map(p, 256, 64, "swalk_wide", &mw, &mh, what, sizeof(what));
        CHECK(m != NULL, "wide: no map");
        if (m) { CHECK(!strcmp(what, "joints: 1 across, 1 along"), "wide: %s", what); CHECK(deepest(m, mw, mh) <= 12, "wide: cut only to %d", deepest(m, mw, mh)); }
        free(m); free(p);
    }
    {   /* a plain picture has neither joints nor (being no road) lanes */
        uint8_t *p = picture(128, 128, 170), *m = ground_map(p, 128, 128, "swalk_plain", &mw, &mh, what, sizeof(what));
        CHECK(m == NULL, "plain: a map of %s", what);
        free(m); free(p);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
