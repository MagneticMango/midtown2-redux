/* Where things go on the screen: the plain arithmetic of modules display and hud, without
 * Windows or the game, so that tests/host/test_placement.c can check it on any machine. */
#ifndef MM2FIX_PLACEMENT_H
#define MM2FIX_PLACEMENT_H

/* display: the area of a window (cw x ch) that a picture (pw x ph) fills: all of it, or
 * with keep_aspect the largest area of the picture's shape, in the middle. out: left,
 * top, right, bottom. */
static inline void display_fit(int pw, int ph, int cw, int ch, int keep_aspect, int out[4])
{
    int dw = cw, dh = ch;
    if (keep_aspect) {
        if (dw * ph > dh * pw) dw = dh * pw / ph; else dh = dw * ph / pw;
    }
    out[0] = (cw - dw) / 2; out[1] = (ch - dh) / 2; out[2] = out[0] + dw; out[3] = out[1] + dh;
}

/* display: the size a race is drawn at. set (from [display] Width/Height, or the F9 menu's
 * line): 0 = the screen's, -1 = the one the game's own options asked for (asked), else as
 * set, also larger than the screen (drawn at that size and made smaller in the window). A
 * size the renderer cannot take (below 320x240, above 8192) is the screen's. out: w, h. */
static inline void display_race_size(int set_w, int set_h, int asked_w, int asked_h, int screen_w, int screen_h, int out[2])
{
    int w = set_w, h = set_h;
    if (set_w < 0 || set_h < 0) { w = asked_w; h = asked_h; }
    if (w < 320 || h < 240 || w > 8192 || h > 8192) { w = screen_w; h = screen_h; }
    out[0] = w; out[1] = h;
}

/* display: the frame limit as the shortest time per frame, in microseconds. fps (from
 * [display] MaxFps or the F9 menu's line): -1 = the screen's refresh rate (refresh; 60 when
 * not known), 0 = none (0 back). */
static inline long display_frame_us(int fps, int refresh)
{
    if (fps < 0) fps = refresh > 1 ? refresh : 60;
    return fps > 0 ? 1000000L / fps : 0;
}

/* display: a position in the window, along one axis, as the game's picture counts it
 * (the mouse over the bars beside the picture counts as its edge). */
static inline int display_to_picture(int at, int dest_start, int dest_len, int pic_len)
{
    int v = (at - dest_start) * pic_len / dest_len;
    return v < 0 ? 0 : v >= pic_len ? pic_len - 1 : v;
}

/* hud: how much larger than the game draws them the HUD's pieces get on a frame fh high
 * (never smaller than the game draws them). */
static inline double hud_scale(int fh, int percent)
{
    double s = fh / 480.0 * percent / 100.0;
    return s < 1.0 ? 1.0 : s;
}

/* hud: copies wholly inside the middle of the screen are the pause menu's labels (and
 * messages): left where the game puts them, its click areas depend on it. */
static inline int hud_is_central(int x, int y, int w, int h, int fw, int fh)
{
    /* a fiftieth of the height to spare: the "Resume Driving" box ends a pixel below nine
     * tenths (1297 of 1440), was taken for a piece of the HUD and enlarged out of its
     * place (seen by the owner at 2560x1440; research 65) */
    int m = fh / 50;
    return x >= fw / 5 - m && x + w <= fw * 4 / 5 + m && y >= fh / 10 - m && y + h <= fh * 9 / 10 + m;
}

/* hud: is a menu up over the race? The pause menu and its option screens are drawn with the
 * same copies as the HUD, and their pieces lie anywhere (the controls screen reaches from
 * a twentieth to nineteen twentieths of the width). While one is up the game draws no HUD,
 * and a menu shows at least two pieces a quarter of the picture wide, which the HUD
 * never does. So: the last frame's count of wide pieces decides for this frame. (The
 * first frame of a menu is judged piece by piece, as before.) */
typedef struct { int wide_now, wide_last; } hud_frames;
static inline void hud_next_frame(hud_frames *f) { f->wide_last = f->wide_now; f->wide_now = 0; }

/* hud: is this copy (w x h at x, y on a frame fw x fh) a piece of the HUD to enlarge? */
static inline int hud_enlarge(hud_frames *f, int x, int y, int w, int h, int fw, int fh)
{
    if (w >= fw / 4) f->wide_now++;
    if (f->wide_last >= 2) return 0;
    return !hud_is_central(x, y, w, h, fw, fh) && fh > 480 && w > 0 && h > 0 && w < fw && h < fh;
}

/* hud: where a scaled span goes: spans in the outer thirds keep their (scaled) distance
 * to that edge, spans in the middle third keep their (scaled) distance to the middle. */
static inline void hud_place(int pos, int len, int total, double s, int *out_pos, int *out_len)
{
    int nlen = (int)(len * s + 0.5), centre = pos + len / 2;
    if (centre < total / 3) *out_pos = (int)(pos * s + 0.5);
    else if (centre > total * 2 / 3) *out_pos = total - (int)((total - pos - len) * s + 0.5) - nlen;
    else *out_pos = total / 2 + (int)((pos - total / 2) * s + (pos < total / 2 ? -0.5 : 0.5)); /* a row of digits spreads from the middle */
    /* The rule can send a span out of the frame: one in the middle third but far from the
     * middle, at a large scale (host test: 256 wide at 1152 of 3840, scale 2.7, went to
     * -154). Never seen on a screen; it stays inside all the same. */
    if (*out_pos + nlen > total) *out_pos = total - nlen;
    if (*out_pos < 0) *out_pos = 0;
    *out_len = nlen;
}

#endif
