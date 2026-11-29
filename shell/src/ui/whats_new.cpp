// "What's new" (ui/whats_new.h): the notes of the versions a user hasn't seen
// yet, one heading a version and a short line a change, on one page that
// scrolls if it has to.
#include "ui/whats_new.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ui/prefs.h"
#include "ui/shell.h"
#include "ui/theme.h"
#include "ui/whats_new_notes.h"

namespace zs {

using namespace theme;

namespace {

constexpr int kPad = 12;
constexpr int kTop = 38;   // under the title, as in the welcome tour
constexpr const char* kSeenKey = "whats_new.seen";

std::string read_text(const char* path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// ZS_WHATS_NEW_FILE and ZS_WHATS_NEW_VERSION stand in for the device's files
// (the simulator, screenshots).
std::string notes_text() {
    const char* env = std::getenv("ZS_WHATS_NEW_FILE");
    return read_text(env && *env ? env : "/usr/lib/zeroos/whats-new");
}

// "ZeroOS 0.9.9 (built 2026-11-29)" -> "0.9.9"; "" with no release file.
std::string installed_version() {
    const char* env = std::getenv("ZS_WHATS_NEW_VERSION");
    if (env && *env) return env;
    std::istringstream line(read_text("/etc/zeroos-release"));
    std::string name, version;
    line >> name >> version;
    return version;
}

std::vector<whats_new::Entry> unseen() {
    std::string installed = installed_version();
    if (installed.empty()) return {};
    return whats_new::since(whats_new::parse(notes_text()), prefs::get_str(kSeenKey, ""), installed);
}

class WhatsNew : public App {
public:
    explicit WhatsNew(std::vector<whats_new::Entry> entries) : entries_(std::move(entries)) {}

    ~WhatsNew() override { whats_new_seen(); }

    void build(lv_obj_t* root) override {
        lv_obj_set_style_bg_color(root, c(kBg), 0);
        lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
        lv_obj_t* t = label(root, entries_.size() == 1 ? ("What's new in " + entries_[0].version).c_str() : "What's new",
                            &zs_font_20, kText);
        lv_obj_set_pos(t, kPad, 8);

        box_ = lv_obj_create(root);
        style_plain(box_);
        lv_obj_set_size(box_, kScreenW - 2 * kPad, kBodyH - kTop);
        lv_obj_set_pos(box_, kPad, kTop);
        lv_obj_set_flex_flow(box_, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_row(box_, 5, 0);
        lv_obj_set_scrollbar_mode(box_, LV_SCROLLBAR_MODE_AUTO);

        if (entries_.empty()) {
            note("No notes for this version.", kMuted);
        }
        for (const auto& e : entries_) {
            // One version: its number is in the title already.
            if (entries_.size() > 1) note(("ZeroOS " + e.version).c_str(), kMuted);
            for (const auto& line : e.lines) note(("\xE2\x80\xA2 " + line).c_str(), kText);
        }

        std::vector<Action> a;
        a.push_back({"OK", 'o', "Enter", [] { shell_go_home(); }});
        shell_set_actions(std::move(a));
    }

    bool on_key(uint32_t key) override {
        if (key == LV_KEY_ENTER || key == ' ') {
            shell_go_home();
            return true;
        }
        if (key == LV_KEY_DOWN || key == LV_KEY_UP) {
            lv_obj_scroll_by_bounded(box_, 0, key == LV_KEY_DOWN ? -40 : 40, LV_ANIM_ON);
            return true;
        }
        return key == LV_KEY_LEFT || key == LV_KEY_RIGHT;
    }

    bool on_back() override {
        shell_go_home();
        return true;
    }

private:
    void note(const char* text, uint32_t color) {
        lv_obj_t* l = label(box_, text, &zs_font_12, color);
        lv_obj_set_width(l, kScreenW - 2 * kPad - 6);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }

    std::vector<whats_new::Entry> entries_;
    lv_obj_t* box_ = nullptr;
};

}  // namespace

std::unique_ptr<App> make_whats_new() {
    std::vector<whats_new::Entry> e = unseen();
    // Opened from the home search with nothing new: this version's notes.
    if (e.empty()) e = whats_new::latest(whats_new::parse(notes_text()), installed_version());
    return std::make_unique<WhatsNew>(std::move(e));
}

bool whats_new_due() {
    const char* env = std::getenv("ZS_WHATS_NEW");
    if (env && std::string(env) == "0") return false;
    std::string installed = installed_version();
    if (installed.empty() || prefs::get_str(kSeenKey, "") == installed) return false;
    if (unseen().empty()) {
        whats_new_seen();   // updated, but nothing worth saying
        return false;
    }
    return true;
}

void whats_new_seen() {
    std::string installed = installed_version();
    if (!installed.empty()) prefs::set_str(kSeenKey, installed);
}

}  // namespace zs
