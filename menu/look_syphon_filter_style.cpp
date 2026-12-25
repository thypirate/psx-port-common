/* look_syphon_filter_style.cpp -- see look_syphon_filter_style.h. Drawn here
 * from scratch; no game art. */
#include "look_syphon_filter_style.h"

#include <algorithm>

namespace port_menu {
namespace syphon_filter {
namespace {

const std::vector<Path> kPanel = {{{48, 14}, {760, 14}, {790, 34}, {828, 66}, {828, 646}, {786, 704}, {470, 704}, {446, 686},
                                   {60, 686}, {18, 646}, {18, 560}, {46, 530}, {46, 300}, {18, 268}, {18, 44}},
                                  {{96, 44}, {76, 70}, {76, 640}, {96, 664}, {772, 664}, {800, 630}, {800, 64}, {780, 44}}};
const std::vector<Path> kScopeFrame = {{{828, 44}, {1064, 44}, {1090, 14}, {1216, 14}, {1260, 58}, {1260, 304}, {1216, 346},
                                        {1080, 346}, {1056, 324}, {880, 324}, {828, 380}},
                                       {{856, 60}, {856, 292}, {868, 304}, {1196, 304}, {1216, 290}, {1216, 76}, {1200, 60}}};

Color grid_colour(float x, float y) {
    const float gx = x - 44.0f * (float)(int)(x / 44.0f), gy = y - 44.0f * (float)(int)(y / 44.0f);
    return gx < 1.5f || gy < 1.5f ? kGrid : (Color)0x000000;
}

Color metal(float x, float y) {
    static const FractalNoise noise(8, 1);
    const float n = noise.at(x, y, 0.012f, 0.05f, 3);
    auto level = [](float v) { return (Color)(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f); };
    return level(0.22f) << 16 | level(1.5f * n - 0.42f) << 8 | level(1.05f - 0.9f * n);
}

}  // namespace

const Font &font() {
    static const Font f(port_menu_font_michroma, port_menu_font_michroma_size);
    return f;
}

void draw_scope(Canvas &c, float x, float y, float k) {
    c.ring(x, y, 76 * k, 5, kScope);
    c.ring(x, y, 42 * k, 3, kScope);
    for (float side : {-1.0f, 1.0f}) {
        c.rect(x - 2.5f, y + (side * 64 - 26) * k, 5, 52 * k, kScope);
        c.rect(x + (side * 64 - 26) * k, y - 2.5f, 52 * k, 5, kScope);
        c.rect(x + side * 42 * k - 1.5f, y - 6, 3, 12, kScopeFine);
        c.rect(x + side * 56 * k - 1.5f, y - 6, 3, 12, kScopeFine);
    }
    c.rect(x - 1.5f, y - 22 * k, 3, 44 * k, kScopeFine);
    c.rect(x - 22 * k, y - 1.5f, 44 * k, 3, kScopeFine);
}

void draw_background(Canvas &c, bool scope) {
    c.clear(0x000000);
    c.fill({kPanel[1]}, grid_colour);
    c.fill({kScopeFrame[1]}, grid_colour);
    c.fill(kPanel, metal);
    c.fill(kScopeFrame, metal);
    for (const Path &p : kPanel) c.stroke(p, true, 2.5f, kOutline);
    c.stroke(kScopeFrame[0], false, 2.5f, kOutline);  /* open where it meets the panel */
    c.stroke(kScopeFrame[1], true, 2.5f, kOutline);
    c.rect(34.75f, 300, 2.5f, 226, kOutline);
    c.rect(30, 698.75f, 410, 2.5f, kOutline);
    c.rect(840, 26.75f, 230, 2.5f, kOutline);
    if (scope) draw_scope(c, kScopeX, kScopeY);
}

void draw_grid(Canvas &c, float width, float height) {
    c.fill({{{0, 0}, {width, 0}, {width, height}, {0, height}}}, grid_colour);
}

void draw_frame(Canvas &c, float width, float height) {
    const float w = width, h = height, step = w * 0.55f, notch = h * 0.4f;
    const std::vector<Path> frame = {
        {{40, 10}, {w - 72, 10}, {w - 42, 28}, {w - 10, 60}, {w - 10, h - 72}, {w - 50, h - 10}, {step, h - 10}, {step - 24, h - 26},
         {48, h - 26}, {10, h - 64}, {10, h - 150}, {28, h - 180}, {28, notch}, {10, notch - 30}, {10, 40}},
        {{60, 34}, {44, 52}, {44, h - 66}, {60, h - 46}, {w - 62, h - 46}, {w - 38, h - 74}, {w - 38, 52}, {w - 54, 34}}};
    c.clear(0x000000);
    draw_grid(c, w, h);
    /* Outside the frame stays black. */
    c.fill({{{-4, -4}, {w + 4, -4}, {w + 4, h + 4}, {-4, h + 4}}, frame[0]}, (Color)0x000000);
    c.fill(frame, metal);
    for (const Path &p : frame) c.stroke(p, true, 2.5f, kOutline);
    c.rect(18, notch + 4, 2.5f, h - 188 - notch, kOutline);
    c.rect(24, h - 14, step - 60, 2.5f, kOutline);
}

void arrow(Canvas &c, float x, float y, float dx, float dy, Color color) {
    if (dx != 0) c.fill({{{x - dx * 5, y - 8}, {x - dx * 5, y + 8}, {x + dx * 5, y}}}, color);
    else c.fill({{{x - 8, y - dy * 5}, {x + 8, y - dy * 5}, {x, y + dy * 5}}}, color);
}

void scroll_arrows(Canvas &c, size_t first, size_t shown, size_t count) {
    if (first > 0) arrow(c, 788, kRowsTop + 10, 0, -1, kBright);
    if (first + shown < count) arrow(c, 788, kRowsTop + kRowStep * (float)shown - (kRowStep - kRowHeight) - 10, 0, 1, kBright);
}

void help_text(Canvas &c, const Font &f, const std::string &text, float bottom, Color color) {
    float y = bottom + kHelpGap + kHelpLine * 0.5f;
    std::string line;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find(' ', at), text.size());
        const std::string word = text.substr(at, end - at), next = line.empty() ? word : line + " " + word;
        if (!line.empty() && f.width(next, kHelpSize) > kHelpWidth) {
            c.text(f, line, kLeft + kIndent, y, kHelpSize, kStroke, color);
            y += kHelpLine;
            line = word;
        } else {
            line = next;
        }
        at = end + 1;
    }
    if (!line.empty()) c.text(f, line, kLeft + kIndent, y, kHelpSize, kStroke, color);
}

void box(Canvas &c, const Font &f, const std::string &text, float top, float height, Color color, Color fill) {
    c.rect(kPagesX, top, kPageWidth, height, fill);
    c.frame(kPagesX, top, kPageWidth, height, 3, color);
    c.text(f, text, kPagesX + kPageWidth * 0.5f, top + height * 0.5f, kPageSize, kStroke, color, Align::Center);
}

}  // namespace syphon_filter
}  // namespace port_menu
