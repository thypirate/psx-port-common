/* look_syphon_filter_launcher.cpp -- the launcher (and the setup launcher that
 * builds the game) in the style of the Syphon Filter ports' menu: the metal
 * frame around the window, square boxes, Michroma small capitals, and the
 * scope where a game without a cover has an empty slot. recomp-ui keeps the
 * launcher's pages and controls. */
#include "menu_looks.h"

#include <algorithm>
#include "common/launcher_look.h"
#include "common/launcher_theme.h"
#include "look_syphon_filter_style.h"

namespace {
using namespace port_menu;
using namespace port_menu::syphon_filter;

LngColor colour(Color c, float a = 1.0f) {
    return lng_rgba((float)(c >> 16 & 255) / 255.0f, (float)(c >> 8 & 255) / 255.0f, (float)(c & 255) / 255.0f, a);
}

void theme(void *, LauncherTheme *t) {
    t->background = t->background2 = colour(0x000000);
    t->panel = colour(0x000000, 0.72f);  /* the grid stays visible, the text readable */
    t->panel_hovered = colour(kPageOn);
    t->control = colour(0x07060F);
    t->control_hovered = colour(kRowOn);
    t->border = colour(0x5F6BD8);
    t->accent = colour(kOutline);
    t->accent_dim = colour(kRowOn);
    t->accent_text = colour(kBright);
    t->accent2 = colour(kBright);
    t->text = colour(0xC2C9FF);
    t->text_muted = colour(kText);
    t->good = colour(0x4FE36A);
    t->warn = colour(0xF5B23C);
    t->focus_ring = colour(kBright);
    t->radius_sm = t->radius_lg = 0.0f;
    t->font_body = 16.0f;
    t->focus_ring_width = 3.0f;
    t->background_style = 0;
    t->scanlines = 0;
}

int background(void *, unsigned *argb, int w, int h) {
    Canvas c(w, h, kPixel);
    draw_frame(c, (float)(w * kPixel), (float)(h * kPixel));
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

int cover(void *, unsigned *argb, int w, int h) {
    Canvas c(w, h, kPixel);
    const float width = (float)(w * kPixel), height = (float)(h * kPixel);
    c.clear(0x000000);
    draw_grid(c, width, height);
    draw_scope(c, width / 2, height / 2, std::min(width, height) / 210.0f);
    c.frame(0, 0, width, height, 3, kScope);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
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
    look.background = background;
    look.cover = cover;
    return &look;
}
