/* menu_preview.cpp -- draws the menu looks without a game: every page of a
 * menu like the PSX provider's, as <out>/<look>-<name>.ppm (enlarged to
 * 1280 x 720), then its save states screen and launcher pictures. Fails when a text does not fit or a click misses. Build:
 * tests/menu_preview.sh. */
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "common/launcher_look.h"
#include "menu_canvas.h"
#include "menu_looks.h"
#include "menu_state.h"
#include "psx_savestate_menu.h"
#include "recomp_runtime_ui.h"
#include "recomp_ui_psx_menu.h"

extern "C" const unsigned char port_menu_font_yanonekaffeesatz_bold[], port_menu_font_michroma[], port_menu_font_kronaone[], port_menu_font_kanit_semibolditalic[], port_menu_font_oxanium_extrabold[];
extern "C" const unsigned port_menu_font_yanonekaffeesatz_bold_size, port_menu_font_michroma_size, port_menu_font_kronaone_size, port_menu_font_kanit_semibolditalic_size, port_menu_font_oxanium_extrabold_size;

/* The provider's choices behind the look's rows, and a port's own page. */
static const char *const kRenderer[] = {"Software", "OpenGL", "Vulkan"},
    *const kIres[] = {"1x (Native)", "2x", "3x", "4x", "5x", "6x", "8x"}, *const kAa[] = {"Off", "FXAA", "FXAA (high quality)", "SMAA"},
    *const kDither[] = {"Off (true colour)", "Console", "Fine"}, *const kFull[] = {"Windowed", "Borderless", "Exclusive"},
    *const kOnOff[] = {"Off", "On"}, *const kShape[] = {"4:3", "16:9", "Up to 21:9"};
static const std::map<std::string, std::vector<const char *>> kChoices = {
    {"display.fullscreen", {std::begin(kFull), std::end(kFull)}}, {"display.dithering", {std::begin(kDither), std::end(kDither)}},
    {"graphics.renderer", {std::begin(kRenderer), std::end(kRenderer)}}, {"graphics.internal_resolution", {std::begin(kIres), std::end(kIres)}},
    {"graphics.antialiasing", {std::begin(kAa), std::end(kAa)}}};
static const char *const kRate[] = {"30 fps", "60 fps"}, *const kFar[] = {"Original", "Farther"}, *const kDiscs[] = {"Disc 1", "Disc 2"};
static const RecompUiPsxMenuRow kSyphonFilter[] = {
    {"Game", "Smooth motion", "Shows in-between frames for smoother movement.", nullptr, kOnOff, 2, 0, "p", "f", "smooth", kOnOff},
    {"Game", "Picture shape", "Widescreen shows more of the area at the sides.", nullptr, kShape, 3, 0, "p", "f", "shape", kShape},
    {"Game", "Steady geometry", "Keeps walls and floors from wobbling.", "graphics.pgxp", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr},
    {"Game", "Selected disc", "Choose a disc, then Insert disc and resume.", "media.disc", kDiscs, 2, 0, nullptr, nullptr, nullptr, nullptr},
    {"Game", "Insert disc and resume", "Change the disc while the game keeps running.", "media.insert", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr}};  /* the last two: SF2 */
static const RecompUiPsxMenuRow kPorsche[] = {
    {"Game", "Frame rate", "60 fps is smoother. 30 fps is the original picture speed.", nullptr, kRate, 2, 0, "p", "f", "smooth", kRate},
    {"Game", "Picture shape", "Widescreen shows more of the track at the sides.", nullptr, kShape, 3, 0, "p", "f", "shape", kShape},
    {"Game", "Steady geometry", "Keeps the road and walls from wobbling.", "graphics.pgxp", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr}};
static const RecompUiPsxMenuRow kSpider[] = {
    {"Game", "Camera stick", "Turn the camera around the hero with the right stick.", nullptr, kOnOff, 2, 0, "p", "f", "smooth", kOnOff},
    {"Game", "View distance", "How far the city is drawn.", nullptr, kFar, 2, 0, "p", "f", "shape", kFar},
    {"Game", "Steady walls", "Keeps walls and streets from wobbling.", "graphics.pgxp", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr}};
static const RecompUiPsxMenuRow kCircuit[] = {
    {"Game", "Frame rate", "60 fps is smoother. 30 fps is the original picture speed.", nullptr, kRate, 2, 0, "p", "f", "smooth", kRate},
    {"Game", "Picture shape", "Widescreen shows more of the track.", nullptr, kShape, 3, 0, "p", "f", "shape", kShape},
    {"Game", "Steady track", "Keeps the track from wobbling.", "graphics.pgxp", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr}};
static const char *const kDukeSmooth[] = {"Original", "Smooth"};
static const char *const kDukeAspect[] = {"4:3", "16:9", "21:9", "Fit window"};
static const char *const kDukeSideBars[] = {"Black", "Mirror", "Stretch", "Repeat"};
static const char *const kDukeMovies[] = {"Original", "Full height"};
static const char *const kDukeStick[] = {"Original", "Camera"};
static const char *const kDukeSpeed[] = {"Slow", "Normal", "Fast"};
static const char *const kDukeGeometry[] = {"Original", "Steady"};
static const RecompUiPsxMenuRow kDuke[] = {
    {"Game", "Smooth Motion", "Adds pictures between game updates. Original keeps the usual 12 to 30 fps.",
     nullptr, kDukeSmooth, 2, 0, nullptr, nullptr, "duke_smooth", nullptr},
    {"Game", "Aspect ratio", "Choose the width of the single-player view. Applies with a restart.",
     nullptr, kDukeAspect, 4, 0, nullptr, nullptr, "duke_aspect", nullptr},
    {"Game", "Side bars at 4:3", "Black, or a dimmed copy of the picture. Applies with a restart.",
     nullptr, kDukeSideBars, 4, 0, nullptr, nullptr, "duke_bars", nullptr},
    {"Game", "Wide movies", "Story movies at the full height of the screen. Nothing is cut off. Applies with a restart.",
     nullptr, kDukeMovies, 2, 0, nullptr, nullptr, "duke_movies", nullptr},
    {"Game", "Fill side gaps", "Draws the missing walls beside the camera in wide views. Applies with a restart.",
     nullptr, kOnOff, 2, 0, nullptr, nullptr, "duke_gaps", nullptr},
    {"Game", "Right stick", "Turn the view around Duke. Original leaves the stick unused.",
     nullptr, kDukeStick, 2, 0, nullptr, nullptr, "duke_stick", nullptr},
    {"Game", "Camera speed", "Set how fast the view turns and tilts.",
     nullptr, kDukeSpeed, 3, 0, nullptr, nullptr, "duke_speed", nullptr},
    {"Game", "Invert left and right", "Push right to look left.",
     nullptr, kOnOff, 2, 0, nullptr, nullptr, "duke_invert_x", nullptr},
    {"Game", "Invert up and down", "Push up to look down.",
     nullptr, kOnOff, 2, 0, nullptr, nullptr, "duke_invert_y", nullptr},
    {"Graphics", "Steady Geometry", "Walls and characters look steadier. Textures bend less. Applies with a restart.",
     "graphics.pgxp", kDukeGeometry, 2, 0, "p", "f", "duke_pgxp", kDukeGeometry}};
static const char *const kRoadRate[] = {"Original", "Smooth 60 fps"}, *const kRoadShape[] = {"4:3", "16:9"},
    *const kRoadGeometry[] = {"Original", "Steady"}, *const kRoadModels[] = {"Original", "Detailed"}, *const kRoadPad[] = {"Original", "Modern"};
static const RecompUiPsxMenuRow kRoadRash[] = {
    {"Game", "Frame rate", "Smooth shows races at 60 fps. Original varies, usually 22 to 28 fps.", nullptr, kRoadRate, 2, 0, "p", "f", "smooth", kRoadRate},
    {"Game", "Aspect ratio", "16:9 shows more at the sides in races. Menus and movies stay 4:3.", nullptr, kRoadShape, 2, 0, "p", "f", "shape", kRoadShape},
    {"Game", "Distant models", "Detailed keeps far bikes, riders and cars detailed.", nullptr, kRoadModels, 2, 0, "p", "f", "road_models", kRoadModels},
    {"Graphics", "Steady geometry", "Road lines do not jump and textures do not bend.", "graphics.pgxp", kRoadGeometry, 2, 0, "p", "f", "road_geometry", kRoadGeometry},
    {"Controls", "Gamepad", "Modern steers with the stick, and the triggers are throttle and brake.", nullptr, kRoadPad, 2, 0, "p", "f", "road_pad", kRoadPad}};
/* A click at a place in design units with the third row of Graphics selected. */
struct Click { int x, y, hit, index; };
struct Look {
    const char *name;
    const RecompUiPsxMenuLook *(*make)(const RecompUiPsxMenuRow *, int);
    const RecompUiPsxMenuRow *game;
    int game_rows;
    const port_menu::Font *font;
    bool capitals, together;                    /* label and value share `label` units */
    float label_size, label, value_size, value; /* text sizes and the room they have */
    std::vector<Click> clicks;
};
static std::vector<RecompRuntimeUiItem> g_items;
static std::map<std::string, int> g_values = {{"graphics.renderer", 1}, {"graphics.internal_resolution", 3}, {"graphics.pgxp", 1},
    {"graphics.antialiasing", 3}, {"audio.volume", 80}, {"display.window_scale", 4}, {"system.pause_in_menu", 1},
    {"smooth", 1}, {"shape", 1}};
static RecompRuntimeUiItem make_item(const RecompUiPsxMenuRow &r) {
    const std::string key = r.key ? r.key : r.option;
    const bool action = key == "media.insert" || (key.rfind("system.", 0) == 0 && key != "system.pause_in_menu");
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

static void check_look(const Look &l, const std::string &out) {
    g_items.clear();
    g_values = {{"graphics.renderer", 1}, {"graphics.internal_resolution", 3}, {"graphics.pgxp", 1}, {"graphics.antialiasing", 3},
                {"audio.volume", 80}, {"display.fullscreen", 1}, {"display.window_scale", 3}, {"system.pause_in_menu", 1},
                {"smooth", 1}, {"shape", 1}, {"duke_smooth", 1}, {"duke_aspect", 1}, {"duke_bars", 0},
                {"duke_movies", 1}, {"duke_gaps", 1}, {"duke_stick", 1}, {"duke_speed", 1},
                {"duke_invert_x", 0}, {"duke_invert_y", 0}, {"duke_pgxp", 1},
                {"road_models", 1}, {"road_geometry", 1}, {"road_pad", 1}};
    const RecompUiPsxMenuLook *look = l.make(l.game, l.game_rows);
    if (l.game == kDuke) {
        constexpr int geometry = 7;  /* Five Display rows, then the third Graphics row. */
        if (look->row_count != 24 || look->rows[geometry].key || !look->rows[geometry].package ||
            std::strcmp(look->rows[geometry].label, "Steady Geometry")) {
            std::printf("FAIL Duke geometry replacement\n");
            ++g_fail;
        }
    }
    for (int i = 0; i < look->row_count; ++i) g_items.push_back(make_item(look->rows[i]));
    RecompRuntimeUiConfig cfg{};
    cfg.items = g_items.data();
    cfg.item_count = g_items.size();
    cfg.callbacks.get_value = get; cfg.callbacks.set_value = set; cfg.callbacks.is_enabled = enabled;
    RecompRuntimeUi *ui = recomp_runtime_ui_create(&cfg);
    std::vector<unsigned> px((size_t)look->width * (size_t)look->height);
    auto shot = [&](const char *name, int pending = 0) {
        if (!look->render(look->context, ui, px.data(), pending)) { std::printf("FAIL %s %s: nothing drawn\n", l.name, name); ++g_fail; }
        if (look->render(look->context, ui, px.data(), pending)) { std::printf("FAIL %s %s: redrawn unchanged\n", l.name, name); ++g_fail; }
        save(out + "/" + l.name + "-" + name + ".ppm", px.data(), look->width, look->height);
    };
    auto press = [&](RecompRuntimeUiInput in, int n = 1) { while (n--) recomp_runtime_ui_handle_input(ui, in, 1, 0); };
    auto width = [&](std::string t, float size) {
        if (l.capitals) for (char &c : t) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        return l.font->width(t, size);
    };
    recomp_runtime_ui_open(ui);
    shot("pages");
    for (const char *page : {"Display", "Graphics", "Audio", "Game", "Controls", "System"}) {
        if (!std::strcmp(page, "Controls") && l.game != kRoadRash) continue;  /* only this look has the page */
        recomp_runtime_ui_open_section(ui, page);
        if (recomp_runtime_ui_view_page_row_count(ui) > 1) press(RECOMP_RUNTIME_UI_INPUT_DOWN);  /* the design's pictures show row 2 */
        shot(page);
        if (recomp_runtime_ui_view_page_row_count(ui) > 1) press(RECOMP_RUNTIME_UI_INPUT_UP);
        for (size_t i = 0; i < recomp_runtime_ui_view_page_row_count(ui); ++i, press(RECOMP_RUNTIME_UI_INPUT_DOWN)) {
            const port_menu::State s = port_menu::read_state(ui, false);
            const float label = width(s.rows[i].label, l.label_size);
            if (label > l.label || s.help.empty()) { std::printf("FAIL %s text: %s %.0f\n", l.name, s.rows[i].label.c_str(), label); ++g_fail; }
            const RecompRuntimeUiItem *item = nullptr;
            for (const auto &k : g_items) if (s.rows[i].label == k.label) item = &k;
            const int before = item ? g_values[item->key] : 0;
            for (size_t c = 0; item && c < item->choice_count; ++c) {
                g_values[item->key] = item->minimum + (int)c;
                const std::string v = port_menu::read_state(ui, false).rows[i].value;
                const float w = width(v, l.value_size) + (l.together ? label : 0);
                if (w > l.value) { std::printf("FAIL %s value: %s %.0f\n", l.name, v.c_str(), w); ++g_fail; }
            }
            if (item) g_values[item->key] = before;
        }
    }
    recomp_runtime_ui_open_section(ui, "Graphics");
    press(RECOMP_RUNTIME_UI_INPUT_DOWN, 2);
    shot("Graphics-pgxp");
    shot("Graphics-restart", 1);
    for (const Click &k : l.clicks) {  /* picture pixels are half the units */
        int index = 0;
        const int got = look->hit(look->context, ui, k.x / 2, k.y / 2, &index);
        if (got != k.hit || index != k.index) { std::printf("FAIL %s click %d,%d: %d %d\n", l.name, k.x, k.y, got, index); ++g_fail; }
    }
    recomp_runtime_ui_open_section(ui, "System");
    press(RECOMP_RUNTIME_UI_INPUT_DOWN);
    recomp_runtime_ui_set_status(ui, "Press again to restart the game. Unsaved progress is lost.");
    shot("System-prompt");
    recomp_runtime_ui_destroy(ui);
}

/* Slots as the runtime gives them: three used, one without a picture. */
static void check_states(const char *name, const PsxSavestateMenuPainter *p, const std::string &out) {
    enum { W = 128, H = 96, SLOTS = 12 };
    std::vector<uint32_t> picture((size_t)(W * H));
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) picture[(size_t)(y * W + x)] = 0xFF000000u | (uint32_t)(x * 2) << 16 | (uint32_t)(y * 2) << 8 | ((x / 16 + y / 16) % 2 ? 160u : 60u);
    std::vector<PsxSavestateMenuSlot> slots(SLOTS);
    for (int i : {0, 1, 11}) { slots[(size_t)i].used = 1; slots[(size_t)i].saved_at = 1798300800 + i * 86400; }
    slots[0].thumb = slots[11].thumb = picture.data();
    std::vector<uint32_t> px((size_t)p->width * (size_t)p->height);
    const struct { const char *name; int selected; const char *blocked; } views[] = {
        {"picture", 0, ""}, {"empty", 2, ""}, {"last", 11, ""}, {"blocked", 1, "SAVE STATES ARE OFF IN HARDCORE MODE"}};
    for (const auto &v : views) {
        const PsxSavestateMenuView view = {v.selected, SLOTS, slots.data(), W, H, v.blocked};
        if (!p->paint(p->context, &view, px.data())) { std::printf("FAIL %s states %s: nothing drawn\n", name, v.name); ++g_fail; }
        save(out + "/" + name + "-states-" + v.name + ".ppm", px.data(), p->width, p->height);
    }
}
static void check_launcher(const char *name, const RecompLauncherLook *l, const std::string &out) {
    LauncherTheme t = launcher_theme_default();
    l->theme(l->context, &t);
    std::vector<unsigned> px(640 * 400);
    if (l == port_launcher_look_duke_nukem()) {
        const auto &a = t.accent2;
        if (a.r != 168 / 255.f || a.g != 184 / 255.f || a.b != 0 || a.a != 1) {
            std::printf("FAIL Duke launcher heading colour\n");
            ++g_fail;
        }
        for (auto size : {std::pair<int, int>{1, 1}, {512, 64}, {64, 512}}) {
            const int w = size.first, h = size.second;
            if (!l->background(l->context, px.data(), w, h) || !l->cover(l->context, px.data(), w, h) ||
                px[(h / 2) * w] != px[0] || (h == 512 && px[(h / 2 + 20) * w + w / 2] == px[0]) ||
                (w > 1 && px[(h / 2) * w + w / 2] == px[0])) {
                std::printf("FAIL Duke launcher %dx%d\n", w, h);
                ++g_fail;
            }
        }
    }
    if (!l->background(l->context, px.data(), 640, 400)) { std::printf("FAIL %s launcher\n", name); ++g_fail; }
    save(out + "/" + name + "-launcher.ppm", px.data(), 640, 400);
    if (!l->cover(l->context, px.data(), 160, 110)) { std::printf("FAIL %s cover\n", name); ++g_fail; }
    save(out + "/" + name + "-cover.ppm", px.data(), 160, 110);
}

int main(int argc, char **argv) {
    const std::string out = argc > 1 ? argv[1] : ".";
    const port_menu::Font michroma(port_menu_font_michroma, port_menu_font_michroma_size),
        michroma_lower(port_menu_font_michroma, port_menu_font_michroma_size, false),
        krona(port_menu_font_kronaone, port_menu_font_kronaone_size, false),
        kanit(port_menu_font_kanit_semibolditalic, port_menu_font_kanit_semibolditalic_size, false),
        oxanium(port_menu_font_oxanium_extrabold, port_menu_font_oxanium_extrabold_size, false),
        yanone(port_menu_font_yanonekaffeesatz_bold, port_menu_font_yanonekaffeesatz_bold_size, false);
    enum { NONE = RECOMP_UI_PSX_MENU_HIT_NONE, PAGE = RECOMP_UI_PSX_MENU_HIT_PAGE, ROW = RECOMP_UI_PSX_MENU_HIT_ROW,
           LESS = RECOMP_UI_PSX_MENU_HIT_PREVIOUS, MORE = RECOMP_UI_PSX_MENU_HIT_NEXT, BACK = RECOMP_UI_PSX_MENU_HIT_BACK };
    const Look looks[] = {
        {"syphon_filter", port_menu_look_syphon_filter, kSyphonFilter, 5, &michroma, false, false, 23, 372, 21, 206,
         {{1000, 420, PAGE, 0}, {1000, 660, PAGE, 4}, {200, 143, ROW, 0}, {514, 201, LESS, 1}, {754, 259, MORE, 2}, {440, 628, BACK, 0},
          {1036, 168, NONE, 0}, {300, 480, NONE, 0}}},
        {"porsche_challenge", port_menu_look_porsche_challenge, kPorsche, 3, &kanit, false, false, 27, 324, 27, 224,
         {{200, 262, PAGE, 0}, {200, 528, PAGE, 4}, {450, 262, ROW, 0}, {814, 328, LESS, 1}, {1094, 394, MORE, 2}, {954, 394, ROW, 2},
          {1090, 642, BACK, 0}, {340, 262, NONE, 0}, {600, 100, NONE, 0}}},
        {"spider_man", port_menu_look_spider_man, kSpider, 3, &krona, true, true, 19, 446, 18, 402,
         {{200, 88, PAGE, 0}, {200, 548, PAGE, 4}, {900, 88, ROW, 0}, {900, 446, ROW, 3}, {462, 345, LESS, 2}, {538, 345, MORE, 2},
          {1150, 660, RECOMP_UI_PSX_MENU_HIT_CLOSE, 0}, {500, 200, NONE, 0}, {300, 660, NONE, 0}}},
        {"circuit_breakers", port_menu_look_circuit_breakers, kCircuit, 3, &oxanium, false, false, 20, 200, 21, 164,
         {{230, 650, PAGE, 0}, {1050, 650, PAGE, 4}, {460, 150, ROW, 0}, {990, 320, ROW, 4}, {585, 470, LESS, 2}, {695, 470, MORE, 2},
          {60, 300, NONE, 0}, {640, 470, NONE, 0}}},
        {"duke_nukem", port_menu_look_duke_nukem, kDuke, 10, &michroma_lower, true, true, 21, 470, 21, 700,
         {{200, 167, PAGE, 0}, {200, 227, PAGE, 1}, {200, 407, PAGE, 4}, {400, 163, ROW, 0}, {400, 249, ROW, 2},
          {1000, 249, LESS, 2}, {1210, 249, MORE, 2}, {700, 500, NONE, 0}, {100, 666, NONE, 0},
          {640, 666, RECOMP_UI_PSX_MENU_HIT_CLOSE, 0}}},
        {"road_rash", port_menu_look_road_rash, kRoadRash, 5, &yanone, false, false, 44, 360, 44, 560,
         {{150, 626, PAGE, 0}, {1130, 626, PAGE, 5}, {150, 195, ROW, 0}, {700, 253, ROW, 1}, {490, 311, LESS, 2}, {530, 311, MORE, 2},
          {490, 195, ROW, 0}, {1150, 680, RECOMP_UI_PSX_MENU_HIT_CLOSE, 0}, {40, 311, NONE, 0}, {600, 520, NONE, 0}}}};
    for (const Look &l : looks) check_look(l, out);
    check_states("syphon_filter", port_savestate_look_syphon_filter(), out);
    check_states("porsche_challenge", port_savestate_look_porsche_challenge(), out);
    check_states("spider_man", port_savestate_look_spider_man(), out);
    check_states("circuit_breakers", port_savestate_look_circuit_breakers(), out);
    check_states("duke_nukem", port_savestate_look_duke_nukem(), out);
    check_states("road_rash", port_savestate_look_road_rash(), out);
    check_launcher("road_rash", port_launcher_look_road_rash(), out);
    check_launcher("syphon_filter", port_launcher_look_syphon_filter(), out);
    check_launcher("porsche_challenge", port_launcher_look_porsche_challenge(), out);
    check_launcher("spider_man", port_launcher_look_spider_man(), out);
    check_launcher("circuit_breakers", port_launcher_look_circuit_breakers(), out);
    check_launcher("duke_nukem", port_launcher_look_duke_nukem(), out);
    std::printf(g_fail ? "menu_preview: %d failure(s)\n" : "menu_preview: ok\n", g_fail);
    return g_fail != 0;
}
