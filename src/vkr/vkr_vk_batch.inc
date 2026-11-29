/* Part of vkr_vk.c (included by vkr_vk_frame.inc before vkr_render, shares its state): the
 * blocks of values each pass sends with a draw, a draw of the main pass, and the city's
 * draws joined into groups (research 83). */

/* ---- the city's draws joined (research 83; [vkr] BatchCity, an enhanced option) ----
 * The game draws the city as thousands of small pieces, about two in a row in one state
 * (research 77). Pieces of the city (kind WORLD, no placement of their own) that keep
 * apart by depth are grouped by everything a draw sends (pipeline, texture, depth layer,
 * lights, the block of values); each group's indices are copied together behind the
 * frame's own (batch.h) and drawn in one call, at the place of the first such piece.
 * Groups come in the order of their first piece, the pieces of a group in the game's
 * order; see-through pieces that write depth (the game's faint layer of cloud shadows)
 * come after all solid ones, in their groups. Used in the main pass, the shadow map and
 * the probe. */
#include "batch.h"
#define BATCH_GROUPS 4096
#define BATCH_TABLE 16384
#define BATCH_COPIES 4 /* room behind the frame's indices: this many times its own count */
static int g_batch_city;
void vkr_batch_city(int on) { g_batch_city = on; }
static batch_group *g_bgroups; static int32_t *g_btable;
static batch_item *g_bitems; static uint32_t *g_bdraw, *g_bmark, g_bcap_draws, g_bstamp;
static uint32_t g_bused, g_bcap; /* indices used and available behind the frame's in this frame's index buffer */
static batch g_b;

static int batch_ready(uint32_t ndraws)
{
    if (!g_bgroups) { g_bgroups = calloc(BATCH_GROUPS, sizeof(*g_bgroups)); g_btable = calloc(BATCH_TABLE, sizeof(*g_btable)); }
    if (!g_bgroups || !g_btable) return 0;
    if (ndraws > g_bcap_draws) {
        uint32_t cap = ndraws + 4096;
        batch_item *it = realloc(g_bitems, cap * sizeof(*it));
        uint32_t *dr = it ? realloc(g_bdraw, cap * sizeof(*dr)) : NULL;
        if (it) g_bitems = it;
        if (dr) g_bdraw = dr;
        if (!it || !dr) return 0;
        {
            uint32_t *mk = realloc(g_bmark, cap * sizeof(*mk));
            if (!mk) return 0;
            memset(mk + g_bcap_draws, 0, (cap - g_bcap_draws) * sizeof(*mk));
            g_bmark = mk;
        }
        g_bcap_draws = cap;
    }
    return 1;
}

/* a piece of the city that may be joined: no placement of its own, depth tested and written */
static int city_piece(const vkr_draw *d)
{
    static const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    if (d->kind != VKR_KIND_WORLD || !d->index_count || (d->flags & (VKR_LINES | VKR_NO_ZTEST | VKR_NO_ZWRITE | VKR_BLEND_ADD | VKR_PLANT))) return 0;
    return !memcmp(d->world, ident, 64);
}

/* Starts a grouping; returns 0 when it cannot be done this frame. */
static int batch_start(const vkr_frame *f)
{
    if (!batch_ready(f->ndraws)) return 0;
    g_bstamp++;
    if (!g_bstamp) { memset(g_bmark, 0, g_bcap_draws * sizeof(*g_bmark)); g_bstamp = 1; }
    batch_begin(&g_b, g_bgroups, BATCH_GROUPS, g_bitems, g_bcap_draws, g_btable, BATCH_TABLE);
    return 1;
}
static void batch_take(const vkr_draw *d, uint32_t i, const uint32_t *key, uint32_t nkey, int which)
{
    if (batch_add(&g_b, key, nkey, d->first_index, d->index_count) < 0) { g_tunjoined[which]++; return; }
    g_bdraw[g_b.nitems - 1] = i; g_bmark[i] = g_bstamp;
}
/* Lays the groups out behind the frame's indices; 0 if there is no room (then nothing is joined). */
static int batch_place(const vkr_frame *f, int slot, int which)
{
    uint32_t used = batch_layout(&g_b, f->nindices + g_bused);
    if (g_bused + used > g_bcap) { g_bstamp++; g_tunjoined[which] += g_b.nitems; return 0; } /* (a new stamp: nothing counts as joined) */
    batch_copy(&g_b, f->indices, (uint32_t *)g_ib[slot].map + f->nindices + g_bused);
    g_bused += used;
    g_tjoined[which] += g_b.nitems; g_tgroups[which] += g_b.ngroups;
    return 1;
}
#define JOINED(i) (g_bmark[(i)] == g_bstamp)

/* What a draw of the main pass sends to the shaders */
static void main_push(draw_push *push, const vkr_frame *f, const vkr_draw *d, int modern)
{
    push_world(push, d, modern);
    memcpy(push->diffuse, d->diffuse, 16);
    memcpy(push->ambient_ref, d->ambient, 12); push->ambient_ref[3] = d->alpha_ref;
    memcpy(push->emissive_flags, d->emissive, 12);
    push->depth[0] = d->depth_min; push->depth[1] = d->depth_max > d->depth_min ? d->depth_max : 1.0f; push->depth[2] = f->show_kinds ? (float)(d->kind + 1) : 0.0f; push->depth[3] = (float)d->kind;
    push->emissive_flags[3] = (float)((d->flags & (VKR_LIT | VKR_TEXTURED | VKR_ALPHATEST)) | ((d->flags & VKR_FOG) ? 8 : 0) | ((d->flags & VKR_VERTEX_DIFFUSE) ? 16 : 0) |
                                      ((d->flags & VKR_BLEND_ALPHA) ? 32 : 0) | ((d->flags & VKR_BLEND_ADD) ? 64 : 0) | (g_dual_blend ? 128 : 0) |
                                      (d->material == VKR_MAT_WATER ? 256 : 0) | (d->material == VKR_MAT_LACQUER ? 512 : 0) | (d->material == VKR_MAT_GLASS ? 1024 : 0) | (d->material == VKR_MAT_GROUND || d->material == VKR_MAT_EARTH ? 2048 : 0) | (d->material == VKR_MAT_PLANT || d->material == VKR_MAT_PALM ? 4096 : 0) | (d->material == VKR_MAT_PALM ? 8192 : 0) |
                                      (d->material == VKR_MAT_METAL ? 16384 : 0) | (d->material == VKR_MAT_PAINTED ? 32768 : 0) | /* (the last two: research 89) */
                                      (d->material == VKR_MAT_EARTH ? 65536 : 0)); /* unpaved ground (research 109) */
}
/* ... of the shadow map */
static void shadow_push(draw_push *push, const vkr_draw *d)
{
    memset(push, 0, sizeof(*push));
    push_world(push, d, 1);
    push->ambient_ref[3] = d->alpha_ref;
    push->diffuse[3] = 1.0f;
    push->emissive_flags[3] = (float)(((d->flags & VKR_TEXTURED) ? 2 : 0) | ((d->flags & VKR_ALPHATEST) ? 4 : 0) | ((d->flags & VKR_BLEND_ALPHA) ? 32 : 0) | ((d->flags & VKR_PLANT) ? 4096 : 0));
}
/* ... of the probe */
static void probe_push(draw_push *push, const vkr_draw *d)
{
    memset(push, 0, sizeof(*push));
    push_world(push, d, 1);
    memcpy(push->diffuse, d->diffuse, 16);
    memcpy(push->ambient_ref, d->ambient, 12); push->ambient_ref[3] = d->alpha_ref;
    memcpy(push->emissive_flags, d->emissive, 12);
    push->depth[0] = 0.0f; push->depth[1] = 1.0f; push->depth[3] = (float)d->kind;
    /* blended cut-outs are drawn solid here: only their clearly solid parts (a faint layer over a wall would cover it) */
    if ((d->flags & VKR_BLEND_ALPHA) && push->ambient_ref[3] < 0.5f) push->ambient_ref[3] = 0.5f;
    push->emissive_flags[3] = (float)((d->flags & (VKR_LIT | VKR_TEXTURED | VKR_ALPHATEST)) | ((d->flags & VKR_FOG) ? 8 : 0) | ((d->flags & VKR_VERTEX_DIFFUSE) ? 16 : 0) | ((d->flags & VKR_PLANT) ? 4096 : 0));
}
static uint32_t tex_index(const vkr_draw *d) { return (d->texture < MAX_TEXTURES && g_tex[d->texture].used) ? d->texture : 0; }
static VkDescriptorSet tex_set(const vkr_draw *d) { return g_tex[tex_index(d)].set[((d->flags & VKR_CLAMP_U) ? 1 : 0) | ((d->flags & VKR_CLAMP_V) ? 2 : 0)]; }

/* The main pass's state while it records, and one draw of it (the game's, or a group in its place) */
typedef struct {
    VkCommandBuffer cmd; const vkr_frame *f; VkPipeline *pipes; int modern, slot, last_pipe;
    uint32_t nsets, cur_set, last_layer, offs[2]; VkDescriptorSet last_set;
} main_state;
static void main_draw(main_state *m, const vkr_draw *d, uint32_t first_index, uint32_t count)
{
    int key = pipeline_key(d->flags);
    VkDescriptorSet set = tex_set(d);
    draw_push push;
    if ((d->flags & VKR_LIT) ? (d->lights != m->cur_set && d->lights < m->nsets) : m->cur_set == 0xFFFFFFFFu) { /* other lights (or a new pass) */
        m->cur_set = (d->flags & VKR_LIT) ? d->lights : 0;
        m->offs[1] = (VKR_MAX_PASSES + m->cur_set) * UBO_STRIDE;
        vkCmdBindDescriptorSets(m->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[m->slot], 2, m->offs);
        g_tbinds[0]++;
    }
    if (d->layer != m->last_layer) {
        /* towards the viewer: a few steps of the depth buffer plus the depth change across one pixel,
         * which is what separates two triangles of one plane at flat angles */
        vkCmdSetDepthBias(m->cmd, -24.0f * (float)d->layer, 0.0f, -1.0f * (float)d->layer);
        m->last_layer = d->layer; g_tbinds[1]++;
    }
    if (key != m->last_pipe) {
        if (!m->pipes[key] && !make_pipeline(key, &m->pipes[key], m->modern)) return;
        vkCmdBindPipeline(m->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m->pipes[key]);
        m->last_pipe = key; g_tbinds[2]++;
    }
    if (set != m->last_set) {
        vkCmdBindDescriptorSets(m->cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL);
        m->last_set = set; g_tbinds[3]++;
    }
    main_push(&push, m->f, d, m->modern);
    if (g_test_twice != 2) push_draw(m->cmd, &push, 2); /* TestTwice=2: none (research 77: the ceiling) */
    if (g_test_twice == 1) vkCmdPushConstants(m->cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push); /* test aid: what one call costs */
    vkCmdDrawIndexed(m->cmd, count, 1, first_index, 0, 0); g_tcalls[2]++;
}

