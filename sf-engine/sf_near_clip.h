/* Near clip for the Syphon Filter engine: draw world walls and floors that pass behind the camera.
 *
 * The PS1 has no near clipping. A world vertex behind the camera (or nearer than H/2, where the GTE divide overflows)
 * gets a clamped SX/SY, so the world renderer drops polygons whose corners are all flagged off screen, keeps others
 * with clamped corners (stretched wedges), decides their facing from those clamped corners, and cuts big near polygons
 * into pieces from clamped screen midpoints that do not meet. This module keeps such polygons, decides their facing
 * from the true 3D corners, keeps them whole, and gives every corner's packet word its homogeneous projection, so the
 * runtime near clip (psx_mod_set_near_clip) clips them against the camera plane. Render-only.
 *
 * Shared by the ports of games on this engine whose world renderer stores unpacked SXY records and drops polygons by a
 * flag sum. Every game value (hook addresses and instruction words, registers, record and packet layouts, option and
 * test variable names) comes from the port's table (src/sfN_near_clip.c), which also documents each site. */
#ifndef SF_NEAR_CLIP_H
#define SF_NEAR_CLIP_H

#include <stdint.h>

struct CPUState;

/* One hooked instruction: the plugin runs before it, only while RAM holds `word` at `address`. Address 0: absent. */
typedef struct sf_near_clip_site {
    uint32_t address, word;
} sf_near_clip_site;

typedef struct sf_near_clip_config {
    /* Names. */
    const char* id;           /* mod plugin id, e.g. "sfN.near-clip" */
    const char* tag;          /* stdout prefix, e.g. "sfN" */
    const char* package;      /* stdout package text, e.g. "sfN.enhancement.near-clip 1.0" */
    const char* command;      /* debug server mod_cmd name, e.g. "sfN_near"; host pause reason "<command> break" */
    /* Test-run environment variables (each may be NULL: not read). */
    const char* env_near_clip;     /* 0: off */
    const char* env_whole;         /* 0: split polygons with no corner near the camera, as the game does */
    const char* env_whole_clamped; /* 0: split polygons with a corner clamped past the screen edge */
    const char* env_place;         /* 0: the game's screen-space corners on subdivided pieces */
    const char* env_partial;       /* 0: no records from a partly recorded source */
    const char* env_place_max;     /* <px>: how far a placed corner may move from the game's */
    const char* env_debug;         /* space-separated debug commands (k0 f0 n0 ...) applied at activation */

    /* Hook sites. */
    sf_near_clip_site polygon;     /* flag-sum branch: negative register when every corner is flagged off screen */
    sf_near_clip_site facing;      /* facing branch on NCLIP's MAC0; RAM holding another word counts as "bgez" */
    sf_near_clip_site links[4];    /* triangle / quad packet links */
    sf_near_clip_site halves;      /* optional: the quad-half test after a quad link (absent: corners stay in order) */
    sf_near_clip_site size_test;   /* call of the size test that queues a polygon for subdivision */
    sf_near_clip_site no_split[2]; /* branches on the size test's result (nonzero: subdivide) */
    sf_near_clip_site object_tri;  /* object renderer, after a triangle's three SXY stores (V0..V2 still in GTE data) */
    sf_near_clip_site subs[8];     /* sub-quad links of the quad and triangle subdividers */
    uint32_t tri_subdivider;       /* a sub-quad link at or above this address belongs to the triangle subdivider */

    /* World renderer registers (GPR numbers). */
    uint8_t reg_records;   /* base of the cell's projected vertex records */
    uint8_t reg_sources;   /* base of the cell's vertex sources */
    uint8_t reg_corner[4]; /* record pointers of the polygon's corners (4th: quad only) */
    uint8_t reg_quad;      /* negative for a quad */
    uint8_t reg_flags;     /* the flag sum tested by the polygon branch */
    uint8_t reg_mac0;      /* NCLIP's MAC0 tested by the facing branch */
    uint8_t reg_packet;    /* the packet being linked / the new sub-quad */
    uint8_t reg_half[2];   /* the quad-half test's two MAC0 results */
    uint8_t reg_tri_after; /* at the size test: nonzero after a triangle, 0 after a quad */
    uint8_t reg_split;     /* the size test's result at the no-split branches */
    uint8_t reg_sub_src;   /* the subdivider's source packet */

    /* Layouts (byte offsets). */
    uint32_t record_size;     /* one projected vertex record (SXY word first) */
    uint32_t record_sz;       /* the record's SZ | flag word */
    uint32_t source_size;     /* one vertex source */
    uint32_t source_xyz[3];   /* the source's VX, VY, VZ halfwords */
    uint32_t packet_xy[4];    /* each corner's SXY word in a packet */
    uint32_t packet_uv[4];    /* each corner's texture coordinates in a packet */
    uint32_t packet_code;     /* the packet word whose top byte holds the GPU command (bit 3: quad) */
    uint32_t source_back[2];  /* queued source packet = packet register minus [0] after a triangle, [1] after a quad */

    /* Smooth Motion: receives the source polygon of the pieces of a queued polygon (may be NULL). */
    void (*sub_source)(uint32_t packet, unsigned n, const uint8_t order[4]);
} sf_near_clip_config;

/* Register every hook, the vblank plugin, the activation plugin and the debug command. Call once, from the port's
 * PSX_MOD_CONSTRUCTOR. `cfg` must stay valid (a static const table). */
void sf_near_clip_register(const sf_near_clip_config* cfg);

/* For a Smooth Motion scene hook at the same sub-quad link (pc): was corner i of the sub-quad placed at its
 * projection? Handles the link first if this module's own hook has not run yet. */
int sf_near_clip_corner_placed(struct CPUState* cpu, uint32_t pc, int i);

#endif
