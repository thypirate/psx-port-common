/* look_porsche_challenge_launcher.cpp -- the launcher (and the setup launcher
 * that builds the game) in the style of the Porsche Challenge port's menu: the
 * night-blue band with its light trails, round thin-lined panels, Kanit.
 * recomp-ui keeps the launcher's pages and controls. */
#include "menu_looks.h"

#include <algorithm>
#include "look_porsche_challenge_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::porsche_challenge;

void theme(void *, LauncherTheme *t) {
    t->background = theme_colour(0x000000);
    t->background2 = theme_colour(0x000000);
    t->panel = theme_colour(kPill, 0.8f);
    t->panel_hovered = theme_colour(0x14235C);
    t->control = theme_colour(0x000000);
    t->control_hovered = theme_colour(0x1D3FA8);
    t->border = theme_colour(kLine);
    t->accent = theme_colour(kOn);
    t->accent_dim = theme_colour(0x1D3FA8);
    t->accent_text = theme_colour(kWhite);
    t->accent2 = theme_colour(kYellow);
    t->text = theme_colour(kWhite);
    t->text_muted = theme_colour(0xB9C0CC);
    t->good = theme_colour(kGreen);
    t->warn = theme_colour(kYellow);
    t->focus_ring = theme_colour(kOn);
    t->radius_sm = 16.0f;
    t->radius_lg = 20.0f;
    t->font_body = 21.0f;
    t->focus_ring_width = 3.0f;
    t->background_style = 0;
    t->scanlines = 0;
}

void background(Canvas &c, float width, float height) {
    c.clear(0x000000);
    draw_band(c, width, 106, height - 112);  /* its edges on the launcher's own two lines */
}

void cover(Canvas &c, float width, float height) {
    c.clear(0x000000);
    draw_band(c, width, 1, height - 1);
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_porsche_challenge(void) {
    static RecompLauncherLook look;
    look.font = port_menu_font_kanit_semibolditalic;
    look.font_size = (int)port_menu_font_kanit_semibolditalic_size;
    look.small_caps = 0;
    look.pixel = 2;
    look.margin = 28;
    look.border = 2.0f;
    look.theme = theme;
    look.background = launcher_picture<2, background>;
    look.cover = launcher_picture<2, cover>;
    return &look;
}
