/* look_duke_nukem_style.cpp -- see look_duke_nukem_style.h. */
#include "look_duke_nukem_style.h"

#include <cmath>
#include <vector>
#include "menu_look.h"

namespace port_menu {
namespace duke_nukem {
namespace {

constexpr float kPi = 3.14159265358979323846f;

void ellipse_fill(Canvas &c, float x, float y, float rx, float ry, Color color) {
    c.ellipse(x, y, rx, ry, [color](float, float) { return Ink(color); });
}

void ellipse_line(Canvas &c, float x, float y, float rx, float ry, float width, Color color) {
    Path p;
    for (int degree = 0; degree < 360; degree += 5) {
        const float angle = (float)degree * kPi / 180.0f;
        p.push_back({x + rx * std::cos(angle), y + ry * std::sin(angle)});
    }
    c.stroke(p, true, width, color);
}

void pad_symbol(Canvas &c, char kind, float x, float y, Color color) {
    if (kind == 'x') {
        c.stroke({{x - 9, y - 7}, {x + 9, y + 7}}, false, 4, color);
        c.stroke({{x + 9, y - 7}, {x - 9, y + 7}}, false, 4, color);
    } else if (kind == 's') {
        c.stroke({{x - 10, y - 8}, {x + 10, y - 8}, {x + 10, y + 8}, {x - 10, y + 8}}, true, 4, color);
    } else {
        ellipse_line(c, x, y, 12, 9, 4, color);
    }
}

}  // namespace

const Font &font() {
    static const Font f(port_menu_font_michroma, port_menu_font_michroma_size, false);
    return f;
}

void draw_wall(Canvas &c, float width, float height) {
    c.clear(kBackground);
    int row = 0;
    for (float y = 0; y < height; y += 180, ++row) {
        const float offset = row % 2 ? -160.0f : 0.0f;
        for (float x = offset; x < width; x += 320) {
            c.rect(x + 3, y + 3, 314, 174, kWall);
            c.frame(x + 3, y + 3, 314, 174, 3, kWallLine);
            for (float dx : {18, 302})
                for (float dy : {18, 162}) ellipse_fill(c, x + dx, y + dy, 4, 4, kRivet);
        }
    }
}

void draw_radiation(Canvas &c, float x, float y, float radius, Color color) {
    std::vector<Path> blades;
    for (float start : {60.0f, 180.0f, 300.0f}) {
        Path blade;
        auto arc = [&](float r, float from, float step) {
            for (int i = 0; i <= 20; ++i) {
                const float angle = (from + i * step) * kPi / 180.0f;
                blade.push_back({x + r * std::cos(angle), y + r * std::sin(angle)});
            }
        };
        arc(radius, start, 3);
        arc(radius * 0.3f, start + 60, -3);
        blades.push_back(std::move(blade));
    }
    c.fill(blades, color);
    ellipse_fill(c, x, y, radius * 0.2f, radius * 0.2f, color);
}

void draw_big_sign(Canvas &c, float x, float y, float radius) {
    const float ring = radius * 1.13f;
    ellipse_fill(c, x, y, ring, ring, kRingFill);
    c.ring(x, y, ring, radius * 0.05f, kRingLine);
    draw_radiation(c, x, y, radius, kSign);
}

void draw_text(Canvas &c, const std::string &text, float x, float y, Lettering type, Color color, Align align) {
    TextStyle style;
    style.embolden = type.weight;
    style.spacing = type.spacing;
    style.snap = false;
    c.text(font(), text, x + type.shadow, y + type.shadow, type.size, 0x000000, style, align);
    c.text(font(), text, x, y, type.size, color, style, align);
}

void draw_title(Canvas &c, const std::string &title) {
    draw_text(c, title, kWidth / 2, 70, {46, 2.4f, 4, 4}, kYellow, Align::Center);
}

void draw_help(Canvas &c, const std::string &text) {
    /* wrap() does not count letter spacing, so its width is less than the 1184 units there are. */
    const std::vector<std::string> lines = wrap(font(), text, kHelpSize, 1090);
    for (size_t i = 0; i < lines.size(); ++i)
        draw_text(c, lines[i], kPageX, kHelpY - 28.0f * (float)(lines.size() - i - 1), {kHelpSize, 0.7f}, kYellow);
}

void draw_button(Canvas &c, char kind, const char *word, float x, bool on) {
    const float y = kFooterTop + kFooterHeight * 0.5f;
    ellipse_fill(c, x + 26, y, 25, 17, kPadOuter);
    if (on) ellipse_fill(c, x + 26, y, 20, 13, kDim);  /* off: a dark oval, or the dim symbol would vanish */
    pad_symbol(c, kind, x + 26, y, !on ? kDim : kind == 'x' ? kCross : kind == 's' ? kSquare : kCircle);
    draw_text(c, word, x + 60, y, {kButtonSize}, on ? kText : kDim);
}

float button_width(const char *word) { return 60 + font().width(word, kButtonSize, kTextSpacing); }

Footer footer(float first_width, float middle_width, float last_width) {
    const float left = kPageX, right = kRight;
    const float gap = (right - left - first_width - middle_width - last_width) * 0.5f;
    return {left, left + first_width + gap, right - last_width};
}

}  // namespace duke_nukem
}  // namespace port_menu
