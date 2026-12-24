/* Smooth Motion scene core, part 3 of 3: pairing two frames, spinning parts, and pieces of the in-between drawing.
 * Included by a port's Smooth Motion scene file (not compiled on its own), as scene_tags.h and scene_frame.h.
 *
 * These functions are the same in every game, but call or read something that is not. The port supplies that part
 * under the name used here. Before the include:
 *   ClipV            a corner for clip_near. Used here: p.
 *   s_pv             the provider's counters. Used here: depth.
 *   s_fade           the screen fades' counters. Used here: overlays, blended, unpaired, last_old, last_new.
 *   MAX_TRIS         the most triangles in a frame.
 *   SCENE_FADES_ENV  the name of the test variable that overrides the Screen fades option.
 * After it, the functions declared below. The Tri members used here besides scene_frame.h's: f.
 * (rect_tris in scene_frame.h takes the port's new_tri the same way.) */
#ifndef SMOOTH_MOTION_SCENE_PAIR_H
#define SMOOTH_MOTION_SCENE_PAIR_H

#include "mod_plugins.h"
#include "scene_frame.h"

/* The port's part */
static int pairable(const Tri* t);                 /* a screen-space primitive that may pair with an older one */
static int same_look(const Tri* a, const Tri* b);  /* same list, kind, texture and blending */
static int fade_same(const Tri* a, const Tri* b);  /* the same screen fade overlay in two frames */
static const Tri* otri_find(const Rec* old, const Tri* t); /* the older frame's triangle with t's corners, or NULL */
static uint32_t triset_find(uint64_t k);           /* the newer frame's triangle with key k, UINT32_MAX: none */
static const Spin* spin_group(uint32_t grp);       /* the group's fitted spin, NULL: moves in a straight line */
/* A vertex in the older frame and how it was found (has_old). */
static char old_vertex(const Rec* old, const Rec* nw, const Tri* t, uint64_t tok, const P3* pn, int world, P3* q);
/* The in-between position of corner k (q older, p newer): straight, or turned with its spinning part. */
static void lerp_p(const Rec* nw, const Tri* t, int k, const P3* q, const P3* p, double alpha, P3* out);
static int clip_near(const ClipV in[3], float nz, ClipV out[4]); /* corners left of a triangle cut at z = nz */
/* One original triangle of a spinning part, turned, clipped and submitted; returns the new triangle count. */
static uint32_t spin_emit(const Spin* g, const Tri* t, PsxPresentationMaterial m, uint64_t texture, double alpha,
                          int ox, int y, uint32_t identity, uint32_t n);

/* ------------------------------------------------------------------------------------------------------------ */
/* Pairing screen-space primitives                                                                               */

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
/* Vertices and spinning parts                                                                                   */

static int s_spin_hold; /* 1: a spinning part near the camera is held at the newer frame */
static int s_spin_rebuild = 1; /* 0 with s_spin_hold 0: the pieces the game cut are turned, not the original polygon */
static const Spin* spin_of(const Tri* t) { return spin_group(t->grp); }
static int spin_near(const Tri* t) {
    const Spin* g = s_spin_hold || s_spin_rebuild ? spin_of(t) : NULL;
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

/* ------------------------------------------------------------------------------------------------------------ */
/* Drawing                                                                                                       */

static void emit_depth(PsxPresentationTriangle* out, const Tri* t) {
    if (!t->depth) return;
    out->flags |= t->depth;
    s_pv.depth++;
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
