// Feeds the key translator the events M5's keyboard driver sends and checks
// what ZeroShell would type. Build and run: shell/tests/run.sh
#include <cstdio>
#include <string>
#include <vector>

#include "platform/keys.h"

using namespace zs;

namespace {
int g_failed = 0;

struct Ev { uint16_t code; int value; };

// Everything typed (key presses only), as text; navigation keys as <n>.
std::string typed(KeyTranslator& t, const std::vector<Ev>& evs) {
    std::string out;
    for (const Ev& e : evs) t.feed(e.code, e.value);
    KeyEvent k;
    bool down = false;
    while (t.next(k)) {
        if (k.pressed && down) { out += "<two keys down>"; }
        down = k.pressed;
        if (!k.pressed) continue;
        if (k.key >= 32 && k.key < 127) out += char(k.key);
        else out += "<" + std::to_string(k.key) + ">";
    }
    return out;
}

void check(const char* what, const std::string& got, const std::string& want) {
    if (got == want) return;
    std::printf("FAIL %s: got \"%s\", want \"%s\"\n", what, got.c_str(), want.c_str());
    ++g_failed;
}

std::vector<Ev> taps(const std::vector<uint16_t>& codes) {
    std::vector<Ev> v;
    for (uint16_t c : codes) { v.push_back({c, 1}); v.push_back({c, 0}); }
    return v;
}
}  // namespace

int main() {
    const uint16_t SHIFT = 42, CTRL = 29, SYM = 0x17f, FN = 0x185;
    {
        KeyTranslator t;
        check("letters", typed(t, taps({35, 18, 38, 38, 24})), "hello");
        check("every letter", typed(t, taps({16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 30, 31, 32, 33, 34,
                                             35, 36, 37, 38, 44, 45, 46, 47, 48, 49, 50})),
              "qwertyuiopasdfghjklzxcvbnm");
        check("digits and space", typed(t, taps({2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 57})), "1234567890 ");
        check("enter esc tab backspace", typed(t, taps({28, 1, 15, 14})), "<10><27><9><8>");
    }
    {
        // Shift: the driver sends KEY_LEFTSHIFT down, the letter, then up.
        KeyTranslator t;
        check("shift", typed(t, {{SHIFT, 1}, {35, 1}, {35, 0}, {SHIFT, 0}, {23, 1}, {23, 0}}), "Hi");
        check("shift digit", typed(t, {{SHIFT, 1}, {2, 1}, {2, 0}, {SHIFT, 0}}), "!");
    }
    {
        // Sym layer: the driver sends KEY_CD for Sym, then stand-in codes.
        KeyTranslator t;
        check("sym digits row", typed(t, {{SYM, 1}, {26, 1}, {26, 0}, {27, 1}, {27, 0}, {39, 1}, {39, 0},
                                          {40, 1}, {40, 0}, {41, 1}, {41, 0}, {43, 1}, {43, 0}, {51, 1}, {51, 0},
                                          {52, 1}, {52, 0}, {53, 1}, {53, 0}, {94, 1}, {94, 0}, {SYM, 0}}),
              "!@#$%^&*()");
        check("sym q row", typed(t, taps({55, 69, 70, 71, 72, 73, 74, 75, 76, 77})), "~`_-+=[]{}");
        check("sym a row", typed(t, taps({79, 80, 81, 82, 83, 85, 86, 89})), ";:'\"<>\\|");
        check("sym z row", typed(t, taps({90, 91, 92, 93})), ",./?");
    }
    {
        // Fn layer: arrows on F Z X C, Delete on Backspace, Home and End.
        KeyTranslator t;
        check("fn arrows", typed(t, {{FN, 1}, {103, 1}, {103, 0}, {105, 1}, {105, 0}, {108, 1}, {108, 0},
                                     {106, 1}, {106, 0}, {111, 1}, {111, 0}, {102, 1}, {102, 0}, {107, 1},
                                     {107, 0}, {FN, 0}}),
              "<17><20><18><19><127><2><3>");
        auto k = [](uint32_t key) { return "<" + std::to_string(key) + ">"; };
        check("fn media volume brightness", typed(t, taps({164, 165, 163, 113, 114, 115, 224, 225})),
              k(kKeyPlayPause) + k(kKeyPrevTrack) + k(kKeyNextTrack) + k(kKeyMute) + k(kKeyVolumeDown) +
                  k(kKeyVolumeUp) + k(kKeyBrightnessDown) + k(kKeyBrightnessUp));
        check("fn page and F keys", typed(t, taps({104, 109, 59, 68, 87, 88})),
              k(kKeyPageUp) + k(kKeyPageDown) + k(kKeyF1) + k(kKeyF1 + 9) + k(kKeyF1 + 10) + k(kKeyF1 + 11));
        // HELP, PRSC and INS on the stickers: Fn + H, J and B. A USB
        // keyboard's PrintScreen sends SysRq too, or KEY_PRINT.
        check("fn help prsc ins", typed(t, taps({138, 99, 110, 210})),
              k(kKeyHelp) + k(kKeyPrintScreen) + k(kKeyInsert) + k(kKeyPrintScreen));
    }
    {
        // The Fn layer without Fn held (home screen): each letter gives what
        // M5's keymap2 puts on it, the same codes as Fn + that letter.
        KeyTranslator t;
        const char* letters = "qweuiopasdfhjklzxcbnm";
        const uint16_t fn_codes[] = {164, 165, 163, 224, 225, 87, 88, 113, 114, 115,
                                     103, 138, 99, 102, 104, 105, 108, 106, 110, 107, 109};
        for (int i = 0; letters[i]; ++i) {
            std::string want = typed(t, taps({fn_codes[i]}));
            std::string got = "<" + std::to_string(fn_layer_key(uint32_t(letters[i]))) + ">";
            std::string what = std::string("fn layer ") + letters[i];
            check(what.c_str(), got, want);
        }
        for (char ch : std::string("rtygv1 A")) check("not on the fn layer", std::to_string(fn_layer_key(uint32_t(ch))), "0");
    }
    {
        // Fast typing: the next key goes down before the last one is up.
        KeyTranslator t;
        check("rollover", typed(t, {{30, 1}, {31, 1}, {30, 0}, {32, 1}, {31, 0}, {32, 0}}), "asd");
        // Kernel repeat events are ignored.
        check("repeat", typed(t, {{30, 1}, {30, 2}, {30, 2}, {30, 0}}), "a");
        // Ctrl + a letter or Space is a command key, never text (docs/UX.md).
        auto k = [](uint32_t key) { return "<" + std::to_string(key) + ">"; };
        check("ctrl letter", typed(t, {{CTRL, 1}, {46, 1}, {46, 0}, {CTRL, 0}, {46, 1}, {46, 0}}),
              k(ctrl_key('c')) + "c");
        check("ctrl space", typed(t, {{CTRL, 1}, {57, 1}, {57, 0}, {CTRL, 0}}), k(ctrl_key(' ')));
        check("ctrl digit", typed(t, {{CTRL, 1}, {2, 1}, {2, 0}, {CTRL, 0}}), "");
        // M5's driver sends Ctrl as a plain key, so tapping it makes it
        // sticky here: the next key only, and a second tap cancels it.
        check("ctrl tapped then space", typed(t, {{CTRL, 1}, {CTRL, 0}, {57, 1}, {57, 0}, {30, 1}, {30, 0}}),
              k(ctrl_key(' ')) + "a");
        check("ctrl tapped twice", typed(t, {{CTRL, 1}, {CTRL, 0}, {CTRL, 1}, {CTRL, 0}, {30, 1}, {30, 0}}), "a");
        t.feed(CTRL, 1);
        t.feed(CTRL, 0);
        check("ctrl pending after a tap", std::to_string(t.ctrl_pending()), "1");
        check("tapped ctrl then esc", typed(t, taps({1, 30})), "<27>a");
        check("ctrl held is not left pending", typed(t, {{CTRL, 1}, {46, 1}, {46, 0}, {CTRL, 0}}) + std::to_string(t.ctrl_pending()),
              k(ctrl_key('c')) + "0");
    }
    {
        // Alt + Tab (ui/switcher.h): held Alt, Tab as often as wanted, then
        // Alt let go sends kKeyAltUp once.
        const uint16_t ALT = 56, TAB = 15;
        KeyTranslator t;
        auto k = [](uint32_t key) { return "<" + std::to_string(key) + ">"; };
        std::string tab = k(kKeyAltTab), back = k(kKeyAltShiftTab), up = k(kKeyAltUp);
        check("alt tab", typed(t, {{ALT, 1}, {TAB, 1}, {TAB, 0}, {ALT, 0}}), tab + up);
        check("alt tab tab", typed(t, {{ALT, 1}, {TAB, 1}, {TAB, 0}, {TAB, 1}, {TAB, 0}, {ALT, 0}}),
              tab + tab + up);
        check("alt shift tab", typed(t, {{ALT, 1}, {SHIFT, 1}, {TAB, 1}, {TAB, 0}, {SHIFT, 0}, {ALT, 0}}),
              back + up);
        check("alt let go before tab", typed(t, {{ALT, 1}, {TAB, 1}, {ALT, 0}, {TAB, 0}}), tab + up);
        check("alt alone", typed(t, {{ALT, 1}, {30, 1}, {30, 0}, {ALT, 0}, {30, 1}, {30, 0}}), "a");
        check("plain tab after", typed(t, taps({TAB})), "<9>");
        // Tapped Alt, then Tab: the switcher opens and stays (no Alt let go).
        check("alt tapped then tab", typed(t, {{ALT, 1}, {ALT, 0}, {TAB, 1}, {TAB, 0}, {TAB, 1}, {TAB, 0}}),
              tab + "<9>");
        t.feed(ALT, 1);
        t.feed(ALT, 0);
        check("alt pending after a tap", std::to_string(t.alt_pending()), "1");
        check("tapped alt then a letter", typed(t, taps({30})), "a");
        check("alt not pending after it", std::to_string(t.alt_pending()), "0");
        check("alt tapped twice", typed(t, {{ALT, 1}, {ALT, 0}, {ALT, 1}, {ALT, 0}, {TAB, 1}, {TAB, 0}}), "<9>");
    }
    {
        // A held key is released once, and only by its own release.
        KeyTranslator t;
        t.feed(30, 1);
        KeyEvent k;
        bool ok = t.next(k) && k.pressed && k.key == 'a' && !t.pending();
        t.feed(31, 0);
        ok = ok && !t.pending();
        t.feed(30, 0);
        ok = ok && t.next(k) && !k.pressed && k.key == 'a' && !t.pending();
        t.feed(30, 1);
        t.next(k);
        t.reset();
        ok = ok && t.next(k) && !k.pressed && !t.pending();
        if (!ok) { std::printf("FAIL press/release order\n"); ++g_failed; }
    }
    {
        KeyTranslator t(KeyLayout::Us);
        check("usb keyboard", typed(t, taps({26, 27, 39, 40, 41, 43, 51, 52, 53, 12, 13})), "[];'`\\,./-=");
        check("usb keyboard shift", typed(t, {{SHIFT, 1}, {26, 1}, {26, 0}, {53, 1}, {53, 0}, {SHIFT, 0}}), "{?");
    }
    if (g_failed) return 1;
    std::printf("keys_test: all passed\n");
    return 0;
}
