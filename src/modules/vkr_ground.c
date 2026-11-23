/* Maps for the ground, made from the game's own road and pavement pictures when the
 * renderer first gets them (module vkr; nothing is stored). Same four channels as the
 * surface-detail maps of walls, read differently by the modern shader for ground:
 *
 *   r, g  which way the surface leans in the picture's two directions (128 = flat)
 *   b     height: 255 = the surface, less = down in a joint between slabs
 *   a     wheel tracks: how much a place along a lane is run over (0 = not)
 *
 * Pavements: the joints between slabs are drawn in the game's pictures as soft dark lines
 * a texel or two wide. Straight ones (whole rows or columns darker than their
 * surroundings) are found and cut as narrow grooves into a map four times as fine, so
 * their edges are straight and sharp. Pictures of irregular stone get their grooves from
 * how dark each place is against its surroundings.
 *
 * Roads (r<digit>...): the lines painted along the road are found as bright rows; between
 * two of them is a lane, and wheels run a quarter of its width either side of its middle. */
#include "vkr_ground.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static float lum(const uint8_t *p) { return (0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2]) / 255.0f; }

static int cmp_float(const void *a, const void *b) { float d = *(const float *)a - *(const float *)b; return d < 0 ? -1 : d > 0; }

static float smooth(float a, float b, float x)
{
    float t = (x - a) / (b - a);
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    return t * t * (3.0f - 2.0f * t);
}

/* Joints: only the picture's clear, straight ones that run right across it. A row (rows
 * = 1) or column counts when most of its texels are darker than the texels two to either
 * side; of neighbouring ones the darkest. mark[y * w + x] along it = how deep the groove
 * is to be, 1..255: the darker the joint in the picture, the deeper (the owner: the clear
 * joints pronounced, the others faint). Returns the number of lines.
 * (Two finer ways were tried and seen: every faintly darker row, which put joints where
 * the picture has only half of one, and texel by texel, which gave broken pieces of
 * line. The owner disliked both. The picture's fainter joints stay as they are painted.) */
static int find_joints(const float *l, int w, int h, int rows, unsigned char *mark)
{
    int n = rows ? h : w, len = rows ? w : h, i, j, k, start, found = 0;
    float *depth = calloc((size_t)n, sizeof(float));
    if (!depth) return 0;
#define L(i, j) (rows ? l[(((i) + n) % n) * w + (j)] : l[(j) * w + (((i) + n) % n)])
    for (i = 0; i < n; i++) {
        int darker = 0;
        float sum = 0;
        for (j = 0; j < len; j++) {
            float here = L(i, j), side = 0.5f * (L(i - 2, j) + L(i + 2, j));
            if (here < side - 0.02f) darker++;
            sum += side - here;
        }
        if (darker * 10 >= len * 7 && sum / (float)len >= 0.045f) depth[i] = sum / (float)len;
    }
    /* (the picture repeats: its last row and its first are neighbours, and a joint lying on
     * the edge is one joint. So the walk starts behind a row that is none.) */
    for (start = 0; start < n && depth[start] > 0.0f; start++) {}
    if (start == n) { free(depth); return 0; } /* every row "a joint": none */
    for (k = 1; k <= n; k++) {
        i = (start + k) % n;
        if (depth[i] > 0.0f) {
            int e = i, best = i;
            while (k < n && depth[(e + 1) % n] > 0.0f) { e = (e + 1) % n; k++; if (depth[e] > depth[best]) best = e; }
            {   /* how strong: the picture's clearest joints full, a faint one a sixth of that */
                float t = (depth[best] - 0.05f) / 0.20f;
                unsigned char strength = (unsigned char)(255.0f * (t < 0.16f ? 0.16f : t > 1.0f ? 1.0f : t));
                for (j = 0; j < len; j++) mark[rows ? best * w + j : j * w + best] = strength;
            }
            found++;
        }
    }
#undef L
    free(depth);
    return found;
}

uint8_t *ground_map(const uint8_t *rgba, int w, int h, const char *name, int *mw, int *mh, char *what, size_t what_size)
{
    int road = (name[0] == 'r' || name[0] == 'R') && name[1] >= '0' && name[1] <= '9' && w >= 128; /* (the small far-away versions have their lines blurred away) */
    int stone = strstr(name, "stone") != NULL || strstr(name, "STONE") != NULL;
    int pavement = !road && (!strncmp(name, "swalk", 5) || !strncmp(name, "SWALK", 5) || stone);
    int scale, W, H, x, y, i, nrow = 0, ncol = 0, nlanes = 0;
    float *l, *height, *track;
    unsigned char *rowline, *colline; /* per texel: part of a joint running along x, along y */
    uint8_t *out;
    if (what_size) what[0] = 0;
    if (w < 16 || h < 16 || w > 512 || h > 512 || (!road && !pavement)) return NULL;
    scale = w <= 128 ? 4 : w <= 256 ? 2 : 1;
    W = w * scale; H = h * scale;
    l = malloc(sizeof(float) * (size_t)w * h);
    height = malloc(sizeof(float) * (size_t)W * H);
    track = calloc((size_t)H, sizeof(float));
    rowline = calloc((size_t)w * h * 2, 1);
    out = malloc((size_t)W * H * 4);
    if (!l || !height || !track || !rowline || !out) { free(l); free(height); free(track); free(rowline); free(out); return NULL; }
    colline = rowline + (size_t)w * h;
    for (i = 0; i < w * h; i++) l[i] = lum(rgba + (size_t)i * 4);
    for (i = 0; i < W * H; i++) height[i] = 1.0f;

    if (pavement) {
        if (!(stone && w >= 128)) { /* (irregular stone of that size: the other way, below) */
            nrow = find_joints(l, w, h, 1, rowline);
            ncol = find_joints(l, w, h, 0, colline);
        }
        if (nrow + ncol > 0) {
            /* A groove 0.4 texels wide with slanting sides, along each line's middle. The
             * groove's shape is laid out on a grid four times as fine as the picture; a map
             * texel that covers several places of that grid takes the deepest of them, so a
             * joint is cut as deep in a large picture (a coarser map) as in a small one.
             * (Before, a 256-pixel picture's joints came out a quarter as deep: every one of
             * its map texels lay a quarter texel from the line. tests/host/test_ground.c) */
            int sub = 4 / scale, a, b;
            for (y = 0; y < H; y++)
                for (x = 0; x < W; x++) {
                    float deepest = 0.0f;
                    int ty = y / scale, tx = x / scale;
                    for (a = 0; a < sub; a++) {
                        float dr = fabsf(((float)(y * sub + a) + 0.5f) / 4.0f - ((float)ty + 0.5f));
                        float gr = (1.0f - smooth(0.10f, 0.32f, dr)) * (float)rowline[ty * w + tx] / 255.0f;
                        if (gr > deepest) deepest = gr;
                    }
                    for (b = 0; b < sub; b++) {
                        float dc = fabsf(((float)(x * sub + b) + 0.5f) / 4.0f - ((float)tx + 0.5f));
                        float gc = (1.0f - smooth(0.10f, 0.32f, dc)) * (float)colline[ty * w + tx] / 255.0f;
                        if (gc > deepest) deepest = gc;
                    }
                    height[y * W + x] = 1.0f - deepest;
                }
        } else if (stone && w >= 128) {
            /* irregular joints: darker than the surroundings (the mean of 9 x 9 around) */
            float *deep = malloc(sizeof(float) * (size_t)w * h); /* per texel of the picture, once */
            if (deep) {
                int sx, sy, dx, dy;
                for (sy = 0; sy < h; sy++)
                    for (sx = 0; sx < w; sx++) {
                        float mean = 0;
                        for (dy = -4; dy <= 4; dy++)
                            for (dx = -4; dx <= 4; dx++) mean += l[((sy + dy + h) % h) * w + (sx + dx + w) % w];
                        deep[sy * w + sx] = smooth(0.05f, 0.14f, mean / 81.0f - l[sy * w + sx]);
                    }
                for (y = 0; y < H; y++)
                    for (x = 0; x < W; x++) height[y * W + x] = 1.0f - deep[(y / scale) * w + x / scale];
                free(deep);
                nrow = -1;
            }
        }
    }
    if (road) {
        /* painted lines: rows whose brightest tenth stands out from the road's usual grey */
        float *row = malloc(sizeof(float) * (size_t)(w > h ? w : h)), *all = malloc(sizeof(float) * (size_t)h), usual;
        int bounds[40], nb = 0;
        if (row && all) {
            for (y = 0; y < h; y++) {
                memcpy(row, l + y * w, sizeof(float) * (size_t)w);
                qsort(row, (size_t)w, sizeof(float), cmp_float);
                all[y] = row[w * 9 / 10];
            }
            memcpy(row, all, sizeof(float) * (size_t)h); /* (of all rows: a picture taller than wide used to be judged by its first `width` rows) */
            qsort(row, (size_t)h, sizeof(float), cmp_float);
            usual = row[h / 2];
            bounds[nb++] = 0;
            for (y = 0; y < h && nb < 38; y++)
                if (all[y] > usual + 0.18f) {
                    int e = y;
                    while (e + 1 < h && all[e + 1] > usual + 0.18f) e++;
                    bounds[nb++] = (y + e + 1) / 2;
                    y = e;
                }
            bounds[nb++] = h;
            for (i = 0; i + 1 < nb; i++) {
                float a = (float)bounds[i], b = (float)bounds[i + 1], wide = b - a;
                if (wide < 0.14f * (float)h) continue; /* a margin beside a line, not a lane */
                nlanes++;
                for (y = 0; y < H; y++) {
                    float v = ((float)y + 0.5f) / (float)scale, t = (v - a) / wide - 0.5f, d1 = (t - 0.24f) / 0.075f, d2 = (t + 0.24f) / 0.075f;
                    float amount = expf(-0.5f * d1 * d1) + expf(-0.5f * d2 * d2);
                    if (v >= a && v < b && amount > track[y]) track[y] = amount > 1.0f ? 1.0f : amount;
                }
            }
        }
        free(row); free(all);
    }
    for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
            float hx = height[y * W + (x + 1) % W] - height[y * W + (x + W - 1) % W];
            float hy = height[((y + 1) % H) * W + x] - height[((y + H - 1) % H) * W + x];
            uint8_t *o = out + ((size_t)y * W + x) * 4;
            int r = (int)(128.0f - hx * 220.0f), g = (int)(128.0f - hy * 220.0f);
            o[0] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
            o[1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
            o[2] = (uint8_t)(height[y * W + x] * 255.0f + 0.5f);
            o[3] = (uint8_t)(track[y] * 255.0f + 0.5f);
        }
    free(l); free(height); free(track); free(rowline);
    if (!nrow && !ncol && !nlanes) { free(out); return NULL; }
    if (what_size) {
        if (road) snprintf(what, what_size, "%d lanes", nlanes);
        else if (nrow < 0) snprintf(what, what_size, "irregular joints");
        else snprintf(what, what_size, "joints: %d across, %d along", nrow, ncol);
    }
    *mw = W; *mh = H;
    return out;
}
