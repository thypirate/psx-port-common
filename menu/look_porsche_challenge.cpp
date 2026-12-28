/* look_porsche_challenge.cpp -- the Porsche Challenge port's in-game menu: an
 * outlined title, a night-blue band with light trails, pages and rows as
 * pills joined by thin lines. Drawn here from scratch; no game art. */
#include "look_porsche_challenge_style.h"
#include "menu_look.h"
#include "menu_looks.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace port_menu;
using namespace port_menu::porsche_challenge;

/* ---- tune here ---- */
constexpr float kPageRight = 310, kLabelWidth = 380, kValueX = 784, kValueWidth = 340;
constexpr float kPrevX = 798, kNextX = 1078, kArrowTop = 12, kArrowZone = 58;  /* the 32 x 20 arrows */
constexpr float kBackX = 990, kBackWidth = 200;

void background(Canvas &c) {
    c.clear(0x000000);
    draw_band(c, 1280, kBandTop, kBandBottom);
    draw_pill(c, 930, 164, 260, "game menu");
    const float left = draw_button(c, kBackX, kBackWidth, "back"), top = kBackY + 14;
    c.stroke({{left + 13, top + 3}, {left + 23, top + 21}, {left + 3, top + 21}}, true, 3, kGreen);
}

size_t first_row(const State &s) { return s.row >= kRowsShown ? s.row - kRowsShown + 1 : 0; }

void draw(Canvas &c, const State &s) {
    if (s.page < s.pages.size()) draw_title(c, lower(s.pages[s.page]));
    for (size_t i = 0; i < s.pages.size(); ++i) draw_tab(c, kPagesTop + kStep * (float)i, lower(s.pages[i]), i == s.page ? kOn : kWhite);
    static const std::vector<Contour> previous = svg_path("M13 2L2 10l9 8v-5h17l2-6H12z"), next = svg_path("M21 2l9 8-11 8v-5H2l2-6h16z");
    TextStyle glow, shade;
    glow.blur = 2;
    shade.blur = 1;
    const size_t first = first_row(s);
    for (size_t i = 0; i < std::min(kRowsShown, s.rows.size()); ++i) {
        const Row &r = s.rows[first + i];
        const float top = kPagesTop + kStep * (float)i, mid = top + 25;
        const Color color = s.in_page && first + i == s.row ? kOn : kWhite;
        const std::string label = lower(r.label);
        c.rect(kLabelX + kLabelWidth, mid - 1, kValueX - kLabelX - kLabelWidth, 2, kLine);
        c.rect(kValueX + kValueWidth, mid - 1, 1280 - kValueX - kValueWidth, 2, kLine);
        c.rounded(kLabelX, top, kLabelWidth, kHeight, {25, 8, 25, 25}, {kPill, kPillAlpha}, 2, kLine);
        c.text(regular(), label, kLabelX + 30, mid + 2, kTextSize, 0x000000, shade);
        c.text(regular(), label, kLabelX + 30, mid, kTextSize, 0x000000, glow);
        c.text(regular(), label, kLabelX + 30, mid, kTextSize, color, weight());
        c.rounded(kValueX, top, kValueWidth, kHeight, {8, 25, 25, 25}, {kPill, kPillAlpha}, 2, kLine);
        c.text(regular(), r.action ? "select" : lower(r.value), kValueX + kValueWidth * 0.5f, mid, kTextSize, color, weight(), Align::Center);
        if (r.action) continue;
        c.stroke(moved(previous, kPrevX, top + kArrowTop)[0], true, 2, kOn);
        c.stroke(moved(next, kNextX, top + kArrowTop)[0], true, 2, kOn);
    }
    const std::vector<std::string> help = wrap(medium(), help_line(s), 23, 800);
    for (size_t i = 0; i < help.size(); ++i)
        c.text(medium(), help[i], 90, 624 + 23 * 1.35f * ((float)i + 0.5f), 23, kWhite, weight(kHelpWeight));
}

int hit(const State &s, float x, float y, int *index) {
    if (x >= kBackX && x < kBackX + kBackWidth && y >= kBackY && y < kBackY + kBackHeight) return RECOMP_UI_PSX_MENU_HIT_BACK;
    const int i = (int)std::floor((y - kPagesTop) / kStep);
    if (y < kPagesTop || y - kPagesTop - kStep * (float)i >= kHeight) return RECOMP_UI_PSX_MENU_HIT_NONE;
    if (x < kPageRight) {
        if ((size_t)i >= s.pages.size()) return RECOMP_UI_PSX_MENU_HIT_NONE;
        *index = i;
        return RECOMP_UI_PSX_MENU_HIT_PAGE;
    }
    const size_t row = first_row(s) + (size_t)i;
    if (x < kLabelX || x >= kValueX + kValueWidth || i >= (int)kRowsShown || row >= s.rows.size()) return RECOMP_UI_PSX_MENU_HIT_NONE;
    *index = (int)row;
    if (x < kValueX) return RECOMP_UI_PSX_MENU_HIT_ROW;
    if (s.rows[row].action || x >= kValueX + kValueWidth - kArrowZone) return RECOMP_UI_PSX_MENU_HIT_NEXT;
    return x < kValueX + kArrowZone ? RECOMP_UI_PSX_MENU_HIT_PREVIOUS : RECOMP_UI_PSX_MENU_HIT_ROW;
}

const Painting kPainting = {1280, 720, 2, background, draw, hit};

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_porsche_challenge(const RecompUiPsxMenuRow *game_rows, int count) {
    return make_look(kPainting, game_rows, count);
}
