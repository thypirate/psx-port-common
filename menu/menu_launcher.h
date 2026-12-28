/* menu_launcher.h -- helpers for the ports' launcher looks. */
#ifndef PSX_PORT_MENU_LAUNCHER_H
#define PSX_PORT_MENU_LAUNCHER_H

#include <algorithm>
#include "common/launcher_look.h"
#include "common/launcher_theme.h"
#include "menu_canvas.h"

namespace port_menu {

inline LngColor theme_colour(Color c, float a = 1.0f) {
    return lng_rgba((float)(c >> 16 & 255) / 255.0f, (float)(c >> 8 & 255) / 255.0f, (float)(c & 255) / 255.0f, a);
}

/* A look's background or cover: draw(canvas, width, height) in design units. */
template <int Pixel, void (*Draw)(Canvas &, float, float)> int launcher_picture(void *, unsigned *argb, int w, int h) {
    Canvas c(w, h, Pixel);
    Draw(c, (float)(w * Pixel), (float)(h * Pixel));
    std::copy(c.pixels().begin(), c.pixels().end(), argb);
    return 1;
}

}  // namespace port_menu
#endif
