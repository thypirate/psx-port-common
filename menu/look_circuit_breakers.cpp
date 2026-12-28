/* look_circuit_breakers.cpp -- the Circuit Breakers port's in-game menu: an
 * arena floor with a hazard edge between teal tubes, every setting a glowing
 * disc, the pages as numbers on a striped bar. Drawn here from scratch; no
 * game art. */
#include "look_circuit_breakers_style.h"
#include "menu_look.h"
#include "menu_looks.h"

#include <algorithm>
#include <cmath>

namespace {
using namespace port_menu;
using namespace port_menu::circuit_breakers;

/* Where a row's disc is: fewer rows leave places empty. */
const Disc *disc(size_t count, size_t shown) {
    static constexpr int one[] = {3}, three[] = {2, 3, 4}, four[] = {0, 1, 2, 4};
    const int *places = count == 1 ? one : count == 3 ? three : count == 4 ? four : nullptr;
    if (shown >= std::min(count, kPlaces)) return nullptr;
    return &kDiscs[places ? (size_t)places[shown] : shown];
}
size_t first_row(const State &s) { return s.row >= kPlaces ? s.row - kPlaces + 1 : 0; }

void draw(Canvas &c, const State &s) {
    if (s.page < s.pages.size()) words(c, heavy(), s.pages[s.page], kMiddleX, 20 + 42 * 0.55f, 42, kWhite, 3);
    const size_t first = first_row(s);
    for (size_t i = 0; first + i < s.rows.size(); ++i) {
        const Disc *d = disc(s.rows.size(), i);
        if (!d) break;
        const Row &r = s.rows[first + i];
        const bool on = s.in_page && first + i == s.row;
        const float x = d->x + kDiscX, y = d->y + kDiscY;
        draw_disc(c, x, y, d->c, on);
        words(c, heavy(), r.action ? "Select" : r.value, x, y - kDiscTextUp, kDiscText, kInk);
        words(c, heavy(), r.label, x, d->y + kLabelY, kLabelSize, on ? kWhite : kText, 2);
    }
    if (s.in_page && s.row < s.rows.size()) {
        const Row &r = s.rows[s.row];
        const std::string value = r.action ? "Select" : r.value;
        words(c, heavy(), value, kMiddleX, kValueY, kValueSize, kWhite, 2);
        if (!r.action) draw_arrows(c, value);
    }
    draw_help(c, help_line(s));
    for (size_t i = 0; i < std::min(kPlaces, s.pages.size()); ++i) draw_tile(c, i, std::to_string(i + 1), s.pages[i], i == s.page);
}

int hit(const State &s, float x, float y, int *index) {
    if (y >= kTilesTop && y < kTilesTop + kTileHeight)
        for (size_t i = 0; i < std::min(kPlaces, s.pages.size()); ++i) {
            const float left = kTileX + kTileStep * (float)i;
            if (x >= left && x < left + kTileWidth) { *index = (int)i; return RECOMP_UI_PSX_MENU_HIT_PAGE; }
        }
    if (s.in_page && s.row < s.rows.size() && !s.rows[s.row].action && std::fabs(y - kValueY) < 24) {
        const float half = heavy().width(s.rows[s.row].value, kValueSize) * 0.5f + 8, dx = x - kMiddleX;
        if (std::fabs(dx) >= half && std::fabs(dx) < half + kArrowWidth) {
            *index = (int)s.row;
            return dx < 0 ? RECOMP_UI_PSX_MENU_HIT_PREVIOUS : RECOMP_UI_PSX_MENU_HIT_NEXT;
        }
    }
    const size_t first = first_row(s);
    for (size_t i = 0; first + i < s.rows.size(); ++i) {
        const Disc *d = disc(s.rows.size(), i);
        if (!d) break;
        if (x < d->x || x >= d->x + 200 || y < d->y || y >= d->y + 142) continue;
        *index = (int)(first + i);
        return RECOMP_UI_PSX_MENU_HIT_ROW;
    }
    return RECOMP_UI_PSX_MENU_HIT_NONE;
}

const Painting kPainting = {1280, 720, 2, draw_arena, draw, hit};

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_circuit_breakers(const RecompUiPsxMenuRow *game_rows, int count) {
    return make_look(kPainting, game_rows, count);
}
