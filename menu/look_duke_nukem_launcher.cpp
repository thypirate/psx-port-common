/* look_duke_nukem_launcher.cpp -- Duke Nukem launcher theme and pictures. */
#include "menu_looks.h"

#include <algorithm>
#include "look_duke_nukem_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::duke_nukem;

void theme(void *, LauncherTheme *t) {
    t->background = t->background2 = theme_colour(kBackground);
    t->panel = theme_colour(kPanel, 0.88f);
    t->panel_hovered = theme_colour(kPadOuter);
    t->control = theme_colour(0x0A1407);
    t->control_hovered = theme_colour(kPadOuter);
    t->border = theme_colour(kDim);
    t->accent = theme_colour(kDim);
    t->accent_dim = theme_colour(kPadOuter);
    t->accent_text = theme_colour(kYellow);
    t->accent2 = theme_colour(kYellow);
    t->text = theme_colour(kText);
    t->text_muted = theme_colour(0x129000);
    t->good = theme_colour(kText);
    t->warn = theme_colour(0xF5B23C);
    t->focus_ring = theme_colour(kYellow);
    t->radius_sm = t->radius_lg = 0;
    t->font_body = 16;
    t->focus_ring_width = 3;
    t->background_style = 0;
    t->scanlines = 0;
}

void launcher_background(Canvas &c, float width, float height) {
    draw_wall(c, width, height);
    const float side = std::min(width, height);
    draw_big_sign(c, width * 0.79f, height * 0.70f, side * 0.244f);
}

void empty_cover(Canvas &c, float width, float height) {
    c.clear(kPanel);
    const float radius = std::min(width, height) * 0.43f;
    const float x = width * 0.5f, y = height * 0.5f;
    draw_radiation(c, x, y, radius, kYellow);
    c.ring(x, y, radius * 1.096f, radius * 0.067f, kYellow);
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_duke_nukem(void) {
    static const RecompLauncherLook look = [] {
        RecompLauncherLook result{};
        result.font = port_menu_font_michroma;
        result.font_size = (int)port_menu_font_michroma_size;
        result.small_caps = 1;
        result.pixel = kPixel;
        result.margin = 48;
        result.border = 3;
        result.theme = theme;
        result.background = launcher_picture<kPixel, launcher_background>;
        result.cover = launcher_picture<kPixel, empty_cover>;
        return result;
    }();
    return &look;
}
