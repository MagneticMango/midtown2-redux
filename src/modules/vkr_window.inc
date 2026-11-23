/* Part of module vkr (included by vkr.c, which holds what all parts share): the window our picture goes to, and the game's 2D layer read back from its render surface. */

/* ---- the window our picture goes to: a child over the game's picture, invisible to input ---- */
static LRESULT CALLBACK child_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void log_adapter(const char *fmt, ...)
{
    char buf[400];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    log_printf("%s", buf);
}

static int ensure_window(HWND parent, const RECT *client)
{
    if (!g_child) {
        WNDCLASSA wc;
        HINSTANCE inst = GetModuleHandleA(NULL);
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc = child_proc;
        wc.hInstance = inst;
        wc.lpszClassName = "mm2fix_vkr";
        RegisterClassA(&wc);
        SetWindowLongA(parent, GWL_STYLE, GetWindowLongA(parent, GWL_STYLE) | WS_CLIPCHILDREN);
        g_child = CreateWindowExA(WS_EX_NOACTIVATE, "mm2fix_vkr", "", WS_CHILD | WS_DISABLED, 0, 0, client->right, client->bottom, parent, NULL, inst, NULL);
        if (!g_child) { log_printf("vkr: could not create the output window (error %lu)", GetLastError()); return 0; }
        if (maps_wanted()) { make_maps(); g_maps_live = 1; }
        if (!vkr_start(inst, g_child, &g_options, log_adapter)) { DestroyWindow(g_child); g_child = NULL; return 0; }
        log_printf("vkr: output window %p over game window %p, %ldx%ld", (void *)g_child, (void *)parent, client->right, client->bottom);
    } else {
        RECT have;
        GetClientRect(g_child, &have);
        if (have.right != client->right || have.bottom != client->bottom)
            SetWindowPos(g_child, HWND_TOP, 0, 0, client->right, client->bottom, SWP_NOACTIVATE);
    }
    return 1;
}

static void show_child(int show)
{
    if (g_child && (IsWindowVisible(g_child) != 0) != (show != 0)) ShowWindow(g_child, show ? SW_SHOWNA : SW_HIDE);
}

static HRESULT WINAPI my_SetViewport(IDirect3DDevice7 *d, D3DVIEWPORT7 *vp)
{
    if (vp) {
        if (g_report_at && g_frame_no == g_report_at)
            log_printf("vkr:   viewport set after %lu draws: %lux%lu at %lu,%lu depth %g..%g", (unsigned long)f_ndraws, vp->dwWidth, vp->dwHeight, vp->dwX, vp->dwY, (double)vp->dvMinZ, (double)vp->dvMaxZ);
        if (memcmp(&s_viewport, vp, sizeof(*vp))) st_viewports++;
        s_viewport = *vp;
    }
    return real_SetViewport(d, vp);
}

/* While our renderer is on, the game must not paint over the key colour. */
static HRESULT WINAPI my_Clear(IDirect3DDevice7 *d, DWORD count, D3DRECT *rects, DWORD flags, D3DCOLOR color, D3DVALUE z, DWORD stencil)
{
    if (g_active && (flags & D3DCLEAR_ZBUFFER)) {
        st_zclears++;
        if (g_report_at && g_frame_no == g_report_at) log_printf("vkr:   depth cleared after %lu draws (%lu rects)", (unsigned long)f_ndraws, count);
    }
    if (g_active && !g_swallow_only) {
        /* remembered for the pass the next draw opens; applied to that pass's rectangle */
        if (flags & D3DCLEAR_ZBUFFER) f_clear_depth = 1;
        if (flags & D3DCLEAR_TARGET) { f_clear_color = 1; f_clear_argb = color; }
        if (f_keyed) flags &= ~D3DCLEAR_TARGET; /* (without a frame of ours the game's own picture is shown: its clear stays) */
        if (!flags) return D3D_OK;
    }
    return real_Clear(d, count, rects, flags, color, z, stencil);
}

/* Read the game's render surface and collect what is not the key colour into g_ov, in
 * bands of rows; bands without content are skipped altogether. */
static void read_overlay(IDirectDrawSurface7 *rend)
{
    DDSURFACEDESC2 sd;
    f_frame.overlay = NULL;
    f_frame.overlay_nruns = 0;
    memset(&sd, 0, sizeof(sd));
    sd.dwSize = sizeof(sd);
    g_own_lock = 1;
    if (SUCCEEDED(IDirectDrawSurface7_Lock(rend, NULL, &sd, DDLOCK_READONLY | DDLOCK_WAIT, NULL))) {
        const DDPIXELFORMAT *pf = &sd.ddpfPixelFormat;
        int w = (int)sd.dwWidth, h = (int)sd.dwHeight, bytes = (int)pf->dwRGBBitCount / 8, y, c;
        DWORD masks[3] = { pf->dwRBitMask, pf->dwGBitMask, pf->dwBBitMask };
        DWORD key = pf->dwRBitMask | pf->dwBBitMask; /* magenta in this format */
        int shift[3], width[3], run_open = 0;
        for (c = 0; c < 3; c++) {
            shift[c] = width[c] = 0;
            while (masks[c] && !((masks[c] >> shift[c]) & 1)) shift[c]++;
            while ((masks[c] >> (shift[c] + width[c])) & 1) width[c]++;
        }
        if (g_ov_w != w || g_ov_h != h) { free(g_ov); g_ov = malloc((size_t)w * h * 4); g_ov_w = w; g_ov_h = h; }
        if (g_ov && (bytes == 2 || bytes == 4) && masks[0] && masks[1] && masks[2]) {
            for (y = 0; y < h; y += BAND) {
                int y1 = y + BAND < h ? y + BAND : h, yy, x, any = 0;
                for (yy = y; yy < y1 && !any; yy++) {
                    const BYTE *row = (const BYTE *)sd.lpSurface + (size_t)yy * sd.lPitch;
                    DWORD diff = 0;
                    if (bytes == 2) { const WORD *p = (const WORD *)row; for (x = 0; x < w; x++) diff |= p[x] ^ key; }
                    else { const DWORD *p = (const DWORD *)row; for (x = 0; x < w; x++) diff |= (p[x] ^ key) & (masks[0] | masks[1] | masks[2]); }
                    any = diff != 0;
                }
                if (!any) { run_open = 0; continue; }
                for (yy = y; yy < y1; yy++) {
                    const BYTE *row = (const BYTE *)sd.lpSurface + (size_t)yy * sd.lPitch;
                    uint8_t *out = g_ov + (size_t)yy * w * 4;
                    for (x = 0; x < w; x++, out += 4) {
                        DWORD px = bytes == 2 ? ((const WORD *)row)[x] : (((const DWORD *)row)[x] & (masks[0] | masks[1] | masks[2]));
                        if (px == key) { out[0] = out[1] = out[2] = out[3] = 0; continue; }
                        for (c = 0; c < 3; c++) out[c] = (uint8_t)(((px & masks[c]) >> shift[c]) * 255 / ((1u << width[c]) - 1));
                        out[3] = 255;
                    }
                }
                if (run_open) f_frame.overlay_runs[f_frame.overlay_nruns - 1].y1 = y1;
                else if (f_frame.overlay_nruns < 32) {
                    f_frame.overlay_runs[f_frame.overlay_nruns].y0 = y;
                    f_frame.overlay_runs[f_frame.overlay_nruns].y1 = y1;
                    f_frame.overlay_nruns++;
                    run_open = 1;
                }
            }
            f_frame.overlay = g_ov; f_frame.overlay_w = w; f_frame.overlay_h = h;
        }
        IDirectDrawSurface7_Unlock(rend, NULL);
    }
    g_own_lock = 0;
}

/* Called when the game presents. Returns 1 if our picture was shown in its place. */
