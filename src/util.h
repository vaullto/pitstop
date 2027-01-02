// Small, dependency-free helpers: files, processes, hashing, JSON, strings.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#undef min      // names that Windows takes for itself
#undef max
#undef near
#undef far
constexpr bool kWindows = true;
constexpr char kPathSep = ';';
#else
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>
constexpr bool kWindows = false;
constexpr char kPathSep = ':';
#endif

namespace fs = std::filesystem;
using std::string;
using std::string_view;
using std::vector;

inline string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return string(std::istreambuf_iterator<char>(f), {});
}
inline void write_file(const fs::path& p, string_view s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream(p, std::ios::binary).write(s.data(), (std::streamsize)s.size());
}
inline vector<string> split(string_view s, char c) {
    vector<string> v;
    for (size_t i = 0;;) {
        size_t j = s.find(c, i);
        v.emplace_back(s.substr(i, j == s.npos ? s.npos : j - i));
        if (j == s.npos) return v;
        i = j + 1;
    }
}
inline string trim(string_view s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == s.npos ? "" : string(s.substr(a, b - a + 1));
}
inline bool has(string_view s, string_view w) { return s.find(w) != s.npos; }
inline string lower(string s) { for (char& c : s) c = (char)tolower((unsigned char)c); return s; }
inline string slashes(string s) { std::replace(s.begin(), s.end(), '\\', '/'); return s; }
inline string clip(string s, size_t n) { if (s.size() <= n) return s; while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--; return s.substr(0, n) + "..."; }      // never in the middle of a letter

// '*' matches anything, slashes included.
inline bool glob(string_view p, string_view s) {
    size_t i = 0, j = 0, star = p.npos, mark = 0;
    while (j < s.size()) {
        if (i < p.size() && p[i] == '*') { star = i++; mark = j; }
        else if (i < p.size() && (p[i] == s[j] || p[i] == '?')) { i++; j++; }
        else if (star != p.npos) { i = star + 1; j = ++mark; }
        else return false;
    }
    while (i < p.size() && p[i] == '*') i++;
    return i == p.size();
}

inline string quote(const string& s) {
    if (s.find_first_of(" \t;&()$'*<>|") == s.npos && !s.empty()) return s;
    if (kWindows && !s.empty() && s.back() == '\\') return "\"" + s + "\\\"";      // a lone \ would hide the closing quote
    return kWindows ? "\"" + s + "\"" : "'" + [&] { string o; for (char c : s) o += c == '\'' ? string("'\\''") : string(1, c); return o; }() + "'";
}
inline double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// A command of the shell, running. It ends when the command ends, even if something it started lives on and holds
// its output open, as the build servers of .NET do. Past its time limit it is stopped with all it started.
struct Result { int code = 127; string out; bool late = false; double secs = 0; };
class Process {
#ifdef _WIN32
    HANDLE pipe = nullptr, proc = nullptr, job = nullptr;
#else
    int pipe = -1; pid_t pid = -1; int status = 0;
#endif
    bool started = false; double begun = now();
public:
    string out;
    Process(const string& cmd, const fs::path& dir, bool own_group) {
        fflush(stdout); static std::mutex one;
#ifdef _WIN32
        // While the writing end can be inherited no other process may start, or it would keep the pipe open.
        std::lock_guard lock(one); SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE}; HANDLE w = nullptr; if (!CreatePipe(&pipe, &w, &sa, 0)) return; SetHandleInformation(pipe, HANDLE_FLAG_INHERIT, 0);
        HANDLE nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOA si{}; si.cb = sizeof si; si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = nul; si.hStdOutput = si.hStdError = w; PROCESS_INFORMATION pi{};
        const char* shell = getenv("ComSpec"); string line = string(shell ? shell : "cmd.exe") + " /d /s /c \"" + cmd + "\"", at = dir.string();
        started = CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED | (GetConsoleWindow() ? 0 : CREATE_NO_WINDOW), nullptr, at.empty() ? nullptr : at.c_str(), &si, &pi) != 0;
        CloseHandle(w); if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul); if (!started) return; proc = pi.hProcess;
        if (own_group) if (job = CreateJobObjectA(nullptr, nullptr); job) { JOBOBJECT_EXTENDED_LIMIT_INFORMATION l{}; l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE; SetInformationJobObject(job, JobObjectExtendedLimitInformation, &l, sizeof l); AssignProcessToJobObject(job, proc); }
        ResumeThread(pi.hThread); CloseHandle(pi.hThread);
#else
        std::lock_guard lock(one); int p[2]; if (::pipe(p)) return; fcntl(p[0], F_SETFD, FD_CLOEXEC); fcntl(p[1], F_SETFD, FD_CLOEXEC); string at = dir.string(); pid = fork();
        if (pid == 0) { if (own_group) setpgid(0, 0); dup2(p[1], 1); dup2(p[1], 2); int nul = ::open("/dev/null", O_RDONLY); if (nul >= 0) dup2(nul, 0); if (!at.empty() && chdir(at.c_str())) _exit(126); execl("/bin/sh", "sh", "-c", cmd.c_str(), (char*)nullptr); _exit(127); }
        ::close(p[1]); pipe = p[0]; started = pid > 0; if (started) fcntl(pipe, F_SETFL, O_NONBLOCK); if (started && own_group) setpgid(pid, pid);
#endif
    }
    Process(const Process&) = delete; Process& operator=(const Process&) = delete;
    ~Process() {
#ifdef _WIN32
        for (HANDLE h : {pipe, proc, job}) if (h) CloseHandle(h);
#else
        if (pipe >= 0) ::close(pipe);
#endif
    }
    bool ok() const { return started; }
    // Takes what was printed so far. false: nothing came.
    bool read() {
        char b[65536]; bool got = false;
#ifdef _WIN32
        for (DWORD n = 0; PeekNamedPipe(pipe, nullptr, 0, nullptr, &n, nullptr) && n && ReadFile(pipe, b, sizeof b, &n, nullptr) && n;) { out.append(b, n); got = true; }
#else
        for (ssize_t n; (n = ::read(pipe, b, sizeof b)) > 0;) { out.append(b, (size_t)n); got = true; }
#endif
        return got;
    }
    // Waits a moment for output or for the end. true: the command has ended.
    bool ended(int ms) {
#ifdef _WIN32
        return WaitForSingleObject(proc, (DWORD)ms) == WAIT_OBJECT_0;
#else
        if (pid < 0) return true; if (waitpid(pid, &status, WNOHANG) == pid) { pid = -1; return true; }
        pollfd f{pipe, POLLIN, 0}; poll(&f, 1, ms); if (f.revents & POLLHUP && !(f.revents & POLLIN)) std::this_thread::sleep_for(std::chrono::milliseconds(std::min(ms, 2)));
        if (waitpid(pid, &status, WNOHANG) == pid) { pid = -1; return true; } return false;
#endif
    }
    int code() const {
#ifdef _WIN32
        DWORD c = 1; GetExitCodeProcess(proc, &c); return (int)c;
#else
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
#endif
    }
    void stop() {
#ifdef _WIN32
        if (job) TerminateJobObject(job, 1); else TerminateProcess(proc, 1); WaitForSingleObject(proc, 5000);
#else
        if (pid > 0) { kill(-pid, SIGKILL); kill(pid, SIGKILL); waitpid(pid, &status, 0); pid = -1; }
#endif
    }
    // Asks it to end, as Ctrl+C does: a build tool then throws away what is half written.
    void interrupt() {
#ifdef _WIN32
        stop();
#else
        if (pid > 0) kill(-pid, SIGINT);
#endif
    }
    double age() const { return now() - begun; }
    string text() const {      // without colours and carriage returns
        string clean; clean.reserve(out.size());
        for (size_t i = 0; i < out.size(); i++) {
            if (out[i] == '\x1b' && i + 1 < out.size() && out[i + 1] == '[') { i += 2; while (i < out.size() && !isalpha((unsigned char)out[i])) i++; }
            else if (out[i] != '\r') clean += out[i];
        }
        return clean;
    }
};
// enough: asked while it runs; true ends it as Ctrl+C does.  patience: how long it may take for that before it is stopped.
inline Result run(const string& cmd, const fs::path& dir = {}, double limit = 0, const std::function<bool()>& enough = {}, double patience = 1e9) {
    Process p(cmd, dir, limit > 0 || enough); bool asked = false; double since = 0; if (!p.ok()) return {127, "cannot start: " + cmd}; Result r;
    for (int ms = 1;; ms = std::min(ms * 2, 50)) { if (p.read()) ms = 1; if (p.ended(ms)) break; if (limit > 0 && p.age() > limit) { p.read(); p.stop(); r.late = true; break; } if (!asked && enough && enough()) { asked = true; since = p.age(); p.interrupt(); } if (asked && p.age() - since > patience) { p.read(); p.stop(); break; } }
    for (int k = 0; k < 20 && p.read(); k++) {}      // the last words
    r.code = r.late ? 124 : p.code(); r.out = p.text(); r.secs = p.age(); return r;
}
// A program that goes on by itself after this one has ended.
inline void start_alone(const string& exe, const string& arg, const fs::path& dir) {
#ifdef _WIN32
    string line = quote(exe) + " " + arg, at = dir.string(); STARTUPINFOA si{}; si.cb = sizeof si; PROCESS_INFORMATION pi{};
    for (DWORD more : {(DWORD)CREATE_BREAKAWAY_FROM_JOB, (DWORD)0}) if (string l = line; CreateProcessA(nullptr, l.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP | BELOW_NORMAL_PRIORITY_CLASS | more, nullptr, at.c_str(), &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return; }
#else
    fflush(stdout); pid_t p = fork(); if (p > 0) { int s; waitpid(p, &s, 0); return; } if (p < 0) return; string at = dir.string();
    if (setsid() < 0 || fork() != 0) _exit(0); int nul = ::open("/dev/null", O_RDWR); if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); } for (int f = 3; f < 256; f++) ::close(f);
    if (nice(10) == -1) {} if (chdir(at.c_str())) _exit(1); execlp(exe.c_str(), exe.c_str(), arg.c_str(), (char*)nullptr); _exit(127);
#endif
}
// Two agents in one project take turns, because two builds in one folder would damage each other.
struct Lock {
    int fd = -1; bool held = false;
    bool take(const fs::path& p) {
#ifdef _WIN32
        return _wsopen_s(&fd, p.c_str(), _O_CREAT | _O_RDWR | _O_NOINHERIT, _SH_DENYRW, _S_IREAD | _S_IWRITE) == 0;
#else
        if (fd < 0) fd = ::open(p.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        return fd < 0 || flock(fd, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    explicit Lock(const fs::path& p, bool quiet = false, bool wait = true) {
        if (take(p)) { held = true; return; } if (!wait) return; held = true;
        if (!quiet) printf("pitstop: waiting for another pitstop in this project\n"); fflush(stdout);
        for (int i = 0; i < 18000 && !take(p); i++) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    ~Lock() {
#ifdef _WIN32
        if (fd >= 0) _close(fd);
#else
        if (fd >= 0) close(fd);
#endif
    }
};
inline string user_folder() { const char* h = getenv(kWindows ? "USERPROFILE" : "HOME"); return h ? h : ""; }
inline string find_program(const string& name) {
    const char* path = getenv("PATH"); std::error_code ec;
    for (auto& d : split(path ? path : "", kPathSep)) {
        if (d.empty()) continue;
        fs::path p = fs::path(d) / (kWindows ? name + ".exe" : name);
        if (fs::is_regular_file(p, ec)) return p.string();
    }
    return "";
}

// MurmurHash3 x64 128: this is a fingerprint, not a security boundary.
struct Hash {
    uint64_t a = 0, b = 0;
    bool operator==(const Hash&) const = default;
    string str() const { char s[33]; snprintf(s, 33, "%016llx%016llx", (unsigned long long)a, (unsigned long long)b); return s; }
};
inline Hash hash_bytes(string_view d, uint64_t seed = 0) {
    auto rot = [](uint64_t x, int r) { return x << r | x >> (64 - r); };
    auto fin = [](uint64_t k) { k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; return k ^ k >> 33; };
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    uint64_t h1 = seed, h2 = seed; size_t n = d.size() / 16;
    for (size_t i = 0; i < n; i++) {
        uint64_t k1, k2; memcpy(&k1, d.data() + i * 16, 8); memcpy(&k2, d.data() + i * 16 + 8, 8);
        h1 ^= rot(k1 * c1, 31) * c2; h1 = (rot(h1, 27) + h2) * 5 + 0x52dce729;
        h2 ^= rot(k2 * c2, 33) * c1; h2 = (rot(h2, 31) + h1) * 5 + 0x38495ab5;
    }
    uint64_t t[2] = {}; memcpy(t, d.data() + n * 16, d.size() - n * 16);
    h2 ^= rot(t[1] * c2, 33) * c1; h1 ^= rot(t[0] * c1, 31) * c2;
    h1 ^= d.size(); h2 ^= d.size(); h1 += h2; h2 += h1; h1 = fin(h1); h2 = fin(h2); h1 += h2; h2 += h1;
    return {h1, h2};
}

struct Json {
    enum { Null, Bool, Num, Str, Arr, Obj } type = Null;
    string text; vector<Json> items; vector<std::pair<string, Json>> fields;
    Json() {}       // written out: Clang would otherwise look inside a Json before it is complete
    Json(const Json&) = default; Json(Json&&) = default; Json& operator=(const Json&) = default; Json& operator=(Json&&) = default; ~Json() {}
    const Json& operator[](string_view k) const { static const Json none; for (auto& f : fields) if (f.first == k) return f.second; return none; }
    string dump() const {
        string s = std::to_string((int)type) + text;
        for (auto& i : items) s += "[" + i.dump();
        for (auto& f : fields) s += "{" + f.first + ":" + f.second.dump();
        return s + "]";
    }
    static Json parse(string_view s) { size_t i = 0; return value(s, i); }
private:
    static void ws(string_view s, size_t& i) { while (i < s.size() && isspace((unsigned char)s[i])) i++; }
    static string str(string_view s, size_t& i) {
        string o;
        for (i++; i < s.size() && s[i] != '"'; i++) {
            if (s[i] != '\\') { o += s[i]; continue; }
            switch (char c = s[++i]) {
                case 'n': o += '\n'; break; case 't': o += '\t'; break; case 'r': o += '\r'; break; case 'b': o += '\b'; break; case 'f': o += '\f'; break;
                case 'u': { unsigned u = (unsigned)strtoul(string(s.substr(i + 1, 4)).c_str(), nullptr, 16); i += 4;
                    if (u >= 0xd800 && u < 0xdc00 && s.substr(i + 1, 2) == "\\u") { u = 0x10000 + ((u - 0xd800) << 10) + ((unsigned)strtoul(string(s.substr(i + 3, 4)).c_str(), nullptr, 16) - 0xdc00); i += 6; }
                    if (u < 0x80) o += (char)u; else if (u < 0x800) { o += (char)(0xc0 | u >> 6); o += (char)(0x80 | (u & 63)); }
                    else if (u > 0xffff) { o += (char)(0xf0 | u >> 18); o += (char)(0x80 | (u >> 12 & 63)); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
                    else { o += (char)(0xe0 | u >> 12); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); } break; }
                default: o += c;
            }
        }
        i++; return o;
    }
    static Json value(string_view s, size_t& i) {
        Json j; ws(s, i); if (i >= s.size()) return j;
        if (s[i] == '{') {
            j.type = Obj; i++;
            for (ws(s, i); i < s.size() && s[i] != '}'; ws(s, i)) { if (s[i] == ',') { i++; continue; } string k = str(s, i); ws(s, i); i++; j.fields.emplace_back(k, value(s, i)); }
            i++;
        } else if (s[i] == '[') {
            j.type = Arr; i++;
            for (ws(s, i); i < s.size() && s[i] != ']'; ws(s, i)) { if (s[i] == ',') { i++; continue; } j.items.push_back(value(s, i)); }
            i++;
        } else if (s[i] == '"') { j.type = Str; j.text = str(s, i); }
        else { size_t a = i; while (i < s.size() && !strchr(",]} \t\r\n", s[i])) i++; j.text = string(s.substr(a, i - a)); j.type = Num; }
        return j;
    }
};
