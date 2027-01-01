// Pitstop: one command that tells a coding agent whether its C++ edit is good.
#include "agents.h"
#include "explore.h"
#include "galaxy.h"
#include "report.h"
#include <atomic>
#include <iostream>

constexpr const char* VERSION = "0.4.0";
constexpr int OK = 0, BUILD_FAILED = 1, TESTS_FAILED = 2, NOT_SET_UP = 3;

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static string secs(double s) { char b[32]; snprintf(b, 32, "%.1fs", s); return b; }
static string plural(size_t n, const char* w) { return std::to_string(n) + " " + w + (n == 1 ? "" : "s"); }

struct Config {
    std::multimap<string, string> kv;
    string get(const string& k, const string& d = "") const { auto i = kv.find(k); return i == kv.end() ? d : i->second; }
    vector<string> all(const string& k) const { vector<string> v; for (auto [a, b] = kv.equal_range(k); a != b; ++a) v.push_back(a->second); return v; }
    void load(const fs::path& p) {
        for (auto& l : split(read_file(p), '\n')) { string t = trim(l); size_t e = t.find('='); if (!t.empty() && t[0] != '#' && e != t.npos) kv.emplace(trim(t.substr(0, e)), trim(t.substr(e + 1))); }
    }
};

// ---------------------------------------------------------------- what is on disk
static bool skip_dir(const fs::path& p) {
    static const std::set<string> no = {".git", ".vs", ".pitstop", "node_modules", ".idea", ".vscode", ".cache"}; std::error_code ec;
    return no.count(p.filename().string()) || fs::exists(p / "CMakeCache.txt", ec) || fs::exists(p / "build.ninja", ec);
}
template <class F> static void walk(const fs::path& dir, F each, bool all = false) {
    std::error_code ec;
    for (fs::recursive_directory_iterator i(dir, fs::directory_options::skip_permission_denied, ec), e; !ec && i != e; i.increment(ec)) {
        if (i->is_directory(ec)) { if (!all && skip_dir(i->path())) i.disable_recursion_pending(); }
        else if (i->is_regular_file(ec)) each(i->path());
    }
}
static bool is_source(const fs::path& p) {
    static const std::set<string> x = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".tpp", ".cppm", ".ixx", ".cmake"};
    return x.count(lower(p.extension().string())) || p.filename() == "CMakeLists.txt";
}
static bool is_code(const fs::path& p) {
    static const std::set<string> x = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".tpp", ".cppm", ".ixx", ".cmake", ".rc", ".natvis", ".sln", ".slnx", ".vcxproj", ".filters", ".user", ".props", ".targets",
        ".md", ".o", ".obj", ".a", ".lib", ".pdb", ".ilk", ".exe", ".dll", ".so", ".log", ".tlog",
        ".idb", ".pch", ".ipch", ".res", ".exp", ".recipe", ".lastbuildstate", ".iobj", ".ipdb", ".ifc", ".sarif"};
    return x.count(lower(p.extension().string())) || p.filename() == "CMakeLists.txt" || p.filename().string()[0] == '.' || p.filename() == "LICENSE";
}

// Content hashes, remembered by size and time so that an unchanged file is never read twice.
struct Files {
    struct Entry { string stamp; Hash hash; string refs; };
    std::unordered_map<string, Entry> known, used; fs::path store;
    void open(const fs::path& p) {
        store = p;
        for (auto& l : split(read_file(p), '\n')) { auto f = split(l, '\t'); if (f.size() == 5) known[f[0]] = {f[1], {strtoull(f[2].c_str(), nullptr, 16), strtoull(f[3].c_str(), nullptr, 16)}, f[4]}; }
    }
    void save() {
        string s; char b[40];
        for (auto& [k, e] : used) { snprintf(b, 40, "%llx\t%llx", (unsigned long long)e.hash.a, (unsigned long long)e.hash.b); s += k + "\t" + e.stamp + "\t" + b + "\t" + e.refs + "\n"; }
        write_file(store, s);
    }
    // names: programs and libraries this file might load; the ones it mentions come back in refs.
    Entry& get(const fs::path& p, const vector<string>* names = nullptr, const string& names_id = "") {
        string k = p.string(); std::error_code ec;
        string stamp = std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()) + "." + names_id;
        if (auto u = used.find(k); u != used.end() && u->second.stamp == stamp) return u->second;
        auto i = known.find(k);
        if (i != known.end() && i->second.stamp == stamp) return used[k] = i->second;
        string d = read_file(p); Entry e{stamp, hash_bytes(d), ""};
        if (names) for (auto& n : *names) if (mentions(d, n)) e.refs += n + "|";
        return used[k] = e;
    }
    static bool mentions(const string& d, const string& n) {
        auto edge = [](char c) { return c == 0 || c == '/' || c == '\\' || c == '"' || c == '\'' || c == ' '; };
        for (size_t p = d.find(n); p != d.npos; p = d.find(n, p + 1)) {
            size_t e = p + n.size(); bool lib = has(n, ".so") || has(n, ".dylib");
            if ((p == 0 || edge(d[p - 1])) && (e >= d.size() || edge(d[e]) || (lib && d[e] == '.'))) return true;
        }
        if (kWindows || has(n, ".dll") || has(n, ".exe")) { string w; for (char c : n) { w += c; w += '\0'; } return has(d, w); }
        return false;
    }
};

// ---------------------------------------------------------------- the check
struct Pitstop {
    fs::path root, home, build; Config cfg; Reporter rep; bool asan = false, all = false, full = false, again = false, only_old = false; string cmake, ctest, mode;

    bool locate() {
        if (!home.empty()) return true;      // rename looks for the project before the check does
        std::error_code ec; fs::path p = fs::current_path(), cm;
        for (fs::path d = p;; d = d.parent_path()) {
            if (fs::exists(d / ".pitstop.conf", ec)) { root = d; break; }
            if (fs::exists(d / "CMakeLists.txt", ec)) {
                cm = d;     // in a subfolder keep climbing, but a project you stand in is the one you mean
                if (d == p && has(lower(read_file(d / "CMakeLists.txt")), "project(")) { root = d; break; }
            }
            if (fs::exists(d / ".git", ec) || d == d.parent_path()) { root = cm.empty() ? (fs::exists(d / ".git", ec) ? d : p) : cm; break; }
        }
        const char* outer = getenv("PITSTOP_RUNNING"); again = outer && has(outer, "|" + root.string() + "|");
        string run_id = (outer ? string(outer) : "") + "|" + root.string() + "|";
#ifdef _WIN32
        _putenv_s("PITSTOP_RUNNING", run_id.c_str());
#else
        setenv("PITSTOP_RUNNING", run_id.c_str(), 1);
#endif
        cfg.load(root / ".pitstop.conf"); home = root / ".pitstop"; rep.root = root; build = home / (asan ? "asan" : "build");
        mode = !cfg.get("build").empty() ? "custom" : fs::exists(root / cfg.get("source", ".") / "CMakeLists.txt", ec) ? "cmake" : "";
        return !mode.empty();
    }
    static void put_env(const string& k, const string& v) {
#ifdef _WIN32
        _putenv_s(k.c_str(), v.c_str());
#else
        (void)k, (void)v;
#endif
    }
    // Visual Studio ships CMake, CTest, Ninja and MSBuild without putting them on PATH, and its compiler
    // works outside MSBuild only after vcvars64.bat. That takes seconds, so the result is kept.
    void visual_studio() {
        if (!kWindows || getenv("VCINSTALLDIR")) return;
        std::error_code ec; string add; fs::path vars;
        for (const char* base : {"C:/Program Files/Microsoft Visual Studio", "C:/Program Files (x86)/Microsoft Visual Studio"})
            for (auto& y : fs::directory_iterator(base, ec)) for (auto& e : fs::directory_iterator(y.path(), ec)) {
                for (const char* t : {"MSBuild/Current/Bin", "Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin", "Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja"}) if (fs::exists(e.path() / t, ec)) add += ";" + (e.path() / t).make_preferred().string();
                if (fs::path v = e.path() / "VC/Auxiliary/Build/vcvars64.bat"; fs::exists(v, ec)) vars = v.make_preferred();
            }
        string path = string(getenv("PATH") ? getenv("PATH") : "") + add; if (!add.empty()) put_env("PATH", path);
        if (mode != "cmake" || vars.empty() || find_program("ninja").empty()) return;
        string id = vars.string() + std::to_string(fs::last_write_time(vars, ec).time_since_epoch().count()), kept = read_file(home / "vs.env");
        if (!kept.starts_with(id + "\n")) {
            // With a short PATH for the moment: long ones break vcvars64.bat, and what it adds is easy to see.
            string win = getenv("SystemRoot") ? getenv("SystemRoot") : "C:\\Windows", few = win + "\\System32;" + win; put_env("PATH", few);
            kept = id + "\n"; auto r = run("call " + quote(vars.string()) + " >nul && set"); put_env("PATH", path);
            for (auto& l : split(r.out, '\n')) {
                size_t e = l.find('=', 1); if (e == l.npos) continue; string k = l.substr(0, e), v = l.substr(e + 1); const char* was = getenv(k.c_str());
                if (lower(k) == "path") { if (size_t q = v.find(few); q != v.npos) kept += "PATH=" + v.substr(0, q) + "\n"; }
                else if (!was || v != was) kept += l + "\n";
            }
            if (!has(kept, "\nVCINSTALLDIR=") || !has(kept, "\nPATH=")) return;
            write_file(home / "vs.env", kept);
        }
        for (auto& l : split(string_view(kept).substr(id.size() + 1), '\n')) if (size_t e = l.find('=', 1); e != l.npos) { string k = l.substr(0, e); put_env(k, l.substr(e + 1) + (k == "PATH" ? path : "")); }
    }
    int fail(const string& what, const string& out, double t) {
        write_file(home / "last.log", out); auto e = rep.errors(out);
        printf("pitstop: %s, %s (%s)\n%s", what.c_str(), plural(e.size(), "error").c_str(), secs(t).c_str(), e.empty() ? Reporter::tail(out, 25).c_str() : rep.show(e, full ? 1000 : 8).c_str());
        printf("full log: .pitstop/last.log\n"); return BUILD_FAILED;
    }
    bool multi() const { return has(read_file(build / "CMakeCache.txt"), "CMAKE_CONFIGURATION_TYPES:"); }

    int configure() {
        // Added from outside, so the project's own files stay as they are. Without line numbers or
        // link times in the programs, a program changes only when the code inside it changes.
        string o = cfg.get("optimize", "0"), mo = o == "0" ? "/Ob0 /Od" : o == "1" ? "/O1" : "/O2"; o = "-O" + o;
        string inc = "if(MSVC)\n  set(CMAKE_C_FLAGS_DEBUG \"" + mo + "\")\n  set(CMAKE_CXX_FLAGS_DEBUG \"" + mo + "\")\n  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/Gy> $<$<COMPILE_LANGUAGE:C,CXX>:/Gw>)\n"
            "  set(CMAKE_EXE_LINKER_FLAGS_DEBUG \"/INCREMENTAL:NO /OPT:REF /OPT:NOICF /Brepro\")\n  set(CMAKE_SHARED_LINKER_FLAGS_DEBUG \"/INCREMENTAL:NO /OPT:REF /OPT:NOICF /Brepro\")\nelse()\n"
            "  set(CMAKE_C_FLAGS_DEBUG \"" + o + "\")\n  set(CMAKE_CXX_FLAGS_DEBUG \"" + o + "\")\n  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections> $<$<COMPILE_LANGUAGE:C,CXX>:-fdata-sections>)\n"
            "  if(APPLE)\n    add_link_options(-Wl,-dead_strip)\n  else()\n    add_link_options(-Wl,--gc-sections)\n  endif()\n  if(MINGW)\n    add_link_options(-Wl,--no-insert-timestamp)\n  endif()\nendif()\n";
        if (asan) inc = "if(MSVC)\n  string(REGEX REPLACE \"/RTC[^ ]*\" \"\" CMAKE_CXX_FLAGS_DEBUG \"${CMAKE_CXX_FLAGS_DEBUG}\")\n  string(REGEX REPLACE \"/RTC[^ ]*\" \"\" CMAKE_C_FLAGS_DEBUG \"${CMAKE_C_FLAGS_DEBUG}\")\n  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/fsanitize=address>)\n  add_link_options(/INCREMENTAL:NO)\n  get_filename_component(d \"${CMAKE_CXX_COMPILER}\" DIRECTORY)\n  file(WRITE ${CMAKE_BINARY_DIR}/tools \"${d}\")\n"
            "else()\n  set(CMAKE_CXX_FLAGS_DEBUG \"-O1 -g\")\n  set(CMAKE_C_FLAGS_DEBUG \"-O1 -g\")\n  add_compile_options(-fsanitize=address -fno-omit-frame-pointer)\n  add_link_options(-fsanitize=address)\nendif()\n";
        bool ninja = !find_program("ninja").empty() && (!kWindows || getenv("VCINSTALLDIR") || !find_program("g++").empty() || !find_program("clang++").empty());
        for (auto& a : cfg.all("cmake")) ninja = ninja && !a.starts_with("-G");
        string src = (root / cfg.get("source", ".")).lexically_normal().string(); while (src.size() > 3 && (src.back() == '/' || src.back() == '\\')) src.pop_back();
        fs::path incf = home / (asan ? "asan.cmake" : "build.cmake");
        string id, out; double t = now();
        for (;; ninja = false) {    // Ninja is faster, but a few projects insist on Visual Studio's own generator
            string cmd = quote(cmake) + " -S " + quote(src) + " -B " + quote(build.string()) + (ninja ? " -G Ninja" : "") + " -DCMAKE_BUILD_TYPE=Debug -DCMAKE_EXPORT_COMPILE_COMMANDS=ON " + quote("-DCMAKE_PROJECT_INCLUDE=" + slashes(incf.string()));
            for (auto& a : cfg.all("cmake")) cmd += " " + a;
            string now_id = hash_bytes(cmd + inc + VERSION).str(); std::error_code ec; if (id.empty()) id = now_id;
            if (read_file(build / "pitstop.id") == id) return OK;
            if (now_id == id) printf("pitstop: first build, later ones are faster\n");
            write_file(incf, inc); fs::remove_all(build, ec);
            auto r = run(cmd); if (!r.code) break;
            fs::remove_all(build, ec); if (out.empty()) out = r.out;
            if (!ninja || !kWindows) return fail("CONFIGURE FAILED", out, now() - t);
        }
        write_file(build / "pitstop.id", id); return OK;
    }

    struct Test { int index; string name; Hash key; bool cacheable = true; };

    // The project's data files. A test may read any of them, so a changed one runs every test.
    // That includes the folders outside the project that its code comes from, such as ../shared.
    std::set<fs::path> outside(const vector<string>& want) {
        std::set<fs::path> dirs; std::error_code ec; string r = slashes(root.string()) + "/";
        auto add = [&](const fs::path& f) { fs::path d = fs::is_directory(f, ec) ? f : f.parent_path(); if (fs::is_directory(d, ec) && !(slashes(d.string()) + "/").starts_with(r)) dirs.insert(d); };
        for (auto& w : want) if (w.starts_with("..") || fs::path(w).is_absolute()) { fs::path p = (root / w.substr(0, w.find('*'))).lexically_normal(); if (!p.has_filename()) p = p.parent_path(); add(p); }
        if (!want.empty()) return dirs;
        Json db = Json::parse(read_file(build / "compile_commands.json")); for (auto& c : db.items) add(fs::path(c["file"].text).lexically_normal());
        if (mode == "custom") walk(root, [&](const fs::path& p) {
            if (lower(p.extension().string()) != ".vcxproj") return;
            string t = read_file(p); for (size_t i = t.find("Include=\""); i != t.npos; i = t.find("Include=\"", i + 9)) { string f = slashes(t.substr(i + 9, t.find('"', i + 9) - i - 9)); if (f.starts_with("..")) add((p.parent_path() / f).lexically_normal()); }
        });
        return dirs;
    }
    string data_id(Files& files, string& changed) {
        vector<string> want = cfg.all("data"); if (want.size() == 1 && want[0] == "none") return "";
        std::map<string, string> now_, old; auto dirs = outside(want);
        auto each = [&](const fs::path& p) {
            string r = rep.rel(p.string()); if (want.empty() ? is_code(p) : std::none_of(want.begin(), want.end(), [&](auto g) { if (g.starts_with("..")) g = slashes((root / g).lexically_normal().string()); return glob(g, r) || r.starts_with(g + "/"); })) return;
            std::error_code ec; if (!kWindows && p.extension().empty() && (fs::status(p, ec).permissions() & fs::perms::owner_exec) != fs::perms::none) return;   // a built program
            now_[r] = files.get(p).hash.str();
        };
        walk(root, each); std::error_code ec;
        for (auto& d : dirs) {
            if (!(slashes(root.string()) + "/").starts_with(slashes(d.string()) + "/")) walk(d, each);
            else for (auto& f : fs::directory_iterator(d, ec)) if (f.is_regular_file(ec)) each(f.path());     // a folder around the project: only its own files
        }
        for (auto& l : split(read_file(build / "data"), '\n')) if (size_t t = l.find('\t'); t != l.npos) old[l.substr(0, t)] = l.substr(t + 1);
        string s; for (auto& [k, v] : now_) { s += k + "\t" + v + "\n"; if (!old.empty() && old[k] != v && changed.empty()) changed = k; }
        for (auto& [k, v] : old) if (!now_.count(k) && changed.empty()) changed = k;
        write_file(build / "data", s); return hash_bytes(s).str();
    }
    vector<Test> list(Files& files, string& changed, const string& c) {
        auto r = run(quote(ctest) + " --test-dir " + quote(build.string()) + c + " --show-only=json-v1"); size_t b = r.out.find('{'); vector<Test> v; if (b == r.out.npos) return v;
        Json j = Json::parse(string_view(r.out).substr(b)); std::error_code ec; string data = data_id(files, changed);
        std::set<string> tests; for (auto& t : j["tests"].items) if (!t["command"].items.empty()) tests.insert(fs::path(t["command"].items[0].text).lexically_normal().string());
        // Programs and libraries built here that a test could start or load.
        std::multimap<string, fs::path> bins;
        walk(mode == "custom" ? root : build, [&](const fs::path& p) {
            string n = p.filename().string(), e = lower(p.extension().string()); if (has(slashes(p.string()), "/CMakeFiles/") || tests.count(p.lexically_normal().string())) return;
            if (kWindows || e == ".dll" || e == ".exe") { if (e == ".dll" || e == ".exe") bins.emplace(n, p); return; }
            if (size_t so = n.find(".so"); so != n.npos && (so + 3 == n.size() || n[so + 3] == '.')) { bins.emplace(n.substr(0, so + 3), p); return; }
            if (e == ".dylib") { bins.emplace(n, p); return; }
            if (e.empty() && (fs::status(p, ec).permissions() & fs::perms::owner_exec) != fs::perms::none) bins.emplace(n, p);
        }, true);
        vector<string> names; string id; for (auto& [n, p] : bins) if (names.empty() || names.back() != n) { names.push_back(n); id += n + "|"; } id = hash_bytes(id).str().substr(0, 8);
        int idx = 0; auto always = cfg.all("always");
        for (auto& t : j["tests"].items) {
            Test x{++idx, t["name"].text, {}, true}; string k = string(VERSION) + data + t["name"].text + t["command"].dump() + t["properties"].dump();
            std::set<string> seen; vector<fs::path> todo;
            for (auto& a : t["command"].items) { fs::path p = a.text; if (p.is_absolute() && fs::is_regular_file(p, ec)) todo.push_back(p); }
            if (todo.empty()) x.cacheable = false;
            while (!todo.empty()) {
                fs::path p = todo.back(); todo.pop_back(); if (!seen.insert(p.string()).second) continue;
                auto e = files.get(p, &names, id); k += p.filename().string() + e.hash.str();
                for (auto& n : split(e.refs, '|')) if (!n.empty()) for (auto [a, z] = bins.equal_range(n); a != z; ++a) todo.push_back(a->second);
            }
            for (auto& g : always) if (glob(g, x.name)) x.cacheable = false;
            x.key = hash_bytes(k); v.push_back(x);
        }
        return v;
    }

    // The commit, when no code differs from it.
    string clean_commit() {
        auto r = run("git -C " + quote(root.string()) + " status --porcelain"); if (r.code) return "";
        for (auto& l : split(r.out, '\n')) if (l.size() > 3 && l[3] != '.' && !l.ends_with(".md")) return "";
        r = run("git -C " + quote(root.string()) + " rev-parse --short HEAD"); return r.code ? "" : trim(r.out);
    }

    void remember_commit(const vector<const Test*>& bad) {
        auto r = run("git -C " + quote(root.string()) + " rev-parse --short HEAD"); string s = (r.code ? "" : trim(r.out)) + "\n";
        for (auto* t : bad) s += t->name + "\n";
        write_file(build / "last", s);
    }

    int check() {
        bool found = locate(); visual_studio(); cmake = find_program("cmake"); ctest = find_program("ctest");
        if (cmake.empty() || ctest.empty()) { printf("pitstop: CMake is not installed or not on PATH (https://cmake.org/download)\n"); return NOT_SET_UP; }
        if (!found) { printf("pitstop: no CMakeLists.txt here. For another build system run `pitstop init`, then fill in .pitstop.conf\n"); return NOT_SET_UP; }
        if (again) { printf("pitstop: a test of this project started pitstop on the same project, which would never end\n"); return NOT_SET_UP; }
        if (!fs::exists(home / ".gitignore")) write_file(home / ".gitignore", "*\n");
        note_project(root); Lock lock(home / "lock"); only_old = false; tell(home, "{\"check\":\"run\"}"); int code = check_now(); if (code == OK || code == BUILD_FAILED) tell(home, code ? "{\"check\":\"build\"}" : "{\"check\":\"ok\"}");
        write_file(home / "state", std::to_string(code) + "\n" + (only_old ? "old" : "new") + "\n"); return code;
    }
    int check_now() {
        std::map<string, string> before; if (!asan) before = stamps();
        double t0 = now(); string jobs = cfg.get("jobs", std::to_string(std::max(1u, std::thread::hardware_concurrency()))), c; Result r;
        if (mode == "cmake") {
            if (int e = configure()) return e;
            bool m = multi(); if (m) c = " -C Debug";
            r = run(quote(cmake) + " --build " + quote(build.string()) + (m ? " --config Debug" : "") + " --parallel " + jobs + (fs::exists(build / "build.ninja") ? " -- -k 0" : ""));
        } else r = run(cfg.get("build"), root);
        double t1 = now(); if (r.code) return fail("BUILD FAILED", r.out, t1 - t0);
        if (mode == "custom") {     // the test programs are found by name, and CTest runs them
            string s; auto want = cfg.all("tests");
            walk(root, [&](const fs::path& p) { string f = rep.rel(p.string()); for (auto& g : want) if (glob(slashes(g), f)) { s += "add_test([=[" + f + "]=] [=[" + slashes(p.string()) + "]=])\nset_tests_properties([=[" + f + "]=] PROPERTIES WORKING_DIRECTORY [=[" + slashes(root.string()) + "]=])\n"; break; } }, true);
            write_file(build / "CTestTestfile.cmake", s);
        }
#ifdef _WIN32
        // The AddressSanitizer DLL sits beside the compiler, which is rarely on PATH.
        if (string d = trim(read_file(build / "tools")); asan && !d.empty()) _putenv_s("PATH", (fs::path(d).make_preferred().string() + ";" + getenv("PATH")).c_str());
#endif
        Files files; files.open(build / "hashes"); string changed; auto tests = list(files, changed, c); files.save();
        std::unordered_set<string> passed; for (auto& l : split(read_file(build / "passed"), '\n')) passed.insert(l);
        vector<const Test*> todo; for (auto& t : tests) if (all || !t.cacheable || !passed.count(t.key.str())) todo.push_back(&t);
        size_t same = tests.size() - todo.size();
        if (tests.empty()) { printf("pitstop: build ok (%s), but this project has no tests, so nothing was checked beyond compiling. Add a test for what you changed and it will run from now on\n", secs(t1 - t0).c_str()); return OK; }
        if (todo.empty()) { remember_commit({}); write_file(build / "failing", ""); if (!asan) remember(before, {}); printf("pitstop: ok, %s unchanged since they passed (%s)\n", plural(same, "test").c_str(), secs(now() - t0).c_str()); return OK; }

        string pick = std::to_string(todo[0]->index) + "," + std::to_string(todo[0]->index) + ",1"; for (auto* t : todo) pick += "," + std::to_string(t->index);
        write_file(build / "pick", pick + ",");   // CTest drops the last number without it
        r = run(quote(ctest) + " --test-dir " + quote(build.string()) + c + " -I " + quote((build / "pick").string()) + " -j " + jobs + " --output-on-failure --timeout " + cfg.get("timeout", "120"));
        write_file(home / "last.log", r.out);
        // "  3/40 Test  #17: name ....***Failed  0.01 sec", then the output of a failed test
        std::map<int, string> state, text; int cur = 0;
        for (auto& l : split(r.out, '\n')) {
            string t = trim(l); size_t p = t.find(" Test "), h = t.find('#'), q = h == t.npos ? h : t.find(": ", h);
            if (p != t.npos && p < 16 && isdigit((unsigned char)t[0]) && q != t.npos && t.ends_with(" sec")) {
                cur = atoi(t.c_str() + h + 1); size_t s = t.find("***", q); string w = t.substr(s == t.npos ? q : s + 3);
                state[cur] = s == t.npos && has(t, " Passed ") ? "" : s == t.npos ? "failed" : trim(w.substr(0, w.find("  ")));
            } else if (t.starts_with("Start ") && h != t.npos && h < 12) {}
            else if (has(t, "% tests passed,") || t.starts_with("The following tests")) cur = 0;
            else if (cur && !state[cur].empty()) text[cur] += l + "\n";
        }
        string add; vector<const Test*> bad;
        for (auto* t : todo) { auto i = state.find(t->index); bool good = i != state.end() && i->second.empty(); if (!good) bad.push_back(t); else if (t->cacheable) add += t->key.str() + "\n"; }
        if (!add.empty()) std::ofstream(build / "passed", std::ios::app | std::ios::binary) << add;
        // Failures that were there before: seen while no code differed from a commit.
        std::map<string, string> old; for (auto& l : split(read_file(build / "failing"), '\n')) if (size_t t = l.rfind('\t'); t != l.npos) old[l.substr(0, t)] = l.substr(t + 1);
        // Git does not see everything, such as code beside the project or in an ignored folder. So a test that
        // passed at this very commit and fails now was broken by something since, however clean Git says it is.
        string keep, commit; size_t n_old = 0; if (!bad.empty()) commit = clean_commit();
        auto last = split(read_file(build / "last"), '\n'); bool here = !commit.empty() && !last.empty() && last[0] == commit; std::set<string> failed(last.begin(), last.end());
        for (auto* t : bad) { string& o = old[t->name]; if (o.empty()) o = commit.empty() || (here && !failed.count(t->name)) ? "new" : commit; n_old += o != "new"; keep += t->name + "\t" + o + "\n"; }
        remember_commit(bad); write_file(build / "failing", keep); only_old = !bad.empty() && n_old == bad.size();
        std::stable_sort(bad.begin(), bad.end(), [&](auto* a, auto* b) { return (old[a->name] == "new") > (old[b->name] == "new"); });
        string why = !changed.empty() && same == 0 ? "\nall tests ran because " + changed + " changed; if tests do not read it, set `data` in .pitstop.conf" : "";
        string rest = same ? ", " + std::to_string(same) + " unchanged" : "";
        if (bad.empty()) { if (!asan) remember(before, bad); printf("pitstop: ok, %s passed%s (build %s, tests %s)%s\n", plural(todo.size(), "test").c_str(), rest.c_str(), secs(t1 - t0).c_str(), secs(now() - t1).c_str(), why.c_str()); return OK; }
        auto facts = [](const string& out) {      // the lines that name a test or a place in the code
            string o; size_t n = 0; for (auto& l : split(out, '\n')) { bool keep = has(l, "[  FAILED  ]"); for (size_t i = 1; !keep && n < 300 && i + 1 < l.size(); i++) keep = (l[i] == ':' || l[i] == '(') && isdigit((unsigned char)l[i + 1]) && isalpha((unsigned char)l[i - 1]); if (keep && n++ < 2000) o += clip(l, 300) + "\n"; } return o; };
        string told; for (auto* t : bad) told += (told.empty() ? "" : ",") + ("{\"test\":" + escape(t->name) + ",\"old\":" + (old[t->name] == "new" ? "0" : "1") + ",\"out\":" + escape(facts(text[t->index])) + "}"); tell(home, "{\"check\":\"bad\",\"tests\":[" + told + "]}");
        printf("pitstop: %s FAILED, %zu passed%s (build %s, tests %s)\n", plural(bad.size(), "test").c_str(), todo.size() - bad.size(), rest.c_str(), secs(t1 - t0).c_str(), secs(now() - t1).c_str());
        if (only_old) printf("nothing new broke: %s failed before your edits too\n", n_old == 1 ? "this test" : "all of these tests"); else if (n_old) printf("%s of these failed before your edits too, listed last\n", std::to_string(n_old).c_str());
        size_t most = full ? 1000 : 3;
        for (size_t i = 0; i < bad.size(); i++) {
            string s = state.count(bad[i]->index) ? state[bad[i]->index] : "did not run";
            if (i < most) printf("\n%s: %s%s\n%s", bad[i]->name.c_str(), s.c_str(), old[bad[i]->name] == "new" ? "" : (", as it already did at commit " + old[bad[i]->name]).c_str(), rep.failure(text[bad[i]->index]).c_str());
            else if (i < most + 20) printf("%s%s", i == most ? "\nalso failed: " : ", ", bad[i]->name.c_str());
        }
        if (!asan) {    // a failure that the last good state did not have comes from something changed since
            std::set<string> was; for (auto& l : split(read_file(home / "good" / "failing"), '\n')) was.insert(l);
            bool worse = fs::exists(home / "good" / "files") && std::any_of(bad.begin(), bad.end(), [&](auto* t) { return !was.count(t->name); });
            if (!worse) remember(before, bad); else if (string d = since_good(); !d.empty()) printf("\nchanged since %s last passed:\n%s", bad.size() == 1 ? "this test" : "these tests", d.c_str());
        }
        printf("\nfull log: .pitstop/last.log\n"); return TESTS_FAILED;
    }

    // ---------------------------------------------------------------- map and init
    string map() {
        struct D { size_t files = 0, lines = 0; }; std::map<string, D> dirs; vector<std::pair<size_t, string>> big; size_t files = 0, lines = 0; string mains, targets; int nm = 0, nt = 0;
        walk(root, [&](const fs::path& p) {
            string e = lower(p.extension().string()), r = rep.rel(p.string());
            bool code = std::set<string>{".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".cs", ".cppm", ".ixx"}.count(e);
            if (p.filename() == "CMakeLists.txt") {
                string s = read_file(p);
                for (const char* w : {"add_executable(", "add_library("}) for (size_t i = s.find(w); i != s.npos; i = s.find(w, i + 1)) {
                    size_t a = i + strlen(w), b = s.find_first_of(" \t\r\n)", a); string n = s.substr(a, b - a);
                    if (!n.empty() && !has(n, "$") && nt++ < 25) targets += "  " + n + (w[4] == 'e' ? " (program) " : " (library) ") + r + "\n";
                }
            }
            if (!code) return;
            string s = read_file(p); size_t n = (size_t)std::count(s.begin(), s.end(), '\n'); files++; lines += n;
            size_t a = r.find('/'), b = a == r.npos ? a : r.find('/', a + 1); auto& d = dirs[a == r.npos ? "." : r.substr(0, b == r.npos ? a : b)]; d.files++; d.lines += n; big.push_back({n, r});
            if ((has(s, "int main(") || has(s, "WinMain(")) && !has(lower(r), "test") && nm++ < 8) mains += "  " + r + "\n";
        });
        std::sort(big.rbegin(), big.rend()); vector<std::pair<size_t, string>> ds; for (auto& [k, d] : dirs) ds.push_back({d.lines, k}); std::sort(ds.rbegin(), ds.rend());
        string o = plural(files, "source file") + ", " + plural(lines, "line") + "\n\nWhere the code is\n";
        for (size_t i = 0; i < ds.size() && i < 15; i++) o += "  " + ds[i].second + ": " + plural(dirs[ds[i].second].files, "file") + ", " + plural(ds[i].first, "line") + "\n";
        if (!mains.empty()) o += "\nPrograms start in\n" + mains;
        if (!targets.empty()) o += "\nTargets\n" + targets + (nt > 25 ? "  + " + std::to_string(nt - 25) + " more\n" : "");
        o += "\nBiggest files\n"; for (size_t i = 0; i < big.size() && i < 8; i++) o += "  " + big[i].second + ": " + plural(big[i].first, "line") + (big[i].first > 1500 ? ", read only the part you need" : "") + "\n";
        return o;
    }
    string map_file(const string& f) {
        fs::path p = f; std::error_code ec; if (!fs::is_regular_file(p, ec)) p = root / f;
        if (!fs::is_regular_file(p, ec)) return "pitstop: no file " + f + "\n";
        string s = read_file(p); Outline o(s); string out = rep.rel(fs::absolute(p).lexically_normal().string()) + ": " + plural((size_t)o.lines, "line") + "\n"; size_t n = 0, most = full ? 100000 : 300;
        for (auto& i : o.items) { if (i.kind == Item::Other) continue; if (n++ < most) out += range(i) + string(1 + i.depth * 2, ' ') + Outline::show(i) + "\n"; }
        if (n > most) out += "  + " + std::to_string(n - most) + " more, shown by --full\n";
        return n ? out : out + "  nothing found to list\n";
    }
    static string range(const Item& i) { string r = std::to_string(i.line); if (i.end != i.line) r += "-" + std::to_string(i.end); return r + string(r.size() < 12 ? 12 - r.size() : 1, ' '); }
    string find(const string& want) {
        size_t c = want.rfind(':'); string last = c == want.npos ? want : want.substr(c + 1); if (last.empty()) return "pitstop: find what?\n";
        vector<string> defs, decls; vector<std::pair<size_t, string>> uses; size_t total = 0;
        auto part = [](char ch) { return isalnum((unsigned char)ch) || ch == '_' || (unsigned char)ch >= 128; };
        walk(root, [&](const fs::path& p) {
            if (!is_source(p) || p.filename() == "CMakeLists.txt" || p.extension() == ".cmake") return;
            string s = read_file(p); size_t n = 0; int line = 1; size_t at = 0; string where; int shown = 0, prev = 0;
            for (size_t i = s.find(last); i != s.npos; i = s.find(last, i + 1)) {
                if ((i && part(s[i - 1])) || (i + last.size() < s.size() && part(s[i + last.size()]))) continue;
                line += (int)std::count(s.begin() + (long)at, s.begin() + (long)i, '\n'); at = i; n++;
                if (line != prev && ++shown <= 6) where += (where.empty() ? "" : ", ") + std::to_string(line);
                prev = line;
            }
            if (!n) return;
            string r = rep.rel(p.string()); total += n; uses.push_back({n, r + ": " + where + (shown > 6 ? ", ..." : "")});
            Outline o(s);
            for (auto& i : o.items) {
                if (i.name != last && !i.name.ends_with("::" + last)) continue;
                if (last != want && !i.name.ends_with(want)) { string outer = want.substr(0, c - 1); bool in = false; for (auto& q : o.items) in = in || (q.kind == Item::Type && q.line <= i.line && q.end >= i.end && (q.name == outer || outer.ends_with("::" + q.name))); if (!in) continue; }
                (i.kind == Item::Declaration ? decls : defs).push_back(r + ":" + std::to_string(i.line) + (i.end != i.line ? "-" + std::to_string(i.end) : "") + "  " + Outline::show(i));
            }
        });
        if (!total) return "pitstop: nothing is called " + want + " here\n";
        string out; size_t most = full ? 100000 : 12;
        auto show = [&](const char* title, auto& v, auto text) { if (v.empty()) return; out += string(title) + "\n"; for (size_t i = 0; i < v.size() && i < most; i++) out += "  " + text(v[i]) + "\n"; if (v.size() > most) out += "  + " + std::to_string(v.size() - most) + " more, shown by --full\n"; };
        show("Defined", defs, [](auto& x) { return x; }); show("Declared", decls, [](auto& x) { return x; });
        std::stable_sort(uses.begin(), uses.end(), [](auto& a, auto& b) { return a.first > b.first; });
        show(("Mentioned " + plural(total, "time") + " in " + plural(uses.size(), "file")).c_str(), uses, [](auto& x) { return x.second; });
        return out;
    }

    // ---------------------------------------------------------------- show and rename
    static bool is_cpp(const fs::path& p) { return is_source(p) && p.filename() != "CMakeLists.txt" && p.extension() != ".cmake"; }
    vector<Source> sources() {
        vector<Source> v; walk(root, [&](const fs::path& p) { if (is_cpp(p)) { v.emplace_back(); v.back().path = p; v.back().rel = rep.rel(p.string()); } });
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.rel < b.rel; });
        std::atomic<size_t> next{0}; vector<std::thread> t; size_t n = std::min<size_t>(8, std::max(1u, std::thread::hardware_concurrency()));
        for (size_t k = 0; k < n; k++) t.emplace_back([&] { for (size_t i; (i = next++) < v.size();) { v[i].load(); } });
        for (auto& x : t) x.join();
        return v;
    }
    string body(const Source& f, const Item& i) {
        string out = f.rel + ":" + std::to_string(i.line) + "\n"; int most = full ? 1000000 : 160, n = 0;
        for (int l = i.line; l <= i.end; l++) { if (++n > most) { out += "  ... " + std::to_string(i.end - l + 1) + " more lines, up to line " + std::to_string(i.end) + "\n"; break; } string no = std::to_string(l); out += string(no.size() < 5 ? 5 - no.size() : 0, ' ') + no + "  " + clip(f.line(l), 300) + "\n"; }
        return out;
    }
    static string place(const Source& f, int line) { auto* i = f.around(line, true); return f.rel + ":" + std::to_string(line) + (i ? "  in " + clip(Outline::show(*i), 110) : ""); }
    string show(const string& want) {
        auto all_ = sources(); string last = Source::last(want), outer = want.size() > last.size() ? Source::last(want.substr(0, want.size() - last.size() - 2)) : "", out; size_t most = full ? 100000 : 15;
        auto list = [&](const string& title, const vector<string>& v) { if (v.empty()) return; out += "\n" + title + "\n"; for (size_t i = 0; i < v.size() && i < most; i++) out += "  " + v[i] + "\n"; if (v.size() > most) out += "  + " + std::to_string(v.size() - most) + " more, shown by --full\n"; };
        vector<std::pair<const Source*, const Item*>> defs, decls;
        for (auto& f : all_) for (auto& i : f.items) if (Source::last(i.name) == last && !last.empty() && (outer.empty() || f.owner(i) == outer)) (i.kind == Item::Declaration || i.kind == Item::Other ? decls : defs).push_back({&f, &i});
        // A class before its constructors
        std::stable_sort(defs.begin(), defs.end(), [](auto& a, auto& b) { return (a.second->kind == Item::Type) > (b.second->kind == Item::Type); });
        if (defs.empty() && decls.empty()) return show_text(all_, want);
        for (size_t i = 0; i < defs.size() && i < (full ? 1000 : 3); i++) out += (i ? "\n" : "") + body(*defs[i].first, *defs[i].second);
        vector<string> rest; for (size_t i = full ? defs.size() : 3; i < defs.size(); i++) rest.push_back(defs[i].first->rel + ":" + std::to_string(defs[i].second->line) + "  " + Outline::show(*defs[i].second)); list("Also defined", rest);
        rest.clear(); for (auto& [f, i] : decls) rest.push_back(f->rel + ":" + std::to_string(i->line) + "  " + Outline::show(*i)); list("Declared", rest);
        // Who uses it
        std::map<string, std::pair<int, string>> seen; vector<string> order;
        for (auto& f : all_) {
            std::set<size_t> own; for (auto& i : f.items) if (Source::last(i.name) == last) { bool first = true; each_name(f.code, last, [&](size_t at) { if (first && at >= f.starts[i.line - 1]) own.insert(at), first = false; }); }
            each_name(f.code, last, [&](size_t at) {
            if (own.count(at)) return;
            int l = f.line_of(at);
            auto* in = f.around(l, true); string k = f.rel + "|" + (in ? std::to_string(in->line) : "top"); auto& e = seen[k]; if (!e.first++) { e.second = place(f, l); order.push_back(k); }
            });
        }
        rest.clear(); for (auto& k : order) rest.push_back(seen[k].second + (seen[k].first > 1 ? "  (" + std::to_string(seen[k].first) + " times)" : "")); list("Used by", rest);
        // What it uses: names followed by ( that this project defines in one or two places
        if (!defs.empty() && defs[0].second->kind == Item::Function) {
            std::map<string, vector<string>> where; for (auto& f : all_) for (auto& i : f.items) if (i.kind == Item::Function || i.kind == Item::Type) where[Source::last(i.name)].push_back(f.rel + ":" + std::to_string(i.line) + "  " + Outline::show(i));
            auto& [f, d] = defs[0]; size_t b = f->starts[d->line - 1], e = d->end < (int)f->starts.size() ? f->starts[d->end] : f->code.size(); std::set<string> done = {last}; rest.clear();
            for (size_t i = b; i < e;) { if (!name_char(f->code[i])) { i++; continue; } size_t a = i; while (i < e && name_char(f->code[i])) i++; size_t q = i; while (q < e && f->code[q] == ' ') q++; if (q < e && (f->code[q] == '(' || f->code[q] == '{' || f->code[q] == '<')) { string w = f->code.substr(a, i - a); auto it = where.find(w); if (done.insert(w).second && it != where.end() && it->second.size() <= 2) for (auto& x : it->second) rest.push_back(x); } }
            list("It uses", rest);
        }
        return out;
    }
    // Words from the screen, a log or an error message lead to the code that holds them.
    string show_text(const vector<Source>& all_, const string& want) {
        string low = lower(want), out; if (trim(want).empty()) return "pitstop: show what?\n"; vector<string> hits; vector<std::pair<const Source*, const Item*>> in;
        for (auto& f : all_) { string t = lower(f.text); int before = 0; for (size_t i = t.find(low); i != t.npos; i = t.find(low, i + low.size())) { int l = f.line_of(i); if (l == before) continue; before = l; hits.push_back(place(f, l) + "\n      " + clip(trim(f.line(l)), 140)); auto* x = f.around(l); if (x && std::none_of(in.begin(), in.end(), [&](auto& y) { return y.second == x; })) in.push_back({&f, x}); } }
        static const std::set<string> other = {".rc", ".ui", ".qml", ".json", ".xml", ".ini", ".cs", ".lua", ".toml", ".yaml", ".yml"}; std::error_code ec;
        walk(root, [&](const fs::path& p) { if (!other.count(lower(p.extension().string())) || fs::file_size(p, ec) > 2000000) return; string s = read_file(p), t = lower(s); size_t i = t.find(low); if (i != t.npos) hits.push_back(rep.rel(p.string()) + ":" + std::to_string(1 + std::count(s.begin(), s.begin() + (long)i, '\n'))); });
        if (hits.empty()) return "pitstop: nothing here is called or says " + want + "\n";
        size_t most = full ? 100000 : 12; out = plural(hits.size(), "line") + " with this text\n"; for (size_t i = 0; i < hits.size() && i < most; i++) out += "  " + hits[i] + "\n"; if (hits.size() > most) out += "  + " + std::to_string(hits.size() - most) + " more, shown by --full\n";
        if (in.size() == 1 || (in.size() == 2 && !full)) for (auto& [f, i] : in) out += "\n" + body(*f, *i);
        return out;
    }
    int rename(const string& from, const string& to) {
        auto good = [](const string& n) { return !n.empty() && !isdigit((unsigned char)n[0]) && std::all_of(n.begin(), n.end(), name_char); };
        if (!good(from) || !good(to) || from == to) { printf("pitstop: rename needs two different names, such as `pitstop rename old_name new_name`\n"); return NOT_SET_UP; }
        auto all_ = sources(); std::map<string, string> owners; size_t places = 0, files = 0, texts = 0; string taken, text_at;
        for (auto& f : all_) {
            for (auto& i : f.items) if (Source::last(i.name) == from && i.kind != Item::Other) { string o = f.owner(i); if (o != from) owners.insert({o, f.rel + ":" + std::to_string(i.line) + "  " + Outline::show(i)}); else owners.insert({"", f.rel + ":" + std::to_string(i.line)}); }
            for (auto& i : f.items) if (i.name == from && i.kind == Item::Other) owners.insert({"", f.rel + ":" + std::to_string(i.line)});
            each_name(f.code, to, [&](size_t at) { if (taken.empty()) taken = f.rel + ":" + std::to_string(f.line_of(at)); });
        }
        if (owners.empty()) { printf("pitstop: nothing called %s is defined here\n", from.c_str()); return NOT_SET_UP; }
        if (!taken.empty()) { printf("pitstop: %s is already used, in %s. Nothing was changed\n", to.c_str(), taken.c_str()); return NOT_SET_UP; }
        if (owners.size() > 1 && !all) { printf("pitstop: %zu different things are called %s. Nothing was changed\n", owners.size(), from.c_str()); for (auto& [o, w] : owners) printf("  %s\n", w.c_str()); printf("`pitstop rename %s %s --all` renames all of them\n", from.c_str(), to.c_str()); return NOT_SET_UP; }
        vector<std::pair<const Source*, string>> edits;
        for (auto& f : all_) {
            string s; size_t at = 0, n = 0; each_name(f.code, from, [&](size_t i) { s += f.text.substr(at, i - at) + to; at = i + from.size(); n++; });
            size_t m = 0; each_name(f.text, from, [&](size_t i) { if (f.code[i] == ' ') { m++; if (text_at.size() < 200) text_at += (text_at.empty() ? "" : ", ") + f.rel + ":" + std::to_string(f.line_of(i)); } }); texts += m;
            if (n) { edits.push_back({&f, s + f.text.substr(at)}); places += n; files++; }
        }
        std::error_code ec; fs::remove_all(home / "undo", ec); if (!fs::exists(home / ".gitignore", ec)) write_file(home / ".gitignore", "*\n");
        for (auto& [f, s] : edits) write_file(home / "undo" / f->rel, f->text);      // stays there if this is interrupted
        for (auto& [f, s] : edits) write_file(f->path, s);
        printf("pitstop: renamed %s to %s in %s, %s\n", from.c_str(), to.c_str(), plural(places, "place").c_str(), plural(files, "file").c_str()); fflush(stdout);
        all = false; int code = check();
        if (code == BUILD_FAILED || code == NOT_SET_UP || (code == TESTS_FAILED && !only_old)) { for (auto& [f, s] : edits) write_file(f->path, f->text); printf("pitstop: that did not work, so every file is back as it was\n"); return code; }
        if (texts) printf("not changed: %s in comments and strings (%s)\n", plural(texts, "mention").c_str(), text_at.c_str());
        return code;
    }

    // ---------------------------------------------------------------- what changed since the tests last passed
    std::map<string, string> stamps() {
        std::map<string, string> m; std::error_code ec; walk(root, [&](const fs::path& p) { if (is_source(p)) m[rep.rel(p.string())] = std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()); }); return m;
    }
    fs::path kept(const string& rel) const { return home / "good" / (hash_bytes(rel).str() + ".txt"); }
    std::map<string, string> good_stamps() { std::map<string, string> m; for (auto& l : split(read_file(home / "good" / "files"), '\n')) if (size_t t = l.rfind('\t'); t != l.npos) m[l.substr(0, t)] = l.substr(t + 1); return m; }
    void remember(const std::map<string, string>& before, const vector<const Test*>& bad) {
        auto old = good_stamps(), now_ = stamps(); string s, b; std::error_code ec; fs::create_directories(home / "good", ec);
        for (auto& [f, t] : now_) { auto o = old.find(f); bool same = o != old.end() && o->second == t; auto was = before.find(f); if (!same && was != before.end() && was->second == t) { fs::copy_file(root / f, kept(f), fs::copy_options::overwrite_existing, ec); same = !ec; } if (same) s += f + "\t" + t + "\n"; else if (o != old.end()) s += f + "\t" + o->second + "\n"; }
        for (auto& [f, t] : old) if (!now_.count(f)) fs::remove(kept(f), ec);
        for (auto* t : bad) b += t->name + "\n";
        write_file(home / "good" / "files", s); write_file(home / "good" / "failing", b);
    }
    string since_good() {
        auto old = good_stamps(), now_ = stamps(); if (old.empty()) return ""; string out; size_t n = 0, more = 0, most = full ? 1000 : 6;
        for (auto& [f, t] : now_) {
            auto o = old.find(f); if (o != old.end() && o->second == t) continue;
            if (o == old.end()) { if (n++ < most) out += "  " + f + " is new\n"; else more++; continue; }
            Source s; s.rel = f; s.text = read_file(root / f); s.split_lines(); s.items = Outline(s.text).items; string was = read_file(kept(f)); if (was == s.text) continue;
            string last; for (auto& h : differences(split(was, '\n'), split(s.text, '\n'))) {
                bool blank = true; for (auto* v : {&h.old, &h.now}) for (auto& l : *v) blank = blank && trim(l).empty(); if (blank) continue;
                if (n++ >= most) { more++; continue; }
                out += "  " + place(s, h.line) + "\n"; if (h.old.size() + h.now.size() <= 6) { for (auto& l : h.old) out += "    - " + clip(trim(l), 140) + "\n"; for (auto& l : h.now) out += "    + " + clip(trim(l), 140) + "\n"; }
            }
        }
        for (auto& [f, t] : old) if (!now_.count(f)) { if (n++ < most) out += "  " + f + " is gone\n"; else more++; }
        if (more) out += "  + " + std::to_string(more) + " more\n";
        return out;
    }

    // ---------------------------------------------------------------- called by the agent itself
    int hook(const string& self) {
        string in(std::istreambuf_iterator<char>(std::cin), {}); Json j = Json::parse(in); string ev = lower(j["hook_event_name"].text), dir = j["cwd"].text; std::error_code ec;
        if (dir.empty() && !j["workspace_roots"].items.empty()) dir = j["workspace_roots"].items[0].text;
        if (kWindows && dir.size() > 2 && dir[0] == '/' && dir[2] == ':') dir = dir.substr(1);
        if (!dir.empty()) fs::current_path(dir, ec);
        string who = j["conversation_id"].text + j["session_id"].text + j["agent_id"].text;
        if (ev == "pretooluse" || ev == "beforetool") {
            string to, cmd = instead_of(j["tool_input"]["command"].text, to); if (cmd.empty()) return OK;
            if (!to.empty()) fs::current_path(to, ec);
            if (ec || !locate()) return OK;
            Json input = j["tool_input"]; field(input, "command", Json::Str).text = cmd;
            printf("{\"hookSpecificOutput\":{\"hookEventName\":%s,\"%s\":%s}}\n", escape(j["hook_event_name"].text).c_str(), ev == "beforetool" ? "tool_input" : "updatedInput", to_text(input).c_str()); return OK;
        }
        if (!locate()) return OK;
        fs::path mark = home / "edited" / hash_bytes(who).str();
        if (ev == "posttooluse" || ev == "aftertool") {
            string f = j["tool_input"]["file_path"].text; if (!f.empty() && !is_source(f)) return OK;
            if (!fs::exists(home / ".gitignore", ec)) write_file(home / ".gitignore", "*\n");
            note_project(root); write_file(mark, ""); return OK;
        }
        // The agent wants to finish. Hold it once, and only for code that it changed itself.
        if (!fs::exists(mark, ec)) return OK;
        fs::remove(mark, ec);
        if (j["stop_hook_active"].text == "true" || atof(j["loop_count"].text.c_str()) > 0) return OK;
        auto answer = [&](const string& text) {
            if (j["hook_event_name"].text == "stop") printf("{\"followup_message\":%s}\n", escape(text).c_str());
            else printf("{\"decision\":\"%s\",\"reason\":%s}\n", ev == "afteragent" ? "deny" : "block", escape(text).c_str());
            return OK;
        };
        auto s = split(read_file(home / "state"), '\n');
        if (s.size() < 2) return answer("You changed C++ code and nothing has checked it yet. Run pitstop, and finish when it prints ok.");   // the first build can be long, so it is not done here
#ifdef _WIN32
        _putenv_s("PITSTOP_RUNNING", "");
#else
        unsetenv("PITSTOP_RUNNING");
#endif
        auto r = run(quote(self), root); s = split(read_file(home / "state"), '\n');
        if (r.code == OK || r.code == NOT_SET_UP || (s.size() > 1 && s[1] == "old")) return OK;
        return answer("The code is not finished yet. This is what pitstop says now:\n\n" + r.out + "\nFix it and run pitstop again. If you cannot fix it, tell the user plainly what still fails.");
    }
    int uninit() {
        locate(); std::error_code ec; for (auto& a : kAgents) printf("%s", set_hooks(root, a, false).c_str());
        string s = read_file(root / "AGENTS.md"); size_t b = s.find(kStart), e = s.find(kEnd);
        if (b != s.npos && e != s.npos) { s.erase(b, e + strlen(kEnd) - b); s = trim(s); if (s.empty()) fs::remove(root / "AGENTS.md", ec); else write_file(root / "AGENTS.md", s + "\n"); printf("removed the instructions from AGENTS.md\n"); }
        string c = read_file(root / "CLAUDE.md"); if (!fs::exists(root / "AGENTS.md", ec) && trim(c) == "@AGENTS.md") fs::remove(root / "CLAUDE.md", ec);
        fs::remove_all(home, ec); printf("pitstop: gone from this project\n"); return OK;
    }
    static constexpr const char *kStart = "<!-- pitstop:start -->", *kEnd = "<!-- pitstop:end -->";
    int init() {
        bool ready = locate(); std::error_code ec;
        if (!ready) {
            string sln, build_cmd = "";
            for (auto& f : fs::directory_iterator(root, ec)) if (auto e = f.path().extension(); e == ".sln" || e == ".slnx") sln = f.path().filename().string();
            if (!sln.empty()) build_cmd = "msbuild " + quote(sln) + " /m /v:m /nologo /p:Configuration=Debug /p:Platform=x64";
            write_file(root / ".pitstop.conf", "# The command that builds the project, run from this folder.\nbuild = " + build_cmd + "\n\n# The test programs it produces. * matches anything. Repeat the line for more.\ntests = *Debug/*test*.exe\ntests = *Debug/*Test*.exe\n");
            printf("pitstop: wrote .pitstop.conf%s\n", sln.empty() ? ", fill in `build` and `tests`" : ", check `build` and `tests`");
        }
        // Short on purpose. Agents know how to fix errors and write tests; they cannot know that this program exists.
        // Everything else is said by pitstop itself, at the moment it matters.
        string a = "<!-- pitstop:start -->\nAfter editing C++ code, run `pitstop` instead of the compiler or the tests. The work is done when it prints `ok`.\n\n"
            "- `pitstop check --asan` also finds memory bugs.\n- `pitstop show <name>` prints a function, its callers and what it uses. It also takes text from the screen or a log. `pitstop map <file>` lists a file.\n- `pitstop rename <old> <new>` changes a name everywhere and checks the result.\n"
            "- A bug fix comes with a test that fails without it. Never weaken a test to make it pass.\n<!-- pitstop:end -->\n";
        string s = read_file(root / "AGENTS.md"); size_t b = s.find(kStart), e = s.find(kEnd);
        if (b != s.npos && e != s.npos) s.replace(b, e + strlen(kEnd) + (s[e + strlen(kEnd)] == '\n') - b, a); else s += (s.empty() ? "" : "\n") + a;
        write_file(root / "AGENTS.md", s); printf("pitstop: wrote the instructions for coding agents to AGENTS.md\n");
        string cl = read_file(root / "CLAUDE.md"); if (!has(cl, "AGENTS.md")) { write_file(root / "CLAUDE.md", "@AGENTS.md\n" + (cl.empty() ? "" : "\n" + cl)); printf("pitstop: CLAUDE.md now includes it\n"); }
        bool none = true; for (auto& g : kAgents) none = none && !fs::exists(root / g.sign, ec);
        for (auto& g : kAgents) if (fs::exists(root / g.sign, ec) || (none && &g == kAgents)) printf("pitstop: %s", set_hooks(root, g, true).c_str());
        return OK;
    }
};

#include "serve.h"

int main(int argc, char** argv) {
    Pitstop t; string cmd = "check", what, to, self = argv[0]; bool named = false;
    if (self.find_first_of("/\\") != self.npos) self = fs::absolute(self).string();
    for (int i = 1; i < argc; i++) {
        string a = argv[i];
        if (a == "--asan") t.asan = true; else if (a == "--all") t.all = true; else if (a == "--full") t.full = true;
        else if (a == "--version") { printf("pitstop %s\n", VERSION); return OK; }
        else if (!named && std::set<string>{"check", "init", "uninit", "map", "find", "show", "rename", "hook", "galaxy", "serve", "plugin"}.count(a)) { cmd = a; named = true; }
        else if ((cmd == "map" || cmd == "find" || cmd == "show" || cmd == "rename") && what.empty() && a[0] != '-') what = a;
        else if (cmd == "rename" && to.empty() && a[0] != '-') to = a;
        else if (cmd == "show" && a[0] != '-') what += " " + a;
        else {
            printf("pitstop %s: tells a coding agent whether its C++ edit is good\n\n"
                "  pitstop                 build, then run only the tests the edit reached\n  pitstop check --asan    the same, looking for memory bugs\n"
                "  pitstop check --all     run every test again\n  pitstop check --full    print every error\n"
                "  pitstop map             a short tour of the project\n  pitstop map <file>      what is in a file, with line numbers\n  pitstop find <name>     where something is defined and used\n"
                "  pitstop show <name>     a function with its callers and what it uses; also finds text, such as an error message\n  pitstop rename <a> <b>  change a name everywhere, check, and undo it if that breaks something\n"
                "  pitstop init            connect the coding agents of this project\n  pitstop uninit          undo that\n"
                "  pitstop plugin          add the live map to the ChatGPT app on this computer\n  pitstop galaxy          make the file that opens the map of this project there\n", VERSION);
            return a == "--help" || a == "-h" ? OK : NOT_SET_UP;
        }
    }
    if (cmd == "map") { t.locate(); printf("%s", (what.empty() ? t.map() : t.map_file(what)).c_str()); return OK; }
    if (cmd == "find") { t.locate(); printf("%s", t.find(what).c_str()); return OK; }
    if (cmd == "show") { t.locate(); tell(t.home, "{\"look\":" + escape(what) + "}"); printf("%s", t.show(what).c_str()); return OK; }
    if (cmd == "serve") return Serve().run();
    if (cmd == "plugin") return add_plugin(self.find_first_of("/\\") == self.npos ? fs::path(find_program(self)) : fs::path(self));
    if (cmd == "galaxy") {      // the file that ChatGPT opens beside the chat; the map itself is always read fresh
        t.locate(); Galaxy g(t.sources()); note_project(t.root); string name = t.root.filename().string();
        if (t.full) { printf("{\"v\":1,\"name\":%s,%s}\n", escape(name).c_str(), g.json().c_str()); return OK; }
        write_file(t.root / (name + ".galaxy"), "{\"pitstop\":\"galaxy\"}\n");
        printf("pitstop: %s in %s on the map\nopen %s in ChatGPT to see it, after `pitstop plugin`\n", plural(g.fns.size(), "function").c_str(), plural(g.files.size(), "file").c_str(), (name + ".galaxy").c_str()); return OK;
    }
    if (cmd == "rename") { if (!t.locate()) return t.check(); return t.rename(what, to); }
    return cmd == "init" ? t.init() : cmd == "uninit" ? t.uninit() : cmd == "hook" ? t.hook(self) : t.check();
}
