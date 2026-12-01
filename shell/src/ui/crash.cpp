#include "ui/crash.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <fstream>

namespace zs::crash {
namespace {

// ZS_CRASH_MARKER: tests only.
std::string marker() {
    if (const char* m = std::getenv("ZS_CRASH_MARKER")) return m;
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    if (!run || !*run) return "";
    return std::string(run) + "/zeroshell-open";
}

}  // namespace

std::string log_path() {
    const char* h = std::getenv("HOME");
    return std::string(h ? h : "/tmp") + "/.local/state/zeroos/crashes.log";
}

void opened(const std::string& id) {
    std::string m = marker();
    if (m.empty()) return;
    // Small and in memory (tmpfs): written in place, every time an app opens.
    if (FILE* f = std::fopen(m.c_str(), "w")) {
        std::fputs(id.c_str(), f);
        std::fclose(f);
    }
}

void clean_exit() {
    std::string m = marker();
    if (!m.empty()) unlink(m.c_str());
}

std::string take_unclean() {
    std::string m = marker();
    if (m.empty()) return "";
    std::ifstream in(m);
    if (!in) return "";
    std::string id;
    std::getline(in, id);
    in.close();
    unlink(m.c_str());
    return id.empty() ? "home" : id;
}

void log(const std::string& id, const std::string& what) {
    std::string path = log_path();
    std::string dir = path.substr(0, path.rfind('/'));
    // ~/.local/state/zeroos, one level at a time.
    for (size_t i = 1; i <= dir.size(); ++i)
        if (i == dir.size() || dir[i] == '/') mkdir(dir.substr(0, i).c_str(), 0755);
    std::deque<std::string> lines;
    {
        std::ifstream in(path);
        std::string l;
        while (std::getline(in, l)) {
            lines.push_back(l);
            if (lines.size() > 99) lines.pop_front();
        }
    }
    char when[32] = "";
    std::time_t now = std::time(nullptr);
    std::tm tm{};
    gmtime_r(&now, &tm);
    std::strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", &tm);
    lines.push_back(std::string(when) + " " + id + ": " + what);
    std::string tmp = path + ".tmp";
    if (FILE* f = std::fopen(tmp.c_str(), "w")) {
        for (auto& l : lines) std::fprintf(f, "%s\n", l.c_str());
        std::fclose(f);
        std::rename(tmp.c_str(), path.c_str());
    }
    std::fprintf(stderr, "zeroshell: %s: %s (logged in %s)\n", id.c_str(), what.c_str(), path.c_str());
}

}  // namespace zs::crash
