/* Syphon Filter engine (SF1, SF2, SF3): characters drawn with the same sub-pixel geometry correction as the world,
 * without holes. Shared by the three ports; each port passes a table of its game's values (sf_character_geometry.c
 * says what the module does).
 *
 * Package options read: "mode" (corrected / original / smooth / anchored), "depth" and "weld" (true / false). */
#ifndef SF_CHARACTER_GEOMETRY_H
#define SF_CHARACTER_GEOMETRY_H

#include <stdint.h>

/* What a hook site does. */
enum sf_character_geometry_site_kind {
    SF_CG_ANCHOR,       /* first instruction of a character draw: take the model's shared sub-pixel shift */
    SF_CG_VERTEX,       /* right after a vertex store of a textured packet: slot = index into vertex_offsets */
    SF_CG_FLAT,         /* right after a flat-coloured triangle is complete: flat_offsets, never depth marked */
    SF_CG_OBJECT_ENTRY, /* entry of the object renderer (held guns and other carried objects) */
    SF_CG_OBJECT_TRI,   /* after the object renderer's three SXY stores of one triangle */
};

typedef struct sf_character_geometry_site {
    uint32_t address; /* hook PC */
    uint32_t word;    /* the instruction word expected there */
    uint8_t kind;     /* enum sf_character_geometry_site_kind */
    uint8_t slot;     /* SF_CG_VERTEX: index into vertex_offsets */
} sf_character_geometry_site;

#define SF_CG_VERTEX_SLOTS 6

typedef struct sf_character_geometry_config {
    const char* id;           /* mod plugin id, e.g. "sfN.character-geometry" */
    const char* command;      /* debug-server command name */
    const char* log_tag;      /* start of the console line, e.g. "sfN" */
    const char* package_text; /* package name and version in the console line */
    /* Test overrides (environment variable names). */
    const char* env_pgxp;     /* =1: corrected */
    const char* env_geometry; /* corrected / original / anchor / smooth */
    const char* env_expand;   /* smooth mode's growth in native pixels */
    const char* env_depth;    /* 0/1: character depth test */
    int weld_default_on;      /* 1: weld on unless the option is "false"; 0: off unless it is "true" */
    /* Character packets: the register holding the packet being built and the offsets of the stored vertices. */
    uint8_t packet_reg;
    uint16_t vertex_offsets[SF_CG_VERTEX_SLOTS];
    uint16_t flat_offsets[3];
    /* Object renderer: the register holding the object instance and its holder field (0 = free object), the
     * register holding the triangle packet and the offsets of its three vertices. */
    uint8_t object_instance_reg;
    uint16_t object_holder_offset;
    uint8_t object_packet_reg;
    uint16_t object_vertex_offsets[3];
    const sf_character_geometry_site* sites; /* registered in this order */
    unsigned site_count;
} sf_character_geometry_config;

/* Call from the port's PSX_MOD_CONSTRUCTOR; cfg must stay valid for the program's life. */
void sf_character_geometry_register(const sf_character_geometry_config* cfg);

#endif
