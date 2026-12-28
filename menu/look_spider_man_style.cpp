/* look_spider_man_style.cpp -- see look_spider_man_style.h. Drawn here from
 * scratch; no game art. */
#include "look_spider_man_style.h"

#include <algorithm>
#include <cmath>
#include "menu_look.h"

namespace port_menu {
namespace spider_man {
namespace {

Color mix(Color a, Color b, float t) {
    Color out = 0;
    for (int s = 0; s <= 16; s += 8) {
        const float x = (float)((a >> s) & 255), y = (float)((b >> s) & 255);
        out |= (Color)std::lround(x + (y - x) * t) << s;
    }
    return out;
}

}  // namespace

void band(Canvas &c, float x, float y, float w, Color a, float at_a, Color b, float at_b) {
    c.shade(x, y, w, kRowHeight, [=](float px, float) {
        const float t = (px - x) / w;
        if (t < at_a) return Ink(a, t / at_a);
        if (t > at_b) return Ink(b, (1 - t) / (1 - at_b));
        return Ink(mix(a, b, (t - at_a) / (at_b - at_a)));
    });
    c.shade(x, y, w, kRowHeight, [=](float, float py) { return Ink(kBandScan, std::fmod(y + kRowHeight - py, 5.0f) < 2 ? 0.55f : 0); });
}

const Font &wide() { static const Font f(port_menu_font_kronaone, port_menu_font_kronaone_size, false); return f; }
const Font &plain() { static const Font f(port_menu_font_selawik_semibold, port_menu_font_selawik_semibold_size, false); return f; }

void words(Canvas &c, const std::string &text, float x, float y, float size, Color color, Align align) {
    TextStyle s;
    s.slant = kSlant;
    s.embolden = kWeight;
    c.text(wide(), upper(text), x + 3, y + 3, size, kShadow, s, align);
    c.text(wide(), upper(text), x, y, size, color, s, align);
}

void draw_lines(Canvas &c, float width, float height) {
    c.clear(kBack);
    c.shade(0, 0, width, height, [=](float, float y) { return Ink(kScan, std::fmod(height - y, 8.0f) < 3 ? 1.0f : 0.0f); });
}

void draw_web(Canvas &c, float width, float height) {
    draw_lines(c, width, height);
    for (const Contour &web : svg_path("M-10 -10H250L190 70 90 20 50 90-10 60zM1290-10H1040l60 80 100-50 40 70 50-30z"
                                       "M-10 730V640l70-30 40 60 90-40 40 100zM1290 730V640l-70-30-40 60-90-40-40 100z")) {
        Path corner = web.points;
        for (Point &p : corner) p = {p.x > 640 ? p.x + width - 1280 : p.x, p.y > 360 ? p.y + height - 720 : p.y};
        c.fill({corner}, kShadow);
        c.stroke(corner, true, 3, 0x5A1420);
    }
}

void draw_wheel(Canvas &c, float x, float y, float k) {
    const struct { const char *arms; Color c; float arm, ring; } layers[] = {
        {"M395 184L320 88l49 -38M347 243L238 190l27 -56M330 318L208 318l0 62M347 393L238 446l27 56M395 452L320 548l49 38"
         "M605 184L680 88l-49 -38M653 243L762 190l-27 -56M670 318L792 318l0 62M653 393L762 446l-27 56M605 452L680 548l-49 38",
         kEdge, 58, 76},
        {"M395 184L320 88l45.8 -35.5M347 243L238 190l25.3 -52.4M330 318L208 318l0.0 58.0M347 393L238 446l25.3 52.4M395 452L320 548l45.8 35.5"
         "M605 184L680 88l-45.8 -35.5M653 243L762 190l-25.3 -52.4M670 318L792 318l0.0 58.0M653 393L762 446l-25.3 52.4M605 452L680 548l-45.8 35.5",
         kWheel, 51, 69}};
    for (const auto &l : layers) {
        c.ring(x, y, 182 * k, l.ring * k, l.c);
        for (const Contour &arm : svg_path(l.arms)) {
            Path line = arm.points;
            for (Point &p : line) p = {x + (p.x - kCenterX) * k, y + (p.y - kCenterY) * k};
            c.fill({outline(line, l.arm * k)}, l.c);
        }
    }
    c.ellipse(x, y, 146 * k, 146 * k, [](float, float) { return 0x4640A4u; });
    c.ellipse(x, y, kHub * k, kHub * k, [](float, float) { return 0x3B3590u; });
    c.ring(x, y, kHub * k, 5, 0x8A6CFF);
}

void draw_foot(Canvas &c) {
    c.shade(0, kFootTop, 1280, kFootHeight, [](float x, float) {
        const float t = x / 1280;
        return t < 0.3f ? mix(kBack, kBand, t / 0.3f) : t > 0.7f ? mix(kBand, kBack, (t - 0.7f) / 0.3f) : kBand;
    });
    c.shade(0, kFootTop, 1280, kFootHeight, [](float, float y) {
        return Ink(kBandScan, std::fmod(kFootTop + kFootHeight - y, 5.0f) < 2 ? 0.55f : 0);
    });
}

void draw_help(Canvas &c, const std::string &text) {
    TextStyle help;
    help.embolden = kHelpWeight;
    help.spacing = kHelpSpacing;
    c.text(plain(), text, 40, kFootTop + kFootHeight * 0.5f, 20, kWhite, help);
}

void draw_key(Canvas &c, float x, float y) {
    c.ellipse(x, y, 15, 15, [](float, float) { return 0x171452u; });
    c.ring(x, y, 15, 2, 0x8A8AB8);
}

}  // namespace spider_man
}  // namespace port_menu
