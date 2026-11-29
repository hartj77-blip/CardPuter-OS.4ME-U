// The release notes ZeroShell shows once after an update (ui/whats_new.h):
// reading the whats-new file and picking what is new since the version a
// user last saw. No LVGL here, so shell/tests/whats_new_test.cpp can check it.
//
// The file (image/stage-zeroos/files/whats-new, installed as
// /usr/lib/zeroos/whats-new) is plain text, newest version first:
//
//   # a comment
//   0.9.9
//   - One short line a change, as a user would put it.
//   - Another.
//
//   0.9.8
//   - ...
//
// A line that is only a version ("0.9.9") starts that version's notes; the
// lines after it, up to the next version, are its notes ("- " is dropped).
#pragma once

#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace zs::whats_new {

struct Entry {
    std::string version;
    std::vector<std::string> lines;
};

// The numbers of "0.9.10" are 0, 9, 10. What comes after a '+' or '-'
// ("0.9.9+3.gabc1234", a build between releases) doesn't count.
inline std::vector<long> numbers(const std::string& v) {
    std::vector<long> out;
    size_t end = v.find_first_of("+-");
    std::string s = v.substr(0, end);
    size_t i = 0;
    while (i < s.size()) {
        size_t dot = s.find('.', i);
        if (dot == std::string::npos) dot = s.size();
        out.push_back(std::strtol(s.substr(i, dot - i).c_str(), nullptr, 10));
        i = dot + 1;
    }
    return out;
}

// <0, 0 or >0 as a is older than, the same as or newer than b.
inline int compare(const std::string& a, const std::string& b) {
    std::vector<long> x = numbers(a), y = numbers(b);
    for (size_t i = 0; i < x.size() || i < y.size(); ++i) {
        long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

// A line that is a version and nothing else: digits and dots, starting with a digit.
inline bool is_version(const std::string& s) {
    if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return false;
    for (char ch : s)
        if (!std::isdigit(static_cast<unsigned char>(ch)) && ch != '.') return false;
    return true;
}

inline std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

inline std::vector<Entry> parse(const std::string& text) {
    std::vector<Entry> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::string t = trim(line);
        if (t.empty() || t[0] == '#') continue;
        if (is_version(t)) {
            out.push_back({t, {}});
            continue;
        }
        if (out.empty()) continue;   // notes before any version: nobody's
        if (t.rfind("- ", 0) == 0) t = trim(t.substr(2));
        if (!t.empty()) out.back().lines.push_back(t);
    }
    return out;
}

// What to show someone who now has `installed` and last saw `seen`: the
// notes of every version after `seen` up to `installed`, newest first, at most
// `max` versions. With no `seen` (they had ZeroOS before this screen came),
// only `installed`'s own notes. Versions with no notes are left out.
inline std::vector<Entry> since(const std::vector<Entry>& all, const std::string& seen,
                                const std::string& installed, size_t max = 3) {
    std::vector<Entry> out;
    for (const Entry& e : all) {
        if (e.lines.empty() || compare(e.version, installed) > 0) continue;
        if (seen.empty() ? compare(e.version, installed) != 0 : compare(e.version, seen) <= 0) continue;
        out.push_back(e);
    }
    // The file is newest first, but a hand-edited one may not be.
    for (size_t i = 1; i < out.size(); ++i)
        for (size_t j = i; j > 0 && compare(out[j - 1].version, out[j].version) < 0; --j)
            std::swap(out[j - 1], out[j]);
    if (out.size() > max) out.resize(max);
    return out;
}

// The notes for `installed` (or the newest before it): what "what's new" in
// the home search shows when nothing is new since the last look.
inline std::vector<Entry> latest(const std::vector<Entry>& all, const std::string& installed) {
    const Entry* best = nullptr;
    for (const Entry& e : all) {
        if (e.lines.empty() || compare(e.version, installed) > 0) continue;
        if (!best || compare(e.version, best->version) > 0) best = &e;
    }
    if (best) return {*best};
    return {};
}

}  // namespace zs::whats_new
