#include "ui/shell.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "hal/hal.h"
#include "platform/keys.h"
#include "platform/platform.h"
#include "ui/actions.h"
#include "ui/app_watch.h"
#include "ui/background.h"
#include "ui/crash.h"
#include "ui/lock_face.h"
#include "ui/metrics.h"
#include "ui/numkeys.h"
#include "ui/player.h"
#include "ui/power.h"
#include "ui/quick_panel.h"
#include "ui/remote.h"
#include "ui/screenshot.h"
#include "ui/solo.h"
#include "ui/store.h"
#include "ui/suggest_bar.h"
#include "ui/switcher.h"
#include "ui/sync.h"
#include "ui/theme.h"
#include "ui/tracker.h"
#include "ui/wallpaper.h"
#include "ui/welcome.h"
#include "ui/whats_new.h"

// lv_theme_t is opaque in the public API; a child theme needs its size.
#include "src/themes/lv_theme_private.h"

namespace zs {

using namespace theme;

namespace {
lv_indev_read_cb_t g_orig_read = nullptr;
uint32_t g_last_key = 0;
lv_indev_state_t g_last_state = LV_INDEV_STATE_RELEASED;
bool g_consumed = false;      // the held key belongs to the shell, not LVGL
bool g_swallowed = false;     // the held key woke the screen; nothing else sees it
bool g_repeat = false;        // ...and it's a key worth repeating while held
bool g_as_enter = false;      // a number key that picked an item: LVGL sees Enter
bool g_esc_held = false;      // Esc is down: held long enough, it goes home
bool g_tab_held = false;      // Tab is down: held long enough, it locks (LOCK on the key)
uint32_t g_press_ms = 0, g_repeat_ms = 0, g_press_app = 0;
lv_obj_t* g_enter_box = nullptr;   // text box that had focus when Enter went down
constexpr uint32_t kRepeatDelay = 400, kRepeatEvery = 80;
constexpr uint32_t kHoldHomeMs = 600;   // hold Esc this long: home (docs/UX.md)
constexpr uint32_t kHoldLockMs = 600;   // hold Tab this long: screen off (docs/KEYS.md)
constexpr uint32_t kExternalQuitMs = 3000;   // an M5Stack app: hold Esc this long to stop it (as M5's launcher)
// The camera app quits on its own when Esc or 4 is held, but M5Stack's
// camera_app can hang on the way out (its audio engine waits forever for a
// PulseAudio thread), leaving its last frame on the LCD. After such a hold,
// give it this long to go, then stop it ourselves.
constexpr uint32_t kCameraQuitHoldMs = 800;
constexpr uint32_t kCameraQuitGraceMs = 3000;

// Only movement and deleting repeat. Enter, Tab and letters are actions
// (install, record, save a waypoint): holding one must not do it 10 times.
bool repeats(uint32_t key) {
    return key == LV_KEY_UP || key == LV_KEY_DOWN || key == LV_KEY_LEFT || key == LV_KEY_RIGHT ||
           key == LV_KEY_BACKSPACE || key == LV_KEY_DEL || key == kKeyVolumeUp || key == kKeyVolumeDown ||
           key == kKeyBrightnessUp || key == kKeyBrightnessDown || key == kKeyPageUp || key == kKeyPageDown;
}

// Wraps the keypad driver: on each new press, offer the key to the shell first.
// Keys the shell consumes never reach LVGL, so the shell repeats them itself
// while held (the TCA8418 driver has no kernel auto-repeat). Keys passed on
// to widgets get LVGL's own long-press repeat.
void keypad_hook(lv_indev_t* indev, lv_indev_data_t* data) {
    g_orig_read(indev, data);
    bool pressed = data->state == LV_INDEV_STATE_PRESSED;
    bool new_press = pressed && (g_last_state == LV_INDEV_STATE_RELEASED || data->key != g_last_key);
    if (pressed) g_last_key = data->key;
    g_last_state = data->state;
    if (Shell::get().in_external() || Shell::get().in_camera()) Shell::get().external_key(data->key, pressed);
    // PRSC while the Terminal, the camera or an M5Stack app has the screen:
    // its keys never reach handle_key, but the LCD can still be saved.
    if (new_press && data->key == kKeyPrintScreen && Shell::get().handed_off() && !power().screen_off())
        Shell::get().screenshot();
    // In an app's own process the home screen behind it keeps the power
    // state (screen off, dimming, lock): it sees the same keys.
    if (new_press && !Shell::get().solo() && power().on_key(lv_tick_get())) {
        g_swallowed = true;
    } else if (new_press && lock_face_shown()) {   // locked: Tab unlocks; no key does anything else
        if (data->key == LV_KEY_NEXT) lock_face_hide();
        g_swallowed = true;
    } else if (new_press) {
        g_press_ms = g_repeat_ms = lv_tick_get();
        g_press_app = Shell::get().app_generation();
        g_consumed = Shell::get().handle_key(data->key);
        g_as_enter = Shell::get().take_press_as_enter();
        g_repeat = g_consumed && repeats(Shell::get().last_key());
        // Esc (or ` standing in for it) did Back on the press; held on, it
        // goes all the way home.
        g_esc_held = Shell::get().last_key() == LV_KEY_ESC;
        // Tab did its menu (or focus move) on the press; held on, it locks.
        g_tab_held = Shell::get().last_key() == LV_KEY_NEXT;
    } else if (pressed && g_tab_held && lv_tick_elaps(g_press_ms) > kHoldLockMs) {
        g_tab_held = false;
        Shell::get().hold_lock();
        g_consumed = true;   // the rest of the press is the shell's
    } else if (pressed && g_esc_held && lv_tick_elaps(g_press_ms) > kHoldHomeMs) {
        g_esc_held = false;
        Shell::get().hold_home();
        // The rest of the press is the shell's: nothing on the home screen
        // sees an Esc release.
        g_consumed = true;
    } else if (pressed && g_repeat && lv_tick_elaps(g_press_ms) > kRepeatDelay &&
               lv_tick_elaps(g_repeat_ms) > kRepeatEvery) {
        // The press opened or closed an app: the rest of it isn't for the new
        // one (it stays consumed, so LVGL doesn't see it either).
        if (Shell::get().app_generation() != g_press_app) {
            g_repeat = false;
        } else {
            g_repeat_ms = lv_tick_get();
            Shell::get().handle_key(data->key);
            Shell::get().take_press_as_enter();
        }
    } else if (!pressed) {
        g_consumed = false;
        g_swallowed = false;
        g_repeat = false;
        g_esc_held = false;
        g_tab_held = false;
        g_as_enter = false;
    }
    // 3..9 picked an item and focused it: the rest of the press is an Enter
    // on it, so it opens just as if Enter had been pressed there.
    if (g_as_enter && pressed) data->key = LV_KEY_ENTER;
    // Enter in a one-line text box fires READY on the press, and the app
    // usually closes the box then. LVGL sends the release (a click) to
    // whatever has focus by then: a list row behind the box, which would
    // connect, open SSH or accept a request nobody chose. If the focus moved
    // while Enter was down, drop the release.
    lv_group_t* g = lv_indev_get_group(indev);
    lv_obj_t* focused = g ? lv_group_get_focused(g) : nullptr;
    if (new_press && !g_consumed && !g_swallowed && data->key == LV_KEY_ENTER && focused &&
        lv_obj_check_type(focused, &lv_textarea_class)) {
        g_enter_box = focused;
    } else if (g_enter_box && (data->key != LV_KEY_ENTER || focused != g_enter_box)) {
        if (focused != g_enter_box) lv_indev_wait_release(indev);
        g_enter_box = nullptr;
    }
    if (!pressed) g_enter_box = nullptr;
    if (pressed && (g_consumed || g_swallowed)) data->state = LV_INDEV_STATE_RELEASED;  // LVGL never sees it
}

const char* battery_symbol(int pct) {
    if (pct >= 90) return LV_SYMBOL_BATTERY_FULL;
    if (pct >= 65) return LV_SYMBOL_BATTERY_3;
    if (pct >= 40) return LV_SYMBOL_BATTERY_2;
    if (pct >= 15) return LV_SYMBOL_BATTERY_1;
    return LV_SYMBOL_BATTERY_EMPTY;
}

// A one-line text box whose inside is shorter than a line of text scrolls
// up and down as you type. Make the top and bottom padding whatever leaves
// exactly room for one line, centred, for any box height and font.
void fit_one_line_box(lv_event_t* e) {
    lv_obj_t* ta = static_cast<lv_obj_t*>(lv_event_get_target(e));
    if (!lv_textarea_get_one_line(ta)) return;
    int32_t line = lv_font_get_line_height(lv_obj_get_style_text_font(ta, LV_PART_MAIN));
    int32_t room = lv_obj_get_height(ta) - 2 * lv_obj_get_style_border_width(ta, LV_PART_MAIN) - line;
    int32_t top = room > 0 ? room / 2 : 0;
    int32_t bottom = room > 0 ? room - top : 0;
    if (lv_obj_get_style_pad_top(ta, LV_PART_MAIN) != top) lv_obj_set_style_pad_top(ta, top, 0);
    if (lv_obj_get_style_pad_bottom(ta, LV_PART_MAIN) != bottom) lv_obj_set_style_pad_bottom(ta, bottom, 0);
}
}  // namespace

Shell& Shell::get() {
    static Shell s;
    return s;
}

void Shell::start(lv_indev_t* keypad, bool tour) {
    keypad_ = keypad;
    if (keypad_) {
        g_orig_read = lv_indev_get_read_cb(keypad_);
        lv_indev_set_read_cb(keypad_, keypad_hook);
    }

    // Dark theme, white for focus, sliders, cursors. LVGL's default theme
    // puts white text on a focused button; ours is lit white, so a small
    // child theme turns that text black, adds the focus gradient and squares
    // the corners. It also gives text boxes a fixed padding: the default
    // theme scales padding with the screen's DPI, and the device's
    // framebuffer reports about 190 dpi (130 in the simulator), which left a
    // fixed-height one-line box shorter inside than a line of text. LVGL then
    // scrolled it down and back up on every key, and the text bounced. 8 is
    // what the theme gives at 130 dpi, so the simulator looks the same.
    // A one-line box also gets fit_one_line_box: 8 px still left a 34 px box
    // 2 px short of a line, and a password box, whose text changes again when
    // the typed letter turns into a dot, moved on every key.
    lv_display_t* disp = lv_display_get_default();
    lv_theme_t* th = lv_theme_default_init(disp, c(kAccent), c(kAccent), true, &zs_font_12);
    static lv_theme_t mono;
    static lv_style_t lit, square, field;
    static bool made = false;
    if (!made) {
        made = true;
        lv_style_init(&lit);
        lv_style_set_bg_color(&lit, c(kFocus));
        lv_style_set_bg_grad_color(&lit, c(kFocusLow));
        lv_style_set_bg_grad_dir(&lit, LV_GRAD_DIR_VER);
        lv_style_set_bg_opa(&lit, LV_OPA_COVER);
        lv_style_set_text_color(&lit, c(kOnFocus));
        lv_style_init(&square);
        lv_style_set_radius(&square, 0);
        lv_style_set_shadow_width(&square, 0);
        lv_style_init(&field);
        lv_style_set_pad_all(&field, 8);
        mono = *th;
        lv_theme_set_parent(&mono, th);
        lv_theme_set_apply_cb(&mono, [](lv_theme_t*, lv_obj_t* o) {
            if (lv_obj_check_type(o, &lv_button_class) || lv_obj_check_type(o, &lv_list_button_class)) {
                lv_obj_add_style(o, &square, 0);
                lv_obj_add_style(o, &lit, LV_STATE_FOCUS_KEY);
                lv_obj_add_style(o, &lit, LV_STATE_FOCUSED);
            } else if (lv_obj_check_type(o, &lv_textarea_class)) {
                lv_obj_add_style(o, &field, 0);
                lv_obj_add_event_cb(o, fit_one_line_box, LV_EVENT_SIZE_CHANGED, nullptr);
            }
        });
    }
    lv_display_set_theme(disp, &mono);

    screen_ = lv_screen_active();
    lv_obj_set_style_bg_color(screen_, c(kBg), 0);
    lv_obj_set_style_bg_opa(screen_, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen_, c(kText), 0);
    lv_obj_remove_flag(screen_, LV_OBJ_FLAG_SCROLLABLE);

    build_statusbar();

    content_ = lv_obj_create(screen_);
    style_plain(content_);
    lv_obj_set_size(content_, kScreenW, kContentH);
    lv_obj_set_pos(content_, 0, kStatusH);
    lv_obj_remove_flag(content_, LV_OBJ_FLAG_SCROLLABLE);

    toast_ = lv_label_create(screen_);
    // Notifications drop from under the clock, a small lifted sheet.
    style_raised(toast_);
    lv_obj_set_style_pad_hor(toast_, 10, 0);
    lv_obj_set_style_pad_ver(toast_, 4, 0);
    lv_obj_set_style_max_width(toast_, kScreenW - 16, 0);
    lv_obj_align(toast_, LV_ALIGN_TOP_MID, 0, kStatusH + 4);
    lv_obj_add_flag(toast_, LV_OBJ_FLAG_HIDDEN);

    quick_panel_build(screen_);
    actions_build(screen_);
    suggest_build(screen_);

    lock_face_build();   // under the backlight stand-in
    metrics_build(disp);   // beta readout (ui/metrics.h), under it too

    // Simulator stand-in for the backlight: a black layer over everything.
    blank_ = lv_obj_create(lv_layer_top());
    style_plain(blank_);
    lv_obj_set_size(blank_, kScreenW, kScreenH);
    lv_obj_set_style_bg_color(blank_, c(0x000000), 0);
    lv_obj_set_style_bg_opa(blank_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(blank_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(blank_, LV_OBJ_FLAG_HIDDEN);

    if (!solo_) {   // solo: start_solo() opens the one app
        // Before the first app opens (and replaces it): what the last run had open.
        unclean_ = crash::take_unclean();
        power().start();
        go_home();
        // A new owner: the welcome tour first, instead of Home (Esc skips it).
        // After an update: what changed, once (ui/whats_new.h).
        if (tour && welcome_due()) {
            pending_ = kWelcomeId;
            whats_new_seen();   // everything is new to them; the tour says it
        } else if (tour && whats_new_due()) {
            pending_ = kWhatsNewId;
        }
        apply_pending();
    }
    tick_timer_ = lv_timer_create(tick_cb, 100, this);
    update_statusbar();
    report_unclean_start();
}

void Shell::start_solo(lv_indev_t* keypad, const std::string& id, const std::string& arg) {
    solo_ = true;
    solo_id_ = id;
    // start() opens home and starts the power manager; here pending_ is the
    // app instead, and power stays with the home screen behind us.
    start(keypad, false);
    pending_ = id;
    app_arg_ = arg;
    apply_pending();
}

// The last run stopped unexpectedly (a crash, or the watchdog): say which app
// was open, once, and log it.
void Shell::report_unclean_start() {
    if (solo_) return;
    std::string was;
    was.swap(unclean_);
    if (was.empty()) return;
    crash::log(was, "ZeroShell stopped unexpectedly with this open (journalctl -u zeroshell -b says why)");
    const AppInfo* a = app_find(was);
    if (a) toast(std::string(a->name) + " stopped unexpectedly");
    else if (was == "home") toast("The home screen restarted after a problem");
}

// Ubuntu's top bar: what's open on the left, date and time in the middle,
// system status on the right.
void Shell::build_statusbar() {
    lv_obj_t* bar = statusbar_ = lv_obj_create(screen_);
    style_plain(bar);
    lv_obj_set_size(bar, kScreenW, kStatusH);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_set_style_bg_color(bar, c(kTopBar), 0);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_hor(bar, 7, 0);
    lv_obj_remove_flag(bar, LV_OBJ_FLAG_SCROLLABLE);

    sb_title_ = label(bar, "", &zs_font_12, kText);
    lv_obj_align(sb_title_, LV_ALIGN_LEFT_MID, 0, 0);

    sb_time_ = label(bar, "--:--", &zs_font_12, kText);
    lv_obj_align(sb_time_, LV_ALIGN_CENTER, 0, 0);

    sb_icons_ = label(bar, "", &zs_font_12, kText);
    lv_obj_align(sb_icons_, LV_ALIGN_RIGHT_MID, 0, 0);

    // Ctrl (or Alt) tapped and waiting for its key, as the keyboard's LEDs
    // show Shift, Fn and Sym. Placed when shown, just right of the title.
    sb_ctrl_ = lv_obj_create(bar);
    style_plain(sb_ctrl_);
    lv_obj_set_size(sb_ctrl_, LV_SIZE_CONTENT, 14);
    lv_obj_set_style_pad_hor(sb_ctrl_, 4, 0);
    lv_obj_set_style_radius(sb_ctrl_, 0, 0);
    lv_obj_set_style_bg_color(sb_ctrl_, c(kAccent), 0);
    lv_obj_set_style_bg_opa(sb_ctrl_, LV_OPA_COVER, 0);
    lv_obj_remove_flag(sb_ctrl_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_center(label(sb_ctrl_, "Ctrl", &zs_font_12, kOnAccent));
    lv_obj_add_flag(sb_ctrl_, LV_OBJ_FLAG_HIDDEN);
}

void Shell::update_statusbar() {
    char buf[96];
    auto& h = hal();
    BatteryInfo b = h.battery();
    NetStatus n = h.net();
    std::string icons;
    if (h.muted()) icons += LV_SYMBOL_MUTE "  ";
    if (h.record_state().recording) icons += LV_SYMBOL_STOP " REC  ";
    else if (h.playback().playing) icons += LV_SYMBOL_AUDIO "  ";
    if (track_state().recording) icons += LV_SYMBOL_GPS "  ";
    if (n.usb_gadget) icons += LV_SYMBOL_USB "  ";
    if (!n.tether.empty()) icons += ZS_ICON_PHONE "  ";
    if (!n.tailscale_ip.empty()) icons += "TS  ";
    if (sync_running_cached()) icons += LV_SYMBOL_LOOP "  ";
    // Apps still working in the background (ui/background.h): their icons.
    for (const std::string& id : background_running())
        if (const AppInfo* a = app_find(id)) icons += std::string(a->symbol) + "  ";
    if (n.bt_enabled) icons += LV_SYMBOL_BLUETOOTH "  ";
    if (n.wifi_connected) icons += LV_SYMBOL_WIFI "  ";
    if (b.charging) icons += LV_SYMBOL_CHARGE " ";
    icons += battery_symbol(b.percent < 0 ? 0 : b.percent);
    if (b.percent >= 0) {
        snprintf(buf, sizeof buf, " %d%%", b.percent);
        icons += buf;
    }
    int left = power().minutes_left();
    if (power().show_time_left() && !b.external_power && left >= 0) {
        snprintf(buf, sizeof buf, " %d:%02d", left / 60, left % 60);
        icons += buf;
    }
    lv_label_set_text(sb_icons_, icons.c_str());
    lv_obj_set_style_text_color(sb_icons_, c(b.percent >= 0 && b.percent < 15 && !b.charging ? kBad : kText), 0);

    // The clock gives way as the bar fills: first it drops the date, then it
    // moves next to the status icons, and last it takes the title's place.
    time_t now = time(nullptr);
    tm lt{};
    localtime_r(&now, &lt);
    lv_obj_update_layout(sb_icons_);
    lv_obj_update_layout(sb_title_);
    const int gap = 8;
    int left_end = lv_obj_get_width(sb_title_);
    int right_start = lv_obj_get_x(sb_icons_);
    auto fits = [&](const char* f) {
        strftime(buf, sizeof buf, f, &lt);
        lv_label_set_text(sb_time_, buf);
        lv_obj_align(sb_time_, LV_ALIGN_CENTER, 0, 0);
        lv_obj_update_layout(sb_time_);
        int x = lv_obj_get_x(sb_time_);
        return x >= left_end + gap && x + lv_obj_get_width(sb_time_) + gap <= right_start;
    };
    bool title = true;
    if (!fits("%b %-d  %H:%M") && !fits("%H:%M")) {
        int x = right_start - gap - lv_obj_get_width(sb_time_);
        title = x >= left_end + gap;
        lv_obj_align(sb_time_, LV_ALIGN_LEFT_MID, title ? x : 0, 0);
    }
    if (title) lv_obj_remove_flag(sb_title_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(sb_title_, LV_OBJ_FLAG_HIDDEN);
}

void Shell::tick_cb(lv_timer_t* t) {
    auto* s = static_cast<Shell*>(lv_timer_get_user_data(t));
    hal().poll();
    power().tick(lv_tick_get());
    // Ctrl or Alt tapped: the chip says which.
    bool ctrl = platform_ctrl_pending(), alt = platform_alt_pending();
    const char* chip = ctrl && alt ? "Ctrl Alt" : ctrl ? "Ctrl" : alt ? "Alt" : "";
    lv_obj_t* chip_label = lv_obj_get_child(s->sb_ctrl_, 0);
    bool chip_changed = chip[0] && std::strcmp(lv_label_get_text(chip_label), chip) != 0;
    if (chip_changed) lv_label_set_text(chip_label, chip);
    if (chip_changed || bool(chip[0]) == lv_obj_has_flag(s->sb_ctrl_, LV_OBJ_FLAG_HIDDEN)) {
        if (chip[0]) {
            // After the app's title, whose width varies; at the left on home, which has none.
            if (lv_label_get_text(s->sb_title_)[0])
                lv_obj_align_to(s->sb_ctrl_, s->sb_title_, LV_ALIGN_OUT_RIGHT_MID, 6, 0);
            else
                lv_obj_align(s->sb_ctrl_, LV_ALIGN_LEFT_MID, 0, 0);
            lv_obj_remove_flag(s->sb_ctrl_, LV_OBJ_FLAG_HIDDEN);
        }
        else lv_obj_add_flag(s->sb_ctrl_, LV_OBJ_FLAG_HIDDEN);
    }
    remote_tick(lv_tick_get());
    background_tick(lv_tick_get());
    sync_tick(lv_tick_get());
    player_tick();
    track_tick();
    // New mesh message while you're elsewhere: show it.
    static int mesh_seen = 0, mesh_n = 0;
    if (++mesh_n % 5 == 0) {
        int seq = hal().mesh_seq();
        if (seq > mesh_seen) {
            auto msgs = hal().mesh_messages();
            if (s->current_app() != "mesh" && !msgs.empty() && !msgs.back().mine) {
                const MeshMessage& m = msgs.back();
                s->toast(LV_SYMBOL_ENVELOPE " " + m.from + ": " + m.text.substr(0, 60));
                hal().beep(1320, 60);
            }
        }
        mesh_seen = seq;
    }
    static int n = 0;
    // Esc held down in an M5Stack app (keys come only as they change while
    // it has the screen, so this is checked here, not in the keypad hook).
    if (s->in_external() && s->external_esc_since_ &&
        lv_tick_elaps(s->external_esc_since_) > kExternalQuitMs) {
        s->external_esc_since_ = 0;
        if (s->solo_pid_ > 0) {
            // Its own Esc-held goes home too; this is for one that froze.
            std::fprintf(stderr, "zeroshell: Esc held, stopping %s\n", s->solo_app_.c_str());
            s->solo_stopping_ = true;
            solo::stop(s->solo_pid_);
        } else {
            std::fprintf(stderr, "zeroshell: Esc held, stopping %s\n", s->app_id_.c_str());
            hal().external_close();
        }
    }
    // Esc or 4 held in the camera: it should be quitting. If it's still
    // there a few seconds later, it hung on the way out.
    if (s->in_camera() && s->external_esc_since_ && !s->camera_quit_since_ &&
        lv_tick_elaps(s->external_esc_since_) > kCameraQuitHoldMs)
        s->camera_quit_since_ = lv_tick_get() | 1;
    if (s->in_camera() && s->camera_quit_since_ &&
        lv_tick_elaps(s->camera_quit_since_) > kCameraQuitGraceMs) {
        s->camera_quit_since_ = 0;
        if (hal().camera_active()) {
            std::fprintf(stderr, "zeroshell: camera app didn't quit, stopping it\n");
            hal().camera_close();   // SIGTERM, SIGKILL after ~1 s
        }
    }
    // Terminal closed (exit, or tmux detach with Ctrl+Q), camera app or
    // M5Stack app closed: take the screen back.
    if (s->solo_pid_ > 0) {
        // Stopped by us (Esc held; solo::stop collected it): not a crash.
        std::string what;
        solo::End end = s->solo_stopping_ ? solo::End::Clean : solo::poll(s->solo_pid_, &what);
        if (end != solo::End::Running) s->solo_ended(end, what);
    } else if (s->handoff_ && lv_tick_elaps(s->handoff_since_) > 1500) {
        // Nobody is looking: don't leave the sensor running with the screen off.
        if (s->handoff_camera_ && power().screen_off()) hal().camera_close();
        bool active = s->handoff_camera_     ? hal().camera_active()
                      : s->handoff_external_ ? hal().external_active()
                                             : hal().terminal_active();
        if (!active) {
            if (s->handoff_external_) {
                // Its page in ZeroShell only says "running": go home.
                s->go_home();
            } else if (!s->handoff_camera_) {
                platform_console_handoff(false);
                // Back where it was opened from (Code, REPL, Remote), or home.
                if (s->app_id_ == "terminal") s->go_back();
            }
            s->handoff_ = s->handoff_camera_ = s->handoff_external_ = false;
            s->external_esc_since_ = 0;
            s->camera_quit_since_ = 0;
            power().set_handoff(false);
            s->screen_changed();
        }
    }
    // About once a second: the console must not be showing over us (the
    // Terminal's hand-off is the one time tty1 is a text console on purpose).
    static int console_n = 0;
    if (!s->in_terminal() && ++console_n % 10 == 0 && platform_reclaim_console()) {
        lv_obj_invalidate(lv_screen_active());
        lv_obj_invalidate(lv_layer_top());
        lv_obj_invalidate(lv_layer_sys());
    }
    // Screen off or terminal: the timer runs every 500 ms and nothing is drawn.
    if (!power().screen_off() && !s->handoff_ && ++n % 10 == 0) {
        s->update_statusbar();
        lock_face_tick();
    }
    if (s->app_) s->app_->tick();
    metrics_tick();
    number_hints_tick();
    suggest_tick();
    if (n % 10 == 0) quick_panel_refresh();
    s->apply_pending();
    if (s->toast_shown_ && lv_tick_elaps(s->toast_since_) > 2000) {   // wrap-safe
        lv_obj_add_flag(s->toast_, LV_OBJ_FLAG_HIDDEN);
        s->toast_shown_ = false;
    }
}

void Shell::switch_to(std::unique_ptr<App> app, const std::string& title) {
    ++app_generation_;
    fn_layer_ = false;
    switcher_close();
    number_hints_hide();
    quick_panel_close();
    actions_confirm_close();
    actions_clear();
    app_root_ = nullptr;
    // Destroy the old app while its widgets still exist: destructors read
    // them (Notes saves its text), then the widgets and group go away.
    app_.reset();
    if (group_) {
        if (keypad_) lv_indev_set_group(keypad_, nullptr);
        lv_group_delete(group_);
        group_ = nullptr;
    }
    lv_obj_clean(content_);
    set_photo(false);   // home turns it back on
    app_ = std::move(app);

    group_ = lv_group_create();
    lv_group_set_wrap(group_, true);
    app_->group = group_;
    if (keypad_) lv_indev_set_group(keypad_, group_);

    lv_obj_t* root = lv_obj_create(content_);
    style_plain(root);
    lv_obj_set_size(root, kScreenW, kContentH);
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    app_root_ = root;
    app_->build(root);
    fit_app_root();

    lv_label_set_text(sb_title_, title.c_str());
    update_statusbar();
}

// Wi-Fi, Bluetooth and Battery were apps of their own once; they are
// sections of Settings now (app_is_settings_section). Their ids still open
// them: installed apps use them (Tether's "pick it in Wi-Fi"), and so do
// scripts.
void Shell::open_app(const std::string& id) {
    if (app_is_settings_section(id)) {
        open_app("settings", id);
        return;
    }
    // Deferred: apps often call this from their own on_key(), and switching
    // destroys the calling app. apply_pending() runs once the call returns.
    pending_ = id;
    app_arg_.clear();
    remember_back(id);
}

void Shell::open_app(const std::string& id, const std::string& arg) {
    if (app_is_settings_section(id)) {
        open_app("settings", id);
        return;
    }
    pending_ = id;
    app_arg_ = arg;
    remember_back(id);
}

// One app opening another (Settings > Software update, Files > Notes): Esc at the new
// one's first screen comes back here, not home. Home itself isn't kept: it's
// where an empty stack goes anyway.
void Shell::remember_back(const std::string& id) {
    if (app_id_.empty() || app_id_ == "home" || app_id_ == id) return;
    if (!back_.empty() && back_.back().first == app_id_) return;
    // With what it was opened with, so it comes back the same (Settings at
    // its Bluetooth section, not its first page).
    back_.push_back({app_id_, app_open_arg_});
    if (back_.size() > 8) back_.erase(back_.begin());
}

void Shell::go_back() {
    if (back_.empty()) {
        go_home();
        return;
    }
    pending_ = back_.back().first;
    app_arg_ = back_.back().second;
    back_.pop_back();
}

std::string Shell::take_app_arg() {
    std::string a;
    a.swap(app_arg_);
    return a;
}

void Shell::go_home() {
    pending_ = "home";
    back_.clear();
}

void Shell::switch_app(const std::string& id) {
    if (id == "home") {
        go_home();
        return;
    }
    pending_ = id;
    app_arg_.clear();
    back_.clear();
}

void Shell::set_actions(std::vector<Action> actions) {
    actions_set(std::move(actions));
    fit_app_root();
}

// A screen with actions has the soft-key bar under it: kBodyH, not kContentH.
void Shell::fit_app_root() {
    if (app_root_) lv_obj_set_height(app_root_, actions_bar_shown() ? kBodyH : kContentH);
}

void Shell::hold_lock() {
    // Locking forgets the Apps password (Settings > Security > Ask for password).
    store::forget_password();
    // The terminal or camera has the screen (and Tab). In an app's own
    // process, the home screen behind it does the locking.
    if (handoff_ || solo_) return;
    switcher_close();
    // Tab opened the menu on the press: put it away, so the screen comes back
    // as it was.
    actions_menu_close();
    actions_sheet_close();
    number_hints_hide();
    // On Home, Tab opened All apps: back to Home. (Lists never take Tab, so
    // there the press opened the menu, closed above.)
    if (tab_by_app_ && app_id_ == "home" && app_) app_->on_back();
    tab_by_app_ = false;
    power().lock_now(lv_tick_get());
    if (power().screen_off()) lock_face_show();
}

// Home's photograph runs under the status bar: the screen carries it and the
// bar turns see-through. Every other screen has the black bar.
void Shell::set_photo(bool on) {
    lv_obj_set_style_bg_image_src(screen_, on ? wallpaper_home() : nullptr, 0);
    lv_obj_set_style_bg_opa(statusbar_, on ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
}

void Shell::screenshot() {
    if (solo_) return;   // the home screen behind saves it (the same LCD)
    std::string path = screenshot_save();
    if (handoff_) {
        // Nothing of ours is on screen to show a message: a beep instead.
        hal().beep(path.empty() ? 330 : 1760, 60);
        return;
    }
    toast(path.empty() ? "Screenshot failed" : "Screenshot saved to Pictures/Screenshots");
}

void Shell::hold_home() {
    if (handoff_) return;   // the terminal or camera has the screen
    if (quick_panel_is_open()) quick_panel_close();
    switcher_close();
    actions_menu_close();
    actions_sheet_close();
    actions_confirm_close();
    number_hints_hide();
    if (app_id_ != "home") go_home();
    apply_pending();
}

void Shell::apply_pending() {
    if (pending_.empty()) return;
    std::string id;
    id.swap(pending_);
    // An app in its own process: it opened once; anything after that (home,
    // Esc at its first screen, another app) closes it. Another app is
    // opened by the home screen behind it (ui/solo.h).
    if (solo_ && app_id_ == solo_id_) {
        if (id != "home" && id != solo_id_) solo::request_open(id, app_arg_);
        app_arg_.clear();
        platform_request_quit();
        return;
    }
    if (!solo_) crash::opened(id);
    // In the journal (journalctl -u zeroshell): which app was open when
    // something went wrong. The device tests read it too.
    std::fprintf(stderr, "zeroshell: open %s\n", id.c_str());
    if (id == "home") {
        app_id_ = "home";
        // Apps installed or removed from the command line while another app
        // was open (ui/app_watch.cpp): read the list again before home shows it.
        if (app_watch_take_changed()) {
            std::fprintf(stderr, "zeroshell: apps changed on disk while away, reading them again\n");
            app_registry_reload();
        }
        switch_to(make_launcher(), "");
        return;
    }
    if (id == kWelcomeId) {   // not an app: never in Recent or All apps
        app_id_ = id;
        app_open_arg_ = app_arg_;
        switch_to(make_welcome(), "Welcome");
        app_arg_.clear();
        return;
    }
    if (id == kWhatsNewId) {  // not an app either
        app_id_ = id;
        app_open_arg_.clear();
        switch_to(make_whats_new(), "What's new");
        app_arg_.clear();
        return;
    }
    if (app_find(id) && !solo_) home_opened(id);
    if (!solo_ && solo::enabled() && app_find(id) && solo::wanted(id) && open_solo(id)) return;
    if (const AppInfo* info = app_find(id)) {
        app_id_ = id;
        // Copy what switch_to needs: an app may reload the registry.
        auto make = info->make;
        std::string name = info->name;
        app_open_arg_ = app_arg_;
        switch_to(make(), name);
        app_arg_.clear();   // build() had its chance to read it
        return;
    }
    app_arg_.clear();
    if (solo_) {   // the home screen says so
        exit_code_ = solo::kCouldNotOpen;
        platform_request_quit();
        return;
    }
    // Installable apps (docs/APPS.md) that aren't on this device yet.
    toast("Not installed: get it from Apps");
}

void Shell::toast(const std::string& msg) {
    lv_label_set_text(toast_, msg.c_str());
    lv_obj_remove_flag(toast_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(toast_);
    toast_since_ = lv_tick_get();
    toast_shown_ = true;
}

void Shell::prepare_power_off() {
    // Close the open app (Notes saves) and finish the GPS track, so a flat
    // battery loses nothing that was on screen. Going home destroys the app
    // properly (with its widgets), so nothing dangles if power-off fails.
    if (app_id_ != "home") {
        app_id_ = "home";
        switch_to(make_launcher(), "");
    }
    if (solo_) return;   // the GPS track and learned words are the home screen's
    track_stop();
    suggest_flush();   // the words learned in the last half minute
}

void Shell::add_focus(lv_obj_t* obj) {
    if (group_) lv_group_add_obj(group_, obj);
}

bool Shell::handle_key(uint32_t key) {
    bool used = false;
    press_as_enter_ = false;
    tab_by_app_ = false;
    lv_obj_t* focused = group_ ? lv_group_get_focused(group_) : nullptr;
    bool in_text = focused && lv_obj_check_type(focused, &lv_textarea_class);
    bool panel = quick_panel_is_open();
    // Esc (top-left) is Back. On a USB or Bluetooth keyboard, which may have
    // no Esc key, ` doubles as Back. In a text box it types a `, unless the
    // box is empty: then it's Back too, so there's always a way out of a
    // password or search box. On the built-in keyboard (Sym + W) it is only
    // ever a `.
    if (key == '`' && platform_backtick_is_esc() &&
        (panel || actions_confirm_is_open() || !in_text || lv_textarea_get_text(focused)[0] == '\0'))
        key = LV_KEY_ESC;
    // PRSC (Fn + J): first, before anything changes what is on the screen,
    // whatever is open (menus, the panel, a confirm box, any app).
    if (key == kKeyPrintScreen) {
        last_key_ = key;
        screenshot();
        return true;
    }
    // Alt + Tab (ui/switcher.h): whatever is open, text box or not. While
    // its strip is up, it takes every key.
    if (is_alt_tab_key(key) || switcher_is_open()) {
        last_key_ = key;
        bool used = switcher_key(key);
        apply_pending();
        return used;
    }
    // Screens that need no typing (the home screen, the taskbar panel) get
    // the Fn layer without Fn held: f/z/x/c are arrows, a/s/d volume, and so
    // on (keys.h). Shift + a letter is still the letter.
    if ((panel || (fn_layer_ && !in_text)) && key < 128 && std::islower(int(key))) {
        key = fn_layer_key(key);
        if (!key) return true;   // nothing on the Fn layer there
    }
    last_key_ = key;
    // Whatever was asked for, the number badges have done their job (0
    // itself shows or hides them).
    if (key != '0' && key != kKeyHelp) number_hints_hide();
    // Word suggestions (ui/suggest_bar.h): while some show for the text box
    // in focus, Tab types the first. Not under a menu, the panel or a
    // confirm box, which take the keys themselves.
    bool covered = panel || actions_confirm_is_open() || actions_sheet_is_open() || actions_menu_is_open();
    if (suggest_key(key, in_text && !covered ? focused : nullptr)) {
        used = true;
    } else if (key == ctrl_key(' ')) {
        // Ctrl + Space: the taskbar panel, from anywhere, text box or not.
        actions_menu_close();
        if (panel) quick_panel_close();
        else quick_panel_open();
        used = true;
    } else if (actions_confirm_is_open() && actions_confirm_key(key)) {
        used = true;   // the confirm box: Enter or Esc, nothing else
    } else if (actions_sheet_is_open()) {
        actions_sheet_close();   // the key sheet: any key closes it
        used = true;
    } else if (actions_menu_is_open() && actions_menu_key(key)) {
        used = true;   // the Tab menu takes every key but the shell's own
    } else if (panel && quick_panel_key(key)) {
        used = true;
    } else if (!panel && app_ && app_->on_key(key)) {
        used = true;
        tab_by_app_ = key == kKeyNext;
    } else if (!panel && key == kKeyNext && actions_have_menu()) {
        // Tab: the screen's menu (docs/UX.md). Screens without one keep Tab.
        actions_menu_open(focused, lv_label_get_text(sb_title_));
        used = true;
    } else if (is_ctrl_key(key)) {
        // Ctrl + a letter: that menu action. Never to a widget either (a
        // text box would type it).
        if (!panel) actions_run_letter(char(key - kKeyCtrl));
        used = true;
    } else if (is_shell_key(key)) {
        system_key(key);
        used = true;   // never to a widget: a text box would type it
    } else if (!panel && !in_text && key >= '0' && key <= '9') {
        used = number_key(key);
    } else if ((key == LV_KEY_UP || key == LV_KEY_DOWN) && group_) {
        // Up/Down move focus between widgets, but never out of a text box:
        // a pop-up box would stay on screen with typing going to the list
        // hidden behind it. (Multi-line boxes move their cursor instead.)
        if (!in_text) {
            if (key == LV_KEY_UP) lv_group_focus_prev(group_);
            else lv_group_focus_next(group_);
            used = true;
        }
    } else if (key == LV_KEY_ESC) {
        if (app_ && app_->on_back()) {
            used = true;
        } else if (app_id_ != "home") {
            go_back();   // to the app that opened this one, else home
            used = true;
        }
    }
    apply_pending();
    return used;
}

void Shell::system_key(uint32_t key) {
    char buf[32];
    bool panel = quick_panel_is_open();
    switch (key) {
        case kKeyVolumeUp:
        case kKeyVolumeDown:
            std::snprintf(buf, sizeof buf, "Volume %d%%", step_volume(key == kKeyVolumeUp ? +1 : -1));
            if (!panel) toast(buf);
            break;
        case kKeyMute:
            hal().set_muted(!hal().muted());
            if (!panel) toast(hal().muted() ? "Sound off" : "Sound on");
            break;
        case kKeyBrightnessUp:
        case kKeyBrightnessDown:
            std::snprintf(buf, sizeof buf, "Brightness %d%%", step_brightness(key == kKeyBrightnessUp ? +1 : -1));
            if (!panel) toast(buf);
            break;
        case kKeyPlayPause: player_media_key(MediaKey::PlayPause); break;
        case kKeyNextTrack: player_media_key(MediaKey::Next); break;
        case kKeyPrevTrack: player_media_key(MediaKey::Previous); break;
        case kKeyPageUp:
        case kKeyPageDown: {
            // Five items at a time, stopping at the ends.
            if (!group_ || panel) break;
            int n = int(lv_group_get_obj_count(group_));
            lv_obj_t* f = lv_group_get_focused(group_);
            int at = 0;
            while (at < n && lv_group_get_obj_by_index(group_, uint32_t(at)) != f) ++at;
            if (at == n) at = 0;
            int to = std::clamp(at + (key == kKeyPageDown ? 5 : -5), 0, n - 1);
            if (n > 0) lv_group_focus_obj(lv_group_get_obj_by_index(group_, uint32_t(to)));
            break;
        }
        case kKeyHelp:
            // HELP (Fn + H): the keys for this screen, the same as 0.
            if (!panel) number_key('0');
            break;
        // Insert (INS, Fn + B) reaches the open app first (App::on_key), and
        // the Terminal gets it from the console. Nothing else uses it.
        default: break;   // Insert, F1..F12: nothing yet
    }
    quick_panel_refresh();
    update_statusbar();
}

bool Shell::number_key(uint32_t key) {
    switch (key) {
        case '0':
            // The key sheet where the screen has actions; elsewhere, badges on
            // what 1 to 9 pick (lists show theirs all the time).
            if (actions_bar_shown()) actions_sheet_open(lv_label_get_text(sb_title_));
            else if (number_hints_shown()) number_hints_hide();
            else if (number_hints_show(number_targets(group_)) == 0) toast("Nothing to pick here");
            return true;
        default: {
            auto targets = number_targets(group_);
            size_t i = key - '1';
            if (i >= targets.size()) return true;
            lv_group_focus_obj(targets[i]);
            lv_obj_scroll_to_view(targets[i], LV_ANIM_OFF);
            // Not consumed: the keypad hook passes the press on as Enter.
            press_as_enter_ = true;
            return false;
        }
    }
}

bool Shell::open_terminal(const std::string& command) {
    platform_console_handoff(true);
    if (!hal().terminal_open(command)) {
        platform_console_handoff(false);
        return false;
    }
    handoff_ = true;
    handoff_since_ = lv_tick_get();
    power().set_handoff(true);
    screen_changed();
    return true;
}

bool Shell::open_camera() {
    if (!hal().camera_open()) return false;
    handoff_ = handoff_camera_ = true;
    external_esc_since_ = camera_quit_since_ = 0;
    handoff_since_ = lv_tick_get();
    power().set_handoff(true);
    screen_changed();
    return true;
}

// Start an app in its own process and hand it the screen, as for an M5Stack
// app. The app that opened it (or home) stays here, not drawing, and is
// what comes back.
bool Shell::open_solo(const std::string& id) {
    int pid = solo::spawn(id, app_arg_);
    if (pid <= 0) return false;   // runs here instead
    app_arg_.clear();
    // open_app() remembered the app under it to come back to: it's still
    // open here, so nothing to go back to.
    if (!back_.empty() && back_.back().first == app_id_) back_.pop_back();
    solo_pid_ = pid;
    solo_app_ = id;
    solo_stopping_ = false;
    crash::opened(app_id_);   // a crash of ours now is still ours, not the app's
    actions_menu_close();
    actions_sheet_close();
    number_hints_hide();
    handoff_ = handoff_external_ = true;
    external_esc_since_ = 0;
    handoff_since_ = lv_tick_get();
    power().set_handoff(true);
    screen_changed();
    return true;
}

void Shell::solo_ended(solo::End end, const std::string& what) {
    std::string id = solo_app_;
    solo_pid_ = -1;
    solo_app_.clear();
    solo_stopping_ = false;
    handoff_ = handoff_external_ = false;
    external_esc_since_ = 0;
    power().set_handoff(false);
    screen_changed();
    const AppInfo* a = app_find(id);
    std::string name = a ? a->name : id;
    if (end == solo::End::Crashed) {
        crash::log(id, "stopped unexpectedly in its own process (" + what + ")");
        toast(name + " stopped unexpectedly");
    } else if (end == solo::End::CouldNotOpen) {
        toast("Couldn't open " + name);
    }
    std::string next, arg;
    if (solo::take_request(&next, &arg)) open_app(next, arg);
    // Opened from home: home afresh (its search cleared, the app in Recent),
    // as after an M5Stack app. Opened from another app: that app, as it was.
    else if (app_id_ == "home") go_home();
}

bool Shell::open_external(const std::string& command) {
    if (!hal().external_open(command)) return false;
    handoff_ = handoff_external_ = true;
    external_esc_since_ = 0;
    handoff_since_ = lv_tick_get();
    power().set_handoff(true);
    screen_changed();
    return true;
}

void Shell::external_key(uint32_t key, bool pressed) {
    bool quit_key = key == LV_KEY_ESC || (key == '`' && platform_backtick_is_esc()) ||
                    (handoff_camera_ && key == '4');
    if (pressed && quit_key) {
        if (!external_esc_since_) external_esc_since_ = lv_tick_get() | 1;   // 0 means "not held"
    } else {
        external_esc_since_ = 0;
    }
}

void Shell::screen_changed() {
    lv_display_t* disp = lv_display_get_default();
    bool off = power().screen_off();
    bool idle = off || handoff_;   // nothing of ours on screen
    platform_set_low_power(idle);
    // LVGL counts these calls: two "off" need two "on". This runs again each
    // time the screen dims, goes off or wakes while an app has the screen, so
    // switch only on a change. Otherwise the count goes below zero and home
    // is never drawn again after the app (a black screen, keys still working),
    // or stays above zero and a toast is drawn over the app.
    auto set_drawing = [&](bool on) {
        if (on == drawing_) return;
        drawing_ = on;
        lv_display_enable_invalidation(disp, on);
    };
    if (!idle) {
        set_drawing(true);
        lv_timer_set_period(tick_timer_, 100);
    }
    if (!hal().has_backlight()) {
        // Draw what the backlight would do: dark when off, shaded when dim.
        if (off || power().dimmed()) {
            lv_obj_set_style_bg_opa(blank_, off ? LV_OPA_COVER : LV_OPA_50, 0);
            lv_obj_remove_flag(blank_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(blank_, LV_OBJ_FLAG_HIDDEN);
        }
    }
    if (idle) {
        // Draw the last frame (not over the console), then stop drawing.
        if (!handoff_) {
            // An app closed while the screen was off: nothing of ours was
            // drawn since it opened, so draw all of it over its last picture.
            if (!drawing_) {
                set_drawing(true);
                lv_obj_invalidate(screen_);
            }
            lv_refr_now(disp);
        }
        set_drawing(false);
        lv_timer_set_period(tick_timer_, 500);
    } else {
        update_statusbar();
        lv_obj_invalidate(screen_);
    }
}

// Service functions declared in app.h
void shell_toast(const std::string& msg) { Shell::get().toast(msg); }
void shell_open_app(const std::string& id) { Shell::get().open_app(id); }
void shell_open_app(const std::string& id, const std::string& arg) { Shell::get().open_app(id, arg); }
std::string shell_app_arg() { return Shell::get().take_app_arg(); }
void shell_go_home() { Shell::get().go_home(); }
void shell_add_focus(lv_obj_t* obj) { Shell::get().add_focus(obj); }
void shell_screen_changed() { Shell::get().screen_changed(); }
void shell_prepare_power_off() { Shell::get().prepare_power_off(); }
bool shell_open_terminal(const std::string& command) { return Shell::get().open_terminal(command); }
bool shell_open_camera() { return Shell::get().open_camera(); }
bool shell_open_external(const std::string& command) { return Shell::get().open_external(command); }
void shell_set_fn_layer(bool on) { Shell::get().set_fn_layer(on); }
void shell_set_actions(std::vector<Action> actions) { Shell::get().set_actions(std::move(actions)); }
void shell_confirm(const std::string& question, const std::string& detail, const std::string& yes,
                   std::function<void()> on_yes) {
    actions_confirm(question, detail, yes, std::move(on_yes));
}

}  // namespace zs
