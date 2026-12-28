/* menu_states.h -- helpers for the ports' save states screens. */
#ifndef PSX_PORT_MENU_STATES_H
#define PSX_PORT_MENU_STATES_H

#include <string>
#include "menu_canvas.h"
#include "psx_savestate_menu.h"

namespace port_menu {

/* When a slot was saved, as strftime's `format`; "Empty" for an unused one. */
std::string saved_at(const PsxSavestateMenuSlot &slot, const char *format = "%Y-%m-%d %H:%M");
/* Why saving and loading are blocked, or `otherwise`. */
std::string blocked_or(const PsxSavestateMenuView &view, const char *otherwise);
bool blocked(const PsxSavestateMenuView &view);
/* The first of `shown` slots on screen, so that the selected one is there. */
int first_slot(const PsxSavestateMenuView &view, int shown);
/* The symbol of a controller button: 'x', 's' (square) or 'o'. */
void pad_symbol(Canvas &c, char kind, float x, float y, Color color, float line = 3);
/* The help line, for a player without a controller. */
constexpr char kStateKeys[] = "Keyboard: L loads, S saves, Escape goes back.";

}  // namespace port_menu
#endif
