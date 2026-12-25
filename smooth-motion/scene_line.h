/* Smooth Motion scene core, optional part: line, as scene_frame.h declares it. Included by a port's Smooth Motion scene
 * file (not compiled on its own) after scene_frame.h, in the place where the port would define line itself. A port with
 * another line of its own leaves it out.
 * The Tri members used here: m, sx, sy, rgb, gx, gy, drawn. The port draws a corner whose bit in drawn is set, and pairs
 * it with an older one, at gx and gy instead of sx and sy. */
#ifndef SMOOTH_MOTION_SCENE_LINE_H
#define SMOOTH_MOTION_SCENE_LINE_H

#include "scene_frame.h"

/* A line as a 1-pixel-wide quad along its major axis, both end points included like the GPU's. */
static void line(uint32_t p0, uint32_t p1, uint32_t c0, uint32_t c1, uint32_t cmd, int gour) {
    const int x0 = sext11(p0), y0 = sext11(p0 >> 16), x1 = sext11(p1), y1 = sext11(p1 >> 16);
    if (abs(x1 - x0) > 1023 || abs(y1 - y0) > 511) return; /* the GPU skips it */
    const int xmajor = abs(x1 - x0) >= abs(y1 - y0);
    const int ex = xmajor ? (x1 >= x0 ? 1 : -1) : 0, ey = xmajor ? 0 : (y1 >= y0 ? 1 : -1);
    /* Corners: start, end (+1 along the major axis), each widened by one pixel across it. */
    const int sx0 = x0 + (ex < 0 ? 1 : 0), sy0 = y0 + (ey < 0 ? 1 : 0);
    const int sx1 = x1 + (ex > 0 ? 1 : 0), sy1 = y1 + (ey > 0 ? 1 : 0);
    const int wx = xmajor ? 0 : 1, wy = xmajor ? 1 : 0;
    const int qx[4] = {sx0, sx1, sx0 + wx, sx1 + wx}, qy[4] = {sy0, sy1, sy0 + wy, sy1 + wy};
    const uint32_t qc[4] = {c0, c1, c0, c1};
    /* Drawn where the GPU draws it above 1x (gpu_gl_renderer.c line_to_quad), same corner order: pixel centres p0..p1
     * extended half a pixel along the major axis at both ends, +-0.5 px across the minor axis. The integer quad above
     * (kept for pairing) has another slope on a diagonal, dy / (dx + 1): with it the in-betweens drew a diagonal HUD
     * line (a radar's pointer, a label's leader line, a scope's cross) on other pixels than the game frames, and it
     * shimmered at the game's frame rate. */
    const float fdx = (float)(x1 - x0), fdy = (float)(y1 - y0);
    float lex, ley, lnx, lny;
    if (xmajor) {
        const float s = fdx < 0.0f ? -1.0f : 1.0f;
        lex = 0.5f * s; ley = fdx != 0.0f ? 0.5f * s * fdy / fdx : 0.0f;
        lnx = 0.0f; lny = 0.5f;
    } else {
        const float s = fdy < 0.0f ? -1.0f : 1.0f;
        ley = 0.5f * s; lex = 0.5f * s * fdx / fdy;
        lnx = 0.5f; lny = 0.0f;
    }
    const float lax = (float)x0 + 0.5f - lex, lay = (float)y0 + 0.5f - ley;
    const float lbx = (float)x1 + 0.5f + lex, lby = (float)y1 + 0.5f + ley;
    const float gq[4] = {lax - lnx, lbx - lnx, lax + lnx, lbx + lnx};
    const float hq[4] = {lay - lny, lby - lny, lay + lny, lby + lny};
    static const int tris[2][3] = {{0, 1, 2}, {1, 2, 3}};
    for (int q = 0; q < 2; q++) {
        Tri* t = new_tri();
        if (!t) return;
        if (cmd & 2) t->m.semi = (int16_t)((s_e1 >> 5) & 3);
        if (gour && (s_e1 & 0x200)) t->m.flags |= PSX_PRESENTATION_DITHER;
        for (int k = 0; k < 3; k++) {
            const int v = tris[q][k];
            t->sx[k] = (int16_t)qx[v];
            t->sy[k] = (int16_t)qy[v];
            t->rgb[k] = qc[v] & 0xFFFFFFu;
            t->gx[k] = gq[v];
            t->gy[k] = hq[v];
        }
        t->drawn = 7;
    }
}

#endif
