/* look_porsche_challenge_style.h -- what the Porsche Challenge port's menu,
 * save states and launcher share: colours, fonts, the band and the pills. */
#ifndef PSX_PORT_LOOK_PORSCHE_CHALLENGE_STYLE_H
#define PSX_PORT_LOOK_PORSCHE_CHALLENGE_STYLE_H

#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_kanit_mediumitalic[], port_menu_font_kanit_semibolditalic[], port_menu_font_kanit_extrabolditalic[];
extern "C" const unsigned port_menu_font_kanit_mediumitalic_size, port_menu_font_kanit_semibolditalic_size, port_menu_font_kanit_extrabolditalic_size;

namespace port_menu {
namespace porsche_challenge {

/* ---- tune here: 1280 x 720 design units, colours 0xRRGGBB ---- */
constexpr Color kWhite = 0xFFFFFF, kOn = 0x5FD4FF, kLine = 0x9AA1AD, kPill = 0x060A18, kYellow = 0xFFE600;
constexpr float kPillAlpha = 0.651f, kWeight = 0.5f, kHelpWeight = 0.5f;      /* extra letter weight */
constexpr float kBandTop = 190, kBandBottom = 590;
constexpr Color kGreen = 0x3ECF8E, kRed = 0xC23A4C;
constexpr float kPagesTop = 238, kStep = 66, kHeight = 50, kPageText = 122, kPageSize = 28;
constexpr float kLabelX = 380, kTextSize = 27, kBackY = 616, kBackHeight = 52;
constexpr size_t kRowsShown = 5;

const Font &regular();
const Font &medium();
const Font &heavy();
TextStyle weight(float w = kWeight);
std::vector<Path> moved(const std::vector<Contour> &shape, float x, float y);
/* The night-blue band with its light trails, across `width` units. */
void draw_band(Canvas &c, float width, float top, float bottom);
/* The outlined title over the band. */
void draw_title(Canvas &c, const std::string &title);
/* A page's pill, which starts at the left edge. */
void draw_tab(Canvas &c, float top, const std::string &text, Color color);
/* A small black pill with text in its middle. */
void draw_pill(Canvas &c, float x, float y, float w, const std::string &text);
/* Its place for a drawing before the text: the left edge of a 26-unit box. */
float draw_button(Canvas &c, float x, float w, const std::string &text, Color color = kWhite);

}  // namespace porsche_challenge
}  // namespace port_menu
#endif
