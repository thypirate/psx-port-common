/* look_circuit_breakers_launcher.cpp -- the launcher (and the setup launcher
 * that builds the game) in the style of the Circuit Breakers port's menu: the
 * arena floor inside a hazard edge, dark tiles, yellow for what is selected,
 * a disc where a game without a cover has an empty slot. recomp-ui keeps the
 * launcher's pages and controls. */
#include "menu_looks.h"

#include <algorithm>
#include "look_circuit_breakers_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::circuit_breakers;

void theme(void *, LauncherTheme *t) {
    t->background = theme_colour(0x2C2433);
    t->background2 = theme_colour(0x2C2433);
    t->panel = theme_colour(0x1B1822, 0.88f);
    t->panel_hovered = theme_colour(0x43364A);
    t->control = theme_colour(kBlack);
    t->control_hovered = theme_colour(0x43364A);
    t->border = theme_colour(0x1D6F6B);
    t->accent = theme_colour(kYellow);
    t->accent_dim = theme_colour(0xF0A800);
    t->accent_text = theme_colour(kYellow);
    t->accent2 = theme_colour(kYellow);
    t->text = theme_colour(kWhite);
    t->text_muted = theme_colour(kText);
    t->good = theme_colour(0x8FDC9E);
    t->warn = theme_colour(0xF0A800);
    t->focus_ring = theme_colour(kYellow);
    t->radius_sm = 4.0f;
    t->radius_lg = 4.0f;
    t->font_body = 17.0f;
    t->focus_ring_width = 3.0f;
    t->background_style = 0;
    t->scanlines = 0;
}

void background(Canvas &c, float width, float height) {
    const Path edge = {{12, 12}, {width - 12, 12}, {width - 12, height - 12}, {12, height - 12}};
    c.shade(0, 0, width, height, floor_colour);
    c.stroke(edge, true, 24, kBlack);
    c.shade(0, 0, width, height, [=](float x, float y) {
        return Ink(stripes(x, y), x < 20 || y < 20 || x > width - 20 || y > height - 20 ? 1.0f : 0.0f);
    });
}

void cover(Canvas &c, float width, float height) {
    c.shade(0, 0, width, height, floor_colour);
    draw_disc(c, width / 2, height / 2, kDiscs[0].c, true);
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_circuit_breakers(void) {
    static RecompLauncherLook look;
    look.font = port_menu_font_oxanium_semibold;
    look.font_size = (int)port_menu_font_oxanium_semibold_size;
    look.small_caps = 0;
    look.pixel = 2;
    look.margin = 36;
    look.border = 2.0f;
    look.theme = theme;
    look.background = launcher_picture<2, background>;
    look.cover = launcher_picture<2, cover>;
    return &look;
}
