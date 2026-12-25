/* look_syphon_filter_states.cpp -- the save states screen of the Syphon Filter
 * ports, in the style of their menu: the slots in the panel, the selected
 * slot's picture in the scope window, the buttons as boxes. */
#include "menu_looks.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include "look_syphon_filter_style.h"
#include "psx_savestate_menu.h"

namespace {
using namespace port_menu;
using namespace port_menu::syphon_filter;

std::string saved_at(const PsxSavestateMenuSlot &slot) {
    if (!slot.used) return "Empty";
    const std::time_t when = (std::time_t)slot.saved_at;
    const std::tm *t = std::localtime(&when);
    char text[32] = "Saved";
    if (t) std::strftime(text, sizeof text, "%Y-%m-%d %H:%M", t);
    return text;
}

/* The runtime's messages are all capitals: keep the first one. */
std::string sentence(const char *text) {
    std::string s = text;
    for (size_t i = 1; i < s.size(); ++i) s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

/* A box with a controller button before its word: 'x', 's' or 'o'. */
void button(Canvas &c, const Font &f, char kind, const char *word, float top, Color color) {
    box(c, f, "", top, 50, color, 0x000000);
    const float x = kPagesX + 96, y = top + 25;
    if (kind == 'x') {
        c.stroke({{x - 9, y - 9}, {x + 9, y + 9}}, false, 3, color);
        c.stroke({{x - 9, y + 9}, {x + 9, y - 9}}, false, 3, color);
    } else if (kind == 's') {
        c.stroke({{x - 9, y - 9}, {x + 9, y - 9}, {x + 9, y + 9}, {x - 9, y + 9}}, true, 3, color);
    } else {
        c.ring(x, y, 10, 3, color);
    }
    c.text(f, word, x + 34, y, kPageSize, kStroke, color);
}

int paint(void *, const PsxSavestateMenuView *v, uint32_t *argb) {
    static const Canvas scope = [] { Canvas c(kWidth / kPixel, kHeight / kPixel, kPixel); draw_background(c); return c; }();
    static const Canvas empty = [] { Canvas c(kWidth / kPixel, kHeight / kPixel, kPixel); draw_background(c, false); return c; }();
    const Font &f = font();
    const PsxSavestateMenuSlot &chosen = v->slots[v->selected];
    Canvas c = chosen.thumb ? empty : scope;
    char text[48];

    c.text(f, "Save states", kLeft, kTitleY, kTitleSize, kStroke, kBright);
    const size_t count = (size_t)v->slot_count, at = (size_t)v->selected, shown = std::min(kRowsShown, count);
    const size_t first = at >= shown ? at - shown + 1 : 0;
    for (size_t i = 0; i < shown; ++i) {
        const PsxSavestateMenuSlot &slot = v->slots[first + i];
        const bool on = first + i == at;
        const float top = kRowsTop + kRowStep * (float)i, mid = top + kRowHeight * 0.5f;
        const Color color = on ? kBright : slot.used ? kText : kDim;
        if (on) c.rect(kLeft, top, kRight - kLeft, kRowHeight, kRowOn);
        std::snprintf(text, sizeof text, "Slot %d", (int)(first + i) + 1);
        c.text(f, text, kLeft + kIndent, mid, kRowSize, kStroke, color);
        if (slot.disc) {
            std::snprintf(text, sizeof text, "Disc %d", slot.disc);
            c.text(f, text, kLeft + 170, mid, kValueSize, kStroke, color);
        }
        c.text(f, saved_at(slot), kValueX - 20, mid, kValueSize, kStroke, color, Align::Center);
    }
    scroll_arrows(c, first, shown, count);
    const bool blocked = v->unavailable && v->unavailable[0];
    help_text(c, f, blocked ? sentence(v->unavailable) : "Keyboard: L loads, S saves, Escape goes back.",
              kRowsTop + kRowStep * (float)shown - (kRowStep - kRowHeight), blocked ? kBright : kText);

    if (chosen.thumb) {
        const float w = (float)(v->thumb_w * kPixel), h = (float)(v->thumb_h * kPixel), x = kScopeX - w / 2, y = kScopeY - h / 2 - 2;
        c.image(x, y, chosen.thumb, v->thumb_w, v->thumb_h);
        c.frame(x - 4, y - 4, w + 8, h + 8, 3, kScopeFine);
    }
    std::snprintf(text, sizeof text, "Slot %d", v->selected + 1);
    c.text(f, chosen.used ? text : "Empty", kScopeX, chosen.thumb ? kScopeValueY + 5 : kScopeValueY, 20, kStroke, kBright, Align::Center);

    button(c, f, 'x', "Load", kPagesTop, blocked || !chosen.used ? kDim : kText);
    button(c, f, 's', "Save", kPagesTop + 62, blocked ? kDim : kText);
    button(c, f, 'o', "Back", kPagesTop + 124, kText);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_syphon_filter(void) {
    static const PsxSavestateMenuPainter painter = {kWidth / kPixel, kHeight / kPixel, paint, nullptr};
    return &painter;
}
