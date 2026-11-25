/* Part of module vkr (included by vkr.c, which holds what all parts share): surface-detail maps per texture, the textures' way to our renderer, vertex buffer contents. */

/* ---- surface detail: a map per texture, made beforehand (tools/detailmaps.py) ----
 * mm2fix-maps/<the game's name>.pam in the game folder: r, g = which way the surface
 * faces, b = height, a = glass. Looked for when the texture gets its name. */
static float g_relief = 0.05f;
static float g_ground_detail = 0.5f; /* [vkr] GroundDetail, percent */
static float g_joints = 0.02f, g_tyre_wear = 1.0f, g_puddles = 1.0f, g_grass_depth = 0.5f, g_wind = 1.0f, g_plant_detail = 1.0f; /* [vkr] Joints (cm), TyreWear, Puddles, GrassDepth, Wind, PlantDetail (percent) */
static long st_ground_maps, st_maps_changed; /* (changed: a surface that had a map got another picture) */
static int g_ground_on = 1; /* [vkr] Ground, the menu, the file mm2fix.ground: all of the ground's detail (grain, joints, tracks, grass) */
static int g_plants_on = 1; /* [vkr] Plants, the menu: wind in palms and trees, detail on trunks and leaves */
static void plant_extents(void);
static int g_plain; /* F8: the original look for the moment, whatever is switched on */
static void menu_over(void);
static int g_fps; /* frames shown in the last full second: the menu says it */
static int g_detail = 1; static float g_detail_strength = 1.0f; /* [vkr] Detail, DetailStrength */
static long st_maps_loaded, st_maps_missing;
static int g_make_maps = 1; /* [vkr] MakeMaps: make the maps from the game's own texture archive at the first start */
/* Two places, in this order: mm2fix-maps (maps somebody made or corrected: never touched by
 * us) and mm2fix-cache\maps (those we make ourselves, src/mapgen). 1 if the texture has one. */
static long st_maps_none;
static int maps_path(char *path, size_t n, const char *name)
{
    snprintf(path, n, "%smm2fix-maps\\%.60s.pam", game_dir(), name);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return 1;
    /* a file <name>.none there says: no map for this texture, not ours either (a hand correction) */
    snprintf(path, n, "%smm2fix-maps\\%.60s.none", game_dir(), name);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) { st_maps_none++; return 0; }
    snprintf(path, n, "%smm2fix-cache\\maps\\%.60s.pam", game_dir(), name);
    return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
}

static void mapgen_say(const char *text) { log_printf("%s", text); }

/* The textures' maps (window glass, the ground's joints and tracks) are in use from the
 * moment something needs them: the modern look with window glass or ground detail on.
 * As shipped both are off, and the player switches them on in the menu while playing;
 * the maps are then made (once, a second or so) and every texture met so far is asked
 * again, so that it gets its map. (Until research 63 a map was decided only when a
 * texture was first named, and only with Detail on at that moment: switched on later,
 * neither windows nor joints ever came.) */
static int g_maps_live;
static int maps_wanted(void) { return g_modern && (g_detail || g_ground_on); }

/* Before any texture is asked for its map. */
static void make_maps(void)
{
    char ar[MAX_PATH], dir[MAX_PATH], masks[MAX_PATH];
    mapgen_result r;
    DWORD t0 = GetTickCount();
    if (!g_make_maps) return;
    snprintf(ar, sizeof(ar), "%smm2tex.ar", game_dir());
    snprintf(dir, sizeof(dir), "%smm2fix-cache", game_dir());
    CreateDirectoryA(dir, NULL);
    snprintf(dir, sizeof(dir), "%smm2fix-cache\\maps", game_dir());
    CreateDirectoryA(dir, NULL);
    snprintf(masks, sizeof(masks), "%smm2fix-masks.bin", game_dir());
    if (mapgen_fresh(ar, dir, '\\', masks)) { log_printf("vkr: surface-detail maps: those made earlier are kept (mm2fix-cache\\maps)"); return; }
    if (mapgen_run(ar, dir, '\\', masks, mapgen_say, &r)) log_printf("vkr: surface-detail maps made from the game's textures in %lu ms", GetTickCount() - t0);
}

static uint32_t load_maps(const char *name)
{
    char path[MAX_PATH], head[128];
    HANDLE f;
    DWORD got = 0, w = 0, h = 0, depth = 0, at = 0;
    uint8_t *px;
    uint32_t t = 0;
    char *end;
    if (!maps_path(path, sizeof(path), name)) return 0;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (ReadFile(f, head, sizeof(head) - 1, &got, NULL) && got > 20) {
        head[got] = 0;
        end = strstr(head, "ENDHDR\n");
        if (end && sscanf(head, "P7\nWIDTH %lu\nHEIGHT %lu\nDEPTH %lu", &w, &h, &depth) == 3 && depth == 4 && w >= 1 && h >= 1 && w <= 2048 && h <= 2048) {
            at = (DWORD)(end + 7 - head);
            px = malloc((size_t)w * h * 4);
            if (px) {
                SetFilePointer(f, (LONG)at, NULL, FILE_BEGIN);
                if (ReadFile(f, px, w * h * 4, &got, NULL) && got == w * h * 4) t = vkr_texture_set(0, (int)w, (int)h, px);
                free(px);
            }
        }
    }
    CloseHandle(f);
    return t;
}

/* Diagnostic ([vkr] DumpTextures=1): every texture the renderer gets is also written to
 * mm2fix-tex/<the game's name>-<number made of its pixels>.pam in the game folder (r, g, b,
 * a; a format ImageMagick reads). For looking at what the surface-detail maps are to be
 * made from. The files are game content: they stay under work/. */
static int g_dump_textures;
static void dump_texture(tex_entry *e, const uint8_t *rgba, DWORD w, DWORD h)
{
    const char *name = scene_texture_name(e->key, e->last_src, (unsigned long)g_frame_no);
    char path[MAX_PATH], header[96];
    uint32_t id = 2166136261u;
    DWORD i, n = w * h * 4, done;
    HANDLE f;
    static int made, count;
    if (!name || !*name) return;
    for (i = 0; i < n; i++) id = (id ^ rgba[i]) * 16777619u;
    if (!made) { made = 1; snprintf(path, sizeof(path), "%smm2fix-tex", game_dir()); CreateDirectoryA(path, NULL); }
    snprintf(path, sizeof(path), "%smm2fix-tex\\%.60s-%08lx.pam", game_dir(), name, (unsigned long)id);
    if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) return;
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    i = (DWORD)snprintf(header, sizeof(header), "P7\nWIDTH %lu\nHEIGHT %lu\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", (unsigned long)w, (unsigned long)h);
    WriteFile(f, header, i, &done, NULL);
    WriteFile(f, rgba, n, &done, NULL);
    CloseHandle(f);
    if (++count % 200 == 1) log_printf("vkr: textures written to mm2fix-tex: %d so far", count);
}

/* The texture's top level as 8-bit r, g, b, a, handed to the renderer. */
/* Pixels in a DirectDraw RGB format -> 8-bit r, g, b, a, handed to the renderer. */
static void upload_pixels(tex_entry *e, const BYTE *pixels, DWORD pitch, DWORD w, DWORD h, const DDPIXELFORMAT *pf)
{
    DWORD masks[4] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask, (pf->dwFlags & DDPF_ALPHAPIXELS) ? pf->dwRGBAlphaBitMask : 0 };
    DWORD bytes = pf->dwRGBBitCount / 8, x, y;
    int shift[4], width[4], c;
    uint8_t *rgba = malloc((size_t)w * h * 4);
    for (c = 0; c < 4; c++) {
        shift[c] = width[c] = 0;
        if (masks[c]) {
            while (!((masks[c] >> shift[c]) & 1)) shift[c]++;
            while ((masks[c] >> (shift[c] + width[c])) & 1) width[c]++;
        }
    }
    if (rgba && (pf->dwFlags & DDPF_RGB) && (bytes == 2 || bytes == 4)) {
        for (y = 0; y < h; y++) {
            const BYTE *row = pixels + y * pitch;
            uint8_t *out = rgba + (size_t)y * w * 4;
            for (x = 0; x < w; x++) {
                DWORD px = bytes == 2 ? *(const WORD *)(row + x * 2) : *(const DWORD *)(row + x * 4);
                for (c = 0; c < 4; c++) {
                    DWORD max = (1u << width[c]) - 1;
                    out[x * 4 + c] = masks[c] ? (uint8_t)(((px & masks[c]) >> shift[c]) * 255 / max) : 255;
                }
            }
        }
        if (g_dump_textures) dump_texture(e, rgba, w, h);
        e->texture = vkr_texture_set(e->texture, (int)w, (int)h, rgba);
        if (e->texture && e->maps_state == 3) { /* its map: loaded once, tied to the texture while that is new */
            const char *name = scene_texture_name(e->key, e->last_src, (unsigned long)g_frame_no);
            if (!e->maps && name && e->ground_map) { /* road or pavement: joints and wheel tracks, found in the picture itself */
                int mw = 0, mh = 0;
                char what[64];
                uint8_t *m = ground_map(rgba, (int)w, (int)h, name, &mw, &mh, what, sizeof(what));
                static int told;
                if (m) { e->maps = vkr_texture_set(0, mw, mh, m); free(m); st_ground_maps++; }
                if (told < 40) { told++; log_printf("vkr: ground map for %s (%lux%lu): %s", name, (unsigned long)w, (unsigned long)h, m ? what : "nothing found"); }
            } else
            if (!e->maps && name) e->maps = load_maps(name);
            if (e->maps && vkr_texture_maps(e->texture, e->maps)) { e->maps_state = 2; st_maps_loaded++; }
            else if (!e->maps) e->maps_state = 1;
            /* else: the texture was not new (its pixels were replaced in place): made again at its next use, below */
            else { vkr_texture_free(e->texture); e->texture = 0; }
        }
        st_tex_uploads++;
        e->stale = e->texture == 0; /* failed: try again, but not at every use (research 74: each try costs the driver's work) */
        if (!e->texture) { e->retry_frame = g_frame_no + TEX_RETRY_FRAMES; st_tex_refused++; }
    } else {
        static int said;
        if (!said++) log_printf("vkr: texture format not handled (%lu bits, flags %lx)", pf->dwRGBBitCount, pf->dwFlags);
        e->stale = 0;
    }
    free(rgba);
}

/* The renderer's texture for a Direct3D texture, brought up to date if the game changed it. */
static uint32_t texture_for(IDirectDrawSurface7 *s)
{
    tex_entry *e;
    DDSURFACEDESC2 sd;
    LONGLONG t_tex;
    if (!s) return 0;
    hook_surface_vtable(s);
    e = tex_find(s, 1);
    if (!e) return 0;
    if (g_test_rename && e->name_frame != (unsigned long)g_frame_no) { e->named = 0; e->name_tries = 0; } /* test aid: ask every frame */
    if (!e->named && e->name_tries < 6 && e->name_frame != (unsigned long)g_frame_no) {
        /* Ask for the game's name, once a frame for a few frames (it may not be listed yet).
         * Water is told by it: s_ocean..., s_water, s_pond... (fountains and ponds), s_thames...
         * (London): the four families of 30 numbered pictures named s_ in the texture archive. */
        const char *name = scene_texture_name(s, e->last_src, (unsigned long)g_frame_no);
        e->name_frame = (unsigned long)g_frame_no;
        e->name_tries++;
        if (name) {
            int water = !_strnicmp(name, "s_ocean", 7) || !_strnicmp(name, "s_water", 7) || !_strnicmp(name, "s_thames", 8) || !_strnicmp(name, "s_pond", 6);
            /* the buildings' see-through panes (the game's textures s_glass, s_glass_light, glass_light: mostly half transparent) */
            int glass = !_strnicmp(name, "s_glass", 7) || !_stricmp(name, "glass_light");
            /* roads, pavements, grass: the game's names r<digit>..., r_..., rinter, rfwy, rxwalk, swalk, s_asphalt, s_concrt, s_grass */
            int ground = (name[0] == 'r' || name[0] == 'R') && ((name[1] >= '0' && name[1] <= '9') || name[1] == '_' || !_strnicmp(name, "rinter", 6) || !_strnicmp(name, "rfwy", 4) || !_strnicmp(name, "rxwalk", 6));
            ground = ground || !_strnicmp(name, "swalk", 5) || !_strnicmp(name, "s_asphalt", 9) || !_strnicmp(name, "s_concrt", 8) || !_strnicmp(name, "s_grass", 7);
            /* palms and trees: palm..., tree..., p_tree... */
            int plant = !_strnicmp(name, "palm", 4) || !_strnicmp(name, "tree", 4) || !_strnicmp(name, "p_tree", 6);
            e->named = 1;
            uint32_t id = 2166136261u; const char *q;
            for (q = name; *q; q++) id = (id ^ (unsigned char)*q) * 16777619u;
            if (!id) id = 1;
            if (!e->name) st_tex_named++;
            else if (e->name != id) {
                static int told;
                st_tex_renamed++;
                if (told < 6) { told++; log_printf("vkr: a surface now holds another texture of the game's: %s%s", name, water != (e->material == VKR_MAT_WATER) ? " (water or not: changed)" : ""); }
            }
            e->name = id;
            if (water && e->material != VKR_MAT_WATER) { static int said; if (said < 8) { said++; log_printf("vkr: water texture: %s", name); } }
            if (glass && e->material != VKR_MAT_GLASS) { static int said; if (said < 4) { said++; log_printf("vkr: glass texture: %s", name); } }
            e->material = water ? VKR_MAT_WATER : glass ? VKR_MAT_GLASS : ground ? VKR_MAT_GROUND : plant ? (!_strnicmp(name, "palm", 4) ? VKR_MAT_PALM : VKR_MAT_PLANT) : VKR_MAT_NONE;
            if (g_maps_live) { /* its surface-detail map: decided once per picture (vkr_texmaps.h), anew when the surface holds another */
                char path[MAX_PATH];
                int from_file = maps_path(path, sizeof(path), name);
                int what = texmaps_on_name(e->maps_state, e->maps_name, id, from_file || ground);
                if (what != TEXMAPS_KEEP) {
                    if (e->maps_state >= 2) st_maps_changed++;
                    if (e->maps) { vkr_texture_free(e->maps); e->maps = 0; } /* the map of the picture before */
                    e->maps_name = id;
                    e->ground_map = !from_file && ground;
                    if (what == TEXMAPS_NONE) { e->maps_state = 1; st_maps_missing++; }
                    else { /* made again: with its map, or without the one it carries */
                        e->maps_state = what == TEXMAPS_LOAD ? 3 : 1;
                        if (e->texture) { vkr_texture_free(e->texture); e->texture = 0; }
                        e->stale = 1;
                    }
                }
            }
            e->glow = !_stricmp(name, "s_yel_glow") ? GLOW_LAMP : !_stricmp(name, "s_red_glow") ? GLOW_SIG_RED : !_stricmp(name, "s_grn_glow") ? GLOW_SIG_GRN :
                      !_strnicmp(name, "s_red_glow", 10) || !_strnicmp(name, "s_grn_glow", 10) ? GLOW_SIGNAL :
                      !_stricmp(name, "lt_glow") ? GLOW_HEAD : !_strnicmp(name, "fxltglowred", 11) ? GLOW_TAIL :
                      !_stricmp(name, "fxltglow") || !_stricmp(name, "s_fxltglow") || !_stricmp(name, "s_ltglow") || !_stricmp(name, "glowcircle") ? GLOW_LAMP_WHITE : GLOW_NONE;
        } else if (e->name_tries == 6) { if (!e->name) st_tex_unnamed++; e->material = VKR_MAT_NONE; e->glow = GLOW_NONE; e->name = 0; }
    }
    if (!e->stale) return e->texture;
    if (e->retry_frame && g_frame_no < e->retry_frame) { st_tex_waiting++; return 0; } /* (refused a moment ago: drawn white until then) */
    e->retry_frame = 0;
    t_tex = now_us();
    if (e->have_raw) {
        upload_pixels(e, e->raw, e->raw_pitch, e->raw_w, e->raw_h, &e->raw_pf);
    } else {
        /* Slow path: read the texture itself, which may mean fetching it from video memory. */
        memset(&sd, 0, sizeof(sd));
        sd.dwSize = sizeof(sd);
        g_own_lock = 1;
        if (SUCCEEDED(IDirectDrawSurface7_Lock(s, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
            upload_pixels(e, sd.lpSurface, (DWORD)sd.lPitch, sd.dwWidth, sd.dwHeight, &sd.ddpfPixelFormat);
            IDirectDrawSurface7_Unlock(s, NULL);
        }
        g_own_lock = 0;
        st_slow_reads++;
        st_why[e->last_src ? 7 : 6]++;
    }
    t_tex = now_us() - t_tex;
    if (t_tex > mx_tex) mx_tex = t_tex;
    return e->texture;
}

/* The game loads a texture: Load(destination in video memory, source in system memory).
 * Keep a copy of the source's top level; it is what the destination now shows. */
static void remember_load(IDirectDrawSurface7 *dst, POINT *pt, IDirectDrawSurface7 *src, RECT *r)
{
    tex_entry *e = tex_find(dst, 1);
    DDSURFACEDESC2 sd, dd;
    LONGLONG t0 = now_us();
    int ok = 0;
    if (!e) return;
    st_by_cause[3]++;
    e->stale = 1;
    e->named = 0; e->name_tries = 0;
    memset(&dd, 0, sizeof(dd)); dd.dwSize = sizeof(dd);
    memset(&sd, 0, sizeof(sd)); sd.dwSize = sizeof(sd);
    if (!src) st_why[0]++;
    else if (FAILED(IDirectDrawSurface7_GetSurfaceDesc(dst, &dd))) st_why[2]++;
    else {
        g_own_lock = 1;
        if (SUCCEEDED(IDirectDrawSurface7_Lock(src, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
            LONG x0 = r ? r->left : 0, y0 = r ? r->top : 0, x1 = r ? r->right : (LONG)sd.dwWidth, y1 = r ? r->bottom : (LONG)sd.dwHeight;
            LONG dx = pt ? pt->x : 0, dy = pt ? pt->y : 0, y;
            DWORD bytes = sd.ddpfPixelFormat.dwRGBBitCount / 8;
            int whole = dx == 0 && dy == 0 && x0 == 0 && y0 == 0 && x1 == (LONG)dd.dwWidth && y1 == (LONG)dd.dwHeight &&
                        sd.dwWidth == dd.dwWidth && sd.dwHeight == dd.dwHeight;
            if (whole) {
                keep_pixels(e, sd.lpSurface, sd.dwWidth, sd.dwHeight, (DWORD)sd.lPitch, &sd.ddpfPixelFormat);
                ok = e->have_raw;
                st_why[5]++;
            } else if (e->have_raw && bytes && e->raw_pf.dwRGBBitCount == sd.ddpfPixelFormat.dwRGBBitCount && e->raw_w == dd.dwWidth && e->raw_h == dd.dwHeight &&
                       x0 >= 0 && y0 >= 0 && x1 <= (LONG)sd.dwWidth && y1 <= (LONG)sd.dwHeight && dx >= 0 && dy >= 0 &&
                       dx + (x1 - x0) <= (LONG)e->raw_w && dy + (y1 - y0) <= (LONG)e->raw_h) {
                /* part of the texture replaced: patch our copy the same way */
                for (y = 0; y < y1 - y0; y++)
                    memcpy(e->raw + (size_t)(dy + y) * e->raw_pitch + (size_t)dx * bytes,
                           (const BYTE *)sd.lpSurface + (size_t)(y0 + y) * sd.lPitch + (size_t)x0 * bytes, (size_t)(x1 - x0) * bytes);
                ok = 1;
                st_why[1]++;
            } else {
                static int said;
                if (said < 4) { said++; log_printf("vkr: Load not followed: source %lux%lu, destination %lux%lu, rect %ld,%ld-%ld,%ld to %ld,%ld, have copy %d", sd.dwWidth, sd.dwHeight, dd.dwWidth, dd.dwHeight, x0, y0, x1, y1, dx, dy, e->have_raw); }
                st_why[4]++;
            }
            IDirectDrawSurface7_Unlock(src, NULL);
        } else {
            st_why[3]++;
        }
        g_own_lock = 0;
    }
    if (!ok) e->have_raw = 0; /* not followed: read the texture itself when it is used */
    if (e->last_src == src) st_same_src++;
    e->last_src = src;
    st_load_time += now_us() - t0;
}

static const BYTE *vb_contents(IDirect3DVertexBuffer7 *vb, DWORD *fvf, DWORD *stride, DWORD *count)
{
    vb_entry *e;
    hook_vb_vtable(vb);
    e = vb_find(vb, 1);
    if (!e) return NULL;
    if (e->stale) {
        LONGLONG t_vb = now_us();
        D3DVERTEXBUFFERDESC desc;
        void *data = NULL;
        DWORD size = 0, s = 0;
        memset(&desc, 0, sizeof(desc));
        desc.dwSize = sizeof(desc);
        if (FAILED(IDirect3DVertexBuffer7_GetVertexBufferDesc(vb, &desc))) return NULL;
        switch (desc.dwFVF & D3DFVF_POSITION_MASK) { case D3DFVF_XYZ: s = 12; break; case D3DFVF_XYZRHW: s = 16; break; default: return NULL; }
        if (desc.dwFVF & D3DFVF_NORMAL) s += 12;
        if (desc.dwFVF & D3DFVF_RESERVED1) s += 4;
        if (desc.dwFVF & D3DFVF_DIFFUSE) s += 4;
        if (desc.dwFVF & D3DFVF_SPECULAR) s += 4;
        s += 8 * ((desc.dwFVF & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT);
        g_own_lock = 1;
        if (SUCCEEDED(IDirect3DVertexBuffer7_Lock(vb, DDLOCK_READONLY | DDLOCK_WAIT, &data, &size)) && data) {
            BYTE *copy = realloc(e->data, (size_t)desc.dwNumVertices * s);
            if (copy) {
                memcpy(copy, data, (size_t)desc.dwNumVertices * s);
                e->data = copy; e->fvf = desc.dwFVF; e->stride = s; e->count = desc.dwNumVertices; e->stale = 0;
                st_vb_copies++;
            }
            IDirect3DVertexBuffer7_Unlock(vb);
        }
        g_own_lock = 0;
        t_vb = now_us() - t_vb;
        if (t_vb > mx_vb) mx_vb = t_vb;
        if (e->stale) return NULL;
    }
    *fvf = e->fvf; *stride = e->stride; *count = e->count;
    return e->data;
}
