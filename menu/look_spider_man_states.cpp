/* look_spider_man_states.cpp -- the save states screen of the Spider-Man port,
 * in the style of its menu: the slots on the wheel's right arms, the selected
 * slot's picture in its middle, load and save on the left arms. */
#include "menu_looks.h"

#include <algorithm>
#include <cmath>
#include "look_spider_man_style.h"
#include "menu_states.h"

namespace {
using namespace port_menu;
using namespace port_menu::spider_man;

constexpr Color kRing = 0x8A6CFF, kCross = 0x8AB4FF, kSquare = 0xFFB0D8, kCircle = 0xFF8A7A;

/* A left arm: a button and what it does. */
void action(Canvas &c, const Slot &at, char kind, const char *word, Color symbol, bool on) {
    const float right = at.x + kPageWidth - 20, y = at.y + kRowHeight * 0.5f;
    const float icon = right - wide().width(word, kPageSize) - 32;
    draw_key(c, icon, y);
    if (kind == 'x') {
        c.stroke({{icon - 6, y - 6}, {icon + 6, y + 6}}, false, 3, on ? symbol : kText);
        c.stroke({{icon - 6, y + 6}, {icon + 6, y - 6}}, false, 3, on ? symbol : kText);
    } else {
        c.stroke({{icon - 6, y - 6}, {icon + 6, y - 6}, {icon + 6, y + 6}, {icon - 6, y + 6}}, true, 3, on ? symbol : kText);
    }
    words(c, word, right, y, kPageSize, on ? kWhite : kText, Align::Right);
}

int paint(void *, const PsxSavestateMenuView *v, uint32_t *argb) {
    static const Canvas back = [] {
        Canvas b(640, 360, 2);
        draw_web(b, 1280, 720);
        draw_wheel(b, kCenterX, kCenterY, 1);
        draw_foot(b);
        const float y = kFootTop + kFootHeight * 0.5f, icon = 1228 - wide().width("BACK", 22) - 12 - 17;
        draw_key(b, icon, y);
        b.ring(icon, y, 7, 3, kCircle);
        words(b, "Back", 1228, y, 22, kWhite, Align::Right);
        return b;
    }();
    Canvas c = back;
    const PsxSavestateMenuSlot &chosen = v->slots[v->selected];
    const bool off = blocked(*v);
    action(c, kPages[1], 'x', "LOAD", kCross, !off && chosen.used);
    band(c, 0, kPages[2].y, kPageWidth, kBand, 0.3f, kBandBright, 0.75f);
    words(c, "Save states", kPages[2].x + kPageWidth - 12, kPages[2].y + kRowHeight * 0.5f, kLabelSize, kWhite, Align::Right);
    action(c, kPages[3], 's', "SAVE", kSquare, !off);

    const int shown = std::min((int)kArms, v->slot_count), first = first_slot(*v, shown);
    for (int i = 0; i < shown; ++i) {
        const PsxSavestateMenuSlot &slot = v->slots[first + i];
        const Slot &p = kRows[i];
        const bool on = first + i == v->selected;
        if (on) band(c, p.x, p.y, p.w, kBandBright, 0.12f, kBand, 0.7f);
        words(c, "Slot " + std::to_string(first + i + 1), p.x + 20, p.y + kRowHeight * 0.5f, kLabelSize, on ? kWhite : kText, Align::Left);
        words(c, saved_at(slot), p.x + p.w - 12, p.y + kRowHeight * 0.5f, kValueSize, on ? kWhite : kText, Align::Right);
    }

    if (chosen.thumb) {  /* fills the middle: its sides are cut off */
        const float size = 2 * kHub / (float)v->thumb_h;
        c.ellipse(kCenterX, kCenterY, kHub, kHub, [&](float x, float y) {
            const int px = (int)std::floor((x - kCenterX) / size + (float)v->thumb_w * 0.5f), py = (int)std::floor((y - kCenterY + kHub) / size);
            return chosen.thumb[std::min(std::max(py, 0), v->thumb_h - 1) * v->thumb_w + std::min(std::max(px, 0), v->thumb_w - 1)] & 0xFFFFFFu;
        });
        c.ring(kCenterX, kCenterY, kHub, 5, kRing);
    } else {
        words(c, chosen.used ? "Saved" : "Empty", kCenterX, kCenterY, kBigSize, kWhite, Align::Center);
    }
    draw_help(c, blocked_or(*v, kStateKeys));
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_spider_man(void) {
    static const PsxSavestateMenuPainter painter = {640, 360, paint, nullptr};
    return &painter;
}
