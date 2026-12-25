/* menu_looks.h -- the in-game menu looks of the ports. A port passes one to
 * recomp_ui_psx_menu_set_look() (recomp-ui, recomp_ui_psx_menu.h) from a
 * constructor. All art is drawn by the code here; no game art is involved. */
#ifndef PSX_PORT_MENU_LOOKS_H
#define PSX_PORT_MENU_LOOKS_H

#ifdef __cplusplus
extern "C" {
#endif
struct RecompUiPsxMenuLook;
struct RecompUiPsxMenuRow;
/* Syphon Filter 1, 2 and 3: metal frame, scope, boxed pages (Display,
 * Graphics, Audio, Game, System). game_rows are the port's own rows, for the
 * page "Game"; they must stay valid. */
const struct RecompUiPsxMenuLook *port_menu_look_syphon_filter(const struct RecompUiPsxMenuRow *game_rows, int count);
#ifdef __cplusplus
}
#endif
#endif
