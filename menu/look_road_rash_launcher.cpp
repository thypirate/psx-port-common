/* look_road_rash_launcher.cpp -- Road Rash 3D launcher theme and pictures. */
#include "menu_looks.h"

#include <algorithm>
#include "look_road_rash_style.h"
#include "menu_launcher.h"

namespace {
using namespace port_menu;
using namespace port_menu::road_rash;

void theme(void *, LauncherTheme *t) {
    t->background = t->background2 = theme_colour(0x000000);
    t->panel = theme_colour(0x0C0B12, 0.88f);
    t->panel_hovered = theme_colour(0x2A1A08);
    t->control = theme_colour(0x17151F);
    t->control_hovered = theme_colour(0x3A240A);
    t->border = theme_colour(0x4A4858);
    t->accent = theme_colour(kBox);
    t->accent_dim = theme_colour(0x5A3508);
    t->accent_text = theme_colour(kWhite);
    t->accent2 = theme_colour(kAmber);
    t->text = theme_colour(kText);
    t->text_muted = theme_colour(0x8A86A2);
    t->good = theme_colour(0x5FD07A);
    t->warn = theme_colour(kYellow);
    t->focus_ring = theme_colour(kFrame);
    t->radius_sm = t->radius_lg = 0;
    t->font_body = 20;
    t->focus_ring_width = 3;
    t->background_style = 0;
    t->scanlines = 0;
}

void launcher_background(Canvas &c, float width, float height) {
    draw_backdrop(c, width, height);
    const float side = std::min(width, height);
    draw_gauge(c, width - side * 0.36f, height - side * 0.34f, side * 0.28f, 0.55f);
}

/* A road at night: two yellow lines run to a glow on the horizon. */
void empty_cover(Canvas &c, float width, float height) {
    c.clear(0x000000);
    const float x = width * 0.5f, horizon = height * 0.42f, down = height - horizon;
    c.ellipse(x, horizon, width * 0.55f, height * 0.40f, [&](float px, float py) {
        const float dx = (px - x) / (width * 0.55f), dy = (py - horizon) / (height * 0.40f);
        const float glow = std::max(0.0f, 1 - dx * dx - dy * dy);
        return Ink(0xB06A10, glow * glow * 0.9f);
    });
    c.rect(0, horizon, width, down, 0x07060A);
    const float far = width * 0.03f, near = width * 0.62f;
    c.fill({{{x - far, horizon}, {x + far, horizon}, {x + near, height}, {x - near, height}}}, 0x1C1B24);
    for (float side : {-1.0f, 1.0f}) {
        const float in = side * width * 0.022f, out = side * width * 0.062f;
        c.fill({{{x + in * 0.04f, horizon}, {x + out * 0.06f, horizon}, {x + out, height}, {x + in, height}}}, kAmber);
        const float edge = side * width;
        c.fill({{{x + edge * 0.026f, horizon}, {x + edge * 0.028f, horizon},
                 {x + edge * 0.525f, height}, {x + edge * 0.490f, height}}}, 0x9A98AC);
    }
}

}  // namespace

extern "C" const RecompLauncherLook *port_launcher_look_road_rash(void) {
    static const RecompLauncherLook look = [] {
        RecompLauncherLook result{};
        result.font = port_menu_font_yanonekaffeesatz_bold;
        result.font_size = (int)port_menu_font_yanonekaffeesatz_bold_size;
        result.small_caps = 0;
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
