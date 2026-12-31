/* look_road_rash.cpp -- the Road Rash 3D in-game menu: flames, a typewriter and an orange box around the value. */
#include "menu_looks.h"

#include <cstdlib>
#include "look_road_rash_style.h"
#include "menu_look.h"

namespace {
using namespace port_menu;
using namespace port_menu::road_rash;

constexpr float kRowsTop = 166, kRowStep = 58, kValueX = 560, kBoxX = 474, kArrow = 40;
constexpr float kHelpY = 556, kHintGap = 38;

float row_middle(size_t i) { return kRowsTop + kRowStep * ((float)i + 0.5f); }
float text_width(const std::string &t, float size) { return sans().width(t, size, size * 0.03f); }

struct Place { float x, width; };
/* The pages stand in one line from edge to edge, with equal space between them. */
std::vector<Place> page_places(const State &s) {
    std::vector<Place> places;
    float used = 0;
    for (const std::string &p : s.pages) {
        places.push_back({0, type().width(upper(p), kNavSize)});
        used += places.back().width;
    }
    const float gap = places.size() > 1 ? (kRight - kLeft - used) / (float)(places.size() - 1) : 0;
    float x = kLeft;
    for (Place &p : places) { p.x = x; x += p.width + gap; }
    return places;
}
float hints_width() {
    return hint_width('p', "Page") + hint_width('x', "Select") + hint_width('o', "Resume") + 2 * kHintGap;
}
float resume_x() { return kRight - hint_width('o', "Resume"); }

void arrows(Canvas &c, float middle) {
    const float left = kBoxX + kArrow * 0.5f, right = left + kArrow - 8;
    c.fill({{{left + 9, middle - 13}, {left + 9, middle + 13}, {left - 9, middle}}}, 0x000000);
    c.fill({{{right - 9, middle - 13}, {right - 9, middle + 13}, {right + 9, middle}}}, 0x000000);
}
/* A bar with a knob, as for the volume. */
void slider(Canvas &c, float x, float middle, float width, float part) {
    c.rect(x, middle - 13, width, 26, 0x000000);
    c.frame(x, middle - 13, width, 26, 2, 0x606072);
    c.rect(x + 12, middle - 2, width - 24, 4, kWhite);
    const float knob = x + 4 + (width - 32) * part;
    c.rect(knob, middle - 13, 24, 26, 0x606072);
    c.rect(knob + 10, middle - 9, 4, 18, kWhite);
}

void draw_menu(Canvas &c, const State &s) {
    const std::string page = s.page < s.pages.size() ? upper(s.pages[s.page]) : "";
    draw_header(c, page);

    for (size_t i = 0; i < s.rows.size(); ++i) {
        const Row &r = s.rows[i];
        const bool selected = s.in_page && i == s.row;
        const float middle = row_middle(i);
        const Color color = !r.enabled ? kOff : selected ? kWhite : kText;
        if (r.action) {
            if (selected) c.frame(kLeft - 16, middle - 25, text_width(r.label, kRowSize) + 32, 50, 4, kFrame);
            draw_text(c, r.label, kLeft, middle, kRowSize, color);
            continue;
        }
        draw_text(c, r.label + ":", kLeft, middle, kRowSize, color);
        const float width = text_width(r.value, kRowSize);
        if (selected) {
            c.rect(kBoxX, middle - 25, kValueX + width + 16 - kBoxX, 50, kBox);
            arrows(c, middle);
        }
        draw_text(c, r.value, kValueX, middle, kRowSize, color);
        if (page == "AUDIO" && r.label == "Volume")
            slider(c, kBoxX, middle + kRowStep, 300, (float)std::atoi(r.value.c_str()) / 100.0f);
    }

    draw_help(c, help_line(s), kHelpY, s.prompt || s.restart_pending ? kYellow : kDim);

    const std::vector<Place> places = page_places(s);
    for (size_t i = 0; i < places.size(); ++i) {
        const bool current = i == s.page;
        if (current && !s.in_page) c.frame(places[i].x - 14, kNavY - 22, places[i].width + 28, 44, 4, kFrame);
        draw_type(c, upper(s.pages[i]), places[i].x, kNavY, kNavSize, current ? kAmber : kNavRed, current);
    }
    float x = kRight - hints_width();
    x = draw_hint(c, 'p', "Page", x) + kHintGap;
    draw_hint(c, 'x', "Select", x);
    draw_hint(c, 'o', "Resume", resume_x());
}

int hit(const State &s, float x, float y, int *index) {
    if (y >= kNavY - 26 && y < kNavY + 26) {
        const std::vector<Place> places = page_places(s);
        for (size_t i = 0; i < places.size(); ++i)
            if (x >= places[i].x - 18 && x < places[i].x + places[i].width + 18) {
                *index = (int)i;
                return RECOMP_UI_PSX_MENU_HIT_PAGE;
            }
    }
    if (y >= kHintY - 20 && y < kHintY + 20 && x >= resume_x() - 10 && x < kRight + 10)
        return RECOMP_UI_PSX_MENU_HIT_CLOSE;
    for (size_t i = 0; i < s.rows.size() && x >= kLeft - 16 && x < kRight; ++i) {
        const float top = row_middle(i) - kRowStep * 0.5f;
        if (y < top || y >= top + kRowStep) continue;
        *index = (int)i;
        if (s.in_page && i == s.row && !s.rows[i].action) {
            if (x >= kBoxX - 4 && x < kBoxX + kArrow - 4) return RECOMP_UI_PSX_MENU_HIT_PREVIOUS;
            if (x >= kBoxX + kArrow - 4 && x < kValueX - 4) return RECOMP_UI_PSX_MENU_HIT_NEXT;
        }
        return RECOMP_UI_PSX_MENU_HIT_ROW;
    }
    return RECOMP_UI_PSX_MENU_HIT_NONE;
}

void background(Canvas &c) {
    draw_backdrop(c, kWidth, kHeight);
    draw_gauge(c, 1024, 365, 212, 0.50f);
    /* the header and the page line lie on black, with the flames glowing through */
    for (const Point band : {Point{0, kBodyTop}, Point{kBodyBottom, kHeight}}) {
        c.shade(0, band.x, 460, band.y - band.x, [](float x, float) { return Ink(0x8A6410, 0.20f * (1 - x / 460)); });
    }
    c.rect(0, kBodyTop - 2, kWidth, 4, 0x000000);
    c.rect(0, kBodyBottom - 2, kWidth, 4, 0x000000);
}

const Painting kPainting = {kWidth, kHeight, kPixel, background, draw_menu, hit};

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_road_rash(const RecompUiPsxMenuRow *game_rows, int count) {
    return make_look(kPainting, game_rows, count);
}
