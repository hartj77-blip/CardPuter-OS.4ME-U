#pragma once

#include <memory>
#include <string>
#include <vector>

#include "lvgl.h"
#include "ui/app.h"
#include "ui/solo.h"

namespace zs {

class Shell {
public:
    // Builds the status bar and home screen on the active display, and hooks
    // the keypad so the shell sees every key before LVGL does.
    // `tour`: open the welcome tour first, if it is due (ui/welcome.h).
    void start(lv_indev_t* keypad, bool tour = true);
    // "zeroshell --solo <id>" (ui/solo.h): this process runs that one app,
    // and quits when it closes. The home screen behind it does the rest
    // (power, lock, Recent).
    void start_solo(lv_indev_t* keypad, const std::string& id, const std::string& arg);
    bool solo() const { return solo_; }
    // Exit code for main(): solo::kCouldNotOpen if the app isn't here.
    int exit_code() const { return exit_code_; }

    void open_app(const std::string& id);
    void open_app(const std::string& id, const std::string& arg);
    std::string take_app_arg();
    // What the open app comes back with when one it opens is closed (Esc).
    // The welcome tour: its last page.
    void set_open_arg(const std::string& arg) { app_open_arg_ = arg; }
    void go_home();
    // Alt + Tab picked this app (ui/switcher.h): open it in place of this
    // one, with nothing to go back to (Esc there goes home).
    void switch_app(const std::string& id);
    // Esc held down (keypad hook): close the panel and go home now.
    void hold_home();
    // Tab held down (LOCK on the key): the screen off now, and the lock
    // screen (ui/lock_face.h) when it wakes.
    void hold_lock();
    // Home's photograph behind the whole screen, status bar included.
    void set_photo(bool on);
    // PRSC: save the screen to ~/Pictures/Screenshots and say so.
    void screenshot();
    // The Terminal, the camera or an M5Stack app has the screen.
    bool handed_off() const { return handoff_; }
    void toast(const std::string& msg);
    void add_focus(lv_obj_t* obj);

    // Called by the indev hook on each key press. True = consumed.
    bool handle_key(uint32_t key);
    // After handle_key: true if the press picked an item (3..9) and should
    // reach LVGL as Enter. Reading it clears it.
    bool take_press_as_enter() { bool b = press_as_enter_; press_as_enter_ = false; return b; }
    // The key handle_key acted on (after the Fn layer).
    uint32_t last_key() const { return last_key_; }
    // The open app needs no typing: plain letters are their Fn keys.
    void set_fn_layer(bool on) { fn_layer_ = on; }
    // The open screen's actions (ui/actions.h): soft-key bar, Tab menu.
    void set_actions(std::vector<Action> actions);

    static Shell& get();

    // Power manager: redraw the dim/blank overlay and pace the UI timer.
    void screen_changed();

    // Hand the screen to the Linux console terminal (see Hal::terminal_open)
    // and take it back when the terminal closes.
    bool open_terminal(const std::string& command);
    bool in_terminal() const { return handoff_ && !handoff_camera_ && !handoff_external_; }
    // The same, for the camera app (see Hal::camera_open).
    bool open_camera();
    // The same, for an app made for M5Stack's launcher (Hal::external_open).
    // Holding Esc for 3 s stops it, as on M5's launcher; then Home.
    bool open_external(const std::string& command);
    bool in_external() const { return handoff_ && handoff_external_; }
    bool in_camera() const { return handoff_ && handoff_camera_; }
    // Keypad hook, while an M5Stack app or the camera app has the screen:
    // Esc (or, in the camera, 4) going down or up.
    void external_key(uint32_t key, bool pressed);
    const std::string& current_app() const { return app_id_; }
    // Bumped each time an app opens or closes (key repeat stops at a switch).
    uint32_t app_generation() const { return app_generation_; }
    // Before a forced power-off: close the app (it saves) and the GPS track.
    void prepare_power_off();

private:
    void apply_pending();
    void system_key(uint32_t key);
    bool number_key(uint32_t key);
    void build_statusbar();
    void update_statusbar();
    void switch_to(std::unique_ptr<App> app, const std::string& title);
    void remember_back(const std::string& id);
    void go_back();
    void fit_app_root();
    static void tick_cb(lv_timer_t* t);

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* app_root_ = nullptr;   // the open app's area
    lv_obj_t* statusbar_ = nullptr;
    lv_obj_t* sb_time_ = nullptr;
    lv_obj_t* sb_title_ = nullptr;
    lv_obj_t* sb_icons_ = nullptr;
    lv_obj_t* sb_ctrl_ = nullptr;    // "Ctrl" or "Alt": tapped, waiting for the next key
    lv_obj_t* toast_ = nullptr;
    lv_obj_t* blank_ = nullptr;     // simulator only: stands in for the backlight
    lv_timer_t* tick_timer_ = nullptr;
    bool handoff_ = false;
    bool handoff_camera_ = false;   // handed to the camera app, not the terminal
    bool handoff_external_ = false; // handed to an M5Stack app
    bool drawing_ = true;           // LVGL takes redraws (off: screen off or handed over)
    uint32_t external_esc_since_ = 0;   // Esc held down since (0: it isn't)
    uint32_t camera_quit_since_ = 0;    // camera app asked to quit (held Esc/4) at (0: not)
    uint32_t handoff_since_ = 0;
    uint32_t toast_since_ = 0;
    bool toast_shown_ = false;
    uint32_t app_generation_ = 0;
    uint32_t last_key_ = 0;
    bool press_as_enter_ = false;
    bool tab_by_app_ = false;   // the open app took the last Tab (Home: All apps)
    bool fn_layer_ = false;     // reset at each app switch
    lv_indev_t* keypad_ = nullptr;
    std::unique_ptr<App> app_;
    std::string app_id_;
    std::string pending_;
    std::vector<std::pair<std::string, std::string>> back_;   // apps (and their args) that opened this one
    std::string app_open_arg_;        // what the open app was opened with
    std::string app_arg_;   // shell_open_app(id, arg): read once by the app
    lv_group_t* group_ = nullptr;

    // Apps in their own process (ui/solo.h).
    bool open_solo(const std::string& id);   // the home screen starts one
    void solo_ended(solo::End end, const std::string& what);   // ...and takes the screen back
    void report_unclean_start();             // ui/crash.h
    bool solo_ = false;          // this process is "zeroshell --solo"
    std::string solo_id_;        // ...for this app
    int exit_code_ = 0;
    int solo_pid_ = -1;          // the home screen: the app process with the screen
    std::string solo_app_;       // ...and which app it is
    bool solo_stopping_ = false; // we stopped it (Esc held): not a crash
    std::string unclean_;        // open when the last run stopped unexpectedly
};

std::unique_ptr<App> make_launcher();
// An app was opened (not home): it goes to the front of Home's Recent.
void home_opened(const std::string& id);
// Home's Recent, newest first: apps still on this device (Alt + Tab lists them).
std::vector<std::string> home_recent();
// Close App in the Alt + Tab strip: off Home's Recent.
void home_forget(const std::string& id);
// The app list was read again while home is open: redraw it (ui/app_watch.cpp).
void home_apps_changed();

}  // namespace zs
