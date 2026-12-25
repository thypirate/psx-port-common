/* menu_state.h -- what a port's menu look shows, read once per frame from
 * recomp-ui's menu model (recomp_runtime_ui_view_*): the pages, the current
 * page's rows, and short texts that fit a small panel. */
#ifndef PSX_PORT_MENU_STATE_H
#define PSX_PORT_MENU_STATE_H

#include <string>
#include <vector>

struct RecompRuntimeUi;

namespace port_menu {

struct Row {
    std::string label, value;
    bool action = false;   /* runs something: no value to step */
    bool enabled = true;
};
struct State {
    std::vector<std::string> pages;
    size_t page = 0;
    bool in_page = false;  /* a row is selected; else the page list is */
    std::vector<Row> rows;
    size_t row = 0;
    std::string help;      /* the selected row's text, or a confirmation prompt */
    bool prompt = false;   /* help asks for a second press */
    bool restart_pending = false;
    bool operator==(const State &) const;
};

State read_state(RecompRuntimeUi *ui, bool restart_pending);

}  // namespace port_menu
#endif
