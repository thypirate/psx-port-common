/* Smooth Motion scene core, part 2 of 3: triangles, frame records and in-between positions. Included by a port's Smooth
 * Motion scene file (not compiled on its own), as scene_tags.h.
 *
 * What differs per game stays in the port's scene file, defined between the two includes:
 *   Deriv   how a subdivision corner was built. Used here: tok, par, w, homog.
 *   Tri     a triangle of a frame. Used here: m, dx, dy, ax, ay, proj, textured, list, kind, sub_source, skip, zero,
 *           depth, native_sz, near_z, affine, world, gpu_clip, sat, far, gx, gy, ux, uy, drawn, tracked, band, sx, sy, p,
 *           tok, u, v, rgb, grp, rx, ry, ru, rv.
 *   Rec     a frame. Used here: ntris, ax, ay, main_list, staged, tris, key, val, amb, gx, gy, odx, ody, dv, seq,
 *           texture.
 *   SCENE_NOTE_OVERWRITTEN()  a port's debug count of the texture areas filled_by finds overwritten, or ((void)0).
 *   SCENE_OTHER_COMMAND(w, left)  a GP0 command at w that packet does not handle itself (a VRAM upload), with left words to
 *           the packet's end: the words the port took, or 0 to refuse the packet. A port that takes none: unsupported(w).
 *   SCENE_RELEASE_EXTRA(slot, seq)  releases the second VRAM snapshot an older frame left in this slot, in a game that
 *           sometimes takes one before the frame's end; ((void)0) in a game that does not.
 * A game adds its own members. After the include the port defines new_tri, polygon and line (declared below); for line it
 * can include scene_line.h instead.
 * scene_pair.h (part 3) holds the functions that call more of the port's own. */
#ifndef SMOOTH_MOTION_SCENE_FRAME_H
#define SMOOTH_MOTION_SCENE_FRAME_H

#include <stdlib.h>
#include <time.h>
#include "gpu_gl_renderer.h"
#include "gpu_primitive_reject.h"
#include "pgxp.h"
#include "presentation_gpu.h"
#include "scene_tags.h"

/* ------------------------------------------------------------------------------------------------------------ */
/* Capture                                                                                                       */

static uint64_t s_seq = 1;      /* the frame being captured (emulation thread) */
#define SLOTS 6
static Rec* s_rec;              /* SLOTS records, allocated at activation */
static Rec* s_fill;             /* its record */
static _Atomic uint64_t s_rt_latest; /* newest frame whose snapshot completed, in render-thread order */
static uint64_t s_release[SLOTS];    /* render thread: texture version to release when the slot is reused */
/* GPU state while walking (emulation thread; persists across lists like the GPU's own). */
static uint32_t s_e1, s_e2, s_e3, s_e4, s_e5, s_e6;
static int32_t sext11(uint32_t v) { return (int32_t)(v << 21) >> 21; }
static void clip_of(Tri* t) {
    t->m.clip[0] = (int16_t)((s_e3 & 0x3FF) - t->ax);
    t->m.clip[1] = (int16_t)(((s_e3 >> 10) & 0x1FF) - t->ay);
    t->m.clip[2] = (int16_t)((s_e4 & 0x3FF) - t->ax);
    t->m.clip[3] = (int16_t)(((s_e4 >> 10) & 0x1FF) - t->ay);
}

static Tri* new_tri(void); /* the port's: the next triangle of the frame being captured, NULL when it is full */
/* A rectangle as two triangles. */
static void rect_tris(int x, int y, int w, int h, int u0, int v0, uint32_t rgb, int tex, uint32_t cmd,
                      uint16_t clut) {
    for (int q = 0; q < 2; q++) {
        Tri* t = new_tri();
        if (!t) return;
        const int xs[2][3] = {{x, x + w, x}, {x + w, x, x + w}}, ys[2][3] = {{y, y, y + h}, {y, y + h, y + h}};
        for (int k = 0; k < 3; k++) {
            t->sx[k] = (int16_t)xs[q][k];
            t->sy[k] = (int16_t)ys[q][k];
            t->rgb[k] = rgb & 0xFFFFFFu;
            t->u[k] = (uint8_t)(u0 + (xs[q][k] - x)); /* wraps like the GPU; limits below */
            t->v[k] = (uint8_t)(v0 + (ys[q][k] - y));
        }
        t->band = (uint8_t)(!tex ? 2 : 0); /* gp0_exec_mono_rect: widened when it covers the display */
        t->rx = (int16_t)x;
        t->ry = (int16_t)y;
        t->ru = (int16_t)u0;
        t->rv = (int16_t)v0;
        if (tex) {
            t->textured = 2; /* rect: limits from its own extent */
            t->m.flags |= PSX_PRESENTATION_TEXTURED;
            if (cmd & 1) t->m.flags |= PSX_PRESENTATION_RAW_TEXTURE;
            t->m.texpage = (uint16_t)(s_e1 & 0x9FF);
            t->m.clut_x = (uint16_t)((clut & 0x3F) * 16);
            t->m.clut_y = (uint16_t)((clut >> 6) & 0x1FF);
            const int lo_u = u0, hi_u = u0 + w - 1, lo_v = v0, hi_v = v0 + h - 1;
            t->m.uv_limits[0] = (uint16_t)((lo_u >> 8) == (hi_u >> 8) ? (lo_u & 255) : 0);
            t->m.uv_limits[2] = (uint16_t)((lo_u >> 8) == (hi_u >> 8) ? (hi_u & 255) : 255);
            t->m.uv_limits[1] = (uint16_t)((lo_v >> 8) == (hi_v >> 8) ? (lo_v & 255) : 0);
            t->m.uv_limits[3] = (uint16_t)((lo_v >> 8) == (hi_v >> 8) ? (hi_v & 255) : 255);
        }
        if (cmd & 2) t->m.semi = (int16_t)((s_e1 >> 5) & 3);
    }
}

/* Where the GPU draws a projected vertex this frame: its PGXP position (character modes snap or shift it; the
 * seam clamp may keep the integer) and the weld (gpu.c pgxp_weld_vertex: corrected vertices the PS1 draws at the
 * same integer position share the first one's position, so separately transformed parts meet). The in-betweens
 * must start and end on exactly that shape, or a character's shape changes between the game's frames and its
 * in-betweens (faces split, parts wobble). A position more than 2 px from the projection (near-plane vertices,
 * saturated words) keeps the projection: the in-between clips those itself. */
#define WELD_CAP 4096u
typedef struct { uint32_t key, frame; float x, y; uint16_t sz; } WeldSlot;
static WeldSlot s_weld[WELD_CAP];
static struct { uint64_t verts, moved, far, welded; } s_nat;
/* gx/gy (and ux/uy before the weld): the GPU's drawn position of a corner, also for a word with no projection:
 * the GPU still draws its PGXP position (gpu.c pgxp_get_precise_vertex), and welds it. Screen pieces paired with the
 * older frame (render_pair) are lerped between these: between the integer words, a piece sat up to a native pixel off
 * the game frame and its edges jumped at the game's frame rate. */
int gpu_pgxp_weld_enabled(uint64_t* hits); /* gpu.h */
static int s_weld_tri; /* corners (bit k) of the triangle being read that the GPU welds: mark_welded_corners */
/* polygon() calls this for each triangle before its vertex() calls: tri = its corners' places in the packet's vertex
 * words xy, their source addresses xya (0 = none) and their integer positions px/py. The GPU's rule (gpu.c
 * prepare_precise_triangle): the longest precise edge is at least PGXP_WELD_MIN_EDGE = four pixels, and no other corner
 * of the triangle has the same integers. */
static void mark_welded_corners(const int tri[3], const uint32_t* xy, const uint32_t* xya, const int32_t* px,
                                const int32_t* py) {
    float qx[3], qy[3], longest = 0;
    s_weld_tri = 0;
    if (!gte_geometry_correction_enabled() || !gpu_pgxp_weld_enabled(NULL)) return;
    for (int k = 0; k < 3; k++) {
        const int a = tri[k];
        int32_t x16 = px[a] * 65536, y16 = py[a] * 65536;
        if (xya[a]) (void)pgxp_peek_precise_vertex(xya[a], xy[a], px[a], py[a], &x16, &y16);
        qx[k] = (float)x16 / 65536.0f;
        qy[k] = (float)y16 / 65536.0f;
    }
    for (int k = 0; k < 3; k++) {
        const float ex = qx[(k + 1) % 3] - qx[k], ey = qy[(k + 1) % 3] - qy[k];
        if (ex * ex + ey * ey > longest) longest = ex * ex + ey * ey;
    }
    if (longest < 16.0f) return;
    for (int k = 0; k < 3; k++) {
        const int a = tri[k], b = tri[(k + 1) % 3], c = tri[(k + 2) % 3];
        if ((px[a] != px[b] || py[a] != py[b]) && (px[a] != px[c] || py[a] != py[c])) s_weld_tri |= 1 << k;
    }
}
static void drawn_position(Tri* t, int k, uint32_t addr, uint32_t word) {
    const int ix = t->sx[k], iy = t->sy[k];
    int32_t x16 = ix * 65536, y16 = iy * 65536;
    uint16_t sz = 0;
    const int src =
        gte_geometry_correction_enabled() ? pgxp_peek_precise_vertex_depth(addr, word, ix, iy, &x16, &y16, &sz) : 0;
    t->native_sz[k] = (float)sz;
    if (sz == UINT16_MAX) {
        const float full = pgxp_get_unclamped_depth(addr, word);
        if (full > 0) t->native_sz[k] = full;
    }
    float x = (float)x16 / 65536.0f, y = (float)y16 / 65536.0f;
    t->ux[k] = x;
    t->uy[k] = y;
    if (src && (s_weld_tri >> k & 1)) {
        const int vx = ix + t->dx + t->ax, vy = iy + t->dy + t->ay; /* the GPU's key: with the draw offset */
        const uint32_t key = (uint32_t)(uint16_t)vx | ((uint32_t)(uint16_t)vy << 16), frame = (uint32_t)s_seq;
        const uint32_t h = (key * 2654435761u) >> 20;
        for (uint32_t n = 0; n < 16; n++) {
            WeldSlot* w = &s_weld[(h + n) & (WELD_CAP - 1)];
            if (w->frame != frame) { w->frame = frame; w->key = key; w->x = x; w->y = y; w->sz = sz; break; }
            if (w->key != key) continue;
            if (sz && w->sz && abs((int)w->sz - (int)sz) > 1) break; /* gpu.c PGXP_WELD_MAX_DZ: another vertex */
            if ((w->x != x || w->y != y) && fabsf(w->x - x) < 1.0f && fabsf(w->y - y) < 1.0f) {
                x = w->x; y = w->y;
                s_nat.welded++;
            }
            break;
        }
    }
    t->gx[k] = x;
    t->gy[k] = y;
    t->drawn |= (uint8_t)(1u << k);
    if (src) t->tracked = 1;
}
static void native_position(Tri* t, int k, uint32_t addr, uint32_t word, P3* p) {
    drawn_position(t, k, addr, word);
    const float x = t->gx[k], y = t->gy[k];
    if (p->z <= 0.5f) { t->far |= (uint8_t)(1u << k); return; }
    const float ex = p->x / p->z, ey = p->y / p->z;
    if (fabsf(x - ex) > 2.0f || fabsf(y - ey) > 2.0f) {
        t->far |= (uint8_t)(1u << k);
        s_nat.far++;
        return;
    }
    s_nat.verts++;
    if (fabsf(x - ex) > 0.01f || fabsf(y - ey) > 0.01f) s_nat.moved++;
    p->x = x * p->z;
    p->y = y * p->z;
}
/* The PS1 GPU skips a triangle wider than 1023 or taller than 511 pixels (each half of a quad on its own). */
static int oversize(const Tri* t) {
    const int32_t x[3] = {t->sx[0], t->sx[1], t->sx[2]}, y[3] = {t->sy[0], t->sy[1], t->sy[2]};
    return psx_gpu_triangle_oversize(x, y, 0, 1, 2);
}

/* A frame's positions by tag, and its subdivision corners by tag. */
static uint32_t map_find(const Rec* r, uint64_t key) {
    uint32_t h = (uint32_t)(key ^ (key >> 32)) & (MAP_SIZE - 1);
    for (uint32_t n = 0; n < MAP_SIZE; n++, h = (h + 1) & (MAP_SIZE - 1))
        if (r->key[h] == key || !r->key[h]) return h;
    return MAP_SIZE;
}
static const Deriv* deriv_find(const Rec* r, uint64_t tok) {
    uint32_t h = (uint32_t)(tok ^ (tok >> 32)) & (DERIV_CAP * 2 - 1);
    for (uint32_t n = 0; n < DERIV_CAP * 2; n++, h = (h + 1) & (DERIV_CAP * 2 - 1)) {
        if (r->dv[h].tok == tok) return &r->dv[h];
        if (!r->dv[h].tok) return NULL;
    }
    return NULL;
}
/* A vertex the frame transformed but did not draw (amb 2). */
static void stage_put(Rec* r, uint64_t tok, const P3* p) {
    const uint32_t h = map_find(r, tok);
    if (h == MAP_SIZE) return;
    if (!r->key[h]) {
        r->key[h] = tok; r->val[h] = *p; r->amb[h] = 2; r->staged++;
        r->gx[h] = r->gy[h] = NAN;
        r->odx[h] = r->ody[h] = MAP_NO_OFFSET;
        return;
    }
    if (r->amb[h] != 2) return;
    const P3* o = &r->val[h];
    if (fabsf(o->x - p->x) > 0.01f * fabsf(o->z) + 1 || fabsf(o->z - p->z) > 1) r->amb[h] = 1;
}

/* Texture words a (x0 y0 x1 y1, inclusive) against a VRAM copy's rectangle: any of them, all of them. */
static int rect_hit(const int a[4], int x, int y, int w, int h) {
    return a[0] < x + w && x <= a[2] && a[1] < y + h && y <= a[3];
}
static int rect_in(const int a[4], int x, int y, int w, int h) {
    return a[0] >= x && a[2] < x + w && a[1] >= y && a[3] < y + h;
}
/* The frame's VRAM copies (GP0 0x80), in command order; at: triangles recorded before it. See filled_by. */
#define VCOPY_CAP 64
typedef struct { int16_t sx, sy, dx, dy, w, h; uint32_t at; uint8_t list; uint16_t pkt; } VCopy;
static VCopy s_vcopy[VCOPY_CAP];
static uint32_t s_nvcopy;
/* Textures a later copy of the same frame overwrites. A game can copy each character's face into one shared place right
 * before drawing that character. The in-betweens sample the VRAM snapshot taken at the frame's end, which holds only
 * the last copy: every other character drew with that one's face, in the in-betweens only. A textured polygon whose
 * texels or CLUT a later copy overwrites samples instead the source of the copy that filled them before it was drawn:
 * the same words, unchanged in the snapshot as long as no later copy writes there. Otherwise it is left as it was (the
 * port's retarget). */
/* The copy that wrote area a (inclusive x0 y0 x1 y1) last before triangle i, if a later one overwrites it and the
 * earlier one wrote all of it from a source no later copy touches; -1: not overwritten, -2: overwritten, kept. */
static int filled_by(uint32_t i, const int a[4]) {
    int later = 0, last = -1;
    for (uint32_t c = 0; c < s_nvcopy; c++) {
        const VCopy* v = &s_vcopy[c];
        if (!rect_hit(a, v->dx, v->dy, v->w, v->h)) continue;
        if (v->at > i) later = 1;
        else last = (int)c;
    }
    if (!later) return -1;
    SCENE_NOTE_OVERWRITTEN();
    if (last < 0 || !rect_in(a, s_vcopy[last].dx, s_vcopy[last].dy, s_vcopy[last].w, s_vcopy[last].h)) return -2;
    const VCopy* f = &s_vcopy[last];
    const int src[4] = {a[0] + f->sx - f->dx, a[1] + f->sy - f->dy, a[2] + f->sx - f->dx, a[3] + f->sy - f->dy};
    for (uint32_t c = (uint32_t)last + 1; c < s_nvcopy; c++)
        if (rect_hit(src, s_vcopy[c].dx, s_vcopy[c].dy, s_vcopy[c].w, s_vcopy[c].h)) return -2;
    return last;
}
/* The walk through a frame's display lists. */
static uint32_t s_last_unsupported;
static uint8_t s_list_cur, s_kind_cur; /* list index within the frame, primitive kind being parsed */
static uint16_t s_pkt_cur;
static uint32_t s_fills, s_fill_last[3]; /* debug: fills walked, the last one's words */
static uint64_t s_copy[8]; /* debug: the last copies */
static uint32_t s_ncopy, s_copy_wh;
static uint8_t s_vcopy_lost; /* a copy not recorded (full, or wrapping the VRAM edge): no retargeting this frame */
/* The port's: a polygon's words w and their addresses a, and a line, as triangles (new_tri). */
static void polygon(const uint32_t* w, const uint32_t* a);
static void line(uint32_t p0, uint32_t p1, uint32_t c0, uint32_t c1, uint32_t cmd, int gour);
static uint32_t unsupported(const uint32_t* w) { s_last_unsupported = w[0] >> 24; return 0; }
/* Parse one packet's GP0 words. Returns 0 on a command this stage cannot present. */
static int packet(const uint32_t* w, const uint32_t* a, uint32_t n) {
    uint32_t i = 0;
    while (i < n) {
        const uint32_t cmd = w[i] >> 24, left = n - i;
        if (cmd >= 0x20 && cmd < 0x40) {
            const int nv = (cmd & 8) ? 4 : 3, tex = (cmd >> 2) & 1, gour = (cmd >> 4) & 1;
            const uint32_t need = 1u + (uint32_t)(nv * (1 + tex) + (gour ? nv - 1 : 0));
            if (left < need) return 0;
            s_kind_cur = 1;
            polygon(w + i, a + i);
            i += need;
        } else if (cmd >= 0x60 && cmd < 0x80) {
            const int size = (cmd >> 3) & 3, tex = (cmd >> 2) & 1;
            const uint32_t need = 2u + (uint32_t)tex + (size == 0 ? 1u : 0u);
            if (left < need) return 0;
            const uint32_t xy = w[i + 1], uv = tex ? w[i + 2] : 0;
            int rw = 1, rh = 1;
            if (size == 0) { rw = (int)(w[i + 2 + tex] & 0x3FF); rh = (int)((w[i + 2 + tex] >> 16) & 0x1FF); }
            else if (size == 2) rw = rh = 8;
            else if (size == 3) rw = rh = 16;
            if (s_e1 & 0x3000) return 0; /* flipped rectangles */
            s_kind_cur = 2;
            if (rw && rh)
                rect_tris(sext11(xy), sext11(xy >> 16), rw, rh, (int)(uv & 255), (int)((uv >> 8) & 255), w[i],
                          tex, cmd, (uint16_t)(uv >> 16));
            i += need;
        } else if (cmd >= 0x40 && cmd < 0x60) {
            const int gour = (cmd >> 4) & 1, poly = (cmd >> 3) & 1;
            s_kind_cur = 3;
            uint32_t c0 = w[i], p0 = w[i + 1];
            i += 2;
            for (int seg = 0; ; seg++) {
                if (i >= n) return poly ? 1 : 0; /* a polyline may end with the packet */
                if (poly && seg && (w[i] & 0xF000F000u) == 0x50005000u) { i++; break; }
                uint32_t c1 = c0;
                if (gour) { c1 = w[i++]; if (i >= n) return 0; }
                const uint32_t p1 = w[i++];
                line(p0, p1, c0, c1, cmd, gour);
                c0 = c1;
                p0 = p1;
                if (!poly) break;
            }
        } else if (cmd == 0x02) {
            if (left < 3) return 0;
            s_fills++;
            s_kind_cur = 4;
            s_fill_last[0] = w[i]; s_fill_last[1] = w[i + 1]; s_fill_last[2] = w[i + 2];
            const int x = (int)(w[i + 1] & 0x3F0), y = (int)((w[i + 1] >> 16) & 0x1FF);
            const int fw = (int)(((w[i + 2] & 0x3FF) + 15) & ~15u), fh = (int)((w[i + 2] >> 16) & 0x1FF);
            for (int q = 0; q < 2 && fw && fh; q++) {
                Tri* t = new_tri();
                if (!t) return 0;
                t->dx = (int16_t)-t->ax; /* fills address VRAM directly: no offset, no draw area */
                t->dy = (int16_t)-t->ay;
                t->m.clip[0] = (int16_t)(x - t->ax);
                t->m.clip[1] = (int16_t)(y - t->ay);
                t->m.clip[2] = (int16_t)(x + fw - 1 - t->ax);
                t->m.clip[3] = (int16_t)(y + fh - 1 - t->ay);
                t->m.flags = 0;
                t->band = 3; /* a clear of the whole frame fills the wide surface too (glb_wide_clear) */
                const int xs[2][3] = {{x, x + fw, x}, {x + fw, x, x + fw}};
                const int ys[2][3] = {{y, y, y + fh}, {y, y + fh, y + fh}};
                for (int k = 0; k < 3; k++) {
                    t->sx[k] = (int16_t)xs[q][k];
                    t->sy[k] = (int16_t)ys[q][k];
                    t->rgb[k] = w[i] & 0xFFFFFFu;
                }
            }
            i += 3;
        } else if (cmd == 0x80) { /* VRAM copy: a texture side effect unless it writes into the frame's area */
            if (left < 4) return 0;
            const uint32_t dx = w[i + 2] & 0x3FF, dy = (w[i + 2] >> 16) & 0x1FF;
            const uint32_t cw = w[i + 3] & 0x3FF, ch = (w[i + 3] >> 16) & 0x1FF;
            s_copy[s_ncopy++ % 8] = (uint64_t)w[i + 1] | (uint64_t)w[i + 2] << 32;
            s_copy_wh = w[i + 3];
            if (w[i + 1] != w[i + 2]) { /* src == dst: a no-op the game uses as a sync */
                const uint32_t sx = w[i + 1] & 0x3FF, sy = (w[i + 1] >> 16) & 0x1FF;
                const uint32_t rw = ((cw - 1) & 0x3FF) + 1, rh = ((ch - 1) & 0x1FF) + 1; /* 0 = the whole extent */
                if (s_nvcopy < VCOPY_CAP && sx + rw <= 1024 && dx + rw <= 1024 && sy + rh <= 512 && dy + rh <= 512) {
                    VCopy* c = &s_vcopy[s_nvcopy++];
                    c->sx = (int16_t)sx; c->sy = (int16_t)sy; c->dx = (int16_t)dx; c->dy = (int16_t)dy;
                    c->w = (int16_t)rw; c->h = (int16_t)rh;
                    c->at = s_fill ? s_fill->ntris : 0;
                    c->list = s_list_cur; c->pkt = s_pkt_cur;
                } else s_vcopy_lost = 1;
            }
            const uint32_t x1 = s_e3 & 0x3FF, y1 = (s_e3 >> 10) & 0x1FF, x2 = s_e4 & 0x3FF, y2 = (s_e4 >> 10) & 0x1FF;
            if (w[i + 1] != w[i + 2] && dx <= x2 && dx + cw > x1 && dy <= y2 && dy + ch > y1) {
                s_last_unsupported = cmd; /* src == dst: a no-op the game uses as a sync */
                return 0;
            }
            i += 4;
        } else if (cmd == 0xE1) { s_e1 = w[i++]; }
        else if (cmd == 0xE2) { s_e2 = w[i++]; }
        else if (cmd == 0xE3) { s_e3 = w[i++]; }
        else if (cmd == 0xE4) { s_e4 = w[i++]; }
        else if (cmd == 0xE5) { s_e5 = w[i++]; }
        else if (cmd == 0xE6) { s_e6 = w[i++]; }
        else if (cmd == 0x00 || cmd == 0x01 || (cmd >= 0x03 && cmd < 0x20) || (cmd >= 0xE0 && cmd < 0xF0)) i++;
        else {
            const uint32_t used = SCENE_OTHER_COMMAND(w + i, left);
            if (!used) return 0;
            i += used;
        }
    }
    return 1;
}

/* The frame's VRAM snapshot is done: its record can be presented. user: the frame's number. */
static void snapshot_ready(void* user, uint64_t version) { /* render thread, in command order */
    const uint64_t seq = (uint64_t)(uintptr_t)user;
    Rec* r = &s_rec[seq % SLOTS];
    const uint32_t slot = (uint32_t)(seq % SLOTS);
    if (s_release[slot]) psx_presentation_gpu_release(s_release[slot]);
    s_release[slot] = version;
    SCENE_RELEASE_EXTRA(slot, seq);
    if (atomic_load(&r->seq) != seq || !version) return;
    r->texture = version;
    atomic_store(&s_rt_latest, seq);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Material                                                                                                      */

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}
/* The filter the game frame samples a textured triangle with (gpu_gl_renderer.c gpu_textured_triangle): bilinear
 * and xBR every textured primitive, HUD, sprites and affine pieces included; "stable" only proven 3D geometry, the
 * rest nearest. With the filter given only to perspective-textured triangles, modes 1 and 3 drew the HUD and the
 * affine pieces nearest in between and filtered on the game frames (a sharp/soft flicker at the game's frame rate), and
 * "stable" with perspective texturing off drew every in-between nearest. */
static uint8_t tri_filter(const Tri* t) {
    return (uint8_t)(s_filter == 2 && !t->tracked ? 0 : s_filter);
}
static void tri_limits(const Tri* t, int persp, PsxPresentationMaterial* m, float uv[3][2]) {
    int us[3], vs[3], lo_u = 255, hi_u = 0, lo_v = 255, hi_v = 0;
    for (int k = 0; k < 3; k++) {
        us[k] = t->u[k];
        vs[k] = t->v[k];
        if (us[k] < lo_u) lo_u = us[k];
        if (us[k] > hi_u) hi_u = us[k];
        if (vs[k] < lo_v) lo_v = vs[k];
        if (vs[k] > hi_v) hi_v = vs[k];
    }
    if (!persp) { /* affine: the native center-sampling compensation (gpu_uv.h) */
        const long dudx = -(long)(t->sy[1] - t->sy[0]) * us[2] - (long)(t->sy[2] - t->sy[1]) * us[0] -
                          (long)(t->sy[0] - t->sy[2]) * us[1];
        const long dvdx = -(long)(t->sy[1] - t->sy[0]) * vs[2] - (long)(t->sy[2] - t->sy[1]) * vs[0] -
                          (long)(t->sy[0] - t->sy[2]) * vs[1];
        const long dudy = (long)(t->sx[1] - t->sx[0]) * us[2] + (long)(t->sx[2] - t->sx[1]) * us[0] +
                          (long)(t->sx[0] - t->sx[2]) * us[1];
        const long dvdy = (long)(t->sx[1] - t->sx[0]) * vs[2] + (long)(t->sx[2] - t->sx[1]) * vs[0] +
                          (long)(t->sx[0] - t->sx[2]) * vs[1];
        const long area2 = (long)(t->sx[1] - t->sx[0]) * (t->sy[2] - t->sy[0]) -
                           (long)(t->sx[2] - t->sx[0]) * (t->sy[1] - t->sy[0]);
        long du = 0, dv = 0;
        if (area2) {
            du = dudx == 0 ? dudy : (dudy == 0 ? dudx : 0);
            dv = dvdx == 0 ? dvdy : (dvdy == 0 ? dvdx : 0);
            if (area2 < 0) { du = -du; dv = -dv; }
        }
        if (du > 0 && hi_u > lo_u) hi_u--;
        if (du < 0 && hi_u > lo_u) lo_u++;
        if (dv > 0 && hi_v > lo_v) hi_v--;
        if (dv < 0 && hi_v > lo_v) lo_v++;
        for (int k = 0; k < 3; k++) {
            uv[k][0] = (float)(us[k] + (du < 0));
            uv[k][1] = (float)(vs[k] + (dv < 0));
        }
    } else {
        for (int k = 0; k < 3; k++) { uv[k][0] = (float)us[k]; uv[k][1] = (float)vs[k]; }
    }
    m->uv_limits[0] = (uint16_t)lo_u;
    m->uv_limits[1] = (uint16_t)lo_v;
    m->uv_limits[2] = (uint16_t)hi_u;
    m->uv_limits[3] = (uint16_t)hi_v;
}
/* Does native-wide widen this full-width candidate (gpu.c: gp0_exec_mono_quad, gp0_exec_mono_rect, the fill's
 * gr_wide_clear)? Positions are pre-offset (sx) or area-relative (sx + dx); w, h the native display size. */
static int widened(const Tri* t, int w, int h) {
    int lo_x = t->sx[0], hi_x = t->sx[0], lo_y = t->sy[0], hi_y = t->sy[0];
    for (int k = 1; k < 3; k++) {
        if (t->sx[k] < lo_x) lo_x = t->sx[k];
        if (t->sx[k] > hi_x) hi_x = t->sx[k];
        if (t->sy[k] < lo_y) lo_y = t->sy[k];
        if (t->sy[k] > hi_y) hi_y = t->sy[k];
    }
    const int whole = lo_x <= 0 && hi_x >= w && lo_y <= 0 && hi_y >= h;
    /* The sides it reaches: bit 0 left, bit 1 right. */
    if (t->band == 3) return lo_x + t->dx == 0 ? 3 : 0; /* a clear starting at the buffer's base */
    /* Any height, once the draw offset applies: the renderer draws every flat rectangle spanning the 4:3 width
     * across the whole wide surface (gpu_gl_renderer.c gpu_flat_rect, sw_draw_flat_rect). Rects (band 2) and
     * semi-transparent axis-aligned quads (band 1, gp0_exec_mono_quad's one-rect path) reach it as flat rects;
     * opaque band-1 bars are widened by gp0_exec_mono_quad's band extension, which tests the same width. A
     * full-screen additive glare or a subtractive letterbox fade, a little wider than the display, fills the native
     * frames' side margins, so it widens in between too. Unwidened, the margins lost it in every in-between: the
     * screen's sides flickered. */
    const int spans = lo_x + t->dx <= 0 && hi_x + t->dx >= w;
    /* gp0_exec_mono_quad's band extension also carries an axis-aligned quad (any corner order) that continues past
     * one side of the display to that side of the wide surface: side masks with their corners column by column
     * (band 4). Spanning the width in that order, only a semi-transparent one is widened (its one-rect path). */
    const int edge = (lo_x + t->dx < 0) | (hi_x + t->dx > w) << 1;
    if (t->band == 4) return spans ? (t->m.semi >= 0 ? 3 : 0) : edge;
    if (whole || spans) return 3;
    return t->band == 1 ? edge : 0;
}
/* A vertex colour as the native GPU draws it: untextured primitives (flat, Gouraud, lines, rectangles, fills) are
 * converted to 15-bit on the way in (gpu.c rgb888_to_rgb555) and drawn in the k*8/255 basis (accurate blending),
 * textured ones modulate with the full 8 bits. Without this the in-betweens drew a full-screen additive rectangle of
 * a colour below 8, which the GPU truncates to 0, as that much more on every pixel: a brightness pulse at the game's
 * frame rate. */
static void vertex_color(const Tri* t, int k, float* c) {
    const uint32_t q = t->textured ? t->rgb[k] : t->rgb[k] & 0xF8F8F8u;
    c[0] = (float)(q & 255) / 255.0f;
    c[1] = (float)((q >> 8) & 255) / 255.0f;
    c[2] = (float)((q >> 16) & 255) / 255.0f;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Older positions                                                                                               */

/* Screen motion field of one in-between frame. Vertices with no source in the older frame -- the game's own
 * near-plane clipping makes new vertices on the CPU each frame, new geometry has no old position -- would be drawn
 * at the newer frame's position beside interpolated neighbours, opening a gap of up to 2/3 of a frame's motion
 * (a dark bar where a wall meets the camera). Such vertices move like the interpolated ones around them: the
 * displacement (interpolated - newer) of interpolated vertices, averaged on a coarse grid over the output. */
#define FIELD_X 16
#define FIELD_Y 8
static struct { float x0, y0, cw, ch; float dx[FIELD_Y][FIELD_X], dy[FIELD_Y][FIELD_X], n[FIELD_Y][FIELD_X]; } s_field;
static void field_cell(float x, float y, int* cx, int* cy) {
    int i = (int)((x - s_field.x0) / s_field.cw), j = (int)((y - s_field.y0) / s_field.ch);
    *cx = i < 0 ? 0 : i >= FIELD_X ? FIELD_X - 1 : i;
    *cy = j < 0 ? 0 : j >= FIELD_Y ? FIELD_Y - 1 : j;
}
#define FIELD_MAX 48.0f  /* px: larger displacements come from vertices by the camera, not the view's motion */
static void field_add(float nx, float ny, float ix, float iy) {
    int i, j;
    const float w = s_field.cw * FIELD_X, h = s_field.ch * FIELD_Y;
    if (nx < s_field.x0 || nx >= s_field.x0 + w || ny < s_field.y0 || ny >= s_field.y0 + h) return;
    if (fabsf(ix - nx) > FIELD_MAX || fabsf(iy - ny) > FIELD_MAX) return;
    field_cell(nx, ny, &i, &j);
    s_field.dx[j][i] += ix - nx;
    s_field.dy[j][i] += iy - ny;
    s_field.n[j][i] += 1;
}
/* Averages; empty cells take their filled neighbours' mean, spreading outwards. 0 when nothing was interpolated. */
static int field_solve(void) {
    int filled = 0;
    for (int j = 0; j < FIELD_Y; j++)
        for (int i = 0; i < FIELD_X; i++)
            if (s_field.n[j][i] > 0) {
                s_field.dx[j][i] /= s_field.n[j][i];
                s_field.dy[j][i] /= s_field.n[j][i];
                s_field.n[j][i] = 1;
                filled++;
            }
    if (!filled) return 0;
    while (filled < FIELD_X * FIELD_Y) {
        float add[FIELD_Y][FIELD_X] = {{0}};
        for (int j = 0; j < FIELD_Y; j++)
            for (int i = 0; i < FIELD_X; i++) {
                if (s_field.n[j][i] > 0) continue;
                float sx = 0, sy = 0, c = 0;
                static const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (int q = 0; q < 4; q++) {
                    const int a = i + nb[q][0], b = j + nb[q][1];
                    if (a < 0 || b < 0 || a >= FIELD_X || b >= FIELD_Y || s_field.n[b][a] <= 0) continue;
                    sx += s_field.dx[b][a];
                    sy += s_field.dy[b][a];
                    c++;
                }
                if (c > 0) {
                    s_field.dx[j][i] = sx / c;
                    s_field.dy[j][i] = sy / c;
                    add[j][i] = 1;
                }
            }
        for (int j = 0; j < FIELD_Y; j++)
            for (int i = 0; i < FIELD_X; i++)
                if (add[j][i] > 0) {
                    s_field.n[j][i] = 1;
                    filled++;
                }
    }
    return 1;
}
/* Bilinear between cell centres, clamped to the grid. */
static void field_at(float x, float y, float* dx, float* dy) {
    float fx = (x - s_field.x0) / s_field.cw - 0.5f, fy = (y - s_field.y0) / s_field.ch - 0.5f;
    if (fx < 0) fx = 0;
    if (fy < 0) fy = 0;
    if (fx > FIELD_X - 1) fx = FIELD_X - 1;
    if (fy > FIELD_Y - 1) fy = FIELD_Y - 1;
    const int i = fx >= FIELD_X - 1 ? FIELD_X - 2 : (int)fx, j = fy >= FIELD_Y - 1 ? FIELD_Y - 2 : (int)fy;
    const float u = fx - (float)i, v = fy - (float)j;
    *dx = (s_field.dx[j][i] * (1 - u) + s_field.dx[j][i + 1] * u) * (1 - v) +
          (s_field.dx[j + 1][i] * (1 - u) + s_field.dx[j + 1][i + 1] * u) * v;
    *dy = (s_field.dy[j][i] * (1 - u) + s_field.dy[j][i + 1] * u) * (1 - v) +
          (s_field.dy[j + 1][i] * (1 - u) + s_field.dy[j + 1][i + 1] * u) * v;
}

static int same_place(const Tri* a, const Tri* b) {
    for (int k = 0; k < 3; k++)
        if (a->sx[k] + a->dx != b->sx[k] + b->dx || a->sy[k] + a->dy != b->sy[k] + b->dy) return 0;
    return 1;
}
/* The end of the run of line triangles of one list that starts at i. */
static uint32_t line_run_end(const Rec* r, uint32_t i) {
    uint32_t j = i + 1;
    while (j < r->ntris && r->tris[j].kind == 3 && r->tris[j].list == r->tris[i].list) j++;
    return j;
}

/* A subdivision corner the older frame lacks, rebuilt there from its parents (Deriv): the mix of their screen
 * positions at their mixed depth, as the game builds it, or of their homogeneous positions by the camera. */
static int old_derived(const Rec* old, const Rec* nw, uint64_t tok, int depth, P3* out) {
    const uint32_t hh = map_find(old, tok);
    if (hh != MAP_SIZE && old->key[hh] == tok) {
        if (old->amb[hh] == 1) return 0;
        *out = old->val[hh];
        return 1;
    }
    const Deriv* d = depth < 8 ? deriv_find(nw, tok) : NULL;
    if (!d) return 0;
    P3 q[4];
    int homog = d->homog;
    for (int j = 0; j < 4; j++) {
        if (d->w[j] <= 0) continue;
        if (!old_derived(old, nw, d->par[j], depth + 1, &q[j])) return 0;
        if (q[j].z < 1.0f) homog = 1;
    }
    float z = 0, hx = 0, hy = 0, sx = 0, sy = 0;
    for (int j = 0; j < 4; j++) {
        if (d->w[j] <= 0) continue;
        z += d->w[j] * q[j].z;
        hx += d->w[j] * q[j].x;
        hy += d->w[j] * q[j].y;
        if (!homog) {
            sx += d->w[j] * q[j].x / q[j].z;
            sy += d->w[j] * q[j].y / q[j].z;
        }
    }
    out->z = z;
    out->x = homog ? hx : sx * z;
    out->y = homog ? hy : sy * z;
    return 1;
}
/* The older frame's drawn position of a subdivision corner that frame did not have (the game re-subdivides every
 * frame by size): the game builds a new corner at the screen mix of its parents' words, so it would have drawn it at
 * that mix of where the older frame drew them. For render_pair's far path, which moves drawn positions: drawn at its
 * newer position instead, the piece's corner jumped ahead of its neighbours for one in-between. */
static int old_drawn_derived(const Rec* old, const Rec* nw, uint64_t tok, int depth, float* x, float* y) {
    const uint32_t hh = map_find(old, tok);
    if (hh != MAP_SIZE && old->key[hh] == tok) {
        if (old->amb[hh] == 1 || isnan(old->gx[hh])) return 0;
        *x = old->gx[hh];
        *y = old->gy[hh];
        return 1;
    }
    const Deriv* d = depth < 8 ? deriv_find(nw, tok) : NULL;
    if (!d) return 0;
    float sx = 0, sy = 0;
    for (int j = 0; j < 4; j++) {
        if (d->w[j] <= 0) continue;
        float px, py;
        if (!old_drawn_derived(old, nw, d->par[j], depth + 1, &px, &py)) return 0;
        sx += d->w[j] * px;
        sy += d->w[j] * py;
    }
    *x = sx;
    *y = sy;
    return 1;
}

/* The camera's motion between two frames as one affine map of level vertices (newer to older): rep_fit_view
 * (scene_pair.h) collects the samples and fits the map. rep_solve: weighted least squares over the samples in use. */
#define REP_SAMPLES 8192
#define REP_SCALE 1024.0
static P3 s_rep_a[REP_SAMPLES], s_rep_b[REP_SAMPLES]; /* newer, older */
static void rep_apply(const double m[3][4], const P3* p, P3* out) {
    const double q[4] = {p->x / REP_SCALE, p->y / REP_SCALE, p->z / REP_SCALE, 1.0};
    double r[3];
    for (int o = 0; o < 3; o++) r[o] = (m[o][0] * q[0] + m[o][1] * q[1] + m[o][2] * q[2] + m[o][3] * q[3]) * REP_SCALE;
    out->x = (float)r[0];
    out->y = (float)r[1];
    out->z = (float)r[2];
}
static int rep_solve(const uint8_t* use, uint32_t n, double m[3][4]) {
    double a[4][4] = {{0}}, b[3][4] = {{0}};
    uint32_t cnt = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (!use[i]) continue;
        const double w = 1.0 / ((double)s_rep_a[i].z * s_rep_a[i].z / (REP_SCALE * REP_SCALE));
        const double q[4] = {s_rep_a[i].x / REP_SCALE, s_rep_a[i].y / REP_SCALE, s_rep_a[i].z / REP_SCALE, 1.0};
        const double t[3] = {s_rep_b[i].x / REP_SCALE, s_rep_b[i].y / REP_SCALE, s_rep_b[i].z / REP_SCALE};
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) a[r][c] += w * q[r] * q[c];
            for (int o = 0; o < 3; o++) b[o][r] += w * q[r] * t[o];
        }
        cnt++;
    }
    if (cnt < 32) return 0;
    /* Gauss-Jordan on [a | b^T] */
    double g[4][7];
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) g[r][c] = a[r][c];
        for (int o = 0; o < 3; o++) g[r][4 + o] = b[o][r];
    }
    for (int c = 0; c < 4; c++) {
        int piv = c;
        for (int r = c + 1; r < 4; r++) if (fabs(g[r][c]) > fabs(g[piv][c])) piv = r;
        if (fabs(g[piv][c]) < 1e-12) return 0;
        if (piv != c) for (int k = 0; k < 7; k++) { const double tmp = g[c][k]; g[c][k] = g[piv][k]; g[piv][k] = tmp; }
        const double d = g[c][c];
        for (int k = 0; k < 7; k++) g[c][k] /= d;
        for (int r = 0; r < 4; r++) {
            if (r == c || g[r][c] == 0) continue;
            const double f = g[r][c];
            for (int k = 0; k < 7; k++) g[r][k] -= f * g[c][k];
        }
    }
    for (int o = 0; o < 3; o++)
        for (int c = 0; c < 4; c++) m[o][c] = g[c][4 + o];
    return 1;
}

/* A character's pieces are drawn relative to a draw offset at its screen position (a trail of silhouettes):
 * the older position is moved into the newer piece's offset, else the trail jumped by the character's screen motion
 * (turning: whole silhouettes flashed in between). */
static void old_offset(const Rec* old, uint32_t hh, const Tri* t, float* dx, float* dy) {
    *dx = *dy = 0;
    if (old->odx[hh] == MAP_NO_OFFSET) return;
    *dx = (float)(old->odx[hh] - t->dx);
    *dy = (float)(old->ody[hh] - t->dy);
}
/* A triangle by its corners' tags, in any order. */
static uint64_t tri_key(const Tri* t) {
    uint64_t a = t->tok[0], b = t->tok[1], c = t->tok[2], s;
    if (a > b) { s = a; a = b; b = s; }
    if (b > c) { s = b; b = c; c = s; }
    if (a > b) { s = a; a = b; b = s; }
    const uint64_t k = mix(mix(mix(0x5F3759DFull, a), b), c);
    return k ? k : 1;
}
/* An older position's kind (old_vertex): 'L' the vertex's own, 'D' rebuilt from its subdivision parents, 'R' level
 * geometry moved back with the camera; the rest have none. */
static int has_old(char c) { return c == 'L' || c == 'D' || c == 'R'; }

/* ------------------------------------------------------------------------------------------------------------ */
/* Spinning parts                                                                                                */

/* One drawing call's vertices fitted with one rigid motion between two frames (the port's spin_fit says when and why):
 * a part that turns far in one game frame is turned in between instead of moved on straight lines. */
#define SPIN_CAP 512u
typedef struct {
    uint32_t grp, n, nv;
    double so[3], sn[3], son[3][3]; /* view space: sums of older, newer, older * newer^T */
    double soo, th, err, emax, spread, fx, fy; /* soo: sum of |older|^2 */
    int ok;
    int near; /* turned in between, it comes beside the camera and needs original polygons */
    double r[3][3], t[3], u[3], x0[3], tpar;
} Spin;
static Spin s_spin[SPIN_CAP];
static uint32_t s_nspin;
static Spin* spin_find(uint32_t grp, int add) {
    if (!grp) return NULL;
    uint32_t h = (grp * 2654435761u) & (SPIN_CAP - 1);
    for (uint32_t n = 0; n < SPIN_CAP; n++, h = (h + 1) & (SPIN_CAP - 1)) {
        Spin* g = &s_spin[h];
        if (g->grp == grp) return g;
        if (!g->grp) {
            if (!add || s_nspin >= SPIN_CAP / 2) return NULL;
            memset(g, 0, sizeof *g);
            g->grp = grp;
            s_nspin++;
            return g;
        }
    }
    return NULL;
}
/* A corner the game made by subdividing (sub_link): no point of the part's model, and its tag is no promise of the
 * same point in the older frame (the subdivision follows the screen). Left out of the fit; spin_point rebuilds it. */
static int spin_derived(const Rec* nw, const Tri* t, int k) { return t->tok[k] && deriv_find(nw, t->tok[k]); }
static void jacobi4(double a[4][4], double v[4][4]) { /* symmetric: eigenvalues on a's diagonal, vectors in v's columns */
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) v[i][j] = i == j;
    for (int sweep = 0; sweep < 32; sweep++) {
        double off = 0;
        for (int i = 0; i < 4; i++)
            for (int j = i + 1; j < 4; j++) off += a[i][j] * a[i][j];
        if (off < 1e-30) break;
        for (int p = 0; p < 4; p++)
            for (int q = p + 1; q < 4; q++) {
                if (fabs(a[p][q]) < 1e-300) continue;
                const double th = (a[q][q] - a[p][p]) / (2 * a[p][q]);
                const double tt = (th >= 0 ? 1 : -1) / (fabs(th) + sqrt(th * th + 1));
                const double c = 1 / sqrt(tt * tt + 1), s = tt * c;
                for (int k = 0; k < 4; k++) { /* columns p, q */
                    const double kp = a[k][p], kq = a[k][q];
                    a[k][p] = c * kp - s * kq;
                    a[k][q] = s * kp + c * kq;
                }
                for (int k = 0; k < 4; k++) { /* rows p, q */
                    const double pk = a[p][k], qk = a[q][k];
                    a[p][k] = c * pk - s * qk;
                    a[q][k] = s * pk + c * qk;
                }
                for (int k = 0; k < 4; k++) {
                    const double kp = v[k][p], kq = v[k][q];
                    v[k][p] = c * kp - s * kq;
                    v[k][q] = s * kp + c * kq;
                }
            }
    }
}
/* A spinning part's point at alpha, from its newer position: R^T (p - t) is its older one (within SPIN_MAX_REL of
 * the older frame's), turned about the axis by alpha of the angle (Rodrigues) and moved by alpha along it. */
static void spin_turn(const Spin* g, const P3* p, double alpha, P3* out) {
    const double pv[3] = {p->x / g->fx - g->t[0], p->y / g->fy - g->t[1], p->z - g->t[2]};
    double d[3];
    for (int r = 0; r < 3; r++) d[r] = g->r[0][r] * pv[0] + g->r[1][r] * pv[1] + g->r[2][r] * pv[2] - g->x0[r];
    const double a = alpha * g->th, c = cos(a), s = sin(a), ud = g->u[0] * d[0] + g->u[1] * d[1] + g->u[2] * d[2];
    const double ux[3] = {g->u[1] * d[2] - g->u[2] * d[1], g->u[2] * d[0] - g->u[0] * d[2], g->u[0] * d[1] - g->u[1] * d[0]};
    double r3[3];
    for (int r = 0; r < 3; r++) r3[r] = g->x0[r] + d[r] * c + ux[r] * s + g->u[r] * ud * (1 - c) + alpha * g->tpar * g->u[r];
    out->x = (float)(r3[0] * g->fx);
    out->y = (float)(r3[1] * g->fy);
    out->z = (float)r3[2];
}
/* A subdivision corner of a spinning part (sub_link): the game builds it from its parents' screen positions, so it
 * is no point of the part; built the same way from the parents turned (old_derived's mix, on the newer frame). */
static int spin_point(const Spin* g, const Rec* nw, uint64_t tok, int depth, double alpha, P3* out) {
    const Deriv* d = depth < 8 ? deriv_find(nw, tok) : NULL;
    if (!d) {
        const uint32_t hh = map_find(nw, tok);
        if (hh == MAP_SIZE || nw->key[hh] != tok || nw->amb[hh] == 1) return 0;
        spin_turn(g, &nw->val[hh], alpha, out);
        return 1;
    }
    P3 q[4];
    int homog = d->homog;
    for (int j = 0; j < 4; j++) {
        if (d->w[j] <= 0) continue;
        if (!spin_point(g, nw, d->par[j], depth + 1, alpha, &q[j])) return 0;
        if (q[j].z < 1.0f) homog = 1;
    }
    float z = 0, hx = 0, hy = 0, sx = 0, sy = 0;
    for (int j = 0; j < 4; j++) {
        if (d->w[j] <= 0) continue;
        z += d->w[j] * q[j].z;
        hx += d->w[j] * q[j].x;
        hy += d->w[j] * q[j].y;
        if (!homog) {
            sx += d->w[j] * q[j].x / q[j].z;
            sy += d->w[j] * q[j].y / q[j].z;
        }
    }
    out->z = z;
    out->x = homog ? hx : sx * z;
    out->y = homog ? hy : sy * z;
    return 1;
}
/* A corner of a spinning part's polygon that the game clipped at its own near plane: a CPU vertex, a screen word
 * without a projection. Drawn at that word beside the turned corners, the piece stretched from the part's newer
 * position to its turned one, a wedge across the screen. It lies on the part's polygon, in the plane through its
 * projected corners square to the rotation's axis: the ray through the word meets that plane at its newer position
 * (homogeneous), which turns with the part like any other point. */
static int spin_word(const Spin* g, const Tri* t, int k, P3* out) {
    const int own = (t->drawn & ~t->proj) >> k & 1;
    const double sx = own ? t->gx[k] : t->sx[k], sy = own ? t->gy[k] : t->sy[k];
    double d = 0;
    int n = 0;
    for (int j = 0; j < 3; j++)
        if (t->proj >> j & 1) {
            d += g->u[0] * t->p[j].x / g->fx + g->u[1] * t->p[j].y / g->fy + g->u[2] * t->p[j].z;
            n++;
        }
    if (n) d /= n;
    else d = (g->u[0] * g->sn[0] + g->u[1] * g->sn[1] + g->u[2] * g->sn[2]) / g->n; /* the part's centre */
    const double den = g->u[0] * sx / g->fx + g->u[1] * sy / g->fy + g->u[2];
    if (fabs(den) < 1e-9) return 0;
    const double z = d / den;
    if (!(z >= 1.0) || z > 1e6) return 0;
    out->x = (float)(sx * z);
    out->y = (float)(sy * z);
    out->z = (float)z;
    return 1;
}
/* The part's original polygon is known: its packet's source, or a triangle that was never subdivided or clipped. */
static int spin_has_original(const Rec* frame, const Tri* t, const SubSource* source) {
    if (source) return source->n >= 3 && (!t->grp || t->grp == source->grp);
    if (t->sub_source || t->proj != 7 || t->affine || t->near_z <= 0) return 0;
    for (int k = 0; k < 3; k++)
        if (!t->tok[k] || spin_derived(frame, t, k)) return 0;
    return 1;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Triangles of one frame only, depth and marks                                                                  */

static int gone_part(const Rec* r, const Tri* t) { /* an opaque character or object triangle of the scene list */
    return t->ax == r->ax && t->ay == r->ay && t->list == r->main_list && t->kind == 1 && t->proj == 7 && !t->world &&
           t->tok[0] && t->tok[1] && t->tok[2] && !t->zero && !t->skip && !t->sat && !t->far && !t->gpu_clip &&
           t->m.semi < 0;
}
/* For qsort of { older triangle, anchor } pairs: by anchor, then in the older frame's order. */
static int gone_cmp(const void* a, const void* b) {
    const uint32_t* x = (const uint32_t*)a;
    const uint32_t* y = (const uint32_t*)b;
    if (x[1] != y[1]) return x[1] < y[1] ? -1 : 1;
    return x[0] < y[0] ? -1 : x[0] > y[0];
}
/* Twice the signed area. */
static float area2(const float* x, const float* y) {
    return (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
}
static float presentation_depth(const Tri* t, int corner, float z) {
    if (t->depth != PSX_PRESENTATION_SCENE_DEPTH) return z;
    /* Preserve the native SZ at the captured endpoint, while carrying the
     * interpolated change in camera-space depth into the presentation. */
    return fmaxf(1.0f, t->native_sz[corner] + (z - t->p[corner].z));
}
/* The "3D on top" mark (mask3d) under t's pixels, as the native draw of its primitive leaves it (gpu_gl_renderer.c b3d,
 * bcls_wash): a 3D polygon (PGXP depth at every corner, pgxp_tri_is_3d) sets it, a see-through 2D wash keeps it (a
 * textured polygon, or a primitive covering 1/32 of the drawing area or more), any other 2D clears it. The post shader
 * (polish.pfx, the default look) changes only marked pixels, and an in-between reads its own marks: without these flags
 * it would read as all 2D and lose the look on every in-between; with the native frame's marks, 2D lines over 3D
 * were polished in between only. Either pulses at the game's frame rate. */
static uint32_t presentation_mark(const Tri* t) {
    if (t->kind == 1 && t->native_sz[0] > 0 && t->native_sz[1] > 0 && t->native_sz[2] > 0)
        return PSX_PRESENTATION_MARK_3D;
    if (t->m.semi < 0 || t->kind == 4) return 0;
    if (t->kind == 1 && t->textured) return PSX_PRESENTATION_MARK_KEEP;
    int x0 = t->sx[0], x1 = t->sx[0], y0 = t->sy[0], y1 = t->sy[0];
    for (int k = 1; k < 3; k++) {
        if (t->sx[k] < x0) x0 = t->sx[k];
        if (t->sx[k] > x1) x1 = t->sx[k];
        if (t->sy[k] < y0) y0 = t->sy[k];
        if (t->sy[k] > y1) y1 = t->sy[k];
    }
    x0 += t->dx; x1 += t->dx; y0 += t->dy; y1 += t->dy; /* area-relative, as the clip */
    if (x0 < t->m.clip[0]) x0 = t->m.clip[0];
    if (y0 < t->m.clip[1]) y0 = t->m.clip[1];
    if (x1 > t->m.clip[2] + 1) x1 = t->m.clip[2] + 1;
    if (y1 > t->m.clip[3] + 1) y1 = t->m.clip[3] + 1;
    const long area = (long)(t->m.clip[2] + 1 - t->m.clip[0]) * (long)(t->m.clip[3] + 1 - t->m.clip[1]);
    return x1 > x0 && y1 > y0 && area > 0 && 32L * (long)(x1 - x0) * (long)(y1 - y0) >= area
               ? PSX_PRESENTATION_MARK_KEEP : 0;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Screen fades                                                                                                  */

/* A full-screen flat overlay that both game frames hold at one place takes the colour between the two (the port's
 * fade_color). Auto: smooth, but the original steps when vertex correction is off. */
enum { FADES_AUTO, FADES_SMOOTH, FADES_ORIGINAL };
static int s_fades = FADES_AUTO;
static int s_fade_dbg = -1; /* debug fade0 / fade1: forces off / on (-1: the option) */
static int fades_on(void) {
    if (s_fade_dbg >= 0) return s_fade_dbg;
    if (s_fades == FADES_AUTO) return gte_geometry_correction_enabled();
    return s_fades == FADES_SMOOTH;
}
/* A flat untextured semi-transparent quad or rectangle without projection that covers at least half of the display. */
static int fade_overlay(const Tri* t) {
    if (t->textured || t->proj || t->m.semi < 0 || (t->kind != 1 && t->kind != 2)) return 0;
    if (t->rgb[0] != t->rgb[1] || t->rgb[0] != t->rgb[2]) return 0;
    int lx = t->sx[0], hx = t->sx[0], ly = t->sy[0], hy = t->sy[0];
    for (int k = 1; k < 3; k++) {
        lx = t->sx[k] < lx ? t->sx[k] : lx; hx = t->sx[k] > hx ? t->sx[k] : hx;
        ly = t->sy[k] < ly ? t->sy[k] : ly; hy = t->sy[k] > hy ? t->sy[k] : hy;
    }
    /* Its quad (two triangles, each half of the bounding box): the box against the display (the draw area's clip). */
    const int dw = t->m.clip[2] - t->m.clip[0] + 1, dh = t->m.clip[3] - t->m.clip[1] + 1;
    return dw > 0 && dh > 0 && (hx - lx) * 2 >= dw && (hy - ly) * 2 >= dh;
}

#endif /* SMOOTH_MOTION_SCENE_FRAME_H */
