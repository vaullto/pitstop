// Small, dependency-free helpers: files, processes, hashing, JSON, strings.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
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
#define popen _popen
#define pclose _pclose
constexpr bool kWindows = true;
constexpr char kPathSep = ';';
#else
#include <fcntl.h>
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
inline string clip(string s, size_t n) { return s.size() <= n ? s : s.substr(0, n) + "..."; }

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

struct Result { int code; string out; };
inline string quote(const string& s) {
    if (s.find_first_of(" \t;&()$'*<>|") == s.npos && !s.empty()) return s;
    if (kWindows && !s.empty() && s.back() == '\\') return "\"" + s + "\\\"";      // a lone \ would hide the closing quote
    return kWindows ? "\"" + s + "\"" : "'" + [&] { string o; for (char c : s) o += c == '\'' ? string("'\\''") : string(1, c); return o; }() + "'";
}
inline Result run(const string& cmd, const fs::path& dir = {}) {
    string c = dir.empty() ? cmd : (kWindows ? "cd /d " : "cd ") + quote(dir.string()) + " && " + cmd;
    c += " 2>&1";
    if (kWindows) c = "\"" + c + "\"";
    fflush(stdout);
    FILE* p = popen(c.c_str(), "r");
    if (!p) return {127, "cannot start: " + cmd};
    string out; char b[65536];
    for (size_t n; (n = fread(b, 1, sizeof b, p)) > 0;) out.append(b, n);
    int r = pclose(p);
#ifndef _WIN32
    r = WIFEXITED(r) ? WEXITSTATUS(r) : 128;
#endif
    string clean; clean.reserve(out.size());      // drop colours and carriage returns
    for (size_t i = 0; i < out.size(); i++) {
        if (out[i] == '\x1b' && i + 1 < out.size() && out[i + 1] == '[') { i += 2; while (i < out.size() && !isalpha((unsigned char)out[i])) i++; }
        else if (out[i] != '\r') clean += out[i];
    }
    return {r, clean};
}
// Two agents in one project take turns, because two builds in one folder would damage each other.
struct Lock {
    int fd = -1;
    bool take(const fs::path& p) {
#ifdef _WIN32
        return _wsopen_s(&fd, p.c_str(), _O_CREAT | _O_RDWR | _O_NOINHERIT, _SH_DENYRW, _S_IREAD | _S_IWRITE) == 0;
#else
        if (fd < 0) fd = ::open(p.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
        return fd < 0 || flock(fd, LOCK_EX | LOCK_NB) == 0;
#endif
    }
    explicit Lock(const fs::path& p) {
        if (take(p)) return;
        printf("pitstop: waiting for another pitstop in this project\n"); fflush(stdout);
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
