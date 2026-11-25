/* Plain logic: enlarging the HUD's pieces inside our own picture of the game's 2D layer
 * (research 73), kept apart so that the host tests can run it.
 *
 * Module hud used to enlarge each piece with a stretching copy of DirectDraw's on the
 * game's render surface. Under Wine that copy is slow and its cost grows with the
 * surface: a race with six opponents at 2560x1440 spent 15 ms per frame in it. Now the
 * game makes its copy as it always did (small, where it wanted it), the piece is noted,
 * and when our renderer has read the 2D layer the piece is moved and enlarged there:
 * a few thousand pixels in our own memory. */
#ifndef HUDPIECES_H
#define HUDPIECES_H
#include <stdint.h>
#include <string.h>

typedef struct { int sx, sy, w, h; /* where the game put it */ int dx, dy, dw, dh; /* where it shall be, and how large */ } hud_piece;
#define HUD_MAX_PIECES 256

/* Bytes hud_pieces_apply needs to keep the pieces' own pixels while it moves them. */
static inline size_t hud_pieces_scratch(const hud_piece *p, int n)
{
    size_t s = 0; int i;
    for (i = 0; i < n; i++) if (p[i].w > 0 && p[i].h > 0) s += (size_t)p[i].w * (size_t)p[i].h * 4;
    return s;
}

/* `rgba`: W x H pixels, alpha 0 = see-through. Every piece is taken out of its place and
 * drawn enlarged (nearest pixel) at its new one; see-through pixels of a piece leave what
 * is there. Pieces are drawn in the order given, as the game drew them. A piece partly
 * outside the picture is cut. `scratch` holds at least hud_pieces_scratch bytes. */
static inline void hud_pieces_apply(uint8_t *rgba, int W, int H, const hud_piece *p, int n, uint8_t *scratch)
{
    uint8_t *s = scratch;
    int i, x, y;
    for (i = 0; i < n; i++) { /* keep each piece's pixels (outside the picture: see-through) */
        if (p[i].w <= 0 || p[i].h <= 0) continue;
        for (y = 0; y < p[i].h; y++)
            for (x = 0; x < p[i].w; x++, s += 4) {
                int px = p[i].sx + x, py = p[i].sy + y;
                if (px < 0 || py < 0 || px >= W || py >= H) memset(s, 0, 4);
                else memcpy(s, rgba + ((size_t)py * W + px) * 4, 4);
            }
    }
    for (i = 0; i < n; i++) { /* take them out */
        if (p[i].w <= 0 || p[i].h <= 0) continue;
        for (y = p[i].sy < 0 ? 0 : p[i].sy; y < p[i].sy + p[i].h && y < H; y++) {
            int x0 = p[i].sx < 0 ? 0 : p[i].sx, x1 = p[i].sx + p[i].w > W ? W : p[i].sx + p[i].w;
            if (x1 > x0) memset(rgba + ((size_t)y * W + x0) * 4, 0, (size_t)(x1 - x0) * 4);
        }
    }
    s = scratch;
    for (i = 0; i < n; i++) { /* and put them where they belong */
        if (p[i].w <= 0 || p[i].h <= 0) continue;
        if (p[i].dw > 0 && p[i].dh > 0)
            for (y = 0; y < p[i].dh; y++) {
                int py = p[i].dy + y, from_y = (int)((long long)y * p[i].h / p[i].dh);
                if (py < 0 || py >= H) continue;
                for (x = 0; x < p[i].dw; x++) {
                    int px = p[i].dx + x;
                    const uint8_t *from;
                    if (px < 0 || px >= W) continue;
                    from = s + ((size_t)from_y * p[i].w + (size_t)((long long)x * p[i].w / p[i].dw)) * 4;
                    if (from[3]) memcpy(rgba + ((size_t)py * W + px) * 4, from, 4);
                }
            }
        s += (size_t)p[i].w * (size_t)p[i].h * 4;
    }
}

#endif
