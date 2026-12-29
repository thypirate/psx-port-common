/* Smooth Motion scene core, part 3 of 3: pairing two frames, spinning parts, and pieces of the in-between drawing.
 * Included by a port's Smooth Motion scene file (not compiled on its own), as scene_tags.h and scene_frame.h.
 *
 * These functions are the same in every game, but call or read something that is not. The port supplies that part
 * under the name used here. Before the include:
 *   ClipV            a corner for clip_near and clip_box. Used here: p, u, v, c, sz_bias, how.
 *   s_out_tri, s_out_mat, s_out_fix  the in-between's triangles, their materials, and their vertices to move with the
 *                    motion field.
 *   s_pv             the provider's counters. Used here: depth.
 *   s_fade           the screen fades' counters. Used here: overlays, blended, unpaired, last_old, last_new.
 *   MAX_TRIS         the most triangles in a frame.
 *   SCENE_FADES_ENV  the name of the test variable that overrides the Screen fades option.
 *   same_list(a, b)  two triangles of two frames are in the same display list: by the list's number, or counted from
 *                    the scene's list in a game whose number of lists before it changes.
 *   SCENE_OWN_WINDOW(t)   triangle t belongs to a window inside the frame (a scope's picture), which native-wide does
 *                    not widen; 0 in a game without one.
 *   SCENE_NOTE_CUT(c)     marks ClipV *c as a point the clipping made, for a port's debug output, or ((void)0).
 *   SCENE_NOTE_OUT(n)     clears a port's own record of output triangle n, or ((void)0).
 *   SCENE_SPIN_SKIP(grp)  1: the port moves this part itself and it must not be turned (a wheel that goes with its
 *                    car's body); 0 in a game without such parts.
 *   SCENE_VIEWS      how many views one frame can hold (split-screen halves, a scope's window; Tri.view is below it).
 *   SCENE_NOTE_SAMPLES(os, ns, n)  the port's look at the n vertices (s_rep_a, s_rep_b) that frames os and ns share,
 *                    before the camera map is fitted, or ((void)0).
 *   SCENE_NOTE_CAMERA(m)  the port's look at a camera map that fits (a cut between two shots fits one too), or
 *                    ((void)0).
 *   SCENE_LIST_PLACE(r, t)  the display list of triangle t of frame r, as sprite_die_build compares it between two
 *                    frames: counted from the scene's list (Rec.main_list), or the list's number.
 * After it, the functions declared below. The Tri members used here besides scene_frame.h's: f, view, sprite,
 * sprite_life.
 * (rect_tris in scene_frame.h takes the port's new_tri the same way.) */
#ifndef SMOOTH_MOTION_SCENE_PAIR_H
#define SMOOTH_MOTION_SCENE_PAIR_H

#include "mod_plugins.h"
#include "scene_frame.h"

/* The port's part */
static int pairable(const Tri* t);                 /* a screen-space primitive that may pair with an older one */
static const Tri* otri_find(const Rec* old, const Tri* t); /* the older frame's triangle with t's corners, or NULL */
static uint32_t triset_find(uint64_t k);           /* the newer frame's triangle with key k, UINT32_MAX: none */
static void triset_build(const Rec* nw);           /* ... and the index it searches, built once per frame */
/* A view's camera map (rep_fit_view): m takes a level vertex of the newer frame to the older one, inv back. */
typedef struct { uint64_t old_seq, nw_seq; int ok, inv_ok; double m[3][4], inv[3][4]; uint32_t n; float median; } RepFit;
static const RepFit* rep_of(const Tri* t);         /* the map of the view t is in (s_repv) */
/* Each sample's error in screen pixels under map m (s_rep_e); returns the median. */
static float rep_errors(const double m[3][4], uint32_t n);
/* The in-between position of corner k (q older, p newer): straight, or turned with its spinning part. */
static void lerp_p(const Rec* nw, const Tri* t, int k, const P3* q, const P3* p, double alpha, P3* out);

/* ------------------------------------------------------------------------------------------------------------ */
/* Pairing screen-space primitives                                                                               */

/* The same list, kind, texture and blending. */
static int same_look(const Tri* a, const Tri* b) {
    if (!same_list(a, b) || a->kind != b->kind || a->textured != b->textured || a->m.semi != b->m.semi) return 0;
    if (!a->textured) return 1;
    if (a->m.texpage != b->m.texpage || a->m.clut_x != b->m.clut_x || a->m.clut_y != b->m.clut_y) return 0;
    for (int k = 0; k < 3; k++)
        if (a->u[k] != b->u[k] || a->v[k] != b->v[k]) return 0;
    return 1;
}
#define PAIR_CANDIDATES 2048
static uint32_t s_cand[PAIR_CANDIDATES], s_ncand; /* the older frame's primitives a newer one may pair with */
static void pair_index(const Rec* old) {
    s_ncand = 0;
    for (uint32_t i = 0; i < old->ntris && s_ncand < PAIR_CANDIDATES; i++) {
        const Tri* t = &old->tris[i];
        if (pairable(t) && !t->skip && !t->zero && t->ax == old->ax && t->ay == old->ay) s_cand[s_ncand++] = i;
    }
}
/* Lines pair as whole runs. The aiming reticle (lines in the scene list) is drawn in layers: the current reticle,
 * whose brackets change size every game frame while it zooms in, and dimmer copies of the last frames' reticles.
 * Each layer is a run of line packets between the scene's polygons, the runs in an order that changes with their
 * depth. Paired line by line (the nearest line of the same shape), an in-between moved some of a layer's lines
 * and drew others as the newer frame has them: two bracket sizes at once. A run pairs with the nearest older run of
 * the same lines (count, look, and the direction of each line); its lines move together from the older run to the
 * newer one, so the reticle zooms through the in-betweens. A run without such a partner is drawn as the newer frame
 * has it, whole. */
#define LINE_RUNS 1024
static uint32_t s_line_old[MAX_TRIS]; /* newer line triangle -> its partner in the older frame (UINT32_MAX: none) */
static struct { uint32_t at, n; } s_old_runs[LINE_RUNS];
static int same_line(const Tri* a, const Tri* b) {
    if (!same_look(a, b)) return 0;
    for (int k = 1; k < 3; k++) {
        const int ax = a->sx[k] - a->sx[0], ay = a->sy[k] - a->sy[0];
        const int bx = b->sx[k] - b->sx[0], by = b->sy[k] - b->sy[0];
        if ((ax > 0) != (bx > 0) || (ax < 0) != (bx < 0) || (ay > 0) != (by > 0) || (ay < 0) != (by < 0)) return 0;
    }
    return 1;
}
static void line_pair(const Rec* old, const Rec* nw) {
    uint32_t nruns = 0;
    for (uint32_t i = 0; i < old->ntris && nruns < LINE_RUNS;) {
        if (old->tris[i].kind != 3) { i++; continue; }
        const uint32_t j = line_run_end(old, i);
        s_old_runs[nruns].at = i;
        s_old_runs[nruns++].n = j - i;
        i = j;
    }
    for (uint32_t i = 0; i < nw->ntris;) {
        if (nw->tris[i].kind != 3) { i++; continue; }
        const uint32_t j = line_run_end(nw, i), n = j - i;
        uint32_t best = UINT32_MAX;
        int best_d = (int)FIELD_MAX + 1;
        for (uint32_t r = 0; r < nruns && best_d; r++) {
            if (s_old_runs[r].n != n) continue;
            int d = 0;
            for (uint32_t m = 0; m < n && d < best_d; m++) {
                const Tri *t = &nw->tris[i + m], *q = &old->tris[s_old_runs[r].at + m];
                if (q->skip || q->zero || q->ax != old->ax || q->ay != old->ay || !same_line(t, q)) { d = best_d; break; }
                for (int k = 0; k < 3; k++) {
                    const int ex = abs((t->sx[k] + t->dx) - (q->sx[k] + q->dx));
                    const int ey = abs((t->sy[k] + t->dy) - (q->sy[k] + q->dy));
                    if (ex > d) d = ex;
                    if (ey > d) d = ey;
                }
            }
            if (d < best_d) {
                best_d = d;
                best = s_old_runs[r].at;
            }
        }
        for (uint32_t m = 0; m < n; m++) s_line_old[i + m] = best == UINT32_MAX ? UINT32_MAX : best + m;
        i = j;
    }
}

/* ------------------------------------------------------------------------------------------------------------ */
/* The camera's motion, and a vertex's older position                                                            */

/* Level geometry the older frame never transformed (turning brings it in at the screen edge): its older position
 * follows from the camera's motion. The projection records are linear in view space (gte.cpp: x*z.. = OFX*z +
 * h*MAC1, OFY*z + h*MAC2, z), and level geometry is static, so between two frames every level vertex's older
 * record is one affine map of its newer one. The map is fitted, per frame pair, to the level vertices both frames
 * hold (weighted by 1/z, so the error is in screen pixels; one pass dropping the outliers: doors, lifts), and
 * applied to the level vertices that only the newer frame has. Each view of a frame is a camera of its own: one map per
 * view (Tri.view), fitted to its own vertices. */
static RepFit s_repv[SCENE_VIEWS];
static struct { uint64_t fits, ok; } s_reps;
static float s_rep_e[REP_SAMPLES];
/* A pair of frames whose map is already there is not fitted again. */
static void rep_fit_view(const Rec* old, const Rec* nw, uint8_t view) {
    RepFit* const rp = &s_repv[view];
    const uint64_t os = atomic_load(&old->seq), ns = atomic_load(&nw->seq);
    if (rp->old_seq == os && rp->nw_seq == ns) return;
    rp->old_seq = os;
    rp->nw_seq = ns;
    rp->ok = rp->inv_ok = 0;
    s_reps.fits++;
    uint32_t n = 0;
    for (uint32_t i = 0; i < nw->ntris && n < REP_SAMPLES; i++) {
        const Tri* t = &nw->tris[i];
        if (!t->world || t->ax != nw->ax || t->ay != nw->ay || t->view != view) continue;
        for (int k = 0; k < 3 && n < REP_SAMPLES; k++) {
            if (!(t->world & (1u << k)) || !t->tok[k] || t->p[k].z < 16.0f) continue;
            const uint32_t hh = map_find(old, t->tok[k]);
            if (hh == MAP_SIZE || old->key[hh] != t->tok[k] || old->amb[hh] == 1 || old->val[hh].z < 16.0f) continue;
            s_rep_a[n] = t->p[k];
            s_rep_b[n] = old->val[hh];
            n++;
        }
    }
    SCENE_NOTE_SAMPLES(os, ns, n);
    static uint8_t use[REP_SAMPLES];
    memset(use, 1, n);
    double m[3][4];
    if (!rep_solve(use, n, m)) return;
    const float med = rep_errors(m, n);
    const float lim = fmaxf(1.0f, 3.0f * med);
    for (uint32_t i = 0; i < n; i++) use[i] = s_rep_e[i] <= lim;
    if (!rep_solve(use, n, m)) return;
    rp->median = rep_errors(m, n);
    rp->n = n;
    if (rp->median > 1.0f) return; /* not one camera motion: leave it to the field */
    memcpy(rp->m, m, sizeof m);
    rp->ok = 1;
    SCENE_NOTE_CAMERA(m);
    s_reps.ok++;
    /* The inverse (older record -> newer) carries level geometry that only the older frame drew forward. */
    const double a = m[0][0], b = m[0][1], c = m[0][2], d = m[1][0], e = m[1][1], f = m[1][2], g = m[2][0],
                 h = m[2][1], k = m[2][2];
    const double det = a * (e * k - f * h) - b * (d * k - f * g) + c * (d * h - e * g);
    if (fabs(det) < 1e-9) return;
    const double r[3][3] = {{(e * k - f * h) / det, (c * h - b * k) / det, (b * f - c * e) / det},
                            {(f * g - d * k) / det, (a * k - c * g) / det, (c * d - a * f) / det},
                            {(d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det}};
    for (int o = 0; o < 3; o++) {
        for (int j = 0; j < 3; j++) rp->inv[o][j] = r[o][j];
        rp->inv[o][3] = -(r[o][0] * m[0][3] + r[o][1] * m[1][3] + r[o][2] * m[2][3]);
    }
    rp->inv_ok = 1;
}
static struct { uint64_t tried, rebuilt; } s_der;
/* The older frame's position of a tagged vertex: 'L' its own, 'D' rebuilt from its subdivision parents, 'R'
 * level geometry moved back with the camera, 'A' ambiguous, 'T' none (has_old). */
static char old_vertex(const Rec* old, const Rec* nw, const Tri* t, uint64_t tok, const P3* pn, int world, P3* q) {
    const Tri* ot = otri_find(old, t);
    for (int j = 0; ot && j < 3; j++)
        if (ot->tok[j] == tok) {
            *q = ot->p[j];
            /* The older frame's GPU drew this corner away from its projection (far; a packet it draws from its words,
             * not sat): the in-between starts where that frame showed it. From the projection, a corner drawn 280 px
             * from it beside the camera swung the wall's edge across the screen: a black wedge at the left edge for one
             * in-between. The newer frame's far corners are drawn from their words likewise. */
            if ((ot->far >> j & 1) && !ot->sat && q->z > 0.5f) {
                q->x = ot->gx[j] * q->z;
                q->y = ot->gy[j] * q->z;
            }
            q->x += (float)(ot->dx - t->dx) * q->z;
            q->y += (float)(ot->dy - t->dy) * q->z;
            return 'L';
        }
    const uint32_t hh = map_find(old, tok);
    if (hh != MAP_SIZE && old->key[hh] == tok) {
        /* Copies at different places in the older frame: level geometry is static, so its older position follows
         * from the camera's motion. Drawn at the newer position instead, a door frame's corner left a dark sliver
         * beside its lerped neighbours in between. */
        if (old->amb[hh] == 1) {
            if (!world || !rep_of(t)->ok) return 'A';
            rep_apply(rep_of(t)->m, pn, q);
            return 'R';
        }
        *q = old->val[hh];
        float dx, dy;
        old_offset(old, hh, t, &dx, &dy);
        q->x += dx * q->z;
        q->y += dy * q->z;
        return 'L';
    }
    if (deriv_find(nw, tok)) {
        s_der.tried++;
        if (old_derived(old, nw, tok, 0, q)) {
            s_der.rebuilt++;
            return 'D';
        }
    }
    if (world && rep_of(t)->ok) {
        rep_apply(rep_of(t)->m, pn, q);
        return 'R';
    }
    return 'T';
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Vertices and spinning parts                                                                                   */

/* The group's fitted spin, NULL: moves in a straight line. */
static const Spin* spin_group(uint32_t grp) {
    const Spin* g = !SCENE_SPIN_SKIP(grp) ? spin_find(grp, 0) : NULL;
    return g && g->ok == 1 ? g : NULL;
}
static const Spin* spin_of(const Tri* t) { return spin_group(t->grp); }
static int spin_near(const Tri* t) {
    const Spin* g = spin_of(t);
    return g && g->near;
}
/* The older frame's projection of a corner (its own triangle's, else the vertex's; not the drawn position), view
 * space. */
static int spin_pair(const Rec* old, const Tri* t, int k, double o[3], double p[3]) { /* f: the older frame's too */
    if (!t->tok[k] || fabsf(t->p[k].z) < 1.0f) return 0;
    P3 q;
    int got = 0;
    const Tri* ot = otri_find(old, t);
    for (int j = 0; ot && j < 3 && !got; j++)
        if (ot->tok[j] == t->tok[k]) {
            if (fabsf(ot->f[0] - t->f[0]) > 0.01f * t->f[0] || fabsf(ot->f[1] - t->f[1]) > 0.01f * t->f[1]) return 0;
            q = ot->p[j];
            q.x += (float)(ot->dx - t->dx) * q.z;
            q.y += (float)(ot->dy - t->dy) * q.z;
            got = 1;
        }
    if (!got) {
        const uint32_t hh = map_find(old, t->tok[k]);
        if (hh == MAP_SIZE || old->key[hh] != t->tok[k] || old->amb[hh] == 1) return 0;
        q = old->val[hh];
        float dx, dy;
        old_offset(old, hh, t, &dx, &dy);
        q.x += dx * q.z;
        q.y += dy * q.z;
    }
    if (fabsf(q.z) < 1.0f || !t->f[0] || !t->f[1]) return 0;
    o[0] = q.x / t->f[0]; o[1] = q.y / t->f[1]; o[2] = q.z;
    p[0] = t->p[k].x / t->f[0]; p[1] = t->p[k].y / t->f[1]; p[2] = t->p[k].z;
    return 1;
}
/* A projected vertex in between: its tag's older position lerped to the newer one (old_vertex's letter), or the newer one
 * when the older frame has no usable position (T: tag missing, A: ambiguous, P: no tag). */
static char lerp_vertex(const Rec* old, const Rec* nw, const Tri* t, int k, double alpha, P3* out) {
    *out = t->p[k];
    if (!t->tok[k]) return 'P';
    P3 q;
    const char c = old_vertex(old, nw, t, t->tok[k], &t->p[k], (t->world >> k) & 1, &q);
    if (!has_old(c)) return c;
    lerp_p(nw, t, k, &q, &t->p[k], alpha, out);
    return c;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Clipping                                                                                                      */

/* Near-plane clipping in between, as the native frames do it (gpu.c native_wide_projective_draw, near_z of the
 * projection): the homogeneous projection (x*z, y*z, z) is linear in view space, so the polygon is cut at
 * z = near_z by linear interpolation of position, texture coordinates and colour, and drawn as one or two
 * triangles. Without it, a wall passing the camera was drawn in between from the game's clamped screen shape. */
static int clip_near(const ClipV in[3], float nz, ClipV out[4]) {
    int n = 0;
    for (int k = 0; k < 3; k++) {
        const ClipV* a = &in[k];
        const ClipV* b = &in[(k + 1) % 3];
        const int ain = a->p.z >= nz, bin = b->p.z >= nz;
        if (ain) out[n++] = *a;
        if (ain != bin) {
            const float f = (nz - a->p.z) / (b->p.z - a->p.z);
            ClipV* c = &out[n++];
            c->p.x = a->p.x + (b->p.x - a->p.x) * f;
            c->p.y = a->p.y + (b->p.y - a->p.y) * f;
            c->p.z = nz;
            c->u = a->u + (b->u - a->u) * f;
            c->v = a->v + (b->v - a->v) * f;
            c->sz_bias = a->sz_bias + (b->sz_bias - a->sz_bias) * f;
            for (int j = 0; j < 3; j++) c->c[j] = a->c[j] + (b->c[j] - a->c[j]) * f;
            c->how = has_old(a->how) && has_old(b->how) ? 'L' : 'T';
            SCENE_NOTE_CUT(c);
        }
    }
    return n;
}
/* The native frame cuts such a polygon at the draw area's edges too, in the same homogeneous space
 * (gpu_projective_clip.h, from gl_renderer_draw_projected_triangle), so the colour and texture coordinates it
 * interpolates across the screen start from their true values at the screen edge. Cut at the near plane alone, an
 * in-between interpolated them on screen from a corner far off it: a wall beside the camera whose corner behind it
 * is lit differently came out darker in between than in the game frames, a 20 Hz flicker while standing still.
 * dx, dy: the screen offset of (x / z, y / z); x0..y1: the box, in output pixels. */
static int clip_box(ClipV* poly, int n, double dx, double dy, double x0, double x1, double y0, double y1) {
    ClipV tmp[12];
    for (int plane = 0; plane < 4 && n; plane++) {
        int m = 0;
        for (int k = 0; k < n && m < 11; k++) {
            const ClipV* a = &poly[(k + n - 1) % n];
            const ClipV* b = &poly[k];
            double d[2];
            for (int s = 0; s < 2; s++) {
                const P3* p = s ? &b->p : &a->p;
                d[s] = plane == 0 ? p->x + (dx - x0) * p->z
                     : plane == 1 ? (x1 - dx) * p->z - p->x
                     : plane == 2 ? p->y + (dy - y0) * p->z
                                  : (y1 - dy) * p->z - p->y;
            }
            if ((d[0] >= 0) != (d[1] >= 0)) {
                const float f = (float)(d[0] / (d[0] - d[1]));
                ClipV* c = &tmp[m++];
                c->p.x = a->p.x + (b->p.x - a->p.x) * f;
                c->p.y = a->p.y + (b->p.y - a->p.y) * f;
                c->p.z = a->p.z + (b->p.z - a->p.z) * f;
                c->u = a->u + (b->u - a->u) * f;
                c->v = a->v + (b->v - a->v) * f;
                c->sz_bias = a->sz_bias + (b->sz_bias - a->sz_bias) * f;
                for (int j = 0; j < 3; j++) c->c[j] = a->c[j] + (b->c[j] - a->c[j]) * f;
                c->how = has_old(a->how) && has_old(b->how) ? 'L' : 'T';
                SCENE_NOTE_CUT(c);
            }
            if (d[1] >= 0) tmp[m++] = *b;
        }
        memcpy(poly, tmp, (size_t)m * sizeof *tmp);
        n = m;
    }
    return n;
}
/* Native-wide: a packet's clip widens to the wide surface's sides, except the inner edge of a split-screen half (its
 * draw area exactly the left or right half of the frame: the two-player arenas), which the native frames keep too
 * (psxrecomp gpu_gl_renderer.c wide_split_cols). Without it the left player's view spilled over the right margin and
 * the right player's view stopped at the 4:3 edge. ox: output column of display column 0; [cx0, cx1]: the wide
 * output columns. A window inside the frame (SCENE_OWN_WINDOW) keeps its own size. */
static void wide_clip_x(const Tri* t, const PsxPresentationMaterial* m, int ox, int cx0, int cx1, int* c0, int* c2) {
    if (SCENE_OWN_WINDOW(t)) return;
    const int native_w = cx1 + 1 - cx0 - 2 * (ox - cx0);
    *c0 = cx0;
    *c2 = cx1;
    if (native_w < 2 || (native_w & 1)) return;
    const int half = native_w / 2;
    if (m->clip[0] == 0 && m->clip[2] == half - 1)
        *c2 = ox + half - 1;
    else if (m->clip[0] == half && m->clip[2] == native_w - 1)
        *c0 = ox + half;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Triangles of the older frame only: draw order                                                                 */

static int triset_has(uint64_t k) { return triset_find(k) != UINT32_MAX; }
typedef struct { float x[5], y[5], z[5]; int n; } LatePts;
/* Points of a triangle (view space): the centroid of its part in front of the camera and halfway to each corner. */
static int late_points(const P3 tp[3], LatePts* s) {
    ClipV tv[3] = {0}, tc[4];
    memset(tv, 0, sizeof tv);
    for (int k = 0; k < 3; k++) tv[k].p = tp[k];
    const int tn = clip_near(tv, 1.0f, tc);
    if (tn < 3) return 0;
    P3 c = {0, 0, 0};
    for (int k = 0; k < tn; k++) { c.x += tc[k].p.x / tn; c.y += tc[k].p.y / tn; c.z += tc[k].p.z / tn; }
    s->n = 1 + tn;
    for (int q = 0; q < s->n; q++) {
        const P3 e = q ? tc[q - 1].p : c;
        const float x = (c.x + e.x) / 2, y = (c.y + e.y) / 2, z = (c.z + e.z) / 2;
        s->x[q] = x / z;
        s->y[q] = y / z;
        s->z[q] = z;
    }
    return 1;
}
/* A triangle (view space) covers one of the points, nearer there or within a tenth of its depth. */
static int late_covers(const P3 up[3], const LatePts* s) {
    ClipV cv[3] = {0}, co[4]; /* its part in front of the camera (a wall beside it reaches behind) */
    memset(cv, 0, sizeof cv);
    for (int k = 0; k < 3; k++) cv[k].p = up[k];
    const int nv = clip_near(cv, 1.0f, co);
    for (int f = 0; f + 2 < nv; f++) {
        const P3* v[3] = {&co[0].p, &co[f + 1].p, &co[f + 2].p};
        float ux[3], uy[3];
        for (int k = 0; k < 3; k++) { ux[k] = v[k]->x / v[k]->z; uy[k] = v[k]->y / v[k]->z; }
        const float d = (uy[1] - uy[2]) * (ux[0] - ux[2]) + (ux[2] - ux[1]) * (uy[0] - uy[2]);
        if (fabsf(d) < 1e-6f) continue;
        for (int q = 0; q < s->n; q++) {
            const float b0 = ((uy[1] - uy[2]) * (s->x[q] - ux[2]) + (ux[2] - ux[1]) * (s->y[q] - uy[2])) / d;
            const float b1 = ((uy[2] - uy[0]) * (s->x[q] - ux[2]) + (ux[0] - ux[2]) * (s->y[q] - uy[2])) / d;
            const float b2 = 1.0f - b0 - b1;
            if (b0 < 0 || b1 < 0 || b2 < 0) continue;
            const float iz = b0 / v[0]->z + b1 / v[1]->z + b2 / v[2]->z; /* 1/z is affine on screen */
            if (iz * s->z[q] * 1.1f > 1.0f) return 1;
        }
    }
    return 0;
}

/* A particle's life ends and it is reborn elsewhere (or freed): its last sprite is in the older frame only, the newborn
 * one in the newer frame only. Held to the frames, a fire's dimmest sprites popped out and in at the first in-between of
 * every game frame. The game fades every sprite in and out over its life, so in between the ending sprite fades out
 * where the older frame drew it, and the reborn one fades in (render_pair). Only for a life the game ends: SPR_LAST in
 * the older frame, and SPR_FIRST for the newborn. */
#define SPR_DIE_CAP 256u
static struct { uint32_t old, anchor; } s_sdie[SPR_DIE_CAP];
static uint32_t s_nsdie, s_sdie_at;
static void sprite_die_build(const Rec* old, const Rec* nw) {
    s_nsdie = s_sdie_at = 0;
    triset_build(nw);
    uint32_t anchor = nw->ntris; /* the newer copy of the next older triangle both frames draw; else the scene's end */
    for (uint32_t i = nw->ntris; i-- > 0;)
        if (nw->tris[i].list == nw->main_list) { anchor = i + 1; break; }
    for (uint32_t i = old->ntris; i-- > 0;) {
        const Tri* t = &old->tris[i];
        if (t->ax != old->ax || t->ay != old->ay || !t->tok[0] || !t->tok[1] || !t->tok[2]) continue;
        const uint32_t a = triset_find(tri_key(t));
        if (a != UINT32_MAX) {
            if (SCENE_LIST_PLACE(nw, &nw->tris[a]) == SCENE_LIST_PLACE(old, t)) anchor = a;
            continue;
        }
        if (t->sprite != 7 || !(t->sprite_life & SPR_LAST) || t->proj != 7 || t->zero || s_nsdie >= SPR_DIE_CAP) continue;
        s_sdie[s_nsdie].old = i;
        s_sdie[s_nsdie].anchor = anchor;
        s_nsdie++;
    }
    /* collected back to front: put them in draw order (anchor, then the older frame's order) */
    qsort(s_sdie, s_nsdie, sizeof s_sdie[0], gone_cmp);
}

/* ------------------------------------------------------------------------------------------------------------ */
/* Drawing                                                                                                       */

/* Cuts the clip c0..c3 (left, top, right, bottom; output pixels) to columns [cx0, cx1] and rows [top, bottom] and stores
 * it in m. 0: nothing is left of it, draw nothing. */
static int clip_store(PsxPresentationMaterial* m, int c0, int c1, int c2, int c3, int cx0, int cx1, int top, int bottom) {
    if (c0 < cx0) c0 = cx0;
    if (c1 < top) c1 = top;
    if (c2 > cx1) c2 = cx1;
    if (c3 > bottom) c3 = bottom;
    if (c2 < c0 || c3 < c1) return 0;
    m->clip[0] = (int16_t)c0; m->clip[1] = (int16_t)c1; m->clip[2] = (int16_t)c2; m->clip[3] = (int16_t)c3;
    return 1;
}
/* Starts output triangle n, drawn from t: cleared, with its identity and flags. persp: perspective-correct texture. */
static PsxPresentationTriangle* out_begin(uint32_t n, uint64_t identity, int persp, const Tri* t) {
    PsxPresentationTriangle* o = &s_out_tri[n];
    memset(o, 0, sizeof *o);
    o->identity = identity;
    o->resource = n;
    o->flags = (persp ? 0 : PSX_PRESENTATION_AFFINE_UV) | presentation_mark(t);
    return o;
}
/* The texture coordinates and the colour of t's corner k. */
static void out_shade(PsxPresentationDrawVertex* v, const Tri* t, int k, float uv[3][2]) {
    v->uv[0] = uv[k][0];
    v->uv[1] = uv[k][1];
    vertex_color(t, k, v->color);
    v->color[3] = 1.0f;
}
/* A corner a of t after clipping: all but its depth. */
static void out_clipped(PsxPresentationDrawVertex* v, const ClipV* a, const Tri* t, int ox, int y) {
    v->x = a->p.x / a->p.z + t->dx + ox;
    v->y = a->p.y / a->p.z + t->dy + y;
    v->reciprocal_z = 1.0 / a->p.z;
    v->uv[0] = a->u;
    v->uv[1] = a->v;
    for (int j = 0; j < 3; j++) v->color[j] = a->c[j];
    v->color[3] = 1.0f;
}
/* The GPU's size limit (oversize) for corners that are not whole pixels. */
static int size_fits(const float x[3], const float y[3]) {
    float lo_x = 1e9f, hi_x = -1e9f, lo_y = 1e9f, hi_y = -1e9f;
    for (int k = 0; k < 3; k++) {
        lo_x = fminf(lo_x, x[k]); hi_x = fmaxf(hi_x, x[k]);
        lo_y = fminf(lo_y, y[k]); hi_y = fmaxf(hi_y, y[k]);
    }
    return hi_x - lo_x <= 1023.0f && hi_y - lo_y <= 511.0f;
}
static void emit_depth(PsxPresentationTriangle* out, const Tri* t) {
    if (!t->depth) return;
    out->flags |= t->depth;
    s_pv.depth++;
}
/* Screen fades. A game fades the picture with a full-screen flat untextured semi-transparent quad whose grey changes by
 * one step per game frame. The in-betweens drew the newer frame's grey, so the picture moved in steps at the game's
 * frame rate. With smooth fades on, such an overlay present in both game frames at the same place takes the grey between
 * the two. An overlay is a flat untextured semi-transparent quad or rectangle without projection that covers at least
 * half of the display; it pairs with the older frame's overlay of the same list, kind, blend mode and screen corners.
 * One the older frame lacks (the first frame of a fade, a one-frame flash) is drawn as the newer frame has it.
 * Launcher option Screen fades (read_fades): auto is smooth, but the original steps when vertex correction is off. */
static int fade_same(const Tri* a, const Tri* b) {
    return same_list(a, b) && a->kind == b->kind && a->m.semi == b->m.semi && fade_overlay(a) && same_place(a, b);
}
/* A screen fade's colour between the two frames. */
static void fade_color(const Rec* old, const Rec* nw, uint32_t ti, double alpha, PsxPresentationTriangle* o) {
    s_fade.overlays++;
    const Tri* t = &nw->tris[ti];
    /* The k-th such overlay of the newer frame pairs with the k-th of the older one: the game can draw several at one
     * place (night vision's green additive rectangle over the level's own), each with its own colour. */
    uint32_t rank = 0;
    for (uint32_t i = 0; i < ti; i++)
        if (nw->tris[i].ax == nw->ax && nw->tris[i].ay == nw->ay && fade_same(&nw->tris[i], t)) rank++;
    const Tri* q = NULL;
    for (uint32_t i = 0; i < old->ntris && !q; i++) {
        const Tri* c = &old->tris[i];
        if (c->ax == old->ax && c->ay == old->ay && fade_same(c, t) && !rank--) q = c;
    }
    if (!q) { s_fade.unpaired++; return; }
    if (q->rgb[0] == t->rgb[0]) return;
    float c0[3];
    vertex_color(q, 0, c0);
    for (int k = 0; k < 3; k++) {
        float* c = o->vertices[k].color;
        for (int i = 0; i < 3; i++) c[i] = (float)(c0[i] + (c[i] - c0[i]) * alpha);
    }
    s_fade.blended++;
    s_fade.last_old = q->rgb[0];
    s_fade.last_new = t->rgb[0];
}
static int s_persp; /* the session's perspective-correct texturing, read per in-between (render_pair) */
/* Turn one original triangle, clip in homogeneous view space, then submit it with the original UVs and colors.
 * The projection and scene depth use the same turned Z. A validated GTE SZ at the source adds only its
 * quantization bias, interpolated across newly clipped edges. */
static uint32_t spin_emit(const Spin* g, const Tri* t, PsxPresentationMaterial m, uint64_t texture, double alpha,
                          int ox, int y, uint32_t identity, uint32_t n) {
    ClipV in[3] = {0}, out[12];
    float uv[3][2] = {{0}};
    if (t->textured) {
        m.texture_version = texture;
        tri_limits(t, s_persp, &m, uv);
        m.filter = tri_filter(t);
    }
    for (int k = 0; k < 3; k++) {
        spin_turn(g, &t->p[k], alpha, &in[k].p);
        in[k].u = uv[k][0];
        in[k].v = uv[k][1];
        in[k].how = 'L';
        vertex_color(t, k, in[k].c);
        const float bias = t->native_sz[k] - t->p[k].z;
        if (t->native_sz[k] > 0 && t->native_sz[k] < UINT16_MAX && fabsf(bias) <= 1.0f)
            in[k].sz_bias = bias;
    }
    const int dx = t->dx + ox, dy = t->dy + y;
    int vertices = clip_near(in, fmaxf(t->near_z, 1.0f), out);
    vertices = clip_box(out, vertices, dx, dy, m.clip[0] - 1.0, m.clip[2] + 2.0,
                        m.clip[1] - 1.0, m.clip[3] + 2.0);
    const int scene_depth = t->depth == PSX_PRESENTATION_SCENE_DEPTH;
    for (int j = 1; j + 1 < vertices; j++) {
        const ClipV* corners[3] = {&out[0], &out[j], &out[j + 1]};
        PsxPresentationTriangle* triangle = out_begin(n, identity, s_persp, t);
        for (int k = 0; k < 3; k++) {
            const ClipV* a = corners[k];
            PsxPresentationDrawVertex* v = &triangle->vertices[k];
            v->x = a->p.x / a->p.z + dx;
            v->y = a->p.y / a->p.z + dy;
            v->reciprocal_z = 1.0f / a->p.z;
            v->depth = scene_depth ? fmaxf(1.0f, a->p.z + a->sz_bias) : a->p.z;
            v->uv[0] = a->u;
            v->uv[1] = a->v;
            memcpy(v->color, a->c, sizeof a->c);
            v->color[3] = 1.0f;
        }
        emit_depth(triangle, t);
        s_out_fix[n] = 0;
        SCENE_NOTE_OUT(n);
        s_out_mat[n++] = m;
    }
    return n;
}
/* A near spinning part's original polygon (its packet's source, or the anchor itself), turned: spin_emit. */
static uint32_t spin_emit_source(const Spin* spin, const Tri* anchor, const SubSource* source,
                                 PsxPresentationMaterial m, uint64_t texture, double alpha,
                                 int ox, int y, uint32_t identity, uint32_t n) {
    Tri t = *anchor;
    if (source) {
        t.near_z = source->nz;
        t.tracked = 1;
        m.texpage = source->tpage;
        m.clut_x = (uint16_t)((source->clut & 0x3Fu) * 16);
        m.clut_y = (uint16_t)((source->clut >> 6) & 0x1FFu);
        m.flags |= PSX_PRESENTATION_TEXTURED;
        m.flags &= ~PSX_PRESENTATION_RAW_TEXTURE;
        if (source->cmd & 1) m.flags |= PSX_PRESENTATION_RAW_TEXTURE;
        m.semi = source->cmd & 2 ? (int16_t)((m.texpage >> 5) & 3) : -1;
    }
    if (m.semi < 0 && !t.depth && gte_geometry_correction_enabled() && gl_renderer_get_pgxp_depth())
        t.depth = PSX_PRESENTATION_SCENE_DEPTH;
    if (!source) return spin_emit(spin, &t, m, texture, alpha, ox, y, identity, n);

    static const unsigned split[2][3] = {{0, 1, 2}, {1, 2, 3}};
    for (int half = 0; half < (source->n == 4 ? 2 : 1); half++) {
        for (int k = 0; k < 3; k++) {
            const unsigned v = split[half][k];
            t.p[k] = source->p[v];
            t.native_sz[k] = source->sz[v];
            t.u[k] = (uint8_t)source->uv[v];
            t.v[k] = (uint8_t)(source->uv[v] >> 8);
            t.rgb[k] = source->rgb[v];
        }
        n = spin_emit(spin, &t, m, texture, alpha, ox, y, identity, n);
    }
    return n;
}

/* ------------------------------------------------------------------------------------------------------------ */
/* The Screen fades option                                                                                       */

static void read_fades(void) {
    s_fades = psx_mod_option_is("fades", "smooth")     ? FADES_SMOOTH
            : psx_mod_option_is("fades", "original") ? FADES_ORIGINAL
                                                      : FADES_AUTO;
    const char* e = getenv(SCENE_FADES_ENV); /* 1 / 0 overrides the launcher for a test run */
    if (e && *e) s_fades = *e == '0' ? FADES_ORIGINAL : FADES_SMOOTH;
}
static int option_changed(const char* option_id, const char* value) {
    (void)value;
    if (!option_id || strcmp(option_id, "fades")) return 0; /* the frame rate takes effect at the next start */
    read_fades();
    return 1;
}

#endif /* SMOOTH_MOTION_SCENE_PAIR_H */
