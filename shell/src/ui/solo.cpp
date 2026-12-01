#include "ui/solo.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <vector>

#if ZS_BACKEND_DEVICE
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace zs::solo {
namespace {

bool g_enabled = false;

// What runs in its own process when /etc/zeroos/own-process is missing: the
// browser, the emulators (their cores are native code from elsewhere), the
// AI chat, and every app from a source other than this project's. Not
// Media, Jellyfin or Maps: their music and GPS track carry on after you
// leave them, in the home screen's process.
const char* const kDefault[] = {"ai", "browser", "games", "other-sources"};

std::string list_file() {
    const char* f = std::getenv("ZS_OWN_PROCESS_FILE");   // tests only
    return f ? f : "/etc/zeroos/own-process";
}

std::vector<std::string> list() {
    std::vector<std::string> out;
    std::ifstream in(list_file());
    if (!in) {
        for (const char* d : kDefault) out.push_back(d);
        return out;
    }
    std::string line;
    while (std::getline(in, line)) {
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string w;
        while (words >> w) out.push_back(w);
    }
    return out;
}

// The source the Apps catalog names for this app, or "" if none does (an
// app that came with ZeroOS, or one installed by hand).
std::string source_of(const std::string& id) {
    const char* c = std::getenv("ZS_APPS_CATALOG");   // tests only
    std::ifstream in(c ? c : "/var/lib/zeroos/apps/catalog");
    std::string line, cur, src;
    while (std::getline(in, line)) {
        if (line.empty()) {
            if (cur == id) return src;
            cur.clear();
            src.clear();
        } else if (line.rfind("app=", 0) == 0) {
            cur = line.substr(4);
        } else if (line.rfind("source=", 0) == 0) {
            src = line.substr(7);
        }
    }
    return cur == id ? src : "";
}

bool ours(std::string source) {
    for (auto& ch : source) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    return source.empty() || source == "hartj77-blip/cardputer-apps.4me-u" || source == "hartj77-blip/cardputer-os.4me-u";
}

std::string request_file() {
    const char* run = std::getenv("XDG_RUNTIME_DIR");
    return std::string(run && *run ? run : "/tmp") + "/zeroshell-solo-open";
}

}  // namespace

void set_enabled(bool on) {
    const char* off = std::getenv("ZS_OWN_PROCESS");
    g_enabled = on && !(off && std::strcmp(off, "0") == 0);
}
bool enabled() { return g_enabled; }

bool wanted(const std::string& id) {
    if (id.empty()) return false;
    bool others = false;
    for (auto& w : list()) {
        if (w == id) return true;
        if (w == "other-sources") others = true;
    }
    return others && !ours(source_of(id));
}

#if ZS_BACKEND_DEVICE

int spawn(const std::string& id, const std::string& arg) {
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return -1;
    exe[n] = '\0';
    // Everything is built before fork: only async-signal-safe calls after it.
    std::vector<std::string> args = {exe, "--solo", id};
    if (!arg.empty()) {
        args.push_back("--solo-arg");
        args.push_back(arg);
    }
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    std::vector<std::string> env_s;
    // Tests only: their keyboard is a FIFO, which only one reader would get
    // each key from (on the device every reader gets every key).
    const char* kb = std::getenv("ZS_SOLO_KEYBOARD");
    for (char** e = environ; e && *e; ++e) {
        if (std::strncmp(*e, "ZS_SOLO=", 8) == 0) continue;
        if (kb && std::strncmp(*e, "ZS_KEYBOARD=", 12) == 0) continue;
        env_s.push_back(*e);
    }
    env_s.push_back("ZS_SOLO=1");
    if (kb) env_s.push_back(std::string("ZS_KEYBOARD=") + kb);
    std::vector<char*> envp;
    for (auto& v : env_s) envp.push_back(const_cast<char*>(v.c_str()));
    envp.push_back(nullptr);
    unlink(request_file().c_str());

    pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        // The sandbox: nothing in here can gain privileges (sudo, setuid).
        // polkit sees this too, and refuses what changes the system.
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
        // Ours are -5 and -500 (zeroshell.service): the app gets the usual,
        // so earlyoom and the kernel pick it before the home screen.
        setpriority(PRIO_PROCESS, 0, 0);
        int oom = open("/proc/self/oom_score_adj", O_WRONLY);
        if (oom >= 0) {
            (void)!write(oom, "0", 1);
            close(oom);
        }
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) dup2(devnull, 0);   // output stays: it lands in our journal
        for (int fd = 3; fd < 1024; ++fd) close(fd);   // not our screen, keyboard or sockets
        execve(argv[0], argv.data(), envp.data());
        _exit(127);
    }
    if (pid > 0) std::fprintf(stderr, "zeroshell: %s runs in its own process (%d)\n", id.c_str(), int(pid));
    return pid > 0 ? int(pid) : -1;
}

End poll(int pid, std::string* what) {
    if (pid <= 0) return End::Clean;
    int st = 0;
    pid_t r = waitpid(pid, &st, WNOHANG);
    if (r == 0) return End::Running;
    if (WIFEXITED(st)) {
        int code = WEXITSTATUS(st);
        if (code == 0) return End::Clean;
        if (code == kCouldNotOpen) return End::CouldNotOpen;
        if (what) *what = "exit code " + std::to_string(code);
        return End::Crashed;
    }
    if (WIFSIGNALED(st)) {
        int sig = WTERMSIG(st);
        if (what) *what = "signal " + std::to_string(sig) + ", " + strsignal(sig);
        return End::Crashed;
    }
    return End::Running;
}

void stop(int pid) {
    if (pid <= 0) return;
    kill(-pid, SIGTERM);
    for (int i = 0; i < 20; ++i) {   // ~1 s for it to save and close
        if (waitpid(pid, nullptr, WNOHANG) != 0) return;
        usleep(50 * 1000);
    }
    kill(-pid, SIGKILL);
    waitpid(pid, nullptr, 0);
}

#else   // the simulator and the browser build: every app in one process

int spawn(const std::string&, const std::string&) { return -1; }
End poll(int, std::string*) { return End::Clean; }
void stop(int) {}

#endif

void request_open(const std::string& id, const std::string& arg) {
    std::ofstream out(request_file(), std::ios::trunc);
    out << id << '\n' << arg << '\n';
}

bool take_request(std::string* id, std::string* arg) {
    std::string f = request_file();
    std::ifstream in(f);
    if (!in) return false;
    std::getline(in, *id);
    std::getline(in, *arg);
    in.close();
    std::remove(f.c_str());
    return !id->empty();
}

}  // namespace zs::solo
