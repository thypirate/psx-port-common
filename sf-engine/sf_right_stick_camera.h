/* Optional right-stick orbit camera for the Syphon Filter engine (Syphon Filter 2 and 3).
 *
 * The right stick swings the follow camera round the player; releasing it eases back to the stock view. The stock
 * analog control reads both right-stick axes for movement, so the default (Original controls) leaves the game
 * untouched. Three hooks: after the pad decoder copied the sticks (the decoded RX/RY are set to centre while the
 * orbit owns the stick), the camera update's fresh eye (orbited about the follow pivot) and its view direction
 * (rotated with the boom). First-person aim, lock-on, Start, scripted cameras and split screen hand back to the stock
 * camera; each such handoff after an orbit is counted (Smooth Motion reads the count).
 *
 * Every game value (hook addresses and instruction words, RAM addresses, record offsets, registers, step sizes) comes
 * from the port's table; this file holds none. */
#ifndef SF_RIGHT_STICK_CAMERA_H
#define SF_RIGHT_STICK_CAMERA_H

#include <stdint.h>

typedef struct sf_right_stick_camera_config {
    const char* id;            /* plugin id, e.g. "sf2.right-stick-camera" */
    const char* command;       /* debug server command, e.g. "sf2_right_stick_camera" */
    const char* env_override;  /* test variable: "1" / "0" overrides the "orbit" option; NULL = none */
    int status_angles;         /* debug reply adds " reserved=%d yaw=%.3f pitch=%.3f" */
    double yaw_step, pitch_step; /* radians per camera update at Normal sensitivity */

    /* Guest RAM words. */
    uint32_t game_state;        /* non-zero outside gameplay */
    uint32_t state_transition;  /* non-zero during a state change */
    uint32_t view_controllers;  /* primary view controller pointer */
    uint32_t second_view;       /* second view controller pointer: set in two-player split screen */
    uint32_t player_one_pad;    /* player 1 raw pad packet (status, type, buttons, RX, RY, ...) */
    uint32_t decoded_pad;       /* the decoder's output for player 1 */
    uint32_t decoded_sticks;    /* decoded_pad + this = the copied RX/RY halfword */
    uint32_t follow;            /* follow object: its first word is the model */
    uint32_t follow_pivot;      /* follow + this = the pivot (3 words) */
    uint32_t follow_model_bytes; /* bytes of the model record that must lie in RAM */
    uint32_t player_follow;     /* the player record's follow object (must match in free follow) */

    /* Hooks. */
    uint32_t pad_hook_pc, pad_hook_word;             /* after the pad decoder copied RX/RY */
    uint32_t eye_hook_pc, eye_hook_word;             /* camera update: fresh eye at sp + eye_sp_offset */
    uint32_t direction_hook_pc, direction_hook_word; /* camera update: view direction at sp + direction_sp_offset */

    /* Registers at the hooks. */
    uint8_t pad_decoded_reg, pad_raw_reg;  /* pad hook: decoded pad, raw pad */
    uint8_t controller_reg, camera_reg;    /* eye hook */
    uint8_t eye_reg;                       /* eye hook: the eye vector */
    uint8_t direction_reg;                 /* direction hook: the direction vector */
    uint32_t eye_sp_offset, direction_sp_offset;

    /* Records. */
    uint32_t controller_profile, controller_mode; /* controller + : profile pointer, mode (0 = free follow) */
    uint32_t camera_busy;                         /* camera + : non-zero word keeps the orbit off */
    uint32_t profile_vector_mode, profile_eye;    /* profile + : eye vector valid, eye vector */
} sf_right_stick_camera_config;

void sf_right_stick_camera_register(const sf_right_stick_camera_config* cfg);
/* Stock-camera handoffs after an orbit since the session started (Smooth Motion snaps instead of blending). */
uint32_t sf_right_stick_camera_handoffs(void);

#endif
