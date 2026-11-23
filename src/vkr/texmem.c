#include "texmem.h"
#include <stdlib.h>
#include <string.h>

static int room(texmem *m, int b)
{
    if (m->block[b].nfree < m->block[b].cap) return 1;
    {
        int n = m->block[b].cap ? m->block[b].cap * 2 : 16;
        texmem_range *q = realloc(m->block[b].free, (size_t)n * sizeof(*q));
        if (!q) return 0;
        m->block[b].free = q; m->block[b].cap = n;
    }
    return 1;
}

int texmem_add_block(texmem *m, uint64_t size, uint32_t type)
{
    int b = m->nblocks;
    if (b == TEXMEM_BLOCKS || !size) return -1;
    m->block[b].free = NULL; m->block[b].nfree = m->block[b].cap = 0;
    if (!room(m, b)) return -1;
    m->block[b].size = size; m->block[b].type = type;
    m->block[b].free[0].off = 0; m->block[b].free[0].size = size; m->block[b].nfree = 1;
    m->nblocks++;
    m->reserved += size;
    return b;
}

int texmem_take(texmem *m, uint64_t size, uint64_t align, uint32_t type_bits, texmem_piece *out)
{
    int b, i;
    if (!size) return 0;
    if (!align) align = 1;
    for (b = 0; b < m->nblocks; b++) {
        if (m->block[b].type >= 32 || !(type_bits & (1u << m->block[b].type))) continue;
        for (i = 0; i < m->block[b].nfree; i++) {
            texmem_range *f = &m->block[b].free[i];
            uint64_t off = (f->off + align - 1) / align * align, end = f->off + f->size;
            if (off > end || end - off < size) continue;
            /* the free range becomes: [what lies in front of the piece] and [what lies behind it] */
            if (off > f->off && off + size < end) { /* both remain: one range more */
                if (!room(m, b)) continue;
                f = &m->block[b].free[i];
                memmove(f + 2, f + 1, (size_t)(m->block[b].nfree - i - 1) * sizeof(*f));
                m->block[b].nfree++;
                f[1].off = off + size; f[1].size = end - (off + size);
                f[0].size = off - f[0].off;
            } else if (off > f->off) f->size = off - f->off;
            else if (off + size < end) { f->off = off + size; f->size = end - f->off; }
            else { memmove(f, f + 1, (size_t)(m->block[b].nfree - i - 1) * sizeof(*f)); m->block[b].nfree--; }
            out->block = b; out->off = off; out->size = size;
            m->in_use += size;
            return 1;
        }
    }
    return 0;
}

void texmem_give(texmem *m, const texmem_piece *p)
{
    texmem_range *f;
    int b = p->block, i, n;
    if (b < 0 || b >= m->nblocks || !p->size || p->off + p->size > m->block[b].size) return;
    if (!room(m, b)) return; /* (lost rather than wrong) */
    f = m->block[b].free; n = m->block[b].nfree;
    for (i = 0; i < n && f[i].off < p->off; i++) {}
    if ((i > 0 && f[i - 1].off + f[i - 1].size > p->off) || (i < n && p->off + p->size > f[i].off)) return; /* given back twice: ignored */
    m->in_use -= p->size;
    if (i > 0 && f[i - 1].off + f[i - 1].size == p->off) { /* grows the range in front */
        f[i - 1].size += p->size;
        if (i < n && f[i - 1].off + f[i - 1].size == f[i].off) { /* and reaches the one behind */
            f[i - 1].size += f[i].size;
            memmove(f + i, f + i + 1, (size_t)(n - i - 1) * sizeof(*f));
            m->block[b].nfree--;
        }
    } else if (i < n && p->off + p->size == f[i].off) { f[i].off = p->off; f[i].size += p->size; }
    else {
        memmove(f + i + 1, f + i, (size_t)(n - i) * sizeof(*f));
        f[i].off = p->off; f[i].size = p->size;
        m->block[b].nfree++;
    }
}
