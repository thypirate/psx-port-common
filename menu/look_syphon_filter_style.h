/* look_syphon_filter_style.h -- what the Syphon Filter screens share: the
 * in-game menu, the save states and the launcher. Colours, letter weight, the
 * metal frame and the scope. Change it here and every screen follows. */
#ifndef PSX_PORT_LOOK_SYPHON_FILTER_STYLE_H
#define PSX_PORT_LOOK_SYPHON_FILTER_STYLE_H

#include <string>
#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_michroma[];
extern "C" const unsigned port_menu_font_michroma_size;

namespace port_menu {
namespace syphon_filter {

/* ---- tune here: 1280 x 720 design units, colours 0xRRGGBB ---- */
constexpr int kWidth = 1280, kHeight = 720, kPixel = 2;
constexpr Color kText = 0x94A0F0, kBright = 0xEFE6FF, kDim = 0x4A5088;
constexpr Color kRowOn = 0x2A2F78, kPageOn = 0x1C1A3C, kGrid = 0x2A2050;
constexpr Color kOutline = 0x8B97F5, kScope = 0x4A55C8, kScopeFine = 0x7E8BF2;
constexpr float kStroke = 1.35f;                                      /* letter weight */
constexpr float kTitleSize = 32, kRowSize = 23, kValueSize = 21, kHelpSize = 21.5f, kPageSize = 22;
constexpr float kLeft = 104, kRight = 776, kTitleY = 82;              /* the panel */
constexpr float kRowsTop = 116, kRowStep = 58, kRowHeight = 54;
constexpr size_t kRowsShown = 6;
constexpr float kIndent = 13, kArrowUp = 1;                           /* row text; arrows sit a little high */
constexpr float kPrevX = 514, kValueX = 634, kNextX = 754;
constexpr float kHelpGap = 22, kHelpLine = 35, kHelpWidth = 644;
constexpr float kBackY = 628;
constexpr float kScopeX = 1036, kScopeY = 168, kScopeValueY = 281;
constexpr float kPagesX = 884, kPagesTop = 396, kPageWidth = 340;

/* The frame, the grid and the scope of a full screen; scope off leaves its
 * window empty for a picture. */
void draw_background(Canvas &c, bool scope = true);
/* A frame around a whole window of width x height units; its inside starts
 * about 48 units from every edge. */
void draw_frame(Canvas &c, float width, float height);
void draw_scope(Canvas &c, float x, float y, float scale = 1.0f);
void draw_grid(Canvas &c, float width, float height);
void arrow(Canvas &c, float x, float y, float dx, float dy, Color color);
/* The two arrows beside a list of `shown` rows that has more of them. */
void scroll_arrows(Canvas &c, size_t first, size_t shown, size_t count);
/* Wraps text under a list that ends at `bottom`. */
void help_text(Canvas &c, const Font &f, const std::string &text, float bottom, Color color);
void box(Canvas &c, const Font &f, const std::string &text, float top, float height, Color color, Color fill);
const Font &font();

}  // namespace syphon_filter
}  // namespace port_menu
#endif
