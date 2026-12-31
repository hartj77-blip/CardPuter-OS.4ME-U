#include "ui/background.h"

#include <dirent.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "platform/shell_cmd.h"

namespace zs {
namespace {

constexpr uint32_t kCheckMs = 2000;

// ZEROOS_BACKGROUND_DIR and ZEROOS_CGROUP_ROOT stand in for the real places
// in the tests.
std::string dir() {
    const char* d = std::getenv("ZEROOS_BACKGROUND_DIR");
    return d && *d ? d : "/usr/lib/zeroos/background";
}
std::string cgroup_root() {
    const char* d = std::getenv("ZEROOS_CGROUP_ROOT");
    return d && *d ? d : "/sys/fs/cgroup";
}

std::string read_file(const std::string& path) {
    std::ifstream f(path);
    if (!f) return {};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool unit_running(const std::string& unit) {
    std::string ev = read_file(cgroup_root() + "/system.slice/" + unit + "/cgroup.events");
    return ev.find("populated 1") != std::string::npos;
}

// An app id is a file name: letters, digits, - and _.
bool valid_id(const std::string& s) {
    if (s.empty()) return false;
    for (char ch : s)
        if (!(std::isalnum((unsigned char)ch) || ch == '-' || ch == '_')) return false;
    return true;
}

constexpr uint32_t kClosingMs = 60 * 1000;

std::vector<std::string> g_running;
uint32_t g_checked_at = 0, g_now = 0;
bool g_checked = false;
// Closed, and not counted as running while it stops (a Python service can
// take more than 10 s), for up to a minute: app id, when.
std::vector<std::pair<std::string, uint32_t>> g_closing;

}  // namespace

std::vector<std::string> background_units(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string w;
        while (words >> w) out.push_back(w);
    }
    return out;
}

void background_tick(uint32_t now_ms) {
    g_now = now_ms;
    if (g_checked && now_ms - g_checked_at < kCheckMs) return;
    g_checked = true;
    g_checked_at = now_ms;
    std::vector<std::string> ids;
    if (DIR* d = opendir(dir().c_str())) {
        while (dirent* e = readdir(d)) {
            std::string id = e->d_name;
            if (!valid_id(id)) continue;
            std::vector<std::string> units = background_units(read_file(dir() + "/" + id));
            if (units.empty()) continue;
            bool up = std::any_of(units.begin(), units.end(), unit_running);
            auto c = std::find_if(g_closing.begin(), g_closing.end(), [&](auto& p) { return p.first == id; });
            if (c != g_closing.end()) {
                // Stopped, or still there a minute on: show it as it is.
                if (!up || now_ms - c->second > kClosingMs) g_closing.erase(c);
                else continue;
            }
            if (up) ids.push_back(id);
        }
        closedir(d);
    }
    std::sort(ids.begin(), ids.end());
    g_running = std::move(ids);
}

const std::vector<std::string>& background_running() { return g_running; }

bool background_is_running(const std::string& id) {
    return std::find(g_running.begin(), g_running.end(), id) != g_running.end();
}

bool background_close(const std::string& id) {
    if (!valid_id(id)) return false;
    std::vector<std::string> units = background_units(read_file(dir() + "/" + id));
    if (units.empty()) return false;
    std::string cmd = "systemctl stop --no-block";
    for (const std::string& u : units) cmd += " " + shell_quote(u);
    run_command(cmd + " >/dev/null 2>&1");
    // Off for good, not only now: the app's own way to stay off at boot.
    std::string off = dir() + "/" + id + ".off";
    if (access(off.c_str(), X_OK) == 0) run_command(shell_quote(off) + " >/dev/null 2>&1");
    // Gone from the status bar now; the next look confirms it.
    g_running.erase(std::remove(g_running.begin(), g_running.end(), id), g_running.end());
    g_closing.emplace_back(id, g_now);
    return true;
}

}  // namespace zs
