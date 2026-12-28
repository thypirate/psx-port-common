/* look_spider_man_style.h -- what the Spider-Man port's menu, save states and
 * launcher share: colours, fonts, scanlines, the wheel, bands and arms. */
#ifndef PSX_PORT_LOOK_SPIDER_MAN_STYLE_H
#define PSX_PORT_LOOK_SPIDER_MAN_STYLE_H

#include "menu_canvas.h"

extern "C" const unsigned char port_menu_font_kronaone[], port_menu_font_selawik_semibold[];
extern "C" const unsigned port_menu_font_kronaone_size, port_menu_font_selawik_semibold_size;

namespace port_menu {
namespace spider_man {

/* ---- tune here: 1280 x 720 design units, colours 0xRRGGBB ---- */
constexpr Color kWhite = 0xFFFFFF, kText = 0xAAA4F2, kShadow = 0x0C0836;
constexpr Color kBack = 0x1B1560, kScan = 0x120D45, kBandScan = 0x140E5A, kBand = 0x4A3AC4, kBandBright = 0x6A54E8;
constexpr Color kEdge = 0xA8380F, kWheel = 0x2C0505;
constexpr float kSlant = 0.25f, kWeight = 0.3f, kHelpWeight = 0.35f, kHelpSpacing = -0.15f;
constexpr float kRowHeight = 56, kPageWidth = 250, kPageSize = 23, kLabelSize = 19, kValueSize = 18;
constexpr float kCenterX = 500, kCenterY = 318, kBigSize = 30, kBigLine = 34.5f, kButtonWidth = 56, kButtonHeight = 48;
constexpr float kFootTop = 628, kFootHeight = 64, kHub = 136;
struct Slot { float x, y, w; };
constexpr Slot kPages[] = {{80, 60, 0}, {16, 162, 0}, {0, 290, 0}, {16, 418, 0}, {80, 520, 0}};
constexpr Slot kRows[] = {{690, 60, 540}, {764, 162, 466}, {784, 290, 446}, {764, 418, 466}, {690, 520, 540}};
constexpr size_t kArms = 5;

const Font &wide();
const Font &plain();
/* Slanted capitals over a hard shadow. */
void words(Canvas &c, const std::string &text, float x, float y, float size, Color color, Align align);
/* A glowing band that fades out at both ends, with dark lines across. */
void band(Canvas &c, float x, float y, float w, Color a, float at_a, Color b, float at_b);
/* Purple scanlines; draw_web adds torn webs in the corners. */
void draw_lines(Canvas &c, float width, float height);
void draw_web(Canvas &c, float width, float height);
/* The wheel with its hooked arms; k is its size. */
void draw_wheel(Canvas &c, float x, float y, float k);
/* The band along the bottom, with a line of help. */
void draw_foot(Canvas &c);
void draw_help(Canvas &c, const std::string &text);
/* The dark disc a controller button is drawn on. */
void draw_key(Canvas &c, float x, float y);

}  // namespace spider_man
}  // namespace port_menu
#endif
