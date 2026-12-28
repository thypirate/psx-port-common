/* look_circuit_breakers_states.cpp -- the save states screen of the Circuit
 * Breakers port, in the style of its menu: the slots as the numbers on the
 * striped bar, load, save and back as discs, the selected slot's picture in
 * the arena. */
#include "menu_looks.h"

#include <algorithm>
#include "look_circuit_breakers_style.h"
#include "menu_states.h"

namespace {
using namespace port_menu;
using namespace port_menu::circuit_breakers;

constexpr float kPictureX = 370, kPictureY = 290, kEdge = 4;

int paint(void *, const PsxSavestateMenuView *v, uint32_t *argb) {
    static const Canvas back = [] { Canvas b(640, 360, 2); draw_arena(b); return b; }();
    Canvas c = back;
    const PsxSavestateMenuSlot &chosen = v->slots[v->selected];
    words(c, heavy(), "Save states", kMiddleX, 20 + 42 * 0.55f, 42, kWhite, 3);

    const float w = (float)(v->thumb_w * 2), h = (float)(v->thumb_h * 2), x = kPictureX - w / 2, y = kPictureY - h / 2;
    c.rounded(x - kEdge, y - kEdge, w + 2 * kEdge, h + 2 * kEdge, {4, 4, 4, 4}, 0x1B1822u, kEdge, kYellow);
    if (chosen.thumb) c.image(x, y, chosen.thumb, v->thumb_w, v->thumb_h);
    else words(c, heavy(), chosen.used ? "No picture" : "Empty", kPictureX, kPictureY, kValueSize, kText);

    const bool off = blocked(*v);
    const struct { size_t place; char kind; const char *word; bool on; } buttons[] = {
        {1, 'x', "Load", !off && chosen.used}, {3, 's', "Save", !off}, {4, 'o', "Back", true}};
    for (const auto &b : buttons) {
        const Disc &d = kDiscs[b.place];
        const float mid = d.x + kDiscX;
        if (b.on) draw_disc(c, mid, d.y + kDiscY, d.c, false);
        else c.ellipse(mid, d.y + kDiscY, kDiscRx, kDiscRy, [&](float, float) { return Ink(d.c, 0.3f); });  /* no light */
        pad_symbol(c, b.kind, mid, d.y + kDiscY, kInk, 5);
        words(c, heavy(), b.word, mid, d.y + kLabelY, kLabelSize, b.on ? kWhite : kText, 2);
    }

    const std::string slot = "Slot " + std::to_string(v->selected + 1);
    words(c, heavy(), slot, kMiddleX, kValueY, kValueSize, kWhite, 2);
    draw_arrows(c, slot);
    draw_help(c, blocked_or(*v, kStateKeys));
    const int shown = std::min((int)kPlaces, v->slot_count), first = first_slot(*v, shown);
    for (int i = 0; i < shown; ++i)
        draw_tile(c, (size_t)i, std::to_string(first + i + 1), saved_at(v->slots[first + i], "%m-%d %H:%M"), first + i == v->selected);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_circuit_breakers(void) {
    static const PsxSavestateMenuPainter painter = {640, 360, paint, nullptr};
    return &painter;
}
