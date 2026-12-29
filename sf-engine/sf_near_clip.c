/* Near clip for the Syphon Filter engine (see sf_near_clip.h). Every game value comes from the port's table.
 *
 * The world renderer transforms each cell's vertices once into fixed-size records (SXY as the GTE stores it, unpacked
 * and saturated to -1024..1023; then SZ with an off-screen flag) and builds polygons that index those records by byte
 * offset, so the source of a record is sources + (ptr - records) / record_size * source_size.
 *   polygon     the flag-sum branch drops a polygon whose corners are all flagged off screen. Project the corners and
 *               clear the sum when one is nearer than H/2; the runtime clips it.
 *   facing      back faces are decided on NCLIP's MAC0 over the clamped corners. Fix MAC0's sign to the 3D winding.
 *   links       make sure every corner of a near or clamped polygon carries a projection record, and calibrate the
 *               horizontal scale (widescreen squash) against the game's own SX on visible corners.
 *   halves      (optional) a quad's two halves are tested again; set both from the 3D corners, note which stay.
 *   size_test   a polygon that passes is subdivided later from its packet: give every corner of it a record.
 *   no_split    keep a near polygon whole (with geometry correction, every polygon the size test passes).
 *   object_tri  objects: a saturated corner gets its projection from the GTE's V0..V2.
 *   subs        each new sub-quad corner is placed on the source by its texture coordinates and gets the weighted
 *               mix of the source's records (homogeneous coordinates are linear in 3D).
 * A corner counts as clamped when its SXY is saturated, when it is nearer than H/2, or when its view x/y lies outside
 * IR1/IR2's 16-bit range (RTPT clamps IR before the divide, so it stops at |SX| = H * 0x7FFF / SZ). Only clamped
 * polygons get their facing changed; the others keep the game's own NCLIP.
 * Debug server: mod_cmd <command> "" (state and counters), "0"/"1" (off/on), "z" (zero counters), "p0/p1", "r0/r1",
 * "m<px>", "b<N>" (test runs: pause the host at vblank N); A/B switches "k0", "f0", "n0", "q0", "w0", "c0". */
#include "sf_near_clip.h"
#include "cpu_state.h"
#include "mod_plugins.h"
#include "pgxp.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int gte_geometry_correction_enabled(void);

static const sf_near_clip_config* C;
static char s_pause_reason[64];

static int enabled;
/* A/B switches for test runs (mod_cmd k0/f0/n0, or the debug variable "k0 f0"): keep near polygons the flag-sum
 * test drops, fix facing and quad halves, keep near polygons whole. All on by default. */
static int keep_on = 1, face_on = 1, whole_on = 1, subrec_on = 1; /* q0: no records on subdivided pieces */
static int whole_all = 1; /* w0: split polygons with no corner near the camera, as the game does */
/* c0: split a polygon with a corner clamped far past the screen edge (in front of the camera), as the game does.
 * Split, its pieces come from the clamped corner and do not meet (slabs of a wall beside the camera). */
static int whole_clamped = 1;
static uint32_t unsplit_all, unsplit_clamped;
/* Counters (mod_cmd). fire[] counts every call of each hook, enabled or not. */
enum { F_POLY, F_FACING, F_LINK, F_HALVES, F_SIZE, F_NOSPLIT, F_SUBQ, F_SUBT, F_OBJ, F_COUNT };
static uint32_t fire[F_COUNT];
static uint32_t near_polys, kept, kept_linked, behind, dropped_far, bgez, refaced, halved, unsplit;
static uint32_t link_native, attached, queued_native, queued_attached, obj_native, attached_obj, checked, mismatched;

typedef struct {
    double x, y, z; /* homogeneous screen (x*z, y*z) and view depth */
    int ir;         /* view x or y outside IR1/IR2's -0x8000..0x7FFF: the GTE clamped it, so SX/SY stop short */
} Proj;
static uint32_t mm_x, ir_clamped; /* mismatches in x; corners whose IR1/IR2 the GTE clamped */
static double mm_last[6]; /* last mismatch: my sx, game sx, my sy, game sy, my z, game SZ */
static uint32_t last_h; /* GTE H at the last polygon */
static double kx = 1; /* horizontal scale vs H (widescreen squash), calibrated on visible corners */

static int16_t lo16(uint32_t w) { return (int16_t)(w & 0xFFFFu); }
static int16_t hi16(uint32_t w) { return (int16_t)(w >> 16); }
/* A GTE SXY word (x low half, y high half), saturated to -0x400..0x3FF by the GTE. */
static int saturated(uint32_t w) {
    const int32_t x = lo16(w), y = hi16(w);
    return x <= -1023 || x >= 1023 || y <= -1023 || y >= 1023;
}

/* View-space transform exactly as RTPS: MAC = (TR<<12 + R*V) >> 12. */
static Proj project_v(const struct CPUState* cpu, int32_t x, int32_t y, int32_t z) {
    const uint32_t* c = cpu->gte_ctrl;
    const int64_t r11 = lo16(c[0]), r12 = hi16(c[0]), r13 = lo16(c[1]), r21 = hi16(c[1]), r22 = lo16(c[2]),
                  r23 = hi16(c[2]), r31 = lo16(c[3]), r32 = hi16(c[3]), r33 = lo16(c[4]);
    const double vx = (double)((((int64_t)(int32_t)c[5] << 12) + r11 * x + r12 * y + r13 * z) >> 12);
    const double vy = (double)((((int64_t)(int32_t)c[6] << 12) + r21 * x + r22 * y + r23 * z) >> 12);
    const double vz = (double)((((int64_t)(int32_t)c[7] << 12) + r31 * x + r32 * y + r33 * z) >> 12);
    const double ofx = (int32_t)c[24] / 65536.0, ofy = (int32_t)c[25] / 65536.0, h = (uint16_t)c[26];
    return (Proj){ofx * vz + h * kx * vx, ofy * vz + h * vy, vz, vx > 32767 || vx < -32768 || vy > 32767 || vy < -32768};
}
/* A world vertex source: VX, VY, VZ halfwords. */
static Proj project(const struct CPUState* cpu, uint32_t vaddr) {
    return project_v(cpu, (int16_t)psx_mod_read_half(vaddr + C->source_xyz[0]),
                     (int16_t)psx_mod_read_half(vaddr + C->source_xyz[1]),
                     (int16_t)psx_mod_read_half(vaddr + C->source_xyz[2]));
}

/* The polygon being drawn, set at the polygon branch. */
static uint32_t poly_v1, poly_s2, poly_ptr[4], poly_n;
static Proj proj[4];
static int poly_proj;  /* proj[] holds this polygon's corners */
static int poly_near;  /* 1: a corner is saturated or has a small SZ; 2: a corner is nearer than H/2 */
static int poly_clamped; /* the game's SXY of a corner is clamped: saturated, or nearer than H/2 */
static uint8_t poly_order[4], poly_slots; /* which corner sits in each packet slot (after the quad-half test, if any) */
static int poly_valid;
static int poly_kept; /* this polygon was kept at the polygon branch */

static uint32_t src_of(uint32_t ptr) { return poly_s2 + (ptr - poly_v1) / C->record_size * C->source_size; }
static void compute_proj(const struct CPUState* cpu) {
    for (unsigned i = 0; i < poly_n; i++)
        proj[i] = project(cpu, src_of(poly_ptr[i]));
    poly_proj = 1;
}

/* The flag-sum branch: the sum of the corners' flag words (a triangle adding a flag), shifted so it is negative when
 * every corner is flagged off screen. Keep a polygon with a corner nearer than H/2; the runtime clips it. */
static void polygon(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_POLY]++;
    poly_valid = 0;
    poly_proj = 0;
    poly_near = 0;
    poly_clamped = 0;
    poly_kept = 0;
    if (!enabled)
        return;
    const uint32_t v1 = cpu->gpr[C->reg_records];
    poly_v1 = v1;
    poly_s2 = cpu->gpr[C->reg_sources];
    for (unsigned i = 0; i < 4; i++)
        poly_ptr[i] = cpu->gpr[C->reg_corner[i]];
    poly_n = (int32_t)cpu->gpr[C->reg_quad] < 0 ? 4 : 3;
    for (unsigned i = 0; i < poly_n; i++)
        if (poly_ptr[i] < v1 || (poly_ptr[i] - v1) % C->record_size)
            return; /* not a record of this cell: leave the polygon alone */
    poly_valid = 1;
    poly_slots = (uint8_t)poly_n;
    for (unsigned i = 0; i < 4; i++)
        poly_order[i] = (uint8_t)i;
    const double h = (uint16_t)cpu->gte_ctrl[26];
    last_h = (uint16_t)cpu->gte_ctrl[26];
    for (unsigned i = 0; i < poly_n; i++) {
        const uint32_t sxy = psx_mod_read_word(poly_ptr[i]), sz = psx_mod_read_word(poly_ptr[i] + C->record_sz) & 0xFFFFu;
        /* Saturated, or an SZ near the camera: a corner just behind it can keep ordinary-looking SX/SY with SZ 0. */
        const int32_t sx = lo16(sxy), sy = hi16(sxy);
        if (saturated(sxy))
            poly_near = poly_clamped = 1;
        else if (sz <= h)
            poly_near = 1;
        /* RTPT saturates IR1/IR2 at 0x7FFF: a corner far to the side stops at |SX| = H * 0x7FFF / SZ. Its SX/SY then
         * sit near that limit; project it to know. */
        else if ((double)(sx < 0 ? -sx : sx) * sz >= h * 32000.0 || (double)(sy < 0 ? -sy : sy) * sz >= h * 32000.0)
            poly_near = 1;
    }
    if (psx_mod_read_word(C->facing.address) != C->facing.word)
        bgez++;
    if (!poly_near)
        return;
    compute_proj(cpu);
    /* The GTE's divide overflows when H >= 2 * SZ: a corner at exactly z = H/2 is clamped like one behind it ('<'
     * left a one-frame black wedge). */
    for (unsigned i = 0; i < poly_n; i++)
        if (proj[i].z <= h / 2)
            poly_near = 2, poly_clamped = 1;
        else if (proj[i].ir)
            poly_clamped = 1, ir_clamped++;
    if (poly_near == 2)
        near_polys++;
    if ((int32_t)cpu->gpr[C->reg_flags] < 0) {
        double zmax = proj[0].z;
        for (unsigned i = 1; i < poly_n; i++)
            if (proj[i].z > zmax)
                zmax = proj[i].z;
        if (poly_near == 2 && zmax >= 1) {
            if (keep_on)
                cpu->gpr[C->reg_flags] = 0, poly_kept = 1;
            kept++; /* counted with keep_on off too: the polygons the A/B switch leaves dropped */
        } else if (poly_near == 2)
            behind++; /* every corner behind the GPU's clip plane (z = 1): nothing to draw, left dropped */
        else
            dropped_far++; /* all flagged, every corner in front: the game's own drop, left as is */
    }
}

/* Winding of three homogeneous corners: z0 z1 z2 times NCLIP's MAC0 while every corner is in front, and the sign of
 * the 3D winding otherwise. */
static double det3(const Proj* a, const Proj* b, const Proj* c) {
    return a->x * (b->y * c->z - b->z * c->y) - a->y * (b->x * c->z - b->z * c->x) + a->z * (b->x * c->y - b->y * c->x);
}
/* Does the ray meet triangle a b c in front of the camera, whichever way the triangle faces? */
static int meets(const Proj* a, const Proj* b, const Proj* c, const Proj* ray) {
    const double d = det3(a, b, c);
    return d != 0 && det3(a, b, ray) * d >= 0 && det3(b, c, ray) * d >= 0 && det3(c, a, ray) * d >= 0;
}
/* Does this polygon hide the whole picture? The ray through every picture corner has to meet it. With the camera almost
 * in the polygon's plane the two halves of a quad can face opposite ways, so each half is tested on its own. The picture
 * is 320x240 around the GTE's screen offset; a shorter one (split screen) can only be found hidden less often. */
static int hides_picture(const struct CPUState* cpu) {
    const double ofx = (int32_t)cpu->gte_ctrl[24] / 65536.0, ofy = (int32_t)cpu->gte_ctrl[25] / 65536.0;
    for (unsigned i = 0; i < 4; i++) {
        const Proj ray = {ofx + (i & 1 ? 160 : -160), ofy + (i & 2 ? 120 : -120), 1, 0};
        if (!meets(&proj[0], &proj[1], &proj[2], &ray) && (poly_n != 4 || !meets(&proj[2], &proj[1], &proj[3], &ray)))
            return 0;
    }
    return 1;
}
/* The facing branch: MAC0 of NCLIP on the clamped corners; a front face whose clamped corner flipped the winding was
 * sent to the back-face path and dropped. One that would hide the whole picture stays dropped: a scripted camera can sit
 * right in front of a wall that the game never drew, and the scene behind it has to stay visible. */
static void facing(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_FACING]++;
    if (!enabled || !face_on || !poly_valid || !poly_clamped || !poly_proj)
        return;
    const double d = det3(&proj[0], &proj[1], &proj[2]);
    const int32_t mac0 = (int32_t)cpu->gpr[C->reg_mac0];
    if (d > 0 && mac0 < 0) {
        if (!hides_picture(cpu))
            cpu->gpr[C->reg_mac0] = 1, refaced++;
    } else if (d < 0 && mac0 >= 0)
        cpu->gpr[C->reg_mac0] = (uint32_t)-1, refaced++;
}

/* Give packet slot `slot` (corner c) a projection record unless the GTE's own record reached the word. */
static int ensure_record(struct CPUState* cpu, uint32_t addr, unsigned c, uint32_t* native, uint32_t* added) {
    const uint32_t w = psx_mod_read_word(addr);
    PGXPProjection have;
    if (pgxp_load_projection(addr, w, &have)) {
        (*native)++;
        return 1;
    }
    if (!poly_proj)
        compute_proj(cpu);
    const double h = (uint16_t)cpu->gte_ctrl[26];
    const int ok = psx_mod_pgxp_attach_projection(addr, w, (float)proj[c].x, (float)proj[c].y, (float)proj[c].z,
                                                  (float)(h / 2));
    *added += (uint32_t)ok;
    return ok;
}

/* Packet links: check the projection against the game's own SX (calibrating the widescreen scale) and make sure every
 * corner of a near or clamped polygon carries a record. */
static void link(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_LINK]++;
    if (!enabled || !poly_valid || !poly_near)
        return;
    kept_linked += (uint32_t)poly_kept;
    const uint32_t s3 = cpu->gpr[C->reg_packet];
    const double h = (uint16_t)cpu->gte_ctrl[26], ofx = (int32_t)cpu->gte_ctrl[24] / 65536.0;
    for (unsigned i = 0; i < poly_n; i++) {
        const uint32_t w = psx_mod_read_word(s3 + C->packet_xy[i]);
        const Proj* p = &proj[i];
        if (!saturated(w) && p->z >= h && !p->ir) { /* unclamped corner: check and calibrate */
            const double sx = p->x / p->z, game = lo16(w);
            checked++;
            if (fabs(sx - game) > 2 || fabs(p->y / p->z - hi16(w)) > 2) {
                mismatched++;
                mm_x += fabs(sx - game) > 2;
                mm_last[0] = sx, mm_last[1] = game, mm_last[2] = p->y / p->z, mm_last[3] = hi16(w), mm_last[4] = p->z;
                mm_last[5] = psx_mod_read_word(poly_ptr[i] + C->record_sz) & 0xFFFF;
            }
            const double vxh = (p->x - ofx * p->z) / kx; /* h * vx */
            if (fabs(vxh) > p->z * 64)
                kx += 0.02 * (((game - ofx) * p->z / vxh) - kx);
        }
    }
    for (unsigned i = 0; i < poly_n; i++)
        (void)ensure_record(cpu, s3 + C->packet_xy[i], i, &link_native, &attached);
}

/* A linked quad's halves (optional site): the first register = MAC0(v0, v1, v2), the second = MAC0(v2, v1, v3). One
 * half facing away drops a corner, both empty the packet. */
static void halves(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_HALVES]++;
    if (!enabled || !poly_valid || poly_n != 4)
        return;
    const unsigned ra = C->reg_half[0], rb = C->reg_half[1];
    if (face_on && poly_clamped && poly_proj) {
        const double d0 = det3(&proj[0], &proj[1], &proj[2]), d1 = det3(&proj[2], &proj[1], &proj[3]);
        if (d0 != 0)
            cpu->gpr[ra] = d0 > 0 ? 1u : (uint32_t)-1;
        if (d1 != 0)
            cpu->gpr[rb] = d1 > 0 ? 1u : (uint32_t)-1;
        halved++;
    }
    const int a = (int32_t)cpu->gpr[ra] >= 0, b = (int32_t)cpu->gpr[rb] >= 0;
    if (!b) /* second half away: triangle v0 v1 v2 (or nothing) */
        poly_slots = 3;
    else if (!a) { /* first half away: v2 v1 v3 moved down into slots 0..2 */
        poly_slots = 3;
        poly_order[0] = 2, poly_order[1] = 1, poly_order[2] = 3;
    }
}

/* The size test's call: a polygon that passes is not drawn from this packet but subdivided later from it. Every
 * corner of the source needs a record, near or not: pieces the GPU's size limit rejects are drawn from their
 * projections, and a piece without one leaves a hole. */
static void size_test(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_SIZE]++;
    if (!enabled || !poly_valid)
        return;
    const uint32_t pkt = cpu->gpr[C->reg_packet] - (cpu->gpr[C->reg_tri_after] ? C->source_back[0] : C->source_back[1]);
    if (C->sub_source)
        C->sub_source(pkt, poly_slots, poly_order); /* Smooth Motion: the source polygon of the pieces */
    for (unsigned i = 0; i < poly_slots; i++)
        (void)ensure_record(cpu, pkt + C->packet_xy[i], poly_order[i], &queued_native, &queued_attached);
}

/* The size test's result branches: zero keeps the linked packet; otherwise it is queued for subdivision, which
 * empties it and builds the pieces from the clamped midpoints. Keep a polygon with a corner nearer than H/2 whole:
 * the GPU draws it from the records and clips it at the camera plane. */
static void no_split(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_NOSPLIT]++;
    if (!enabled || !whole_on || !poly_valid || !cpu->gpr[C->reg_split])
        return;
    if (poly_near == 2)
        cpu->gpr[C->reg_split] = 0, unsplit++;
    /* Every other polygon the size test passes is kept whole too when the GPU corrects texture perspective: the
     * pieces' screen-midpoint corners bent and broke near walls and floors at every piece edge, and the bends moved
     * with the camera. The cutters run no GTE command, so a whole polygon loses no shading. size_test attached a
     * record to every corner, so one past the GPU's size limit is drawn from its projection. A polygon with a clamped
     * corner is kept whole too (whole_clamped). */
    else if (whole_all && (!poly_clamped || whole_clamped) && gte_geometry_correction_enabled())
        cpu->gpr[C->reg_split] = 0, unsplit_all++, unsplit_clamped += (uint32_t)poly_clamped;
}

/* Object renderer, after a triangle's three SXY stores; V0-V2 still in GTE data 0-5. */
static void object_tri(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    fire[F_OBJ]++;
    if (!enabled)
        return;
    const uint32_t s3 = cpu->gpr[C->reg_packet];
    uint32_t w[3];
    int sat = 0;
    for (unsigned i = 0; i < 3; i++)
        sat |= saturated(w[i] = psx_mod_read_word(s3 + C->packet_xy[i]));
    if (!sat)
        return;
    const uint32_t* d = cpu->gte_data;
    const double h = (uint16_t)cpu->gte_ctrl[26];
    for (unsigned i = 0; i < 3; i++) {
        PGXPProjection have;
        if (pgxp_load_projection(s3 + C->packet_xy[i], w[i], &have)) {
            obj_native++;
            continue;
        }
        const Proj p = project_v(cpu, lo16(d[2 * i]), hi16(d[2 * i]), lo16(d[2 * i + 1]));
        attached_obj += (uint32_t)psx_mod_pgxp_attach_projection(s3 + C->packet_xy[i], w[i], (float)p.x, (float)p.y,
                                                                 (float)p.z, (float)(h / 2));
    }
}

/* Subdivision (quad and triangle subdividers, recursive): splits a near textured polygon (the source packet, emptied)
 * into sub-quads whose corners are the source corners, edge midpoints and the centre, built from the clamped SX/SY, so
 * they carry no projection. At each sub-quad link place every new corner on the source by its texture coordinates
 * (the game halves those the same way) and attach the weighted mix of the source records: homogeneous coordinates are
 * linear in 3D. Every sub-quad gets records, clamped or not: a big one is subdivided again with itself as the source,
 * and one the GPU's size limit would reject is drawn from its projection, which needs a record on every corner, or a
 * hole opens beside the camera.
 * With geometry correction on, a new corner in front of the camera is also placed where perspective puts it
 * (psx_mod_pgxp_place_vertex), within place_max pixels of the game's screen midpoint: straight lines in a texture
 * then stay straight across the pieces. */
static uint32_t sub_attached, sub_skipped, sub_nosrc, sub_unrec, sub_placed, sub_far;
/* The last sub-quad link handled, and which of its corners were placed: a Smooth Motion scene hook at the same store
 * asks, whichever of the two plugins runs first (sf_near_clip_corner_placed). Forgotten at every vblank, so a later
 * frame that rebuilds the same sub-quad in the same packet slot is handled again. */
static struct { uint32_t s3, a0, w[4]; uint8_t placed[4]; int valid; } s_last;
static int place_on = 1;   /* mod_cmd p0 / p1 */
static int partial_on = 1; /* mod_cmd r0 / r1: records from a partly recorded source */
static int place_max = 8;  /* packet px; mod_cmd m<px> */
static int32_t gpu_x11(uint32_t w) { return (int32_t)(w << 21) >> 21; }
static int32_t gpu_y11(uint32_t w) { return (int32_t)(w << 5) >> 21; }
static int gpu_saturated(uint32_t w) { /* a packet word (y at bit 16) */
    const int32_t x = gpu_x11(w), y = gpu_y11(w);
    return x == -1024 || x == 1023 || y == -1024 || y == 1023;
}
static void sub_quad(struct CPUState* cpu, uint32_t pc) {
    const uint32_t* uv = C->packet_uv;
    const uint32_t* xy = C->packet_xy;
    const uint32_t a0 = cpu->gpr[C->reg_sub_src], s3 = cpu->gpr[C->reg_packet];
    uint32_t words[4];
    for (unsigned i = 0; i < 4; i++)
        words[i] = psx_mod_read_word(s3 + xy[i]);
    if (s_last.valid && s_last.s3 == s3 && s_last.a0 == a0 && !memcmp(s_last.w, words, sizeof words))
        return; /* already handled at this store */
    s_last.valid = 1, s_last.s3 = s3, s_last.a0 = a0;
    memcpy(s_last.w, words, sizeof words);
    memset(s_last.placed, 0, sizeof s_last.placed);
    fire[pc >= C->tri_subdivider ? F_SUBT : F_SUBQ]++;
    if (!enabled || !subrec_on)
        return;
    const int quad = (psx_mod_read_word(a0 + C->packet_code) >> 24 & 8) != 0;
    /* A source corner without a record gives none to the new corners built from it; those built from the others
     * still get theirs (returning for the whole piece left a dark crack along a near helicopter rotor blade). */
    PGXPProjection src[4];
    double su[4], sv[4], dx[4], dy[4];
    int drawn[4]; /* where the GPU draws the source corner, in front of the camera */
    int has[4], nhas = 0;
    float nz = 0;
    const int place = place_on && gte_geometry_correction_enabled();
    for (unsigned i = 0; i < 4; i++) {
        const unsigned k = (i == 3 && !quad) ? 0 : i; /* a triangle has no 4th corner (weight 0) */
        const uint32_t w = psx_mod_read_word(a0 + xy[k]);
        has[i] = pgxp_load_projection(a0 + xy[k], w, &src[i]);
        if (!has[i])
            memset(&src[i], 0, sizeof src[i]);
        else if (!nhas++)
            nz = src[i].near_z;
        const uint16_t t = psx_mod_read_half(a0 + uv[k]);
        su[i] = t & 0xff, sv[i] = t >> 8;
        int32_t x16 = gpu_x11(w) * 65536, y16 = gpu_y11(w) * 65536;
        drawn[i] = place && has[i] && !gpu_saturated(w) && src[i].z >= src[i].near_z;
        if (drawn[i])
            (void)pgxp_peek_precise_vertex(a0 + xy[k], w, gpu_x11(w), gpu_y11(w), &x16, &y16);
        dx[i] = x16, dy[i] = y16;
    }
    if (nhas < (quad ? 4 : 3)) {
        sub_nosrc++;
        if (!partial_on)
            nhas = 0;
    }
    if (!nhas)
        return;
    for (unsigned i = 0; i < 4; i++) {
        const uint16_t t = psx_mod_read_half(s3 + uv[i]);
        const double u = t & 0xff, v = t >> 8;
        /* Candidate positions as weights on the source corners: the 3x3 lattice for a quad; corners, edge midpoints
         * and centre for a triangle. */
        static const double qw[9][4] = {{1, 0, 0, 0},   {.5, .5, 0, 0}, {0, 1, 0, 0},  {.5, 0, .5, 0},     {.25, .25, .25, .25},
                                        {0, .5, 0, .5}, {0, 0, 1, 0},   {0, 0, .5, .5}, {0, 0, 0, 1}};
        static const double tw[8][4] = {{1, 0, 0, 0},   {0, 1, 0, 0},   {0, 0, 1, 0},          {.5, .5, 0, 0},
                                        {0, .5, .5, 0}, {.5, 0, .5, 0}, {1 / 3., 1 / 3., 1 / 3., 0}, {.5, .25, .25, 0}};
        const double(*cw)[4] = quad ? qw : tw;
        const int nc = quad ? 9 : 8;
        double best = 1e9, second = 1e9;
        int bi = 0;
        for (int c = 0; c < nc; c++) {
            const double eu = cw[c][0] * su[0] + cw[c][1] * su[1] + cw[c][2] * su[2] + cw[c][3] * su[3];
            const double ev = cw[c][0] * sv[0] + cw[c][1] * sv[1] + cw[c][2] * sv[2] + cw[c][3] * sv[3];
            const double d = fabs(eu - u) + fabs(ev - v);
            if (d < best)
                second = best, best = d, bi = c;
            else if (d < second)
                second = d;
        }
        if (best > 2 || second < best + 1) { /* degenerate texture mapping: cannot place it */
            sub_skipped++;
            continue;
        }
        const double* w = cw[bi];
        int recorded = 1;
        for (unsigned j = 0; j < 4; j++)
            recorded &= w[j] <= 0 || has[j];
        if (!recorded) {
            sub_unrec++;
            continue;
        }
        double x = 0, y = 0, z = 0, px = 0, py = 0, wz = 0;
        int front = 1;
        for (unsigned j = 0; j < 4; j++) {
            x += w[j] * src[j].x, y += w[j] * src[j].y, z += w[j] * src[j].z;
            if (w[j] > 0) {
                front &= drawn[j];
                px += w[j] * src[j].z * dx[j], py += w[j] * src[j].z * dy[j], wz += w[j] * src[j].z;
            }
        }
        const uint32_t word = words[i];
        /* Only near the game's own corner: next to the camera the two part by hundreds of pixels, and the game keeps
         * or drops each piece by its own corners (holes beside the camera otherwise). */
        if (place && front && wz > 0) {
            const int32_t x16 = (int32_t)lround(px / wz), y16 = (int32_t)lround(py / wz);
            const int32_t lim = place_max * 65536;
            if (labs((long)x16 - (long)gpu_x11(word) * 65536) <= lim && labs((long)y16 - (long)gpu_y11(word) * 65536) <= lim) {
                psx_mod_pgxp_place_vertex(s3 + xy[i], word, x16, y16, (float)z);
                s_last.placed[i] = 1;
                sub_placed++;
            } else
                sub_far++;
        }
        sub_attached += (uint32_t)psx_mod_pgxp_attach_projection(s3 + xy[i], word, (float)x, (float)y, (float)z, nz);
    }
}

/* Test runs: "b<N>" pauses the host at this package's N-th vblank (debug server host_pause on=0 resumes), so on/off
 * captures land on the same guest frame; the debug server's own pause lands a few frames late. Inert otherwise. */
extern int psx_host_pause_push(const char* reason);
static uint64_t vbl, brk;
int sf_near_clip_corner_placed(struct CPUState* cpu, uint32_t pc, int i) {
    sub_quad(cpu, pc);
    return i >= 0 && i < 4 && s_last.placed[i];
}

static void vblank(void) {
    vbl++;
    s_last.valid = 0;
    if (brk && vbl >= brk) {
        brk = 0;
        (void)psx_host_pause_push(s_pause_reason);
    }
}
static int command(const char* args, char* reply, int cap) {
    if (args && args[0] == 'b')
        brk = (uint64_t)strtoull(args + 1, NULL, 10);
    if (args && (args[0] == '0' || args[0] == '1')) {
        enabled = args[0] == '1';
        psx_mod_set_near_clip(enabled);
    }
    if (args && args[0] == 'z') {
        memset(fire, 0, sizeof fire);
        mm_x = ir_clamped = 0;
        near_polys = kept = kept_linked = behind = dropped_far = bgez = refaced = halved = unsplit = 0;
        link_native = attached = queued_native = queued_attached = obj_native = attached_obj = checked = mismatched = 0;
        sub_attached = sub_skipped = sub_nosrc = sub_unrec = sub_placed = sub_far = 0;
    }
    if (args && args[0] == 'k' && (args[1] == '0' || args[1] == '1'))
        keep_on = args[1] == '1';
    if (args && args[0] == 'f' && (args[1] == '0' || args[1] == '1'))
        face_on = args[1] == '1';
    if (args && args[0] == 'q' && (args[1] == '0' || args[1] == '1'))
        subrec_on = args[1] == '1';
    if (args && args[0] == 'n' && (args[1] == '0' || args[1] == '1'))
        whole_on = args[1] == '1';
    if (args && args[0] == 'w' && (args[1] == '0' || args[1] == '1'))
        whole_all = args[1] == '1';
    if (args && args[0] == 'c' && (args[1] == '0' || args[1] == '1'))
        whole_clamped = args[1] == '1';
    if (args && args[0] == 'p' && (args[1] == '0' || args[1] == '1'))
        place_on = args[1] == '1';
    if (args && args[0] == 'r' && (args[1] == '0' || args[1] == '1'))
        partial_on = args[1] == '1';
    if (args && args[0] == 'm' && args[1] >= '0' && args[1] <= '9')
        place_max = atoi(args + 1);
    /* The quad-half counters are reported only by a game that has the quad-half test. */
    char hv[32] = "", hd[32] = "";
    if (C->halves.address) {
        snprintf(hv, sizeof hv, "\"halves\":%u,", fire[F_HALVES]);
        snprintf(hd, sizeof hd, "\"halved\":%u,", halved);
    }
    return snprintf(reply, (size_t)cap,
                    "{\"enabled\":%d,\"near_clip\":%d,\"fire\":{\"poly\":%u,\"facing\":%u,\"link\":%u,%s"
                    "\"size\":%u,\"nosplit\":%u,\"subq\":%u,\"subt\":%u,\"obj\":%u},\"near\":%u,\"kept\":%u,\"kept_linked\":%u,\"behind\":%u,"
                    "\"dropped_far\":%u,\"bgez\":%u,\"refaced\":%u,%s\"unsplit\":%u,\"unsplit_all\":%u,\"unsplit_clamped\":%u,\"whole_all\":%d,\"whole_clamped\":%d,\"link_native\":%u,"
                    "\"attached\":%u,\"queued_native\":%u,\"queued\":%u,\"obj_native\":%u,\"obj\":%u,\"checked\":%u,"
                    "\"mismatched\":%u,\"kx\":%.4f,\"sub\":%u,\"placed\":%u,\"far\":%u,\"subskip\":%u,\"nosrc\":%u,"
                    "\"unrec\":%u,\"place\":%d,\"partial\":%d,\"max\":%d,\"h\":%u,\"vbl\":%llu,\"keep\":%d,\"face\":%d,\"whole\":%d,\"mm_x\":%u,\"ir_clamped\":%u,\"mm_last\":[%.1f,%.1f,%.1f,%.1f,%.1f,%.0f]}",
                    enabled, psx_mod_near_clip_enabled(), fire[F_POLY], fire[F_FACING], fire[F_LINK], hv,
                    fire[F_SIZE], fire[F_NOSPLIT], fire[F_SUBQ], fire[F_SUBT], fire[F_OBJ], near_polys, kept, kept_linked, behind,
                    dropped_far, bgez, refaced, hd, unsplit, unsplit_all, unsplit_clamped, whole_all, whole_clamped, link_native, attached, queued_native, queued_attached,
                    obj_native, attached_obj, checked, mismatched, kx, sub_attached, sub_placed, sub_far, sub_skipped,
                    sub_nosrc, sub_unrec, place_on, partial_on, place_max, last_h, (unsigned long long)vbl, keep_on, face_on, whole_on, mm_x, ir_clamped, mm_last[0], mm_last[1], mm_last[2], mm_last[3], mm_last[4], mm_last[5]);
}
static const char* env(const char* name) { return name ? getenv(name) : NULL; }
static void activate(void) {
    const char* e = env(C->env_near_clip);
    enabled = !e || e[0] != '0';
    psx_mod_set_near_clip(enabled);
    const char* w = env(C->env_whole); /* A/B: 0 = split polygons with no corner near the camera */
    whole_all = !w || w[0] != '0';
    const char* wc = env(C->env_whole_clamped); /* A/B: 0 = split polygons with a clamped corner */
    whole_clamped = !wc || wc[0] != '0';
    const char* p = env(C->env_place); /* A/B: 0 = the game's screen-space corners */
    place_on = !p || p[0] != '0';
    const char* r = env(C->env_partial); /* A/B: 0 = no records from a partly recorded source */
    partial_on = !r || r[0] != '0';
    const char* m = env(C->env_place_max);
    if (m && m[0] >= '0' && m[0] <= '9')
        place_max = atoi(m);
    const char* dbg = env(C->env_debug); /* test runs: space-separated k0/f0/n0/p0/r0 */
    char tmp[8];
    for (const char* q = dbg; q && *q;) {
        while (*q == ' ')
            q++;
        size_t n = strcspn(q, " ");
        if (n && n < sizeof tmp && q[0] != '0' && q[0] != '1' && q[0] != 'b' && q[0] != 'z') {
            char r2[8];
            memcpy(tmp, q, n), tmp[n] = 0;
            (void)command(tmp, r2, 0);
        }
        q += n;
    }
    fprintf(stdout, "%s: near wall drawing %s (%s)\n", C->tag, enabled ? "on" : "off", C->package);
    fflush(stdout);
}

static void reg(const sf_near_clip_site* s, PSXModFunctionEntryCallback fn) {
    if (s->address)
        (void)psx_mod_register_instruction_plugin(C->id, s->address, s->word, fn);
}
void sf_near_clip_register(const sf_near_clip_config* cfg) {
    C = cfg;
    snprintf(s_pause_reason, sizeof s_pause_reason, "%s break", cfg->command);
    (void)psx_mod_register_activation_plugin(cfg->id, activate);
    (void)psx_mod_register_vblank_plugin(cfg->id, vblank);
    reg(&cfg->polygon, polygon);
    reg(&cfg->facing, facing);
    for (unsigned i = 0; i < sizeof cfg->links / sizeof cfg->links[0]; i++)
        reg(&cfg->links[i], link);
    reg(&cfg->halves, halves);
    reg(&cfg->size_test, size_test);
    for (unsigned i = 0; i < sizeof cfg->no_split / sizeof cfg->no_split[0]; i++)
        reg(&cfg->no_split[i], no_split);
    reg(&cfg->object_tri, object_tri);
    for (unsigned i = 0; i < sizeof cfg->subs / sizeof cfg->subs[0]; i++)
        reg(&cfg->subs[i], sub_quad);
    (void)psx_mod_register_command(cfg->command, command);
}
