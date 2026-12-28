/* look_circuit_breakers_style.cpp -- see look_circuit_breakers_style.h. Drawn
 * here from scratch; no game art. */
#include "look_circuit_breakers_style.h"

#include <algorithm>
#include <cmath>
#include "menu_look.h"

namespace port_menu {
namespace circuit_breakers {
namespace {

/* The light around a disc: its shape, blurred. One quarter is enough. */
class Glow {
public:
    enum { W = 140, H = 100 };
    Glow() : a_((size_t)(W * H)) {
        const int reach = (int)(kGlow * 3);
        std::vector<float> kernel((size_t)(2 * reach + 1)), wide((size_t)(W * H));
        float sum = 0;
        for (int i = -reach; i <= reach; ++i) sum += kernel[(size_t)(i + reach)] = std::exp(-(float)(i * i) / (2 * kGlow * kGlow));
        auto inside = [](int x, int y) {
            const float u = ((float)x + 0.5f) / kDiscRx, v = ((float)y + 0.5f) / kDiscRy;
            return u * u + v * v < 1 ? 1.0f : 0.0f;
        };
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int i = -reach; i <= reach; ++i) wide[at(x, y)] += kernel[(size_t)(i + reach)] / sum * inside(x + i, y);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                for (int i = -reach; i <= reach; ++i) {
                    const int from = y + i < 0 ? -1 - y - i : y + i;
                    if (from < H) a_[at(x, y)] += kernel[(size_t)(i + reach)] / sum * wide[at(x, from)];
                }
    }
    float operator()(float dx, float dy) const {
        const int x = (int)std::fabs(dx), y = (int)std::fabs(dy);
        return x < W && y < H ? a_[at(x, y)] : 0;
    }

private:
    static size_t at(int x, int y) { return (size_t)(y * W + x); }
    std::vector<float> a_;
};

}  // namespace

const Font &heavy() { static const Font f(port_menu_font_oxanium_extrabold, port_menu_font_oxanium_extrabold_size, false); return f; }
const Font &medium() { static const Font f(port_menu_font_oxanium_semibold, port_menu_font_oxanium_semibold_size, false); return f; }

void words(Canvas &c, const Font &f, const std::string &text, float x, float y, float size, Color color, float shadow) {
    TextStyle s;
    s.embolden = &f == &medium() ? kHelpWeight : kWeight;
    if (shadow > 0) c.text(f, text, x + shadow, y + shadow, size, 0x000000, s, Align::Center);
    c.text(f, text, x, y, size, color, s, Align::Center);
}

Color floor_colour(float x, float y) {
    const float u = std::fmod(x, 16.0f), v = std::fmod(y, 10.0f);
    return (v < 2 && u < 9) || (v >= 5 && v < 7 && u >= 8) ? 0x43364Au : 0x2C2433u;
}

Color stripes(float x, float y) { return std::fmod((x + y) * 0.70710678f, 52.0f) < 26 ? 0xF0A800u : kBlack; }

void draw_arena(Canvas &c) {
    c.clear(0x0A0F2E);
    for (const Contour &p : svg_path("M0 470h210l-60 250H0zM1280 470h-210l60 250h150z")) c.fill({p.points}, 0xE8ECF2);
    for (const Contour &p : svg_path("M0 470h110L60 720H0zM1280 470h-110l50 250h60z")) c.fill({p.points}, 0x1C2B7C);
    static const char edge[] = "M500-20C480 60 380 80 270 140C150 206 90 280 110 360C140 470 320 480 372 640"
                               "M780-20C800 60 900 80 1010 140C1130 206 1190 280 1170 360C1140 470 960 480 908 640";
    const struct { const char *d; Color c; float width; } tubes[] = {
        {edge, 0x0B3436, 150},
        {"M452-20C432 40 340 50 236 108C100 184 40 270 62 370C96 500 270 510 316 640"
         "M828-20C848 40 940 50 1044 108C1180 184 1240 270 1218 370C1184 500 1010 510 964 640", 0x1D6F6B, 34},
        {"M446-20C426 34 334 44 230 102C94 178 32 268 54 370M834-20C854 34 946 44 1050 102C1186 178 1248 268 1226 370", 0x5FB5AB, 7}};
    for (const auto &t : tubes)
        for (const Contour &p : svg_path(t.d)) c.stroke(p.points, false, t.width, t.c);

    const Path floor = svg_path("M500-20C480 60 380 80 270 140C150 206 90 280 110 360C140 470 320 480 372 640H908"
                                "C960 480 1140 470 1170 360C1190 280 1130 206 1010 140C900 80 800 60 780-20z")[0].points;
    c.fill({floor}, floor_colour);
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (Point p : floor) { x0 = std::min(x0, p.x); x1 = std::max(x1, p.x); y0 = std::min(y0, p.y); y1 = std::max(y1, p.y); }
    c.fill({floor}, [=](float x, float y) {
        const float t = std::hypot((x - x0) / (x1 - x0) - 0.5f, (y - y0) / (y1 - y0) - 0.45f) / 0.6f;
        return Ink(0x000000, 0.65f * std::min(1.0f, std::max(0.0f, (t - 0.5f) / 0.5f)));
    });
    c.stroke(floor, true, 12, 0xF0B400);
    for (const Contour &p : svg_path(edge)) c.stroke(p.points, false, 12, kBlack, 14, 22);

    c.rect(0, kBarTop, 1280, 5, kBlack);
    c.shade(0, kBarTop + 5, 1280, 131, [](float x, float y) { return stripes(x, y - kBarTop - 5); });
}

void draw_disc(Canvas &c, float x, float y, Color color, bool on) {
    static const Glow glow;
    c.shade(x - Glow::W, y - Glow::H, 2 * Glow::W, 2 * Glow::H, [&](float px, float py) { return Ink(color, glow(px - x, py - y)); });
    c.ellipse(x, y, kDiscRx, kDiscRy, [=](float, float) { return color; });
    c.ellipse(x, y, kDiscRx, kDiscRy, [=](float px, float py) {  /* light from above the middle */
        const float t = std::hypot((px - x) / 123.04f, (py - y + 9.4f) / 79.76f) / 0.65f;
        return Ink(kWhite, 0.4f * std::max(0.0f, 1 - t));
    });
    if (on) {
        Path ring;
        for (int k = 0; k < 96; ++k) {
            const float a = (float)k * 6.2831853f / 96;
            ring.push_back({x + (kDiscRx - kDiscRing * 0.5f) * std::cos(a), y + (kDiscRy - kDiscRing * 0.5f) * std::sin(a)});
        }
        c.stroke(ring, true, kDiscRing, kYellow);
    }
}

void draw_tile(Canvas &c, size_t place, const std::string &number, const std::string &word, bool on) {
    const float x = kTileX + kTileStep * (float)place, mid = x + kTileWidth * 0.5f;
    c.rounded(x, kTilesTop, kTileWidth, kTileHeight, {4, 4, 4, 4}, on ? kYellow : 0x1B1822u, 4, kBlack);
    words(c, heavy(), number, mid, kTilesTop + 39.5f, 52, on ? kBlack : kYellow);
    words(c, heavy(), word, mid, kTilesTop + 76.2f, 20, on ? kBlack : kYellow);
}

void draw_arrows(Canvas &c, const std::string &value) {
    const float half = heavy().width(value, kValueSize) * 0.5f + 8, left = kMiddleX - half - kArrowWidth + 13, right = kMiddleX + half + 13, top = kValueY - 15;
    c.fill({{{left + 23, top + 2}, {left + 23, top + 28}, {left + 3, top + 15}}}, kYellow);
    c.fill({{{right + 3, top + 2}, {right + 3, top + 28}, {right + 23, top + 15}}}, kYellow);
}

void draw_help(Canvas &c, const std::string &text) {
    const std::vector<std::string> help = wrap(medium(), text, kHelpSize, kHelpWidth, true);
    for (size_t i = 0; i < help.size(); ++i)
        words(c, medium(), help[i], kMiddleX, kHelpTop + kHelpLine * ((float)i + 0.5f), kHelpSize, kWhite, 2);
}

}  // namespace circuit_breakers
}  // namespace port_menu
