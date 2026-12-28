/* menu_states.cpp -- see menu_states.h. */
#include "menu_states.h"

#include <cctype>
#include <ctime>

namespace port_menu {

std::string saved_at(const PsxSavestateMenuSlot &slot, const char *format) {
    if (!slot.used) return "Empty";
    const std::time_t when = (std::time_t)slot.saved_at;
    const std::tm *t = std::localtime(&when);
    char text[32] = "Saved";
    if (t) std::strftime(text, sizeof text, format, t);
    return text;
}

bool blocked(const PsxSavestateMenuView &view) { return view.unavailable && view.unavailable[0]; }

std::string blocked_or(const PsxSavestateMenuView &view, const char *otherwise) {
    if (!blocked(view)) return otherwise;
    std::string s = view.unavailable;  /* all capitals: keep the first one */
    for (size_t i = 1; i < s.size(); ++i) s[i] = (char)std::tolower((unsigned char)s[i]);
    return s;
}

int first_slot(const PsxSavestateMenuView &view, int shown) { return view.selected >= shown ? view.selected - shown + 1 : 0; }

void pad_symbol(Canvas &c, char kind, float x, float y, Color color, float line) {
    if (kind == 'x') {
        c.stroke({{x - 9, y - 9}, {x + 9, y + 9}}, false, line, color);
        c.stroke({{x - 9, y + 9}, {x + 9, y - 9}}, false, line, color);
    } else if (kind == 's') {
        c.stroke({{x - 9, y - 9}, {x + 9, y - 9}, {x + 9, y + 9}, {x - 9, y + 9}}, true, line, color);
    } else {
        c.ring(x, y, 10, line, color);
    }
}

}  // namespace port_menu
