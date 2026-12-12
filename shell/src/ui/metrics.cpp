// The beta readout (ui/metrics.h).
#include "ui/metrics.h"

#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

#include "ui/power.h"
#include "ui/prefs.h"
#include "ui/shell.h"
#include "ui/theme.h"

namespace zs {
namespace {

lv_obj_t* label_ = nullptr;
uint32_t frames_ = 0;
uint32_t since_ = 0;
int n_ = 0;
bool on_ = false;
unsigned long long busy_ = 0, total_ = 0;

// ZS_METRICS, else the setting, else (On beta) CHANNEL=beta in update.conf.
bool wanted() {
    if (const char* e = std::getenv("ZS_METRICS")) return std::strcmp(e, "0") != 0;
    switch (metrics_mode()) {
        case MetricsMode::On: return true;
        case MetricsMode::Off: return false;
        case MetricsMode::OnBeta: break;
    }
    const char* conf = std::getenv("ZEROOS_UPDATE_CONF");
    std::ifstream f(conf ? conf : "/etc/zeroos/update.conf");
    std::string line;
    bool beta = false;
    while (std::getline(f, line)) {
        if (line.rfind("CHANNEL=", 0) != 0) continue;
        std::string v = line.substr(8);
        if (!v.empty() && (v[0] == '"' || v[0] == '\'')) v.erase(0, 1);
        beta = v.rfind("beta", 0) == 0;   // the last line wins, as in the shell
    }
    return beta;
}

// All cores, since the previous call; -1 if /proc/stat can't be read.
int cpu_percent() {
    std::ifstream f("/proc/stat");
    std::string cpu;
    unsigned long long v[8] = {};
    if (!(f >> cpu) || cpu != "cpu") return -1;
    for (auto& x : v) f >> x;
    // user nice system idle iowait irq softirq steal
    unsigned long long idle = v[3] + v[4], total = 0;
    for (auto x : v) total += x;
    unsigned long long busy = total - idle;
    static int pct = -1;
    // No time passed on the clock /proc/stat counts in: keep the last reading.
    if (total_ && total == total_) return pct;
    if (total_ && total > total_) pct = int((busy - busy_) * 100 / (total - total_));
    busy_ = busy;
    total_ = total;
    return pct;
}

// Used MB (total - available); -1 if /proc/meminfo can't be read.
int mem_used_mb() {
    std::ifstream f("/proc/meminfo");
    std::string key;
    long kb = 0, total = -1, avail = -1;
    std::string unit;
    while (f >> key >> kb) {
        std::getline(f, unit);
        if (key == "MemTotal:") total = kb;
        else if (key == "MemAvailable:") avail = kb;
        if (total >= 0 && avail >= 0) break;
    }
    return total >= 0 && avail >= 0 ? int((total - avail) / 1024) : -1;
}

void update() {
    uint32_t ms = lv_tick_elaps(since_);
    int fps = ms ? int((frames_ * 1000 + ms / 2) / ms) : 0;
    frames_ = 0;
    since_ = lv_tick_get();
    int cpu = cpu_percent(), mem = mem_used_mb();
    char cs[8] = "--", ms_[12] = "--";
    if (cpu >= 0) std::snprintf(cs, sizeof cs, "%d%%", cpu);
    if (mem >= 0) std::snprintf(ms_, sizeof ms_, "%dM", mem);
    char text[48];
    std::snprintf(text, sizeof text, "CPU %s RAM %s %dfps", cs, ms_, fps);
    lv_label_set_text(label_, text);
}

uint32_t slow_ms() {
    static uint32_t ms = [] {
        const char* e = std::getenv("ZS_SLOW_MS");
        int v = e ? std::atoi(e) : 0;
        return uint32_t(v > 0 ? v : 50);
    }();
    return ms;
}

std::string slow_log_path() {
    const char* h = std::getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.local/state/zeroos/slow-frames.log";
}

// One line a stall. Kept small: past 128 kB the log becomes .old and starts again.
void log_slow(uint32_t ms) {
    static const std::string path = slow_log_path();
    struct stat st {};
    if (stat(path.c_str(), &st) == 0 && st.st_size > 128 * 1024) {
        std::rename(path.c_str(), (path + ".old").c_str());
    }
    FILE* f = std::fopen(path.c_str(), "a");
    if (!f) {
        // ~/.local/state/zeroos, one level at a time.
        std::string d = path.substr(0, path.rfind('/'));
        for (size_t i = 1; (i = d.find('/', i)) != std::string::npos; ++i) mkdir(d.substr(0, i).c_str(), 0755);
        mkdir(d.c_str(), 0755);
        f = std::fopen(path.c_str(), "a");
        if (!f) return;
    }
    char when[32];
    std::time_t t = std::time(nullptr);
    std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    const std::string& app = Shell::get().current_app();
    std::fprintf(f, "%s %s %u\n", when, app.empty() ? "home" : app.c_str(), unsigned(ms));
    std::fclose(f);
}

}  // namespace

static void apply(bool on) {
    on_ = on;
    if (!label_) return;
    if (on) {
        lv_obj_remove_flag(label_, LV_OBJ_FLAG_HIDDEN);
        update();
    } else {
        lv_obj_add_flag(label_, LV_OBJ_FLAG_HIDDEN);
    }
}

MetricsMode metrics_mode() {
    return MetricsMode(std::clamp(prefs::get_int("metrics.readout", 0), 0, 2));
}

void metrics_set_mode(MetricsMode m) {
    prefs::set_int("metrics.readout", int(m));
    apply(wanted());
}

void metrics_note_busy(uint32_t ms) {
    if (!on_ || ms < slow_ms() || Shell::get().handed_off()) return;
    log_slow(ms);
}

void metrics_build(lv_display_t* disp) {
    if (label_) return;
    label_ = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(label_, &zs_font_12, 0);
    lv_obj_set_style_text_color(label_, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_bg_color(label_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(label_, LV_OPA_COVER, 0);   // over the soft-key bar's end
    lv_obj_set_style_pad_hor(label_, 3, 0);
    lv_obj_set_style_pad_ver(label_, 0, 0);
    lv_obj_align(label_, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
    lv_obj_remove_flag(label_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(label_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(label_, "");
    if (disp) {
        lv_display_add_event_cb(
            disp, [](lv_event_t*) { ++frames_; }, LV_EVENT_RENDER_READY, nullptr);
    }
    since_ = lv_tick_get();
    cpu_percent();   // the first reading only sets the baseline
    on_ = wanted();
    if (on_) lv_obj_remove_flag(label_, LV_OBJ_FLAG_HIDDEN);
}

void metrics_tick() {
    if (!label_) return;
    ++n_;
    // The channel can change (zeroos-update channel): look every 10 s.
    if (n_ % 100 == 0) {
        bool on = wanted();
        if (on != on_) apply(on);
    }
    if (!on_ || power().screen_off() || Shell::get().handed_off() || n_ % 10 != 0) return;
    update();
}

}  // namespace zs
