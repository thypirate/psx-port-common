/* look_duke_nukem_states.cpp -- save states in the Duke Nukem menu style. */
#include "menu_looks.h"

#include <algorithm>
#include <cstdio>
#include <vector>
#include "look_duke_nukem_style.h"
#include "menu_look.h"
#include "menu_states.h"

namespace {
using namespace port_menu;
using namespace port_menu::duke_nukem;

constexpr int kFrameX = 48, kFrameY = 142, kFrameWidth = 512, kFrameHeight = 384;
constexpr Lettering kSlotType{22, 1.5f, 2};

int paint(void *, const PsxSavestateMenuView *view, uint32_t *argb) {
    static const Canvas back = [] {
        Canvas b(kWidth / kPixel, kHeight / kPixel, kPixel);
        draw_wall(b, kWidth, kHeight);
        draw_big_sign(b, 300, 330, 270);
        return b;
    }();
    Canvas c = back;

    const int shown = std::min(12, view->slot_count);
    const int first = first_slot(*view, shown);
    const PsxSavestateMenuSlot &chosen = view->slots[view->selected];
    draw_title(c, "SAVE STATES");

    c.rect(kFrameX, kFrameY, kFrameWidth, kFrameHeight, 0x000000);
    if (chosen.thumb) {
        const int width = view->thumb_w * 2, height = view->thumb_h * 2;
        std::vector<uint32_t> doubled(width * height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                doubled[y * width + x] = chosen.thumb[(y / 2) * view->thumb_w + x / 2];
        c.image(kFrameX, kFrameY, doubled.data(), width, height);
    } else {
        const Color placeholder = chosen.used ? kYellow : kText;
        constexpr float center = kFrameX + kFrameWidth / 2;
        draw_radiation(c, center, 310, 56, kDim);
        draw_text(c, chosen.used ? "NO PICTURE" : "EMPTY", center, 404, {20}, placeholder, Align::Center);
    }
    c.frame(kFrameX, kFrameY, kFrameWidth, kFrameHeight, 4, kDim);

    for (int i = 0; i < shown; ++i) {
        const int slot_index = first + i;
        const PsxSavestateMenuSlot &slot = view->slots[slot_index];
        const float middle = 140 + 36.0f * ((float)i + 0.5f);
        const Color color = slot_index == view->selected ? kYellow : kText;
        char label[32];
        std::snprintf(label, sizeof label, "- SLOT %d", slot_index + 1);
        draw_text(c, label, 616, middle, kSlotType, color);
        draw_text(c, upper(saved_at(slot)), kRight, middle, kSlotType, color, Align::Right);
    }

    const bool off = blocked(*view);
    draw_help(c, blocked_or(*view, kStateKeys));
    const Footer at = footer(button_width("LOAD"), button_width("SAVE"), button_width("BACK"));
    draw_button(c, 'x', "LOAD", at.first, !off && chosen.used);
    draw_button(c, 's', "SAVE", at.middle, !off);
    draw_button(c, 'o', "BACK", at.last);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace

extern "C" const PsxSavestateMenuPainter *port_savestate_look_duke_nukem(void) {
    static const PsxSavestateMenuPainter painter = {kWidth / kPixel, kHeight / kPixel, paint, nullptr};
    return &painter;
}
