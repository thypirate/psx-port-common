/* look_spider_man.cpp -- the Spider-Man port's in-game menu: a wheel with
 * hooked arms on purple scanlines, pages on its left arms, rows on its right
 * arms, the current value in the middle. Drawn here from scratch; no game
 * art. */
#include "look_spider_man_style.h"
#include "menu_look.h"
#include "menu_looks.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace port_menu;
using namespace port_menu::spider_man;

constexpr float kResumeX = 1048;

/* The arm a row sits on: fewer rows use the middle ones. */
const Slot *row_slot(size_t count, size_t shown) {
    const size_t skip = count == 1 ? 2 : count == 3 ? 1 : 0;
    return shown + skip < kArms ? &kRows[shown + skip] : nullptr;
}
size_t first_row(const State &s) { return s.row >= kArms ? s.row - kArms + 1 : 0; }

void background(Canvas &c) {
    draw_web(c, 1280, 720);
    draw_wheel(c, kCenterX, kCenterY, 1);
    draw_foot(c);
    const float y = kFootTop + kFootHeight * 0.5f, icon = 1228 - wide().width("RESUME", 22) - 12 - 17;
    draw_key(c, icon, y);
    c.ring(icon, y, 7, 3, 0xFF8A7A);
    words(c, "Resume", 1228, y, 22, kWhite, Align::Right);
}

/* The middle: the value, and its two buttons under it. */
struct Middle { std::vector<std::string> lines; float top, buttons; bool step; };
Middle middle(const State &s) {
    Middle m{{}, 0, 0, false};
    if (!s.in_page || s.row >= s.rows.size()) return m;
    const Row &r = s.rows[s.row];
    m.step = !r.action;
    m.lines = wrap(wide(), upper(r.action ? "Select" : r.value), kBigSize, 230);
    const float text = kBigLine * (float)m.lines.size();
    m.top = kCenterY - (text + (m.step ? 18 + kButtonHeight : 0)) * 0.5f;
    m.buttons = m.top + text + 18;
    return m;
}

void draw(Canvas &c, const State &s) {
    for (size_t i = 0; i < std::min(kArms, s.pages.size()); ++i) {
        const Slot &p = kPages[i];
        if (i == s.page) band(c, p.x, p.y, kPageWidth, kBand, 0.3f, kBandBright, 0.75f);
        words(c, s.pages[i], p.x + kPageWidth - 20, p.y + kRowHeight * 0.5f, kPageSize, i == s.page ? kWhite : kText, Align::Right);
    }
    const size_t first = first_row(s);
    for (size_t i = 0; first + i < s.rows.size(); ++i) {
        const Slot *p = row_slot(s.rows.size(), i);
        if (!p) break;
        const Row &r = s.rows[first + i];
        const bool on = s.in_page && first + i == s.row;
        const Color color = on ? kWhite : kText;
        if (on) band(c, p->x, p->y, p->w, kBandBright, 0.12f, kBand, 0.7f);
        words(c, r.label, p->x + 20, p->y + kRowHeight * 0.5f, kLabelSize, color, Align::Left);
        words(c, r.action ? "Select" : r.value, p->x + p->w - 12, p->y + kRowHeight * 0.5f, kValueSize, color, Align::Right);
    }
    const Middle m = middle(s);
    for (size_t i = 0; i < m.lines.size(); ++i)
        words(c, m.lines[i], kCenterX, m.top + kBigLine * ((float)i + 0.5f), kBigSize, kWhite, Align::Center);
    if (m.step)
        for (int side = 0; side < 2; ++side) {
            const float x = kCenterX + (side ? 10 : -10 - kButtonWidth), ax = x + 18, ay = m.buttons + 11;
            c.rect(x, m.buttons, kButtonWidth, kButtonHeight, kWheel);
            c.frame(x, m.buttons, kButtonWidth, kButtonHeight, 3, kEdge);
            if (side) c.fill({{{ax + 2, ay + 1}, {ax + 2, ay + 21}, {ax + 18, ay + 11}}}, kWhite);
            else c.fill({{{ax + 18, ay + 1}, {ax + 18, ay + 21}, {ax + 2, ay + 11}}}, kWhite);
        }
    draw_help(c, help_line(s));
}

int hit(const State &s, float x, float y, int *index) {
    if (y >= kFootTop && y < kFootTop + kFootHeight) return x >= kResumeX ? RECOMP_UI_PSX_MENU_HIT_CLOSE : RECOMP_UI_PSX_MENU_HIT_NONE;
    const Middle m = middle(s);
    if (m.step && y >= m.buttons && y < m.buttons + kButtonHeight) {
        *index = (int)s.row;
        if (x >= kCenterX - 10 - kButtonWidth && x < kCenterX - 10) return RECOMP_UI_PSX_MENU_HIT_PREVIOUS;
        if (x >= kCenterX + 10 && x < kCenterX + 10 + kButtonWidth) return RECOMP_UI_PSX_MENU_HIT_NEXT;
        *index = 0;
    }
    for (size_t i = 0; i < std::min(kArms, s.pages.size()); ++i)
        if (x >= kPages[i].x && x < kPages[i].x + kPageWidth && y >= kPages[i].y && y < kPages[i].y + kRowHeight) {
            *index = (int)i;
            return RECOMP_UI_PSX_MENU_HIT_PAGE;
        }
    const size_t first = first_row(s);
    for (size_t i = 0; first + i < s.rows.size(); ++i) {
        const Slot *p = row_slot(s.rows.size(), i);
        if (!p) break;
        if (x < p->x || x >= p->x + p->w || y < p->y || y >= p->y + kRowHeight) continue;
        *index = (int)(first + i);
        return RECOMP_UI_PSX_MENU_HIT_ROW;
    }
    return RECOMP_UI_PSX_MENU_HIT_NONE;
}

const Painting kPainting = {1280, 720, 2, background, draw, hit};

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_spider_man(const RecompUiPsxMenuRow *game_rows, int count) {
    return make_look(kPainting, game_rows, count);
}
