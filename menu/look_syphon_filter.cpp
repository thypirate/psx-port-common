/* look_syphon_filter.cpp -- the Syphon Filter ports' in-game menu: a metal
 * frame around a grid panel, a scope showing the current value, the pages as
 * boxes. Drawn here from scratch; no game art. */
#include "menu_looks.h"

#include <algorithm>
#include "look_syphon_filter_style.h"
#include "menu_state.h"
#include "recomp_ui_psx_menu.h"

namespace {
using namespace port_menu;
using namespace port_menu::syphon_filter;

size_t first_row(const State &s) {
    const size_t shown = std::min(kRowsShown, s.rows.size());
    return s.in_page && s.row >= shown ? s.row - shown + 1 : 0;
}
float page_step(const State &s) { return s.pages.size() > 5 ? 52.0f : 62.0f; }
float page_height(const State &s) { return s.pages.size() > 5 ? 44.0f : 50.0f; }

void draw_menu(Canvas &c, const Font &f, const State &s) {
    if (s.page < s.pages.size()) c.text(f, s.pages[s.page], kLeft, kTitleY, kTitleSize, kStroke, kBright);

    const size_t shown = std::min(kRowsShown, s.rows.size());
    const size_t first = first_row(s);
    for (size_t i = 0; i < shown; ++i) {
        const Row &r = s.rows[first + i];
        const bool on = s.in_page && first + i == s.row;
        const float top = kRowsTop + kRowStep * (float)i, mid = top + kRowHeight * 0.5f;
        const Color color = !r.enabled ? kDim : on ? kBright : kText;
        if (on) c.rect(kLeft, top, kRight - kLeft, kRowHeight, kRowOn);
        c.text(f, r.label, kLeft + kIndent, mid, kRowSize, kStroke, color);
        if (!r.action) {
            arrow(c, kPrevX, mid - kArrowUp, -1, 0, color);
            c.text(f, r.value, kValueX, mid, kValueSize, kStroke, color, Align::Center);
        }
        arrow(c, kNextX, mid - kArrowUp, 1, 0, color);
    }
    const float bottom = kRowsTop + kRowStep * (float)shown - (kRowStep - kRowHeight);
    scroll_arrows(c, first, shown, s.rows.size());
    help_text(c, f, s.help, bottom, s.prompt ? kBright : kText);

    const std::string back = !s.restart_pending ? "Back" : s.in_page ? "Back. Closing restarts the game" : "Close and restart the game";
    const float left = (kLeft + kRight) * 0.5f - (40 + f.width(back, kValueSize)) * 0.5f;
    const Color color = s.restart_pending ? kBright : kText;
    c.stroke({{left + 13, kBackY - 9}, {left + 23, kBackY + 9}, {left + 3, kBackY + 9}}, true, 3, color);
    c.text(f, back, left + 40, kBackY, kValueSize, kStroke, color);

    if (s.in_page && s.row < s.rows.size())
        c.text(f, s.rows[s.row].action ? "Select" : s.rows[s.row].value, kScopeX, kScopeValueY, 20, kStroke, kBright, Align::Center);

    const float height = page_height(s), step = page_step(s);
    for (size_t i = 0; i < s.pages.size(); ++i) {
        const bool on = i == s.page;
        const float top = kPagesTop + step * (float)i;
        box(c, f, s.pages[i], top, height, on ? kBright : kText, !on ? 0x000000 : s.in_page ? kPageOn : kRowOn);
    }
}

int render(void *, RecompRuntimeUi *ui, unsigned *argb, int restart_pending) {
    static const Canvas background = [] { Canvas c(kWidth / kPixel, kHeight / kPixel, kPixel); draw_background(c); return c; }();
    static State drawn;
    State s = read_state(ui, restart_pending != 0);
    if (s == drawn) return 0;
    Canvas c = background;
    draw_menu(c, font(), s);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    drawn = std::move(s);
    return 1;
}

/* What a click at a picture pixel means: the same places draw_menu() uses. */
int hit(void *, RecompRuntimeUi *ui, int px, int py, int *index) {
    const float x = (float)(px * kPixel), y = (float)(py * kPixel);
    const State s = read_state(ui, false);
    if (x >= kPagesX && x < kPagesX + kPageWidth) {
        for (size_t i = 0; i < s.pages.size(); ++i) {
            const float top = kPagesTop + page_step(s) * (float)i;
            if (y >= top && y < top + page_height(s)) { *index = (int)i; return RECOMP_UI_PSX_MENU_HIT_PAGE; }
        }
        return RECOMP_UI_PSX_MENU_HIT_NONE;
    }
    if (x < kLeft || x >= kRight) return RECOMP_UI_PSX_MENU_HIT_NONE;
    if (y >= kBackY - 22 && y < kBackY + 22) return RECOMP_UI_PSX_MENU_HIT_BACK;
    const size_t first = first_row(s), shown = std::min(kRowsShown, s.rows.size());
    for (size_t i = 0; i < shown; ++i) {
        const float top = kRowsTop + kRowStep * (float)i;
        if (y < top || y >= top + kRowHeight) continue;
        *index = (int)(first + i);
        if (x >= kNextX - 22) return RECOMP_UI_PSX_MENU_HIT_NEXT;
        return !s.rows[first + i].action && x >= kPrevX - 22 && x < kPrevX + 22 ? RECOMP_UI_PSX_MENU_HIT_PREVIOUS
                                                                                : RECOMP_UI_PSX_MENU_HIT_ROW;
    }
    return RECOMP_UI_PSX_MENU_HIT_NONE;
}

/* ---- the pages every Syphon Filter port has ---- */
const char *const kWindowSize[] = {"1x", "2x", "3x", "4x"};
const char *const kSmoothing[] = {"Game default", "Smooth", "Sharp"};
RecompUiPsxMenuRow row(const char *page, const char *label, const char *help, const char *key) {
    RecompUiPsxMenuRow r{};
    r.page = page; r.label = label; r.help = help; r.key = key;
    return r;
}
std::vector<RecompUiPsxMenuRow> make_rows(const RecompUiPsxMenuRow *game, int count) {
    std::vector<RecompUiPsxMenuRow> v = {
        row("Display", "Fullscreen", "Windowed, borderless or exclusive fullscreen.", "display.fullscreen"),
        row("Display", "Window size", "Window width in steps of 320 pixels. Windowed mode only.", "display.window_scale"),
        row("Display", "Scanlines", "Dark gaps between display lines, like a CRT.", "display.scanlines"),
        row("Display", "Smoothing", "Smooth blends pixels. Sharp keeps hard edges.", "display.smoothing"),
        row("Display", "Dithering", "Off shows true colour. Console is the original pattern.", "display.dithering"),
        row("Graphics", "Renderer", "Applies with a restart when the menu closes.", "graphics.renderer"),
        row("Graphics", "Internal resolution", "Higher is sharper and uses more GPU.", "graphics.internal_resolution"),
        row("Graphics", "PGXP precision", "Steadier 3D: polygons stop wobbling. Applies with a quick restart.", "graphics.pgxp"),
        row("Graphics", "Antialiasing", "Smooths the jagged edges of the finished picture.", "graphics.antialiasing"),
        row("Graphics", "CRT filter", "A period TV look. Applies with a quick restart.", "graphics.crt_filter"),
        row("Audio", "Volume", "How loud the game plays.", "audio.volume"),
    };
    v[1].choices = kWindowSize; v[1].choice_count = 4;
    v[3].choices = kSmoothing; v[3].choice_count = 3;
    v.back().step = 10;
    v.insert(v.end(), game, game + count);
    v.push_back(row("System", "Pause in menu", "Stop the game while this menu is open.", "system.pause_in_menu"));
    v.push_back(row("System", "Restart game", "Start again from the boot screen. Unsaved progress is lost.", "system.restart_game"));
    v.push_back(row("System", "Return to launcher", "Close the game and go back to the launcher.", "system.return_to_launcher"));
    v.push_back(row("System", "Quit", "Close the game.", "system.quit"));
    return v;
}

}  // namespace

extern "C" const RecompUiPsxMenuLook *port_menu_look_syphon_filter(const RecompUiPsxMenuRow *game_rows, int count) {
    static std::vector<RecompUiPsxMenuRow> rows;
    static RecompUiPsxMenuLook look;
    rows = make_rows(game_rows, game_rows ? count : 0);
    look = {kWidth / kPixel, kHeight / kPixel, render, nullptr, rows.data(), (int)rows.size(), hit};
    return &look;
}
