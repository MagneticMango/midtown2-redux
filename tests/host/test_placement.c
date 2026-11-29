/* sources:
 * Where the picture sits in the window (display) and where the HUD's pieces go (hud). */
#include "../../src/modules/placement.h"
#include <stdio.h>

static int fails;
#define CHECK(cond, ...) do { if (!(cond)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void fit_is(int pw, int ph, int cw, int ch, int keep, int l, int t, int r, int b)
{
    int o[4];
    display_fit(pw, ph, cw, ch, keep, o);
    CHECK(o[0] == l && o[1] == t && o[2] == r && o[3] == b, "%dx%d in %dx%d keep=%d: %d,%d-%d,%d, expected %d,%d-%d,%d", pw, ph, cw, ch, keep, o[0], o[1], o[2], o[3], l, t, r, b);
}

int main(void)
{
    static const int sizes[][2] = { { 1280, 960 }, { 1280, 800 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
    unsigned k;
    int x, pos, len;

    /* ---- display ---- */
    fit_is(640, 480, 1280, 960, 1, 0, 0, 1280, 960);       /* the same shape: all of the window */
    fit_is(640, 480, 1920, 1080, 1, 240, 0, 1680, 1080);   /* a wide window: bars left and right */
    fit_is(640, 480, 1280, 800, 1, 107, 0, 1173, 800);     /* the Deck's screen */
    fit_is(640, 480, 1080, 1920, 1, 0, 555, 1080, 1365);   /* a tall window: bars above and below */
    fit_is(640, 480, 1920, 1080, 0, 0, 0, 1920, 1080);     /* KeepAspect=0: stretched */
    fit_is(1920, 1080, 1920, 1080, 1, 0, 0, 1920, 1080);   /* a race at the window's size */
    /* the mouse: every pixel of the picture can be reached, the bars count as the edge */
    for (x = 0; x < 640; x++) {
        int mid = 240 + (x * 1440 + 720) / 640; /* the middle of pixel x as shown in a 1920 wide window */
        CHECK(display_to_picture(mid, 240, 1440, 640) == x, "the middle of picture column %d maps to %d", x, display_to_picture(mid, 240, 1440, 640));
    }
    CHECK(display_to_picture(0, 240, 1440, 640) == 0, "over the left bar");
    CHECK(display_to_picture(1919, 240, 1440, 640) == 639, "over the right bar");
    CHECK(display_to_picture(240, 240, 1440, 640) == 0 && display_to_picture(1679, 240, 1440, 640) == 639, "the picture's first and last column");
    {   /* the frame limit ([display] MaxFps, the F9 menu's line): microseconds per frame; -1 the
         * screen's refresh rate (60 when it is not known), 0 none */
        CHECK(display_frame_us(30, 144) == 33333, "30 fps: %ld", display_frame_us(30, 144));
        CHECK(display_frame_us(144, 60) == 6944, "144 fps: %ld", display_frame_us(144, 60));
        CHECK(display_frame_us(-1, 120) == 8333, "the screen's 120 Hz: %ld", display_frame_us(-1, 120));
        CHECK(display_frame_us(-1, 0) == 16666 && display_frame_us(-1, 1) == 16666, "the screen's rate not known: 60");
        CHECK(display_frame_us(0, 60) == 0, "0: no limit, got %ld", display_frame_us(0, 60));
        CHECK(display_frame_us(5, 60) == 200000 && display_frame_us(100000, 60) == 10, "5 fps and 100000 fps as asked (%ld)", display_frame_us(100000, 60));
    }
    {   /* the race's size from [display] Width/Height (or the F9 menu's line): 0 the screen's,
         * -1 the one the game's own options ask for, otherwise as set, also above the screen's */
        int o[2];
        display_race_size(0, 0, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 2560 && o[1] == 1440, "0x0: the screen's, got %dx%d", o[0], o[1]);
        display_race_size(-1, -1, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 640 && o[1] == 480, "-1: what the game asks for, got %dx%d", o[0], o[1]);
        display_race_size(-1, -1, 1600, 1200, 2560, 1440, o);
        CHECK(o[0] == 1600 && o[1] == 1200, "-1: what the game asks for (1600x1200), got %dx%d", o[0], o[1]);
        display_race_size(1280, 720, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 1280 && o[1] == 720, "set below the screen, got %dx%d", o[0], o[1]);
        display_race_size(3840, 2160, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 3840 && o[1] == 2160, "set above the screen, got %dx%d", o[0], o[1]);
        display_race_size(100, 80, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 2560 && o[1] == 1440, "too small to be a race: the screen's, got %dx%d", o[0], o[1]);
        display_race_size(9000, 5000, 640, 480, 2560, 1440, o);
        CHECK(o[0] == 2560 && o[1] == 1440, "larger than the renderer takes (8192): the screen's, got %dx%d", o[0], o[1]);
        display_race_size(-1, -1, 0, 0, 2560, 1440, o);
        CHECK(o[0] == 2560 && o[1] == 1440, "-1 with nothing asked: the screen's, got %dx%d", o[0], o[1]);
    }

    /* ---- hud ---- */
    CHECK(hud_scale(480, 60) == 1.0 && hud_scale(720, 60) == 1.0, "never smaller than the game draws it");
    CHECK(hud_scale(960, 60) > 1.19 && hud_scale(960, 60) < 1.21, "960 lines at 60 percent");
    CHECK(hud_scale(1080, 100) == 2.25, "1080 lines at 100 percent");
    CHECK(hud_is_central(500, 400, 200, 40, 1280, 960), "a pause menu label");
    CHECK(!hud_is_central(10, 900, 120, 50, 1280, 960) && !hud_is_central(1100, 20, 150, 40, 1280, 960), "pieces at the edges");
    CHECK(!hud_is_central(200, 400, 200, 40, 1280, 960), "a piece reaching out of the middle is the HUD's");
    /* the pause menu as logged at 2560x1440 (research 65): four rows and the "Resume Driving" box,
     * whose lower edge lies one pixel below nine tenths of the height. All five are the menu's. */
    CHECK(hud_is_central(512, 288, 1536, 115, 2560, 1440) && hud_is_central(512, 720, 1536, 115, 2560, 1440), "the pause menu's rows at 2560x1440");
    CHECK(hud_is_central(1280, 1181, 768, 116, 2560, 1440), "the pause menu's Resume Driving box at 2560x1440 (ends at 1297 of 1440)");
    for (k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        /* the same box at other sizes, a pixel more or less by rounding */
        int fw = sizes[k][0], fh = sizes[k][1], d;
        for (d = -1; d <= 1; d++)
            CHECK(hud_is_central(fw / 2, fh * 1181 / 1440 + d, fw * 3 / 10, fh * 116 / 1440 + 1, fw, fh), "the Resume Driving box at %dx%d, %+d", fw, fh, d);
        /* and the HUD's own pieces stay the HUD's: within a twentieth of an edge */
        CHECK(!hud_is_central(fw / 40, fh - fh / 20 - 40, 120, 40, fw, fh) && !hud_is_central(fw - fw / 40 - 150, fh / 40, 150, 40, fw, fh), "pieces at the edges at %dx%d", fw, fh);
    }
    for (k = 0; k < sizeof(sizes) / sizeof(sizes[0]); k++) {
        int total = sizes[k][0], np, nl;
        double s = hud_scale(sizes[k][1], 60);
        /* what touches an edge keeps touching it, what is centred stays centred */
        hud_place(0, 64, total, s, &np, &nl);
        CHECK(np == 0 && nl == (int)(64 * s + 0.5), "%d wide: a piece at the left edge went to %d", total, np);
        hud_place(total - 64, 64, total, s, &np, &nl);
        CHECK(np + nl == total, "%d wide: a piece at the right edge ends at %d", total, np + nl);
        hud_place(total / 2 - 32, 64, total, s, &np, &nl);
        CHECK(np + nl / 2 >= total / 2 - 1 && np + nl / 2 <= total / 2 + 1, "%d wide: a centred piece has its middle at %d", total, np + nl / 2);
        /* nothing leaves the frame: every piece up to 256 wide, anywhere */
        for (len = 16; len <= 256; len *= 2)
            for (pos = 0; pos + len <= total; pos++) {
                hud_place(pos, len, total, s, &np, &nl);
                if (np < 0 || np + nl > total) { CHECK(0, "%d wide, scale %.2f: a piece %d wide at %d goes to %d..%d, out of the frame", total, s, len, pos, np, np + nl); pos = total; len = 512; }
            }
        /* pieces that follow each other inside one third still follow each other (digits of a row) */
        for (pos = 8; pos + 96 < total / 3 - 16; pos += 7) {
            int ap, al, bp, bl;
            hud_place(pos, 32, total, s, &ap, &al); hud_place(pos + 32, 32, total, s, &bp, &bl);
            if (bp - (ap + al) < -1 || bp - (ap + al) > 1) { CHECK(0, "%d wide: neighbours at %d and %d end up %d apart", total, pos, pos + 32, bp - (ap + al)); break; }
        }
    }
    {
        /* A menu over the race (pause menu and its option screens): nothing is enlarged. The
         * copies of one frame as logged at 2560x1440 (research 66). */
        static const int driving[][4] = { { 129, 12, 8, 1428 }, { 41, 56, 102, 1326 }, { 20, 23, 16, 1386 }, { 10, 43, 8, 1381 } };
        static const int controls[][4] = { { 25, 29, 1395, 895 }, { 300, 6, 1420, 906 }, { 920, 48, 1395, 847 }, { 920, 48, 243, 271 }, { 920, 23, 243, 319 },
            { 20, 21, 1143, 319 }, { 2304, 116, 128, 144 }, { 920, 115, 128, 1181 }, { 920, 115, 1510, 1181 }, { 25, 29, 243, 607 }, { 200, 6, 268, 618 }, { 418, 1, 450, 906 } };
        static const int paused[][4] = { { 1536, 115, 512, 288 }, { 1536, 115, 512, 432 }, { 768, 116, 1280, 1181 } };
        hud_frames fr = { 0, 0 };
        int frame, n;
        unsigned i;
        for (frame = 0; frame < 3; frame++) {   /* driving: every piece enlarged, in every frame */
            for (i = 0, n = 0; i < 4; i++) n += hud_enlarge(&fr, driving[i][2], driving[i][3], driving[i][0], driving[i][1], 2560, 1440);
            CHECK(n == 4, "driving, frame %d: %d of 4 pieces enlarged", frame, n);
            hud_next_frame(&fr);
        }
        for (frame = 0; frame < 3; frame++) {   /* the controls screen: from its second frame on nothing is enlarged */
            for (i = 0, n = 0; i < sizeof(controls) / sizeof(controls[0]); i++) n += hud_enlarge(&fr, controls[i][2], controls[i][3], controls[i][0], controls[i][1], 2560, 1440);
            if (frame > 0) CHECK(n == 0, "controls screen, frame %d: %d pieces enlarged", frame, n);
            hud_next_frame(&fr);
        }
        for (i = 0, n = 0; i < 3; i++) n += hud_enlarge(&fr, paused[i][2], paused[i][3], paused[i][0], paused[i][1], 2560, 1440);
        CHECK(n == 0, "back on the pause menu: %d pieces enlarged", n);
        hud_next_frame(&fr);
        for (i = 0, n = 0; i < 4; i++) n += hud_enlarge(&fr, driving[i][2], driving[i][3], driving[i][0], driving[i][1], 2560, 1440);
        hud_next_frame(&fr);   /* (the one frame after a menu shuts still counts as the menu's) */
        for (i = 0, n = 0; i < 4; i++) n += hud_enlarge(&fr, driving[i][2], driving[i][3], driving[i][0], driving[i][1], 2560, 1440);
        CHECK(n == 4, "driving again: %d of 4 pieces enlarged", n);
        /* one wide piece alone (a message across the screen) is no menu */
        hud_next_frame(&fr);
        hud_enlarge(&fr, 400, 20, 900, 60, 2560, 1440);
        hud_next_frame(&fr);
        for (i = 0, n = 0; i < 4; i++) n += hud_enlarge(&fr, driving[i][2], driving[i][3], driving[i][0], driving[i][1], 2560, 1440);
        CHECK(n == 4, "after a frame with one wide piece: %d of 4 pieces enlarged", n);
    }
    if (!fails) printf("ok\n");
    return fails != 0;
}
