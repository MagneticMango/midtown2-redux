/* sources:
 * The HUD's pieces are moved and enlarged inside our picture of the 2D layer. */
#include "../../src/modules/hudpieces.h"
#include <stdio.h>
#include <stdlib.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define W 40
#define H 30
static uint8_t img[W * H * 4];
static uint8_t *at(int x, int y) { return img + (y * W + x) * 4; }
static void put(int x, int y, uint8_t v) { uint8_t *p = at(x, y); p[0] = v; p[1] = v; p[2] = v; p[3] = 255; }

int main(void)
{
    /* a 2x2 piece at 4,4 with one see-through pixel, to be shown 6x6 at 20,10; something else of the layer at 21,11 and at 0,0 */
    hud_piece p[3] = { { 4, 4, 2, 2, 20, 10, 6, 6 }, { 38, 28, 4, 4, 36, 26, 8, 8 }, { 10, 10, 0, 5, 0, 0, 3, 3 } };
    uint8_t *scratch;
    int x, y, n = 0;
    put(4, 4, 10); put(5, 4, 20); put(4, 5, 30); /* 5,5 stays see-through */
    put(21, 11, 99); put(0, 0, 77);
    put(38, 28, 50); put(39, 29, 60); /* the second piece reaches beyond the picture */
    CHECK(hud_pieces_scratch(p, 3) == 2 * 2 * 4 + 4 * 4 * 4, "scratch for the pieces that have a size: %u", (unsigned)hud_pieces_scratch(p, 3));
    scratch = malloc(hud_pieces_scratch(p, 3));
    hud_pieces_apply(img, W, H, p, 3, scratch);
    CHECK(at(4, 4)[3] == 0 && at(5, 4)[3] == 0 && at(4, 5)[3] == 0, "the piece is gone from where the game put it");
    CHECK(at(20, 10)[0] == 10 && at(22, 12)[0] == 10, "its first pixel fills a 3x3 block");
    CHECK(at(23, 10)[0] == 20 && at(25, 12)[0] == 20 && at(20, 13)[0] == 30 && at(22, 15)[0] == 30, "the others likewise");
    CHECK(at(23, 13)[3] == 0 && at(25, 15)[3] == 0, "the see-through pixel leaves nothing");
    CHECK(at(21, 11)[0] == 10, "the piece covers what was there");
    CHECK(at(0, 0)[0] == 77, "what is no piece stays");
    CHECK(at(36, 26)[0] == 50 && at(37, 27)[0] == 50, "a piece at the picture's edge is drawn as far as the picture goes");
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) if (at(x, y)[3]) n++;
    CHECK(n == 9 * 3 + 1 + 4 + 4, "nothing else was written: %d pixels", n); /* 27 of the first piece, 0,0, and the second piece's two lit source pixels as 2x2 blocks inside the picture */
    free(scratch);
    if (!fails) printf("ok\n");
    return fails != 0;
}
