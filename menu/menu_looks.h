/* menu_looks.h -- the ports' own looks for the in-game menu, the save states
 * and the launcher. A port passes them from a constructor to
 * recomp_ui_psx_menu_set_look() (recomp-ui, recomp_ui_psx_menu.h),
 * psx_savestate_menu_set_painter() (runtime, psx_savestate_menu.h) and
 * recomp_launcher_set_look() (recomp-ui, common/launcher_look.h).
 * All art is drawn by the code here; no game art is involved. */
#ifndef PSX_PORT_MENU_LOOKS_H
#define PSX_PORT_MENU_LOOKS_H

#ifdef __cplusplus
extern "C" {
#endif
struct RecompUiPsxMenuLook;
struct RecompUiPsxMenuRow;
struct PsxSavestateMenuPainter;
struct RecompLauncherLook;
/* Syphon Filter 1, 2 and 3: metal frame, scope, boxed pages (Display,
 * Graphics, Audio, Game, System). game_rows are the port's own rows, for the
 * page "Game"; they must stay valid. */
const struct RecompUiPsxMenuLook *port_menu_look_syphon_filter(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_syphon_filter(void);
const struct RecompLauncherLook *port_launcher_look_syphon_filter(void);
/* The other ports: the same three screens, same use of game_rows. */
const struct RecompUiPsxMenuLook *port_menu_look_porsche_challenge(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_porsche_challenge(void);
const struct RecompLauncherLook *port_launcher_look_porsche_challenge(void);
const struct RecompUiPsxMenuLook *port_menu_look_spider_man(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_spider_man(void);
const struct RecompLauncherLook *port_launcher_look_spider_man(void);
const struct RecompUiPsxMenuLook *port_menu_look_circuit_breakers(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_circuit_breakers(void);
const struct RecompLauncherLook *port_launcher_look_circuit_breakers(void);
const struct RecompUiPsxMenuLook *port_menu_look_duke_nukem(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_duke_nukem(void);
const struct RecompLauncherLook *port_launcher_look_duke_nukem(void);
const struct RecompUiPsxMenuLook *port_menu_look_road_rash(const struct RecompUiPsxMenuRow *game_rows, int count);
const struct PsxSavestateMenuPainter *port_savestate_look_road_rash(void);
const struct RecompLauncherLook *port_launcher_look_road_rash(void);
#ifdef __cplusplus
}
#endif
#endif
