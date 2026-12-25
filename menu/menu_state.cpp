/* menu_state.cpp -- see menu_state.h. */
#include "menu_state.h"

#include <cstring>
#include "recomp_runtime_ui.h"

namespace port_menu {
namespace {

/* "FXAA (high quality)" -> "FXAA HQ", "1x (Native)" -> "1x". */
std::string short_value(std::string v) {
    const size_t at = v.find(" (");
    if (at == std::string::npos) return v;
    return v.substr(0, at) + (v.find("high quality") != std::string::npos ? " HQ" : "");
}

}  // namespace

bool State::operator==(const State &o) const {
    if (pages != o.pages || page != o.page || in_page != o.in_page || row != o.row || help != o.help ||
        prompt != o.prompt || restart_pending != o.restart_pending || rows.size() != o.rows.size()) return false;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].label != o.rows[i].label || rows[i].value != o.rows[i].value || rows[i].action != o.rows[i].action ||
            rows[i].enabled != o.rows[i].enabled) return false;
    return true;
}

State read_state(RecompRuntimeUi *ui, bool restart_pending) {
    State s;
    s.restart_pending = restart_pending;
    s.page = recomp_runtime_ui_view_current_section(ui);
    s.in_page = recomp_runtime_ui_view_in_page(ui) != 0;
    for (size_t i = 0; i < recomp_runtime_ui_view_section_count(ui); ++i) s.pages.push_back(recomp_runtime_ui_view_section(ui, i));
    if (s.in_page) s.row = recomp_runtime_ui_view_selected_row(ui);
    RecompRuntimeUiRowView v;
    for (size_t i = 0; recomp_runtime_ui_view_page_row(ui, i, &v); ++i) {
        Row r;
        r.label = v.label;
        r.enabled = v.enabled != 0;
        r.action = !v.item || v.item->type == RECOMP_RUNTIME_UI_ACTION;
        if (!r.action) r.value = short_value(v.value);
        if (s.in_page && i == s.row) s.help = v.item && v.item->description ? v.item->description : "";
        s.rows.push_back(r);
    }
    /* The prompt itself may be cut short by the model's buffer. */
    if (!std::strncmp(recomp_runtime_ui_view_status(ui), "Press again", 11)) {
        s.prompt = true;
        s.help = "Press again to confirm. Unsaved progress is lost.";
    }
    return s;
}

}  // namespace port_menu
