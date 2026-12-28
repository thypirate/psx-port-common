/* look_syphon_filter_launcher.cpp -- the launcher (and the setup launcher that
 * builds the game) in the style of the Syphon Filter ports' menu: the metal
 * frame around the window, square boxes, Michroma small capitals, and the
 * scope where a game without a cover has an empty slot. recomp-ui keeps the
 * launcher's pages and controls. */
#include "menu_looks.h"

#include <algorithm>
#include "look_syphon_filter_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::syphon_filter;

void theme(void *, LauncherTheme *t) {
    t->background = t->background2 = theme_colour(0x000000);
    t->panel = theme_colour(0x000000, 0.72f);  /* the grid stays visible, the text readable */
    t->panel_hovered = theme_colour(kPageOn);
    t->control = theme_colour(0x07060F);
    t->control_hovered = theme_colour(kRowOn);
    t->border = theme_colour(0x5F6BD8);
    t->accent = theme_colour(kOutline);
    t->accent_dim = theme_colour(kRowOn);
    t->accent_text = theme_colour(kBright);
    t->accent2 = theme_colour(kBright);
    t->text = theme_colour(0xC2C9FF);
    t->text_muted = theme_colour(kText);
    t->good = theme_colour(0x4FE36A);
    t->warn = theme_colour(0xF5B23C);
    t->focus_ring = theme_colour(kBright);
    t->radius_sm = t->radius_lg = 0.0f;
    t->font_body = 16.0f;
    t->focus_ring_width = 3.0f;
    t->background_style = 0;
    t->scanlines = 0;
}

void cover(Canvas &c, float width, float height) {
    c.clear(0x000000);
    draw_grid(c, width, height);
    draw_scope(c, width / 2, height / 2, std::min(width, height) / 210.0f);
    c.frame(0, 0, width, height, 3, kScope);
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_syphon_filter(void) {
    static RecompLauncherLook look;
    look.font = port_menu_font_michroma;
    look.font_size = (int)port_menu_font_michroma_size;
    look.small_caps = 0.78f;
    look.pixel = kPixel;
    look.margin = 60;
    look.border = 2.0f;
    look.theme = theme;
    look.background = launcher_picture<kPixel, draw_frame>;
    look.cover = launcher_picture<kPixel, cover>;
    return &look;
}
