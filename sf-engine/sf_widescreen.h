/* Syphon Filter engine (SF1, SF2, SF3): the world renderer's screen-edge tests widened by the revealed margin of a
 * wide view. Shared by the three ports; each port passes a table of its game's values (sf_widescreen.c says what
 * each hook does). The aspect itself, the side fill and the movie fit are the framework's widescreen options
 * (psx_mod_apply_widescreen_options). */
#ifndef SF_WIDESCREEN_H
#define SF_WIDESCREEN_H

#include <stdint.h>

typedef struct sf_widescreen_site {
    uint32_t address; /* hook PC; 0 = the game has no such site */
    uint32_t word;    /* the instruction word expected there */
} sf_widescreen_site;

typedef struct sf_widescreen_config {
    const char* id;             /* mod plugin id, e.g. "sfN.widescreen" */
    const char* counter_prefix; /* debug counters "<prefix>.vertex_bound" etc.; NULL = no counters */
    /* Test overrides (environment variable names), passed to psx_mod_apply_widescreen_options. */
    const char* env_aspect;
    const char* env_side_fill;
    const char* env_movie_fit;
    /* Per-vertex off-screen bound, stored as one word (X in the low half): widened before the store. */
    sf_widescreen_site vertex_bound;
    uint8_t vertex_bound_reg;    /* register holding the word */
    uint32_t vertex_bound_cap;   /* the game's own cap of the X half */
    /* Per-cell test: its half-width register is widened right after it is computed. */
    sf_widescreen_site cell_bound;
    uint8_t half_width_reg;      /* also the origin tests' half-width register */
    /* Big polygon size test: min SX - edge (right site) and max SX + edge (left site) in one register. */
    sf_widescreen_site size_right, size_left;
    uint8_t size_reg;
    /* Object/section origin tests: the compare against the caller's half-width (same word at every copy). */
    const uint32_t* origin_test_pcs;
    unsigned origin_test_count;
    uint32_t origin_test_word;
} sf_widescreen_config;

/* Call from the port's PSX_MOD_CONSTRUCTOR; cfg must stay valid for the program's life. */
void sf_widescreen_register(const sf_widescreen_config* cfg);

#endif
