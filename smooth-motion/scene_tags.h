/* Smooth Motion scene core, part 1 of 3: source tags. The part of a port's Smooth Motion scene file that is the same
 * in every game, included by that file (not compiled on its own): static functions and the state they share, so the
 * compiler inlines them into the per-triangle code as before.
 *
 * What differs per game stays in the port's scene file, defined before the include:
 *   P3      typedef struct { float x, y, z; } P3;  a homogeneous projection (x/z, y/z in screen pixels)
 *   SrcV    a transformed source vertex. Used here: tok, p, nz, grp, sz, derived; a game adds its own members.
 *   SCENE_TAG_CALL(v)  notes in SrcV v which renderer call made it, for a game that draws two views of one scene in a
 *           frame and keeps them apart by the call; ((void)0) in a game that does not.
 *   SCENE_FORGET_CALL(v)  clears that note in SrcV v, whose packet an older frame built, or ((void)0) likewise.
 *   SCENE_BIND_SLOT(addr)  where the search for packet address addr starts in s_bind (BIND_SIZE entries):
 *           hash_addr(addr, BIND_SIZE), or a hash of the port's own that keeps a packet's words together.
 * Hooks, addresses, options and the names of test variables are the port's too.
 * scene_frame.h (part 2) follows the port's frame record. */
#ifndef SMOOTH_MOTION_SCENE_TAGS_H
#define SMOOTH_MOTION_SCENE_TAGS_H

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "cpu_state.h"
#include "mod_memory.h"
#include "pgxp.h"

/* Decided by the port at activation: the launcher's Frame rate option, or the port's test variable. */
static int s_on;
static int on(void) { return s_on; }
static int s_filter; /* the native renderer's texture filter, read per in-between (render_pair); see tri_filter */

static uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    h ^= h >> 31;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 29;
    return h;
}
/* The projection's focal lengths in pixels for x and y. A game can scale its matrices' first two rows against the
 * third (H is then far from the screen's focal length): f = H |row| / |row 3| undoes that, so (x/f, y/f, z) is the
 * true view space, where a turning part keeps its shape (Spin). */
static void gte_focal(const struct CPUState* cpu, float f[2]) {
    const uint32_t* c = cpu->gte_ctrl;
    const double r[9] = {(int16_t)c[0], (int16_t)(c[0] >> 16), (int16_t)c[1], (int16_t)(c[1] >> 16), (int16_t)c[2],
                         (int16_t)(c[2] >> 16), (int16_t)c[3], (int16_t)(c[3] >> 16), (int16_t)c[4]};
    const double n2 = sqrt(r[6] * r[6] + r[7] * r[7] + r[8] * r[8]), h = (double)(c[26] & 0xFFFFu);
    f[0] = f[1] = 0;
    if (n2 < 1) return;
    f[0] = (float)(h * sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]) / n2);
    f[1] = (float)(h * sqrt(r[3] * r[3] + r[4] * r[4] + r[5] * r[5]) / n2);
}
static struct { uint64_t sources, no_projection, bound, bind_full, cache_miss; } s_tag;

/* Transformed vertices by the address of the game's vertex cache entry (s_cache), and packet corners by the address of
 * their packet word (s_bind). */
#define CACHE_SIZE 8192u
typedef struct { uint32_t addr, gen; SrcV v; } CacheEnt;
typedef struct { uint32_t addr, gen, word; SrcV v; } BindEnt;
static CacheEnt s_cache[CACHE_SIZE];
#define BIND_SIZE 65536u
static BindEnt s_bind[BIND_SIZE];
static uint32_t s_gen = 1; /* bumped every frame: forgets the previous frame's entries */

static uint32_t hash_addr(uint32_t addr, uint32_t size) { return ((addr >> 2) * 2654435761u) & (size - 1); }
static void cache_put(uint32_t addr, const SrcV* v) {
    uint32_t h = hash_addr(addr, CACHE_SIZE);
    for (uint32_t n = 0; n < CACHE_SIZE; n++, h = (h + 1) & (CACHE_SIZE - 1)) {
        CacheEnt* e = &s_cache[h];
        if (e->gen != s_gen || e->addr == addr) { e->gen = s_gen; e->addr = addr; e->v = *v; return; }
    }
}
static int cache_get(uint32_t addr, SrcV* out) {
    uint32_t h = hash_addr(addr, CACHE_SIZE);
    for (uint32_t n = 0; n < CACHE_SIZE; n++, h = (h + 1) & (CACHE_SIZE - 1)) {
        const CacheEnt* e = &s_cache[h];
        if (e->gen != s_gen) break;
        if (e->addr == addr) { *out = e->v; return out->tok != 0; }
    }
    s_tag.cache_miss++;
    memset(out, 0, sizeof *out);
    return 0;
}
/* A binding stays readable for BIND_AGES frames: a game can send a packet again in later frames without rebuilding it
 * (a character's trail of older silhouettes). Each age is its own instance, its tag mixed with the age, so a layer
 * moves from the older frame's layer of the same age. */
#define BIND_AGES 4u
static uint64_t aged_tok(uint64_t tok, uint32_t age) { return mix(tok, 0xA6E0u + age) | 1u; }
static int bind_live(const BindEnt* e) { return e->gen && (uint32_t)(s_gen - e->gen) < BIND_AGES; }
/* Binds the packet word at addr, now or about to be word, to a transformed vertex. */
static void bind_put(uint32_t addr, uint32_t word, const SrcV* v) { /* v->tok is set */
    uint32_t h = SCENE_BIND_SLOT(addr);
    for (uint32_t n = 0; n < 64; n++, h = (h + 1) & (BIND_SIZE - 1)) {
        BindEnt* e = &s_bind[h];
        if (!bind_live(e) || e->addr == addr) {
            e->gen = s_gen; e->addr = addr; e->word = word; e->v = *v;
            s_tag.bound++;
            return;
        }
    }
    s_tag.bind_full++;
}
static void bind(uint32_t addr, const SrcV* v) {
    if (!v->tok) return;
    bind_put(addr, psx_mod_read_word(addr), v);
}
/* The vertex bound to the packet word at addr, while the word is still the one it was bound to. */
static int bound(uint32_t addr, uint32_t word, SrcV* out) {
    uint32_t h = SCENE_BIND_SLOT(addr);
    for (uint32_t n = 0; n < 64; n++, h = (h + 1) & (BIND_SIZE - 1)) {
        const BindEnt* e = &s_bind[h];
        if (!bind_live(e)) return 0;
        if (e->addr == addr) {
            if (e->word != word) return 0; /* rewritten since (e.g. near-plane clipping) */
            *out = e->v;
            if (e->gen != s_gen) {
                out->tok = aged_tok(out->tok, s_gen - e->gen);
                SCENE_FORGET_CALL(*out);
            }
            return 1;
        }
    }
    return 0;
}
/* SrcV.sprite: a corner of an effect sprite, in the first / last game frame of its particle's life. */
#define SPR_CORNER 1u
#define SPR_FIRST 2u
#define SPR_LAST 4u
static uint64_t vkey(const struct CPUState* cpu, uint64_t base, uint32_t k) {
    return mix(mix(base, cpu->gte_data[2 * k]), cpu->gte_data[2 * k + 1] & 0xFFFFu);
}
/* The vertices of a trail's characters, kept per frame for BIND_AGES frames: a layer is a silhouette of an older frame,
 * so the vertices that frame transformed but did not draw are staged again under the layer's tags. A spinning
 * character's layer that turns a face toward the camera then has the older position of a corner the older layer culled;
 * without it the corner followed the camera's motion field and the silhouette grew spikes in between. */
#define TRAIL_CAP 8192u
typedef struct { uint32_t gen, n; SrcV v[TRAIL_CAP]; } Trail;
static Trail s_trail[BIND_AGES];
static void trail_stage(const SrcV* v) {
    if (!v->tok) return;
    Trail* t = &s_trail[s_gen % BIND_AGES];
    if (t->gen != s_gen) { t->gen = s_gen; t->n = 0; }
    if (t->n < TRAIL_CAP) t->v[t->n++] = *v;
}

/* Every vertex the renderers transform this frame, drawn or not (back-face culled, clipped, off screen): sealed
 * into the frame's map after the drawn ones, so a vertex the next frame draws has an older position even when the
 * older frame did not draw it (a turning character's silhouette, a wall coming round the camera). */
#define STAGE_CAP 32768u
static SrcV s_stage[STAGE_CAP];
static uint32_t s_nstage;
static SrcV gte_vertex(const struct CPUState* cpu, uint32_t k, uint64_t tok) {
    SrcV s;
    memset(&s, 0, sizeof s);
    PGXPProjection p;
    s_tag.sources++;
    /* Behind the camera too (signed z): the in-between clips at the near plane after interpolating. */
    if (pgxp_get_gte_projection(k, cpu->gte_data[12 + k], &p) && fabsf(p.z) > 0.01f) {
        s.tok = tok ? tok : 1;
        SCENE_TAG_CALL(s);
        s.p.x = p.x; s.p.y = p.y; s.p.z = p.z;
        s.nz = p.near_z;
        s.sz = (uint16_t)cpu->gte_data[17 + k];
        if (s_nstage < STAGE_CAP) s_stage[s_nstage++] = s;
    } else s_tag.no_projection++;
    return s;
}

/* Subdivided near polygons: the source polygon of the sub-packets being linked (s_sub), and the packet offsets of a
 * Gouraud-textured polygon's positions and texture coordinates. */
#define DERIV_CAP 8192u
typedef struct { int ok, quad; SrcV v[4]; float u[4], v_[4]; } SubCtx;
static SubCtx s_sub;
static const uint32_t k_xy[4] = {8, 0x14, 0x20, 0x2C}, k_uv[4] = {0xC, 0x18, 0x24, 0x30};

/* Original packets for Smooth Motion's near spinning groups. The emitted packets can lose every projected
 * corner, so track their source independently of the vertex tags. The DMA walker sees the same addresses
 * as the CPU hooks, in the cached RAM alias. */
#define SUB_SOURCE_CAP 2048u
#define SUB_PACKET_CAP 16384u
typedef struct {
    P3 p[4];
    float nz;
    uint32_t grp, rgb[4];
    uint16_t uv[4], tpage, clut, sz[4];
    uint8_t n, cmd;
} SubSource;
typedef struct { uint32_t addr, gen; uint16_t source; } SubPacket;
static SubSource s_sub_sources[SUB_SOURCE_CAP];
static SubPacket s_sub_packets[SUB_PACKET_CAP];
static uint16_t s_nsub_sources;
static uint32_t s_sub_gen = 1;

static SubPacket* sub_packet(uint32_t addr, int add) {
    addr &= 0x1FFFFCu;
    uint32_t h = hash_addr(addr, SUB_PACKET_CAP);
    for (unsigned n = 0; n < 32; n++, h = (h + 1) & (SUB_PACKET_CAP - 1)) {
        SubPacket* p = &s_sub_packets[h];
        if (p->gen == s_sub_gen && p->addr == addr) return p;
        if (p->gen != s_sub_gen) {
            if (!add) return NULL;
            *p = (SubPacket){.addr = addr, .gen = s_sub_gen};
            return p;
        }
    }
    return NULL;
}

static uint16_t sub_source(uint32_t packet, uint32_t cmd, const SrcV v[4], int n) {
    SubPacket* entry = sub_packet(packet, 1);
    if (!entry || entry->source) return entry ? entry->source : UINT16_MAX;
    if (s_nsub_sources >= SUB_SOURCE_CAP) return entry->source = UINT16_MAX;
    SubSource* source = &s_sub_sources[s_nsub_sources++];
    *source = (SubSource){.cmd = (uint8_t)cmd};
    entry->source = s_nsub_sources;
    for (int k = 0; k < n; k++)
        if (v[k].grp) { source->grp = v[k].grp; break; }
    /* This layout is the game's Gouraud-textured triangle/quad. Other packets keep the hold. */
    if (!source->grp || (cmd & 0xF4u) != 0x34u) return entry->source;
    for (int k = 0; k < n; k++) {
        if (!v[k].tok || v[k].derived || v[k].grp != source->grp) return entry->source;
        source->p[k] = v[k].p;
        source->sz[k] = v[k].sz;
        source->rgb[k] = psx_mod_read_word(packet + k_xy[k] - 4) & 0xFFFFFFu;
        source->uv[k] = psx_mod_read_half(packet + k_uv[k]);
        source->nz = fmaxf(source->nz, v[k].nz);
    }
    source->n = (uint8_t)n;
    source->tpage = psx_mod_read_half(packet + k_uv[1] + 2);
    source->clut = psx_mod_read_half(packet + k_uv[0] + 2);
    return entry->source;
}

static int sat_word(uint32_t w) {
    const int32_t x = (int32_t)(w << 21) >> 21, y = (int32_t)(w << 5) >> 21;
    return x == -1024 || x == 1023 || y == -1024 || y == 1023;
}
/* Weights of a sub-quad corner on the source corners, from its texture coordinates: the 2^d lattice (d = 1..3)
 * for a quad (corners 0 1 / 2 3), corners, edge midpoints and centre for a triangle. 0 if not unique. */
static int sub_weights(float u, float v, float w[4]) {
    const SubCtx* c = &s_sub;
    if (c->quad) {
        for (int d = 1; d <= 3; d++) {
            const int n = 1 << d;
            float best = 1e9f, second = 1e9f, bw[4] = {0, 0, 0, 0};
            for (int i = 0; i <= n; i++)
                for (int j = 0; j <= n; j++) {
                    const float s = (float)i / n, t = (float)j / n;
                    const float cw[4] = {(1 - s) * (1 - t), s * (1 - t), (1 - s) * t, s * t};
                    const float eu = cw[0] * c->u[0] + cw[1] * c->u[1] + cw[2] * c->u[2] + cw[3] * c->u[3];
                    const float ev = cw[0] * c->v_[0] + cw[1] * c->v_[1] + cw[2] * c->v_[2] + cw[3] * c->v_[3];
                    const float e = fabsf(eu - u) + fabsf(ev - v);
                    if (e < best) { second = best; best = e; memcpy(bw, cw, sizeof bw); }
                    else if (e < second) second = e;
                }
            if (best <= 1.0f + 0.5f * d && second >= best + 1.0f) { memcpy(w, bw, sizeof bw); return 1; }
        }
        return 0;
    }
    static const float tw[7][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {.5f, .5f, 0, 0}, {0, .5f, .5f, 0},
                                   {.5f, 0, .5f, 0}, {1 / 3.f, 1 / 3.f, 1 / 3.f, 0}};
    float best = 1e9f, second = 1e9f;
    int bi = -1;
    for (int i = 0; i < 7; i++) {
        const float eu = tw[i][0] * c->u[0] + tw[i][1] * c->u[1] + tw[i][2] * c->u[2];
        const float ev = tw[i][0] * c->v_[0] + tw[i][1] * c->v_[1] + tw[i][2] * c->v_[2];
        const float e = fabsf(eu - u) + fabsf(ev - v);
        if (e < best) { second = best; best = e; bi = i; }
        else if (e < second) second = e;
    }
    if (bi < 0 || best > 1.5f || second < best + 1.0f) return 0;
    memcpy(w, tw[bi], sizeof tw[bi]);
    return 1;
}

/* The frame record's map from tag to position (the port's Rec holds the arrays; map_find in scene_frame.h). */
#define MAP_BITS 16
#define MAP_SIZE (1u << MAP_BITS)
#define MAP_NO_OFFSET INT16_MIN

#endif /* SMOOTH_MOTION_SCENE_TAGS_H */
