// Apps working in the background (ui/background.h): which run, read from a
// fake /usr/lib/zeroos/background and cgroup tree.
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include "ui/background.h"

using namespace zs;

namespace {
int g_failed = 0;

void check(const char* what, const std::string& got, const std::string& want) {
    if (got == want) return;
    std::printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want.c_str());
    ++g_failed;
}

std::string joined(const std::vector<std::string>& v) {
    std::string s;
    for (auto& x : v) s += (s.empty() ? "" : ",") + x;
    return s;
}

void write(const std::string& path, const std::string& text) { std::ofstream(path) << text; }
}  // namespace

int main() {
    check("units", joined(background_units("# a comment\nragnar.service  zeroos-ragnar-lan.service # lan\n\n")),
          "ragnar.service,zeroos-ragnar-lan.service");
    check("empty", joined(background_units("# nothing\n")), "");

    char tmpl[] = "/tmp/background_test.XXXXXX";
    std::string root = mkdtemp(tmpl);
    std::string dir = root + "/background", cg = root + "/cgroup";
    mkdir(dir.c_str(), 0755);
    mkdir(cg.c_str(), 0755);
    mkdir((cg + "/system.slice").c_str(), 0755);
    setenv("ZEROOS_BACKGROUND_DIR", dir.c_str(), 1);
    setenv("ZEROOS_CGROUP_ROOT", cg.c_str(), 1);
    write(dir + "/ragnar", "ragnar.service zeroos-ragnar-lan.service\n");
    write(dir + "/bjorn", "bjorn.service\n");
    write(dir + "/bad name", "x.service\n");
    write(dir + "/car2", "voice.service wifi.service\n");
    // Bjorn's turn-off step: it leaves a mark where the test can see it.
    write(dir + "/bjorn.off", "#!/bin/sh\ntouch '" + root + "/bjorn-off'\n");
    chmod((dir + "/bjorn.off").c_str(), 0755);

    background_tick(0);
    check("nothing running", joined(background_running()), "");

    mkdir((cg + "/system.slice/ragnar.service").c_str(), 0755);
    write(cg + "/system.slice/ragnar.service/cgroup.events", "populated 1\nfrozen 0\n");
    mkdir((cg + "/system.slice/bjorn.service").c_str(), 0755);
    write(cg + "/system.slice/bjorn.service/cgroup.events", "populated 0\nfrozen 0\n");
    background_tick(1000);
    check("not looked again within 2 s", joined(background_running()), "");
    background_tick(2500);
    check("ragnar running", joined(background_running()), "ragnar");
    check("is running", std::to_string(background_is_running("ragnar")), "1");

    // An app with two services shows while either runs, and not after.
    mkdir((cg + "/system.slice/wifi.service").c_str(), 0755);
    write(cg + "/system.slice/wifi.service/cgroup.events", "populated 1\n");
    background_tick(2500 + 2000);
    check("second unit running", joined(background_running()), "car2,ragnar");
    write(cg + "/system.slice/wifi.service/cgroup.events", "populated 0\n");
    background_tick(2500 + 4000);
    check("second unit stopped", joined(background_running()), "ragnar");

    // Closed: gone at once, and not back while the service takes its time.
    check("close", std::to_string(background_close("ragnar")), "1");
    check("gone after close", joined(background_running()), "");
    background_tick(9000);
    check("still stopping", joined(background_running()), "");
    // Stopped, then started again: shown again.
    write(cg + "/system.slice/ragnar.service/cgroup.events", "populated 0\n");
    background_tick(11600);
    write(cg + "/system.slice/ragnar.service/cgroup.events", "populated 1\n");
    background_tick(14200);
    check("started again", joined(background_running()), "ragnar");
    check(".off isn't an app", std::to_string(background_is_running("bjorn.off")), "0");
    check("no .off run for ragnar", std::to_string(access((root + "/bjorn-off").c_str(), F_OK) == 0), "0");
    // Closed with a .off: it runs too.
    check("close bjorn", std::to_string(background_close("bjorn")), "1");
    check(".off run", std::to_string(access((root + "/bjorn-off").c_str(), F_OK) == 0), "1");
    check("no file", std::to_string(background_close("pihole")), "0");
    check("bad id", std::to_string(background_close("../x")), "0");

    std::string rm = "rm -rf '" + root + "'";
    if (std::system(rm.c_str()) != 0) std::printf("note: could not remove %s\n", root.c_str());
    if (g_failed) return 1;
    std::printf("background_test: all passed\n");
    return 0;
}
