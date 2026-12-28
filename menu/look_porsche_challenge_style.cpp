/* look_porsche_challenge_style.cpp -- see look_porsche_challenge_style.h.
 * Drawn here from scratch; no game art. */
#include "look_porsche_challenge_style.h"

#include <algorithm>
#include <cmath>

namespace port_menu {
namespace porsche_challenge {

const Font &regular() { static const Font f(port_menu_font_kanit_semibolditalic, port_menu_font_kanit_semibolditalic_size, false); return f; }
const Font &medium() { static const Font f(port_menu_font_kanit_mediumitalic, port_menu_font_kanit_mediumitalic_size, false); return f; }
const Font &heavy() { static const Font f(port_menu_font_kanit_extrabolditalic, port_menu_font_kanit_extrabolditalic_size, false); return f; }
TextStyle weight(float w) { TextStyle s; s.embolden = w; return s; }

std::vector<Path> moved(const std::vector<Contour> &shape, float x, float y) {
    std::vector<Path> out;
    for (const Contour &c : shape) {
        out.push_back(c.points);
        for (Point &p : out.back()) { p.x += x; p.y += y; }
    }
    return out;
}

void draw_band(Canvas &c, float width, float top, float bottom) {
    /* A glow in the band: three colours out from a point right of the middle. */
    c.shade(0, top, width, bottom - top, [=](float x, float y) {
        const float t = std::hypot((x / width - 0.62f) / 0.75f, ((y - top) / (bottom - top) - 0.35f) / 0.75f);
        const Color stops[] = {0x1D3FA8, 0x0B1A5C, 0x03061C};
        const int i = t < 0.55f ? 0 : 1;
        const float k = std::min(1.0f, i ? (t - 0.55f) / 0.45f : t / 0.55f);
        Color out = 0;
        for (int s = 0; s <= 16; s += 8) {
            const float a = (float)((stops[i] >> s) & 255), b = (float)((stops[i + 1] >> s) & 255);
            out |= (Color)std::lround(a + (b - a) * k) << s;
        }
        return out;
    });
    const struct { const char *d; Color c; float width; } trails[] = {
        {"M1290 230C980 250 700 280 340 330S90 372 -10 392", 0x3F66E0, 5},
        {"M1290 262C1000 276 760 300 420 344S110 390 -10 414", 0x7FA2FF, 2},
        {"M1290 300C1040 306 820 320 520 356S130 412 -10 440", 0xC23A4C, 4}};
    for (const auto &t : trails) {
        Path line = svg_path(t.d)[0].points;
        for (Point &p : line) p = {p.x * width / 1280, top + (p.y - kBandTop) * (bottom - top) / (kBandBottom - kBandTop)};
        c.stroke(line, false, t.width, t.c);
    }
    c.rect(0, bottom - 30, width, 30, 0x060A24);
    c.rect(0, top - 1, width, 2, kLine);
    c.rect(0, bottom - 1, width, 2, kLine);
}

void draw_title(Canvas &c, const std::string &title) {
    const float y = 34 + 118 * 0.55f;
    TextStyle t;
    t.spacing = 2;
    c.text(heavy(), title, 90 + 14, y + 16, 118, 0x0D1F5C, t);
    c.text(heavy(), title, 90, y, 118, 0x000000, t);
    t.line = 3;
    c.text(heavy(), title, 90, y, 118, kYellow, t);
}

void draw_tab(Canvas &c, float top, const std::string &text, Color color) {
    static const std::vector<Contour> tab = svg_path("M-4 9H84Q92 9 92 18V28Q92 48 116 48H284Q308 48 308 25T284 2H-4");
    const std::vector<Path> shape = moved(tab, 0, top);
    c.fill(shape, kPill);
    c.stroke(shape[0], false, 2, kLine);
    c.text(regular(), text, kPageText, top + 25, kPageSize, color, weight());
}

void draw_pill(Canvas &c, float x, float y, float w, const std::string &text) {
    c.rounded(x, y, w, kBackHeight, {26, 26, 26, 26}, 0x000000, 2, kLine);
    c.text(regular(), text, x + w * 0.5f, y + 26, 28, kWhite, weight(), Align::Center);
}

float draw_button(Canvas &c, float x, float w, const std::string &text, Color color) {
    c.rounded(x, kBackY, w, kBackHeight, {26, 26, 26, 26}, 0x000000, 2, kLine);
    const float left = x + (w - 26 - 14 - regular().width(text, 28)) * 0.5f;
    c.text(regular(), text, left + 40, kBackY + 26, 28, color, weight());
    return left;
}

}  // namespace porsche_challenge
}  // namespace port_menu
