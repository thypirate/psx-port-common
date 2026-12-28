/* look_circuit_breakers_style.h -- what the Circuit Breakers port's menu, save
 * states and launcher share: colours, fonts, the arena, discs and tiles. */
#ifndef PSX_PORT_LOOK_CIRCUIT_BREAKERS_STYLE_H
#define PSX_PORT_LOOK_CIRCUIT_BREAKERS_STYLE_H

#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_oxanium_semibold[], port_menu_font_oxanium_extrabold[];
extern "C" const unsigned port_menu_font_oxanium_semibold_size, port_menu_font_oxanium_extrabold_size;

namespace port_menu {
namespace circuit_breakers {

/* ---- tune here: 1280 x 720 design units, colours 0xRRGGBB ---- */
constexpr Color kWhite = 0xFFFFFF, kText = 0xD9D4E2, kInk = 0x17131C, kBlack = 0x15121A, kYellow = 0xF5E400;
constexpr float kWeight = 0.45f, kHelpWeight = 0.35f, kDiscTextUp = 1.0f;
constexpr float kDiscX = 100, kDiscY = 52, kDiscRx = 92, kDiscRy = 52, kDiscRing = 5, kGlow = 13;  /* in its 200 x 142 place */
constexpr float kLabelY = 125, kDiscText = 21, kLabelSize = 20;
constexpr float kMiddleX = 640, kValueY = 470, kValueSize = 30, kArrowWidth = 52, kHelpTop = 502, kHelpSize = 19, kHelpLine = 25.65f, kHelpWidth = 500;
constexpr float kBarTop = 584, kTilesTop = 603, kTileX = 130, kTileWidth = 192.8f, kTileHeight = 103, kTileStep = 206.8f;
struct Disc { float x, y; Color c; };
constexpr Disc kDiscs[] = {{360, 96, 0xDFEAF6}, {720, 96, 0xB79BE8}, {190, 262, 0x8FD6D8}, {540, 262, 0xEF9A94}, {890, 262, 0x8FDC9E}};
constexpr size_t kPlaces = 5;

const Font &heavy();
const Font &medium();
/* Centred text; shadow > 0 puts a black copy that far down and right. */
void words(Canvas &c, const Font &f, const std::string &text, float x, float y, float size, Color color, float shadow = 0);
/* The arena with the striped bar under it. */
void draw_arena(Canvas &c);
Color floor_colour(float x, float y);
Color stripes(float x, float y);
/* A glowing disc; `on` adds the yellow ring of the selected one. */
void draw_disc(Canvas &c, float x, float y, Color color, bool on);
/* Tile 0-4 of the bar: a number over a word. */
void draw_tile(Canvas &c, size_t place, const std::string &number, const std::string &word, bool on);
/* The arrows beside the value in the middle. */
void draw_arrows(Canvas &c, const std::string &value);
void draw_help(Canvas &c, const std::string &text);

}  // namespace circuit_breakers
}  // namespace port_menu
#endif
