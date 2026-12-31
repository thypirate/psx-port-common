/* look_road_rash_style.h -- shared colours, type and shapes for the Road Rash 3D menu, save states and launcher. */
#ifndef PSX_PORT_LOOK_ROAD_RASH_STYLE_H
#define PSX_PORT_LOOK_ROAD_RASH_STYLE_H

#include <string>
#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_courierprime_bold[], port_menu_font_yanonekaffeesatz_bold[];
extern "C" const unsigned port_menu_font_courierprime_bold_size, port_menu_font_yanonekaffeesatz_bold_size;

namespace port_menu {
namespace road_rash {

constexpr int kWidth = 1280, kHeight = 720, kPixel = 2;
constexpr Color kRed = 0xC24030, kNavRed = 0xBC3C2C, kAmber = 0xFFC02A, kYellow = 0xDCC63C;
constexpr Color kText = 0xBDB6DA, kWhite = 0xEFEAFF, kDim = 0x9C98B4, kOff = 0x4A4858;
constexpr Color kBox = 0xB4690E, kFrame = 0xF03A22, kWord = 0x1D1D28;
constexpr Color kCross = 0x86A8E8, kCircle = 0xE05A7A, kSquare = 0xE08AC8;
constexpr float kLeft = 96, kRight = 1184;
constexpr float kBodyTop = 142, kBodyBottom = 588;
constexpr float kNavY = 626, kHintY = 680;
constexpr float kRowSize = 44, kNavSize = 31, kHelpSize = 32, kHintSize = 30;

const Font &type();  /* titles and pages: a typewriter */
const Font &sans();  /* everything else: narrow and bold */

void draw_backdrop(Canvas &c, float width, float height);  /* flames on the left, a rev counter on the right */
void draw_flames(Canvas &c, float width, float height, float reach);
void draw_gauge(Canvas &c, float x, float y, float radius, float strength);
/* The header: the word huge and dark, and again as the title. */
void draw_header(Canvas &c, const std::string &word);
void draw_text(Canvas &c, const std::string &text, float x, float y, float size, Color color,
               Align align = Align::Left);
/* A typewriter word; lit: with the glow of the page that is chosen. */
void draw_type(Canvas &c, const std::string &text, float x, float y, float size, Color color, bool lit = false);
/* The help line: its last line keeps its place, the ones before it go above. */
void draw_help(Canvas &c, const std::string &text, float y, Color color);
/* "X = Select" from x on ('x', 's', 'o', or 'p' for L1 R1); gives back where it ends. */
float draw_hint(Canvas &c, char kind, const char *word, float x, bool on = true);
float hint_width(char kind, const char *word);

}  // namespace road_rash
}  // namespace port_menu
#endif
