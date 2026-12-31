/* look_road_rash_style.cpp -- see look_road_rash_style.h. */
#include "look_road_rash_style.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>
#include "menu_look.h"
#include "menu_states.h"

namespace port_menu {
namespace road_rash {
namespace {

constexpr float kDegree = 3.14159265358979323846f / 180.0f;

float clamp01(float v) { return std::min(1.0f, std::max(0.0f, v)); }
float smooth(float from, float to, float v) {
    const float t = clamp01((v - from) / (to - from));
    return t * t * (3 - 2 * t);
}
Color mix(Color a, Color b, float t) {
    Color out = 0;
    for (int shift : {16, 8, 0}) {
        const float x = (float)(a >> shift & 255), y = (float)(b >> shift & 255);
        out |= (Color)(x + (y - x) * t + 0.5f) << shift;
    }
    return out;
}

/* A word drawn once, large; how much ink is at a place in it, 0 to 1 across and down. */
struct Stencil {
    int width, height, left, top, right, bottom;
    std::vector<uint32_t> px;
    float at(float u, float v) const {
        const float fx = (float)left + u * (float)(right - left), fy = (float)top + v * (float)(bottom - top);
        const int x = (int)fx, y = (int)fy;
        if (u < 0 || u > 1 || v < 0 || v > 1 || x >= width || y >= height) return 0;
        return (float)(px[(size_t)(y * width + x)] & 255) / 255.0f;
    }
};
const Stencil &stencil(const std::string &word) {
    static std::map<std::string, Stencil> made;
    const auto known = made.find(word);
    if (known != made.end()) return known->second;
    const float size = 150;
    const int width = (int)type().width(word, size) + 40, height = 200;
    Canvas c(width, height, 1);
    c.clear(0);
    c.text(type(), word, 20, 100, size, 5, 0xFFFFFF);
    Stencil s{width, height, width, height, 0, 0, {}};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if ((c.pixels()[(size_t)(y * width + x)] & 255) > 128) {
                s.left = std::min(s.left, x); s.right = std::max(s.right, x + 1);
                s.top = std::min(s.top, y); s.bottom = std::max(s.bottom, y + 1);
            }
    s.px = std::move(c.pixels());
    return made.emplace(word, std::move(s)).first->second;
}

/* The word over the whole width, taller at both ends, with worn edges. */
void draw_big_word(Canvas &c, const std::string &word, float x, float y, float w, float h) {
    static const FractalNoise wear(21, 0);
    const Stencil &s = stencil(word);
    if (s.right <= s.left) return;
    c.shade(x, y, w, h, [&](float px, float py) {
        const float u = (px - x) / w, side = 2 * u - 1;
        const float tall = 0.80f + 0.20f * side * side;
        const float v = 0.5f + ((py - y) / h - 0.5f) / tall;
        const float ink = s.at(u, v) + (wear.at(px, py, 0.09f, 0.09f, 2) - 0.5f) * 0.9f;
        return Ink(kWord, smooth(0.40f, 0.60f, ink) * (s.at(u, v) > 0.02f ? 1.0f : 0.0f));
    });
}

void arc(Canvas &c, float x, float y, float radius, float from, float to, float width, Color color) {
    Path p;
    for (float a = from; a < to + 0.5f; a += 2)
        p.push_back({x + radius * std::cos(a * kDegree), y + radius * std::sin(a * kDegree)});
    c.stroke(p, false, width, color);
}

}  // namespace

const Font &type() {
    static const Font f(port_menu_font_courierprime_bold, port_menu_font_courierprime_bold_size, false);
    return f;
}
const Font &sans() {
    static const Font f(port_menu_font_yanonekaffeesatz_bold, port_menu_font_yanonekaffeesatz_bold_size, false);
    return f;
}

void draw_flames(Canvas &c, float width, float height, float reach) {
    static const FractalNoise sway(5, 0), tongue(12, 1), body(31, 2);
    c.shade(0, 0, width, height, [&](float x, float y) {
        const float bend = (sway.at(x, y, 0.0060f, 0.0045f, 4) - 0.5f) * 200;
        const float streak = 1 - std::fabs(tongue.at(x + bend, y, 0.0240f, 0.0050f, 5) - 0.5f) * 4.2f;
        const float mass = smooth(0.40f, 0.62f, body.at(x + bend * 0.7f, y, 0.0100f, 0.0052f, 5));
        const float edge = 1 - smooth(reach * 0.40f, reach, x + bend * 0.8f);
        const float heat = edge * mass * (0.30f + 0.70f * std::pow(clamp01(streak), 2.2f));
        const Color color = heat < 0.45f ? mix(0x000000, 0x4A3404, heat / 0.45f)
                                         : mix(0x4A3404, 0x9A7612, (heat - 0.45f) / 0.55f);
        return Ink(color, heat > 0.01f ? 1.0f : 0.0f);
    });
}

void draw_gauge(Canvas &c, float x, float y, float radius, float strength) {
    const auto shade = [strength](Color color) { return mix(0x000000, color, strength); };
    c.ellipse(x, y, radius, radius, [&](float px, float py) {
        const float d = std::hypot(px - x, py - y) / radius;
        const float rim = smooth(0.90f, 0.93f, d) * (1 - smooth(0.97f, 1.0f, d));
        const float light = clamp01(0.55f - 0.45f * ((px - x) + (py - y)) / radius);
        return Ink(mix(shade(mix(0x15151C, 0x2A2A36, light)), shade(mix(0x4A4A58, 0xB4B4C8, light)), rim));
    });
    /* 0 to 15, clockwise from the lower left; the last fifth is red */
    for (int i = 0; i <= 75; ++i) {
        const float a = (140 + 260.0f * (float)i / 75) * kDegree, cs = std::cos(a), sn = std::sin(a);
        const bool big = i % 5 == 0;
        const float in = radius * (big ? 0.77f : 0.82f), out = radius * 0.87f;
        c.stroke({{x + in * cs, y + in * sn}, {x + out * cs, y + out * sn}}, false, radius * (big ? 0.016f : 0.008f),
                 shade(i >= 60 ? 0xB03020 : 0xA8A8B8));
        if (i % 25 == 0) {
            const float at = radius * 0.62f;
            draw_text(c, std::to_string(i / 5), x + at * cs, y + at * sn, radius * 0.24f, shade(0xB8B8C8),
                      Align::Center);
        }
    }
    arc(c, x, y, radius * 0.87f, 348, 400, radius * 0.014f, shade(0xB03020));
    const float a = 262 * kDegree, cs = std::cos(a), sn = std::sin(a), wide = radius * 0.024f;
    c.fill({{{x + radius * 0.80f * cs, y + radius * 0.80f * sn}, {x - wide * sn, y + wide * cs},
             {x - radius * 0.14f * cs, y - radius * 0.14f * sn}, {x + wide * sn, y - wide * cs}}}, shade(0xD84028));
    c.ellipse(x, y, radius * 0.075f, radius * 0.075f, [&](float, float) { return Ink(shade(0x606070)); });
}

void draw_backdrop(Canvas &c, float width, float height) {
    c.clear(0x000000);
    draw_flames(c, width, height, 400);
}

void draw_text(Canvas &c, const std::string &text, float x, float y, float size, Color color, Align align) {
    TextStyle style;
    style.spacing = size * 0.03f;
    style.snap = false;
    c.text(sans(), text, x + 3, y + 3, size, 0x000000, style, align);
    c.text(sans(), text, x, y, size, color, style, align);
}

void draw_type(Canvas &c, const std::string &text, float x, float y, float size, Color color, bool lit) {
    TextStyle style;
    style.snap = false;
    style.embolden = 0.8f;
    TextStyle soft = style;
    soft.blur = lit ? 9.0f : 5.0f;
    soft.alpha = lit ? 0.75f : 0.9f;
    c.text(type(), text, x, y, size, lit ? 0xB86400 : 0x000000, soft);
    c.text(type(), text, x, y, size, color, style);
}

void draw_header(Canvas &c, const std::string &word) {
    draw_big_word(c, word, 28, 30, kWidth - 56, 106);
    draw_type(c, word + ":", kLeft, 92, 58, kRed);
}

void draw_help(Canvas &c, const std::string &text, float y, Color color) {
    const std::vector<std::string> lines = wrap(sans(), text, kHelpSize, 960);
    for (size_t i = 0; i < lines.size(); ++i)
        draw_text(c, lines[i], kLeft, y - 34.0f * (float)(lines.size() - i - 1), kHelpSize, color);
}

float hint_width(char kind, const char *word) {
    const float mark = kind == 'p' ? sans().width("L1 R1", kHintSize, kHintSize * 0.03f) : 22.0f;
    return mark + 8 + sans().width(std::string("= ") + word, kHintSize, kHintSize * 0.03f);
}

float draw_hint(Canvas &c, char kind, const char *word, float x, bool on) {
    const float end = x + hint_width(kind, word);
    float at = x + 30;
    if (kind == 'p') {
        draw_text(c, "L1 R1", x, kHintY, kHintSize, kYellow);
        at = x + hint_width(kind, word) - sans().width(std::string("= ") + word, kHintSize, kHintSize * 0.03f);
    } else {
        pad_symbol(c, kind, x + 11, kHintY, !on ? kOff : kind == 'x' ? kCross : kind == 's' ? kSquare : kCircle);
    }
    draw_text(c, std::string("= ") + word, at, kHintY, kHintSize, on ? kDim : kOff);
    return end;
}

}  // namespace road_rash
}  // namespace port_menu
