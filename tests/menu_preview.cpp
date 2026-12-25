/* menu_preview.cpp -- draws a menu look without a game: every page of a menu
 * like the PSX provider's, as <out>/<name>.ppm (enlarged to 1280 x 720).
 * Fails when a text does not fit. Build: tests/menu_preview.sh. */
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "menu_canvas.h"
#include "menu_looks.h"
#include "menu_state.h"
#include "recomp_runtime_ui.h"
#include "recomp_ui_psx_menu.h"

extern "C" const unsigned char port_menu_font_michroma[];
extern "C" const unsigned port_menu_font_michroma_size;

/* The provider's choices behind the look's rows, and a port's own page. */
static const char *const kRenderer[] = {"Software", "OpenGL", "Vulkan"},
    *const kIres[] = {"1x (Native)", "2x", "3x", "4x", "5x", "6x", "8x"}, *const kAa[] = {"Off", "FXAA", "FXAA (high quality)", "SMAA"},
    *const kDither[] = {"Off (true colour)", "Console", "Fine"}, *const kFull[] = {"Windowed", "Borderless", "Exclusive"},
    *const kOnOff[] = {"Off", "On"}, *const kShape[] = {"4:3", "16:9", "Up to 21:9"};
static const std::map<std::string, std::vector<const char *>> kChoices = {
    {"display.fullscreen", {std::begin(kFull), std::end(kFull)}}, {"display.dithering", {std::begin(kDither), std::end(kDither)}},
    {"graphics.renderer", {std::begin(kRenderer), std::end(kRenderer)}}, {"graphics.internal_resolution", {std::begin(kIres), std::end(kIres)}},
    {"graphics.antialiasing", {std::begin(kAa), std::end(kAa)}}};
static const RecompUiPsxMenuRow kGame[] = {
    {"Game", "Smooth motion", "Shows in-between frames for smoother movement.", nullptr, kOnOff, 2, 0, "p", "f", "smooth", kOnOff},
    {"Game", "Picture shape", "Widescreen shows more of the area at the sides.", nullptr, kShape, 3, 0, "p", "f", "shape", kShape},
    {"Game", "Steady geometry", "Keeps walls and floors from wobbling.", "graphics.pgxp", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr}};
static std::vector<RecompRuntimeUiItem> g_items;
static std::map<std::string, int> g_values = {{"graphics.renderer", 1}, {"graphics.internal_resolution", 3}, {"graphics.pgxp", 1},
    {"graphics.antialiasing", 3}, {"audio.volume", 80}, {"display.window_scale", 4}, {"system.pause_in_menu", 1},
    {"smooth", 1}, {"shape", 1}};
static RecompRuntimeUiItem make_item(const RecompUiPsxMenuRow &r) {
    const std::string key = r.key ? r.key : r.option;
    const bool action = key.rfind("system.", 0) == 0 && key != "system.pause_in_menu";
    RecompRuntimeUiItem i{r.key ? r.key : r.option, r.page, r.label, r.help, action ? RECOMP_RUNTIME_UI_ACTION : RECOMP_RUNTIME_UI_BOOL,
                          0, action ? 0 : 1, action ? 0 : 1, nullptr, 0, nullptr};
    const auto known = kChoices.find(key);
    if (key == "audio.volume") { i.type = RECOMP_RUNTIME_UI_INT; i.maximum = 100; i.step = r.step; }
    if (r.choices || known != kChoices.end()) {
        i.type = RECOMP_RUNTIME_UI_CHOICE;
        i.choices = r.choices ? r.choices : known->second.data();
        i.choice_count = r.choices ? (size_t)r.choice_count : known->second.size();
        i.minimum = key == "display.window_scale" ? 1 : 0;
        i.maximum = i.minimum + (int)i.choice_count - 1;
    }
    return i;
}
static int get(void *, const RecompRuntimeUiItem *i, int *v) { *v = g_values[i->key]; return 1; }
static int set(void *, const RecompRuntimeUiItem *i, int v) { g_values[i->key] = v; return 1; }
static int enabled(void *, const RecompRuntimeUiItem *) { return 1; }

static int g_fail = 0;
static void save(const std::string &path, const unsigned *px, int w, int h) {
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f) { ++g_fail; return; }
    const int n = 1280 / w;
    std::fprintf(f, "P6\n%d %d\n255\n", w * n, h * n);
    for (int y = 0; y < h * n; ++y)
        for (int x = 0; x < w * n; ++x) {
            const unsigned c = px[(y / n) * w + x / n];
            const unsigned char rgb[] = {(unsigned char)(c >> 16), (unsigned char)(c >> 8), (unsigned char)c};
            std::fwrite(rgb, 1, 3, f);
        }
    std::fclose(f);
}

int main(int argc, char **argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    const RecompUiPsxMenuLook *look = port_menu_look_syphon_filter(kGame, 3);
    for (int i = 0; i < look->row_count; ++i) g_items.push_back(make_item(look->rows[i]));
    RecompRuntimeUiConfig cfg{};
    cfg.items = g_items.data();
    cfg.item_count = g_items.size();
    cfg.callbacks.get_value = get; cfg.callbacks.set_value = set; cfg.callbacks.is_enabled = enabled;
    RecompRuntimeUi *ui = recomp_runtime_ui_create(&cfg);
    std::vector<unsigned> px((size_t)look->width * (size_t)look->height);
    auto shot = [&](const char *name, int pending = 0) {
        if (!look->render(look->context, ui, px.data(), pending)) { std::printf("FAIL %s: nothing drawn\n", name); ++g_fail; }
        if (look->render(look->context, ui, px.data(), pending)) { std::printf("FAIL %s: redrawn unchanged\n", name); ++g_fail; }
        save(out + "/" + name + ".ppm", px.data(), look->width, look->height);
    };
    auto press = [&](RecompRuntimeUiInput in, int n = 1) { while (n--) recomp_runtime_ui_handle_input(ui, in, 1, 0); };
    recomp_runtime_ui_open(ui);
    shot("pages");
    const port_menu::Font font(port_menu_font_michroma, port_menu_font_michroma_size);
    for (const char *page : {"Display", "Graphics", "Audio", "Game", "System"}) {
        recomp_runtime_ui_open_section(ui, page);
        shot(page);
        for (size_t i = 0; i < recomp_runtime_ui_view_page_row_count(ui); ++i, press(RECOMP_RUNTIME_UI_INPUT_DOWN)) {
            const port_menu::State s = port_menu::read_state(ui, false);
            const float help = font.width(s.help, 22), label = font.width(s.rows[i].label, 23);
            if (help > 2 * 600 || s.help.empty() || label > 372) { std::printf("FAIL text: %s %.0f %.0f\n", s.rows[i].label.c_str(), label, help); ++g_fail; }
            const RecompRuntimeUiItem *item = nullptr;
            for (const auto &k : g_items) if (s.rows[i].label == k.label) item = &k;
            const int before = item ? g_values[item->key] : 0;
            for (size_t c = 0; item && c < item->choice_count; ++c) {
                g_values[item->key] = item->minimum + (int)c;
                const std::string v = port_menu::read_state(ui, false).rows[i].value;
                if (font.width(v, 21) > 206) { std::printf("FAIL value: %s %.0f\n", v.c_str(), font.width(v, 21)); ++g_fail; }
            }
            if (item) g_values[item->key] = before;
        }
    }
    recomp_runtime_ui_open_section(ui, "Graphics");
    press(RECOMP_RUNTIME_UI_INPUT_DOWN, 2);
    shot("Graphics-pgxp");
    shot("Graphics-restart", 1);
    /* Clicks land on what is drawn there (picture pixels are half the units). */
    const struct { int x, y, hit, index; } clicks[] = {
        {1000, 420, RECOMP_UI_PSX_MENU_HIT_PAGE, 0}, {1000, 660, RECOMP_UI_PSX_MENU_HIT_PAGE, 4}, {200, 143, RECOMP_UI_PSX_MENU_HIT_ROW, 0},
        {514, 201, RECOMP_UI_PSX_MENU_HIT_PREVIOUS, 1}, {754, 259, RECOMP_UI_PSX_MENU_HIT_NEXT, 2}, {440, 628, RECOMP_UI_PSX_MENU_HIT_BACK, 0},
        {1036, 168, RECOMP_UI_PSX_MENU_HIT_NONE, 0}, {300, 480, RECOMP_UI_PSX_MENU_HIT_NONE, 0}};
    for (const auto &k : clicks) {
        int index = 0;
        const int got = look->hit(look->context, ui, k.x / 2, k.y / 2, &index);
        if (got != k.hit || index != k.index) { std::printf("FAIL click %d,%d: %d %d\n", k.x, k.y, got, index); ++g_fail; }
    }
    recomp_runtime_ui_open_section(ui, "System");
    press(RECOMP_RUNTIME_UI_INPUT_DOWN);
    shot("System-restart-row");
    recomp_runtime_ui_set_status(ui, "Press again to restart the game. Unsaved progress is lost.");
    shot("System-prompt");
    recomp_runtime_ui_destroy(ui);
    std::printf(g_fail ? "menu_preview: %d failure(s)\n" : "menu_preview: ok\n", g_fail);
    return g_fail != 0;
}
