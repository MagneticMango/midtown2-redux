/* Part of vkr_vk.c (included there, shares its state): one frame, from the game's frame
 * description to the picture on the screen: the sun's view, the shadow casters kept, the
 * timing of the parts, and vkr_render with its passes. */

/* row-vector 4x4 product: out = a * b */
static void mul4(const float *a, const float *b, float *out)
{
    int r, c, k;
    for (r = 0; r < 4; r++)
        for (c = 0; c < 4; c++) {
            float s = 0;
            for (k = 0; k < 4; k++) s += a[r * 4 + k] * b[k * 4 + c];
            out[r * 4 + c] = s;
        }
}

/* The sun's view of the shadowed area around the camera: a square looking along the light,
 * large enough for everything within `reach` of the camera that the camera can see, moved
 * in whole texels of the shadow map so the shadows' edges do not crawl as the camera moves. */
static void sun_view(const float *view, const float *sun, float reach, float *m, float *cam)
{
    float fwd[3] = { view[2], view[6], view[10] }, len, f[3], right[3], up[3], c[3], cx, cy, cz, texel;
    float r = 0.9f * reach, back = r + 400.0f; /* 400: casters outside the area, towards the sun (tall buildings) */
    int k;
    /* the view matrix is rotation then translation (row vectors): camera = -translation * rotation transposed */
    for (k = 0; k < 3; k++) cam[k] = -(view[12] * view[k * 4] + view[13] * view[k * 4 + 1] + view[14] * view[k * 4 + 2]);
    len = sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
    for (k = 0; k < 3; k++) f[k] = len > 0 ? sun[k] / len : (k == 1 ? -1.0f : 0.0f);
    if (f[1] > 0.99f || f[1] < -0.99f) { right[0] = 1; right[1] = 0; right[2] = 0; }
    else { right[0] = f[2]; right[1] = 0; right[2] = -f[0]; } /* up (0,1,0) x f */
    len = sqrtf(right[0] * right[0] + right[1] * right[1] + right[2] * right[2]);
    for (k = 0; k < 3; k++) right[k] /= len;
    up[0] = f[1] * right[2] - f[2] * right[1]; up[1] = f[2] * right[0] - f[0] * right[2]; up[2] = f[0] * right[1] - f[1] * right[0];
    for (k = 0; k < 3; k++) c[k] = cam[k] + fwd[k] * 0.88f * reach; /* centre of the sphere around that part of the view */
    texel = 2.0f * r / (float)SHADOW_SIZE;
    cx = floorf((c[0] * right[0] + c[1] * right[1] + c[2] * right[2]) / texel) * texel;
    cy = floorf((c[0] * up[0] + c[1] * up[1] + c[2] * up[2]) / texel) * texel;
    cz = c[0] * f[0] + c[1] * f[1] + c[2] * f[2];
    memset(m, 0, 16 * sizeof(float));
    for (k = 0; k < 3; k++) { m[k * 4] = right[k] / r; m[k * 4 + 1] = up[k] / r; m[k * 4 + 2] = f[k] / (back + r); }
    m[12] = -cx / r; m[13] = -cy / r; m[14] = (back - cz) / (back + r); m[15] = 1.0f;
}

int vkr_ao_drawn(void) { return g_ao_drawn; }
int vkr_refl_drawn(void) { return g_refl_drawn; }
int vkr_shine_hidden(void) { return g_shine_hidden; }
int vkr_env_drawn(void) { return g_env_drawn; }

/* ---- shadow casters kept ----
 * The game draws only the parts of the city it takes to be in sight; a building that
 * drops out of its list stops casting its shadow although the shadow's place is still in
 * the picture. Ground and buildings never change, so every such piece the game has drawn
 * once is copied here and still drawn into the shadow map (depth only) in the frames the
 * game leaves it out. A piece is known again by its first and last vertex, its size, its
 * texture and where it stands. */
#define KEEP_VERTS 1500000u
#define KEEP_INDICES 6000000u
#define KEEP_SLOTS 262144u /* power of two */
typedef struct { uint32_t first_index, index_count, texture, flags; float world[16], centre[3], radius, alpha_ref; int plain; /* no cut-out texture, stands where its vertices say: drawn without settings of its own */ } kept;
static kept *g_kept;
/* Each slot's key (0 = empty) and the frame it was last drawn by the game in, apart from
 * the records (over 100 bytes each, 30 MB in all): looking a draw up then touches 12 bytes
 * a slot instead of a record, and the frame's walk skips what the game drew without
 * touching its record (research 76: the lookup was 5 % of the game's processor time). */
static uint64_t *g_keep_key; static unsigned long *g_keep_seen;
static uint32_t *g_keep_list; /* the slots in use, in the order they were filled: what a frame walks through */
static buffer g_keep_vb, g_keep_ib;
static uint32_t g_keep_v, g_keep_i, g_keep_n;
static unsigned long g_keep_frame;
static int g_keep_off, g_keep_drawn;
static uint32_t g_keep_city;

void vkr_keep_info(int *pieces, int *verts, int *drawn) { *pieces = (int)g_keep_n; *verts = (int)g_keep_v; *drawn = g_keep_drawn; }

static int casts(const vkr_draw *d)
{
    if (!d->index_count || (d->flags & (VKR_BLEND_ADD | VKR_NO_ZTEST | VKR_NO_ZWRITE | VKR_LINES))) return 0;
    return d->kind != VKR_KIND_SKY && d->kind != VKR_KIND_SHADOW && d->kind != VKR_KIND_GLOW && d->kind != VKR_KIND_EFFECT;
}

static void keep_casters(const vkr_frame *f, uint32_t pass)
{
    uint32_t i, k;
    if (g_keep_off) return;
    if (!g_kept) {
        g_kept = calloc(KEEP_SLOTS, sizeof(kept));
        g_keep_list = calloc(KEEP_SLOTS / 2, sizeof(uint32_t));
        g_keep_key = calloc(KEEP_SLOTS, sizeof(uint64_t)); g_keep_seen = calloc(KEEP_SLOTS, sizeof(unsigned long));
        if (!g_kept || !g_keep_list || !g_keep_key || !g_keep_seen || !make_buffer(&g_keep_vb, (VkDeviceSize)KEEP_VERTS * sizeof(vkr_vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
            !make_buffer(&g_keep_ib, (VkDeviceSize)KEEP_INDICES * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) { g_keep_off = 1; return; }
    }
    if (f->city != g_keep_city) { /* another city: nothing of the old one casts here */
        g_keep_city = f->city;
        memset(g_kept, 0, KEEP_SLOTS * sizeof(kept));
        memset(g_keep_key, 0, KEEP_SLOTS * sizeof(uint64_t)); memset(g_keep_seen, 0, KEEP_SLOTS * sizeof(unsigned long));
        g_keep_v = g_keep_i = g_keep_n = 0;
    }
    g_keep_frame++;
    for (i = 0; i < f->ndraws; i++) {
        const vkr_draw *d = &f->draws[i];
        const vkr_vertex *a, *b;
        uint64_t key;
        uint32_t words[12], s, lo = 0xFFFFFFFFu, hi = 0, nv, slot_of_e = 0;
        kept *e = NULL;
        if (d->pass != pass || !casts(d) || (d->kind != VKR_KIND_WORLD && d->kind != VKR_KIND_STATIC)) continue;
        if (d->first_index + d->index_count > f->nindices) continue;
        a = &f->verts[f->indices[d->first_index]]; b = &f->verts[f->indices[d->first_index + d->index_count - 1]];
        memcpy(words, a->pos, 12); memcpy(words + 3, b->pos, 12); memcpy(words + 6, &d->world[12], 12);
        words[9] = d->index_count; words[10] = d->texture; words[11] = d->flags & (VKR_ALPHATEST | VKR_TEXTURED);
        key = keyhash12(words); /* (keyhash.h; never 0) */
        for (s = (uint32_t)key & (KEEP_SLOTS - 1), k = 0; k < 64; k++, s = (s + 1) & (KEEP_SLOTS - 1)) {
            if (g_keep_key[s] == key) { g_keep_seen[s] = g_keep_frame; break; }
            if (!g_keep_key[s]) { e = &g_kept[s]; break; }
        }
        if (!e) continue;
        slot_of_e = s;
        for (k = 0; k < d->index_count; k++) { uint32_t x = f->indices[d->first_index + k]; if (x < lo) lo = x; if (x > hi) hi = x; }
        nv = hi - lo + 1;
        if (hi >= f->nverts || g_keep_n >= KEEP_SLOTS / 2 || g_keep_v + nv > KEEP_VERTS || g_keep_i + d->index_count > KEEP_INDICES) continue; /* full: what is kept stays */
        {
            vkr_vertex *vd = (vkr_vertex *)g_keep_vb.map + g_keep_v;
            uint32_t *id = (uint32_t *)g_keep_ib.map + g_keep_i;
            float mn[3] = { 1e30f, 1e30f, 1e30f }, mx[3] = { -1e30f, -1e30f, -1e30f }, c[3];
            const float *w = d->world;
            int j;
            memcpy(vd, &f->verts[lo], (size_t)nv * sizeof(vkr_vertex));
            for (k = 0; k < d->index_count; k++) id[k] = f->indices[d->first_index + k] - lo + g_keep_v;
            for (k = 0; k < nv; k++) for (j = 0; j < 3; j++) { float x = f->verts[lo + k].pos[j]; if (x < mn[j]) mn[j] = x; if (x > mx[j]) mx[j] = x; }
            for (j = 0; j < 3; j++) c[j] = 0.5f * (mn[j] + mx[j]);
            for (j = 0; j < 3; j++) e->centre[j] = w[j] * c[0] + w[4 + j] * c[1] + w[8 + j] * c[2] + w[12 + j];
            e->radius = 0.5f * sqrtf((mx[0] - mn[0]) * (mx[0] - mn[0]) + (mx[1] - mn[1]) * (mx[1] - mn[1]) + (mx[2] - mn[2]) * (mx[2] - mn[2]));
            g_keep_key[s] = key; e->first_index = g_keep_i; e->index_count = d->index_count; e->texture = d->texture; e->flags = d->flags; e->alpha_ref = d->alpha_ref;
            memcpy(e->world, d->world, 64);
            if (d->flags & VKR_PLANT) { e->world[3] = d->plant_foot; e->world[7] = d->plant_height; } /* (kept for the shadow map's shader only: as push_world lays it out) */
            {
                static const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
                e->plain = !(d->flags & (VKR_ALPHATEST | VKR_PLANT)) && !memcmp(d->world, ident, 64);
            }
            g_keep_seen[s] = g_keep_frame;
            g_keep_list[g_keep_n] = slot_of_e;
            g_keep_v += nv; g_keep_i += d->index_count; g_keep_n++;
        }
    }
}

void vkr_shadow_info(int *on, int *view, int *casters) { *on = g_shadow_info[0]; *view = g_shadow_info[1]; *casters = g_shadow_info[2]; }

/* Where the renderer's own time goes in a frame (research 74): microseconds summed per
 * part over the frames since the last line. */
/* The probe's six views: across, up and along each */
static const float g_env_right[6][3] = { { 0, 0, 1 }, { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 } };
static const float g_env_up[6][3] = { { 0, 1, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 0, 0, 1 }, { 0, 1, 0 }, { 0, 1, 0 } };
static const float g_env_fwd[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
static int g_cull = 1; /* [vkr] Cull=0: the shadow map and the probe get every draw, as before research 74 */
void vkr_cull(int on) { g_cull = on; }
static unsigned long g_tculled[2];
static unsigned long g_tbinds[4];
/* A draw's block of values is sent only when it differs from the last one sent (research 77:
 * in a race that sees the whole city 4,550 of 8,000 draws of the main pass repeat the block
 * before; under Wine every call crosses into the system, and the AMD driver writes the block
 * out again at each draw it follows). The values stay with the command buffer across
 * pipeline and texture binds of the same layout. Anything else that pushes (the 2D layer's
 * band) makes this forget the last block: g_last_valid = 0. [vkr] PushRepeats=1 sends every
 * block, as before. Counted per pass: shadow (kept casters too), probe, main. */
static unsigned long g_trepeat[3]; static draw_push g_last_push; static int g_last_valid;
static int g_push_repeats;
void vkr_push_repeats(int on) { g_push_repeats = on; }
static void push_draw(VkCommandBuffer cmd, const draw_push *p, int which)
{
    if (!g_push_repeats && g_last_valid && !memcmp(p, &g_last_push, sizeof(*p))) { g_trepeat[which]++; return; }
    vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(*p), p);
    g_last_push = *p; g_last_valid = 1;
} /* main pass: changes of lights, depth layer, pipeline, texture */ /* draws left out of the shadow map and of the probe */

enum { T_WAIT, T_PREP, T_SHADOW, T_KEEP, T_ENV, T_MAIN, T_AFTER, T_SUBMIT, T_PRESENT, T_N };
static double g_tpart[T_N], g_tfreq; static unsigned g_tframes; static LARGE_INTEGER g_tlast;
static unsigned long g_tcalls[3]; /* draws recorded in the shadow, probe and main passes */
static void tmark(int part)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (part >= 0) g_tpart[part] += (double)(now.QuadPart - g_tlast.QuadPart) * 1e6 / g_tfreq;
    g_tlast = now;
}
static void tlog(void)
{
    if (++g_tframes < 600) return;
    LOG("vkr: renderer time per frame, ms: waiting for the card %.2f, preparing %.2f, shadow pass %.2f (%lu draws; of the time %.2f for keeping casters), probe %.2f (%lu draws), main pass %.2f (%lu draws), passes after %.2f, submit %.2f, present %.2f",
        g_tpart[T_WAIT] / 1000.0 / g_tframes, g_tpart[T_PREP] / 1000.0 / g_tframes, (g_tpart[T_SHADOW] + g_tpart[T_KEEP]) / 1000.0 / g_tframes, g_tcalls[0] / g_tframes, g_tpart[T_KEEP] / 1000.0 / g_tframes,
        g_tpart[T_ENV] / 1000.0 / g_tframes, g_tcalls[1] / g_tframes, g_tpart[T_MAIN] / 1000.0 / g_tframes, g_tcalls[2] / g_tframes,
        g_tpart[T_AFTER] / 1000.0 / g_tframes, g_tpart[T_SUBMIT] / 1000.0 / g_tframes, g_tpart[T_PRESENT] / 1000.0 / g_tframes);
    LOG("vkr: renderer counts per frame: left out of the shadow map %lu, of the probe %lu; main pass changes of lights %lu, depth layer %lu, pipeline %lu, texture %lu; blocks not sent again (the same as the one before): shadow %lu, probe %lu, main %lu",
        g_tculled[0] / g_tframes, g_tculled[1] / g_tframes, g_tbinds[0] / g_tframes, g_tbinds[1] / g_tframes, g_tbinds[2] / g_tframes, g_tbinds[3] / g_tframes,
        g_trepeat[0] / g_tframes, g_trepeat[1] / g_tframes, g_trepeat[2] / g_tframes);
    memset(g_tpart, 0, sizeof(g_tpart)); memset(g_tcalls, 0, sizeof(g_tcalls)); memset(g_tculled, 0, sizeof(g_tculled)); memset(g_tbinds, 0, sizeof(g_tbinds)); memset(g_trepeat, 0, sizeof(g_trepeat)); g_tframes = 0;
}

int vkr_render(const vkr_frame *f, int width, int height)
{
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    VkClearValue clear[3] = { { .color = { { 0, 0, 0, 1 } } }, { .depthStencil = { 1.0f, 0 } }, { .color = { { 0, 0, 0, 1 } } } };
    VkRenderPassBeginInfo rb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_pass, .clearValueCount = g_samples != VK_SAMPLE_COUNT_1_BIT ? 3 : 2, .pClearValues = clear };
    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitDstStageMask = &wait_stage, .commandBufferCount = 1, .signalSemaphoreCount = 1 };
    VkPresentInfoKHR pi = { .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .swapchainCount = 1 };
    VkViewport vp;
    VkRect2D sc;
    VkDeviceSize zero = 0;
    VkCommandBuffer cmd;
    VkResult r;
    frame_ubo ubo;
    uint32_t image, i, offs[2] = { 0, VKR_MAX_PASSES * UBO_STRIDE }, nsets = f->nlightsets < VKR_MAX_LIGHTSETS ? f->nlightsets : VKR_MAX_LIGHTSETS, cur_set = 0xFFFFFFFFu;
    int slot, test_fail = 0, last_pipe = -1, overlay_runs = 0, modern, shadows, fogged = 0, env_on = 0;
    frame_ubo main_ubo;
    uint32_t nlocal;
    uint32_t shadow_pass = 0;
    float other_rect[4] = { 0, 0, 0, 0 };
    VkPipeline *pipes;
    uint32_t last_layer = 0xFFFFFFFFu;
    uint32_t npasses = f->npasses < VKR_MAX_PASSES ? f->npasses : VKR_MAX_PASSES, cur_pass = 0xFFFFFFFFu;
    VkDescriptorSet last_set = VK_NULL_HANDLE;
    g_serial++;
    if (!g_started || width <= 0 || height <= 0) return 0;
    {
        uint32_t rw = f->render_w > 0 && f->render_h > 0 ? (uint32_t)f->render_w : (uint32_t)width, rh = f->render_w > 0 && f->render_h > 0 ? (uint32_t)f->render_h : (uint32_t)height;
        int changed = rw != g_want_w || rh != g_want_h;
        g_want_w = rw; g_want_h = rh;
        if (!g_swap || changed || g_swap_extent.width != (uint32_t)width || g_swap_extent.height != (uint32_t)height)
            if (!make_swapchain((uint32_t)width, (uint32_t)height)) return 0;
    }
    modern = f->modern && g_hdr_pass && g_hdr_fb;
    pipes = modern ? g_pipes_modern : g_pipes;
    shadows = modern && f->shadow_strength > 0.0f && f->shadow_distance > 1.0f && npasses > 0;
    if (modern && npasses > 0) { /* the road view: the camera that most of the frame is drawn with */
        uint32_t count[VKR_MAX_PASSES] = { 0 }, best = 0, ground = 0;
        for (i = 0; i < f->ndraws; i++) if (f->draws[i].pass < npasses) count[f->draws[i].pass]++;
        /* (not the map: a camera looking straight down, which with the large map can have more draws than the road view) */
        for (i = 0; i < npasses; i++) if (count[i] > best && fabsf(f->passes[i].view[6]) < 0.95f) { best = count[i]; shadow_pass = i; }
        if (!best) for (i = 0; i < npasses; i++) if (count[i] > best) { best = count[i]; shadow_pass = i; }
        for (i = 0; i < f->ndraws; i++) {
            const vkr_draw *d = &f->draws[i];
            if (d->pass != shadow_pass) continue;
            if (d->kind == VKR_KIND_WORLD || d->kind == VKR_KIND_STATIC) ground++;
            if (d->kind == VKR_KIND_SKY && g_env_fb && modern && f->reflections > 0.0f) env_on = 1; /* the game's sky is known and reflections are wanted: the probe is drawn */
            if (d->flags & VKR_FOG) fogged = 1;
        }
        if (!ground) shadows = 0; /* nothing says what is ground: module scene is off */
        for (i = 0; i < npasses; i++) { /* another view on part of the picture (the map): no ambient occlusion there */
            const vkr_pass *p = &f->passes[i];
            if (i != shadow_pass && count[i] && (p->w < 0.99f || p->h < 0.99f)) { other_rect[0] = p->x; other_rect[1] = p->y; other_rect[2] = p->w; other_rect[3] = p->h; break; }
        }
    }
    g_shadow_info[0] = shadows; g_shadow_info[1] = (int)shadow_pass; g_shadow_info[2] = 0;
    g_ao_drawn = 0; g_refl_drawn = 0; g_shine_hidden = 0; g_env_drawn = 0;
    memset(&main_ubo, 0, sizeof(main_ubo));
    slot = g_slot;
    if (!g_tfreq) { LARGE_INTEGER q; QueryPerformanceFrequency(&q); g_tfreq = (double)q.QuadPart; }
    tmark(-1);
    /* The frame that used this slot before must be through. Not for ever: a graphics card
     * that does not answer must not stop the game for good. */
    if (vkWaitForFences(g_dev, 1, &g_fence[slot], VK_TRUE, 2000000000ull) != VK_SUCCESS) {
        static int said;
        if (said < 5) { said++; LOG("vkr: the graphics card has not finished a frame after 2 s: this one is left out"); }
        return 0;
    }
    tmark(T_WAIT);
    g_last_valid = 0;
    collect_garbage(slot);
    for (i = 0; i < (uint32_t)g_ngarbage[WAITING]; i++) retire(slot, &g_garbage[WAITING][i]);
    g_ngarbage[WAITING] = 0;
    /* (before the picture to draw into is taken and the fence reset: a frame given up here leaves nothing behind.
     * Until research 63 this came after both, and the next frame in this slot waited for a fence nobody would signal.) */
    if (g_test_invalid == 1) { /* a descriptor write of no descriptors: does nothing, and is not allowed */
        VkDescriptorImageInfo ii = { g_env_sampler, g_tex[0].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        VkWriteDescriptorSet wr = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_set0_env[slot], .dstBinding = 6, .descriptorCount = 0,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii };
        g_test_invalid = 2;
        vkUpdateDescriptorSets(g_dev, 1, &wr, 0, NULL);
        LOG("vkr: TEST: one invalid call made on purpose (a descriptor write of no descriptors)");
    }
    if (g_test_fail && ++g_test_frames % (unsigned)g_test_fail == 0) test_fail = 1 + (int)(g_test_frames / (unsigned)g_test_fail) % 2;
    if (test_fail == 1) LOG("vkr: TEST: frame %u: no room for the vertices, on purpose", g_test_frames);
    if (test_fail == 1 || !fit_buffer(&g_vb[slot], (VkDeviceSize)f->nverts * sizeof(vkr_vertex) + 64, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !fit_buffer(&g_ib[slot], (VkDeviceSize)f->nindices * 4 + 64, VK_BUFFER_USAGE_INDEX_BUFFER_BIT)) return 0;
    r = vkAcquireNextImageKHR(g_dev, g_swap, UINT64_MAX, g_acquired[slot], VK_NULL_HANDLE, &image);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { make_swapchain((uint32_t)width, (uint32_t)height); return 0; }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { LOG("vkr: acquire failed: %d", (int)r); return 0; }
    if (r == VK_SUBOPTIMAL_KHR && g_said_window < 8) { g_said_window++; LOG("vkr: window image: taken, but the system says the images no longer fit the window well (suboptimal)"); }
    vkResetFences(g_dev, 1, &g_fence[slot]);

    memcpy(g_vb[slot].map, f->verts, (size_t)f->nverts * sizeof(vkr_vertex));
    memcpy(g_ib[slot].map, f->indices, (size_t)f->nindices * 4);
    memset(&ubo, 0, sizeof(ubo));
    for (i = 0; i < nsets; i++) {
        const vkr_lightset *ls = &f->lightsets[i];
        light_ubo lu;
        int k, n = ls->nlights < 4 ? ls->nlights : 4;
        memset(&lu, 0, sizeof(lu));
        memcpy(lu.ambient, ls->ambient, 12);
        lu.ambient[3] = (float)n;
        for (k = 0; k < n; k++) { memcpy(lu.ldir[k], ls->lights[k].dir, 12); memcpy(lu.lcol[k], ls->lights[k].color, 12); }
        memcpy((uint8_t *)g_ub[slot].map + (VKR_MAX_PASSES + i) * UBO_STRIDE, &lu, sizeof(lu));
    }
    if (!nsets) memset((uint8_t *)g_ub[slot].map + VKR_MAX_PASSES * UBO_STRIDE, 0, sizeof(light_ubo));
    nlocal = modern && f->local_strength > 0.0f && f->local_lights ? (f->nlocal_lights < VKR_MAX_LOCAL_LIGHTS ? f->nlocal_lights : VKR_MAX_LOCAL_LIGHTS) : 0;
    {
        local_ubo *lo = (local_ubo *)((uint8_t *)g_ub[slot].map + LOCAL_OFFSET);
        lo->count[0] = (float)nlocal;
        for (i = 0; i < nlocal; i++) {
            const vkr_local_light *l = &f->local_lights[i];
            memcpy(lo->pos[i], l->pos, 12); lo->pos[i][3] = l->range > 0.01f ? l->range : 0.01f;
            memcpy(lo->col[i], l->color, 12); lo->col[i][3] = l->size > 0.01f ? l->size : 0.01f;
            memcpy(lo->dir[i], l->dir, 12); lo->dir[i][3] = l->cone;
            lo->ext[i][0] = l->soft; lo->ext[i][1] = l->edge; lo->ext[i][2] = lo->ext[i][3] = 0.0f;
        }
    }
    g_local_drawn = (int)nlocal;
    for (i = 0; i < npasses; i++) {
        const vkr_pass *p = &f->passes[i];
        mul4(p->view, p->proj, ubo.viewproj);
        memcpy(ubo.fogcolor, p->fog_color, 12);
        ubo.fogrange[0] = p->fog_start; ubo.fogrange[1] = p->fog_end > p->fog_start ? p->fog_end : p->fog_start + 1.0f;
        ubo.fogrange[2] = f->glow_gain > 0.0f ? f->glow_gain : 1.0f; ubo.fogrange[3] = f->exposure > 0.0f ? f->exposure : 1.0f;
        ubo.proj[0] = p->proj[0]; ubo.proj[1] = p->proj[5]; ubo.proj[2] = p->proj[10]; ubo.proj[3] = p->proj[14];
        ubo.ao[0] = f->ao_radius; ubo.ao[1] = modern && g_ao_fb && f->ao_strength > 0.0f ? (f->ao_show ? 2.0f : f->ao_strength < 1.0f ? f->ao_strength : 1.0f) : 0.0f;
        ubo.ao[2] = f->ao_distance > 1.0f ? f->ao_distance : 1.0f; ubo.ao[3] = (float)fogged;
        memcpy(ubo.rect, other_rect, sizeof(other_rect));
        ubo.test[0] = g_test_nan ? 1.0f : 0.0f;
        ubo.misc[0] = f->wetness; ubo.misc[2] = f->time; ubo.misc[3] = env_on > 0 ? 1.0f : 0.0f;
        {   /* where the camera is and how it is turned (the view matrix is a turn, then a shift) */
            int k;
            for (k = 0; k < 3; k++) {
                ubo.cam[k] = -(p->view[12] * p->view[k * 4] + p->view[13] * p->view[k * 4 + 1] + p->view[14] * p->view[k * 4 + 2]);
                ubo.viewrot[k * 4] = p->view[k * 4]; ubo.viewrot[k * 4 + 1] = p->view[k * 4 + 1]; ubo.viewrot[k * 4 + 2] = p->view[k * 4 + 2]; ubo.viewrot[k * 4 + 3] = 0.0f;
            }
        }
        ubo.local[0] = i == shadow_pass ? (float)nlocal : 0.0f; ubo.local[1] = f->local_strength;
        ubo.local[2] = i == shadow_pass && f->wetness > 0.0f ? f->rain_rings : 0.0f;
        ubo.relief[0] = i == shadow_pass && modern && f->detail > 0.0f ? f->relief : 0.0f;
        ubo.relief[1] = i == shadow_pass && modern ? f->ground_detail : 0.0f;
        ubo.ground[0] = i == shadow_pass && modern ? f->joints : 0.0f; ubo.ground[1] = i == shadow_pass && modern ? f->tyre_wear : 0.0f;
        ubo.ground[2] = modern ? f->puddles : 0.0f; ubo.ground[3] = i == shadow_pass && modern ? f->grass_depth : 0.0f;
        ubo.plants[0] = modern ? f->wind : 0.0f; ubo.plants[1] = i == shadow_pass && modern ? f->plant_detail : 0.0f; /* the wind in every view: a shadow sways with its tree */
        ubo.plants[2] = f->time; ubo.plants[3] = 0.0f;
        ubo.local[3] = i == shadow_pass && modern ? f->detail : 0.0f; /* another view (the map): no lamps */
        ubo.vp[0] = p->x; ubo.vp[1] = p->y; ubo.vp[2] = p->w > 0.0f ? p->w : 1.0f; ubo.vp[3] = p->h > 0.0f ? p->h : 1.0f; /* where on the picture this view is */
        if (i != shadow_pass) ubo.misc[0] = 0.0f; /* another view (the map): no wet ground, nothing mirrored */
        ubo.misc[1] = i == shadow_pass && modern && g_refl_fb && f->reflections > 0.0f ? (f->refl_show == 2 ? 3.0f : f->refl_show ? 2.0f : f->reflections < 1.0f ? f->reflections : 1.0f) : 0.0f;
        if (shadows && i == shadow_pass) { /* other views (the map) get no sun shadows */
            sun_view(p->view, f->sun_dir, f->shadow_distance, ubo.light, ubo.cam);
            memcpy(ubo.sun, f->sun_dir, 12);
            ubo.sun[3] = f->shadow_strength < 1.0f ? f->shadow_strength : 1.0f;
            ubo.cam[3] = f->shadow_distance;
        } else {
            ubo.sun[3] = 0.0f;
        }
        memcpy((uint8_t *)g_ub[slot].map + i * UBO_STRIDE, &ubo, sizeof(ubo));
        if (i == shadow_pass) main_ubo = ubo;
    }
    if (env_on > 0) {
        /* The six views of the sky map, from where the camera is: +x, -x, +y, -y, +z, -z. Each
         * is a quarter turn wide; the shaders that read the map use the same six frames. */
        const float (*right)[3] = g_env_right, (*up)[3] = g_env_up, (*fwd)[3] = g_env_fwd;
        int face, k;
        for (face = 0; face < 6; face++) {
            frame_ubo fu = main_ubo;
            float *m = fu.viewproj, cr = 0, cu = 0, cf = 0;
            for (k = 0; k < 3; k++) {
                m[k * 4] = right[face][k]; m[k * 4 + 1] = up[face][k]; m[k * 4 + 2] = ENV_A * fwd[face][k]; m[k * 4 + 3] = fwd[face][k];
                cr += main_ubo.cam[k] * right[face][k]; cu += main_ubo.cam[k] * up[face][k]; cf += main_ubo.cam[k] * fwd[face][k];
            }
            m[12] = -cr; m[13] = -cu; m[14] = -ENV_A * cf - ENV_A * ENV_NEAR; m[15] = -cf;
            {   /* the game's fog distances are in the units of its own projection's w: use the same scale */
                const float *g = main_ubo.viewproj;
                float scale = sqrtf(g[3] * g[3] + g[7] * g[7] + g[11] * g[11]);
                if (scale > 1e-6f) for (k = 0; k < 16; k++) m[k] *= scale;
            }
            fu.sun[3] = 0.0f; fu.misc[1] = 0.0f; fu.misc[3] = 0.0f; /* the sky itself: no shadows, nothing mirrored */
            memcpy((uint8_t *)g_ub[slot].map + (VKR_MAX_PASSES + VKR_MAX_LIGHTSETS + face) * UBO_STRIDE, &fu, sizeof(fu));
        }
    }

    cmd = g_cmd[slot];
    vkResetCommandBuffer(cmd, 0);
    vkBeginCommandBuffer(cmd, &bi);
    flush_uploads(cmd, slot);
    if (f->overlay && f->overlay_nruns > 0 && fit_overlay(f->overlay_w, f->overlay_h) &&
        fit_buffer(&g_ov_stage[slot], (VkDeviceSize)f->overlay_w * f->overlay_h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) {
        VkBufferImageCopy regions[32];
        VkImageMemoryBarrier bar = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = g_ov_img, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        int nruns = f->overlay_nruns > 32 ? 32 : f->overlay_nruns;
        size_t row = (size_t)f->overlay_w * 4;
        for (i = 0; i < (uint32_t)nruns; i++) {
            int y0 = f->overlay_runs[i].y0, y1 = f->overlay_runs[i].y1;
            memcpy((uint8_t *)g_ov_stage[slot].map + y0 * row, f->overlay + y0 * row, (size_t)(y1 - y0) * row);
            regions[i] = (VkBufferImageCopy){ .bufferOffset = y0 * row, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                .imageOffset = { 0, y0, 0 }, .imageExtent = { (uint32_t)f->overlay_w, (uint32_t)(y1 - y0), 1 } };
        }
        bar.oldLayout = g_ov_ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
        bar.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        bar.srcAccessMask = g_ov_ready ? VK_ACCESS_SHADER_READ_BIT : 0; bar.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd, g_ov_ready ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
        vkCmdCopyBufferToImage(cmd, g_ov_stage[slot].buf, g_ov_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)nruns, regions);
        bar.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; bar.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        bar.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; bar.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, NULL, 0, NULL, 1, &bar);
        g_ov_ready = 1;
        overlay_runs = nruns;
    }
    if (modern) {
        /* The shadow map: everything solid of the road view, seen from the sun. Drawn (or at
         * least cleared) in every modern frame, so the map is always in a readable state. */
        VkClearValue cleared = { .depthStencil = { 1.0f, 0 } };
        VkRenderPassBeginInfo sb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_shadow_pass, .framebuffer = g_shadow_fb,
            .renderArea = { { 0, 0 }, { SHADOW_SIZE, SHADOW_SIZE } }, .clearValueCount = 1, .pClearValues = &cleared };
        tmark(T_PREP);
        vkCmdBeginRenderPass(cmd, &sb, VK_SUBPASS_CONTENTS_INLINE);
        if (shadows && (g_shadow_pipe || make_shadow_pipeline())) {
            VkDescriptorSet bound = VK_NULL_HANDLE;
            vp = (VkViewport){ 0, 0, (float)SHADOW_SIZE, (float)SHADOW_SIZE, 0.0f, 1.0f };
            sc = (VkRect2D){ { 0, 0 }, { SHADOW_SIZE, SHADOW_SIZE } };
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_shadow_pipe);
            vkCmdBindVertexBuffers(cmd, 0, 1, &g_vb[slot].buf, &zero);
            vkCmdBindIndexBuffer(cmd, g_ib[slot].buf, 0, VK_INDEX_TYPE_UINT32);
            uint32_t soffs[2] = { shadow_pass * UBO_STRIDE, VKR_MAX_PASSES * UBO_STRIDE }; /* the shadowed view's frame data */
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, soffs);
            for (i = 0; i < f->ndraws; i++) {
                const vkr_draw *d = &f->draws[i];
                const texture *t = &g_tex[(d->texture < MAX_TEXTURES && g_tex[d->texture].used) ? d->texture : 0];
                VkDescriptorSet set = t->set[((d->flags & VKR_CLAMP_U) ? 1 : 0) | ((d->flags & VKR_CLAMP_V) ? 2 : 0)];
                draw_push push;
                if (d->pass != shadow_pass || !d->index_count) continue;
                /* Not what adds light or leaves no depth. Blended draws that write depth do cast: the
                 * game draws everything with a cut-out texture that way (trees, fences, building fronts). */
                if (d->flags & (VKR_BLEND_ADD | VKR_NO_ZTEST | VKR_NO_ZWRITE | VKR_LINES)) continue;
                if (d->kind == VKR_KIND_SKY || d->kind == VKR_KIND_SHADOW || d->kind == VKR_KIND_GLOW || d->kind == VKR_KIND_EFFECT) continue;
                if (g_cull && cull_ortho(d->bound, main_ubo.light)) { g_tculled[0]++; continue; } /* outside the shadow map's square: casts nothing into it */
                if (set != bound) { vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL); bound = set; }
                memset(&push, 0, sizeof(push));
                push_world(&push, d, 1);
                push.ambient_ref[3] = d->alpha_ref;
                push.diffuse[3] = 1.0f;
                push.emissive_flags[3] = (float)(((d->flags & VKR_TEXTURED) ? 2 : 0) | ((d->flags & VKR_ALPHATEST) ? 4 : 0) | ((d->flags & VKR_BLEND_ALPHA) ? 32 : 0) | ((d->flags & VKR_PLANT) ? 4096 : 0));
                push_draw(cmd, &push, 0);
                vkCmdDrawIndexed(cmd, d->index_count, 1, d->first_index, 0, 0); g_tcalls[0]++;
                g_shadow_info[2]++;
            }
            /* and what the game drew in earlier frames and leaves out now, where its shadow can still reach the picture */
            tmark(T_SHADOW);
            if (f->keep_casters) keep_casters(f, shadow_pass);
            tmark(T_KEEP);
            g_keep_drawn = 0;
            if (f->keep_casters && g_kept && !g_keep_off && g_keep_n) {
                float reach = f->shadow_distance + 150.0f;
                uint32_t s;
                int plain, plain_unset = 1;
                vkCmdBindVertexBuffers(cmd, 0, 1, &g_keep_vb.buf, &zero);
                vkCmdBindIndexBuffer(cmd, g_keep_ib.buf, 0, VK_INDEX_TYPE_UINT32);
                for (plain = 1; plain >= 0; plain--) /* first all plain pieces under one setting, then the others each with its own */
                for (s = 0; s < g_keep_n; s++) {
                    const kept *e;
                    if (!g_keep_key[g_keep_list[s]] || g_keep_seen[g_keep_list[s]] == g_keep_frame) continue; /* (the dense arrays: the record is not touched) */
                    e = &g_kept[g_keep_list[s]];
                    const texture *t;
                    VkDescriptorSet set;
                    draw_push push;
                    float dx, dy, dz, within;
                    if (e->plain != plain) continue;
                    dx = e->centre[0] - main_ubo.cam[0]; dy = e->centre[1] - main_ubo.cam[1]; dz = e->centre[2] - main_ubo.cam[2]; within = reach + e->radius;
                    if (dx * dx + dy * dy + dz * dz > within * within) continue;
                    if (g_cull) { float sph[4] = { e->centre[0], e->centre[1], e->centre[2], e->radius * 1.8f }; /* (radius in the piece's own units: the city's are not scaled; 1.8 for the rest) */
                        if (cull_ortho(sph, main_ubo.light)) { g_tculled[0]++; continue; } }
                    if (!plain || !g_keep_drawn || plain_unset) {
                        t = &g_tex[(!plain && e->texture < MAX_TEXTURES && g_tex[e->texture].used) ? e->texture : 0];
                        set = t->set[plain ? 0 : ((e->flags & VKR_CLAMP_U) ? 1 : 0) | ((e->flags & VKR_CLAMP_V) ? 2 : 0)];
                        if (set != bound) { vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL); bound = set; }
                        memset(&push, 0, sizeof(push));
                        memcpy(push.world, e->world, 64);
                        push.ambient_ref[3] = e->alpha_ref;
                        push.diffuse[3] = 1.0f;
                        push.emissive_flags[3] = plain ? 0.0f : (float)(((e->flags & VKR_TEXTURED) ? 2 : 0) | ((e->flags & VKR_ALPHATEST) ? 4 : 0) | ((e->flags & VKR_BLEND_ALPHA) ? 32 : 0) | ((e->flags & VKR_PLANT) ? 4096 : 0));
                        push_draw(cmd, &push, 0);
                        plain_unset = 0;
                    }
                    vkCmdDrawIndexed(cmd, e->index_count, 1, e->first_index, 0, 0); g_tcalls[0]++;
                    g_keep_drawn++;
                }
            }
        }
        vkCmdEndRenderPass(cmd);
    }
    /* (The shadow map before the probe: the probe's pass has the shadow map bound for reading, and in the
     * very first frame it had not been written yet. Found by the validation layer, research 63.) */
    if (modern && g_env_fb && !env_on && !g_env_ready) env_on = -1; /* nothing to draw, but the image must have been written once before it is read */
    if (env_on && (g_env_pipe || make_pipeline(3, &g_env_pipe, 2))) {
        /* The probe: sky, ground and buildings into its six views; after the first time two
         * views a frame in turn (each view is then three frames old at most). */
        VkClearValue haze = { .color = { { powf(main_ubo.fogcolor[0], 2.2f), powf(main_ubo.fogcolor[1], 2.2f), powf(main_ubo.fogcolor[2], 2.2f), 0.0f } } };
        VkClearValue clears[2] = { haze, { .depthStencil = { 1.0f, 0 } } };
        int first = !g_env_ready;
        VkRenderPassBeginInfo eb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = first ? g_env_pass : g_env_pass_keep, .framebuffer = g_env_fb,
            .renderArea = { { 0, 0 }, { ENV_FACE * 3, ENV_FACE * 2 } }, .clearValueCount = 2, .pClearValues = clears };
        int face;
        g_env_ready = 1; g_env_turn++;
        tmark(T_SHADOW);
        vkCmdBeginRenderPass(cmd, &eb, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdBindVertexBuffers(cmd, 0, 1, &g_vb[slot].buf, &zero);
        vkCmdBindIndexBuffer(cmd, g_ib[slot].buf, 0, VK_INDEX_TYPE_UINT32);
        vkCmdSetDepthBias(cmd, 0.0f, 0.0f, 0.0f);
        for (face = 0; face < 6 && env_on > 0; face++) {
            uint32_t eoffs[2] = { (VKR_MAX_PASSES + VKR_MAX_LIGHTSETS + (uint32_t)face) * UBO_STRIDE, VKR_MAX_PASSES * UBO_STRIDE }, eset = 0;
            int x0 = (face % 3) * ENV_FACE, y0 = (face / 3) * ENV_FACE, city;
            vp = (VkViewport){ (float)x0, (float)y0, (float)ENV_FACE, (float)ENV_FACE, 0.0f, 1.0f };
            sc = (VkRect2D){ { x0, y0 }, { ENV_FACE, ENV_FACE } };
            if (!first && (unsigned)face / 2 != g_env_turn % 3) continue;
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            if (!first) {
                VkClearAttachment cas[2] = { { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .colorAttachment = 0, .clearValue = haze },
                                             { .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .clearValue = { .depthStencil = { 1.0f, 0 } } } };
                VkClearRect whole = { sc, 0, 1 };
                vkCmdClearAttachments(cmd, 2, cas, 1, &whole);
            }
            if (face != 2) {
                /* below the horizon, where nothing gets drawn: dark ground (up is towards larger y here) */
                VkClearAttachment ca = { .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .colorAttachment = 0,
                    .clearValue = { .color = { { haze.color.float32[0] * 0.2f + 0.05f, haze.color.float32[1] * 0.2f + 0.05f, haze.color.float32[2] * 0.2f + 0.05f, 0.0f } } } };
                VkClearRect cr = { { { x0, y0 }, { ENV_FACE, face == 3 ? ENV_FACE : ENV_FACE / 2 } }, 0, 1 };
                vkCmdClearAttachments(cmd, 1, &ca, 1, &cr);
            }
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0_env[slot], 2, eoffs);
            for (city = 0; city < 2; city++) { /* first the sky, then the ground and the buildings over it */
                VkDescriptorSet ebound = VK_NULL_HANDLE;
                if (city && !(g_env_pipe_z || make_pipeline(0, &g_env_pipe_z, 2))) break;
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, city ? g_env_pipe_z : g_env_pipe);
                for (i = 0; i < f->ndraws; i++) {
                    const vkr_draw *d = &f->draws[i];
                    const texture *t = &g_tex[(d->texture < MAX_TEXTURES && g_tex[d->texture].used) ? d->texture : 0];
                    VkDescriptorSet set = t->set[((d->flags & VKR_CLAMP_U) ? 1 : 0) | ((d->flags & VKR_CLAMP_V) ? 2 : 0)];
                    uint32_t ls = (d->flags & VKR_LIT) && d->lights < VKR_MAX_LIGHTSETS ? d->lights : 0;
                    draw_push push;
                    if (d->pass != shadow_pass || !d->index_count || (d->flags & VKR_LINES)) continue;
                    if (city ? (d->kind != VKR_KIND_WORLD && d->kind != VKR_KIND_STATIC) : d->kind != VKR_KIND_SKY) continue;
                    if (city && ((d->flags & VKR_BLEND_ADD) || ((d->flags & VKR_BLEND_ALPHA) && !(d->flags & VKR_ALPHATEST)))) continue;
                    if (city && g_cull && cull_face(d->bound, main_ubo.cam, g_env_fwd[face], g_env_right[face], g_env_up[face])) { g_tculled[1]++; continue; } /* not in this view's direction */
                    if (ls != eset) {
                        eset = ls; eoffs[1] = (VKR_MAX_PASSES + ls) * UBO_STRIDE;
                        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0_env[slot], 2, eoffs);
                        ebound = VK_NULL_HANDLE;
                    }
                    if (set != ebound) { vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL); ebound = set; }
                    memset(&push, 0, sizeof(push));
                    push_world(&push, d, 1);
                    memcpy(push.diffuse, d->diffuse, 16);
                    memcpy(push.ambient_ref, d->ambient, 12); push.ambient_ref[3] = d->alpha_ref;
                    memcpy(push.emissive_flags, d->emissive, 12);
                    push.depth[0] = 0.0f; push.depth[1] = 1.0f; push.depth[3] = (float)d->kind;
                    /* blended cut-outs are drawn solid here: only their clearly solid parts (a faint layer over a wall would cover it) */
                    if ((d->flags & VKR_BLEND_ALPHA) && push.ambient_ref[3] < 0.5f) push.ambient_ref[3] = 0.5f;
                    push.emissive_flags[3] = (float)((d->flags & (VKR_LIT | VKR_TEXTURED | VKR_ALPHATEST)) | ((d->flags & VKR_FOG) ? 8 : 0) | ((d->flags & VKR_VERTEX_DIFFUSE) ? 16 : 0) | ((d->flags & VKR_PLANT) ? 4096 : 0));
                    push_draw(cmd, &push, 1);
                    vkCmdDrawIndexed(cmd, d->index_count, 1, d->first_index, 0, 0); g_tcalls[1]++;
                }
            }
        }
        vkCmdEndRenderPass(cmd);
        g_env_drawn = env_on > 0;
    }
    rb.framebuffer = modern ? g_hdr_fb : g_low_on ? g_low_fb : g_fbs[image];
    if (!modern && g_low_on) rb.renderPass = g_pass_low;
    if (modern) { rb.renderPass = g_hdr_pass; clear[0].color.float32[3] = clear[2].color.float32[3] = 0.0f; } /* alpha there: how mirror-like, nothing to begin with */
    rb.renderArea.extent = g_extent;
    tmark(T_ENV);
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindVertexBuffers(cmd, 0, 1, &g_vb[slot].buf, &zero);
    vkCmdBindIndexBuffer(cmd, g_ib[slot].buf, 0, VK_INDEX_TYPE_UINT32);
    for (i = 0; i < f->ndraws; i++) {
        const vkr_draw *d = &f->draws[i];
        int key = pipeline_key(d->flags);
        const texture *t = &g_tex[(d->texture < MAX_TEXTURES && g_tex[d->texture].used) ? d->texture : 0];
        VkDescriptorSet set = t->set[((d->flags & VKR_CLAMP_U) ? 1 : 0) | ((d->flags & VKR_CLAMP_V) ? 2 : 0)];
        draw_push push;
        if (!d->index_count || d->pass >= npasses) continue;
        /* our reflections take the place of the game's painted-on shine */
        if (modern && f->hide_shine && g_refl_fb && f->reflections > 0.0f && d->kind == VKR_KIND_VEHICLE &&
            (d->flags & VKR_BLEND_ADD) && !(d->flags & VKR_NO_ZWRITE)) { g_shine_hidden++; continue; }
        if (d->pass != cur_pass) { /* next camera: its rectangle, its clears, its uniforms */
            const vkr_pass *p = &f->passes[d->pass];
            uint32_t na = 0;
            float W = (float)g_extent.width, H = (float)g_extent.height;
            float x0 = p->x * W, y0 = p->y * H, pw = p->w * W, ph = p->h * H;
            VkClearAttachment ca[2];
            VkClearRect cr = { .layerCount = 1 };
            if (x0 < 0) { pw += x0; x0 = 0; }
            if (y0 < 0) { ph += y0; y0 = 0; }
            if (x0 + pw > W) pw = W - x0;
            if (y0 + ph > H) ph = H - y0;
            if (pw < 1 || ph < 1) { x0 = y0 = 0; pw = W; ph = H; }
            /* negative height: y up in clip space, as the game's projection expects */
            vp = (VkViewport){ x0, y0 + ph, pw, -ph, 0.0f, 1.0f };
            sc = (VkRect2D){ { (int32_t)(x0 + 0.5f), (int32_t)(y0 + 0.5f) }, { (uint32_t)(pw + 0.5f), (uint32_t)(ph + 0.5f) } };
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            if (p->clear_color) {
                float r = p->color[0], g = p->color[1], b = p->color[2];
                if (modern) { r = powf(r, 2.2f); g = powf(g, 2.2f); b = powf(b, 2.2f); } /* that target holds linear light */
                ca[na++] = (VkClearAttachment){ .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT, .colorAttachment = 0, .clearValue = { .color = { { r, g, b, modern ? 0.0f : 1.0f } } } };
            }
            if (p->clear_depth) ca[na++] = (VkClearAttachment){ .aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .clearValue = { .depthStencil = { 1.0f, 0 } } };
            cr.rect = sc;
            if (na) vkCmdClearAttachments(cmd, na, ca, 1, &cr);
            offs[0] = d->pass * UBO_STRIDE;
            cur_pass = d->pass;
            cur_set = 0xFFFFFFFFu;
        }
        if ((d->flags & VKR_LIT) ? (d->lights != cur_set && d->lights < nsets) : cur_set == 0xFFFFFFFFu) { /* other lights (or a new pass) */
            cur_set = (d->flags & VKR_LIT) ? d->lights : 0;
            offs[1] = (VKR_MAX_PASSES + cur_set) * UBO_STRIDE;
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
            g_tbinds[0]++;
        }
        if (d->layer != last_layer) {
            /* towards the viewer: a few steps of the depth buffer plus the depth change across one pixel,
             * which is what separates two triangles of one plane at flat angles */
            vkCmdSetDepthBias(cmd, -24.0f * (float)d->layer, 0.0f, -1.0f * (float)d->layer);
            last_layer = d->layer; g_tbinds[1]++;
        }
        if (key != last_pipe) {
            if (!pipes[key] && !make_pipeline(key, &pipes[key], modern)) continue;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes[key]);
            last_pipe = key; g_tbinds[2]++;
        }
        if (set != last_set) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &set, 0, NULL);
            last_set = set; g_tbinds[3]++;
        }
        push_world(&push, d, modern);
        memcpy(push.diffuse, d->diffuse, 16);
        memcpy(push.ambient_ref, d->ambient, 12); push.ambient_ref[3] = d->alpha_ref;
        memcpy(push.emissive_flags, d->emissive, 12);
        push.depth[0] = d->depth_min; push.depth[1] = d->depth_max > d->depth_min ? d->depth_max : 1.0f; push.depth[2] = f->show_kinds ? (float)(d->kind + 1) : 0.0f; push.depth[3] = (float)d->kind;
        push.emissive_flags[3] = (float)((d->flags & (VKR_LIT | VKR_TEXTURED | VKR_ALPHATEST)) | ((d->flags & VKR_FOG) ? 8 : 0) | ((d->flags & VKR_VERTEX_DIFFUSE) ? 16 : 0) |
                                         ((d->flags & VKR_BLEND_ALPHA) ? 32 : 0) | ((d->flags & VKR_BLEND_ADD) ? 64 : 0) | (g_dual_blend ? 128 : 0) |
                                         (d->material == VKR_MAT_WATER ? 256 : 0) | (d->material == VKR_MAT_LACQUER ? 512 : 0) | (d->material == VKR_MAT_GLASS ? 1024 : 0) | (d->material == VKR_MAT_GROUND ? 2048 : 0) | (d->material == VKR_MAT_PLANT || d->material == VKR_MAT_PALM ? 4096 : 0) | (d->material == VKR_MAT_PALM ? 8192 : 0));
        if (g_test_twice != 2) push_draw(cmd, &push, 2); /* TestTwice=2: none (research 77: the ceiling) */
        if (g_test_twice == 1) vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push); /* test aid: what one call costs */
        vkCmdDrawIndexed(cmd, d->index_count, 1, d->first_index, 0, 0); g_tcalls[2]++;
    }
    if (modern) { /* the scene is complete: bring it to the window's picture */
        vkCmdEndRenderPass(cmd);
        if (g_ao_fb && (g_ao_pipe || make_cover_pipeline(2, &g_ao_pipe))) {
            /* Ambient occlusion from the scene's depth, with the road view's projection. Drawn in
             * every modern frame (the shader leaves at once when it is off) so the final pass
             * always finds the image written. */
            tmark(T_MAIN);
            VkRenderPassBeginInfo ab = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_ao_pass, .framebuffer = g_ao_fb, .renderArea = { { 0, 0 }, g_extent } };
            vkCmdBeginRenderPass(cmd, &ab, VK_SUBPASS_CONTENTS_INLINE);
            offs[0] = shadow_pass * UBO_STRIDE; offs[1] = VKR_MAX_PASSES * UBO_STRIDE;
            vp = (VkViewport){ 0, 0, (float)g_extent.width, (float)g_extent.height, 0.0f, 1.0f };
            sc = (VkRect2D){ { 0, 0 }, g_extent };
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_ao_pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            g_ao_drawn = f->ao_strength > 0.0f;
        }
        if (g_refl_fb && (g_refl_pipe || make_cover_pipeline(3, &g_refl_pipe))) {
            /* Reflections from the scene's picture and depth; like the pass above, drawn in every modern frame. */
            VkRenderPassBeginInfo fb = { .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_refl_pass, .framebuffer = g_refl_fb, .renderArea = { { 0, 0 }, g_extent } };
            vkCmdBeginRenderPass(cmd, &fb, VK_SUBPASS_CONTENTS_INLINE);
            offs[0] = shadow_pass * UBO_STRIDE; offs[1] = VKR_MAX_PASSES * UBO_STRIDE;
            vp = (VkViewport){ 0, 0, (float)g_extent.width, (float)g_extent.height, 0.0f, 1.0f };
            sc = (VkRect2D){ { 0, 0 }, g_extent };
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_refl_pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &g_hdr_set, 0, NULL);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
            g_refl_drawn = f->reflections > 0.0f;
        }
        rb.renderPass = g_low_on ? g_pass_low : g_pass;
        rb.framebuffer = g_low_on ? g_low_fb : g_fbs[image];
        vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        if (g_post_pipe || make_cover_pipeline(1, &g_post_pipe)) {
            offs[0] = shadow_pass * UBO_STRIDE; offs[1] = VKR_MAX_PASSES * UBO_STRIDE;
            vp = (VkViewport){ 0, (float)g_extent.height, (float)g_extent.width, -(float)g_extent.height, 0.0f, 1.0f };
            sc = (VkRect2D){ { 0, 0 }, g_extent };
            vkCmdSetViewport(cmd, 0, 1, &vp);
            vkCmdSetScissor(cmd, 0, 1, &sc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_post_pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &g_hdr_set, 0, NULL);
            vkCmdDraw(cmd, 3, 1, 0, 0);
        }
    }
    if (overlay_runs && (g_ov_pipe || make_cover_pipeline(0, &g_ov_pipe))) {
        offs[0] = 0; offs[1] = VKR_MAX_PASSES * UBO_STRIDE;
        vp = (VkViewport){ 0, (float)g_extent.height, (float)g_extent.width, -(float)g_extent.height, 0.0f, 1.0f };
        sc = (VkRect2D){ { 0, 0 }, g_extent };
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &g_set0[slot], 2, offs);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_ov_pipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &g_ov_set, 0, NULL);
        for (i = 0; i < (uint32_t)overlay_runs; i++) {
            float rows[4] = { (float)f->overlay_runs[i].y0 / (float)f->overlay_h, (float)f->overlay_runs[i].y1 / (float)f->overlay_h, 0, 0 };
            vkCmdPushConstants(cmd, g_layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(rows), rows);
            g_last_valid = 0; /* (another block in the same place: push_draw sends the next draw's again) */
            vkCmdDraw(cmd, 4, 1, 0, 0);
        }
    }
    vkCmdEndRenderPass(cmd);
    if (g_low_on) { /* the smaller picture, stretched over the window's image */
        VkImageMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = g_images[image], .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        VkImageBlit blit = { .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 } };
        blit.srcOffsets[1] = (VkOffset3D){ (int32_t)g_extent.width, (int32_t)g_extent.height, 1 };
        blit.dstOffsets[1] = (VkOffset3D){ (int32_t)g_swap_extent.width, (int32_t)g_swap_extent.height, 1 };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        vkCmdBlitImage(cmd, g_low, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_images[image], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; b.dstAccessMask = 0;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, NULL, 0, NULL, 1, &b);
    }
    vkEndCommandBuffer(cmd);
    tmark(T_AFTER);
    si.pWaitSemaphores = &g_acquired[slot];
    si.pCommandBuffers = &cmd;
    si.pSignalSemaphores = &g_rendered[image];
    if (test_fail == 2) { LOG("vkr: TEST: frame %u: submit refused, on purpose", g_test_frames); r = VK_ERROR_DEVICE_LOST; }
    else r = vkQueueSubmit(g_queue, 1, &si, g_fence[slot]);
    if (r != VK_SUCCESS) { LOG("vkr: submit failed: %d", (int)r); abandon_frame(slot, (uint32_t)width, (uint32_t)height); return 0; }
    pi.pWaitSemaphores = &g_rendered[image];
    pi.pSwapchains = &g_swap;
    pi.pImageIndices = &image;
    g_slot = (slot + 1) % SLOTS;
    tmark(T_SUBMIT);
    r = vkQueuePresentKHR(g_queue, &pi);
    tmark(T_PRESENT);
    tlog();
    if (r == VK_ERROR_OUT_OF_DATE_KHR) make_swapchain((uint32_t)width, (uint32_t)height);
    if (r != VK_SUCCESS && g_said_window < 8) { g_said_window++; LOG("vkr: window image: showing it returned %d%s", (int)r, r == VK_ERROR_OUT_OF_DATE_KHR ? " (out of date: made anew)" : r == VK_SUBOPTIMAL_KHR ? " (suboptimal)" : ""); }
    return 1;
}
