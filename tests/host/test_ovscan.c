/* sources:
 * The 2D layer's scan and conversion with vector instructions, against the plain loops
 * they replace (src/modules/vkr_window.inc before research 76), on random rows. */
#include "../../src/modules/ovscan.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int ref_any32(const uint32_t *p, int n, uint32_t key, uint32_t mask) { uint32_t d = 0; for (int x = 0; x < n; x++) d |= (p[x] ^ key) & mask; return d != 0; }
static int ref_any16(const uint16_t *p, int n, uint16_t key) { uint32_t d = 0; for (int x = 0; x < n; x++) d |= (uint32_t)(p[x] ^ key); return d != 0; }
static void ref_convert32(const uint32_t *p, int n, uint32_t key, uint32_t mask, const uint32_t *masks, uint8_t *out)
{   /* as the old loop: px masked, key test, then each channel scaled from its width */
    for (int x = 0; x < n; x++, out += 4) {
        uint32_t px = p[x] & mask;
        if (px == key) { out[0] = out[1] = out[2] = out[3] = 0; continue; }
        for (int c = 0; c < 3; c++) {
            int s = 0, w = 0;
            while (!((masks[c] >> s) & 1)) s++;
            while ((masks[c] >> (s + w)) & 1) w++;
            out[c] = (uint8_t)(((px & masks[c]) >> s) * 255 / ((1u << w) - 1));
        }
        out[3] = 255;
    }
}

int main(void)
{
    static uint32_t row[2600]; static uint16_t row16[2600];
    static uint8_t a[2600 * 4], b[2600 * 4];
    uint32_t masks[3] = { 0xFF0000, 0xFF00, 0xFF }, mask = 0xFFFFFF, key = 0xFF00FF;
    uint32_t bgr[3] = { 0xFF, 0xFF00, 0xFF0000 };
    srand(7);
    for (int t = 0; t < 4000; t++) {
        int n = 4 + rand() % 2596, off = rand() % 4, hits = rand() % 4, k;
        int len = n - off;
        for (k = 0; k < n; k++) { row[k] = key | ((uint32_t)(rand() & 0xFF) << 24); row16[k] = 0xF81F; } /* key, with junk in the unused byte */
        for (k = 0; k < hits; k++) { int at = rand() % n; row[at] = (uint32_t)rand() * 2654435761u; row16[at] = (uint16_t)rand(); }
        if (t % 50 == 0) row[n - 1] = 0x00FF00FE; /* one bit off, at the very end */
        CHECK(ov_any32(row + off, len, key, mask) == ref_any32(row + off, len, key, mask), "scan 32, case %d", t);
        CHECK(ov_any16(row16 + off, len, 0xF81F) == ref_any16(row16 + off, len, 0xF81F), "scan 16, case %d", t);
        memset(a, 0xAA, sizeof(a)); memset(b, 0x55, sizeof(b));
        ov_convert32(row + off, len, key, mask, 16, 8, 0, a);
        ref_convert32(row + off, len, key, mask, masks, b);
        CHECK(!memcmp(a, b, (size_t)len * 4), "convert X8R8G8B8, case %d", t);
        memset(a, 0xAA, sizeof(a)); memset(b, 0x55, sizeof(b));
        ov_convert32(row + off, len, 0xFF00FF, mask, 0, 8, 16, a); /* another order: the plain loop */
        ref_convert32(row + off, len, 0xFF00FF, mask, bgr, b);
        CHECK(!memcmp(a, b, (size_t)len * 4), "convert X8B8G8R8, case %d", t);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
