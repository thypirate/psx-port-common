/* look_spider_man_launcher.cpp -- the launcher (and the setup launcher that
 * builds the game) in the style of the Spider-Man port's menu: purple
 * scanlines with webs in the corners, dark red boxes with a bright edge, the
 * wheel where a game without a cover has an empty slot. recomp-ui keeps the
 * launcher's pages and controls. */
#include "menu_looks.h"

#include <algorithm>
#include "look_spider_man_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::spider_man;

void theme(void *, LauncherTheme *t) {
    t->background = theme_colour(kBack);
    t->background2 = theme_colour(kBack);
    t->panel = theme_colour(kShadow, 0.82f);
    t->panel_hovered = theme_colour(kBand);
    t->control = theme_colour(kWheel);
    t->control_hovered = theme_colour(kBand);
    t->border = theme_colour(kEdge);
    t->accent = theme_colour(0x8A6CFF);  /* the ring of the wheel */
    t->accent_dim = theme_colour(kBand);
    t->accent_text = theme_colour(kWhite);
    t->accent2 = theme_colour(kWhite);
    t->text = theme_colour(kWhite);
    t->text_muted = theme_colour(kText);
    t->good = theme_colour(0x4FE36A);
    t->warn = theme_colour(0xF5B23C);
    t->focus_ring = theme_colour(kWhite);
    t->radius_sm = 0.0f;
    t->radius_lg = 0.0f;
    t->font_body = 14.0f;
    t->focus_ring_width = 3.0f;
    t->background_style = 0;
    t->scanlines = 0;
}

void background(Canvas &c, float width, float height) { draw_web(c, width, height); }

void cover(Canvas &c, float width, float height) {
    draw_lines(c, width, height);
    draw_wheel(c, width / 2, height / 2, std::min(width / 660, height / 560));
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_spider_man(void) {
    static RecompLauncherLook look;
    look.font = port_menu_font_kronaone;
    look.font_size = (int)port_menu_font_kronaone_size;
    look.small_caps = 1.0f;
    look.pixel = 2;
    look.margin = 28;
    look.border = 2.0f;
    look.theme = theme;
    look.background = launcher_picture<2, background>;
    look.cover = launcher_picture<2, cover>;
    return &look;
}
