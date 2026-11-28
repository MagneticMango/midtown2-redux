/* Part of module vkr (included by vkr.c, which holds what all parts share): a draw call of the game's turned into a draw record; what the shaders do not reproduce. */

/* ---- what the shaders do not reproduce ----
 * The renderer knows one way of drawing: texture times colour, alpha or additive blending,
 * "less or equal" depth, linear vertex fog, directional lights, material colours. Every
 * state combination outside that is logged once and counted, so a condition the game only
 * uses at night or in rain shows up in the log instead of as a subtly wrong picture. */
enum { U_BLEND = 1, U_ZFUNC = 2, U_ALPHAFUNC = 4, U_COLOROP = 8, U_ALPHAOP = 16, U_STAGE1 = 32, U_FOG = 64, U_SPECULAR = 128,
       U_LIGHTS = 256, U_VERTEXCOLOUR = 512, U_TEXGEN = 1024 };
static struct { DWORD why, v[12]; LONG n; } g_unhandled[48];
static int g_nunhandled; static LONG st_unhandled;

static int is_tex_times_colour(DWORD op, DWORD a1, DWORD a2)
{
    a1 &= D3DTA_SELECTMASK; a2 &= D3DTA_SELECTMASK;
    return op == D3DTOP_MODULATE && ((a1 == D3DTA_TEXTURE && (a2 == D3DTA_DIFFUSE || a2 == D3DTA_CURRENT)) ||
                                     (a2 == D3DTA_TEXTURE && (a1 == D3DTA_DIFFUSE || a1 == D3DTA_CURRENT)));
}

static void check_state(DWORD fvf, int textured)
{
    DWORD why = 0, v[12], i;
    int blend = s_rs[D3DRENDERSTATE_ALPHABLENDENABLE] != 0, lit = s_rs[D3DRENDERSTATE_LIGHTING] != 0, k;
    DWORD sb = s_rs[D3DRENDERSTATE_SRCBLEND], db = s_rs[D3DRENDERSTATE_DESTBLEND], tci = s_tss0[D3DTSS_TEXCOORDINDEX] & 0xFFFF0000u, lights = 0;
    if (blend && !((sb == D3DBLEND_SRCALPHA && db == D3DBLEND_INVSRCALPHA) || (sb == D3DBLEND_ONE && db == D3DBLEND_ONE))) why |= U_BLEND;
    if (s_rs[D3DRENDERSTATE_ZENABLE] && s_rs[D3DRENDERSTATE_ZFUNC] != D3DCMP_LESSEQUAL) why |= U_ZFUNC;
    if (s_rs[D3DRENDERSTATE_ALPHATESTENABLE] && s_rs[D3DRENDERSTATE_ALPHAFUNC] != D3DCMP_GREATER) why |= U_ALPHAFUNC;
    if (textured) {
        if (!is_tex_times_colour(s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_COLORARG1], s_tss0[D3DTSS_COLORARG2])) why |= U_COLOROP;
        if ((blend || s_rs[D3DRENDERSTATE_ALPHATESTENABLE]) && !is_tex_times_colour(s_tss0[D3DTSS_ALPHAOP], s_tss0[D3DTSS_ALPHAARG1], s_tss0[D3DTSS_ALPHAARG2])) why |= U_ALPHAOP;
        if (tci && tci != D3DTSS_TCI_CAMERASPACENORMAL) why |= U_TEXGEN;
        if (!tci && (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) != D3DTTFF_DISABLE) why |= U_TEXGEN;
    }
    if (s_tss1[D3DTSS_COLOROP] != D3DTOP_DISABLE) why |= U_STAGE1;
    if (s_rs[D3DRENDERSTATE_FOGENABLE] &&
        !(s_rs[D3DRENDERSTATE_FOGTABLEMODE] == D3DFOG_NONE && s_rs[D3DRENDERSTATE_FOGVERTEXMODE] == D3DFOG_LINEAR)) why |= U_FOG;
    if (s_rs[D3DRENDERSTATE_SPECULARENABLE]) why |= U_SPECULAR;
    if (lit) {
        int n = 0;
        for (i = 0; i < 8; i++) if (s_light_on[i]) { lights |= (s_light[i].dltType & 0xF) << (4 * i); n++; if (s_light[i].dltType != D3DLIGHT_DIRECTIONAL) why |= U_LIGHTS; }
        if (n > 4) why |= U_LIGHTS;
        for (i = 0; i < 8; i++) if (s_light_on[i] && (s_light[i].dcvAmbient.r != 0.0f || s_light[i].dcvAmbient.g != 0.0f || s_light[i].dcvAmbient.b != 0.0f)) why |= U_LIGHTS;
        /* handled: the diffuse colour taken from the vertex (source 1) or the material (0); ambient and emissive from the material */
        if (s_rs[D3DRENDERSTATE_COLORVERTEX] && (s_rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE] != D3DMCS_MATERIAL || s_rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE] != D3DMCS_MATERIAL ||
                                                 s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] > D3DMCS_COLOR1)) why |= U_VERTEXCOLOUR;
    }
    if (!why) return;
    st_unhandled++;
    v[0] = blend ? sb | (db << 8) : 0; v[1] = s_rs[D3DRENDERSTATE_ZFUNC]; v[2] = s_rs[D3DRENDERSTATE_ALPHAFUNC];
    v[3] = s_tss0[D3DTSS_COLOROP] | (s_tss0[D3DTSS_COLORARG1] << 8) | (s_tss0[D3DTSS_COLORARG2] << 16);
    v[4] = s_tss0[D3DTSS_ALPHAOP] | (s_tss0[D3DTSS_ALPHAARG1] << 8) | (s_tss0[D3DTSS_ALPHAARG2] << 16);
    v[5] = s_tss1[D3DTSS_COLOROP]; v[6] = s_rs[D3DRENDERSTATE_FOGTABLEMODE] | (s_rs[D3DRENDERSTATE_FOGVERTEXMODE] << 8);
    v[7] = lights; v[8] = fvf; v[9] = tci | (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF); v[10] = (DWORD)textured; v[11] = s_rs[D3DRENDERSTATE_SPECULARENABLE];
    for (k = 0; k < g_nunhandled; k++) if (g_unhandled[k].why == why && !memcmp(g_unhandled[k].v, v, sizeof(v))) { g_unhandled[k].n++; return; }
    if (g_nunhandled == 48) return;
    g_unhandled[k].why = why; memcpy(g_unhandled[k].v, v, sizeof(v)); g_unhandled[k].n = 1; g_nunhandled++;
    log_printf("vkr: STATE NOT REPRODUCED (%s%s%s%s%s%s%s%s%s%s%s): blend src %lu dest %lu, depth func %lu, alpha func %lu, colour op %lu args %lx %lx, alpha op %lu args %lx %lx, "
               "stage 1 op %lu, fog table %lu vertex %lu, light types %lx, vertex format %lx, texture coordinates %lx, textured %lu, specular %lu, draw %lu of the frame",
               (why & U_BLEND) ? "blend " : "", (why & U_ZFUNC) ? "depth-func " : "", (why & U_ALPHAFUNC) ? "alpha-func " : "", (why & U_COLOROP) ? "colour-op " : "",
               (why & U_ALPHAOP) ? "alpha-op " : "", (why & U_STAGE1) ? "second-texture " : "", (why & U_FOG) ? "fog-mode " : "", (why & U_SPECULAR) ? "specular " : "",
               (why & U_LIGHTS) ? "lights " : "", (why & U_VERTEXCOLOUR) ? "material-colour-sources " : "", (why & U_TEXGEN) ? "texture-coordinates " : "",
               sb, db, v[1], v[2], s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_COLORARG1], s_tss0[D3DTSS_COLORARG2], s_tss0[D3DTSS_ALPHAOP], s_tss0[D3DTSS_ALPHAARG1], s_tss0[D3DTSS_ALPHAARG2],
               v[5], s_rs[D3DRENDERSTATE_FOGTABLEMODE], s_rs[D3DRENDERSTATE_FOGVERTEXMODE], lights, fvf, v[9], v[10], v[11], (unsigned long)f_ndraws);
    log_printf("vkr:   colour from vertices %lu, sources diffuse %lu ambient %lu emissive %lu specular %lu; material diffuse %.2f %.2f %.2f %.2f ambient %.2f %.2f %.2f emissive %.2f %.2f %.2f; ambient light %06lx; world offset %.1f %.1f %.1f",
               s_rs[D3DRENDERSTATE_COLORVERTEX], s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE], s_rs[D3DRENDERSTATE_AMBIENTMATERIALSOURCE], s_rs[D3DRENDERSTATE_EMISSIVEMATERIALSOURCE], s_rs[D3DRENDERSTATE_SPECULARMATERIALSOURCE],
               (double)s_mat.diffuse.r, (double)s_mat.diffuse.g, (double)s_mat.diffuse.b, (double)s_mat.diffuse.a, (double)s_mat.ambient.r, (double)s_mat.ambient.g, (double)s_mat.ambient.b,
               (double)s_mat.emissive.r, (double)s_mat.emissive.g, (double)s_mat.emissive.b, s_rs[D3DRENDERSTATE_AMBIENT] & 0xFFFFFF, (double)s_world._41, (double)s_world._42, (double)s_world._43);
}

static int is_identity(const D3DMATRIX *m)
{
    static const float id[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    return !memcmp(m, id, sizeof(id));
}

/* ---- where the game's city draws come from (research 83) ----
 * [vkr] ReportSources=n: for n frames, every draw of the city (kind WORLD) is noted with
 * the memory its vertices and indices come from and a sum over their bytes; at the next
 * frame's start the notes are held against the frame before: how many draws come from
 * the same memory with the same bytes, the same memory with other bytes, memory not seen
 * before. Tells whether a piece of the city can be known again by where it comes from. */
typedef struct { const void *src, *idx; DWORD nv, ni, stride; uint32_t sum; int blend; } source_note;
#define MAX_SOURCE_NOTES 32768
static source_note *g_src_cur, *g_src_prev; static int g_src_ncur, g_src_nprev;
static int g_report_sources; /* frames left to report */
static int g_test_skip_capture; /* test aid ([vkr] TestSkipCityCapture=1): the city's draws are dropped at the start of the capture (research 83: its ceiling) */
static uint32_t bytes_sum(const BYTE *p, DWORD n, uint32_t h) { DWORD i; for (i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u; return h; }
static int note_cmp(const void *a, const void *b)
{
    const source_note *x = a, *y = b;
    if (x->src != y->src) return (ULONG_PTR)x->src < (ULONG_PTR)y->src ? -1 : 1;
    if (x->idx != y->idx) return (ULONG_PTR)x->idx < (ULONG_PTR)y->idx ? -1 : 1;
    return x->nv != y->nv ? (x->nv < y->nv ? -1 : 1) : x->ni != y->ni ? (x->ni < y->ni ? -1 : 1) : 0;
}
static void note_source(const BYTE *src, DWORD stride, DWORD nv, const WORD *idx, DWORD ni, int blend)
{
    source_note *n;
    if (!g_src_cur && !(g_src_cur = calloc(MAX_SOURCE_NOTES, sizeof(*g_src_cur)))) return;
    if (!g_src_prev && !(g_src_prev = calloc(MAX_SOURCE_NOTES, sizeof(*g_src_prev)))) return;
    if (g_src_ncur >= MAX_SOURCE_NOTES || !src) return;
    n = &g_src_cur[g_src_ncur++];
    n->src = src; n->idx = idx; n->nv = nv; n->ni = ni; n->stride = stride; n->blend = blend;
    n->sum = bytes_sum(src, nv * stride, 2166136261u);
    if (idx) n->sum = bytes_sum((const BYTE *)idx, ni * 2, n->sum);
}
static void report_sources(void)
{
    int i, same = 0, other = 0, fresh = 0, bsame = 0, bother = 0, bfresh = 0, blended = 0, ptrs = 0;
    if (!g_src_ncur) return;
    qsort(g_src_cur, (size_t)g_src_ncur, sizeof(*g_src_cur), note_cmp);
    for (i = 0; i < g_src_ncur; i++) {
        const source_note *c = &g_src_cur[i], *p = g_src_nprev ? bsearch(c, g_src_prev, (size_t)g_src_nprev, sizeof(*c), note_cmp) : NULL;
        if (!i || c->src != g_src_cur[i - 1].src) ptrs++;
        if (c->blend) blended++;
        if (!p) { if (c->blend) bfresh++; else fresh++; }
        else if (p->sum == c->sum) { if (c->blend) bsame++; else same++; }
        else { if (c->blend) bother++; else other++; }
    }
    if (g_src_nprev)
        log_printf("vkr: city sources: %d draws (%d blended) from %d places in memory; against the frame before: same place and bytes %d (blended %d), same place other bytes %d (blended %d), place not seen %d (blended %d)",
                   g_src_ncur, blended, ptrs, same, bsame, other, bother, fresh, bfresh);
    { source_note *t = g_src_prev; g_src_prev = g_src_cur; g_src_cur = t; }
    g_src_nprev = g_src_ncur; g_src_ncur = 0;
    if (--g_report_sources <= 0) g_report_sources = 0;
}

static void capture(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, DWORD fvf, DWORD stride, const BYTE *src, DWORD nverts, const WORD *idx, DWORD nidx)
{
    unsigned long long t0 = g_capture_timed ? fast_ticks() : 0;
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    DWORD off_normal = 0, off_diffuse = 0, off_uv = 0, o = 12, n = idx ? nidx : nverts, ntri, nlines, nindex, i;
    uint32_t base = f_nverts, first = f_nidx;
    vkr_draw *dr;
    vkr_vertex *out;
    int has_normal = (fvf & D3DFVF_NORMAL) != 0, has_diffuse = (fvf & D3DFVF_DIFFUSE) != 0, has_uv = (fvf & D3DFVF_TEXCOUNT_MASK) != 0;
    if (g_report_at && g_frame_no == g_report_at) {
        DWORD v[14] = { s_rs[D3DRENDERSTATE_ZENABLE], s_rs[D3DRENDERSTATE_ZWRITEENABLE], s_rs[D3DRENDERSTATE_ZFUNC], s_rs[D3DRENDERSTATE_ZBIAS],
            s_rs[D3DRENDERSTATE_ALPHABLENDENABLE], s_rs[D3DRENDERSTATE_ALPHATESTENABLE], s_rs[D3DRENDERSTATE_ALPHAFUNC], s_rs[D3DRENDERSTATE_ALPHAREF],
            s_rs[D3DRENDERSTATE_FOGENABLE], s_rs[D3DRENDERSTATE_LIGHTING], s_tss0[D3DTSS_COLOROP], s_tss0[D3DTSS_ALPHAOP],
            s_tss0[D3DTSS_MAGFILTER] | (s_tss0[D3DTSS_MINFILTER] << 4) | (s_tss0[D3DTSS_MIPFILTER] << 8), s_tex0 != NULL };
        int k;
        for (k = 0; k < g_nreport && memcmp(g_report[k].v, v, sizeof(v)); k++) {}
        if (k < 64) { if (k == g_nreport) { memcpy(g_report[k].v, v, sizeof(v)); g_report[k].n = 0; g_nreport++; } g_report[k].n++; }
    }
    if (f_new_scene) { /* first draw of a scene: drop the previous frame */
        f_nverts = f_nidx = f_ndraws = 0; f_nglows = 0; f_npasses = 0; f_nsets = 0; s_lights_changed = 1; f_new_scene = 0;
        g_nplanes = 0; g_nboxes = 0; memset(g_plane_head, 0, sizeof(g_plane_head));
        g_piece_stamp++;
        base = first = 0;
        if (g_report_sources > 0) report_sources();
    }
    if (g_report_sources > 0 || g_test_skip_capture) {
        unsigned kind, object;
        scene_current(&kind, &object);
        if (kind == VKR_KIND_WORLD) {
            if (g_report_sources > 0) note_source(src, stride, nverts, idx, nidx, s_rs[D3DRENDERSTATE_ALPHABLENDENABLE] != 0);
            if (g_test_skip_capture) { st_skipped++; return; }
        }
    }
    if (g_verify_frames > 0) verify_state(d);
    ntri = prim == D3DPT_TRIANGLELIST ? n / 3 : (prim == D3DPT_TRIANGLESTRIP || prim == D3DPT_TRIANGLEFAN) ? (n >= 3 ? n - 2 : 0) : 0;
    nlines = prim == D3DPT_LINELIST ? n / 2 : prim == D3DPT_LINESTRIP ? (n >= 2 ? n - 1 : 0) : 0; /* the game's sparks */
    nindex = ntri ? ntri * 3 : nlines * 2;
    if ((fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !nindex || !src) { /* points, pre-transformed */
        static int said;
        if (said < 6) {
            said++;
            log_printf("vkr: draw not handled: primitive type %d, vertex format %lx, %lu vertices, %lu indices", (int)prim, fvf, nverts, nidx);
            if (src && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ && nverts >= 4) { /* what is it? where, how long, what colour, drawn how */
                const float *p0 = (const float *)src, *p1 = (const float *)(src + stride), *p2 = (const float *)(src + 2 * stride), *p3 = (const float *)(src + 3 * stride);
                DWORD col = 0; float cam[3], fwd[2];
                if (fvf & D3DFVF_DIFFUSE) memcpy(&col, src + 12 + ((fvf & D3DFVF_NORMAL) ? 12 : 0) + ((fvf & D3DFVF_RESERVED1) ? 4 : 0), 4);
                telemetry_camera(cam, fwd);
                log_printf("vkr:   vertices %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f | %.2f %.2f %.2f, colour %08lx, world offset %.1f %.1f %.1f, camera %.1f %.1f %.1f",
                           (double)p0[0], (double)p0[1], (double)p0[2], (double)p1[0], (double)p1[1], (double)p1[2], (double)p2[0], (double)p2[1], (double)p2[2], (double)p3[0], (double)p3[1], (double)p3[2],
                           col, (double)s_world._41, (double)s_world._42, (double)s_world._43, (double)cam[0], (double)cam[1], (double)cam[2]);
                log_printf("vkr:   blend %lu (%lu, %lu), depth test %lu write %lu, texture %d, lighting %lu, fog %lu, after %lu draws of the frame",
                           s_rs[D3DRENDERSTATE_ALPHABLENDENABLE], s_rs[D3DRENDERSTATE_SRCBLEND], s_rs[D3DRENDERSTATE_DESTBLEND], s_rs[D3DRENDERSTATE_ZENABLE], s_rs[D3DRENDERSTATE_ZWRITEENABLE],
                           s_tex0 != NULL, s_rs[D3DRENDERSTATE_LIGHTING], s_rs[D3DRENDERSTATE_FOGENABLE], (unsigned long)f_ndraws);
            }
        }
        st_skipped++;
        return;
    }
    if (has_normal) { off_normal = o; o += 12; }
    if (fvf & D3DFVF_RESERVED1) o += 4;
    if (has_diffuse) { off_diffuse = o; o += 4; }
    if (fvf & D3DFVF_SPECULAR) o += 4;
    off_uv = o;
    if (!reserve((void **)&f_verts, &f_cap_verts, f_nverts + nverts, sizeof(*f_verts)) ||
        !reserve((void **)&f_idx, &f_cap_idx, f_nidx + nindex, sizeof(*f_idx)) ||
        !reserve((void **)&f_draws, &f_cap_draws, f_ndraws + 1, sizeof(*f_draws))) return;

    out = f_verts + f_nverts;
    for (i = 0; i < nverts; i++, src += stride, out++) {
        memcpy(out->pos, src, 12);
        /* the box around the points, for the draw's bounding sphere (cull.h) */
        lo[0] = out->pos[0] < lo[0] ? out->pos[0] : lo[0]; hi[0] = out->pos[0] > hi[0] ? out->pos[0] : hi[0];
        lo[1] = out->pos[1] < lo[1] ? out->pos[1] : lo[1]; hi[1] = out->pos[1] > hi[1] ? out->pos[1] : hi[1];
        lo[2] = out->pos[2] < lo[2] ? out->pos[2] : lo[2]; hi[2] = out->pos[2] > hi[2] ? out->pos[2] : hi[2];
        if (has_normal) memcpy(out->normal, src + off_normal, 12); else memset(out->normal, 0, 12);
        if (has_diffuse) memcpy(out->bgra, src + off_diffuse, 4); else memset(out->bgra, 255, 4);
        if (has_uv) memcpy(out->uv, src + off_uv, 8); else memset(out->uv, 0, 8);
    }
    /* The game's shine on vehicles: texture coordinates made from the normal in camera
     * space, run through the texture matrix (two results). Done here, so the renderer
     * only ever sees plain coordinates. */
    if (has_normal && (s_tss0[D3DTSS_TEXCOORDINDEX] & 0xFFFF0000u) == D3DTSS_TCI_CAMERASPACENORMAL) {
        const float *w = &s_world._11, *v = &s_view._11, *t = &s_texmat._11;
        int transform = (s_tss0[D3DTSS_TEXTURETRANSFORMFLAGS] & 0xFF) != D3DTTFF_DISABLE;
        out = f_verts + f_nverts;
        for (i = 0; i < nverts; i++, out++) {
            const float *n = out->normal;
            float nw[3], nc[3];
            int k;
            for (k = 0; k < 3; k++) nw[k] = n[0] * w[0 + k] + n[1] * w[4 + k] + n[2] * w[8 + k];
            for (k = 0; k < 3; k++) nc[k] = nw[0] * v[0 + k] + nw[1] * v[4 + k] + nw[2] * v[8 + k];
            if (transform) {
                out->uv[0] = nc[0] * t[0] + nc[1] * t[4] + nc[2] * t[8] + t[12];
                out->uv[1] = nc[0] * t[1] + nc[1] * t[5] + nc[2] * t[9] + t[13];
            } else {
                out->uv[0] = nc[0]; out->uv[1] = nc[1];
            }
        }
        has_uv = 1;
    }
    f_nverts += nverts;
#define V(k) (base + (idx ? idx[k] : (k)))
    if (prim == D3DPT_LINELIST) {
        for (i = 0; i < nlines * 2; i++) f_idx[f_nidx++] = V(i);
    } else if (prim == D3DPT_LINESTRIP) {
        for (i = 0; i < nlines; i++) { f_idx[f_nidx++] = V(i); f_idx[f_nidx++] = V(i + 1); }
    } else if (prim == D3DPT_TRIANGLELIST) {
        for (i = 0; i < ntri * 3; i++) f_idx[f_nidx++] = V(i);
    } else if (prim == D3DPT_TRIANGLESTRIP) {
        for (i = 0; i < ntri; i++) { /* every second triangle is wound the other way */
            f_idx[f_nidx++] = V(i + (i & 1)); f_idx[f_nidx++] = V(i + 1 - (i & 1)); f_idx[f_nidx++] = V(i + 2);
        }
    } else {
        for (i = 0; i < ntri; i++) { f_idx[f_nidx++] = V(0); f_idx[f_nidx++] = V(i + 1); f_idx[f_nidx++] = V(i + 2); }
    }
#undef V

    check_state(fvf, s_tex0 && s_tss0[D3DTSS_COLOROP] != D3DTOP_DISABLE && has_uv);
    dr = &f_draws[f_ndraws++];
    dr->first_index = first;
    dr->index_count = nindex;
    dr->flags = ntri ? 0 : VKR_LINES;
    dr->layer = 0;
    dr->prev = 0;
    if (!ntri) st_lines++;
    dr->texture = 0;
    if (s_tex0 && s_tss0[D3DTSS_COLOROP] != D3DTOP_DISABLE && has_uv) {
        dr->texture = texture_for(s_tex0);
        if (dr->texture) dr->flags |= VKR_TEXTURED;
    }
    dr->lights = 0;
    scene_current(&dr->kind, &dr->object);
    scene_block(&dr->block, &dr->detail);
    {
        tex_entry *te = s_tex0 && dr->texture ? tex_find(s_tex0, 0) : NULL;
        dr->material = te && te->material ? te->material : scene_detailed_car() ? VKR_MAT_LACQUER : VKR_MAT_NONE;
        if ((dr->material == VKR_MAT_METAL || dr->material == VKR_MAT_PAINTED) && scene_detailed_car()) dr->material = VKR_MAT_LACQUER; /* (the detailed car stays lacquer, as before research 89) */
        if (dr->material == VKR_MAT_PLANT || dr->material == VKR_MAT_PALM) dr->flags |= VKR_PLANT;
        if (dr->kind == VKR_KIND_GLOW && te && te->glow && f_nglows < MAX_FRAME_GLOWS) { f_glows[f_nglows].draw = (uint32_t)(dr - f_draws); f_glows[f_nglows].cls = te->glow; f_nglows++; }
        if (dr->kind == VKR_KIND_GLOW && te && te->named && !te->glow && !te->glow_told && g_lights) {
            /* a glow whose texture is not one of the lights we know: named once, so that it can be added */
            static int told;
            const char *name = told < 24 ? scene_texture_name(s_tex0, te->last_src, (unsigned long)g_frame_no) : NULL;
            te->glow_told = 1;
            if (name) { told++; log_printf("vkr: night lights: a glow with a texture that is no light of ours yet: %s", name); }
        }
    }
    if (dr->kind < VKR_KIND_COUNT) st_kind[dr->kind]++;
    if (s_rs[D3DRENDERSTATE_LIGHTING]) {
        dr->flags |= VKR_LIT;
        if (has_diffuse && s_rs[D3DRENDERSTATE_COLORVERTEX] && s_rs[D3DRENDERSTATE_DIFFUSEMATERIALSOURCE] == D3DMCS_COLOR1) dr->flags |= VKR_VERTEX_DIFFUSE;
        if (s_lights_changed || !f_nsets) { /* the lights in force now: an earlier set of this frame, or a new one */
            vkr_lightset ls;
            DWORD amb = s_rs[D3DRENDERSTATE_AMBIENT];
            uint32_t k;
            memset(&ls, 0, sizeof(ls));
            ls.ambient[0] = ((amb >> 16) & 0xFF) / 255.0f; ls.ambient[1] = ((amb >> 8) & 0xFF) / 255.0f; ls.ambient[2] = (amb & 0xFF) / 255.0f;
            for (i = 0; i < 8 && ls.nlights < 4; i++) {
                if (!s_light_on[i] || s_light[i].dltType != D3DLIGHT_DIRECTIONAL) continue;
                memcpy(ls.lights[ls.nlights].dir, &s_light[i].dvDirection, 12);
                memcpy(ls.lights[ls.nlights].color, &s_light[i].dcvDiffuse, 12);
                ls.nlights++;
            }
            for (k = 0; k < f_nsets && memcmp(&f_sets[k], &ls, sizeof(ls)); k++) {}
            if (k == f_nsets) {
                if (f_nsets < VKR_MAX_LIGHTSETS) f_sets[f_nsets++] = ls; else { k = f_nsets - 1; st_sets_full++; }
            }
            f_cur_set = k;
            s_lights_changed = 0;
        }
        dr->lights = f_cur_set;
    }
    if (s_rs[D3DRENDERSTATE_ALPHATESTENABLE]) dr->flags |= VKR_ALPHATEST;
    if (s_rs[D3DRENDERSTATE_ALPHABLENDENABLE])
        dr->flags |= (s_rs[D3DRENDERSTATE_SRCBLEND] == D3DBLEND_ONE && s_rs[D3DRENDERSTATE_DESTBLEND] == D3DBLEND_ONE) ? VKR_BLEND_ADD : VKR_BLEND_ALPHA;
    if (!s_rs[D3DRENDERSTATE_ZENABLE]) dr->flags |= VKR_NO_ZTEST;
    if (!s_rs[D3DRENDERSTATE_ZWRITEENABLE]) dr->flags |= VKR_NO_ZWRITE;
    /* the viewport's depth range: the game changes it within a frame to layer what lies on other surfaces */
    dr->depth_min = s_viewport.dvMinZ; dr->depth_max = s_viewport.dvMaxZ;
    if (g_layer_walls && !(dr->flags & (VKR_NO_ZTEST | VKR_LINES)) && is_identity(&s_world)) {
        const vkr_vertex *a = &f_verts[f_idx[first]], *b = &f_verts[f_idx[first + 1]], *c = &f_verts[f_idx[first + 2]];
        int layer;
        if (dr->flags & (VKR_BLEND_ALPHA | VKR_BLEND_ADD | VKR_NO_ZWRITE)) {
            layer = piece_get(a, b, c);
        } else {
            layer = wall_layer(a, b, c, &f_verts[base], f_nverts - base);
            piece_put(a, b, c, layer);
        }
        if (layer) { dr->layer = (uint32_t)layer; st_layered++; }
    }
    if (s_rs[D3DRENDERSTATE_FOGENABLE]) dr->flags |= VKR_FOG;
    else if (g_modern && scene_in_bridges()) { dr->flags |= VKR_FOG; st_bridge_fog++; } /* the game draws the lifting bridges with fog left off: the modern look fogs them (research 104) */
    if (s_rs[D3DRENDERSTATE_CULLMODE] == D3DCULL_CW) dr->flags |= VKR_CULL_CW;
    if (s_rs[D3DRENDERSTATE_CULLMODE] == D3DCULL_CCW) dr->flags |= VKR_CULL_CCW;
    if (s_tss0[D3DTSS_ADDRESSU] == D3DTADDRESS_CLAMP) dr->flags |= VKR_CLAMP_U;
    if (s_tss0[D3DTSS_ADDRESSV] == D3DTADDRESS_CLAMP) dr->flags |= VKR_CLAMP_V;
    memcpy(dr->world, &s_world, 64);
    cull_sphere_box(lo, hi, dr->world, dr->bound); /* (the box was taken while the vertices were copied) */
    if ((dr->flags & VKR_PLANT) && dr->bound[3] >= 0.0f) dr->bound[3] += 2.0f; /* palms sway in the modern look */
    memcpy(dr->diffuse, &s_mat.diffuse, 16);
    memcpy(dr->ambient, &s_mat.ambient, 12);
    memcpy(dr->emissive, &s_mat.emissive, 12);
    dr->alpha_ref = (float)(s_rs[D3DRENDERSTATE_ALPHAREF] & 0xFF) / 255.0f;

    if (g_report_at && g_frame_no == g_report_at && (dr->depth_min != 0.0f || dr->layer))
        log_printf("vkr:   draw %lu: depth range from %g, layer %lu, primitive %d, format %lx, %lu vertices, texture %d, flags %lx, first vertex %.1f %.1f %.1f", (unsigned long)f_ndraws - 1, (double)dr->depth_min, (unsigned long)dr->layer,
                   (int)prim, fvf, nverts, dr->texture != 0, (unsigned long)dr->flags, (double)f_verts[f_idx[first]].pos[0], (double)f_verts[f_idx[first]].pos[1], (double)f_verts[f_idx[first]].pos[2]);
    /* A new pass when the camera or its rectangle changes, or something was cleared: the
     * game draws the map as a second view under the road view. */
    {
        vkr_pass *p = f_npasses ? &f_passes[f_npasses - 1] : NULL;
        int changed = !p || f_clear_depth || f_clear_color || memcmp(p->view, &s_view, 64) || memcmp(p->proj, &s_proj, 64) ||
                      s_viewport.dwX != f_pass_vp.dwX || s_viewport.dwY != f_pass_vp.dwY || s_viewport.dwWidth != f_pass_vp.dwWidth || s_viewport.dwHeight != f_pass_vp.dwHeight;
        if (changed && f_npasses < VKR_MAX_PASSES) {
            DWORD fc = s_rs[D3DRENDERSTATE_FOGCOLOR];
            float W = g_pic_w > 0 ? (float)g_pic_w : 1.0f, H = g_pic_h > 0 ? (float)g_pic_h : 1.0f;
            p = &f_passes[f_npasses++];
            memset(&f_pass_fog[f_npasses - 1], 0, sizeof(f_pass_fog[0]));
            memcpy(p->view, &s_view, 64);
            memcpy(p->proj, &s_proj, 64);
            f_pass_vp = s_viewport;
            p->x = 0; p->y = 0; p->w = 1; p->h = 1;
            if (s_viewport.dwWidth && s_viewport.dwHeight && g_pic_w > 0) {
                p->x = (float)s_viewport.dwX / W; p->y = (float)s_viewport.dwY / H;
                p->w = (float)s_viewport.dwWidth / W; p->h = (float)s_viewport.dwHeight / H;
            }
            p->fog_color[0] = ((fc >> 16) & 0xFF) / 255.0f; p->fog_color[1] = ((fc >> 8) & 0xFF) / 255.0f; p->fog_color[2] = (fc & 0xFF) / 255.0f;
            memcpy(&p->fog_start, &s_rs[D3DRENDERSTATE_FOGSTART], 4); /* these two states hold floats */
            memcpy(&p->fog_end, &s_rs[D3DRENDERSTATE_FOGEND], 4);
            p->clear_depth = f_clear_depth; p->clear_color = f_clear_color;
            p->color[0] = ((f_clear_argb >> 16) & 0xFF) / 255.0f; p->color[1] = ((f_clear_argb >> 8) & 0xFF) / 255.0f; p->color[2] = (f_clear_argb & 0xFF) / 255.0f;
            if (f_npasses > 1) st_camera_changes++;
            if (g_report_at && g_frame_no == g_report_at)
                log_printf("vkr:   pass %lu from draw %lu: rectangle %lux%lu at %lu,%lu, clears depth %d colour %d (%06lx)", (unsigned long)f_npasses - 1, (unsigned long)f_ndraws - 1,
                           s_viewport.dwWidth, s_viewport.dwHeight, s_viewport.dwX, s_viewport.dwY, f_clear_depth, f_clear_color, f_clear_argb & 0xFFFFFF);
        } else if (changed) {
            static int said;
            if (!said) { said = 1; log_printf("vkr: more than %d views in a frame, the rest is drawn with the last one", VKR_MAX_PASSES); }
        }
        f_clear_depth = f_clear_color = 0;
        dr->pass = f_npasses - 1;
        if (s_rs[D3DRENDERSTATE_FOGENABLE]) { /* what the fogged draws of this view are drawn with */
            float a, b;
            pass_fog *pf = &f_pass_fog[f_npasses - 1];
            memcpy(&a, &s_rs[D3DRENDERSTATE_FOGSTART], 4); memcpy(&b, &s_rs[D3DRENDERSTATE_FOGEND], 4);
            if (!pf->draws || a != pf->last[0] || b != pf->last[1]) pf->ranges++;
            if (!pf->draws) {
                /* The view's fog is the fog of its first fogged draw. (It used to be taken when the
                 * view opened, at its first draw of any kind: the game sets a view's fog after that
                 * draw, so with the mirror on the road view got the mirror's 70 to 100 m and the
                 * mirror the road's; research 65.) */
                vkr_pass *vp = &f_passes[f_npasses - 1];
                DWORD fc = s_rs[D3DRENDERSTATE_FOGCOLOR];
                vp->fog_color[0] = ((fc >> 16) & 0xFF) / 255.0f; vp->fog_color[1] = ((fc >> 8) & 0xFF) / 255.0f; vp->fog_color[2] = (fc & 0xFF) / 255.0f;
                vp->fog_start = a; vp->fog_end = b;
                pf->first[0] = a; pf->first[1] = b;
            }
            pf->last[0] = a; pf->last[1] = b; pf->draws++;
        }
    }
    st_draws++;
    if (g_capture_timed) cur_capture_ticks += fast_ticks() - t0;
}

static DWORD fvf_stride(DWORD fvf)
{
    DWORD s = (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW ? 16 : 12;
    if (fvf & D3DFVF_NORMAL) s += 12;
    if (fvf & D3DFVF_RESERVED1) s += 4;
    if (fvf & D3DFVF_DIFFUSE) s += 4;
    if (fvf & D3DFVF_SPECULAR) s += 4;
    return s + 8 * ((fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
}

static void capture_vb(IDirect3DDevice7 *d, D3DPRIMITIVETYPE prim, IDirect3DVertexBuffer7 *vb, DWORD start, DWORD nverts, const WORD *idx, DWORD nidx)
{
    DWORD fvf = 0, stride = 0, count = 0;
    const BYTE *data = vb ? vb_contents(vb, &fvf, &stride, &count) : NULL;
    if (!data || start + nverts > count) { st_skipped++; return; }
    capture(d, prim, fvf, stride, data + start * stride, nverts, idx, nidx);
}

static HRESULT WINAPI my_DrawPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitive(d, p, fvf, v, n, fl);
    if (!g_swallow_only) capture(d, p, fvf, fvf_stride(fvf), v, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitive(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, void *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitive(d, p, fvf, v, n, ix, ni, fl);
    if (!g_swallow_only) capture(d, p, fvf, fvf_stride(fvf), v, n, ix, ni);
    return D3D_OK;
}
/* Strided draws: each vertex component comes from its own array. The game draws nearby
 * pedestrians this way. Gather them into the ordinary interleaved layout and capture that. */
static HRESULT (WINAPI *real_DrawPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, DWORD);
static HRESULT (WINAPI *real_DrawIndexedPrimitiveStrided)(IDirect3DDevice7 *, D3DPRIMITIVETYPE, DWORD, D3DDRAWPRIMITIVESTRIDEDDATA *, DWORD, WORD *, DWORD, DWORD);
static LONG st_strided;

static void capture_strided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, const D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, const WORD *ix, DWORD ni)
{
    static BYTE *buf; static DWORD cap;
    DWORD stride, i, t, ntex = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    /* only what the game uses: untransformed positions, no blend weights */
    fvf &= ~(DWORD)D3DFVF_RESERVED1;
    stride = fvf_stride(fvf);
    if (!v || !n || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !v->position.lpvData) { st_skipped++; return; }
    if (n * stride > cap) { BYTE *q = realloc(buf, n * stride + 4096); if (!q) { st_skipped++; return; } buf = q; cap = n * stride + 4096; }
    for (i = 0; i < n; i++) {
        BYTE *o = buf + i * stride;
        memcpy(o, (const BYTE *)v->position.lpvData + i * v->position.dwStride, 12); o += 12;
        if (fvf & D3DFVF_NORMAL) { if (v->normal.lpvData) memcpy(o, (const BYTE *)v->normal.lpvData + i * v->normal.dwStride, 12); else memset(o, 0, 12); o += 12; }
        if (fvf & D3DFVF_DIFFUSE) { if (v->diffuse.lpvData) memcpy(o, (const BYTE *)v->diffuse.lpvData + i * v->diffuse.dwStride, 4); else memset(o, 0xFF, 4); o += 4; }
        if (fvf & D3DFVF_SPECULAR) { if (v->specular.lpvData) memcpy(o, (const BYTE *)v->specular.lpvData + i * v->specular.dwStride, 4); else memset(o, 0, 4); o += 4; }
        for (t = 0; t < ntex; t++) { if (v->textureCoords[t].lpvData) memcpy(o, (const BYTE *)v->textureCoords[t].lpvData + i * v->textureCoords[t].dwStride, 8); else memset(o, 0, 8); o += 8; }
    }
    st_strided++;
    capture(d, p, fvf, stride, buf, n, ix, ni);
}

static HRESULT WINAPI my_DrawPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitiveStrided(d, p, fvf, v, n, fl);
    if (!g_swallow_only) capture_strided(d, p, fvf, v, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitiveStrided(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, DWORD fvf, D3DDRAWPRIMITIVESTRIDEDDATA *v, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitiveStrided(d, p, fvf, v, n, ix, ni, fl);
    if (!g_swallow_only) capture_strided(d, p, fvf, v, n, ix, ni);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, DWORD fl)
{
    if (!g_active) return real_DrawPrimitiveVB(d, p, vb, s, n, fl);
    if (!g_swallow_only) capture_vb(d, p, vb, s, n, NULL, 0);
    return D3D_OK;
}
static HRESULT WINAPI my_DrawIndexedPrimitiveVB(IDirect3DDevice7 *d, D3DPRIMITIVETYPE p, IDirect3DVertexBuffer7 *vb, DWORD s, DWORD n, WORD *ix, DWORD ni, DWORD fl)
{
    if (!g_active) return real_DrawIndexedPrimitiveVB(d, p, vb, s, n, ix, ni, fl);
    if (!g_swallow_only) capture_vb(d, p, vb, s, n, ix, ni);
    return D3D_OK;
}
