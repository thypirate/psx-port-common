/* look_duke_nukem.cpp -- the Duke Nukem: Land of the Babes in-game menu. */
#include "menu_looks.h"

#include "look_duke_nukem_style.h"
#include "menu_look.h"

namespace {
using namespace port_menu;
using namespace port_menu::duke_nukem;

constexpr float kArrowHalf = 22, kKeySize = 16;

float page_top(size_t i) { return kPageTop + kPageStep * (float)i; }
float row_top(size_t i) { return kRowsTop + kRowHeight * (float)i; }

struct RowLayout {
    std::string value;
    bool arrows;
    float previous, next, value_x;
};

RowLayout row_layout(const State &s, size_t i) {
    const Row &r = s.rows[i];
    const std::string value = upper(r.action ? "Select" : r.value);
    const float width = font().width(value, kBodySize, kTextSpacing);
    const bool arrows = s.in_page && i == s.row && !r.action && !r.value.empty();
    const float x = kRight - width - (arrows ? 60 : 0);
    return {value, arrows, x - 38, kRight - kArrowHalf, x};
}

void draw_arrow(Canvas &c, float x, float y, bool left, Color color) {
    const float direction = left ? -1.0f : 1.0f;
    c.fill({{{x - direction * 7, y - 9}, {x + direction * 7, y}, {x - direction * 7, y + 9}}}, color);
}

float key_width(const char *key) { return font().width(key, kKeySize, kTextSpacing) + 26; }

Footer menu_footer() {
    const float page = key_width("L1") + key_width("R1") + 20 + font().width("PAGE", kButtonSize, kTextSpacing);
    return footer(button_width("CHANGE"), button_width("RESUME"), page);
}

void draw_menu_footer(Canvas &c) {
    const Footer at = menu_footer();
    const float y = kFooterTop + kFooterHeight * 0.5f;
    draw_button(c, 'x', "CHANGE", at.first);
    draw_button(c, 'o', "RESUME", at.middle);
    float x = at.last;
    for (const char *key : {"L1", "R1"}) {
        const float width = key_width(key);
        c.rounded(x, y - 15, width, 30, {8, 8, 8, 8}, Ink(kBackground, 0), 3, kDim);
        draw_text(c, key, x + width * 0.5f, y, {kKeySize}, kText, Align::Center);
        x += width + 10;
    }
    draw_text(c, "PAGE", x, y, {kButtonSize}, kText);
}

void draw_menu(Canvas &c, const State &s) {
    if (s.page < s.pages.size()) draw_title(c, upper(s.pages[s.page]));

    for (size_t i = 0; i < s.pages.size(); ++i) {
        const float top = page_top(i);
        const float middle = top + kPageHeight * 0.5f;
        const bool current = i == s.page;
        if (current) draw_radiation(c, 63, middle, 14, kYellow);
        draw_text(c, upper(s.pages[i]), 92, middle, {kButtonSize}, current ? kYellow : kText);
    }

    for (size_t i = 0; i < s.rows.size(); ++i) {
        const Row &r = s.rows[i];
        const bool selected = s.in_page && i == s.row;
        const Color color = !r.enabled ? kDim : selected ? kYellow : kText;
        const float middle = row_top(i) + kRowHeight * 0.5f;
        const RowLayout layout = row_layout(s, i);
        draw_text(c, "- " + upper(r.label), kRowsX, middle, {kBodySize}, color);
        draw_text(c, layout.value, layout.value_x, middle, {kBodySize}, color);
        if (layout.arrows) {
            draw_arrow(c, layout.previous, middle + 3, true, color);
            draw_arrow(c, layout.next, middle + 3, false, color);
        }
    }

    draw_help(c, help_line(s));
    draw_menu_footer(c);
}

int hit(const State &s, float x, float y, int *index) {
    for (size_t i = 0; i < s.pages.size(); ++i) {
        const float top = page_top(i);
        if (x >= kPageX && x < kPageX + kPageWidth && y >= top && y < top + kPageHeight) {
            *index = (int)i;
            return RECOMP_UI_PSX_MENU_HIT_PAGE;
        }
    }
    if (x >= kRowsX && x < kRight) {
        for (size_t i = 0; i < s.rows.size(); ++i) {
            const float top = row_top(i);
            if (y < top || y >= top + kRowHeight) continue;
            *index = (int)i;
            const RowLayout layout = row_layout(s, i);
            if (layout.arrows && x >= layout.previous - kArrowHalf && x < layout.previous + kArrowHalf)
                return RECOMP_UI_PSX_MENU_HIT_PREVIOUS;
            if (layout.arrows && x >= layout.next - kArrowHalf && x < layout.next + kArrowHalf)
                return RECOMP_UI_PSX_MENU_HIT_NEXT;
            return RECOMP_UI_PSX_MENU_HIT_ROW;
        }
    }
    const float resume = menu_footer().middle;
    if (y >= kFooterTop && y < kFooterTop + kFooterHeight && x >= resume && x < resume + button_width("RESUME"))
        return RECOMP_UI_PSX_MENU_HIT_CLOSE;
    return RECOMP_UI_PSX_MENU_HIT_NONE;
}

void background(Canvas &c) {
    draw_wall(c, kWidth, kHeight);
    draw_big_sign(c, 820, 340, 270);
}

const Painting kPainting = {kWidth, kHeight, kPixel, background, draw_menu, hit};

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_duke_nukem(const RecompUiPsxMenuRow *game_rows, int count) {
    return make_look(kPainting, game_rows, count);
}
