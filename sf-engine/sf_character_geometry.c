/* Syphon Filter engine (SF1, SF2, SF3): characters drawn with the same sub-pixel geometry correction as the world,
 * without holes. Shared by the three ports; every game value (hook sites, registers, packet offsets, names) comes
 * from the port's table (sf_character_geometry.h).
 *
 * The engine's character renderers transform each rigid body part, then build triangles from the transformed
 * vertices and cull back faces with NCLIP on the integer screen positions. Under geometry correction a thin
 * triangle that is edge-on on the PS1 grid can face the camera at its exact position: the game culls it, its
 * neighbours are drawn at their exact positions, and a ~1 px hole opens. The fix is precise culling (NCLIP on the
 * exact positions), which this module requests from the runtime at activation, plus the PGXP vertex weld; characters
 * stay fully corrected ("corrected", the default).
 *
 * The "character_mode" option selects corrected or original geometry; original snaps each vertex back onto the PS1
 * pixel while keeping its GTE depth (exact PS1 shape, perspective-correct textures). The "weld" option switches the
 * PGXP vertex weld (gpu.h). Both can change on a running game. For test runs, env_geometry accepts corrected or
 * original, env_pgxp=1 selects corrected, env_depth=0/1 controls the character depth test, and PSX_PGXP_WELD and
 * PSX_PGXP_CULLING control the weld and culling. Inert without geometry correction. */
#include "sf_character_geometry.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mod_plugins.h"
#include "cpu_state.h"
#include "gpu.h"
#include "pgxp.h"

static const sf_character_geometry_config* s_cfg;

/* 0 = corrected (default), 1 = original PS1 shape. */
static int s_char_native = 0;
/* Character depth test: every character vertex is marked so the runtime's selective depth test sorts character
 * polygons among themselves. The scenery keeps the PS1's painter order and never writes depth, so none of the global
 * depth buffer's artefacts (sky through the plane, bands across alleys) come back.
 * Why: the PS1 sorts each triangle by its average depth into a coarse ordering table, so a held gun's triangles and
 * the thigh behind it share buckets and part of the gun is drawn under the trousers, a different amount each frame:
 * the gun sinks into the leg and pops in and out (the original game's look). With the test on the gun is drawn
 * whole and steady. */
/* On by default (Mods > Character Geometry). Game frames sort correctly since the runtime's mode 3 writes a
 * batch's depth before its colour. Smooth Motion's in-between frames carry the same marks and depth into the
 * presentation GPU, which applies the same test (PSX_PRESENTATION_DEPTH), so at 60 fps the in-betweens occlude like
 * the game frames around them. Night vision's flat-coloured layers keep painter order (flat sites). Only a few
 * chin/collar pixels where low-poly parts interpenetrate sort differently from the PS1. */
static int s_char_depth = 1;

static void place(struct CPUState* cpu, uint32_t off, int depth) {
    const uint32_t addr = cpu->gpr[s_cfg->packet_reg] + off;
    if (s_char_native == 1)
        psx_mod_pgxp_snap_keep_depth(addr); /* PS1 shape, perspective-correct textures */
    if (depth)
        psx_mod_pgxp_mark_depth(addr); /* after the mode: the snap rebuilds the shadow */
}
static void forget(struct CPUState* cpu, uint32_t off) { place(cpu, off, s_char_depth); }

/* Objects carried by a character (a held gun) are not part of its model: the engine's object renderer draws them
 * (the instance's holder field = the character it is attached to, 0 for a free object). With the depth test on,
 * their triangles (one RTPT each) are marked too, so the gun sorts against the body holding it. Free objects
 * (crates, doors, pickups) keep the PS1 order. In the GPU's draw order the gun's triangles land interleaved with the
 * body's, i.e. sorted per triangle like the body, not as one unit. Without the marks the character-only test could
 * not sort a gun against the body holding it. */
static int s_obj_attached, s_obj_depth = 1; /* debug: mod_cmd <command> o0 / o1 */
static uint32_t s_attached_draws, s_attached_marked; /* objects drawn / vertices marked */
static void object_entry(struct CPUState* cpu, uint32_t a) {
    (void)a;
    s_obj_attached = s_char_depth && s_obj_depth &&
                     psx_mod_read_word(cpu->gpr[s_cfg->object_instance_reg] + s_cfg->object_holder_offset) != 0;
    s_attached_draws += (uint32_t)s_obj_attached;
}
static void object_tri(struct CPUState* cpu, uint32_t a) { /* after the triangle's three SXY stores */
    (void)a;
    if (!s_obj_attached) return;
    const uint32_t p = cpu->gpr[s_cfg->object_packet_reg];
    for (unsigned i = 0; i < 3; i++) {
        const uint32_t addr = p + s_cfg->object_vertex_offsets[i];
        psx_mod_pgxp_mark_depth(addr);
        s_attached_marked += (uint32_t)pgxp_word_marked_depth(addr, psx_mod_read_word(addr));
    }
}

static void vertex0(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[0]); }
static void vertex1(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[1]); }
static void vertex2(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[2]); }
static void vertex3(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[3]); }
static void vertex4(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[4]); }
static void vertex5(struct CPUState* cpu, uint32_t a) { (void)a; forget(cpu, s_cfg->vertex_offsets[5]); }
static const PSXModFunctionEntryCallback k_vertex_hooks[SF_CG_VERTEX_SLOTS] = {
    vertex0, vertex1, vertex2, vertex3, vertex4, vertex5};
/* The flat path: night vision's flat-coloured silhouettes, which the game sends again in the next frames as a trail,
 * the newest layer last. Depth tested, the layers (the same body in the poses of three frames, at nearly the same
 * depth) sorted per pixel against each other and which colour showed changed every game frame. The PS1's painter
 * order keeps the newest on top, so these vertices are not marked; nothing inside one flat layer needs sorting. */
static uint32_t s_flat_tris; /* flat-path triangles built (debug reply "flat") */
static void after_flat(struct CPUState* cpu, uint32_t a) {
    (void)a;
    place(cpu, s_cfg->flat_offsets[0], 0); place(cpu, s_cfg->flat_offsets[1], 0); place(cpu, s_cfg->flat_offsets[2], 0);
    s_flat_tris++;
}

static const char* const k_mode_names[] = {"corrected", "original"};

static int mode_from_text(const char* v, int fallback) {
    if (!v || !*v) return fallback;
    if (v[0] == 'o') return 1;
    if (v[0] == 'c') return 0;
    return fallback;
}

/* Read the committed options (or their live values), then the test overrides. */
static void apply(void) {
    char v[32];
    /* Keep this id distinct from "mode": old saved "smooth"/"anchored" choices would block startup. */
    s_char_native = psx_mod_current_option_value("character_mode", v, sizeof v) ? mode_from_text(v, 0) : 0;
    const char* e = getenv(s_cfg->env_pgxp);
    const char* g = getenv(s_cfg->env_geometry);
    s_char_native = mode_from_text(g, s_char_native);
    if (e && e[0] == '1') s_char_native = 0;
    const char* d = getenv(s_cfg->env_depth);
    s_char_depth = d ? (*d && *d != '0')
                     : !psx_mod_option_is("depth", "false");
    psx_mod_set_selective_depth(s_char_depth);
    /* Weld per the option (default from the table). PSX_PGXP_WELD (the runtime applies it after activation) wins,
     * here too so a live option change does not undo it. */
    const char* w = getenv("PSX_PGXP_WELD");
    gpu_pgxp_weld_set(w ? (*w && *w != '0')
                        : s_cfg->weld_default_on ? !psx_mod_option_is("weld", "false")
                                                 : psx_mod_option_is("weld", "true"));
}

static void activate(void) {
    apply();
    /* Precise culling: the game culls back faces with NCLIP on the integer SXY. A thin character triangle that
     * is edge-on (zero or negative area) on the PS1 grid but faces the camera at its exact position is culled
     * while its neighbours are drawn corrected, which leaves ~1 px holes in faces. NCLIP on the exact positions
     * keeps it. Requested in every mode, so a live switch to corrected needs no restart; with snapped
     * (original) characters both tests agree. The runtime arms it only with geometry correction and never in
     * netplay; PSX_PGXP_CULLING=0 turns it off for A/B runs. */
    pgxp_mod_request(1, 0, 1);
    /* Visible in the launcher's console window, so a player can confirm the build has the fix. */
    fprintf(stdout, "%s: characters use %s geometry, weld %s, depth test %s, precise culling requested "
            "(%s)\n", s_cfg->log_tag,
            s_char_native == 1 ? "original PS1" : "corrected",
            gpu_pgxp_weld_enabled(NULL) ? "on" : "off", s_char_depth ? "on" : "off", s_cfg->package_text);
    fflush(stdout);
}

static int option_changed(const char* option_id, const char* value) {
    (void)option_id;
    (void)value;
    apply();
    return 1;
}

static int command(const char* args, char* reply, int cap) {
    if (args && args[0] == 'o') { /* "o0" / "o1": include objects attached to characters in the depth test */
        s_obj_depth = args[1] == '1';
    } else if (args && args[0] == 'd') { /* "d0" / "d1": character depth test */
        s_char_depth = args[1] == '1';
        psx_mod_set_selective_depth(s_char_depth);
    } else if (args && (args[0] == '0' || args[0] == '1')) {
        s_char_native = args[0] - '0';
    }
    return snprintf(reply, (size_t)cap,
                    "{\"mode\":%d,\"name\":\"%s\",\"weld\":%d,\"depth\":%d,\"culling\":%d,"
                    "\"attached_draws\":%u,\"attached_marked\":%u,\"flat\":%u}",
                    s_char_native, k_mode_names[s_char_native <= 1 ? s_char_native : 0],
                    gpu_pgxp_weld_enabled(NULL), psx_mod_selective_depth_enabled(), pgxp_culling(),
                    s_attached_draws, s_attached_marked, s_flat_tris);
}

void sf_character_geometry_register(const sf_character_geometry_config* cfg) {
    s_cfg = cfg;
    (void)psx_mod_register_command(cfg->command, command);
    (void)psx_mod_register_activation_plugin(cfg->id, activate);
    (void)psx_mod_register_option_changed_plugin(cfg->id, option_changed);
    /* Each hook runs before the instruction it is registered on, i.e. after the store before it. */
    for (unsigned i = 0; i < cfg->site_count; i++) {
        const sf_character_geometry_site* s = &cfg->sites[i];
        PSXModFunctionEntryCallback fn = NULL;
        switch (s->kind) {
        case SF_CG_VERTEX: fn = s->slot < SF_CG_VERTEX_SLOTS ? k_vertex_hooks[s->slot] : NULL; break;
        case SF_CG_FLAT: fn = after_flat; break;
        case SF_CG_OBJECT_ENTRY: fn = object_entry; break;
        case SF_CG_OBJECT_TRI: fn = object_tri; break;
        }
        if (fn)
            (void)psx_mod_register_instruction_plugin(cfg->id, s->address, s->word, fn);
    }
}
