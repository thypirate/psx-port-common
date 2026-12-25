/* Smooth Motion scene code that is the same in the Syphon Filter 1 and 2 ports only, on top of the scene core that every
 * port shares (smooth-motion/). Included by src/sfN_scene.c, not compiled on its own: the functions run per triangle,
 * and in the scene file's own translation unit the compiler inlines them.
 *
 * Include it once the scene file has everything below. polygon and sprite_bind are called before that point: declare
 * them there. Used here, from the port:
 *   records          SrcV, Deriv, Tri, Rec, LateBox, and the SRC_* and SPR_CORNER values.
 *   s_room, s_room_a3, s_obj_inst, s_obj_model  what the renderers' entry hooks noted: the room and its instance, the
 *                    object's instance and its model.
 *   s_face           the corners of the polygon being built.
 *   T2               the register number of t2, which holds the world renderer's vertex records.
 *   subdiv_corner_placed(cpu, pc, i)  1 when the near-clip mod draws corner i of the sub-packet linked at pc at its
 *                    projection.
 *   s_sub_source, s_subs, s_deriv, s_nderiv  the subdivision call under way, its counters, the frame's new corners.
 *   s_spr_pend, s_nspr_pend, s_sprs  the frame's effect sprites and their counters.
 *   s_drawn_precise  set here for vertex: the GPU draws the packet's corners at their PGXP positions.
 *   s_lp             late_prep's result: nb, ob, uo, cand, old_ok.
 *   bind, new_tri, vertex, rep_of, late_box, otri_find  the port's own functions.
 * A port without one of them does not build. Hook addresses and what differs between the two games stay in the port. */
#ifndef SF_SMOOTH_SCENE_H
#define SF_SMOOTH_SCENE_H

#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include "../smooth-motion/scene_pair.h"
#include "gpu_primitive_reject.h"
#include "mod_memory.h"
#include "mod_plugins.h"
#include "pgxp.h"
#include "presentation_gpu.h"

int gpu_pgxp_weld_enabled(uint64_t* hits); /* gpu.h */

/* ------------------------------------------------------------------------------------------------------------ */
/* Source tags of the renderers' vertices                                                                       */

/* The world renderer's three vertices of an RTPT: level geometry, in 12-byte records at t2. */
static void world_rtpt(struct CPUState* cpu, uint32_t a) { /* right after its RTPT */
    (void)a;
    if (!on()) return;
    const uint64_t base = mix(mix(0x57, s_room), s_room_a3);
    for (uint32_t k = 0; k < 3; k++) {
        SrcV v = gte_vertex(cpu, k, vkey(cpu, base, k));
        v.grp = (uint32_t)(base >> 32) | 1u;
        gte_focal(cpu, v.f);
        v.world = 1; /* static level geometry: moves on screen only with the camera (rep_fit) */
        v.src = SRC_WORLD;
        cache_put(cpu->gpr[T2] + 12 * k, &v);
    }
}
/* The object renderer's: one triangle per RTPT, bound to its packet when that is complete. */
static void object_rtpt(struct CPUState* cpu, uint32_t a) { /* right after its RTPT */
    (void)a;
    if (!on()) return;
    const uint64_t base = mix(mix(0x4F, s_obj_inst), s_obj_model);
    for (uint32_t k = 0; k < 3; k++) {
        s_face[k] = gte_vertex(cpu, k, vkey(cpu, base, k));
        s_face[k].grp = (uint32_t)(base >> 32) | 1u;
        s_face[k].src = SRC_OBJECT;
        gte_focal(cpu, s_face[k].f);
    }
}
/* A sub-quad of a subdivided near polygon: each new corner is placed on the source polygon by its texture coordinates
 * and tagged from the source's corners and that place, so the same corner of the next frame pairs with it. The new
 * corners are staged with their parents and weights (s_deriv): a corner the older frame does not have is rebuilt there. */
static void sub_link(struct CPUState* cpu, uint32_t a) { /* sw s3,(a1): sub-quad s3 complete */
    if (!on()) return;
    const uint32_t s3 = cpu->gpr[19];
    const SubPacket* parent = sub_packet(cpu->gpr[4], 0);
    const uint16_t source = parent ? parent->source : s_sub_source;
    SubPacket* child = sub_packet(s3, 1);
    if (child) child->source = source ? source : UINT16_MAX;
    if (!s_sub.ok) return;
    /* The game builds a midpoint as A + ((B - A) >> 1) with a rounding nudge, so two sibling sub-quads put a point
     * they share up to 2 px apart: a new corner's tag includes its sub-quad (the places of its four corners). */
    float wa[4][4];
    int placed[4];
    uint64_t sib = 0x51;
    for (int i = 0; i < 4; i++) {
        const uint16_t tuv = psx_mod_read_half(s3 + k_uv[i]);
        placed[i] = sub_weights((float)(tuv & 0xFF), (float)(tuv >> 8), wa[i]);
        for (int j = 0; j < 4; j++) sib = mix(sib, placed[i] ? (uint64_t)lroundf(wa[i][j] * 256.0f) : 0x1FF);
    }
    for (int i = 0; i < 4; i++) {
        s_subs.corners++;
        const uint32_t addr = s3 + k_xy[i], word = psx_mod_read_word(addr);
        const float* w = wa[i];
        if (!placed[i]) { s_subs.unplaced++; continue; }
        SrcV d;
        memset(&d, 0, sizeof d);
        /* sf_near_clip.c may draw the corner at its projection (the homogeneous mix below), not at the game's
         * screen midpoint: then the in-betweens put it there too. */
        int corner = -1, near = sat_word(word) || subdiv_corner_placed(cpu, a, i), world = 1;
        uint64_t tok = 0x5B;
        float z = 0, hx = 0, hy = 0;
        for (int j = 0; j < 4; j++) {
            if (w[j] <= 0) continue;
            const SrcV* v = &s_sub.v[j];
            if (w[j] >= 0.999f) corner = j;
            if (!v->world) world = 0;
            if (v->p.z < v->nz) near = 1;
            if (v->nz > d.nz) d.nz = v->nz;
            tok = mix(mix(tok, v->tok), (uint64_t)lroundf(w[j] * 256.0f)); /* in corner order: one path per tag (two
                                * polygons round a shared point differently) */
            z += w[j] * v->p.z;
            hx += w[j] * v->p.x;
            hy += w[j] * v->p.y;
        }
        if (corner < 0) tok = mix(tok, sib);
        if (corner < 0 && s_nderiv < DERIV_CAP) {
            Deriv* dv = &s_deriv[s_nderiv++];
            dv->tok = tok;
            dv->homog = (uint8_t)near;
            dv->call = s_sub.v[0].call;
            for (int j = 0; j < 4; j++) {
                dv->par[j] = w[j] > 0 ? s_sub.v[j].tok : 0;
                dv->w[j] = w[j] > 0 ? w[j] : 0;
            }
        }
        d.world = (uint8_t)world;
        d.src = SRC_SUBDIV;
        d.grp = s_sub.v[0].grp;
        d.call = s_sub.v[0].call;
        d.f[0] = s_sub.v[0].f[0];
        d.f[1] = s_sub.v[0].f[1];
        if (corner >= 0) d = s_sub.v[corner]; /* a source corner: the same vertex as its neighbours' */
        else if (near) { d.tok = tok; d.p.x = hx; d.p.y = hy; d.p.z = z; d.derived = 1; }
        else {
            d.tok = tok;
            d.p.z = z;
            d.p.x = (float)((int32_t)(word << 21) >> 21) * z;
            d.p.y = (float)((int32_t)(word << 5) >> 21) * z;
            d.affine = 1;
            d.derived = 1;
        }
        bind(addr, &d);
        s_subs.tagged++;
    }
}
/* The frame's sprite quads, complete once its lists go to the GPU (ot_dma): tag their corners. */
static void sprite_bind(void) {
    for (uint32_t i = 0; i < s_nspr_pend; i++) {
        const uint32_t pkt = s_spr_pend[i].pkt;
        if (((psx_mod_read_word(pkt + 4) >> 24) & 0xFCu) != 0x2Cu) continue; /* a GP0 0x64 rectangle */
        s_sprs.quads++;
        for (uint32_t k = 0; k < 4; k++) {
            const uint32_t addr = pkt + 8 + 8 * k, word = psx_mod_read_word(addr);
            PGXPProjection p;
            if (!pgxp_load_projection(addr, word, &p) || fabsf(p.z) <= 0.01f) { s_sprs.no_proj++; continue; }
            SrcV v;
            memset(&v, 0, sizeof v);
            v.tok = mix(s_spr_pend[i].tok, k) | 1u;
            v.p.x = p.x; v.p.y = p.y; v.p.z = p.z;
            v.nz = p.near_z;
            v.sprite = (uint8_t)(SPR_CORNER | s_spr_pend[i].life);
            v.src = SRC_SPRITE;
            bind(addr, &v);
            s_sprs.bound++;
        }
    }
    s_nspr_pend = 0;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* The frame's polygons                                                                                         */

/* One polygon command (GP0 0x20-0x3F) at w[0..], word addresses a[0..]. */
static void polygon(const uint32_t* w, const uint32_t* a) {
    const uint32_t cmd = w[0] >> 24;
    const int nv = (cmd & 8) ? 4 : 3, tex = (cmd >> 2) & 1, gour = (cmd >> 4) & 1;
    uint32_t col[4], xy[4], xya[4], uv[4] = {0, 0, 0, 0};
    const SubPacket* sub = a[0] ? sub_packet(a[0] - 4, 0) : NULL;
    int i = 1;
    col[0] = w[0];
    for (int v = 0; v < nv; v++) {
        if (gour && v) col[v] = w[i++];
        else if (!gour) col[v] = w[0];
        xy[v] = w[i];
        xya[v] = a[i];
        i++;
        if (tex) uv[v] = w[i++];
    }
    uint16_t tpage = (uint16_t)(s_e1 & 0x9FF);
    if (tex) {
        tpage = (uint16_t)(uv[1] >> 16);
        s_e1 = (s_e1 & ~0x9FFu) | (tpage & 0x9FFu);
    }
    static const int tris[2][3] = {{0, 1, 2}, {1, 2, 3}};
    /* Native-wide widens an axis-aligned flat quad spanning the display (fades, letterbox bars; gpu.c
     * gp0_exec_mono_quad): mark it, the extent test needs the display size (render_pair). */
    /* Match the native draw path for saturated, oversize and explicitly
     * marked near-clip packets. Reconstruct the same projections for the
     * in-between frames. */
    int sat = 0;
    int32_t pxs[4], pys[4];
    for (int v = 0; v < nv; v++) {
        sat |= sat_word(xy[v]);
        pxs[v] = sext11(xy[v]);
        pys[v] = sext11(xy[v] >> 16);
    }
    if (psx_mod_near_clip_enabled() && tex &&
        (psx_gpu_triangle_oversize(pxs, pys, 0, 1, 2) || (nv == 4 && psx_gpu_triangle_oversize(pxs, pys, 1, 2, 3))))
        sat = 1;
    /* The GPU takes that path for textured packets only, and only when every vertex word has a projection
     * (gpu.c native_wide_projective_draw); otherwise it draws the words, or drops an oversize packet. A record at
     * depth 0 (a corner in the camera plane, sf_near_clip.c's exact view depth) counts too: the GPU clips it like
     * any other. Refused here, the in-betweens drew a wall beside the camera from its clamped words (affine, point
     * sampled) while the game frames drew it clipped and filtered: the wall flickered at 20 Hz. */
    PGXPProjection lp[4];
    if (!tex) sat = 0;
    const int marked = !sat && tex && xya[0] && psx_mod_near_clip_enabled() &&
        psx_mod_pgxp_wide_projection_marked(xya[0], xy[0]);
    int projections = sat || marked;
    int near_marked = 0;
    for (int v = 0; v < nv && projections; v++) {
        projections = xya[v] && pgxp_load_projection(xya[v], xy[v], &lp[v]);
        if (projections && lp[v].z < lp[v].near_z)
            near_marked = 1;
    }
    sat = projections && (sat || near_marked);
    const uint8_t gpu_clip = (uint8_t)(!psx_mod_near_clip_enabled() || sat);
    int band = 0;
    if (nv == 4 && !tex && !gour) {
        const int x0 = sext11(xy[0]), x1 = sext11(xy[1]), x2 = sext11(xy[2]), x3 = sext11(xy[3]);
        const int y0 = sext11(xy[0] >> 16), y1 = sext11(xy[1] >> 16), y2 = sext11(xy[2] >> 16),
                  y3 = sext11(xy[3] >> 16);
        band = x0 == x2 && x1 == x3 && y0 == y1 && y2 == y3 && x1 > x0 && y2 > y0;
        if (!band) { /* 4: an axis-aligned rectangle with its corners in another order (gpu.c ws_axis_aligned_quad) */
            const int xs[4] = {x0, x1, x2, x3}, ys[4] = {y0, y1, y2, y3};
            int lx = x0, hx = x0, ly = y0, hy = y0;
            for (int v = 1; v < 4; v++) {
                lx = xs[v] < lx ? xs[v] : lx; hx = xs[v] > hx ? xs[v] : hx;
                ly = ys[v] < ly ? ys[v] : ly; hy = ys[v] > hy ? ys[v] : hy;
            }
            unsigned c = 0;
            for (int v = 0; v < 4; v++)
                c |= xs[v] == lx && ys[v] == ly ? 1u : xs[v] == hx && ys[v] == ly ? 2u : xs[v] == lx && ys[v] == hy ? 4u
                     : xs[v] == hx && ys[v] == hy ? 8u : 16u;
            if (c == 15u) band = 4;
        }
    }
    /* Where the GPU draws a corner without a projection at its PGXP position (gpu.c prepare_precise_triangle): every
     * triangle and quad except the 2D shortcuts, which draw the integer words: a textured quad forming an
     * axis-aligned rectangle in screen and texture space unless all four corners are dataflow-precise
     * (gp0_exec_textured_quad), and an axis-aligned flat quad (gp0_exec_mono_quad's full-screen and band rects). */
    s_drawn_precise = 1;
    if (nv == 4 && !gour) {
        const int ax4 = pxs[0] == pxs[2] && pxs[1] == pxs[3] && pys[0] == pys[1] && pys[2] == pys[3];
        if (!tex) s_drawn_precise = !ax4;
        else if (ax4 && (uv[0] & 0xFF) == (uv[2] & 0xFF) && (uv[1] & 0xFF) == (uv[3] & 0xFF) &&
                 (uv[0] >> 8 & 0xFF) == (uv[1] >> 8 & 0xFF) && (uv[2] >> 8 & 0xFF) == (uv[3] >> 8 & 0xFF)) {
            int n = 0;
            for (int v = 0; v < 4; v++)
                n += xya[v] && pgxp_probe_precise_vertex(xya[v], xy[v], pxs[v], pys[v]) == PGXP_SRC_DATAFLOW;
            s_drawn_precise = n == 4;
        }
    }
    for (int q = 0; q < (nv == 4 ? 2 : 1); q++) {
        Tri* t = new_tri();
        if (!t) return;
        t->addr = a[0];
        t->sub_source = sub ? sub->source : 0;
        t->band = (uint8_t)band;
        t->gpu_clip = gpu_clip;
        t->sat = (uint8_t)sat;
        if (tex) {
            t->textured = 1;
            t->m.flags |= PSX_PRESENTATION_TEXTURED;
            if (cmd & 1) t->m.flags |= PSX_PRESENTATION_RAW_TEXTURE;
            t->m.texpage = tpage;
            t->m.clut_x = (uint16_t)(((uv[0] >> 16) & 0x3F) * 16);
            t->m.clut_y = (uint16_t)((uv[0] >> 22) & 0x1FF);
        }
        if (cmd & 2) t->m.semi = (int16_t)(((tex ? tpage : s_e1) >> 5) & 3);
        if ((s_e1 & 0x200) && !(tex && (cmd & 1)) && (gour || tex)) t->m.flags |= PSX_PRESENTATION_DITHER;
        s_weld_tri = 0;
        if (gte_geometry_correction_enabled() && gpu_pgxp_weld_enabled(NULL)) {
            float qx[3], qy[3], longest = 0;
            for (int k = 0; k < 3; k++) {
                const int a = tris[q][k];
                int32_t x16 = pxs[a] * 65536, y16 = pys[a] * 65536;
                if (xya[a]) (void)pgxp_peek_precise_vertex(xya[a], xy[a], pxs[a], pys[a], &x16, &y16);
                qx[k] = (float)x16 / 65536.0f;
                qy[k] = (float)y16 / 65536.0f;
            }
            for (int k = 0; k < 3; k++) {
                const float ex = qx[(k + 1) % 3] - qx[k], ey = qy[(k + 1) % 3] - qy[k];
                if (ex * ex + ey * ey > longest) longest = ex * ex + ey * ey;
            }
            if (longest >= 16.0f)
                for (int k = 0; k < 3; k++) {
                    const int a = tris[q][k], b = tris[q][(k + 1) % 3], c = tris[q][(k + 2) % 3];
                    if ((pxs[a] != pxs[b] || pys[a] != pys[b]) && (pxs[a] != pxs[c] || pys[a] != pys[c]))
                        s_weld_tri |= 1 << k;
                }
        }
        for (int k = 0; k < 3; k++) {
            const int v = tris[q][k];
            vertex(t, k, xy[v], xya[v], col[v], uv[v]);
        }
        const int selective = psx_mod_selective_depth_enabled();
        const int scene = gl_renderer_get_pgxp_depth();
        if (!(cmd & 2) && (selective || scene)) {
            unsigned marks = PGXP_F_DEPTH | PGXP_F_PAINTER_ORDER;
            for (int k = 0; k < 3 && marks; k++) {
                const int v = tris[q][k];
                marks &= xya[v] ? pgxp_word_depth_flags(xya[v], xy[v]) : 0u;
            }
            if (!(marks & PGXP_F_PAINTER_ORDER)) {
                if (selective && (marks & PGXP_F_DEPTH)) t->depth = PSX_PRESENTATION_DEPTH;
                else if (scene && s_drawn_precise && !sat &&
                         t->native_sz[0] > 0 && t->native_sz[1] > 0 && t->native_sz[2] > 0)
                    t->depth = PSX_PRESENTATION_SCENE_DEPTH;
            }
        }
        if (tex) { /* gpu.c prepare_texture_triangle (not on the 2D rectangle shortcut) */
            int persp = s_drawn_precise;
            for (int k = 0; k < 3 && persp; k++) {
                const int v = tris[q][k];
                persp = xya[v] && pgxp_peek_precise_word(psx_gpu_packet_key(xya[v]), xy[v], NULL);
            }
            t->gpu_persp = (uint8_t)persp;
        }
        if (oversize(t)) t->skip = 1; /* the GPU skips it */
        if (sat) /* drawn from the projection the GPU takes, not a tag's (which can hold the saturated screen value) */
            for (int k = 0; k < 3; k++) {
                const PGXPProjection* L = &lp[tris[q][k]];
                P3* tp = &t->p[k];
                if (!(t->proj >> k & 1) || fabsf(tp->z - L->z) > 0.5f || fabsf(tp->x / tp->z - L->x / L->z) > 1.0f ||
                    fabsf(tp->y / tp->z - L->y / L->z) > 1.0f) {
                    tp->x = L->x; tp->y = L->y; tp->z = L->z;
                    if (L->near_z > t->near_z) t->near_z = L->near_z;
                    t->proj |= (uint8_t)(1u << k);
                }
            }
        /* Corners the game collapsed onto a line or a point: no area at their precise positions where they have
         * them (a sliver whose integer corners are collinear is still drawn, e.g. along a face plate's edge), else
         * at the words. Before the weld: the weld collapses thin slivers too (a face plate's corners joined to the
         * head's at the mouth line, brow and chin), which have an area in between; skipped there, they left thin
         * dark cracks across Logan's face in the in-betweens. A packet the GPU draws from its projection (sat) is not
         * collapsed by its words: two corners beside the camera saturate to the same word, but the GPU draws the
         * projected triangle, which has an area. Skipped as collapsed, it left a dark wedge beside a near wall in the
         * in-betweens only (SF1 BASEEXT2, walking along a wall; SF3 Tokyo hotel corridor). */
        t->zero = !sat && fabsf((t->ux[1] - t->ux[0]) * (t->uy[2] - t->uy[0]) - (t->uy[1] - t->uy[0]) * (t->ux[2] - t->ux[0])) < 1e-4f;
    }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Spinning parts                                                                                               */

/* Spinning parts. A vertex's in-between position is a straight line from its older to its newer position (the
 * homogeneous projection is linear in view space). That is the motion of anything that moves straight, and of the
 * level under a turning camera to within a percent. A helicopter's rotor turns about 60 degrees per game frame
 * (SF3 Colombia landing zone): on the straight line between two positions that far round its circle, a
 * blade cuts across the disc and comes out shorter and swung, and a blade sweeping over the camera (the second
 * helicopter's rotor disc covers the camera) came down across the screen as a huge grey slab. Each drawing call's
 * vertices (Tri.grp: a room instance of the world renderer, an object or character instance) are fitted with one
 * rigid motion from the older frame to the newer one in view space (X = x/fx, Y = y/fy, Z: the projection undone
 * with gte_focal; Horn's quaternion fit, which a flat rotor also determines; the corners the game subdivides near the
 * camera are no model points and are left out, spin_derived). When the fit puts every vertex within SPIN_MAX_REL of
 * its size (and a pixel) of where the newer frame has it (one rigid part) and turns it by more than SPIN_MIN_ANGLE,
 * the in-between turns the part about that rotation's axis by alpha of the angle and moves it along the axis by
 * alpha of the shift (the screw motion between the two frames): its vertices stay on their circles. They are
 * placed from the newer frame's position (the fit's older position, within SPIN_MAX_REL of the older frame's), so
 * the last in-between leads exactly into the next game frame. The level under an ordinary camera turn stays below
 * the angle and is interpolated as before. */
#define SPIN_MIN_ANGLE 0.35 /* rad, 20 degrees: the straight line's midpoint is 1.5% short of the circle */
#define SPIN_MIN_VERTS 6u
#define SPIN_MAX_REL 0.01 /* the fit's largest error: 1% of the part's spread (rms distance from its centre), plus a pixel
                            * at the vertex's depth (without geometry correction the corners are whole-pixel words) */
static uint64_t s_spin_old, s_spin_nw;
static void spin_fit(const Rec* old, const Rec* nw) {
    const uint64_t os = atomic_load(&old->seq), ns = atomic_load(&nw->seq);
    if (s_spin_old == os && s_spin_nw == ns) return;
    s_spin_old = os;
    s_spin_nw = ns;
    memset(s_spin, 0, sizeof s_spin);
    s_nspin = 0;
    for (uint32_t i = 0; i < nw->ntris; i++) { /* sums per drawing call (a shared corner counts once per triangle) */
        const Tri* t = &nw->tris[i];
        if (!t->grp || t->proj != 7 || t->zero || t->affine || t->ax != nw->ax || t->ay != nw->ay) continue;
        Spin* g = spin_find(t->grp, 1);
        if (!g) continue;
        if (!g->nv) { g->fx = t->f[0]; g->fy = t->f[1]; }
        else if (g->fx != t->f[0] || g->fy != t->f[1]) g->fx = 0; /* one projection per part */
        for (int k = 0; k < 3; k++) {
            double o[3], p[3];
            if (spin_derived(nw, t, k)) continue;
            g->nv++;
            if (!spin_pair(old, t, k, o, p)) continue;
            g->n++;
            g->soo += o[0] * o[0] + o[1] * o[1] + o[2] * o[2];
            for (int r = 0; r < 3; r++) {
                g->so[r] += o[r];
                g->sn[r] += p[r];
                for (int c = 0; c < 3; c++) g->son[r][c] += o[r] * p[c];
            }
        }
    }
    for (uint32_t h = 0; h < SPIN_CAP; h++) {
        Spin* g = &s_spin[h];
        /* Most of the part's corners paired: a part that only partly has an older frame is left alone. */
        if (!g->grp || !g->fx || g->n < SPIN_MIN_VERTS || g->n * 4 < g->nv * 3) continue;
        const double n = g->n;
        double co[3], cn[3], s[3][3];
        for (int r = 0; r < 3; r++) { co[r] = g->so[r] / n; cn[r] = g->sn[r] / n; }
        g->spread = sqrt(fmax(1e-9, g->soo / n - (co[0] * co[0] + co[1] * co[1] + co[2] * co[2])));
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++) s[r][c] = g->son[r][c] - n * co[r] * cn[c];
        /* Horn (1987): the rotation's quaternion is the eigenvector of the largest eigenvalue. */
        double a[4][4] = {
            {s[0][0] + s[1][1] + s[2][2], s[1][2] - s[2][1], s[2][0] - s[0][2], s[0][1] - s[1][0]},
            {s[1][2] - s[2][1], s[0][0] - s[1][1] - s[2][2], s[0][1] + s[1][0], s[2][0] + s[0][2]},
            {s[2][0] - s[0][2], s[0][1] + s[1][0], -s[0][0] + s[1][1] - s[2][2], s[1][2] + s[2][1]},
            {s[0][1] - s[1][0], s[2][0] + s[0][2], s[1][2] + s[2][1], -s[0][0] - s[1][1] + s[2][2]}}, v[4][4];
        jacobi4(a, v);
        int best = 0;
        for (int i = 1; i < 4; i++) if (a[i][i] > a[best][best]) best = i;
        double w = v[0][best], x = v[1][best], y = v[2][best], z = v[3][best];
        const double qn = sqrt(w * w + x * x + y * y + z * z);
        if (qn < 1e-12) continue;
        if (w < 0) { w = -w; x = -x; y = -y; z = -z; } /* the turn of at most 180 degrees */
        w /= qn; x /= qn; y /= qn; z /= qn;
        g->r[0][0] = 1 - 2 * (y * y + z * z); g->r[0][1] = 2 * (x * y - w * z); g->r[0][2] = 2 * (x * z + w * y);
        g->r[1][0] = 2 * (x * y + w * z); g->r[1][1] = 1 - 2 * (x * x + z * z); g->r[1][2] = 2 * (y * z - w * x);
        g->r[2][0] = 2 * (x * z - w * y); g->r[2][1] = 2 * (y * z + w * x); g->r[2][2] = 1 - 2 * (x * x + y * y);
        g->th = 2 * acos(fmin(1.0, w));
        double rc[3];
        for (int r = 0; r < 3; r++) rc[r] = g->r[r][0] * co[0] + g->r[r][1] * co[1] + g->r[r][2] * co[2];
        for (int r = 0; r < 3; r++) g->t[r] = cn[r] - rc[r];
        if (g->th < SPIN_MIN_ANGLE) continue;
        const double sh = sin(g->th / 2);
        g->u[0] = x / sh; g->u[1] = y / sh; g->u[2] = z / sh;
        /* The screw: t = tpar u (along the axis) + tperp, and x0 on the axis: (I - R) x0 = tperp. */
        g->tpar = g->t[0] * g->u[0] + g->t[1] * g->u[1] + g->t[2] * g->u[2];
        double tp[3], ut[3];
        for (int r = 0; r < 3; r++) tp[r] = g->t[r] - g->tpar * g->u[r];
        ut[0] = g->u[1] * tp[2] - g->u[2] * tp[1];
        ut[1] = g->u[2] * tp[0] - g->u[0] * tp[2];
        ut[2] = g->u[0] * tp[1] - g->u[1] * tp[0];
        const double cot = cos(g->th / 2) / sh;
        for (int r = 0; r < 3; r++) g->x0[r] = (tp[r] + cot * ut[r]) / 2;
        g->ok = 2; /* fitted; the error pass decides */
    }
    for (uint32_t i = 0; i < nw->ntris; i++) { /* every corner within SPIN_MAX_REL of the fit: one rigid part */
        const Tri* t = &nw->tris[i];
        if (!t->grp || t->proj != 7 || t->zero || t->affine || t->ax != nw->ax || t->ay != nw->ay) continue;
        Spin* g = spin_find(t->grp, 0);
        if (!g || g->ok != 2) continue;
        for (int k = 0; k < 3; k++) {
            double o[3], p[3], f[3];
            if (spin_derived(nw, t, k) || !spin_pair(old, t, k, o, p)) continue;
            for (int r = 0; r < 3; r++) f[r] = g->r[r][0] * o[0] + g->r[r][1] * o[1] + g->r[r][2] * o[2] + g->t[r];
            const double e =
                sqrt((f[0] - p[0]) * (f[0] - p[0]) + (f[1] - p[1]) * (f[1] - p[1]) + (f[2] - p[2]) * (f[2] - p[2])) /
                (SPIN_MAX_REL * g->spread + fabs(p[2]) / g->fx); /* and a pixel at its depth: whole-pixel words */
            g->err += e;
            if (e > g->emax) g->emax = e;
        }
    }
    for (uint32_t h = 0; h < SPIN_CAP; h++) {
        Spin* g = &s_spin[h];
        if (g->ok != 2) continue;
        g->err /= g->n;
        g->ok = g->emax <= 1.0;
    }
    /* A spinning part beside the camera. The second helicopter's rotor turns 59 degrees per game frame right over
     * the player (SF3 Colombia landing zone, walking up to it), so each in-between puts the
     * near blade at an angle the game frames never show, sweeping over the camera. Its pieces there take different
     * paths (turned and clipped at the near plane from their projections, the game's near-plane corners rebuilt,
     * affine subdivision pieces moved in screen space), and they no longer agree: wide grey slabs, wedges with a
     * notch and striped slivers across the top of the screen in every in-between, none in the game frames (also
     * none with Smooth Motion off, nor in Classic without it). Rebuild such a part from its original polygons
     * when the newer or older frame draws a piece of it beside the camera
     * (saturated word, a vertex without projection or far from it, an affine subdivision piece), or a vertex turned
     * by a third or two thirds of the turn comes within twice the near plane. */
    for (int pass = 0; pass < 2; pass++) {
        const Rec* r = pass ? old : nw;
        for (uint32_t i = 0; i < r->ntris; i++) {
            const Tri* t = &r->tris[i];
            if (!t->grp || t->zero || t->ax != r->ax || t->ay != r->ay) continue;
            Spin* g = spin_find(t->grp, 0);
            if (!g || g->ok != 1 || g->near) continue;
            int near = t->sat || t->far || t->proj != 7 || t->affine;
            for (int k = 0; k < 3 && !near && !pass; k++)
                for (int a = 1; a <= 2 && !near; a++) {
                    P3 q;
                    spin_turn(g, &t->p[k], a / 3.0, &q);
                    near = q.z < 2.0f * fmaxf(t->near_z, 16.0f);
                }
            if (near) g->near = 1;
        }
    }
}
/* The in-between position of corner k (q older, p newer): straight, or turned with its spinning part. */
static void lerp_p(const Rec* nw, const Tri* t, int k, const P3* q, const P3* p, double alpha, P3* out) {
    const Spin* g = spin_of(t);
    if (g) {
        if (!(t->tok[k] && deriv_find(nw, t->tok[k]) && spin_point(g, nw, t->tok[k], 0, alpha, out)))
            spin_turn(g, p, alpha, out);
        return;
    }
    out->x = (float)(q->x + (p->x - q->x) * alpha);
    out->y = (float)(q->y + (p->y - q->y) * alpha);
    out->z = (float)(q->z + (p->z - q->z) * alpha);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Older triangles drawn late, characters turning away, effect sprites                                          */

/* Per newer frame: s_lp's entries, each candidate cover's screen box in either frame and its older corners. */
static void late_prep(const Rec* old, const Rec* nw) {
    for (uint32_t j = 0; j < nw->ntris; j++) {
        const Tri* u = &nw->tris[j];
        s_lp.cand[j] = 0;
        if (u->list != nw->main_list || u->kind != 1 || u->proj != 7 || u->zero || u->m.semi >= 0) continue;
        s_lp.cand[j] = 1;
        if (late_box(u->p, &s_lp.nb[j])) s_lp.cand[j] |= 2;
        int ok = 1;
        for (int k = 0; k < 3 && ok; k++) {
            const uint32_t hh = u->tok[k] ? map_find(old, u->tok[k]) : MAP_SIZE;
            if (hh != MAP_SIZE && old->key[hh] == u->tok[k] && old->amb[hh] != 1) s_lp.uo[j][k] = old->val[hh];
            else if (rep_of(u)->ok) rep_apply(rep_of(u)->m, &u->p[k], &s_lp.uo[j][k]);
            else ok = 0;
        }
        s_lp.old_ok[j] = (uint8_t)(ok && late_box(s_lp.uo[j], &s_lp.ob[j]));
    }
}
/* A newer triangle of a character or object (gone_part) whose interpolated corners (all with an older position)
 * face away in between, where the older frame did not draw it turned the other way (double sided). */
static int gone_turned(const Rec* old, const Rec* nw, const Tri* t, const PsxPresentationTriangle* o,
                       const char how[3]) {
    if (!gone_part(nw, t) || !has_old(how[0]) || !has_old(how[1]) || !has_old(how[2])) return 0;
    float x1[3], y1[3], xa[3], ya[3];
    for (int k = 0; k < 3; k++) {
        if (t->p[k].z < 1.0f) return 0;
        x1[k] = t->p[k].x / t->p[k].z; y1[k] = t->p[k].y / t->p[k].z;
        xa[k] = o->vertices[k].x; ya[k] = o->vertices[k].y;
    }
    const float s1 = area2(x1, y1), sa = area2(xa, ya);
    if (s1 * sa > 0.0f) return 0;
    const Tri* ot = otri_find(old, t);
    if (ot) {
        float x0[3], y0[3];
        for (int k = 0; k < 3; k++) {
            if (ot->p[k].z < 1.0f) return 0;
            x0[k] = ot->p[k].x / ot->p[k].z; y0[k] = ot->p[k].y / ot->p[k].z;
        }
        /* ot's corners in its own order: the winding compares with t's only through the tags' order */
        int perm[3] = {-1, -1, -1};
        for (int k = 0; k < 3; k++)
            for (int i = 0; i < 3; i++)
                if (ot->tok[i] == t->tok[k]) perm[k] = i;
        if (perm[0] < 0 || perm[1] < 0 || perm[2] < 0) return 0;
        const float px[3] = {x0[perm[0]], x0[perm[1]], x0[perm[2]]}, py[3] = {y0[perm[0]], y0[perm[1]], y0[perm[2]]};
        if (area2(px, py) * s1 < 0.0f) return 0; /* drawn turned both ways: double sided */
    }
    return 1;
}
/* An effect sprite's colour in between (sprite_sort): the game fades each flame or smoke sprite in and out over its
 * life, a step per game frame; held at the newer frame's colour, the additive fire pulsed in brightness at 20 Hz while
 * its shape moved at 60. The same sprite of the older frame gives each corner's older colour. */
static void sprite_color(const Rec* old, const Tri* t, double alpha, PsxPresentationTriangle* o) {
    const Tri* ot = otri_find(old, t);
    if (!ot) return;
    for (int k = 0; k < 3; k++) {
        int j = 0;
        while (j < 3 && ot->tok[j] != t->tok[k]) j++;
        if (j == 3) return;
    }
    for (int k = 0; k < 3; k++) {
        int j = 0;
        while (ot->tok[j] != t->tok[k]) j++;
        float c0[3];
        vertex_color(ot, j, c0);
        float* c = o->vertices[k].color;
        for (int i = 0; i < 3; i++) c[i] = (float)(c0[i] + (c[i] - c0[i]) * alpha);
    }
    s_sprs.faded++;
}

#endif /* SF_SMOOTH_SCENE_H */
