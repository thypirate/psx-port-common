/* menu_look.cpp -- see menu_look.h. */
#include "menu_look.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace port_menu {
namespace {

/* ---- the pages every port has ---- */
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
    for (int i = 0; i < count; ++i) {
        const auto same = std::find_if(v.begin(), v.end(), [&](const RecompUiPsxMenuRow &r) {
            return !std::strcmp(r.page, game[i].page) &&
                   (!std::strcmp(r.label, game[i].label) || (r.key && game[i].key && !std::strcmp(r.key, game[i].key)));
        });
        RecompUiPsxMenuRow own = game[i];
        if (own.package) own.key = nullptr;  /* it only named the row to replace */
        if (same != v.end()) *same = own;
        else v.push_back(own);
    }
    v.push_back(row("System", "Pause in menu", "Stop the game while this menu is open.", "system.pause_in_menu"));
    v.push_back(row("System", "Restart game", "Start again from the boot screen. Unsaved progress is lost.", "system.restart_game"));
    v.push_back(row("System", "Return to launcher", "Close the game and go back to the launcher.", "system.return_to_launcher"));
    v.push_back(row("System", "Quit", "Close the game.", "system.quit"));
    return v;
}

/* A look with its own copy of the rows and the last state it drew. */
struct Shown {
    const Painting *painting;
    std::vector<RecompUiPsxMenuRow> rows;
    RecompUiPsxMenuLook look;
    std::unique_ptr<Canvas> background;
    State drawn;
};

int render(void *context, RecompRuntimeUi *ui, unsigned *argb, int restart_pending) {
    Shown &shown = *static_cast<Shown *>(context);
    const Painting &p = *shown.painting;
    if (!shown.background) {
        shown.background.reset(new Canvas(p.width / p.pixel, p.height / p.pixel, p.pixel));
        p.background(*shown.background);
    }
    State s = read_state(ui, restart_pending != 0);
    if (s == shown.drawn) return 0;
    Canvas c = *shown.background;
    p.draw(c, s);
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    shown.drawn = std::move(s);
    return 1;
}

int hit(void *context, RecompRuntimeUi *ui, int x, int y, int *index) {
    const Painting &p = *static_cast<Shown *>(context)->painting;
    return p.hit(read_state(ui, false), (float)(x * p.pixel), (float)(y * p.pixel), index);
}

std::string each_letter(std::string s, char from, char to, int by) {
    for (char &c : s) if (c >= from && c <= to) c = (char)(c + by);
    return s;
}

}  // namespace

const RecompUiPsxMenuLook *make_look(const Painting &painting, const RecompUiPsxMenuRow *game_rows, int count) {
    static std::unique_ptr<Shown> shown;  /* a port has one look */
    shown.reset(new Shown{&painting, make_rows(game_rows, game_rows ? count : 0), {}, nullptr, {}});
    shown->look = {painting.width / painting.pixel, painting.height / painting.pixel, render, shown.get(),
                   shown->rows.data(), (int)shown->rows.size(), hit};
    return &shown->look;
}

std::string upper(std::string s) { return each_letter(std::move(s), 'a', 'z', 'A' - 'a'); }
std::string lower(std::string s) { return each_letter(std::move(s), 'A', 'Z', 'a' - 'A'); }

std::vector<std::string> wrap(const Font &f, const std::string &text, float size, float width, bool balance) {
    auto lines_at = [&](float limit) {
        std::vector<std::string> lines;
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find(' ', at), text.size());
            const std::string word = text.substr(at, end - at);
            if (lines.empty() || f.width(lines.back() + " " + word, size) > limit) lines.push_back(word);
            else lines.back() += " " + word;
            at = end + 1;
        }
        return lines;
    };
    std::vector<std::string> lines = lines_at(width);
    if (!balance || lines.size() < 2) return lines;
    float low = 0, high = width;  /* the narrowest width that needs no more lines */
    while (high - low > 1) {
        const float mid = (low + high) * 0.5f;
        if (lines_at(mid).size() > lines.size()) low = mid;
        else high = mid;
    }
    return lines_at(high);
}

std::string help_line(const State &s) {
    if (!s.restart_pending || s.prompt) return s.help;
    return (s.help.empty() ? "" : s.help + " ") + "Closing restarts the game: save first.";
}

}  // namespace port_menu
