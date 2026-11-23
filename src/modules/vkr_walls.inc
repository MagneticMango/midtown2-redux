/* Part of module vkr (included by vkr.c, which holds what all parts share): room for the frame's lists, and walls the game draws twice in one plane. */

/* ---- capture ---- */
static int reserve(void **p, uint32_t *cap, uint32_t need, size_t item)
{
    void *q;
    uint32_t n = *cap ? *cap : 4096;
    if (need <= *cap) return 1;
    while (n < need) n *= 2;
    q = realloc(*p, (size_t)n * item);
    if (!q) return 0;
    *p = q; *cap = n;
    return 1;
}

/* Walls drawn twice. The game draws a building front and then, in the same plane, a strip
 * that fills the gap down to sloping ground, often with the same texture mapped
 * differently. With "less or equal" and its coarse depth buffer the later draw won. Our
 * depth buffer is fine enough to tell the two apart by rounding noise, so they flicker.
 * Each later opaque draw in a plane already drawn in this frame is therefore brought
 * nearer by a small depth bias that grows at flat angles. F8 switches this off and on. */
#define NPLANES 4096
#define NBOXES 8192
#define MAX_LAYER 7
static struct { float n[3], d; uint16_t first_box, next; } g_planes[NPLANES];
static struct { float lo[3], hi[3]; uint16_t next; uint8_t layer; } g_boxes[NBOXES]; /* pieces drawn in a plane */
static uint16_t g_plane_head[1024]; static uint32_t g_nplanes, g_nboxes;
static int g_layer_walls = 1; static LONG st_layered;

/* The layer for an opaque piece: one above the highest earlier piece in its plane that it
 * really overlaps, 0 if it overlaps none (pieces merely stacked or side by side). */
static int wall_layer(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, const vkr_vertex *verts, uint32_t nverts)
{
    float u[3] = { b->pos[0] - a->pos[0], b->pos[1] - a->pos[1], b->pos[2] - a->pos[2] }, v[3] = { c->pos[0] - a->pos[0], c->pos[1] - a->pos[1], c->pos[2] - a->pos[2] };
    float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    float len = (float)sqrt((double)(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])), dist, lo[3], hi[3];
    int cell, k, layer = 0, plane = 0, axis;
    uint32_t q;
    uint16_t i;
    if (len < 1e-4f || !nverts) return 0;
    n[0] /= len; n[1] /= len; n[2] /= len;
    if (n[1] > 0.5f || n[1] < -0.5f) return 0; /* walls only: ground pieces share planes all the time */
    if (n[0] < -1e-3f || (n[0] <= 1e-3f && n[2] < 0)) { n[0] = -n[0]; n[1] = -n[1]; n[2] = -n[2]; } /* either winding */
    dist = n[0] * a->pos[0] + n[1] * a->pos[1] + n[2] * a->pos[2];
    for (axis = 0; axis < 3; axis++) lo[axis] = hi[axis] = verts[0].pos[axis];
    for (q = 1; q < nverts; q++)
        for (axis = 0; axis < 3; axis++) {
            if (verts[q].pos[axis] < lo[axis]) lo[axis] = verts[q].pos[axis];
            if (verts[q].pos[axis] > hi[axis]) hi[axis] = verts[q].pos[axis];
        }
    cell = (int)floor((double)dist);
    for (k = -1; k <= 1 && !plane; k++)
        for (i = g_plane_head[(uint32_t)((cell + k) * 2654435761u) >> 22]; i; i = g_planes[i].next) {
            float dot = n[0] * g_planes[i].n[0] + n[1] * g_planes[i].n[1] + n[2] * g_planes[i].n[2], dd = dist - g_planes[i].d;
            if (dot > 0.99995f && dd < 0.03f && dd > -0.03f) { plane = i; break; }
        }
    if (!plane) {
        uint32_t h = (uint32_t)(cell * 2654435761u) >> 22;
        if (g_nplanes + 1 >= NPLANES) return 0;
        plane = (int)++g_nplanes;
        g_planes[plane].n[0] = n[0]; g_planes[plane].n[1] = n[1]; g_planes[plane].n[2] = n[2]; g_planes[plane].d = dist;
        g_planes[plane].first_box = 0; g_planes[plane].next = g_plane_head[h]; g_plane_head[h] = (uint16_t)plane;
    }
    for (i = g_planes[plane].first_box; i; i = g_boxes[i].next) {
        int wide = 0;
        for (axis = 0; axis < 3; axis++) {
            float ext = (hi[axis] < g_boxes[i].hi[axis] ? hi[axis] : g_boxes[i].hi[axis]) - (lo[axis] > g_boxes[i].lo[axis] ? lo[axis] : g_boxes[i].lo[axis]);
            if (ext < -0.01f) { wide = -1; break; }
            if (ext > 0.02f) wide++;
        }
        if (wide >= 2 && g_boxes[i].layer >= layer) layer = g_boxes[i].layer + 1; /* overlaps over an area, not just along an edge */
    }
    if (layer > MAX_LAYER) layer = MAX_LAYER;
    if (g_nboxes + 1 < NBOXES) {
        i = (uint16_t)++g_nboxes;
        memcpy(g_boxes[i].lo, lo, sizeof(lo)); memcpy(g_boxes[i].hi, hi, sizeof(hi));
        g_boxes[i].layer = (uint8_t)layer; g_boxes[i].next = g_planes[plane].first_box; g_planes[plane].first_box = i;
    }
    return layer;
}

/* Which layer an opaque wall piece got, by its first triangle's corner positions: what the
 * game blends over that piece afterwards (its shadow pass) has exactly the same corners
 * and must sit exactly on it, neither in front of a later piece nor behind its own. */
#define NPIECES 8192 /* power of two */
static struct { uint32_t h1, h2, stamp; uint8_t layer; } g_pieces[NPIECES];
static uint32_t g_piece_stamp = 1;

static void piece_key(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, uint32_t *h1, uint32_t *h2)
{
    uint32_t w[9], x = 2166136261u, y = 0x9E3779B9u;
    int i;
    memcpy(w, a->pos, 12); memcpy(w + 3, b->pos, 12); memcpy(w + 6, c->pos, 12);
    for (i = 0; i < 9; i++) { x = (x ^ w[i]) * 16777619u; y = (y + w[i]) * 2246822519u; y ^= y >> 15; }
    *h1 = x; *h2 = y | 1;
}

static void piece_put(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c, int layer)
{
    uint32_t h1, h2, i, n;
    piece_key(a, b, c, &h1, &h2);
    for (i = h1 & (NPIECES - 1), n = 0; n < 16; i = (i + 1) & (NPIECES - 1), n++)
        if (g_pieces[i].stamp != g_piece_stamp || (g_pieces[i].h1 == h1 && g_pieces[i].h2 == h2)) {
            g_pieces[i].h1 = h1; g_pieces[i].h2 = h2; g_pieces[i].stamp = g_piece_stamp; g_pieces[i].layer = (uint8_t)layer;
            return;
        }
}

static int piece_get(const vkr_vertex *a, const vkr_vertex *b, const vkr_vertex *c)
{
    uint32_t h1, h2, i, n;
    piece_key(a, b, c, &h1, &h2);
    for (i = h1 & (NPIECES - 1), n = 0; n < 16 && g_pieces[i].stamp == g_piece_stamp; i = (i + 1) & (NPIECES - 1), n++)
        if (g_pieces[i].h1 == h1 && g_pieces[i].h2 == h2) return g_pieces[i].layer;
    return 0;
}
