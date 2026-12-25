/* look_syphon_filter.cpp -- the Syphon Filter ports' in-game menu: a metal
 * frame around a grid panel, a scope showing the current value, the pages as
 * boxes. Drawn here from scratch; no game art. */
#include "menu_looks.h"

#include <algorithm>
#include "menu_canvas.h"
#include "menu_state.h"
#include "recomp_ui_psx_menu.h"

extern "C" const unsigned char port_menu_font_michroma[];
extern "C" const unsigned port_menu_font_michroma_size;

namespace {
using namespace port_menu;

/* ---- tune here: 1280 x 720 design units, colours 0xRRGGBB ---- */
constexpr int kWidth = 1280, kHeight = 720, kPixel = 2;
constexpr Color kText = 0x94A0F0, kBright = 0xEFE6FF, kDim = 0x4A5088;
constexpr Color kRowOn = 0x2A2F78, kPageOn = 0x1C1A3C, kGrid = 0x2A2050;
constexpr Color kOutline = 0x8B97F5, kScope = 0x4A55C8, kScopeFine = 0x7E8BF2;
constexpr float kStroke = 1.35f;                                      /* letter weight */
constexpr float kTitleSize = 32, kRowSize = 23, kValueSize = 21, kHelpSize = 21.5f, kPageSize = 22;
constexpr float kLeft = 104, kRight = 776, kTitleY = 82;              /* the panel */
constexpr float kRowsTop = 116, kRowStep = 58, kRowHeight = 54;
constexpr size_t kRowsShown = 6;
constexpr float kIndent = 13, kArrowUp = 1;                           /* row text; arrows sit a little high */
constexpr float kPrevX = 514, kValueX = 634, kNextX = 754;
constexpr float kHelpGap = 22, kHelpLine = 35, kHelpWidth = 644;
constexpr float kBackY = 628;
constexpr float kScopeX = 1036, kScopeY = 168, kScopeValueY = 281;
constexpr float kPagesX = 884, kPagesTop = 396, kPageWidth = 340;

const std::vector<Path> kPanel = {{{48, 14}, {760, 14}, {790, 34}, {828, 66}, {828, 646}, {786, 704}, {470, 704}, {446, 686},
                                   {60, 686}, {18, 646}, {18, 560}, {46, 530}, {46, 300}, {18, 268}, {18, 44}},
                                  {{96, 44}, {76, 70}, {76, 640}, {96, 664}, {772, 664}, {800, 630}, {800, 64}, {780, 44}}};
const std::vector<Path> kScopeFrame = {{{828, 44}, {1064, 44}, {1090, 14}, {1216, 14}, {1260, 58}, {1260, 304}, {1216, 346},
                                        {1080, 346}, {1056, 324}, {880, 324}, {828, 380}},
                                       {{856, 60}, {856, 292}, {868, 304}, {1196, 304}, {1216, 290}, {1216, 76}, {1200, 60}}};

void draw_background(Canvas &c) {
    c.clear(0x000000);
    auto grid = [](float x, float y) {
        const float gx = x - 44.0f * (float)(int)(x / 44.0f), gy = y - 44.0f * (float)(int)(y / 44.0f);
        return gx < 1.5f || gy < 1.5f ? kGrid : (Color)0x000000;
    };
    c.fill({kPanel[1]}, grid);
    c.fill({kScopeFrame[1]}, grid);
    const FractalNoise noise(8, 1);
    auto metal = [&](float x, float y) {
        const float n = noise.at(x, y, 0.012f, 0.05f, 3);
        auto level = [](float v) { return (Color)(std::min(1.0f, std::max(0.0f, v)) * 255.0f + 0.5f); };
        return level(0.22f) << 16 | level(1.5f * n - 0.42f) << 8 | level(1.05f - 0.9f * n);
    };
    c.fill(kPanel, metal);
    c.fill(kScopeFrame, metal);
    for (const Path &p : kPanel) c.stroke(p, true, 2.5f, kOutline);
    c.stroke(kScopeFrame[0], false, 2.5f, kOutline);  /* open where it meets the panel */
    c.stroke(kScopeFrame[1], true, 2.5f, kOutline);
    c.rect(34.75f, 300, 2.5f, 226, kOutline);
    c.rect(30, 698.75f, 410, 2.5f, kOutline);
    c.rect(840, 26.75f, 230, 2.5f, kOutline);

    c.ring(kScopeX, kScopeY, 76, 5, kScope);
    c.ring(kScopeX, kScopeY, 42, 3, kScope);
    for (float side : {-1.0f, 1.0f}) {
        c.rect(kScopeX - 2.5f, kScopeY + side * 64 - 26, 5, 52, kScope);
        c.rect(kScopeX + side * 64 - 26, kScopeY - 2.5f, 52, 5, kScope);
        c.rect(kScopeX + side * 42 - 1.5f, kScopeY - 6, 3, 12, kScopeFine);
        c.rect(kScopeX + side * 56 - 1.5f, kScopeY - 6, 3, 12, kScopeFine);
    }
    c.rect(kScopeX - 1.5f, kScopeY - 22, 3, 44, kScopeFine);
    c.rect(kScopeX - 22, kScopeY - 1.5f, 44, 3, kScopeFine);
}

void arrow(Canvas &c, float x, float y, float dx, float dy, Color color) {
    if (dx != 0) c.fill({{{x - dx * 5, y - 8}, {x - dx * 5, y + 8}, {x + dx * 5, y}}}, color);
    else c.fill({{{x - 8, y - dy * 5}, {x + 8, y - dy * 5}, {x, y + dy * 5}}}, color);
}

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
    if (first > 0) arrow(c, 788, kRowsTop + 10, 0, -1, kBright);
    if (first + shown < s.rows.size()) arrow(c, 788, bottom - 10, 0, 1, kBright);

    float y = bottom + kHelpGap + kHelpLine * 0.5f;
    const Color help = s.prompt ? kBright : kText;
    std::string line;
    for (size_t at = 0; at < s.help.size();) {
        const size_t end = std::min(s.help.find(' ', at), s.help.size());
        const std::string word = s.help.substr(at, end - at), next = line.empty() ? word : line + " " + word;
        if (!line.empty() && f.width(next, kHelpSize) > kHelpWidth) {
            c.text(f, line, kLeft + kIndent, y, kHelpSize, kStroke, help);
            y += kHelpLine;
            line = word;
        } else {
            line = next;
        }
        at = end + 1;
    }
    if (!line.empty()) c.text(f, line, kLeft + kIndent, y, kHelpSize, kStroke, help);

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
        const Color color = on ? kBright : kText;
        c.rect(kPagesX, top, kPageWidth, height, !on ? 0x000000 : s.in_page ? kPageOn : kRowOn);
        c.frame(kPagesX, top, kPageWidth, height, 3, color);
        c.text(f, s.pages[i], kPagesX + kPageWidth * 0.5f, top + height * 0.5f, kPageSize, kStroke, color, Align::Center);
    }
}

int render(void *, RecompRuntimeUi *ui, unsigned *argb, int restart_pending) {
    static const Font font(port_menu_font_michroma, port_menu_font_michroma_size);
    static const Canvas background = [] { Canvas c(kWidth / kPixel, kHeight / kPixel, kPixel); draw_background(c); return c; }();
    static State drawn;
    State s = read_state(ui, restart_pending != 0);
    if (s == drawn) return 0;
    Canvas c = background;
    draw_menu(c, font, s);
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
