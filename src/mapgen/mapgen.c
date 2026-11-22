/* See mapgen.h. Formats as worked out in tools/dave.py and tools/tex.py. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mapgen.h"

/* ---------- the compressed data in the archive ("deflate", RFC 1951), our own reader ---------- */
typedef struct {
    const uint8_t *in; size_t inlen, inpos;
    uint32_t bitbuf; int bitcnt;
    uint8_t *out; size_t outlen, outpos;
    int err;
} inf_state;
typedef struct { uint16_t count[16]; uint16_t symbol[288]; } huff;

static uint32_t inf_bits(inf_state *s, int n)
{
    uint32_t v;
    while (s->bitcnt < n) {
        if (s->inpos >= s->inlen) { s->err = 1; return 0; }
        s->bitbuf |= (uint32_t)s->in[s->inpos++] << s->bitcnt;
        s->bitcnt += 8;
    }
    v = s->bitbuf & ((1u << n) - 1u);
    s->bitbuf >>= n; s->bitcnt -= n;
    return v;
}

static int huff_build(huff *h, const uint8_t *len, int n)
{
    uint16_t offs[16];
    int i, left = 1;
    memset(h->count, 0, sizeof(h->count));
    for (i = 0; i < n; i++) h->count[len[i]]++;
    if (h->count[0] == n) return 0; /* no codes: fine as long as none is asked for */
    for (i = 1; i < 16; i++) { left <<= 1; left -= h->count[i]; if (left < 0) return -1; }
    offs[1] = 0;
    for (i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + h->count[i]);
    for (i = 0; i < n; i++) if (len[i]) h->symbol[offs[len[i]]++] = (uint16_t)i;
    return left;
}

static int huff_decode(inf_state *s, const huff *h)
{
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len <= 15; len++) {
        int count = h->count[len];
        code |= (int)inf_bits(s, 1);
        if (s->err) return -1;
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count; first += count;
        first <<= 1; code <<= 1;
    }
    return -1;
}

static int inf_codes(inf_state *s, const huff *lencode, const huff *distcode)
{
    static const uint16_t lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
    static const uint8_t lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const uint8_t dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
    for (;;) {
        int sym = huff_decode(s, lencode);
        if (sym < 0) return -1;
        if (sym < 256) {
            if (s->outpos >= s->outlen) return -1;
            s->out[s->outpos++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            size_t len, dist;
            int d;
            sym -= 257;
            if (sym >= 29) return -1;
            len = lbase[sym] + inf_bits(s, lext[sym]);
            d = huff_decode(s, distcode);
            if (d < 0 || d >= 30) return -1;
            dist = dbase[d] + inf_bits(s, dext[d]);
            if (s->err || dist > s->outpos || len > s->outlen - s->outpos) return -1;
            while (len--) { s->out[s->outpos] = s->out[s->outpos - dist]; s->outpos++; }
        }
    }
}

/* Returns the number of bytes written, or -1 if the data is damaged or does not fit. */
static long inflate_raw(const uint8_t *in, size_t inlen, uint8_t *out, size_t outlen)
{
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    inf_state s;
    huff lencode, distcode;
    uint8_t lengths[320];
    int last;
    memset(&s, 0, sizeof(s));
    s.in = in; s.inlen = inlen; s.out = out; s.outlen = outlen;
    do {
        int type;
        last = (int)inf_bits(&s, 1);
        type = (int)inf_bits(&s, 2);
        if (s.err) return -1;
        if (type == 0) {
            size_t len;
            s.bitbuf = 0; s.bitcnt = 0;
            if (s.inlen - s.inpos < 4) return -1;
            len = s.in[s.inpos] | ((size_t)s.in[s.inpos + 1] << 8);
            if ((size_t)(s.in[s.inpos + 2] | (s.in[s.inpos + 3] << 8)) != (~len & 0xFFFF)) return -1;
            s.inpos += 4;
            if (len > s.inlen - s.inpos || len > s.outlen - s.outpos) return -1;
            memcpy(s.out + s.outpos, s.in + s.inpos, len);
            s.inpos += len; s.outpos += len;
        } else if (type == 1) {
            int i;
            for (i = 0; i < 144; i++) lengths[i] = 8;
            for (; i < 256; i++) lengths[i] = 9;
            for (; i < 280; i++) lengths[i] = 7;
            for (; i < 288; i++) lengths[i] = 8;
            huff_build(&lencode, lengths, 288);
            for (i = 0; i < 30; i++) lengths[i] = 5;
            huff_build(&distcode, lengths, 30);
            if (inf_codes(&s, &lencode, &distcode)) return -1;
        } else if (type == 2) {
            int nlen = (int)inf_bits(&s, 5) + 257, ndist = (int)inf_bits(&s, 5) + 1, ncode = (int)inf_bits(&s, 4) + 4, i;
            if (s.err || nlen > 286 || ndist > 30) return -1;
            memset(lengths, 0, sizeof(lengths));
            for (i = 0; i < ncode; i++) lengths[order[i]] = (uint8_t)inf_bits(&s, 3);
            if (s.err || huff_build(&lencode, lengths, 19) != 0) return -1;
            for (i = 0; i < nlen + ndist;) {
                int sym = huff_decode(&s, &lencode), rep;
                uint8_t v = 0;
                if (sym < 0) return -1;
                if (sym < 16) { lengths[i++] = (uint8_t)sym; continue; }
                if (sym == 16) { if (i == 0) return -1; v = lengths[i - 1]; rep = 3 + (int)inf_bits(&s, 2); }
                else if (sym == 17) rep = 3 + (int)inf_bits(&s, 3);
                else rep = 11 + (int)inf_bits(&s, 7);
                if (s.err || i + rep > nlen + ndist) return -1;
                while (rep--) lengths[i++] = v;
            }
            if (lengths[256] == 0) return -1;
            {
                uint8_t dl[30];
                int r;
                memcpy(dl, lengths + nlen, (size_t)ndist);
                r = huff_build(&lencode, lengths, nlen);
                if (r < 0 || (r > 0 && nlen - lencode.count[0] != 1)) return -1;
                r = huff_build(&distcode, dl, ndist);
                if (r < 0 || (r > 0 && ndist - distcode.count[0] != 1)) return -1;
            }
            if (inf_codes(&s, &lencode, &distcode)) return -1;
        } else return -1;
    } while (!last);
    return (long)s.outpos;
}

/* ---------- the archive ("DAVE": header, directory at 2048, names, data) ---------- */
typedef struct { uint32_t name_off, data_off, size, stored; } ar_entry;
typedef struct {
    FILE *f;
    long length;
    uint32_t count, names_len;
    ar_entry *dir;
    char *names; /* zero-terminated as a whole */
} archive;

static uint32_t rd32(const uint8_t *p) { return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static unsigned rd16(const uint8_t *p) { return p[0] | ((unsigned)p[1] << 8); }

static void ar_close(archive *a)
{
    if (a->f) fclose(a->f);
    free(a->dir); free(a->names);
    memset(a, 0, sizeof(*a));
}

static long file_length(const char *path)
{
    FILE *f = fopen(path, "rb");
    long n = -1;
    if (!f) return -1;
    if (!fseek(f, 0, SEEK_END)) n = ftell(f);
    fclose(f);
    return n;
}

static int ar_open(archive *a, const char *path)
{
    uint8_t head[16], *raw = NULL;
    uint32_t dirsize, i;
    memset(a, 0, sizeof(*a));
    a->f = fopen(path, "rb");
    if (!a->f) return 0;
    if (fseek(a->f, 0, SEEK_END) || (a->length = ftell(a->f)) < 2048 + 16) goto bad;
    if (fseek(a->f, 0, SEEK_SET) || fread(head, 1, 16, a->f) != 16 || memcmp(head, "DAVE", 4)) goto bad;
    a->count = rd32(head + 4); dirsize = rd32(head + 8); a->names_len = rd32(head + 12);
    if (a->count == 0 || a->count > 200000 || dirsize / 16 < a->count || dirsize > 16u * 200000u || a->names_len == 0 || a->names_len > (1u << 26) ||
        (uint64_t)2048 + dirsize + a->names_len > (uint64_t)a->length) goto bad;
    raw = malloc(dirsize);
    a->dir = malloc((size_t)a->count * sizeof(ar_entry));
    a->names = malloc((size_t)a->names_len + 1);
    if (!raw || !a->dir || !a->names) goto bad;
    if (fseek(a->f, 2048, SEEK_SET) || fread(raw, 1, dirsize, a->f) != dirsize || fread(a->names, 1, a->names_len, a->f) != a->names_len) goto bad;
    a->names[a->names_len] = 0;
    for (i = 0; i < a->count; i++) {
        ar_entry *e = &a->dir[i];
        e->name_off = rd32(raw + i * 16); e->data_off = rd32(raw + i * 16 + 4); e->size = rd32(raw + i * 16 + 8); e->stored = rd32(raw + i * 16 + 12);
        /* an entry that does not fit the file is kept out of every search */
        if (e->name_off >= a->names_len || (uint64_t)e->data_off + e->stored > (uint64_t)a->length || e->size > (1u << 26) || e->stored > (1u << 26)) e->name_off = a->names_len;
    }
    free(raw);
    return 1;
bad:
    free(raw);
    ar_close(a);
    return 0;
}

static const char *ar_name(const archive *a, uint32_t i) { return a->names + a->dir[i].name_off; } /* "" for an entry kept out */

/* The entry's content, malloc'ed; NULL if it cannot be read as the directory describes it. */
static uint8_t *ar_read(archive *a, uint32_t i, uint32_t *size)
{
    const ar_entry *e = &a->dir[i];
    uint8_t *raw, *out;
    if (e->name_off >= a->names_len || e->size == 0) return NULL;
    raw = malloc(e->stored ? e->stored : 1);
    if (!raw) return NULL;
    if (fseek(a->f, (long)e->data_off, SEEK_SET) || fread(raw, 1, e->stored, a->f) != e->stored) { free(raw); return NULL; }
    *size = e->size;
    if (e->stored == e->size) return raw;
    out = malloc(e->size);
    if (!out || inflate_raw(raw, e->stored, out, e->size) != (long)e->size) { free(raw); free(out); return NULL; }
    free(raw);
    return out;
}

/* ---------- a texture file: its top level as red, green, blue (0..1) ---------- */
typedef struct { int w, h; float *rgb; } picture;

static int tex_decode(const uint8_t *d, uint32_t len, picture *p)
{
    unsigned w, h, kind, levels, i, ncol = 0, bpp;
    uint64_t need;
    size_t n, k;
    const uint8_t *pal, *px;
    if (len < 14) return 0;
    w = rd16(d); h = rd16(d + 2); kind = rd16(d + 4); levels = rd16(d + 6);
    if (kind == 1 || kind == 14) { ncol = 256; bpp = 1; }
    else if (kind == 17) bpp = 3;
    else if (kind == 18) bpp = 4;
    else return 0; /* the 4-bit kinds do not occur among the pairs */
    if (w < 4 || h < 4 || w > 1024 || h > 1024 || levels < 1 || levels > 12) return 0;
    need = 14 + (uint64_t)ncol * 4;
    for (i = 0; i < levels; i++) need += (uint64_t)((w >> i) ? (w >> i) : 1) * ((h >> i) ? (h >> i) : 1) * bpp;
    if (need != len) return 0;
    n = (size_t)w * h;
    p->rgb = malloc(n * 3 * sizeof(float));
    if (!p->rgb) return 0;
    p->w = (int)w; p->h = (int)h;
    pal = d + 14; px = d + 14 + ncol * 4;
    for (k = 0; k < n; k++) {
        const uint8_t *c = ncol ? pal + (size_t)px[k] * 4 : px + k * bpp; /* blue, green, red */
        p->rgb[k * 3] = (float)c[2] / 255.0f; p->rgb[k * 3 + 1] = (float)c[1] / 255.0f; p->rgb[k * 3 + 2] = (float)c[0] / 255.0f;
    }
    return 1;
}

/* ---------- the rules (tools/detailmaps.py: glass_mask, spread_by_colour, detail_map) ---------- */
static void luminance(const picture *p, float *l)
{
    size_t n = (size_t)p->w * p->h, i;
    for (i = 0; i < n; i++) l[i] = 0.299f * p->rgb[i * 3] + 0.587f * p->rgb[i * 3 + 1] + 0.114f * p->rgb[i * 3 + 2];
}

/* 3x3 mean, wrapping (the textures repeat); `times` passes; tmp is scratch of the same size */
static void blur(float *a, float *tmp, int w, int h, int times)
{
    int t, x, y;
    for (t = 0; t < times; t++) {
        for (y = 0; y < h; y++) {
            const float *r0 = a + (size_t)((y + h - 1) % h) * w, *r1 = a + (size_t)y * w, *r2 = a + (size_t)((y + 1) % h) * w;
            for (x = 0; x < w; x++) {
                int xl = (x + w - 1) % w, xr = (x + 1) % w;
                tmp[(size_t)y * w + x] = (r0[xl] + r0[x] + r0[xr] + r1[xl] + r1[x] + r1[xr] + r2[xl] + r2[x] + r2[xr]) / 9.0f;
            }
        }
        memcpy(a, tmp, (size_t)w * h * sizeof(float));
    }
}

static int cmp_float(const void *a, const void *b) { float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float median_sorted(const float *s, size_t n) { return n & 1 ? s[n / 2] : 0.5f * (s[n / 2 - 1] + s[n / 2]); }

typedef struct { float sum; uint32_t at; } sum_at;
static int cmp_sum(const void *a, const void *b)
{
    const sum_at *x = a, *y = b;
    if (x->sum != y->sum) return (x->sum > y->sum) - (x->sum < y->sum);
    return (x->at > y->at) - (x->at < y->at); /* equal sums: in the picture's order */
}

/* Centres of k groups among the colours of the pixels with pick[i] != 0. Returns the number of centres. */
static int kmeans(const picture *p, const uint8_t *pick, int k, float centres[][3], sum_at *order)
{
    size_t n = (size_t)p->w * p->h, i, m = 0;
    int j, round, c;
    for (i = 0; i < n; i++) if (pick[i]) { order[m].sum = p->rgb[i * 3] + p->rgb[i * 3 + 1] + p->rgb[i * 3 + 2]; order[m].at = (uint32_t)i; m++; }
    if (m <= (size_t)k) {
        for (i = 0; i < m; i++) for (c = 0; c < 3; c++) centres[i][c] = p->rgb[(size_t)order[i].at * 3 + c];
        return (int)m;
    }
    qsort(order, m, sizeof(*order), cmp_sum);
    for (j = 0; j < k; j++) {
        size_t at = j == k - 1 ? m - 1 : (size_t)((double)j * ((double)(m - 1) / (double)(k - 1)));
        for (c = 0; c < 3; c++) centres[j][c] = p->rgb[(size_t)order[at].at * 3 + c];
    }
    for (round = 0; round < 8; round++) {
        double sum[4][3] = { { 0 } };
        size_t cnt[4] = { 0 };
        for (i = 0; i < n; i++) {
            const float *q = p->rgb + i * 3;
            int best = 0;
            float bd = 0;
            if (!pick[i]) continue;
            for (j = 0; j < k; j++) {
                float d0 = q[0] - centres[j][0], d1 = q[1] - centres[j][1], d2 = q[2] - centres[j][2], d = d0 * d0 + d1 * d1 + d2 * d2;
                if (j == 0 || d < bd) { bd = d; best = j; }
            }
            sum[best][0] += q[0]; sum[best][1] += q[1]; sum[best][2] += q[2]; cnt[best]++;
        }
        for (j = 0; j < k; j++) if (cnt[j]) for (c = 0; c < 3; c++) centres[j][c] = (float)(sum[j][c] / (double)cnt[j]);
    }
    return k;
}

static float nearest(const float *q, float centres[][3], int n)
{
    float best = 1e30f;
    int j;
    for (j = 0; j < n; j++) {
        float d0 = q[0] - centres[j][0], d1 = q[1] - centres[j][1], d2 = q[2] - centres[j][2], d = d0 * d0 + d1 * d1 + d2 * d2;
        if (d < best) best = d;
    }
    return sqrtf(best);
}

/* detail_map: from the glass mask and the day picture's brightness the map (w*h*4 bytes:
 * facing x, facing y, height, glass): height (windows set back, a little of the picture's
 * fine detail), its slope, the glass. NULL without memory. */
static uint8_t *finish_map(const picture *day, const float *mask)
{
    int w = day->w, h = day->h, x, y;
    size_t n = (size_t)w * h, i;
    float *d = malloc(n * sizeof(float)), *work = malloc(n * sizeof(float)), *soft = malloc(n * sizeof(float)), *tmp = malloc(n * sizeof(float));
    uint8_t *out = NULL;
    if (!d || !work || !soft || !tmp) goto done;
    luminance(day, d);
    memcpy(work, d, n * sizeof(float));
    blur(work, tmp, w, h, 3);
    memcpy(soft, mask, n * sizeof(float));
    blur(soft, tmp, w, h, 1);
    for (i = 0; i < n; i++) work[i] = clampf(1.0f - 0.55f * soft[i] + clampf((d[i] - work[i]) * 0.6f, -0.08f, 0.08f), 0.0f, 1.0f); /* height */
    out = malloc(n * 4);
    if (!out) goto done;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            size_t at = (size_t)y * w + x;
            float gx = (work[(size_t)y * w + (x + 1) % w] - work[(size_t)y * w + (x + w - 1) % w]) * 0.5f;
            float gy = (work[(size_t)((y + 1) % h) * w + x] - work[(size_t)((y + h - 1) % h) * w + x]) * 0.5f;
            out[at * 4] = (uint8_t)clampf(-gx * 3.0f * 127.0f + 128.0f, 0.0f, 255.0f);
            out[at * 4 + 1] = (uint8_t)clampf(-gy * 3.0f * 127.0f + 128.0f, 0.0f, 255.0f);
            out[at * 4 + 2] = (uint8_t)clampf(work[at] * 255.0f, 0.0f, 255.0f);
            out[at * 4 + 3] = (uint8_t)clampf(mask[at] * 255.0f, 0.0f, 255.0f);
        }
done:
    free(d); free(work); free(soft); free(tmp);
    return out;
}

/* The map by the rules, or NULL: *why 0 = no glass found, -1 = no memory. */
static uint8_t *make_map(const picture *day, const picture *night, int *why)
{
    int w = day->w, h = day->h;
    size_t n = (size_t)w * h, i, nok = 0;
    float *d = malloc(n * sizeof(float)), *nl = malloc(n * sizeof(float)), *mask = malloc(n * sizeof(float)), *tmp = malloc(n * sizeof(float)),
          *work = malloc(n * sizeof(float)), *sorted = malloc(n * sizeof(float));
    uint8_t *pick = malloc(n), *out = NULL;
    sum_at *order = malloc(n * sizeof(sum_at));
    float ratio, spread, share = 0;
    *why = -1;
    if (!d || !nl || !mask || !tmp || !work || !sorted || !pick || !order) goto done;
    *why = 0;
    luminance(day, d); luminance(night, nl);
    /* glass_mask: lit at night beyond what the wall's darkening explains */
    for (i = 0; i < n; i++) if (d[i] > 0.08f) sorted[nok++] = nl[i] / d[i];
    if ((double)nok < (double)n * 0.1) goto done;
    qsort(sorted, nok, sizeof(float), cmp_float);
    ratio = median_sorted(sorted, nok);
    memcpy(sorted, nl, n * sizeof(float));
    qsort(sorted, n, sizeof(float), cmp_float);
    {
        double pos = 0.99 * (double)(n - 1);
        size_t lo = (size_t)pos;
        float p99 = lo + 1 < n ? sorted[lo] + (sorted[lo + 1] - sorted[lo]) * (float)(pos - (double)lo) : sorted[n - 1];
        spread = p99 - median_sorted(sorted, n);
        if (spread < 0.15f) spread = 0.15f;
    }
    for (i = 0; i < n; i++) mask[i] = clampf((nl[i] - d[i] * ratio * 1.25f - 0.04f) / (0.5f * spread), 0.0f, 1.0f);
    blur(mask, tmp, w, h, 1);
    for (i = 0; i < n; i++) mask[i] = clampf(mask[i] * 1.6f - 0.2f, 0.0f, 1.0f);
    /* spread_by_colour: unlit windows look by day like the lit ones */
    {
        size_t nsure = 0, nrest = 0;
        float glass[4][3], wall[4][3];
        int ng, nw;
        memcpy(work, mask, n * sizeof(float));
        blur(work, tmp, w, h, 2);
        for (i = 0; i < n; i++) { if (mask[i] > 0.6f) nsure++; if (work[i] < 0.02f) nrest++; }
        if (nsure >= 12 && nrest >= 12) {
            for (i = 0; i < n; i++) pick[i] = mask[i] > 0.6f;
            ng = kmeans(day, pick, 3, glass, order);
            for (i = 0; i < n; i++) pick[i] = work[i] < 0.02f;
            nw = kmeans(day, pick, 4, wall, order);
            for (i = 0; i < n; i++) {
                float dg = nearest(day->rgb + i * 3, glass, ng), dw = nearest(day->rgb + i * 3, wall, nw);
                work[i] = dg < 0.10f && dg < 0.6f * dw ? 1.0f : 0.0f;
            }
            blur(work, tmp, w, h, 1);
            for (i = 0; i < n; i++) {
                float like = 0.8f * clampf(work[i] * 1.8f - 0.5f, 0.0f, 1.0f);
                if (like > mask[i]) mask[i] = like;
            }
        }
    }
    {
        double total = 0;
        for (i = 0; i < n; i++) total += mask[i];
        share = (float)(total / (double)n);
    }
    if (share < 0.004f) goto done;
    out = finish_map(day, mask);
    if (!out) *why = -1;
done:
    free(d); free(nl); free(mask); free(tmp); free(work); free(sorted); free(pick); free(order);
    return out;
}

/* ---------- masks that came with the kit (tools/maskpack.py) ----------
 * Where the glass is, texture by texture, as corrected by hand: one value per pixel, no
 * colour of the game's in it. File: "MM2MASK1", number of entries (32 bits), then per
 * entry: length of the name (1 byte), the name, kind (0 = no glass in this texture, 1 = a
 * mask), width, height (16 bits each), length of the packed mask (32 bits), the mask as
 * pairs (how many pixels, value 0..255), rows as in the texture file. */
typedef struct { char name[80]; int kind, w, h; const uint8_t *data; uint32_t len; } mask_entry;
typedef struct { uint8_t *buf; mask_entry *e; int n; } mask_set;

static void masks_free(mask_set *m) { free(m->buf); free(m->e); memset(m, 0, sizeof(*m)); }

static int plain_name(const char *s);

static void masks_load(mask_set *m, const char *path)
{
    long len = path ? file_length(path) : -1;
    FILE *f;
    size_t at = 12;
    uint32_t count, i;
    memset(m, 0, sizeof(*m));
    if (len < 12 || len > (64L << 20)) return;
    f = fopen(path, "rb");
    if (!f) return;
    m->buf = malloc((size_t)len);
    if (!m->buf || fread(m->buf, 1, (size_t)len, f) != (size_t)len || memcmp(m->buf, "MM2MASK1", 8)) { fclose(f); masks_free(m); return; }
    fclose(f);
    count = rd32(m->buf + 8);
    if (count > 20000) { masks_free(m); return; }
    m->e = calloc(count ? count : 1, sizeof(mask_entry));
    if (!m->e) { masks_free(m); return; }
    for (i = 0; i < count; i++) {
        mask_entry *e = &m->e[m->n];
        unsigned nl;
        if (at + 1 > (size_t)len) break;
        nl = m->buf[at++];
        if (nl == 0 || nl >= sizeof(e->name) || at + nl + 9 > (size_t)len) break;
        memcpy(e->name, m->buf + at, nl); e->name[nl] = 0; at += nl;
        e->kind = m->buf[at]; e->w = (int)rd16(m->buf + at + 1); e->h = (int)rd16(m->buf + at + 3); e->len = rd32(m->buf + at + 5); at += 9;
        if (e->len > (size_t)len - at) break;
        e->data = m->buf + at; at += e->len;
        if (plain_name(e->name) && (e->kind == 0 || (e->kind == 1 && e->w >= 4 && e->h >= 4 && e->w <= 1024 && e->h <= 1024))) m->n++; /* else: left out */
    }
}

static const mask_entry *masks_find(const mask_set *m, const char *name)
{
    int i;
    for (i = 0; i < m->n; i++) if (!strcmp(m->e[i].name, name)) return &m->e[i];
    return NULL;
}

/* The packed mask as 0..1 per pixel; 0 if it does not hold exactly w*h pixels. */
static int mask_unpack(const mask_entry *e, float *out)
{
    size_t n = (size_t)e->w * e->h, at = 0;
    uint32_t i;
    if (e->len & 1) return 0;
    for (i = 0; i < e->len; i += 2) {
        unsigned run = e->data[i], k;
        float v = (float)e->data[i + 1] / 255.0f;
        if (run == 0 || run > n - at) return 0;
        for (k = 0; k < run; k++) out[at++] = v;
    }
    return at == n;
}

/* ---------- files ---------- */
static void lower_copy(char *dst, size_t n, const char *src, size_t len)
{
    size_t i;
    if (len >= n) len = n - 1;
    for (i = 0; i < len; i++) dst[i] = (char)(src[i] >= 'A' && src[i] <= 'Z' ? src[i] + 32 : src[i]);
    dst[len] = 0;
}

static int plain_name(const char *s) /* letters, digits, _, - and blanks only (six of the game's names end in a blank): it becomes a file name */
{
    if (!*s || *s == ' ') return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '-' || *s == ' ')) return 0;
    return 1;
}

static int write_pam(const char *dir, char sep, const char *name, const uint8_t *px, int w, int h)
{
    char path[600], part[600];
    FILE *f;
    int ok;
    snprintf(path, sizeof(path), "%s%c%s.pam", dir, sep, name);
    snprintf(part, sizeof(part), "%s%c%s.part", dir, sep, name);
    f = fopen(part, "wb");
    if (!f) return 0;
    ok = fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", w, h) > 0 && fwrite(px, 4, (size_t)w * h, f) == (size_t)w * h;
    ok = fclose(f) == 0 && ok;
    if (ok) { remove(path); ok = rename(part, path) == 0; } /* (rename does not replace on Windows) */
    if (!ok) remove(part);
    return ok;
}

static void note_path(char *path, size_t n, const char *dir, char sep) { snprintf(path, n, "%s%cmade.txt", dir, sep); }

static long masks_length(const char *masks_path) { long n = masks_path ? file_length(masks_path) : -1; return n < 0 ? 0 : n; }

int mapgen_fresh(const char *archive_path, const char *out_dir, char sep, const char *masks_path)
{
    char path[600];
    FILE *f;
    int version = 0;
    long size = 0, msize = -1, now = file_length(archive_path);
    note_path(path, sizeof(path), out_dir, sep);
    f = fopen(path, "r");
    if (!f) return 0;
    if (fscanf(f, "mapgen %d %ld %ld", &version, &size, &msize) != 3) version = 0;
    fclose(f);
    return version == MAPGEN_VERSION && now > 0 && size == now && msize == masks_length(masks_path);
}

int mapgen_run(const char *archive_path, const char *out_dir, char sep, const char *masks_path, mapgen_log_fn log, mapgen_result *res)
{
    archive a;
    mask_set masks;
    uint32_t i, j;
    int k;
    char path[600], line[300];
    FILE *f;
    memset(res, 0, sizeof(*res));
    masks_load(&masks, masks_path);
    note_path(path, sizeof(path), out_dir, sep);
    remove(path); /* until this run is through, what is there is not complete */
    if (!ar_open(&a, archive_path)) { if (log) log("mapgen: the texture archive could not be read"); masks_free(&masks); return 0; }
    for (i = 0; i < a.count; i++) {
        const char *ni = ar_name(&a, i);
        size_t len = strlen(ni);
        char day_name[80], name[80], other[80];
        uint8_t *dd = NULL, *nd = NULL, *map = NULL;
        uint32_t dlen = 0, nlen = 0;
        picture day = { 0, 0, NULL }, night = { 0, 0, NULL };
        int why = 0, found = 0;
        if (len < 8 + 7 + 1 || len >= sizeof(day_name)) continue;
        lower_copy(name, sizeof(name), ni, len);
        if (strncmp(name, "texture/", 8) || strcmp(name + len - 7, "_ni.tex")) continue;
        snprintf(day_name, sizeof(day_name), "%.*s.tex", (int)(len - 7), name);
        for (j = 0; j < a.count && !found; j++) {
            const char *q = ar_name(&a, j);
            size_t ql = strlen(q);
            if (ql != strlen(day_name)) continue;
            lower_copy(other, sizeof(other), q, ql);
            found = !strcmp(other, day_name);
        }
        if (!found) continue;
        j--;
        res->pairs++;
        lower_copy(name, sizeof(name), ni + 8, len - 8 - 7); /* the texture's name as the game reports it */
        if (!plain_name(name)) { res->skipped++; continue; }
        if (masks_find(&masks, name)) continue; /* corrected by hand: its mask came with the kit, below */
        dd = ar_read(&a, j, &dlen); nd = ar_read(&a, i, &nlen);
        if (dd && nd && tex_decode(dd, dlen, &day) && tex_decode(nd, nlen, &night) && day.w == night.w && day.h == night.h) {
            map = make_map(&day, &night, &why);
            if (map && write_pam(out_dir, sep, name, map, day.w, day.h)) res->made++;
            else if (!map && why == 0) res->no_glass++;
            else res->skipped++;
        } else res->skipped++;
        if (!map) { snprintf(path, sizeof(path), "%s%c%s.pam", out_dir, sep, name); remove(path); } /* one left from an earlier version */
        free(map); free(day.rgb); free(night.rgb); free(dd); free(nd);
    }
    /* the textures whose glass somebody marked by hand: with or without a night twin */
    for (k = 0; k < masks.n; k++) {
        const mask_entry *e = &masks.e[k];
        char want[100], other[100];
        uint8_t *dd = NULL, *map = NULL;
        uint32_t dlen = 0;
        picture day = { 0, 0, NULL };
        float *mask = NULL;
        int found = 0;
        if (e->kind == 0) { snprintf(path, sizeof(path), "%s%c%s.pam", out_dir, sep, e->name); remove(path); res->marked_none++; continue; }
        snprintf(want, sizeof(want), "texture/%s.tex", e->name);
        for (j = 0; j < a.count && !found; j++) {
            const char *q = ar_name(&a, j);
            size_t ql = strlen(q);
            if (ql != strlen(want)) continue;
            lower_copy(other, sizeof(other), q, ql);
            found = !strcmp(other, want);
        }
        if (found) dd = ar_read(&a, j - 1, &dlen);
        if (dd && tex_decode(dd, dlen, &day) && day.w == e->w && day.h == e->h && (mask = malloc((size_t)e->w * e->h * sizeof(float))) != NULL && mask_unpack(e, mask))
            map = finish_map(&day, mask);
        if (map && write_pam(out_dir, sep, e->name, map, day.w, day.h)) res->from_masks++;
        else { res->masks_unused++; snprintf(path, sizeof(path), "%s%c%s.pam", out_dir, sep, e->name); remove(path); }
        free(map); free(mask); free(day.rgb); free(dd);
    }
    {
        long size = a.length;
        ar_close(&a);
        note_path(path, sizeof(path), out_dir, sep);
        f = fopen(path, "w");
        if (f) { fprintf(f, "mapgen %d %ld %ld\n", MAPGEN_VERSION, size, masks_length(masks_path)); fclose(f); }
    }
    masks_free(&masks);
    snprintf(line, sizeof(line), "mapgen: %d textures with a night twin, %d maps made, %d without glass, %d skipped; by hand-made masks: %d maps, %d textures without glass, %d not usable",
             res->pairs, res->made, res->no_glass, res->skipped, res->from_masks, res->marked_none, res->masks_unused);
    if (log) log(line);
    return 1;
}

#ifdef MAPGEN_HOST
/* Test tool for the host (tests/test_static.py, tools/mapcheck.py):
 *   mapgen maps <archive> <outdir> [masks]   make the maps
 *   mapgen sums <archive>              every entry's name, size and a checksum of its content */
static void say(const char *t) { puts(t); }
int main(int argc, char **argv)
{
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "maps")) {
        mapgen_result r;
        const char *masks = argc == 5 ? argv[4] : NULL;
        int ok = mapgen_run(argv[2], argv[3], '/', masks, say, &r);
        printf("fresh afterwards: %d\n", mapgen_fresh(argv[2], argv[3], '/', masks));
        return ok ? 0 : 3;
    }
    if (argc == 3 && !strcmp(argv[1], "sums")) {
        archive a;
        uint32_t i;
        if (!ar_open(&a, argv[2])) { puts("not read"); return 3; }
        for (i = 0; i < a.count; i++) {
            uint32_t n = 0, k;
            uint8_t *d = ar_read(&a, i, &n);
            uint64_t hash = 14695981039346656037ull;
            if (!d) { printf("%s unreadable\n", ar_name(&a, i)); continue; }
            for (k = 0; k < n; k++) hash = (hash ^ d[k]) * 1099511628211ull;
            printf("%s %u %016llx\n", ar_name(&a, i), n, (unsigned long long)hash);
            free(d);
        }
        ar_close(&a);
        return 0;
    }
    puts("usage: mapgen maps <archive> <outdir> | mapgen sums <archive>");
    return 2;
}
#endif
