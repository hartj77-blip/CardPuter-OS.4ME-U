// The environment an app made for M5Stack's launcher (APPLaunch) starts with.
//
// M5's launcher sets these in itself before it starts anything, so every app
// it starts inherits them, and apps are written to find the screen, the
// keyboard and sound through them:
//
//   LV_LINUX_FBDEV_DEVICE, APPLAUNCH_LINUX_FBDEV_DEVICE    the LCD's framebuffer
//   LV_LINUX_KEYBOARD_DEVICE, APPLAUNCH_LINUX_KEYBOARD_DEVICE
//                                                          the built-in keyboard (evdev)
//   APPLAUNCH_LINUX_KEYBOARD_MAP                           its console keymap
//   XDG_RUNTIME_DIR, PIPEWIRE_RUNTIME_DIR, PULSE_SERVER    the user's sound sockets
//
// (CardputerZero/launcher: ext_components/cp0_lvgl/src/commount.c,
// cp0/cp0_lvgl_freambuffer.c and cp0/cp0_lvgl_keyboard.c.) ZeroShell gives an
// app the same ones, with this device's own values. SDL_FBDEV is ours on top,
// for SDL 1.2 apps that draw on the framebuffer.
#pragma once

#include <sys/stat.h>

#include <string>
#include <utility>
#include <vector>

namespace zs {

// Where M5's launcher looks for the built-in keyboard and its keymap.
inline constexpr const char* kM5KeyboardByPath = "/dev/input/by-path/platform-3f804000.i2c-event";
inline constexpr const char* kM5KeyboardMap = "/usr/share/keymaps/tca8418_keypad_m5stack_keymap.map";

struct M5Env {
    std::string fb;         // the LCD's framebuffer: /dev/fb0
    std::string keyboard;   // the built-in keyboard's evdev node; "" leaves it to the app
    std::string keymap;     // the keyboard's console keymap; "" when the file isn't there
    std::string runtime;    // the user's runtime folder: /run/user/1000
};

// The variables M5's launcher would have set, with these values.
inline std::vector<std::pair<std::string, std::string>> m5_launcher_vars(const M5Env& e) {
    std::vector<std::pair<std::string, std::string>> v;
    if (!e.fb.empty()) {
        v.emplace_back("LV_LINUX_FBDEV_DEVICE", e.fb);
        v.emplace_back("APPLAUNCH_LINUX_FBDEV_DEVICE", e.fb);
        v.emplace_back("SDL_FBDEV", e.fb);
    }
    if (!e.keyboard.empty()) {
        v.emplace_back("LV_LINUX_KEYBOARD_DEVICE", e.keyboard);
        v.emplace_back("APPLAUNCH_LINUX_KEYBOARD_DEVICE", e.keyboard);
    }
    if (!e.keymap.empty()) v.emplace_back("APPLAUNCH_LINUX_KEYBOARD_MAP", e.keymap);
    if (!e.runtime.empty()) {
        v.emplace_back("XDG_RUNTIME_DIR", e.runtime);
        v.emplace_back("PIPEWIRE_RUNTIME_DIR", e.runtime);
        v.emplace_back("PULSE_SERVER", "unix:" + e.runtime + "/pulse/native");
    }
    return v;
}

// `inherited` ("NAME=value" each) with the launcher's variables put in place
// of whatever it had under those names. The keyboard and keymap names are
// taken out even when we have no value for them: a value of ours (the tests'
// fake keyboard) means nothing to an app.
inline std::vector<std::string> m5_app_env(const std::vector<std::string>& inherited, const M5Env& e) {
    static const char* const kOurs[] = {
        "LV_LINUX_FBDEV_DEVICE",    "APPLAUNCH_LINUX_FBDEV_DEVICE",    "SDL_FBDEV",
        "LV_LINUX_KEYBOARD_DEVICE", "APPLAUNCH_LINUX_KEYBOARD_DEVICE", "APPLAUNCH_LINUX_KEYBOARD_MAP",
        "LV_LINUX_KEYBOARD_MAP",
    };
    auto vars = m5_launcher_vars(e);
    auto replaced = [&](const std::string& entry) {
        size_t eq = entry.find('=');
        std::string name = entry.substr(0, eq);
        for (const char* n : kOurs)
            if (name == n) return true;
        for (auto& [n, value] : vars)
            if (name == n) return true;
        return false;
    };
    std::vector<std::string> out;
    for (auto& entry : inherited)
        if (!replaced(entry)) out.push_back(entry);
    for (auto& [n, value] : vars) out.push_back(n + "=" + value);
    return out;
}

// The built-in keyboard as M5's launcher names it, when that node is there:
// `root` is "" on the device and a folder standing in for / in tests.
inline std::string m5_keyboard_device(const std::string& root = "") {
    struct stat st;
    std::string p = root + kM5KeyboardByPath;
    return stat(p.c_str(), &st) == 0 ? std::string(kM5KeyboardByPath) : "";
}

// Its keymap, when the file is there.
inline std::string m5_keyboard_map(const std::string& root = "") {
    struct stat st;
    std::string p = root + kM5KeyboardMap;
    return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) ? std::string(kM5KeyboardMap) : "";
}

}  // namespace zs
