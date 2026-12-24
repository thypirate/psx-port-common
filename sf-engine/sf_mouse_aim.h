/* Optional mouse aim for the Syphon Filter engine (Syphon Filter 2 and 3).
 *
 * The mouse's relative motion (framework local mouse input, recorded in input schedules and replays) is added to the
 * game's own aim angles where the game updates them, once per game update, with the leftover fraction carried. Two
 * hooks sit in the player aim update: the aiming update (the caller's aim vector, word 0 pitch, word 4 yaw, in
 * 4096ths of a turn) and the walking update (the same vector added to the heading). Off by default (Mods > Mouse
 * Aim). The pending motion is saved in savestates (optional snapshot provider).
 *
 * Every game value (hook addresses and instruction words, RAM addresses, record offsets, registers, aim modes) comes
 * from the port's table; this file holds none. */
#ifndef SF_MOUSE_AIM_H
#define SF_MOUSE_AIM_H

#include <stdint.h>

typedef struct sf_mouse_aim_config {
    const char* id;            /* plugin id, e.g. "sf2.mouse-aim" */
    const char* package;       /* snapshot package, e.g. "sf2.enhancement.mouse-aim" */
    const char* command;       /* debug server command, e.g. "sf2_mouse_aim" */
    const char* env_override;  /* test variable: "1" / "0" overrides the "aim" option; NULL = none */
    uint32_t snapshot_schema;  /* schema of the current 36-byte snapshot */
    uint32_t legacy_schema;    /* older 28-byte schema still read (its motion is dropped); 0 = none */

    /* Guest RAM words. */
    uint32_t game_state;        /* non-zero outside gameplay */
    uint32_t state_transition;  /* non-zero during a state change */
    uint32_t second_view;       /* second view controller: set in two-player split screen */
    uint32_t player_one;        /* player 1 record pointer */
    uint32_t player_buttons;    /* player 1 raw pad buttons (halfword, active low) */

    /* Hooks: aiming update and walking update (both a load from the aim vector), and the return address the
     * aim update's only caller leaves in $ra. */
    uint32_t aim_pc, aim_word;
    uint32_t walk_pc, walk_word;
    uint32_t call_return_pc;

    /* Registers at the hooks. */
    uint8_t player_reg, vector_reg, controller_reg;
    uint32_t vector_sp_offset;  /* the aim vector is the caller's stack slot sp + this */

    /* Player record. */
    uint32_t player_actor, player_yaw, player_pitch, player_aim_mode;
    uint32_t actor_health_block, health; /* actor + block = health block pointer; block + health = halfword */
    /* Aim modes: aim_mode_lo..aim_mode_hi aim; handoff_mode_lo..handoff_mode_hi take the motion when L1 is held
     * (first-person aim about to start). A player outside both ranges is not playable. */
    uint32_t aim_mode_lo, aim_mode_hi, handoff_mode_lo, handoff_mode_hi;

    /* Trace only (debug server rows): the controller's camera profile pointer and the profile's view angles. */
    uint32_t controller_profile;            /* controller + this = profile pointer */
    uint32_t profile_view_pitch, profile_view_yaw;
} sf_mouse_aim_config;

void sf_mouse_aim_register(const sf_mouse_aim_config* cfg);

#endif
