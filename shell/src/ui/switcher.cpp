#include "ui/switcher.h"

#include <algorithm>

#include "platform/keys.h"
#include "ui/actions.h"
#include "ui/app.h"
#include "ui/background.h"
#include "ui/numkeys.h"
#include "ui/quick_panel.h"
#include "ui/shell.h"
#include "ui/theme.h"

namespace zs {

using namespace theme;

namespace {

constexpr int kCellW = 40, kCellH = 38, kIcon = 26, kMaxCells = 7, kDot = 7;

lv_obj_t* g_dim = nullptr;
lv_obj_t* g_box = nullptr;
lv_obj_t* g_name = nullptr;
lv_obj_t* g_hint = nullptr;     // "Del  Close App" (not for Home)
std::vector<std::string> g_ids;
std::vector<lv_obj_t*> g_cells;
int g_sel = 0;

std::string name_of(const std::string& id) {
    if (id == "home") return "Home";
    const AppInfo* a = app_find(id);
    return a ? a->name : id;
}

lv_obj_t* icon(lv_obj_t* parent, const std::string& id) {
    const AppInfo* a = app_find(id);
    lv_obj_t* box = lv_obj_create(parent);
    style_plain(box);
    lv_obj_set_size(box, kIcon, kIcon);
    lv_obj_set_style_radius(box, kIcon * 9 / 32, 0);
    lv_obj_set_style_bg_color(box, c(a ? a->color : kGrey4), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_center(label(box, a ? a->symbol : LV_SYMBOL_HOME, &zs_font_12, 0xffffff));
    return box;
}

void select(int i) {
    int n = int(g_ids.size());
    if (n == 0) return;
    i = ((i % n) + n) % n;
    if (g_sel >= 0 && g_sel < int(g_cells.size())) lv_obj_set_style_border_opa(g_cells[size_t(g_sel)], LV_OPA_TRANSP, 0);
    g_sel = i;
    lv_obj_set_style_border_opa(g_cells[size_t(i)], LV_OPA_COVER, 0);
    lv_obj_scroll_to_view(g_cells[size_t(i)], LV_ANIM_OFF);
    const std::string& id = g_ids[size_t(i)];
    std::string name = name_of(id);
    if (background_is_running(id)) name += " (running)";
    lv_label_set_text(g_name, name.c_str());
    if (id == "home") lv_obj_add_flag(g_hint, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(g_hint, LV_OBJ_FLAG_HIDDEN);
}

// A green dot on the icon: still working after you left it.
void running_dot(lv_obj_t* cell) {
    lv_obj_t* dot = lv_obj_create(cell);
    style_plain(dot);
    lv_obj_set_size(dot, kDot, kDot);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(dot, c(kGood), 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(dot, 1, 0);
    lv_obj_set_style_border_color(dot, c(kGrey0), 0);
    lv_obj_align(dot, LV_ALIGN_TOP_RIGHT, -3, 3);
}

void open(int dir) {
    int first = 0;
    std::vector<std::string> ids =
        switcher_entries(Shell::get().current_app(), home_recent(), background_running(), &first);
    if (ids.size() < 2) {
        Shell::get().toast("No other apps yet");
        return;
    }
    quick_panel_close();
    actions_menu_close();
    actions_sheet_close();
    number_hints_hide();
    g_ids = std::move(ids);

    g_dim = lv_obj_create(lv_layer_top());
    style_plain(g_dim);
    lv_obj_set_size(g_dim, kScreenW, kScreenH);
    lv_obj_set_style_bg_color(g_dim, c(0x000000), 0);
    lv_obj_set_style_bg_opa(g_dim, LV_OPA_50, 0);
    lv_obj_remove_flag(g_dim, LV_OBJ_FLAG_CLICKABLE);

    int shown = std::min(int(g_ids.size()), kMaxCells);
    g_box = lv_obj_create(lv_layer_top());
    style_plain(g_box);
    style_raised(g_box);
    lv_obj_set_style_pad_all(g_box, 4, 0);
    lv_obj_set_size(g_box, shown * kCellW + 10, kCellH + 44);
    lv_obj_remove_flag(g_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(g_box);

    lv_obj_t* row = lv_obj_create(g_box);
    style_plain(row);
    lv_obj_set_size(row, shown * kCellW, kCellH);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 0, 0);
    lv_obj_set_scrollbar_mode(row, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scroll_dir(row, LV_DIR_HOR);

    g_cells.clear();
    for (const std::string& id : g_ids) {
        lv_obj_t* cell = lv_obj_create(row);
        style_plain(cell);
        lv_obj_set_size(cell, kCellW, kCellH);
        lv_obj_set_style_radius(cell, 8, 0);
        lv_obj_set_style_border_width(cell, 2, 0);
        lv_obj_set_style_border_color(cell, c(kFocus), 0);
        lv_obj_set_style_border_opa(cell, LV_OPA_TRANSP, 0);
        lv_obj_remove_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_center(icon(cell, id));
        if (background_is_running(id)) running_dot(cell);
        g_cells.push_back(cell);
    }

    g_name = label(g_box, "", &zs_font_14, kText);
    lv_obj_set_width(g_name, shown * kCellW);
    lv_label_set_long_mode(g_name, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(g_name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(g_name, LV_ALIGN_TOP_MID, 0, kCellH + 2);

    g_hint = label(g_box, "Del  Close App", &zs_font_12, kMuted);
    lv_obj_align(g_hint, LV_ALIGN_BOTTOM_MID, 0, 0);

    lv_obj_update_layout(g_box);
    g_sel = -1;
    // Alt + Shift + Tab starts at the other end, as on a PC.
    select(dir > 0 ? first : int(g_ids.size()) - 1);
}

// Close App (Del): stop what it runs in the background, take it off Recent
// and out of the strip. The open app closes too: home.
void close_picked() {
    if (g_ids.empty()) return;
    std::string id = g_ids[size_t(g_sel)];
    if (id == "home") return;
    background_close(id);
    home_forget(id);
    Shell::get().toast(name_of(id) + " closed");
    if (id == Shell::get().current_app()) {
        switcher_close();
        Shell::get().go_home();
        return;
    }
    lv_obj_delete(g_cells[size_t(g_sel)]);
    g_cells.erase(g_cells.begin() + g_sel);
    g_ids.erase(g_ids.begin() + g_sel);
    int at = std::min(g_sel, int(g_ids.size()) - 1);
    g_sel = -1;
    select(at);
}

// Open what is picked (nothing to do if it's what is open now).
void commit() {
    std::string id = g_ids.empty() ? std::string() : g_ids[size_t(g_sel)];
    switcher_close();
    if (!id.empty() && id != Shell::get().current_app()) Shell::get().switch_app(id);
}

}  // namespace

std::vector<std::string> switcher_entries(const std::string& current, const std::vector<std::string>& recent,
                                          const std::vector<std::string>& running, int* first) {
    std::vector<std::string> ids;
    bool on_home = current == "home";
    // The open one first, as on a PC: the strip starts on the one after it.
    bool listed = on_home || std::find(recent.begin(), recent.end(), current) != recent.end();
    if (listed) ids.push_back(current);
    for (const std::string& id : recent)
        if (id != current && id != "home") ids.push_back(id);
    // Working in the background but not in Recent (opened long ago): there too.
    for (const std::string& id : running)
        if (id != current && std::find(ids.begin(), ids.end(), id) == ids.end() && app_find(id)) ids.push_back(id);
    if (!on_home) ids.push_back("home");
    if (first) *first = listed && ids.size() > 1 ? 1 : 0;
    return ids;
}

bool switcher_is_open() { return g_box != nullptr; }

void switcher_close() {
    if (!g_box) return;
    lv_obj_delete(g_box);
    lv_obj_delete(g_dim);
    g_box = g_dim = g_name = g_hint = nullptr;
    g_cells.clear();
    g_ids.clear();
    g_sel = 0;
}

bool switcher_key(uint32_t key) {
    if (!g_box) {
        if (key == kKeyAltTab) open(+1);
        else if (key == kKeyAltShiftTab) open(-1);
        // A strip that was put away with Esc, then Alt let go: nothing.
        return is_alt_tab_key(key);
    }
    switch (key) {
        case kKeyAltTab:
        case kKeyNext:   // Tab, after a tapped Alt
        case LV_KEY_RIGHT:
        case LV_KEY_DOWN:
            select(g_sel + 1);
            break;
        case kKeyAltShiftTab:
        case kKeyPrev:
        case LV_KEY_LEFT:
        case LV_KEY_UP:
            select(g_sel - 1);
            break;
        case kKeyAltUp:
        case LV_KEY_ENTER:
            commit();
            break;
        case LV_KEY_ESC:
            switcher_close();
            break;
        case LV_KEY_BACKSPACE:
        case LV_KEY_DEL:
            close_picked();
            break;
        default:
            break;   // nothing reaches the screen behind it
    }
    return true;
}

}  // namespace zs
