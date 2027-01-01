/* look_duke_nukem_style.h -- shared colours, type and shapes for the Duke
 * Nukem menu, save states and launcher. */
#ifndef PSX_PORT_LOOK_DUKE_NUKEM_STYLE_H
#define PSX_PORT_LOOK_DUKE_NUKEM_STYLE_H

#include <string>
#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_michroma[];
extern "C" const unsigned port_menu_font_michroma_size;

namespace port_menu {
namespace duke_nukem {

constexpr int kWidth = 1280, kHeight = 720, kPixel = 2;
constexpr Color kBackground = 0x050805, kWall = 0x080C07, kWallLine = 0x10180D;
constexpr Color kRivet = 0x152011, kRingFill = 0x070B06, kRingLine = 0x132010;
constexpr Color kSign = 0x14240F, kText = 0x18B400, kYellow = 0xA8B800, kDim = 0x0F7400;
constexpr Color kPadOuter = 0x0B4D00, kPanel = 0x060A05;
constexpr Color kCross = 0x3CE8FF, kCircle = 0xFF3A2A, kSquare = 0xFF9C9C;
constexpr float kPageX = 48, kPageTop = 142, kPageWidth = 300, kPageHeight = 50, kPageStep = 60;
constexpr float kRowsX = 384, kRowsTop = 142, kRight = kWidth - kPageX, kRowHeight = 43;
constexpr float kHelpY = 606, kFooterTop = 642, kFooterHeight = 48;
constexpr float kBodySize = 21, kButtonSize = 24, kHelpSize = 20, kTextSpacing = 1;

struct Lettering {
    float size, weight = 1.5f, spacing = kTextSpacing, shadow = 3;
};

/* Lower-case letters stay as they are: the help line has them, all other texts go through upper(). */
const Font &font();
void draw_wall(Canvas &c, float width, float height);
void draw_radiation(Canvas &c, float x, float y, float radius, Color color);
void draw_big_sign(Canvas &c, float x, float y, float radius);
void draw_text(Canvas &c, const std::string &text, float x, float y, Lettering type, Color color,
               Align align = Align::Left);
void draw_title(Canvas &c, const std::string &title);
/* The help line: its last line keeps its place, the ones before it go above. */
void draw_help(Canvas &c, const std::string &text);
/* A button symbol on its oval ('x', 's' or 'o') and a word, from x on. */
void draw_button(Canvas &c, char kind, const char *word, float x, bool on = true);
float button_width(const char *word);

/* Where the three parts of a footer start: equal space before and after the middle one. */
struct Footer { float first, middle, last; };
Footer footer(float first_width, float middle_width, float last_width);

}  // namespace duke_nukem
}  // namespace port_menu
#endif
