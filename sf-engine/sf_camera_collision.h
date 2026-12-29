/* Camera wall-collision functions shared by the Syphon Filter ports. Included by src/sfN_camera_collision.c, not
 * compiled on its own.
 *
 * Include it once the port's file has everything below. Used here, from the port:
 *   SF_CAMERA_STEADY_ENV   the name of the port's test variable for the Steady option, for example
 *                          "SFN_STEADY_CAMERA".
 *   steady                 static int: the Steady option, set here by read_steady and option_changed.
 *   SF_CAMERA_MOVE_OBJECT  defined by a port whose object renderer has its instance in s4 and whose world renderer
 *                          runs with the camera's own matrix: it gets object_begin and object_face. A port without
 *                          it brings its own. With it, the port also declares:
 *     enabled              static int: the module is on.
 *     cam_valid            static int: cam_r, cam_t and cam_n2 hold a matrix.
 *     cam_r[9], cam_t[3]   static double: the camera's matrix (rows scaled by the projection) and translation, saved
 *                          from the world renderer.
 *     cam_n2[3]            static double: the squared length of each row of cam_r.
 * STEP is the same in every port and is set here. The clearance is the port's own: clear_limit_at takes it as margin.
 * Hook addresses, the face gathering and the easing stay in the port. */
#ifndef SF_CAMERA_COLLISION_H
#define SF_CAMERA_COLLISION_H

#include "cpu_state.h"
#include "mod_plugins.h"
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifndef SF_CAMERA_STEADY_ENV
#error "SF_CAMERA_STEADY_ENV must name the port's steady-camera test variable"
#endif

typedef struct {
    double x, y, z;
} Vec;

static Vec add(Vec a, Vec b) { return (Vec){a.x + b.x, a.y + b.y, a.z + b.z}; }
static Vec sub(Vec a, Vec b) { return (Vec){a.x - b.x, a.y - b.y, a.z - b.z}; }
static Vec scale(Vec a, double s) { return (Vec){a.x * s, a.y * s, a.z * s}; }
static double dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static Vec cross(Vec a, Vec b) {
    return (Vec){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static int ram(uint32_t p, uint32_t size) {
    return !(p & 3) && p >= 0x80000000u && p <= 0x80200000u - size;
}
static Vec read_pos(uint32_t p) {
    return (Vec){(int32_t)psx_mod_read_word(p), (int32_t)psx_mod_read_word(p + 4),
                 (int32_t)psx_mod_read_word(p + 8)};
}

/* Squared distance from a point to a finite triangle, including its edges. */
static double edge_dist2(Vec point, Vec a, Vec b) {
    Vec edge = sub(b, a), delta = sub(point, a);
    double len2 = dot(edge, edge);
    if (len2 > 0)
        delta = sub(delta, scale(edge, fmax(0, fmin(1, dot(delta, edge) / len2))));
    return dot(delta, delta);
}
static double face_dist2(Vec p, Vec a, Vec b, Vec c, Vec normal) {
    Vec ap = sub(p, a);
    if (dot(cross(sub(b, a), ap), normal) >= 0 && dot(cross(sub(c, b), sub(p, b)), normal) >= 0 &&
        dot(cross(sub(a, c), sub(p, c)), normal) >= 0) {
        double height = dot(normal, ap);
        return height * height / dot(normal, normal);
    }
    return fmin(edge_dist2(p, a, b), fmin(edge_dist2(p, b, c), edge_dist2(p, c, a)));
}

/* Exact pivot->eye segment against one triangle, either side: the fraction of
 * the segment where it passes through the face, or `limit` if it does not. */
static double crossing(Vec pivot, Vec ray, Vec a, Vec b, Vec c, double limit) {
    Vec e1 = sub(b, a), e2 = sub(c, a), p = cross(ray, e2);
    double det = dot(e1, p);
    if (fabs(det) < 1e-9)
        return limit;
    Vec s = sub(pivot, a);
    double u = dot(s, p) / det;
    if (u < 0 || u > 1)
        return limit;
    Vec q = cross(s, e1);
    double v = dot(ray, q) / det;
    if (v < 0 || u + v > 1)
        return limit;
    double t = dot(e2, q) / det;
    return t >= 0 && t < limit ? t : limit;
}

/* A wall the camera has backed into is often no longer drawn (it is behind or
 * around the camera), so gathered faces are cached for CACHE_AGE updates
 * (3 s), over an area REACH around the camera segment: the wall was drawn
 * while the camera approached it. The port chooses the keys: values that stay
 * the same each time the face is drawn. */
#define ACTOR_FACES 512
#define SCENE_FACES 1024
#define CACHE_SLOTS 4096 /* open addressing; power of two */
#define CACHE_AGE 60
#define OBJECT_AGE 10 /* updates (0.5 s): objects such as doors can move */
#define REACH 512.0
#define STEP 8.0
#define MAX_TESTED 1024

typedef struct {
    Vec vertices[4];
    unsigned count;
} WallFace;

static WallFace faces[ACTOR_FACES + SCENE_FACES];
static unsigned face_count;
static Vec follow_pivot;

typedef struct {
    uint32_t key[3], seen, object;
    WallFace face;
} CacheEntry;
static CacheEntry cache[CACHE_SLOTS];
static uint32_t updates = 1; /* camera update counter; 0 marks an empty slot */
static int box_valid;
static Vec box_lo, box_hi;
static volatile int clear_request;

static int cache_live(const CacheEntry* e) {
    return e->seen && updates - e->seen <= (e->object ? OBJECT_AGE : CACHE_AGE);
}
static void cache_clear(void) { memset(cache, 0, sizeof cache); }
static Vec read_vertex(uint32_t p) {
    return (Vec){(int16_t)psx_mod_read_half(p), (int16_t)psx_mod_read_half(p + 2),
                 (int16_t)psx_mod_read_half(p + 4)};
}
static int16_t lo16(uint32_t w) { return (int16_t)(w & 0xFFFFu); }
static int16_t hi16(uint32_t w) { return (int16_t)(w >> 16); }

static void cache_add(const WallFace* f, uint32_t k0, uint32_t k1, uint32_t k2, uint32_t object) {
    Vec lo = f->vertices[0], hi = lo;
    for (unsigned j = 1; j < f->count; j++) {
        Vec v = f->vertices[j];
        lo = (Vec){fmin(lo.x, v.x), fmin(lo.y, v.y), fmin(lo.z, v.z)};
        hi = (Vec){fmax(hi.x, v.x), fmax(hi.y, v.y), fmax(hi.z, v.z)};
    }
    if (hi.x < box_lo.x || lo.x > box_hi.x || hi.y < box_lo.y || lo.y > box_hi.y ||
        hi.z < box_lo.z || lo.z > box_hi.z)
        return;
    uint32_t h = (k0 * 0x9E3779B1u) ^ (k1 * 0x85EBCA77u) ^ (k2 * 0xC2B2AE3Du);
    for (unsigned probe = 0; probe < 32; probe++) {
        CacheEntry* e = &cache[(h + probe) & (CACHE_SLOTS - 1)];
        int same = e->seen && e->key[0] == k0 && e->key[1] == k1 && e->key[2] == k2;
        if (same || !cache_live(e)) {
            e->key[0] = k0, e->key[1] = k1, e->key[2] = k2;
            e->face = *f; /* refresh: a moving polygon keeps its latest position */
            e->seen = updates;
            e->object = object;
            return;
        }
    }
}

/* How far along pivot->eye (0..1) the camera may go: stop at the first face
 * the segment really crosses, then back off until the camera is margin units
 * from every wall (a wall the player is already closer to is tolerated at 0.9x
 * the player's own distance). */
static double clear_limit_at(Vec pivot, Vec ray, double margin) {
    const double len = sqrt(dot(ray, ray));
    double limit = 1;
    for (unsigned i = 0; i < face_count; ++i) {
        const Vec* v = faces[i].vertices;
        limit = crossing(pivot, ray, v[0], v[1], v[2], limit);
        if (faces[i].count == 4)
            limit = crossing(pivot, ray, v[0], v[2], v[3], limit);
    }
    static struct {
        Vec a, b, c, n;
        double need2;
    } near[MAX_TESTED];
    unsigned near_count = 0;
    const Vec eye = add(pivot, ray);
    const Vec lo = {fmin(pivot.x, eye.x) - margin, fmin(pivot.y, eye.y) - margin,
                    fmin(pivot.z, eye.z) - margin};
    const Vec hi = {fmax(pivot.x, eye.x) + margin, fmax(pivot.y, eye.y) + margin,
                    fmax(pivot.z, eye.z) + margin};
    for (unsigned i = 0; i < face_count; ++i) {
        const Vec* v = faces[i].vertices;
        for (unsigned k = 1; k + 1 < faces[i].count && near_count < MAX_TESTED; k++) {
            Vec a = v[0], b = v[k], c = v[k + 1]; /* (0,1,2), and (0,2,3) for a quad */
            Vec n = cross(sub(b, a), sub(c, a));
            double n2 = dot(n, n);
            if (n2 < 1 || n.y * n.y > 0.8 * n2) /* floors and flat ceilings; slopes count */
                continue;
            if (fmax(a.x, fmax(b.x, c.x)) < lo.x || fmin(a.x, fmin(b.x, c.x)) > hi.x ||
                fmax(a.y, fmax(b.y, c.y)) < lo.y || fmin(a.y, fmin(b.y, c.y)) > hi.y ||
                fmax(a.z, fmax(b.z, c.z)) < lo.z || fmin(a.z, fmin(b.z, c.z)) > hi.z)
                continue;
            near[near_count].a = a, near[near_count].b = b, near[near_count].c = c, near[near_count].n = n;
            near[near_count++].need2 = fmin(margin * margin, 0.81 * face_dist2(pivot, a, b, c, n));
        }
    }
    double t = limit < 1 ? limit - STEP / len : 1;
    for (; t > 0; t -= STEP / len) {
        const Vec at = add(pivot, scale(ray, t));
        unsigned j = 0;
        while (j < near_count &&
               face_dist2(at, near[j].a, near[j].b, near[j].c, near[j].n) >= near[j].need2)
            j++;
        if (j == near_count)
            break;
    }
    return fmax(0, t);
}

#ifdef SF_CAMERA_MOVE_OBJECT
/* The object renderer: each triangle's local vertices are still in GTE data 0-5 and the object's view matrix in the
 * GTE control registers. Objects a character carries are not scenery, so they are left out. */
static int attached_object; /* the object being drawn is carried by a character */
static uint32_t object_faces;
static void object_begin(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    const uint32_t instance = cpu->gpr[20];
    attached_object = ram(instance, 0x1c) && psx_mod_read_word(instance + 0x18) != 0;
}
static void object_face(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    if (!enabled || !box_valid || !cam_valid || attached_object)
        return;
    const uint32_t* c = cpu->gte_ctrl;
    const uint32_t* d = cpu->gte_data;
    double r[9] = {lo16(c[0]), hi16(c[0]), lo16(c[1]), hi16(c[1]), lo16(c[2]), hi16(c[2]),
                   lo16(c[3]), hi16(c[3]), lo16(c[4])};
    WallFace f;
    f.count = 3;
    for (unsigned j = 0; j < 3; j++) {
        const double x = lo16(d[2 * j]), y = hi16(d[2 * j]), z = lo16(d[2 * j + 1]);
        const double view[3] = {(r[0] * x + r[1] * y + r[2] * z) / 4096 + (int32_t)c[5] - cam_t[0],
                                (r[3] * x + r[4] * y + r[5] * z) / 4096 + (int32_t)c[6] - cam_t[1],
                                (r[6] * x + r[7] * y + r[8] * z) / 4096 + (int32_t)c[7] - cam_t[2]};
        /* M = S*Q (rows scaled by the game's projection), so
         * w = sum_i m_i * (view_i - T_i) * 4096 / |m_i|^2. */
        const double k0 = view[0] * 4096 / cam_n2[0], k1 = view[1] * 4096 / cam_n2[1],
                     k2 = view[2] * 4096 / cam_n2[2];
        f.vertices[j] = (Vec){cam_r[0] * k0 + cam_r[3] * k1 + cam_r[6] * k2,
                              cam_r[1] * k0 + cam_r[4] * k1 + cam_r[7] * k2,
                              cam_r[2] * k0 + cam_r[5] * k1 + cam_r[8] * k2};
    }
    /* Skip the followed character's own polygons (they surround the pivot). */
    for (unsigned j = 0; j < 3; j++) {
        Vec dv = sub(f.vertices[j], follow_pivot);
        if (dot(dv, dv) < 160.0 * 160.0)
            return;
    }
    uint32_t key[3];
    for (unsigned j = 0; j < 3; j++)
        key[j] = (uint32_t)((int32_t)lround(f.vertices[j].x) >> 2) * 73856093u ^
                 (uint32_t)((int32_t)lround(f.vertices[j].y) >> 2) * 19349663u ^
                 (uint32_t)((int32_t)lround(f.vertices[j].z) >> 2) * 83492791u;
    object_faces++;
    cache_add(&f, key[0], key[1], key[2], 1);
}
#endif

static void read_steady(void) {
    /* the test variable (1 / 0) overrides the launcher for a test run */
    steady = psx_mod_option_bool(psx_mod_option_is("camera", "steady"), SF_CAMERA_STEADY_ENV);
}
static int option_changed(const char* option_id, const char* value) {
    (void)option_id;
    (void)value;
    read_steady();
    return 1;
}

#endif
