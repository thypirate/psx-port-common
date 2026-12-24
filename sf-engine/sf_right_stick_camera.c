/* Optional right-stick orbit camera for the Syphon Filter engine: see sf_right_stick_camera.h. Shared by the Syphon
 * Filter 2 and 3 ports; each port's src/sfN_right_stick_camera.c holds the game's table and the notes on where its
 * values were found.
 * Debug server: mod_cmd <command> (registration, live hook words, handoffs; angles where the table asks). */
#include "sf_right_stick_camera.h"

#include "cpu_state.h"
#include "mod_plugins.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* PS1 pad buttons (active low): L1 + R1 (first-person aim, lock-on) and Start. */
#define PAD_AIM_BUTTONS 0x0C00u
#define PAD_START 0x0008u
/* MIPS stack pointer. */
#define REG_SP 29
#define MAX_YAW 2.85
#define MAX_PITCH 0.49
#define VERTICAL_ELEVATION 1.5707963267948966

static const sf_right_stick_camera_config* C;

typedef struct FollowView {
    uint32_t model, controller, camera;
    int32_t pivot[3];
    double ray[3], horizontal, radius;
} FollowView;

static int configured, override, inverted, deadzone;
static double sensitivity;
static unsigned registration_failures;
static uint32_t reserved_controller, reserved_camera, reserved_model;
static uint32_t pending_direction;
static unsigned stock_handoffs;
static double yaw, pitch;
static struct {
    double azimuth_sin, azimuth_cos;
    double orbited_sin, orbited_cos;
    double lift_sin, lift_cos;
} orbit_rotation;

/* Bits 0-2 are the pad decoder, eye and direction hooks, in that order. */
static unsigned hook_word_mismatches(void) {
    return (psx_mod_read_word(C->pad_hook_pc) != C->pad_hook_word) |
           ((psx_mod_read_word(C->eye_hook_pc) != C->eye_hook_word) << 1) |
           ((psx_mod_read_word(C->direction_hook_pc) != C->direction_hook_word) << 2);
}

static int orbit_enabled(void) {
    return !registration_failures &&
           (override >= 0 ? override : configured && gte_geometry_correction_enabled()) &&
           !hook_word_mismatches();
}

/* Value beyond the deadzone, rescaled to [-1, 1] on either side. */
static double stick_axis(uint8_t raw) {
    int value = (int)raw - 128;
    if (value > deadzone)
        return (double)(value - deadzone) / (127 - deadzone);
    if (value < -deadzone)
        return (double)(value + deadzone) / (128 - deadzone);
    return 0;
}

/* Main RAM, word aligned. */
static int in_ram(uint32_t address, uint32_t size) {
    return !(address & 3) && address >= 0x80000000u && address <= 0x80200000u - size;
}

/* Main RAM or the scratchpad. */
static int vector_address(uint32_t address) {
    return in_ram(address, 12) ||
           (!(address & 3) && address >= 0x1F800000u && address <= 0x1F800400u - 12);
}

static void reset_orbit(void) {
    reserved_controller = reserved_camera = reserved_model = 0;
    pending_direction = 0;
    yaw = 0;
    pitch = 0;
}

static void release_to_stock(void) {
    if (yaw != 0 || pitch != 0)
        ++stock_handoffs;
    reset_orbit();
}

uint32_t sf_right_stick_camera_handoffs(void) {
    return stock_handoffs;
}

static void reset_session(void) {
    override = -1;
    configured = 0;
    stock_handoffs = 0;
    reset_orbit();
}

/* Match the primary free-follow update. At pad decode the guest has not
 * built the stack eye yet. Read the same 3D source the profile eye reader copies.
 * The eye hook also checks the actual call and the resulting stack vector. */
static int orbit_view(const struct CPUState* camera_cpu, FollowView* out) {
    if (psx_mod_read_word(C->game_state) ||
        psx_mod_read_word(C->state_transition) ||
        psx_mod_read_word(C->second_view))
        return 0;

    out->model = psx_mod_read_word(C->follow);
    if (!in_ram(out->model, C->follow_model_bytes) || out->model != psx_mod_read_word(C->player_follow))
        return 0;
    out->controller = psx_mod_read_word(C->view_controllers);
    if (!in_ram(out->controller, C->controller_mode + 4) ||
        psx_mod_read_word(out->controller + C->controller_mode))
        return 0;
    const uint32_t view = psx_mod_read_word(out->controller);
    out->camera = in_ram(view, 4) ? psx_mod_read_word(view) : 0;
    if (!in_ram(out->camera, C->camera_busy + 4) || psx_mod_read_word(out->camera + C->camera_busy))
        return 0;
    const uint32_t profile = psx_mod_read_word(out->controller + C->controller_profile);
    if (!in_ram(profile, C->profile_eye + 12) || !psx_mod_read_word(profile + C->profile_vector_mode))
        return 0;

    uint32_t eye = profile + C->profile_eye;
    if (camera_cpu) {
        const uint32_t sp = camera_cpu->gpr[REG_SP];
        eye = camera_cpu->gpr[C->eye_reg];
        if (out->controller != camera_cpu->gpr[C->controller_reg] || out->camera != camera_cpu->gpr[C->camera_reg] ||
            eye != sp + C->eye_sp_offset || !vector_address(eye) || !vector_address(sp + C->direction_sp_offset))
            return 0;
    }

    for (unsigned i = 0; i < 3; ++i) {
        out->pivot[i] = (int32_t)psx_mod_read_word(C->follow + C->follow_pivot + i * 4);
        out->ray[i] = (double)(int32_t)psx_mod_read_word(eye + i * 4) - out->pivot[i];
    }
    out->horizontal = hypot(out->ray[0], out->ray[2]);
    out->radius = hypot(out->horizontal, out->ray[1]);
    return out->horizontal >= 16 && out->radius <= 1800;
}

/* Raw pad packet: a good read of an analog pad (0x73 analog, 0x79 DualShock 2 style) with none of L1, R1 and Start
 * held. */
static int can_orbit(uint32_t pad) {
    unsigned type = (pad >> 8) & 0xFFu;
    return !(pad & 0xFFu) && (type == 0x73 || type == 0x79) &&
           !((~(pad >> 16)) & (PAD_AIM_BUTTONS | PAD_START));
}

/* The pad decoder has copied RX/RY to the decoded pad. The movement code will
 * consume those bytes. Leave the SIO packet intact for the orbit, and preserve
 * the original buttons and left stick. */
static void reserve_right_stick(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    if (cpu->gpr[C->pad_decoded_reg] != C->decoded_pad || cpu->gpr[C->pad_raw_reg] != C->player_one_pad)
        return;

    FollowView view;
    if (!orbit_enabled() || !can_orbit(psx_mod_read_word(C->player_one_pad)) ||
        !orbit_view(NULL, &view)) {
        release_to_stock();
        return;
    }
    if (view.controller != reserved_controller || view.camera != reserved_camera ||
        view.model != reserved_model)
        release_to_stock();
    reserved_controller = view.controller;
    reserved_camera = view.camera;
    reserved_model = view.model;
    if (psx_mod_read_half(C->decoded_pad + C->decoded_sticks) != 0x8080)
        psx_mod_write_half(C->decoded_pad + C->decoded_sticks, 0x8080);
}

static double approach(double current, double target, double step) {
    double delta = target - current;
    if (fabs(delta) <= 0.005)
        return target;
    /* Ease into the target so the last update flows into the held view. */
    return current + fmax(-step, fmin(step, delta * 0.4));
}

/* The primary camera updater passes a fresh game-space eye on its stack.
 * Orbit that eye about the follow pivot before the guest builds its matrix. */
static void orbit_eye(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    pending_direction = 0;

    /* A different controller's update does not own the primary view. */
    if (cpu->gpr[C->controller_reg] != psx_mod_read_word(C->view_controllers))
        return;
    FollowView view;
    if (!reserved_controller || !orbit_enabled() ||
        !can_orbit(psx_mod_read_word(C->player_one_pad)) || !orbit_view(cpu, &view) ||
        view.controller != reserved_controller || view.camera != reserved_camera ||
        view.model != reserved_model) {
        release_to_stock();
        return;
    }

    /* This runs once per game-camera update. Smooth Motion draws between
     * the resulting guest poses, through the ordinary world projections.
     * Raw pad packet bytes 4 and 5 are RX and RY. */
    const double target_yaw = MAX_YAW * stick_axis(psx_mod_read_byte(C->player_one_pad + 4));
    const double target_pitch = (inverted ? -MAX_PITCH : MAX_PITCH) *
                                stick_axis(psx_mod_read_byte(C->player_one_pad + 5));
    /* Steps per camera update (the game's table). */
    yaw = approach(yaw, target_yaw, C->yaw_step * sensitivity);
    pitch = approach(pitch, target_pitch, C->pitch_step * sensitivity);
    if (yaw == 0 && pitch == 0)
        return;

    const uint32_t eye = cpu->gpr[C->eye_reg];
    const double* ray = view.ray;
    const double horizontal = view.horizontal;
    double azimuth = atan2(ray[0], ray[2]) + yaw;
    double original_elevation = atan2(-ray[1], horizontal);
    /* Pitch is an offset from the native elevation. Stop at the poles to
     * keep the boom on the same side of the vertical axis. */
    double elevation = fmax(-VERTICAL_ELEVATION,
                            fmin(VERTICAL_ELEVATION, original_elevation + pitch));
    double lift = elevation - original_elevation;
    orbit_rotation.azimuth_sin = ray[0] / horizontal;
    orbit_rotation.azimuth_cos = ray[2] / horizontal;
    orbit_rotation.orbited_sin = sin(azimuth);
    orbit_rotation.orbited_cos = cos(azimuth);
    orbit_rotation.lift_sin = sin(lift);
    orbit_rotation.lift_cos = cos(lift);

    double new_horizontal = view.radius * cos(elevation);
    double orbit[3] = {new_horizontal * orbit_rotation.orbited_sin, -view.radius * sin(elevation),
                       new_horizontal * orbit_rotation.orbited_cos};
    for (unsigned i = 0; i < 3; ++i) {
        int32_t position = view.pivot[i] + (int32_t)lround(orbit[i]);
        psx_mod_write_word(eye + i * 4, (uint32_t)position);
    }
    pending_direction = cpu->gpr[REG_SP] + C->direction_sp_offset;
}

/* Rotate the stock optical axis with the boom. Some stock look targets are
 * far ahead of the player. Preserving that world point during an orbit would
 * swing the player out of frame. This keeps the stock framing at every angle. */
static void orbit_direction(struct CPUState* cpu, uint32_t pc) {
    (void)pc;
    if (!pending_direction)
        return;
    uint32_t direction = cpu->gpr[C->direction_reg];
    uint32_t expected = pending_direction;
    pending_direction = 0;
    if (direction != expected)
        return;

    double x = (int32_t)psx_mod_read_word(direction);
    double up = -(double)(int32_t)psx_mod_read_word(direction + 4);
    double z = (int32_t)psx_mod_read_word(direction + 8);
    double side = x * orbit_rotation.azimuth_cos - z * orbit_rotation.azimuth_sin;
    double forward = x * orbit_rotation.azimuth_sin + z * orbit_rotation.azimuth_cos;
    double tilted_forward = forward * orbit_rotation.lift_cos - up * orbit_rotation.lift_sin;
    double tilted_up = forward * orbit_rotation.lift_sin + up * orbit_rotation.lift_cos;
    double rotated[3] = {
        side * orbit_rotation.orbited_cos + tilted_forward * orbit_rotation.orbited_sin,
        -tilted_up,
        tilted_forward * orbit_rotation.orbited_cos - side * orbit_rotation.orbited_sin,
    };
    for (unsigned i = 0; i < 3; ++i)
        psx_mod_write_word(direction + i * 4, (uint32_t)(int32_t)lround(rotated[i]));
}

static void read_options(void) {
    configured = psx_mod_option_is("orbit", "on");
    inverted = psx_mod_option_is("invert_y", "true");
    sensitivity = psx_mod_option_is("sensitivity", "slow") ? 0.75
                : psx_mod_option_is("sensitivity", "fast") ? 1.30
                                                           : 1.0;
    deadzone = psx_mod_option_is("deadzone", "small") ? 12 : psx_mod_option_is("deadzone", "large") ? 38 : 24;
}

static void activate(void) {
    read_options();
    const char* setting = C->env_override ? getenv(C->env_override) : NULL;
    override = setting && !strcmp(setting, "1") ? 1 :
               setting && !strcmp(setting, "0") ? 0 : -1;
    reset_orbit();
}

static int option_changed(const char* option, const char* value) {
    (void)option;
    (void)value;
    read_options();
    return 1;
}

static int status(const char* args, char* reply, int cap) {
    (void)args;
    if (C->status_angles)
        snprintf(reply, cap,
                 "enabled=%d registration_failures=0x%x hook_word_mismatches=0x%x stock_handoffs=%u reserved=%d "
                 "yaw=%.3f pitch=%.3f",
                 orbit_enabled(), registration_failures, hook_word_mismatches(), stock_handoffs,
                 reserved_controller != 0, yaw, pitch);
    else
        snprintf(reply, cap, "enabled=%d registration_failures=0x%x hook_word_mismatches=0x%x stock_handoffs=%u",
                 orbit_enabled(), registration_failures, hook_word_mismatches(), stock_handoffs);
    return 1;
}

void sf_right_stick_camera_register(const sf_right_stick_camera_config* cfg) {
    C = cfg;
    (void)psx_mod_register_session_reset_plugin(cfg->id, reset_session);
    (void)psx_mod_register_activation_plugin(cfg->id, activate);
    (void)psx_mod_register_option_changed_plugin(cfg->id, option_changed);
    (void)psx_mod_register_savestate_plugin(cfg->id, reset_orbit);
    if (!psx_mod_register_instruction_plugin(cfg->id, cfg->pad_hook_pc, cfg->pad_hook_word, reserve_right_stick))
        registration_failures |= 1u;
    if (!psx_mod_register_instruction_plugin(cfg->id, cfg->eye_hook_pc, cfg->eye_hook_word, orbit_eye))
        registration_failures |= 2u;
    if (!psx_mod_register_instruction_plugin(cfg->id, cfg->direction_hook_pc, cfg->direction_hook_word,
                                             orbit_direction))
        registration_failures |= 4u;
    (void)psx_mod_register_command(cfg->command, status);
}
