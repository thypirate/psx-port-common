/* menu_look.h -- what every port's menu look shares: the rows of the common
 * pages, and the calls recomp-ui makes, turned into a Painting's three
 * functions that work in design units on a State. */
#ifndef PSX_PORT_MENU_LOOK_H
#define PSX_PORT_MENU_LOOK_H

#include <string>
#include <vector>
#include "menu_canvas.h"
#include "menu_state.h"
#include "recomp_ui_psx_menu.h"

namespace port_menu {

struct Painting {
    int width, height, pixel;                      /* design units, and units per picture pixel */
    void (*background)(Canvas &);                  /* painted once */
    void (*draw)(Canvas &, const State &);
    int (*hit)(const State &, float x, float y, int *index);  /* RECOMP_UI_PSX_MENU_HIT_* */
};
/* The look recomp-ui takes: the pages Display, Graphics, Audio, Game (the
 * port's own rows) and System. A port's row with the page and label of a
 * common one takes its place: for a port that does that setting its own way.
 * To give that row another label, set key to the common row's key as well.
 * The painting must stay valid. */
const RecompUiPsxMenuLook *make_look(const Painting &painting, const RecompUiPsxMenuRow *game_rows, int count);

/* ---- helpers for looks ---- */
std::string upper(std::string s);
std::string lower(std::string s);
/* The lines of a text no wider than `width`. balance: lines of like length. */
std::vector<std::string> wrap(const Font &f, const std::string &text, float size, float width, bool balance = false);
/* The help line, with the warning a waiting restart needs. */
std::string help_line(const State &s);

}  // namespace port_menu
#endif
