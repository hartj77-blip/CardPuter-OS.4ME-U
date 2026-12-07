// The environment an M5Stack app starts with (hal/m5_env.h).
#include "hal/m5_env.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

static int g_failures = 0;

static void check(const char* what, bool ok) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++g_failures;
}

static std::string get(const std::vector<std::string>& env, const std::string& name) {
    std::string found = "(unset)";
    int n = 0;
    for (auto& e : env)
        if (e.rfind(name + "=", 0) == 0) {
            found = e.substr(name.size() + 1);
            ++n;
        }
    return n > 1 ? "(set twice)" : found;
}

int main() {
    using namespace zs;
    const std::string kb = kM5KeyboardByPath, map = kM5KeyboardMap;

    // Everything M5's launcher sets, under the names its apps read.
    M5Env e{"/dev/fb1", kb, map, "/run/user/1000"};
    std::vector<std::string> inherited = {
        "HOME=/home/pi",
        "PATH=/usr/bin",
        "LV_LINUX_FBDEV_DEVICE=/dev/fb9",           // ours (the tests' fake screen)
        "LV_LINUX_KEYBOARD_DEVICE=/tmp/fake-keys",  // never an app's
        "XDG_RUNTIME_DIR=/somewhere/else",
        "PULSE_SERVER=tcp:elsewhere",
    };
    auto env = m5_app_env(inherited, e);
    check("the framebuffer, for LVGL", get(env, "LV_LINUX_FBDEV_DEVICE") == "/dev/fb1");
    check("the framebuffer, as APPLaunch names it", get(env, "APPLAUNCH_LINUX_FBDEV_DEVICE") == "/dev/fb1");
    check("the framebuffer, for SDL", get(env, "SDL_FBDEV") == "/dev/fb1");
    check("the keyboard, for LVGL", get(env, "LV_LINUX_KEYBOARD_DEVICE") == kb);
    check("the keyboard, as APPLaunch names it", get(env, "APPLAUNCH_LINUX_KEYBOARD_DEVICE") == kb);
    check("the keymap", get(env, "APPLAUNCH_LINUX_KEYBOARD_MAP") == map);
    check("the runtime folder", get(env, "XDG_RUNTIME_DIR") == "/run/user/1000");
    check("PipeWire's folder", get(env, "PIPEWIRE_RUNTIME_DIR") == "/run/user/1000");
    check("the pulse socket", get(env, "PULSE_SERVER") == "unix:/run/user/1000/pulse/native");
    check("the rest is kept", get(env, "HOME") == "/home/pi" && get(env, "PATH") == "/usr/bin");
    check("nothing more is added", env.size() == 2 + 9);

    // No keyboard node or keymap on this machine: the app is left to find
    // its own, and never gets a value that was meant for us.
    M5Env bare{"/dev/fb0", "", "", "/run/user/1000"};
    auto env2 = m5_app_env(inherited, bare);
    check("no keyboard of ours is passed on", get(env2, "LV_LINUX_KEYBOARD_DEVICE") == "(unset)");
    check("no keyboard is made up", get(env2, "APPLAUNCH_LINUX_KEYBOARD_DEVICE") == "(unset)");
    check("no keymap is made up", get(env2, "APPLAUNCH_LINUX_KEYBOARD_MAP") == "(unset)");
    check("the framebuffer still is", get(env2, "LV_LINUX_FBDEV_DEVICE") == "/dev/fb0");

    // The keyboard and the keymap are named only when they are there.
    char tmpl[] = "/tmp/m5-env-test-XXXXXX";
    std::string root = mkdtemp(tmpl) ? tmpl : "";
    check("a scratch folder", !root.empty());
    check("no keyboard node: none named", m5_keyboard_device(root).empty());
    check("no keymap file: none named", m5_keyboard_map(root).empty());
    (void)!std::system(("mkdir -p " + root + "/dev/input/by-path " + root + "/usr/share/keymaps").c_str());
    std::ofstream(root + kb) << "";
    std::ofstream(root + map) << "";
    check("the keyboard, by M5's name for it", m5_keyboard_device(root) == kb);
    check("the keymap, where M5 keeps it", m5_keyboard_map(root) == map);
    (void)!std::system(("rm -rf " + root).c_str());

    if (g_failures) std::printf("%d failed\n", g_failures);
    return g_failures ? 1 : 0;
}
