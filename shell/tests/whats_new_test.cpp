// Checks how the release notes are read and what is new since a version
// (ui/whats_new_notes.h), and that the shipped whats-new file reads cleanly.
// Build and run: shell/tests/run.sh
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "ui/whats_new_notes.h"

using namespace zs::whats_new;

namespace {
int g_failed = 0;

void check(bool ok, const char* what) {
    if (ok) return;
    std::printf("FAIL %s\n", what);
    ++g_failed;
}

const char* kText =
    "# What's new\n"
    "\n"
    "0.9.10\n"
    "- Ten.\n"
    "0.9.9\n"
    "- Nine, one.\n"
    "  - Nine, two.  \n"
    "\n"
    "0.9.8\n"
    "0.9.7\n"
    "Seven, without a dash.\n";
}  // namespace

int main(int argc, char** argv) {
    check(compare("0.9.10", "0.9.9") > 0, "0.9.10 is newer than 0.9.9");
    check(compare("0.9.9", "0.9.9+3.gabc1234") == 0, "a build after a tag counts as the tag");
    check(compare("1.0", "0.9.99") > 0, "1.0 is newer than 0.9.99");
    check(compare("0.9", "0.9.0") == 0, "0.9 is 0.9.0");
    check(is_version("0.9.9") && !is_version("Nine") && !is_version("0.9.9 x") && !is_version(""), "is_version");

    std::vector<Entry> all = parse(kText);
    check(all.size() == 4, "four versions");
    check(all.size() == 4 && all[1].lines.size() == 2 && all[1].lines[1] == "Nine, two.", "dash and spaces dropped");
    check(all.size() == 4 && all[2].lines.empty(), "a version with no notes");
    check(all.size() == 4 && all[3].lines.size() == 1 && all[3].lines[0] == "Seven, without a dash.", "a line without a dash");

    std::vector<Entry> s = since(all, "0.9.7", "0.9.10");
    check(s.size() == 2 && s[0].version == "0.9.10" && s[1].version == "0.9.9", "since 0.9.7: 0.9.10 and 0.9.9, not the empty 0.9.8");
    s = since(all, "0.9.9", "0.9.9+2.gabc");
    check(s.empty(), "nothing new between a tag and a build after it");
    s = since(all, "", "0.9.9");
    check(s.size() == 1 && s[0].version == "0.9.9", "no earlier look: only this version");
    s = since(all, "", "0.9.8");
    check(s.empty(), "no earlier look and no notes for this version: nothing");
    s = since(all, "0.9.6", "0.9.9");
    check(s.size() == 2 && s[0].version == "0.9.9" && s[1].version == "0.9.7", "nothing newer than installed");
    s = since(all, "0.1.0", "0.9.10", 1);
    check(s.size() == 1 && s[0].version == "0.9.10", "at most max versions, the newest");
    s = since(parse("0.9.1\n- a\n0.9.3\n- c\n0.9.2\n- b\n"), "0.9.0", "0.9.3");
    check(s.size() == 3 && s[0].version == "0.9.3" && s[2].version == "0.9.1", "sorted newest first");

    s = latest(all, "0.9.8");
    check(s.size() == 1 && s[0].version == "0.9.7", "latest with notes at or before installed");
    check(latest(all, "0.1.0").empty(), "nothing at or before");

    // The file that ships: every version has notes, newest first, short lines.
    if (argc > 1) {
        std::ifstream f(argv[1]);
        std::stringstream ss;
        ss << f.rdbuf();
        std::vector<Entry> shipped = parse(ss.str());
        check(!shipped.empty(), "the shipped whats-new has versions");
        for (size_t i = 0; i < shipped.size(); ++i) {
            const Entry& e = shipped[i];
            if (e.lines.empty()) std::printf("FAIL %s has no notes\n", e.version.c_str()), ++g_failed;
            if (i > 0 && compare(shipped[i - 1].version, e.version) <= 0)
                std::printf("FAIL %s is not newest first\n", e.version.c_str()), ++g_failed;
            for (const std::string& l : e.lines)
                if (l.size() > 90) std::printf("FAIL %s: line over 90 characters: %s\n", e.version.c_str(), l.c_str()), ++g_failed;
            if (e.lines.size() > 8) std::printf("FAIL %s: over 8 lines; keep it brief\n", e.version.c_str()), ++g_failed;
        }
    }

    if (g_failed) {
        std::printf("whats_new_test: %d failed\n", g_failed);
        return 1;
    }
    std::printf("whats_new_test: ok\n");
    return 0;
}
