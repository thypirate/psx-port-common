/* look_porsche_challenge_states.cpp -- the save states screen of the Porsche
 * Challenge port, in the style of its menu: the slots as the pages' pills, each
 * joined to when it was saved, the selected slot's picture in the band. */
#include "menu_looks.h"

#include <algorithm>
#include "look_porsche_challenge_style.h"
#include "menu_look.h"
#include "menu_states.h"

namespace {
using namespace port_menu;
using namespace port_menu::porsche_challenge;

/* ---- tune here ---- */
constexpr float kDateWidth = 330, kPictureX = 1000, kPictureY = 388, kEdge = 14;
constexpr float kButtonsX[] = {630, 820, 1010}, kButtonWidth = 180, kTextWidth = 520;

int paint(void *, const PsxSavestateMenuView *v, uint32_t *argb) {
    static const Canvas back = [] { Canvas b(640, 360, 2); b.clear(0x000000); draw_band(b, 1280, kBandTop, kBandBottom); return b; }();
    Canvas c = back;
    const PsxSavestateMenuSlot &chosen = v->slots[v->selected];
    draw_title(c, "save states");
    draw_pill(c, 930, 164, 260, "slot " + std::to_string(v->selected + 1) + " of " + std::to_string(v->slot_count));

    const float w = (float)(v->thumb_w * 2), h = (float)(v->thumb_h * 2), x = kPictureX - w / 2, y = kPictureY - h / 2;
    const int shown = std::min((int)kRowsShown, v->slot_count), first = first_slot(*v, shown);
    for (int i = 0; i < shown; ++i) {
        const PsxSavestateMenuSlot &slot = v->slots[first + i];
        const float top = kPagesTop + kStep * (float)i, mid = top + 25;
        const bool on = first + i == v->selected;
        const Color color = on ? kOn : slot.used ? kWhite : kLine;
        c.rect(308, mid - 1, kLabelX - 308, 2, kLine);
        if (on) {  /* leads to its picture */
            const float right = kLabelX + kDateWidth, turn = (right + x - kEdge) * 0.5f;
            c.rect(right, mid - 1, turn - right + 1, 2, kLine);
            c.rect(turn - 1, std::min(mid, kPictureY) - 1, 2, std::max(mid, kPictureY) - std::min(mid, kPictureY) + 2, kLine);
            c.rect(turn - 1, kPictureY - 1, x - kEdge - turn + 1, 2, kLine);
        }
        draw_tab(c, top, "slot " + std::to_string(first + i + 1), color);
        c.rounded(kLabelX, top, kDateWidth, kHeight, {25, 8, 25, 25}, {kPill, kPillAlpha}, 2, kLine);
        c.text(regular(), lower(saved_at(slot)), kLabelX + kDateWidth * 0.5f, mid, kTextSize, color, weight(), Align::Center);
    }
    c.rounded(x - kEdge, y - kEdge, w + 2 * kEdge, h + 2 * kEdge, {8, 25, 25, 25}, {kPill, kPillAlpha}, 2, kLine);
    if (chosen.thumb) c.image(x, y, chosen.thumb, v->thumb_w, v->thumb_h);
    else c.text(regular(), chosen.used ? "no picture" : "empty", kPictureX, kPictureY, kTextSize, kWhite, weight(), Align::Center);

    const bool off = blocked(*v);
    const struct { char kind; const char *word; Color color; bool on; } buttons[] = {
        {'x', "load", kOn, !off && chosen.used}, {'s', "save", kYellow, !off}, {'o', "back", kRed, true}};
    for (int i = 0; i < 3; ++i) {
        const float left = draw_button(c, kButtonsX[i], kButtonWidth, buttons[i].word, buttons[i].on ? kWhite : kLine);
        pad_symbol(c, buttons[i].kind, left + 13, kBackY + 26, buttons[i].on ? buttons[i].color : kLine);
    }
    const std::vector<std::string> help = wrap(medium(), blocked_or(*v, kStateKeys), 23, kTextWidth);
    for (size_t i = 0; i < help.size(); ++i)
        c.text(medium(), help[i], 90, 624 + 23 * 1.35f * ((float)i + 0.5f), 23, kWhite, weight(kHelpWeight));
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_porsche_challenge(void) {
    static const PsxSavestateMenuPainter painter = {640, 360, paint, nullptr};
    return &painter;
}
