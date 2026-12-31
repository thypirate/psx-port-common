/* look_road_rash_states.cpp -- save states in the Road Rash 3D menu style. */
#include "menu_looks.h"

#include <algorithm>
#include <vector>
#include "look_road_rash_style.h"
#include "menu_look.h"
#include "menu_states.h"

namespace {
using namespace port_menu;
using namespace port_menu::road_rash;

constexpr int kPictureX = 96, kPictureY = 172, kPictureWidth = 512, kPictureHeight = 384;
constexpr float kListX = 664, kListTop = 164, kSlotStep = 33.5f, kSlotSize = 34;

int paint(void *, const PsxSavestateMenuView *view, uint32_t *argb) {
    static const Canvas back = [] {
        Canvas b(kWidth / kPixel, kHeight / kPixel, kPixel);
        draw_backdrop(b, kWidth, kHeight);
        return b;
    }();
    Canvas c = back;
    const int shown = std::min(12, view->slot_count);
    const int first = first_slot(*view, shown);
    const PsxSavestateMenuSlot &chosen = view->slots[view->selected];
    draw_header(c, "SAVE STATES");

    c.rect(kPictureX - 4, kPictureY - 4, kPictureWidth + 8, kPictureHeight + 8, 0x606072);
    c.rect(kPictureX, kPictureY, kPictureWidth, kPictureHeight, 0x000000);
    if (chosen.thumb) {
        const int width = view->thumb_w * 2, height = view->thumb_h * 2;
        std::vector<uint32_t> doubled((size_t)(width * height));
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                doubled[(size_t)(y * width + x)] = chosen.thumb[(y / 2) * view->thumb_w + x / 2];
        c.image(kPictureX, kPictureY, doubled.data(), width, height);
    } else {
        draw_text(c, chosen.used ? "No picture" : "Empty", kPictureX + kPictureWidth / 2,
                  kPictureY + kPictureHeight / 2, 44, kDim, Align::Center);
    }

    for (int i = 0; i < shown; ++i) {
        const PsxSavestateMenuSlot &slot = view->slots[first + i];
        const bool selected = first + i == view->selected;
        const float middle = kListTop + kSlotStep * ((float)i + 0.5f);
        if (selected) c.rect(kListX - 14, middle - kSlotStep * 0.5f, kRight - kListX + 28, kSlotStep, kBox);
        const Color color = selected ? kWhite : slot.used ? kText : kDim;
        draw_text(c, "Slot " + std::to_string(first + i + 1), kListX, middle, kSlotSize, color);
        draw_text(c, saved_at(slot), kRight, middle, kSlotSize, color, Align::Right);
    }

    const bool off = blocked(*view);
    draw_help(c, blocked_or(*view, kStateKeys), kNavY, off ? kYellow : kDim);
    float x = kRight - hint_width('x', "Load") - hint_width('s', "Save") - hint_width('o', "Back") - 76;
    x = draw_hint(c, 'x', "Load", x, !off && chosen.used) + 38;
    x = draw_hint(c, 's', "Save", x, !off) + 38;
    draw_hint(c, 'o', "Back", x);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_road_rash(void) {
    static const PsxSavestateMenuPainter painter = {kWidth / kPixel, kHeight / kPixel, paint, nullptr};
    return &painter;
}
