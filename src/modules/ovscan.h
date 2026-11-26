/* Plain logic: reading the game's 2D layer (research 76), kept apart so that the host
 * tests can run it against the plain loops it replaces.
 *
 * Every frame the whole render surface is read to find what is not the key colour: at
 * 2560x1440 that is 3.7 million pixels, 8 % of the game's processor time in a race as
 * plain loops (the DLL is built for i686 without vector instructions). The scan and
 * the conversion of 8-bit channels use SSE2 here, which every processor with 64-bit
 * support has. Windows code keeps the stack aligned to 4 bytes only: the functions with
 * vector code realign their own (force_align_arg_pointer). */
#ifndef MM2_OVSCAN_H
#define MM2_OVSCAN_H
#include <stdint.h>
#include <emmintrin.h>

#if defined(__i386__)
#define OV_SSE2 __attribute__((target("sse2"), force_align_arg_pointer))
#else
#define OV_SSE2 __attribute__((target("sse2")))
#endif

/* Any of `n` 32-bit pixels whose colour bits (mask) differ from the key's. */
static inline OV_SSE2 int ov_any32(const uint32_t *p, int n, uint32_t key, uint32_t mask)
{
    __m128i k = _mm_set1_epi32((int)key), acc = _mm_setzero_si128();
    uint32_t tail = 0;
    int x = 0;
    for (; x + 4 <= n; x += 4) acc = _mm_or_si128(acc, _mm_xor_si128(_mm_loadu_si128((const __m128i *)(p + x)), k));
    for (; x < n; x++) tail |= p[x] ^ key;
    acc = _mm_and_si128(acc, _mm_set1_epi32((int)mask));
    return _mm_movemask_epi8(_mm_cmpeq_epi8(acc, _mm_setzero_si128())) != 0xFFFF || (tail & mask) != 0;
}

/* The same for 16-bit pixels (all bits count). */
static inline OV_SSE2 int ov_any16(const uint16_t *p, int n, uint16_t key)
{
    __m128i k = _mm_set1_epi16((short)key), acc = _mm_setzero_si128();
    uint32_t tail = 0;
    int x = 0;
    for (; x + 8 <= n; x += 8) acc = _mm_or_si128(acc, _mm_xor_si128(_mm_loadu_si128((const __m128i *)(p + x)), k));
    for (; x < n; x++) tail |= (uint32_t)(p[x] ^ key);
    return _mm_movemask_epi8(_mm_cmpeq_epi8(acc, _mm_setzero_si128())) != 0xFFFF || tail != 0;
}

/* One row of 32-bit pixels whose channels are 8 bits each (shifts sr, sg, sb) into RGBA:
 * the key colour becomes clear (0,0,0,0), everything else opaque. */
static inline OV_SSE2 void ov_convert32(const uint32_t *p, int n, uint32_t key, uint32_t mask, int sr, int sg, int sb, uint8_t *out)
{
    int x = 0;
    if (sr == 16 && sg == 8 && sb == 0) { /* X8R8G8B8, the usual one: bytes B G R X -> R G B A */
        __m128i k = _mm_set1_epi32((int)(key & mask)), m = _mm_set1_epi32((int)mask), ff = _mm_set1_epi32((int)0xFF000000u);
        __m128i lo = _mm_set1_epi32(0xFF), mid = _mm_set1_epi32(0xFF00);
        for (; x + 4 <= n; x += 4) {
            __m128i v = _mm_and_si128(_mm_loadu_si128((const __m128i *)(p + x)), m);
            __m128i is_key = _mm_cmpeq_epi32(v, k);
            __m128i r = _mm_and_si128(_mm_srli_epi32(v, 16), lo);   /* R into byte 0 */
            __m128i g = _mm_and_si128(v, mid);                      /* G stays in byte 1 */
            __m128i b = _mm_slli_epi32(_mm_and_si128(v, lo), 16);   /* B into byte 2 */
            __m128i rgba = _mm_or_si128(_mm_or_si128(r, g), _mm_or_si128(b, ff));
            _mm_storeu_si128((__m128i *)(out + 4 * x), _mm_andnot_si128(is_key, rgba));
        }
    }
    for (; x < n; x++) {
        uint32_t px = p[x] & mask;
        uint8_t *o = out + 4 * x;
        if (px == (key & mask)) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
        o[0] = (uint8_t)(px >> sr); o[1] = (uint8_t)(px >> sg); o[2] = (uint8_t)(px >> sb); o[3] = 255;
    }
}

#endif
