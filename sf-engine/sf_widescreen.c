/* Syphon Filter engine (SF1, SF2, SF3): widescreen view. Shared by the three ports; every game value (hook sites,
 * registers, the bound cap, names) comes from the port's table (sf_widescreen.h).
 *
 * Widescreen is mod-owned in PSXRecomp: the package's "aspect" option (launcher: Mods > Widescreen > Aspect ratio,
 * "4_3", "16_9" or "fit") selects the display aspect at activation. Fit to window starts at 16:9 and follows the
 * window from 4:3 up to 21:9. The table's env_aspect ("16:9", "21:9", "4:3", or "fit") overrides the option for a
 * test run; any aspect is capped at 21:9. 4:3 keeps the original view, and every hook adds a margin of 0 there.
 * The rest is configuration in each game's game.toml ([widescreen] gte_game_mode, [widescreen.cull]).
 * With a counter prefix, each hook counts its calls (debug server: mod_counters). */
#include "sf_widescreen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mod_plugins.h"
#include "cpu_state.h"

static const sf_widescreen_config* s_cfg;
static char s_counter_vertex[64], s_counter_cell[64], s_counter_origin[64], s_counter_right[64], s_counter_left[64];

static void count(const char* name) {
    if (s_cfg->counter_prefix)
        psx_mod_counter_add(name, 1);
}

/* World renderer, per call: the per-vertex off-screen bound is stored as one word, X in the low half; its reader
 * flags a vertex when |SX| > bound, and a polygon whose vertices are all flagged is dropped. Widen the stored X half
 * by the revealed margin before the store, keeping the game's own cap. Without this, polygons with every vertex in
 * the new side area are not drawn. */
static void widen_vertex_bound(struct CPUState* cpu, uint32_t address) {
    (void)address;
    const unsigned r = s_cfg->vertex_bound_reg;
    uint32_t w = cpu->gpr[r];
    uint32_t x = (w & 0xFFFFu) + (uint32_t)psx_mod_widescreen_x_margin();
    if (x > s_cfg->vertex_bound_cap) x = s_cfg->vertex_bound_cap;
    cpu->gpr[r] = (w & 0xFFFF0000u) | x;
    count(s_counter_vertex);
}

/* Per-cell test: the renderer projects each cell's bounding corners and skips the cell when every corner in depth
 * range lies beyond |SX| > half-width on the same side. The half-width is computed at run time (from GTE H and the
 * caller's size), so it is widened right before the next instruction by the margin. Without this, wall cells whose
 * corners all sit in the new side area are not drawn (black wedges). */
static void widen_cell(struct CPUState* cpu, uint32_t address) {
    (void)address;
    cpu->gpr[s_cfg->half_width_reg] += (uint32_t)psx_mod_widescreen_x_margin();
    count(s_counter_cell);
}

/* Copies of the object/section origin test: RTPS the origin, keep it while 0 < SZ <= limit and |SX| < half-width,
 * where the half-width is the caller's. Hook the compare so every caller, including computed ones, gets the revealed
 * margin. The half-width is an argument register, so the caller does not rely on it afterwards. Without this,
 * objects and characters whose origin sits in the new side area are not drawn. */
static void widen_origin(struct CPUState* cpu, uint32_t address) {
    (void)address;
    cpu->gpr[s_cfg->half_width_reg] += (uint32_t)psx_mod_widescreen_x_margin();
    count(s_counter_origin);
}

/* Size test of a big polygon (called from the world renderer and the subdividers): min SX - edge or max SX + edge
 * takes a polygon entirely beyond the 4:3 edge as off screen and leaves it whole. In the revealed margin that polygon
 * is on screen, and left whole a near wall piece there shows as a black wedge. Move both bounds out by the margin,
 * so it is subdivided as it would be on the 4:3 screen. */
static void widen_size_right(struct CPUState* cpu, uint32_t address) {
    (void)address;
    cpu->gpr[s_cfg->size_reg] -= (uint32_t)psx_mod_widescreen_x_margin();
    count(s_counter_right);
}
static void widen_size_left(struct CPUState* cpu, uint32_t address) {
    (void)address;
    cpu->gpr[s_cfg->size_reg] += (uint32_t)psx_mod_widescreen_x_margin();
    count(s_counter_left);
}

/* The bars beside 4:3 screens (movies, menus, briefings) in the wide view: black as on the PS1, or a dimmed
 * mirror / edge stretch / repeat of the picture. Only the bars change. env_side_fill ("black", "mirror", "stretch",
 * "repeat") overrides the option for a test run.
 * The story movies are 2:1 pictures (160 of 240 lines), so the 4:3 screen they sit in leaves black bars on all four
 * sides of a wide view. "full" enlarges them to the view's width, uncropped; the 4:3 movies and the title keep their
 * size. env_movie_fit (full / original) overrides it for a test run.
 * The framework reads all three options (psx_mod_apply_widescreen_options): 4:3 keeps the original view. Capped at
 * 21:9: the bounds above follow the live margin, so the sides of a 21:9 view are drawn like the 16:9 ones; wider was
 * not checked. */
static void activate(void) {
    if (!psx_mod_apply_widescreen_options(s_cfg->env_aspect, s_cfg->env_side_fill, s_cfg->env_movie_fit, NULL))
        return;
    /* In-engine cutscenes draw their letterbox as opaque black quads spanning the 4:3 width at the centred draw
     * offset; widen them over the revealed margins. */
    psx_mod_set_widescreen_band_extension(1);
}

void sf_widescreen_register(const sf_widescreen_config* cfg) {
    s_cfg = cfg;
    if (cfg->counter_prefix) {
        snprintf(s_counter_vertex, sizeof s_counter_vertex, "%s.vertex_bound", cfg->counter_prefix);
        snprintf(s_counter_cell, sizeof s_counter_cell, "%s.cell_bound", cfg->counter_prefix);
        snprintf(s_counter_origin, sizeof s_counter_origin, "%s.origin_test", cfg->counter_prefix);
        snprintf(s_counter_right, sizeof s_counter_right, "%s.size_right", cfg->counter_prefix);
        snprintf(s_counter_left, sizeof s_counter_left, "%s.size_left", cfg->counter_prefix);
    }
    (void)psx_mod_register_activation_plugin(cfg->id, activate);
    if (cfg->vertex_bound.address)
        (void)psx_mod_register_instruction_plugin(cfg->id, cfg->vertex_bound.address, cfg->vertex_bound.word,
                                                  widen_vertex_bound);
    (void)psx_mod_register_instruction_plugin(cfg->id, cfg->cell_bound.address, cfg->cell_bound.word, widen_cell);
    (void)psx_mod_register_instruction_plugin(cfg->id, cfg->size_right.address, cfg->size_right.word,
                                              widen_size_right);
    (void)psx_mod_register_instruction_plugin(cfg->id, cfg->size_left.address, cfg->size_left.word, widen_size_left);
    for (unsigned i = 0; i < cfg->origin_test_count; i++)
        (void)psx_mod_register_instruction_plugin(cfg->id, cfg->origin_test_pcs[i], cfg->origin_test_word,
                                                  widen_origin);
}
