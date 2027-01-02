// Pitstop: one command that tells a coding agent whether its edit is good, in C++, C#, Python, JavaScript, TypeScript and Luau.
#include "agents.h"
#include "dotnet.h"
#include "explore.h"
#include "galaxy.h"
#include "help.h"
#include "release.h"
#include "report.h"
#include "js_tests.h"
#include <atomic>
#include <iostream>

constexpr const char* VERSION = "0.6.0";
constexpr int OK = 0, BUILD_FAILED = 1, TESTS_FAILED = 2, NOT_SET_UP = 3;

static string secs(double s) { char b[32]; snprintf(b, 32, "%.1fs", s); return b; }
static string plural(size_t n, const char* w) { return std::to_string(n) + " " + w + (n == 1 ? "" : "s"); }

struct Config {
    std::multimap<string, string> kv;
    string get(const string& k, const string& d = "") const { auto i = kv.find(k); return i == kv.end() ? d : i->second; }
    vector<string> all(const string& k) const { vector<string> v; for (auto [a, b] = kv.equal_range(k); a != b; ++a) v.push_back(a->second); return v; }
    // Without the remark that may follow it: `ahead = off    # like this`.
    static string plain(const string& v) { char q = 0; for (size_t i = 0; i < v.size(); i++) { if (q) { if (v[i] == q) q = 0; } else if (v[i] == '"' || v[i] == '\'') q = v[i]; else if (v[i] == '#' && (!i || isspace((unsigned char)v[i - 1]))) return v.substr(0, i); } return v; }
    void load(const fs::path& p) {
        for (auto& l : split(read_file(p), '\n')) { string t = trim(l); size_t e = t.find('='); if (!t.empty() && t[0] != '#' && e != t.npos) kv.emplace(trim(t.substr(0, e)), trim(plain(t.substr(e + 1)))); }
    }
};

// ---------------------------------------------------------------- what is on disk
static bool is_project(const fs::path& p) { string e = lower(p.extension().string()); return e == ".csproj" || e == ".vbproj" || e == ".fsproj"; }
// A program that was packed for customers, with copies of the scripts in it: by Electron, PyInstaller or Nuitka. Also a whole Python beside the code.
static bool finished_program(const fs::path& p, const string& name, const string& low) {
    std::error_code ec; auto in = [&](const char* f) { return fs::exists(p / f, ec); };
    if (low.ends_with("-unpacked") || has(low, "-win32-") || has(low, "-linux-") || has(low, "-darwin-")) return in("resources") || in("LICENSES.chromium.html");
    if (low.starts_with("release") || low.starts_with("dist") || low.starts_with("out") || low.starts_with("build")) if (in("builder-debug.yml") || in("builder-effective-config.yaml")) return true;
    if (low == "dist" || low == "build") for (fs::directory_iterator i(p.parent_path(), ec), e; !ec && i != e; i.increment(ec)) if (i->path().extension() == ".spec") return true;
    for (const char* e : {".build", ".dist", ".onefile-build"}) if (name.ends_with(e) && fs::exists(p.parent_path() / (name.substr(0, name.size() - string(e).size()) + ".py"), ec)) return true;
    return (low == "lib" || low.starts_with("python3")) && in("os.py") && in("abc.py");
}
static bool skip_dir(const fs::path& p) {
    static const std::set<string> no = {".git", ".vs", ".pitstop", "node_modules", ".idea", ".vscode", ".cache", "TestResults", "__pycache__", ".venv", ".tox", ".nox", ".mypy_cache", ".pytest_cache", ".ruff_cache", "site-packages", ".next", ".nuxt", ".svelte-kit", ".turbo", ".parcel-cache", "bower_components", ".yarn", ".pnpm-store", "_Index"}; std::error_code ec; string n = p.filename().string(), l = lower(n);
    if (no.count(n) || fs::exists(p / "CMakeCache.txt", ec) || fs::exists(p / "build.ninja", ec) || fs::exists(p / "pyvenv.cfg", ec) || n.ends_with(".egg-info")) return true;
    if (l == "dist" || l == "build" || l == "out" || l == "coverage" || l == "htmlcov") for (const char* f : {"package.json", "pyproject.toml", "setup.py", "tsconfig.json"}) if (fs::exists(p.parent_path() / f, ec)) return true;       // what these tools make
    if (finished_program(p, n, l)) return true;
    if (l == "bin" || l == "obj") { for (fs::directory_iterator i(p.parent_path(), ec), e; !ec && i != e; i.increment(ec)) if (is_project(i->path())) return true; return fs::exists(p / "project.assets.json", ec); }
    return l == "artifacts" && fs::is_directory(p / "obj", ec);       // what dotnet builds
}
template <class F> static void walk(const fs::path& dir, F each, bool all = false) {
    std::error_code ec;
    for (fs::recursive_directory_iterator i(dir, fs::directory_options::skip_permission_denied, ec), e; !ec && i != e; i.increment(ec)) {
        if (i->is_directory(ec)) { if (!all && skip_dir(i->path())) i.disable_recursion_pending(); }
        else if (i->is_regular_file(ec)) each(i->path());
    }
}
static bool is_source(const fs::path& p) {
    static const std::set<string> x = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".tpp", ".cppm", ".ixx", ".cmake", ".cs"};
    return x.count(lower(p.extension().string())) || p.filename() == "CMakeLists.txt" || script_file(p);
}
static bool is_code(const fs::path& p) {
    static const std::set<string> x = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".tpp", ".cppm", ".ixx", ".cmake", ".rc", ".cs", ".csproj", ".vb", ".vbproj", ".fs", ".fsproj", ".xaml", ".axaml", ".resx", ".razor", ".cshtml", ".ruleset", ".snk", ".natvis", ".sln", ".slnx", ".vcxproj", ".filters", ".user", ".props", ".targets",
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
        string d = read_file(p); if (names_id == "net") d = without_marks(std::move(d)); Entry e{stamp, hash_bytes(d), ""};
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

template <class F> static void together(size_t n, size_t most, F f) {       // f(0) ... f(n - 1), several at a time
    std::atomic<size_t> next{0}; vector<std::thread> t; auto work = [&] { for (size_t i; (i = next++) < n;) f(i); };
    for (size_t k = 1; k < std::min(n, most); k++) t.emplace_back(work);
    work(); for (auto& x : t) x.join();
}

// ---------------------------------------------------------------- the check
struct Pitstop {
    fs::path root, home, build; Config cfg; Reporter rep; bool asan = false, all = false, full = false, again = false, only_old = false; string cmake, ctest, dotnet, mode, target;      // target: the solution or project that dotnet builds

    bool locate() {
        if (!home.empty()) return true;      // rename looks for the project before the check does
        std::error_code ec; fs::path p = fs::current_path(), cm, net, near, script; bool apart = false;      // a C# solution of its own inside a larger CMake project
        for (fs::path d = p;; d = d.parent_path()) {
            if (fs::exists(d / ".pitstop.conf", ec)) { root = d; break; }
            if (fs::exists(d / "CMakeLists.txt", ec)) {
                cm = d;     // in a subfolder keep climbing, but a project you stand in is the one you mean
                if (d == p && has(lower(read_file(d / "CMakeLists.txt")), "project(")) { root = d; break; }
            }
            if (bool git = fs::exists(d / ".git", ec); git || d == d.parent_path()) { root = apart && !cm.empty() ? net : !cm.empty() ? cm : git ? d : !net.empty() ? net : !near.empty() ? near : !script.empty() ? script : p; break; }
            if (script.empty()) for (const char* f : {"package.json", "pyproject.toml", "setup.py", "setup.cfg", "requirements.txt", "pytest.ini", "tox.ini", "default.project.json", "tsconfig.json", "deno.json", "wally.toml", ".luaurc"}) if (fs::exists(d / f, ec)) { script = d; break; }
            for (fs::directory_iterator i(d, ec), e; !ec && i != e; i.increment(ec)) { string x = lower(i->path().extension().string()); if (net.empty() && (x == ".sln" || x == ".slnx")) { net = d; string t = lower(read_file(i->path())); apart = cm.empty() && has(t, ".csproj") && !has(t, ".vcxproj"); } if (near.empty() && x == ".csproj") near = d; }
        }
        const char* o = getenv("PITSTOP_RUNNING"); string outer = o ? o : "";
        auto take = [&] {
            again = has(outer, "|" + root.string() + "|"); put_env("PITSTOP_RUNNING", outer + "|" + root.string() + "|");
            cfg = {}; cfg.load(root / ".pitstop.conf"); home = root / ".pitstop"; rep.root = root; build = home / (asan ? "asan" : "build");
            mode = !cfg.get("build").empty() ? "custom" : fs::exists(root / cfg.get("source", ".") / "CMakeLists.txt", ec) ? "cmake" : !(target = net_target()).empty() ? "dotnet" : has_scripts() ? "scripts" : "";
        };
        take();
        // Scripts with a project file of their own inside a C++ or C# project: whoever stands in that folder means them.
        if ((mode == "cmake" || mode == "dotnet") && root != p && cm != p && net != p && near != p) for (const char* f : {"package.json", "pyproject.toml", "setup.py", "default.project.json"}) if (fs::exists(p / f, ec)) { fs::path was = root; root = p; if (has_scripts()) take(); else root = was; break; }
        return !mode.empty();
    }
    bool has_scripts() const {
        std::error_code ec; size_t n = 0; for (fs::recursive_directory_iterator i(root, fs::directory_options::skip_permission_denied, ec), e; !ec && i != e && n < 20000; i.increment(ec), n++) if (i->is_directory(ec)) { if (skip_dir(i->path()) || i.depth() > 8) i.disable_recursion_pending(); } else if (script_file(i->path())) return true; return false;
    }
    // The solution, else the one project, else a small file that names them all. Nothing when Visual Studio has to
    // build it: for C++ in the same solution and for projects in the old format.
    string net_target() {
        if (string s = cfg.get("solution"); !s.empty()) return (root / s).lexically_normal().string();
        vector<fs::path> sln, proj; walk(root, [&](const fs::path& p) { string e = lower(p.extension().string()); if (e == ".sln" || e == ".slnx") sln.push_back(p); else if (is_project(p)) proj.push_back(p); });
        if (proj.empty()) return ""; for (auto& p : proj) { string t = read_file(p); if (!has(t, "Sdk=") && !has(t, "<Sdk ")) return ""; }
        auto deep = [](const fs::path& p) { return std::distance(p.begin(), p.end()); }; std::sort(sln.begin(), sln.end(), [&](auto& a, auto& b) { return deep(a) != deep(b) ? deep(a) < deep(b) : a < b; });
        for (auto& p : sln) { string t = lower(read_file(p)); if (has(t, ".vcxproj")) return ""; if (has(t, "proj")) return p.string(); }
        if (proj.size() == 1) return proj[0].string(); string t = "<Project DefaultTargets=\"Build\">\n  <ItemGroup>\n"; std::sort(proj.begin(), proj.end());
        for (auto& p : proj) t += "    <One Include=\"" + p.string() + "\" />\n"; t += "  </ItemGroup>\n  <Target Name=\"Restore\"><MSBuild Projects=\"@(One)\" Targets=\"Restore\" /></Target>\n  <Target Name=\"Build\"><MSBuild Projects=\"@(One)\" Targets=\"Build\" BuildInParallel=\"true\" /></Target>\n</Project>\n";
        fs::path f = home / "all.proj"; if (read_file(f) != t) write_file(f, t); return f.string();
    }
    static void put_env(const string& k, const string& v) {
#ifdef _WIN32
        _putenv_s(k.c_str(), v.c_str());
#else
        if (v.empty()) unsetenv(k.c_str()); else setenv(k.c_str(), v.c_str(), 1);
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
        write_file(home / "last.log", out); auto e = rep.errors(out); if (!e.empty() && !has(what, "CONFIGURE")) { auto all_ = sources(); Help h(all_); std::set<string> said; for (size_t i = 0; i < e.size() && i < (full ? 1000 : 8); i++) if (string t = h.about(e[i], root); !t.empty() && said.insert(t).second) e[i].help = t; }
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
            "  if(APPLE)\n    add_link_options(-Wl,-dead_strip)\n  else()\n    add_link_options(-Wl,--gc-sections)\n  endif()\n  if(MINGW)\n    add_link_options(-Wl,--no-insert-timestamp)\n  endif()\nendif()\n"
            "if(NOT MSVC AND NOT APPLE AND NOT MINGW AND NOT CMAKE_VERSION VERSION_LESS 3.18)\n  get_property(l GLOBAL PROPERTY ENABLED_LANGUAGES)\n  if(CXX IN_LIST l)\n    include(CheckLinkerFlag)\n    check_linker_flag(CXX -fuse-ld=mold PITSTOP_MOLD)\n    if(PITSTOP_MOLD)\n      add_link_options(-fuse-ld=mold)\n    else()\n      check_linker_flag(CXX -fuse-ld=lld PITSTOP_LLD)\n      if(PITSTOP_LLD)\n        add_link_options(-fuse-ld=lld)\n      endif()\n    endif()\n  endif()\nendif()\n"
            "if(NOT CMAKE_CXX_COMPILER_LAUNCHER)\n  find_program(PITSTOP_CCACHE ccache)\n  if(PITSTOP_CCACHE)\n    set(CMAKE_C_COMPILER_LAUNCHER ${PITSTOP_CCACHE})\n    set(CMAKE_CXX_COMPILER_LAUNCHER ${PITSTOP_CCACHE})\n  endif()\nendif()\n";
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

    string find_dotnet() const {
        std::error_code ec; const char* r = getenv("DOTNET_ROOT"); const char* exe = kWindows ? "dotnet.exe" : "dotnet"; if (string p = find_program("dotnet"); !p.empty()) return p;
        for (const fs::path& p : {r ? fs::path(r) : fs::path(), fs::path("C:/Program Files/dotnet"), user_dir(".dotnet"), fs::path("/usr/share/dotnet"), fs::path("/usr/local/share/dotnet")}) if (!p.empty() && fs::exists(p / exe, ec)) return (p / exe).make_preferred().string(); return "";
    }
    // Into a folder of its own, so that a running copy of the program never holds a file that the build has to write.
    Result net_build(const string& config, const fs::path& to, const string& jobs, bool strict) {
        put_env("DOTNET_CLI_TELEMETRY_OPTOUT", "1"); put_env("DOTNET_NOLOGO", "1"); put_env("DOTNET_CLI_UI_LANGUAGE", "en"); put_env("VSLANG", "1033");
        string projects, id; walk(root, [&](const fs::path& p) { string e = lower(p.extension().string()), n = lower(p.filename().string()); if (is_project(p) || e == ".props" || e == ".targets" || e == ".sln" || e == ".slnx" || e == ".editorconfig" || e == ".globalconfig" || n == ".editorconfig" || n == "nuget.config" || n == "global.json" || n == "packages.lock.json") projects += rep.rel(p.string()) + "\n" + read_file(p); });
        string c = quote(dotnet) + " build " + quote(target) + " -c " + config + " --nologo -v q " + quote("-clp:ErrorsOnly;NoSummary") + " -p:IncludeSourceRevisionInInformationalVersion=false --artifacts-path " + quote(to.string()) + " -m:" + jobs;
        string a = lower(cfg.get("analyzers")); if (!strict && (a == "off" || (a != "on" && !analyzers_matter(projects)))) c += " -p:RunAnalyzers=false"; for (auto& x : cfg.all("dotnet")) c += " " + x;
        id = hash_bytes(c + projects).str(); bool same = read_file(to / "restored") == id; if (!same) printf("%s", fs::exists(to / "bin") ? "" : "pitstop: first build, later ones are faster\n");
        auto r = run(c + (same ? " --no-restore" : ""), root); if (r.code && same) r = run(c, root); if (!r.code) write_file(to / "restored", id); return r;
    }
    // By size and time, every file that the build may read. What a build writes beside the code does not count.
    string inputs(const std::set<fs::path>& also) {
        static const std::set<string> made = {".o", ".obj", ".a", ".lib", ".pdb", ".ilk", ".exe", ".dll", ".so", ".log", ".tlog", ".idb", ".pch", ".ipch", ".res", ".exp", ".recipe", ".lastbuildstate", ".iobj", ".ipdb", ".ifc", ".sarif", ".cache", ".trx", ".md", ".galaxy"};
        string o; std::error_code ec; auto add = [&](const fs::path& p) { if (!made.count(lower(p.extension().string())) && !(p.extension().empty() && !kWindows && (fs::status(p, ec).permissions() & fs::perms::owner_exec) != fs::perms::none)) o += p.string() + "\t" + std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()) + "\n"; };
        walk(root, add); for (auto& d : also) if (!(slashes(root.string()) + "/").starts_with(slashes(d.string()) + "/")) walk(d, add); else for (auto& f : fs::directory_iterator(d, ec)) if (f.is_regular_file(ec)) add(f.path());
        return hash_bytes(o).str();
    }

    // One thing to run: a test that CTest knows, a program, or the tests of one C# project.
    struct Test { int index; string name; Hash key; bool cacheable = true; fs::path program; NetTests net; string command, place; vector<string> env; };      // the last three: how to start it without CTest, when that is simple
    struct Failure { string name, how, text; };      // how: failed, timed out ...

    // The project's data files. A test may read any of them, so a changed one runs every test.
    // That includes the folders outside the project that its code comes from, such as ../shared.
    std::set<fs::path> outside(const vector<string>& want) {
        std::set<fs::path> dirs; std::error_code ec; string r = slashes(root.string()) + "/";
        auto add = [&](const fs::path& f) { fs::path d = fs::is_directory(f, ec) ? f : f.parent_path(); if (fs::is_directory(d, ec) && !(slashes(d.string()) + "/").starts_with(r)) dirs.insert(d); };
        for (auto& w : want) if (w.starts_with("..") || fs::path(w).is_absolute()) { fs::path p = (root / w.substr(0, w.find('*'))).lexically_normal(); if (!p.has_filename()) p = p.parent_path(); add(p); }
        if (!want.empty()) return dirs;
        Json db = Json::parse(read_file(build / "compile_commands.json")); for (auto& c : db.items) add(fs::path(c["file"].text).lexically_normal());
        if (mode != "cmake") walk(root, [&](const fs::path& p) {
            if (lower(p.extension().string()) != ".vcxproj" && !is_project(p)) return;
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
    vector<Test> list(Files& files, string& changed, const string& c, const vector<NetTests>& net) {
        struct One { string name, id; vector<fs::path> start; fs::path program; string command, place; vector<string> env; }; vector<One> ones; vector<Test> v; std::error_code ec; string data;
        if (mode == "cmake") {
            auto r = run(quote(ctest) + " --test-dir " + quote(build.string()) + c + " --show-only=json-v1"); size_t b = r.out.find('{'); if (b == r.out.npos) return v;
            Json j = Json::parse(string_view(r.out).substr(b)); for (auto& t : j["tests"].items) {
                One o{t["name"].text, t["command"].dump() + t["properties"].dump(), {}, {}, "", "", {}}; for (auto& a : t["command"].items) { fs::path p = a.text; if (p.is_absolute() && fs::is_regular_file(p, ec)) o.start.push_back(p); } if (!t["command"].items.empty()) o.program = t["command"].items[0].text;
                bool simple = o.start.size() == 1 && o.start[0] == o.program; for (auto& p : t["properties"].items) { string n = p["name"].text; if (n == "WORKING_DIRECTORY") o.place = p["value"].text; else if (n == "ENVIRONMENT") for (auto& e : p["value"].items) o.env.push_back(e.text); else if (n != "LABELS" && n != "TIMEOUT" && n != "COST") simple = false; }
                if (simple) for (auto& a : t["command"].items) o.command += (o.command.empty() ? "" : " ") + quote(a.text); ones.push_back(o);
            }
        } else for (auto& p : programs()) if (lower(p.extension().string()) != ".dll") ones.push_back({rep.rel(p.string()), "", {p}, p, quote(p.string()), root.string(), {}});
        if (ones.empty() && net.empty()) return v;
        data = data_id(files, changed); int idx = 0; auto always = cfg.all("always");
        if (!ones.empty()) {
            std::set<string> tests; for (auto& o : ones) tests.insert(o.program.lexically_normal().string());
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
            for (auto& o : ones) {
                Test x{++idx, o.name, {}, true, o.program, {}, o.command, o.place, o.env}; string k = string(VERSION) + data + o.name + o.id; std::set<string> seen; auto todo = o.start;
                if (todo.empty()) x.cacheable = false;
                while (!todo.empty()) {
                    fs::path p = todo.back(); todo.pop_back(); if (!seen.insert(p.string()).second) continue;
                    auto e = files.get(p, &names, id); k += p.filename().string() + e.hash.str();
                    for (auto& n : split(e.refs, '|')) if (!n.empty()) for (auto [a, z] = bins.equal_range(n); a != z; ++a) todo.push_back(a->second);
                }
                for (auto& g : always) if (glob(g, x.name)) x.cacheable = false;
                x.key = hash_bytes(k); v.push_back(x);
            }
        }
        // All that lies beside a C# test, which is all that its project uses. Programs of other projects count when it names them.
        std::map<string, fs::path> mains; if (!net.empty()) walk(mode == "dotnet" ? home / "net" / "bin" : root, [&](const fs::path& p) { string n = p.filename().string(); if (n.ends_with(".runtimeconfig.json")) mains.insert({n.substr(0, n.size() - 19) + ".exe", p.parent_path()}), mains.insert({n.substr(0, n.size() - 19) + ".dll", p.parent_path()}); }, true);
        vector<string> names; string id = "refs"; for (auto& [n, d] : mains) { names.push_back(n); id += n; } id = hash_bytes(id).str().substr(0, 8);
        for (auto& n : net) {
            Test x{++idx, n.name, {}, true, n.dll, n, "", "", {}}; string k = string(VERSION) + data + n.name + n.framework; std::set<fs::path> dirs = {n.dll.parent_path()};
            for (auto& q : split(files.get(n.dll, &names, id).refs, '|')) if (!q.empty() && q != n.name + ".dll" && q != n.name + ".exe") dirs.insert(mains[q]);
            for (auto& d : dirs) { std::map<string, string> of; for (fs::recursive_directory_iterator i(d, ec), e; !ec && i != e; i.increment(ec)) { string f = i->path().filename().string(), x_ = lower(i->path().extension().string()); if (i->is_directory(ec)) { if (f == "TestResults") i.disable_recursion_pending(); continue; } if (x_ == ".pdb" || x_ == ".trx" || x_ == ".log" || (x_ == ".xml" && fs::exists(fs::path(i->path()).replace_extension(".dll"), ec))) continue; of[i->path().lexically_relative(d).generic_string()] = files.get(i->path(), nullptr, "net").hash.str(); } for (auto& [f, h] : of) k += f + h; }
            for (auto& g : always) if (glob(g, x.name)) x.cacheable = false;
            x.key = hash_bytes(k); v.push_back(x);
        }
        return v;
    }
    vector<fs::path> programs() {       // that `tests` in .pitstop.conf names
        vector<fs::path> v; auto want = cfg.all("tests"); walk(root, [&](const fs::path& p) { string f = rep.rel(p.string()); for (auto& g : want) if (glob(slashes(g), f)) { v.push_back(p); break; } }, true); std::sort(v.begin(), v.end()); return v;
    }

    // ---------------------------------------------------------------- running them
    struct Did { bool ran = false, twice = false; size_t total = 1; double secs = 0; vector<Failure> bad; vector<std::pair<double, string>> times; };
    string log;
    std::map<int, Did> run_tests(vector<const Test*> todo, const string& c, const string& jobs) {
        std::map<int, Did> did; log.clear(); string limit = cfg.get("timeout", "120"), parts; const auto every = todo;
        std::map<string, double> was; for (auto& l : split(read_file(home / "times"), '\n')) if (size_t p = l.rfind('\t'); p != l.npos && !has(l, " > ")) was[l.substr(0, p)] = atof(l.c_str() + p + 1); double fair = 0; for (auto* t : todo) fair += was[t->name]; fair /= std::max(1, atoi(jobs.c_str()));      // what each core would have to do if all could share the work
        std::erase_if(todo, [&](auto* t) { Did d; double w = was[t->name]; if (w < 6 || w < fair * 1.3 || !in_parts(*t, w, atoi(jobs.c_str()), atof(limit.c_str()), d, parts)) return false; did[t->index] = d; return true; });
        if (todo.empty()) {}
        else if (mode == "cmake") {
            string pick = std::to_string(todo[0]->index) + "," + std::to_string(todo[0]->index) + ",1"; for (auto* t : todo) pick += "," + std::to_string(t->index);
            write_file(build / "pick", pick + ",");   // CTest drops the last number without it
            auto r = run(quote(ctest) + " --test-dir " + quote(build.string()) + c + " -I " + quote((build / "pick").string()) + " -j " + jobs + " --output-on-failure --timeout " + limit); log = r.out;
            // "  3/40 Test  #17: name ....***Failed  0.01 sec", then the output of a failed test
            std::map<int, string> state; int cur = 0; std::map<int, const Test*> by; for (auto* t : todo) by[t->index] = t;
            for (auto& l : split(r.out, '\n')) {
                string t = trim(l); size_t p = t.find(" Test "), h = t.find('#'), q = h == t.npos ? h : t.find(": ", h);
                if (p != t.npos && p < 16 && isdigit((unsigned char)t[0]) && q != t.npos && t.ends_with(" sec")) {
                    cur = atoi(t.c_str() + h + 1); size_t s = t.find("***", q); string w = t.substr(s == t.npos ? q : s + 3); auto& d = did[cur]; d.ran = true; d.secs = atof(t.c_str() + t.rfind(' ', t.size() - 5)); if (!by.count(cur)) { cur = 0; continue; }
                    state[cur] = s == t.npos && has(t, " Passed ") ? "" : s == t.npos ? "failed" : trim(w.substr(0, w.find("  "))); if (!state[cur].empty()) d.bad = {{by[cur]->name, state[cur], ""}};
                } else if (t.starts_with("Start ") && h != t.npos && h < 12) {}
                else if (has(t, "% tests passed,") || t.starts_with("The following tests")) cur = 0;
                else if (cur && !state[cur].empty()) did[cur].bad[0].text += l + "\n";
            }
        } else {
            std::mutex m; bool any = std::any_of(todo.begin(), todo.end(), [](auto* t) { return !t->net.dll.empty(); });
            together(todo.size(), any ? 3 : (size_t)std::max(1, atoi(jobs.c_str())), [&](size_t i) {
                auto& t = *todo[i]; string out; Did d = t.net.dll.empty() ? run_program(t, atof(limit.c_str()), out) : run_net(t.net, cfg.get("timeout").empty() ? 900 : atof(limit.c_str()), out);
                std::lock_guard k(m); did[t.index] = d; log += "===== " + t.name + "\n" + out + "\n";
            });
        }
        log += parts; for (auto* t : every) if (auto& d = did[t->index]; !d.ran) d.bad = {{t->name, "did not run", ""}};
        return did;
    }
    // One long Google Test program uses one core. Started several times, each time for a share of its tests, it uses
    // all of them. Tests that get into each other's way then, by a file they share, run alone from that time on.
    bool in_parts(const Test& t, double was, int cores, double limit, Did& d, string& out) {
        if (t.command.empty() || cores < 2 || cfg.get("parts") == "off" || has(read_file(home / "alone"), t.name + "\n") || std::any_of(t.env.begin(), t.env.end(), [](auto& e) { return e.starts_with("GTEST_"); }) || !has(read_file(t.program), "GTEST_TOTAL_SHARDS")) return false; size_t n = (size_t)std::min({cores, 12, (int)(was / 1.5)}); vector<Result> r(n); double t0 = now();
        string env; for (auto& e : t.env) env += (kWindows ? "set \"" + e + "\"&& " : e.substr(0, e.find('=') + 1) + quote(e.substr(e.find('=') + 1)) + " "); auto set = [](const string& k, size_t v) { return kWindows ? "set \"" + k + "=" + std::to_string(v) + "\"&& " : k + "=" + std::to_string(v) + " "; };
        std::atomic<bool> crashed{false}; together(n, n, [&](size_t i) { r[i] = run(env + set("GTEST_TOTAL_SHARDS", n) + set("GTEST_SHARD_INDEX", i) + t.command, t.place, limit, [&] { return crashed.load(); }); if (r[i].code && !has(r[i].out, "[  FAILED  ] ")) crashed = true; });
        // What failed gets a second chance without company. Only if it fails then too, the edit is to blame.
        bool good = true; std::set<string> names; for (auto& x : r) { good = good && !x.code && !x.late; for (auto& l : split(x.out, '\n')) if (l.starts_with("[  FAILED  ] ")) { string f = l.substr(13); f = f.substr(0, f.find_first_of(" ,(")); if (has(f, ".")) names.insert(f); } }
        if (!good) {
            string filter; if (!crashed && !names.empty() && names.size() <= 60) for (auto& f : names) filter += (filter.empty() ? "" : ":") + f; auto one = run(env + t.command + (filter.empty() ? "" : " " + quote("--gtest_filter=" + filter)), t.place, limit); d.ran = d.twice = true; d.secs = was;
            if (one.code) d.bad = {{t.name, one.late ? "ran longer than " + secs(limit) : "failed with exit code " + std::to_string(one.code), one.out}}; else if (filter.empty() || one.secs > was * .3) std::ofstream(home / "alone", std::ios::app | std::ios::binary) << t.name << "\n"; out += "===== " + t.name + "\n" + one.out + "\n"; return true;
        }
        d.ran = true; d.secs = was; out += "===== " + t.name + " in " + std::to_string(n) + " parts, " + secs(now() - t0) + "\n"; for (auto& x : r) out += x.out + "\n"; return true;
    }
    Did run_program(const Test& t, double limit, string& out) {
        auto r = run(quote(t.program.string()), root, limit); out = r.out; Did d; d.ran = true; d.secs = r.secs; if (r.code) d.bad = {{t.name, r.late ? "ran longer than " + secs(limit) : "failed with exit code " + std::to_string(r.code), r.out}}; return d;
    }
    Did run_net(const NetTests& t, double limit, string& out) {
        std::error_code ec; fs::path dir = t.dll.parent_path(), to = home / "results", trx = to / (t.name + "." + t.framework + ".trx"); fs::create_directories(to, ec); fs::remove(trx, ec); string run_it = quote(dotnet) + " exec " + quote(t.dll.string()), c; fs::path exe = fs::path(t.dll).replace_extension(".exe"); if (t.framework.starts_with("net4") || dotnet.empty()) run_it = quote(exe.string());
        bool v3 = fs::exists(dir / "xunit.v3.core.dll", ec), report = fs::exists(dir / "Microsoft.Testing.Extensions.TrxReport.dll", ec);
        if (!t.runs_itself) c = quote(dotnet.empty() ? "vstest.console.exe" : dotnet) + (dotnet.empty() ? " " : " vstest ") + quote(t.dll.string()) + " " + quote("--logger:trx;LogFileName=" + trx.filename().string()) + " " + quote("--ResultsDirectory:" + to.string());
        else c = run_it + (v3 ? " -noColor -noLogo -trx " + quote(trx.string()) : report ? " --report-trx --report-trx-filename " + quote(trx.filename().string()) + " --results-directory " + quote(to.string()) : " --no-ansi --output Detailed");
        auto r = run(c, dir, limit); if (t.runs_itself && v3 && !r.late && !fs::exists(trx, ec) && has(lower(r.out), "unknown option")) r = run(run_it + " --report-xunit-trx --report-xunit-trx-filename " + quote(trx.filename().string()) + " --results-directory " + quote(to.string()), dir, limit);
        out = r.out; Did d; d.ran = true; d.secs = r.secs; Ran got = read_trx(read_file(trx)); if (!got.clear) got = read_run(r.out); d.total = got.total - std::min(got.total, got.skipped); d.times = got.times;
        for (auto& [n, w] : got.failed) d.bad.push_back({n, "failed", w}); bool none = r.code == 8 || has(r.out, "Zero tests ran") || has(r.out, "No test is available");
        if (d.bad.empty() && (r.late || (r.code && !none))) { string tail; for (auto& l : split(Reporter::tail(r.out, 400), '\n')) if (!has(l, "Discover") && !has(l, "Starting:")) tail += l + "\n"; d.bad = {{t.name, r.late ? "ran longer than " + secs(limit) : "stopped before its tests were done (exit code " + std::to_string(r.code) + ")", tail}}; }
        return d;
    }

    // The commit, when no code differs from it.
    string clean_commit() {
        auto r = run("git -C " + quote(root.string()) + " status --porcelain"); if (r.code) return "";
        for (auto& l : split(r.out, '\n')) if (l.size() > 3 && l[3] != '.' && !l.ends_with(".md")) return "";
        r = run("git -C " + quote(root.string()) + " rev-parse --short HEAD"); return r.code ? "" : trim(r.out);
    }

    void remember_commit(const vector<Failure>& bad) {
        auto r = run("git -C " + quote(root.string()) + " rev-parse --short HEAD"); string s = (r.code ? "" : trim(r.out)) + "\n";
        for (auto& t : bad) s += t.name + "\n";
        write_file(build / "last", s);
    }

    bool ready() {       // says what is missing
        bool found = locate(); if (mode != "dotnet" && mode != "scripts") visual_studio(); if (mode != "scripts") dotnet = find_dotnet(); auto no = [](const char* what) { printf("pitstop: %s\n", what); return false; };
        if (!found) return no("no CMakeLists.txt, no C# project and no Python, JavaScript or Luau here. For another build system run `pitstop init`, then fill in .pitstop.conf");
        if (mode == "cmake") { cmake = find_program("cmake"); ctest = find_program("ctest"); if (cmake.empty() || ctest.empty()) return no("CMake is not installed or not on PATH (https://cmake.org/download)"); }
        if (mode == "dotnet" && dotnet.empty()) return no("the .NET SDK is not installed or not on PATH (https://dotnet.microsoft.com/download)");
        if (again) return no("a test of this project started pitstop on the same project, which would never end");
        if (!fs::exists(home / ".gitignore")) write_file(home / ".gitignore", "*\n"); return true;
    }
    int check() {
        if (!ready()) return NOT_SET_UP;
        if (asan && mode != "cmake") { asan = false; build = home / "build"; printf("pitstop: --asan needs a CMake project, so this is the usual check\n"); }
        note_project(root); began = now(); std::error_code ec; bool early = fs::exists(home / "ahead", ec); if (early && trim(read_file(home / "ahead")) != now_id()) write_file(home / "stop", "");      // what is being built ahead is already out of date
        Lock lock(home / "lock", early); fs::remove(home / "ahead", ec); fs::remove(home / "stop", ec); only_old = false; tell(home, "{\"check\":\"run\"}"); int code = check_now(); if (code == OK || code == BUILD_FAILED) tell(home, code ? "{\"check\":\"build\"}" : "{\"check\":\"ok\"}");
        write_file(home / "state", std::to_string(code) + "\n" + (only_old ? "old" : "new") + "\n"); return code;
    }
    // ---------------------------------------------------------------- building while the agent is still thinking
    // After an edit the agent writes a few more lines before it asks for a check. The build starts at once, so that
    // most of it is done by then. A check that finds it at work on old code stops it.
    std::function<bool()> enough; double began = 0;
    string now_id() { string s; for (auto& [f, t] : stamps()) s += f + t; return hash_bytes(s).str(); }
    int ahead() {
        std::error_code ec; if (!locate()) return OK; string a = lower(cfg.get("ahead")); if (a == "off" || mode == "scripts" || (mode == "custom" && a != "on") || (mode == "cmake" ? !fs::exists(build / "build.ninja", ec) : mode == "dotnet" && !fs::exists(home / "net" / "restored", ec))) return OK;
        if (mode != "dotnet") visual_studio(); dotnet = find_dotnet(); cmake = find_program("cmake"); if ((mode == "cmake" && cmake.empty()) || (mode == "dotnet" && dotnet.empty())) return OK;
        enough = [this, last = 0.]() mutable { if (now() - last < .1) return false; last = now(); std::error_code e; return fs::exists(home / "stop", e); }; string c;
        for (int k = 0; k < 8; k++) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200)); if (!fs::exists(home / ".gitignore", ec)) return OK; Lock lock(home / "lock", true, false); if (!lock.held) return OK;      // a check, which builds by itself
            string id = now_id(); write_file(home / "ahead", id); string log_ = read_file(home / "last.log"); build_now(cfg.get("jobs", std::to_string(std::max(1u, std::thread::hardware_concurrency()))), c); write_file(home / "last.log", log_); bool stopped = fs::exists(home / "stop", ec); fs::remove(home / "ahead", ec); if (stopped || now_id() == id) return OK;
        }
        return OK;
    }
    // Builds what changed. Returns OK, or the code of the failure that it printed.
    int build_now(const string& jobs, string& c) {
        double t0 = now(); Result r;
        if (mode == "cmake") {
            if (int e = configure()) return e;
            bool m = multi(); if (m) c = " -C Debug";
            r = run(quote(cmake) + " --build " + quote(build.string()) + (m ? " --config Debug" : "") + " --parallel " + jobs + (fs::exists(build / "build.ninja") ? " -- -k 12" : ""), "", 0, enough); return r.code ? fail("BUILD FAILED", r.out, now() - t0) : OK;
        }
        // MSBuild needs seconds to find out that there is nothing to do. Looking at the files takes none.
        string id = inputs(outside({})); auto was = split(read_file(build / "built"), '\n'); if (!all && was.size() > 1 && was[0] == id && was[1] == outputs()) return OK;
        r = mode == "custom" ? run(cfg.get("build"), root) : net_build("Debug", home / "net", jobs, all); std::error_code ec; fs::remove(build / "built", ec);
        if (r.code) return fail("BUILD FAILED", r.out, now() - t0); write_file(build / "built", id + "\n" + outputs() + "\n"); return OK;
    }
    string outputs() {
        string o; std::error_code ec; vector<fs::path> v; if (mode == "custom") v = programs(); else for (auto& n : net_tests(home / "net" / "bin")) v.push_back(n.dll);
        for (auto& p : v) o += p.string() + std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()) + "|"; return hash_bytes(o).str();
    }
    int check_now() {
        std::map<string, string> before; if (!asan) before = stamps(); if (mode == "scripts") return check_scripts(before);
        double t0 = began; string jobs = cfg.get("jobs", std::to_string(std::max(1u, std::thread::hardware_concurrency()))), c; if (int e = build_now(jobs, c)) { note(e, now() - t0, 0, 0); return e; } size_t scripts = 0; if (!asan) if (int e = script_errors(scripts)) { note(e, now() - t0, 0, 0); return e; } double t1 = now();
#ifdef _WIN32
        // The AddressSanitizer DLL sits beside the compiler, which is rarely on PATH.
        if (string d = trim(read_file(build / "tools")); asan && !d.empty()) put_env("PATH", fs::path(d).make_preferred().string() + ";" + getenv("PATH"));
#endif
        vector<NetTests> net; string left; size_t older = 0;
        if (mode == "dotnet") { string last; for (auto& n : net_tests(home / "net" / "bin")) { if (n.name == last && !all) { older++; if (!has(left, n.framework)) left += (left.empty() ? "" : ", ") + n.framework; continue; } last = n.name; net.push_back(n); } }
        if (mode == "custom") for (auto& p : programs()) if (lower(p.extension().string()) == ".dll") { NetTests n{p, p.stem().string(), "", false}; for (auto& x : net_tests(p.parent_path())) if (x.dll.filename() == p.filename()) n = x; net.push_back(n); }
        Files files; files.open(build / "hashes"); string changed; auto tests = list(files, changed, c, net); files.save();
        std::unordered_set<string> passed; for (auto& l : split(read_file(build / "passed"), '\n')) passed.insert(l);
        vector<const Test*> todo; for (auto& t : tests) if (all || !t.cacheable || !passed.count(t.key.str())) todo.push_back(&t);
        size_t same = tests.size() - todo.size(); const char* unit = net.empty() ? "test" : "test project"; string took = secs(t1 - t0);
        if (tests.empty()) { note(OK, t1 - t0, 0, 0); printf("pitstop: build ok (%s), but this project has no tests, so nothing was checked beyond compiling. Add a test for what you changed and it will run from now on\n", took.c_str()); return OK; }
        if (todo.empty()) { remember_commit({}); write_file(build / "failing", ""); if (!asan) remember(before, {}); note(OK, t1 - t0, 0, 0); printf("pitstop: ok, %s unchanged since %s passed (%s)\n", plural(same, unit).c_str(), same == 1 ? "it" : "they", secs(now() - t0).c_str()); return OK; }

        auto did = run_tests(todo, c, jobs); string add, seen; vector<Failure> bad; size_t ran = 0; double busy = 0;
        for (auto* t : todo) { auto& d = did[t->index]; ran += d.total; busy += d.bad.empty() ? 0 : d.secs; for (auto& b : d.bad) bad.push_back(b); }
        std::map<string, string> old; std::set<string> first_time; before_us(bad, old, first_time);
        // A test that fails now and passes a moment later says nothing about the edit. It costs little to find out.
        vector<string> shaky; vector<const Test*> twice; for (auto* t : todo) if (auto& b = did[t->index].bad; !did[t->index].twice && std::any_of(b.begin(), b.end(), [&](auto& x) { return (old[x.name] == "new" || first_time.count(x.name)) && !x.how.starts_with("ran longer") && !x.how.starts_with("Timeout"); })) twice.push_back(t);
        if (!twice.empty() && twice.size() <= 8 && busy < 15 && cfg.get("retry") != "off") {
            string first = log; auto more = run_tests(twice, c, jobs); log = first; std::set<string> still; for (auto& [i, d] : more) for (auto& b : d.bad) still.insert(b.name);
            for (auto* t : twice) std::erase_if(did[t->index].bad, [&](auto& b) { if (still.count(b.name) || (old[b.name] != "new" && !first_time.count(b.name))) return false; shaky.push_back(b.name); return true; });
            std::erase_if(bad, [&](auto& b) { return std::find(shaky.begin(), shaky.end(), b.name) != shaky.end(); });
        }
        write_file(home / "last.log", log);
        for (auto* t : todo) { auto& d = did[t->index]; if (d.bad.empty() && t->cacheable && std::find(twice.begin(), twice.end(), t) == twice.end()) add += t->key.str() + "\n"; }
        if (!add.empty()) std::ofstream(build / "passed", std::ios::app | std::ios::binary) << add;
        times(todo, did); note(bad.empty() ? OK : TESTS_FAILED, t1 - t0, now() - t1, todo.size());
        string why = !changed.empty() && same == 0 ? "\nall tests ran because " + changed + " changed; if tests do not read it, set `data` in .pitstop.conf" : "";
        if (older && !left.empty()) why += "\nonly with the newest .NET of each project; `pitstop check --all` also runs them with " + left;
        for (auto& n : shaky) why += "\n" + n + " failed once and passed right after. It is unstable: if the edit touches threads, time or order, look at it";
        string rest = same ? ", " + (net.empty() ? std::to_string(same) : plural(same, "project")) + " unchanged" : "", in = net.empty() ? "" : " in " + plural(todo.size(), "project"), spent = " (build " + took + ", tests " + secs(now() - t1) + ")";
        return conclude(before, bad, old, ran, in, rest, spent, why);
    }
    // ---------------------------------------------------------------- Python, JavaScript, TypeScript and Luau
    vector<Source> script_sources() { vector<Source> v; for (auto& f : sources()) if (is_script(f.lang())) v.push_back(std::move(f)); return v; }
    static vector<Scripts::Problem> problems_in(const vector<Source>& all_, vector<std::pair<string, int>>* places = nullptr) {
        vector<const Source*> src; vector<Scripts::Input> in; for (auto& f : all_) { src.push_back(&f); for (auto& i : f.items) if (i.kind == Item::Function) in.push_back({&f, &i, 0, false}); in.push_back({&f, nullptr, 0, false}); } (void)places;
        Scripts s(src, in, true); std::erase_if(s.problems, [](auto& p) { return Galaxy::copied_in(p.src->rel); }); return s.problems;
    }
    // The scripts as they were when the last check was ok, or else at the last commit.
    vector<Source> earlier(const vector<Source>& all_) {
        vector<Source> v; auto add = [&](const string& rel, const string& text) { v.emplace_back(); v.back().rel = rel; v.back().path = root / rel; v.back().text = text; v.back().read(); }; auto good = good_stamps(), now_ = stamps(); std::error_code ec; std::set<string> here; for (auto& f : all_) here.insert(f.rel);
        if (!good.empty()) { for (auto& f : all_) if (auto i = good.find(f.rel); i != good.end()) { if (i->second == now_[f.rel]) v.push_back(f); else add(f.rel, read_file(kept(f.rel))); } for (auto& [f, t] : good) if (!here.count(f) && script_file(f)) add(f, read_file(kept(f))); return v; }
        string git = "git -C " + quote(root.string()) + " "; auto r = run(git + "status --porcelain --untracked-files=all -- ."); if (r.code) return v; auto top = run(git + "rev-parse --show-prefix"); string prefix = top.code ? "" : trim(top.out); std::set<string> changed, gone;
        for (auto& l : split(r.out, '\n')) { if (l.size() < 4) continue; string f = l.substr(3); if (size_t a = f.find(" -> "); a != f.npos) { gone.insert(f.substr(0, a)); f = f.substr(a + 4); } if (f.size() > 1 && f[0] == '"') f = f.substr(1, f.size() - 2); if (f.starts_with(prefix)) f = f.substr(prefix.size()); if (l[0] == 'D' || l[1] == 'D') gone.insert(f); else changed.insert(f); }
        auto old = [&](const string& f) { auto q = run(git + "show " + quote("HEAD:./" + f)); return q.code ? string() : q.out; }; for (auto& f : all_) if (!changed.count(f.rel)) v.push_back(f); else if (string t = old(f.rel); !t.empty()) add(f.rel, t); for (auto& f : gone) if (script_file(f) && !here.count(f)) if (string t = old(f); !t.empty()) add(f, t); return v;
    }
    // Mistakes that show without running anything: a name that nobody defines, an import that leads nowhere, a call that
    // cannot work. What was there before the edit does not stop it.
    int script_errors(size_t& count) {
        auto all_ = script_sources(); count = 0; for (auto& f : all_) count += !Galaxy::copied_in(f.rel); if (!count) return OK; string id; for (auto& [f, t] : stamps()) if (is_script(lang_of(f))) id += f + t; for (auto& k : cfg.all("known")) id += k; id = hash_bytes(id + VERSION).str(); if (trim(read_file(build / "scripts.ok")) == id && !all && !full) return OK;
        double t0 = now(); bool blind = false, certain = false; auto found = problems_in(all_); std::set<string> skip; for (auto& k : cfg.all("known")) for (auto& w : split(k, ' ')) if (!w.empty()) skip.insert(w); std::erase_if(found, [&](auto& p) { size_t a = p.text.find('\''), b = p.text.find('\'', a + 1); return b != p.text.npos && skip.count(p.text.substr(a + 1, b - a - 1)); });
        std::set<string> known; for (auto& l : split(read_file(build / "known"), '\n')) known.insert(l); auto key = [](const Scripts::Problem& p) { return p.src->rel + "|" + p.key; };
        if (std::any_of(found.begin(), found.end(), [&](auto& p) { return !known.count(key(p)); })) { auto was = earlier(all_); blind = was.empty(); std::map<string, const string*> files; for (auto& f : all_) files[f.rel] = &f.text; bool same = was.size() == all_.size(); for (auto& f : was) { auto i = files.find(f.rel); same = same && i != files.end() && *i->second == f.text; } for (auto& p : same ? found : problems_in(was)) { known.insert(key(p)); if (!files.count(p.src->rel)) known.insert(p.key); } }       // a file that was moved takes its mistakes along
        string keep; size_t older = 0; vector<Issue> fresh; before_.clear(); for (auto& p : found) { if (known.count(key(p)) || known.count(p.key)) { keep += key(p) + "\n"; older++; before_.push_back({p.src->rel, p.line, p.text, "", p.help}); continue; } if (blind && p.key != "syntax") keep += key(p) + "\n"; else certain = true; fresh.push_back({p.src->rel, p.line, p.text, "", p.help}); } write_file(build / "known", keep); old_mistakes = older; if (fresh.empty()) { write_file(build / "scripts.ok", id + "\n"); return OK; }
        std::stable_sort(fresh.begin(), fresh.end(), [](auto& a, auto& b) { return has(a.text, "expected") > has(b.text, "expected"); }); write_file(home / "last.log", rep.show(fresh, 100000)); printf("pitstop: CHECK FAILED, %s (%s)\n%s", plural(fresh.size(), "error").c_str(), secs(now() - (began ? began : t0)).c_str(), rep.show(fresh, full ? 1000 : 8).c_str());
        if (fresh.size() > 8 && !full) printf("full log: .pitstop/last.log\n"); if (blind && !certain) printf("%s", kBlind); return BUILD_FAILED;
    }
    static constexpr const char* kBlind = "There is no earlier state of this project to compare with, so these may be older than your edit. Fix what is yours; from now on only new ones count\n";
    size_t old_mistakes = 0; vector<Issue> before_;      // what was wrong before the edit
    // The types of TypeScript, as its own program sees them. It keeps what it found out, so the next look is short. It runs
    // beside the tests; errors that were there before the edit are not counted.
    struct Types {
        struct One { fs::path at; string conf, out; std::unique_ptr<Process> p; double secs = 0; }; vector<One> runs; string id, note; std::thread wait; std::atomic<bool> bad{false}, done{false}; double began = 0, secs = 0; size_t older = 0; bool blind = false; vector<Issue> errors, before; std::set<string> known;
        ~Types() { if (wait.joinable()) wait.join(); }
    };
    static string type_key(const Issue& e) { return e.file + "|" + e.text; }
    static vector<Issue> type_errors(const string& out, const string& conf) {        // src/cart.ts(8,3): error TS2322: Type ...
        vector<Issue> v; for (auto& l : split(out, '\n')) { size_t e = l.find(": error TS"); if (e == l.npos && l.starts_with("error TS")) { v.push_back({conf, 1, l.substr(6), "", ""}); continue; } if (e == l.npos) { if (!v.empty() && l.starts_with("  ") && std::count(v.back().help.begin(), v.back().help.end(), '\n') < 3) v.back().help += "    " + clip(trim(l), 200) + "\n"; continue; } size_t a = l.rfind('(', e); if (a == l.npos) continue; string f = slashes(l.substr(0, a)); if (size_t k = f.find("node_modules/"); k != f.npos) f = f.substr(k); v.push_back({f, atoi(l.c_str() + a + 1), l.substr(e + 8), "", ""}); } return v;
    }
    string type_program(const fs::path& from, bool vue) const { std::error_code ec; for (fs::path d = fs::absolute(from, ec);; d = d.parent_path()) { for (const char* f : {"vue-tsc/bin/vue-tsc.js", "typescript/bin/tsc"}) if ((vue || f[0] == 't') && fs::is_regular_file(d / "node_modules" / f, ec)) return (d / "node_modules" / f).make_preferred().string(); if (!d.has_parent_path() || d == d.parent_path()) return ""; } }
    string type_command(const fs::path& conf, const fs::path& keep, bool vue) const { string tsc = type_program(conf.parent_path(), vue), node = find_program("node"); return tsc.empty() || node.empty() ? "" : quote(node) + " " + quote(tsc) + " --noEmit --pretty false --composite false --incremental --tsBuildInfoFile " + quote(keep.string()) + " -p " + quote(conf.string()); }
    void start_types(Types& t, const vector<Source>& all_) {
        std::error_code ec; if (cfg.get("types") == "off" || std::none_of(all_.begin(), all_.end(), [](auto& f) { string e = fs::path(f.rel).extension().string(); return e == ".ts" || e == ".tsx" || e == ".mts" || e == ".cts" || e == ".vue"; })) return; bool vue = std::any_of(all_.begin(), all_.end(), [](auto& f) { return f.rel.ends_with(".vue"); });
        vector<fs::path> conf; std::set<string> dirs; auto settings = [](const fs::path& p) { string s = Scripts::without_comments(read_file(p)), o; for (size_t i = 0; i < s.size(); i++) { if (s[i] == ',') { size_t k = i + 1; while (k < s.size() && isspace((unsigned char)s[k])) k++; if (k < s.size() && (s[k] == '}' || s[k] == ']')) continue; } o += s[i]; } return Json::parse(o); };
        auto add = [&](const fs::path& p) { Json j = settings(p); bool empty_ = j["files"].type == Json::Arr && j["files"].items.empty() && j["include"].type != Json::Arr; if (!empty_) conf.push_back(p); for (auto& x : j["references"].items) { fs::path q = (p.parent_path() / x["path"].text).lexically_normal(); if (fs::is_directory(q, ec)) q /= "tsconfig.json"; if (fs::is_regular_file(q, ec) && std::find(conf.begin(), conf.end(), q) == conf.end()) conf.push_back(q); } };
        if (fs::exists(root / "tsconfig.json", ec)) add(root / "tsconfig.json"); else { for (auto& f : all_) for (string d = f.rel; d.find('/') != d.npos;) { d = d.substr(0, d.rfind('/')); dirs.insert(d); } for (auto& d : dirs) if (conf.size() < 12 && fs::exists(root / d / "tsconfig.json", ec)) add(root / d / "tsconfig.json"); } if (conf.empty()) return;
        string id(VERSION); walk(root, [&](const fs::path& p) { string e = lower(p.extension().string()); if (e != ".json" && e != ".vue" && !script_file(p) && !p.filename().string().ends_with(".d.ts") && e != ".yaml" && e != ".lock") return; id += rep.rel(p.string()) + std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()); }); t.id = hash_bytes(id).str(); if (!all && !full && trim(read_file(build / "types.ok")) == t.id) return;
        t.began = now(); for (size_t k = 0; k < conf.size(); k++) { string c = type_command(conf[k], build / ("types" + std::to_string(k) + ".tsbuildinfo"), vue); if (c.empty()) { t.note = type_program(conf[k].parent_path(), vue).empty() ? "the types were not checked, because TypeScript is not installed here" : ""; continue; } t.runs.push_back({conf[k], rep.rel(conf[k].string()), "", std::make_unique<Process>(c, root, true)}); } if (t.runs.empty()) return;
        for (auto& l : split(read_file(build / "types.known"), '\n')) t.known.insert(l); t.wait = std::thread([&t, this] { for (auto& r : t.runs) { for (int ms = 1;; ms = std::min(ms * 2, 30)) { if (r.p->read()) ms = 1; if (r.p->ended(ms)) break; if (r.p->age() > 600) { r.p->stop(); break; } } for (int k = 0; k < 20 && r.p->read(); k++) {} r.out = r.p->text(); for (auto& e : type_errors(r.out, r.conf)) if (!t.known.count(type_key(e)) && fs::exists(build / "types.known")) t.bad = true; } t.secs = now() - t.began; t.done = true; });
    }
    // Waits for it. The errors that are new are in t.errors.
    void end_types(Types& t, const vector<Source>& all_) {
        if (t.runs.empty()) return; t.wait.join(); std::error_code ec; vector<Issue> found; std::set<string> once; for (auto& r : t.runs) { log += r.out + "\n"; for (auto& e : type_errors(r.out, r.conf)) if (once.insert(type_key(e) + std::to_string(e.line)).second) found.push_back(e); } bool first = !fs::exists(build / "types.known", ec);
        if (first && !found.empty()) {       // never looked before: which of them did the last commit have?
            auto was = earlier(all_); std::map<string, string> text; for (auto& f : was) text[f.rel] = f.text; bool same = was.size() == all_.size(); for (auto& f : all_) same = same && text.count(f.rel) && text[f.rel] == f.text;
            if (same) for (auto& e : found) t.known.insert(type_key(e)); else if (!was.empty()) { fs::path there = build / "was"; fs::remove_all(there, ec); for (auto& f : was) write_file(there / f.rel, f.text); walk(root, [&](const fs::path& p) { string f = p.filename().string(); if (f.ends_with(".d.ts") || (f.ends_with(".json") && !f.starts_with("package-lock"))) write_file(there / rep.rel(p.string()), read_file(p)); }); for (auto& r : t.runs) { string c = type_command(there / r.conf, build / "was.tsbuildinfo", false); if (c.empty()) continue; auto q = run(c, there, 600); for (auto& e : type_errors(q.out, r.conf)) t.known.insert(type_key(e)); } fs::remove_all(there, ec); fs::remove(build / "was.tsbuildinfo", ec); } else t.blind = true;
        }
        string keep; for (auto& e : found) if (t.known.count(type_key(e))) { keep += type_key(e) + "\n"; t.older++; t.before.push_back(e); } else { t.errors.push_back(e); if (t.blind) keep += type_key(e) + "\n"; } write_file(build / "types.known", keep); if (t.errors.empty()) write_file(build / "types.ok", t.id + "\n");
    }
    // test = ... in .pitstop.conf: a command of the project itself. It runs when any code changed and counts as one test.
    Outcome commands(const vector<string>& told, double limit) {
        Outcome o; o.found = true; std::map<string, string> ok; for (auto& l : split(read_file(build / "commands"), '\n')) if (size_t t = l.rfind('\t'); t != l.npos) ok[l.substr(0, t)] = l.substr(t + 1); string id = now_id(), keep;
        for (auto& c : told) { if (!all && ok[c] == id) { o.same++; keep += c + "\t" + id + "\n"; continue; } auto r = run(c, root, limit); o.log += "$ " + c + "\n" + r.out + "\n"; o.ran++; if (r.code) o.bad.push_back({c, r.late ? "ran longer than " + std::to_string((int)limit) + " seconds" : "failed (exit code " + std::to_string(r.code) + ")", Reporter::tail(r.out, 16)}); else keep += c + "\t" + id + "\n"; } write_file(build / "commands", keep); return o;
    }
    int check_scripts(const std::map<string, string>& before) {
        double t0 = began; size_t count = 0; if (int e = script_errors(count)) { note(e, now() - t0, 0, 0); return e; } double t1 = now(); string took = secs(t1 - t0), older = old_mistakes ? "\n" + plural(old_mistakes, "mistake") + " from before this edit " + (old_mistakes == 1 ? "is" : "are") + " not counted" + (full ? ":\n" + trim(rep.show(before_, 1000)) : ". `pitstop check --full` lists " + string(old_mistakes == 1 ? "it" : "them")) : "";
        auto all_ = script_sources(); double limit = cfg.get("timeout").empty() ? 900 : atof(cfg.get("timeout").c_str()); Types types; log.clear(); start_types(types, all_); auto suite = [&] { return PythonTests(root, build, all_, limit, cfg.get("pytest")); }; auto py = suite(); auto told = cfg.all("test"); Outcome o = told.empty() ? py.run_(cfg.get("python"), all) : commands(told, limit);
        ScriptTests js(root, build, all_, limit, &types.bad); js.skip = skip_dir; Outcome q = told.empty() ? js.run_(all) : Outcome{}; end_types(types, all_);
        if (!types.errors.empty()) { write_file(home / "last.log", rep.show(types.errors, 100000)); note(BUILD_FAILED, now() - t0, 0, 0); printf("pitstop: CHECK FAILED, %s in the types (%s)\n%s", plural(types.errors.size(), "error").c_str(), secs(now() - t0).c_str(), rep.show(types.errors, full ? 1000 : 8).c_str()); if (types.errors.size() > 8 && !full) printf("full log: .pitstop/last.log\n"); if (types.blind) printf("%s", kBlind); return BUILD_FAILED; }
        if (!types.note.empty()) older += "\n" + types.note; if (types.older) older += "\n" + plural(types.older, "type error") + " from before this edit " + (types.older == 1 ? "is" : "are") + " not counted" + (full ? ":\n" + trim(rep.show(types.before, 1000)) : ""); if (types.secs > 0) took += ", types " + secs(types.secs); { bool had = o.found && o.trouble.empty(); if (q.found) { if (!q.trouble.empty() && had) older += "\nand " + q.trouble; else if (!o.trouble.empty() && q.trouble.empty()) { older += "\nand " + o.trouble; o.trouble.clear(); } else if (o.trouble.empty()) o.trouble = q.trouble; } o.found = o.found || q.found; o.ran += q.ran; o.same += q.same; o.bad.insert(o.bad.end(), q.bad.begin(), q.bad.end()); o.times.insert(o.times.end(), q.times.begin(), q.times.end()); o.log += q.log; } log += o.log; write_file(home / "last.log", log); auto python = [](const string& n) { return lang_of(n.substr(0, n.find("::"))) == Lang::Python; };
        if (!o.trouble.empty()) { note(OK, t1 - t0, 0, 0); printf("pitstop: no mistakes in the code (%s), but no test ran: %s%s\n", took.c_str(), o.trouble.c_str(), older.c_str()); return NOT_SET_UP; }
        if (!o.found || (!o.ran && !o.same && o.bad.empty())) { remember(before, {}); note(OK, t1 - t0, 0, 0); printf("pitstop: ok, no mistakes in %s (%s), but this project has no tests, so nothing ran. Add a test for what you changed and it will run from now on%s\n", plural(count, "file").c_str(), took.c_str(), older.c_str()); return OK; }
        if (!o.ran && o.bad.empty()) { remember_commit({}); write_file(build / "failing", ""); remember(before, {}); note(OK, t1 - t0, 0, 0); printf("pitstop: ok, %s unchanged since %s passed (%s)%s\n", plural(o.same, "test").c_str(), o.same == 1 ? "it" : "they", secs(now() - t0).c_str(), older.c_str()); return OK; }
        vector<Failure> bad; for (auto& b : o.bad) bad.push_back({b.name, b.how, b.text}); std::map<string, string> old; std::set<string> first_time; before_us(bad, old, first_time); double busy = now() - t1; vector<string> shaky, twice; for (auto& b : bad) if ((old[b.name] == "new" || first_time.count(b.name)) && !b.how.starts_with("ran longer") && has(b.name, "::")) twice.push_back(b.name);
        if (!twice.empty() && twice.size() <= 5 && busy < 20 && cfg.get("retry") != "off") {      // when more of them fail at once, chance had nothing to do with it
            vector<string> py_, js_; for (auto& n : twice) (python(n) ? py_ : js_).push_back(n); std::set<string> still; if (!py_.empty()) { auto p2 = suite(); for (auto& b : p2.run_(cfg.get("python"), false, &py_).bad) still.insert(b.name); } if (!js_.empty()) { auto r2 = js.run_(false, &js_); for (auto& b : r2.bad) still.insert(b.name); if (!r2.trouble.empty()) still.insert(js_.begin(), js_.end()); } auto drop = [&](const string& n) { std::erase_if(bad, [&](auto& b) { return b.name == n; }); }; for (auto& n : twice) if (!still.count(n)) { shaky.push_back(n); drop(n); }
            // It fails alone. Does it need the tests before it, which did not run this time?
            std::set<string> files; for (auto& n : still) if (python(n)) files.insert(py.file_of(n)); for (auto& f : files) { auto p3 = suite(); auto every = p3.all_of_loaded(f); if (every.size() > 400 || every.size() <= (size_t)std::count_if(still.begin(), still.end(), [&](auto& n) { return py.file_of(n) == f; }) || o.ran >= o.ran + o.same) continue; auto whole = p3.run_(cfg.get("python"), false, &every); std::set<string> left; for (auto& b : whole.bad) left.insert(b.name); bool any = false; for (auto& n : still) if (py.file_of(n) == f && !left.count(n)) { drop(n); any = true; } if (any) { auto p4 = suite(); p4.run_whole(f); } }
        }
        std::map<string, string> t; for (auto& l : split(read_file(home / "times"), '\n')) if (size_t p = l.rfind('\t'); p != l.npos) t[l.substr(0, p)] = l.substr(p + 1); char b[32]; for (auto& [s, n] : o.times) { snprintf(b, 32, "%.3f", s); t[n] = b; } string s; for (auto& [n, v] : t) s += n + "\t" + v + "\n"; write_file(home / "times", s);
        note(bad.empty() ? OK : TESTS_FAILED, t1 - t0, now() - t1, o.ran); string why; for (auto& n : shaky) why += "\n" + n + " failed once and passed right after. It is unstable: if the edit touches threads, time or order, look at it";
        return conclude(before, bad, old, o.ran, "", o.same ? ", " + std::to_string(o.same) + " unchanged" : "", " (check " + took + ", tests " + secs(now() - t1) + ")", why + older);
    }
    // old: for each test that fails, "new" or the commit at which it already did.
    void before_us(const vector<Failure>& bad, std::map<string, string>& old, std::set<string>& first_time) {
        // Failures that were there before: seen while no code differed from a commit.
        for (auto& l : split(read_file(build / "failing"), '\n')) if (size_t t = l.rfind('\t'); t != l.npos) old[l.substr(0, t)] = l.substr(t + 1);
        // Git does not see everything, such as code beside the project or in an ignored folder. So a test that
        // passed at this very commit and fails now was broken by something since, however clean Git says it is.
        string commit; if (!bad.empty()) commit = clean_commit();
        auto last = split(read_file(build / "last"), '\n'); bool here = !commit.empty() && !last.empty() && last[0] == commit; std::set<string> failed(last.begin(), last.end());
        for (auto& b : bad) if (string& o = old[b.name]; o.empty()) { o = commit.empty() || (here && !failed.count(b.name)) ? "new" : commit; first_time.insert(b.name); }
    }
    int conclude(const std::map<string, string>& before, vector<Failure>& bad, std::map<string, string>& old, size_t ran, const string& in, const string& rest, const string& spent, const string& why) {
        string keep; size_t n_old = 0; for (auto& b : bad) { n_old += old[b.name] != "new"; keep += b.name + "\t" + old[b.name] + "\n"; }
        remember_commit(bad); write_file(build / "failing", keep); only_old = !bad.empty() && n_old == bad.size();
        std::stable_sort(bad.begin(), bad.end(), [&](auto& a, auto& b) { return (old[a.name] == "new") > (old[b.name] == "new"); });
        if (bad.empty()) { if (!asan) remember(before, bad); printf("pitstop: ok, %s passed%s%s%s%s\n", plural(ran, "test").c_str(), in.c_str(), rest.c_str(), spent.c_str(), why.c_str()); return OK; }
        auto facts = [](const string& out) {      // the lines that name a test or a place in the code
            string o; size_t n = 0; for (auto& l : split(out, '\n')) { bool keep = has(l, "[  FAILED  ]") || has(l, ":line "); for (size_t i = 1; !keep && n < 300 && i + 1 < l.size(); i++) keep = (l[i] == ':' || l[i] == '(') && isdigit((unsigned char)l[i + 1]) && isalpha((unsigned char)l[i - 1]); if (keep && n++ < 2000) o += clip(l, 300) + "\n"; } return o; };
        string told; for (size_t i = 0; i < bad.size() && i < 200; i++) told += (told.empty() ? "" : ",") + ("{\"test\":" + escape(bad[i].name) + ",\"old\":" + (old[bad[i].name] == "new" ? "0" : "1") + ",\"out\":" + escape(facts(bad[i].text)) + "}"); tell(home, "{\"check\":\"bad\",\"tests\":[" + told + "]}");
        printf("pitstop: %s FAILED, %zu passed%s%s\n", plural(bad.size(), "test").c_str(), ran - std::min(ran, bad.size()), rest.c_str(), spent.c_str());
        if (only_old) printf("nothing new broke: %s failed before your edits too\n", n_old == 1 ? "this test" : "all of these tests"); else if (n_old) printf("%s of these failed before your edits too, listed last\n", std::to_string(n_old).c_str());
        size_t most = full ? 1000 : 3; std::set<string> was; for (auto& l : split(read_file(home / "good" / "failing"), '\n')) was.insert(l); std::map<string, string> way;
        bool worse = !asan && fs::exists(home / "good" / "files") && std::any_of(bad.begin(), bad.end(), [&](auto& t) { return !was.count(t.name); }); string diff;
        if (worse) { vector<std::pair<string, int>> spots; diff = since_good(&spots); if (!spots.empty() && spots.size() < 4000) way = ways(bad, spots, old); }
        for (size_t i = 0; i < bad.size(); i++) {
            if (i < most) printf("\n%s: %s%s\n%s", bad[i].name.c_str(), bad[i].how.c_str(), old[bad[i].name] == "new" ? "" : (", as it already did at commit " + old[bad[i].name]).c_str(), (rep.failure(bad[i].text) + (way.count(bad[i].name) ? "  from the edit to this test: " + way[bad[i].name] + "\n" : "")).c_str());
            else if (i < most + 20) printf("%s%s", i == most ? "\nalso failed: " : ", ", bad[i].name.c_str());
        }
        // a failure that the last good state did not have comes from something changed since
        if (!asan && !worse) remember(before, bad); else if (!diff.empty()) printf("\nchanged since %s last passed:\n%s", bad.size() == 1 ? "this test" : "these tests", diff.c_str());
        printf("\nfull log: .pitstop/last.log\n"); return TESTS_FAILED;
    }
    // Sorts the failures so that the nearest to the edit comes first, and tells through which functions the edit got there.
    std::map<string, string> ways(vector<Failure>& bad, const vector<std::pair<string, int>>& spots, std::map<string, string>& old) {
        Galaxy g(sources()); std::set<int> start; for (auto& [f, l] : spots) if (int i = g.around(f, l); i >= 0) start.insert(i); std::map<string, string> way; std::map<string, int> steps; if (start.empty()) return way;
        vector<int> from(start.begin(), start.end()); auto sure = Galaxy::reach(g.callers(), from), wide = Galaxy::reach(g.callers(true), from); std::unordered_map<string, int> at; for (size_t i = 0; i < g.fns.size(); i++) at[g.fns[i].key] = (int)i;
        for (auto& b : bad) {
            int best = -1; const Galaxy::Reach* by = nullptr; auto see = [&](int i) { for (auto* r : {&sure, &wide}) if (int s = r->steps[(size_t)i]; s >= 0 && (best < 0 || s < by->steps[(size_t)best])) { best = i; by = r; break; } };
            for (auto& key : g.broken(b.name, b.text)) if (auto i = at.find(key); i != at.end()) see(i->second); else for (size_t k = 0; k < g.fns.size(); k++) if (g.files[(size_t)g.fns[k].file].path == key) see((int)k);      // only the file is known
            if (best < 0) continue; steps[b.name] = by->steps[(size_t)best] + 1; vector<string> names; for (int i = best; i >= 0; i = by->from[(size_t)i]) names.insert(names.begin(), g.fns[(size_t)i].name);
            if (names.size() < 3) continue; string w; for (size_t i = 0; i < names.size(); i++) { if (names.size() > 7 && i == 3) { w += " -> ... " + std::to_string(names.size() - 6) + " more ..."; i = names.size() - 3; } size_t c = names[i].rfind(" > "); w += (w.empty() ? "" : " -> ") + (c == string::npos ? names[i] : names[i].substr(c + 3)); } way[b.name] = w;
        }
        std::stable_sort(bad.begin(), bad.end(), [&](auto& a, auto& b) { auto k = [&](auto& x) { return std::pair(old[x.name] != "new", steps.count(x.name) ? steps[x.name] : 10000); }; return k(a) < k(b); }); return way;
    }
    // ---------------------------------------------------------------- the version that customers get
    // Built anew with the project's own settings, all tests on it, and a look at the files themselves.
    int release() {
        if (!ready()) return NOT_SET_UP; Lock lock(home / "lock"); double t0 = now(); string jobs = cfg.get("jobs", std::to_string(std::max(1u, std::thread::hardware_concurrency()))), c, own = cfg.get("release"); std::error_code ec; build = home / "release"; Result r; fs::path out = mode == "dotnet" ? home / "net-release" : build; auto begun = fs::file_time_type::clock::now();
        if (mode == "scripts" && own.empty()) { printf("pitstop: which command makes what customers get? Write it into .pitstop.conf as `release = ...`, such as `release = npm run build`, and the files they get as `ships = ...`. If they get the scripts as they are, `pitstop check --all` is the last look before publishing\n"); return NOT_SET_UP; }
        if (mode == "custom" && own.empty()) { own = cfg.get("build"); bool got = false; for (size_t p = own.find("Debug"); p != own.npos; p = own.find("Debug", p + 7)) { own.replace(p, 5, "Release"); got = true; } if (!got) { printf("pitstop: which command builds the version for customers? Write it into .pitstop.conf as `release = ...`, and the files they get as `ships = ...`\n"); return NOT_SET_UP; } }
        if (mode == "cmake") {
            string src = (root / cfg.get("source", ".")).lexically_normal().string(); while (src.size() > 3 && (src.back() == '/' || src.back() == '\\')) src.pop_back(); bool ninja = has(read_file(home / "build" / "CMakeCache.txt"), "CMAKE_GENERATOR:INTERNAL=Ninja") || (!fs::exists(home / "build") && !kWindows && !find_program("ninja").empty());
            string cmd = quote(cmake) + " -S " + quote(src) + " -B " + quote(build.string()) + (ninja ? " -G Ninja" : "") + " -DCMAKE_BUILD_TYPE=Release"; for (auto& a : cfg.all("cmake")) cmd += " " + a; string id = hash_bytes(cmd).str();
            if (read_file(build / "pitstop.id") != id) { fs::remove_all(build, ec); r = run(cmd); if (r.code) return fail("CONFIGURE FAILED", r.out, now() - t0); write_file(build / "pitstop.id", id); }
            if (multi()) c = " -C Release"; r = run(quote(cmake) + " --build " + quote(build.string()) + (c.empty() ? "" : " --config Release") + " --parallel " + jobs); if (r.code) return fail("RELEASE BUILD FAILED", r.out, now() - t0);
        }
        if (mode == "dotnet") { r = net_build("Release", out, jobs, true); if (r.code) return fail("RELEASE BUILD FAILED", r.out, now() - t0); }
        if (!own.empty()) { r = run(own, root); if (r.code) return fail("RELEASE BUILD FAILED", r.out, now() - t0); } double t1 = now();

        // The tests, all of them
        vector<NetTests> net; if (mode == "dotnet") { string last; for (auto& n : net_tests(out / "bin")) if (n.name != last) { net.push_back(n); last = n.name; } } auto want = cfg.all("release_tests"); if (mode == "custom" && want.empty()) for (auto t : cfg.all("tests")) { size_t p = t.find("Debug"); if (p != t.npos) { t.replace(p, 5, "Release"); want.push_back(t); } }
        if (mode == "custom") { cfg.kv.erase("tests"); for (auto& t : want) cfg.kv.emplace("tests", t); for (auto& p : programs()) if (lower(p.extension().string()) == ".dll") for (auto& x : net_tests(p.parent_path())) if (x.dll.filename() == p.filename()) net.push_back(x); }
        Files files; string changed; auto tests = mode == "custom" && want.empty() ? vector<Test>{} : list(files, changed, c, net); vector<const Test*> todo; for (auto& t : tests) todo.push_back(&t); size_t ran = 0; vector<Failure> bad; if (!todo.empty()) { auto did = run_tests(todo, c, jobs); write_file(home / "last.log", log); for (auto& [i, d] : did) { ran += d.total; for (auto& b : d.bad) bad.push_back(b); } } double t2 = now();
        string spent = " (build " + secs(t1 - t0) + (tests.empty() ? "" : ", tests " + secs(t2 - t1)) + ")";

        // The files. Without `ships` in .pitstop.conf: every program that was built and is not a test
        vector<fs::path> ship; auto ships = cfg.all("ships"); if (!ships.empty()) walk(root, [&](const fs::path& p) { string f = rep.rel(p.string()); for (auto& g : ships) if (glob(slashes(g), f)) { ship.push_back(p); break; } }, true);
        else {
            std::set<string> no; for (auto& t : tests) no.insert(t.program.lexically_normal().string()); auto testing = [](const string& n) { string l = lower(n); return has(l, "test") || has(l, "bench") || has(l, "example"); };
            if (mode == "dotnet") walk(out / "bin", [&](const fs::path& p) { string n = p.filename().string(); if (!n.ends_with(".runtimeconfig.json") || testing(n)) return; string stem = n.substr(0, n.size() - 19); for (const char* e : {".exe", ".dll"}) if (fs::path f = p.parent_path() / (stem + e); fs::exists(f, ec) && !std::any_of(net.begin(), net.end(), [&](auto& t) { return t.dll == f; })) ship.push_back(f); }, true);
            else if (mode == "cmake") walk(build, [&](const fs::path& p) { string f = slashes(p.string()), e = lower(p.extension().string()); if (has(f, "/CMakeFiles/") || has(f, "/_deps/") || no.count(p.lexically_normal().string()) || testing(p.filename().string())) return; if (e == ".exe" || e == ".dll" || (!kWindows && e.empty() && (fs::status(p, ec).permissions() & fs::perms::owner_exec) != fs::perms::none)) ship.push_back(p); }, true);
        }
        std::sort(ship.begin(), ship.end()); auto found = look_at(ship, root); if (!ships.empty() && ship.empty()) found.push_back({"nothing matches `ships` in .pitstop.conf, so there is no file to send out", true});
        if (!own.empty()) { fs::path newest; auto at = fs::file_time_type::min(); walk(root, [&](const fs::path& p) { if (!is_cpp(p) || Galaxy::is_test(rep.rel(p.string()))) return; auto t = fs::last_write_time(p, ec); if (!ec && t > at) { at = t; newest = p; } }); bool made = std::any_of(ship.begin(), ship.end(), [&](auto& f) { return fs::last_write_time(f, ec) >= begun; }); for (auto& f : ship) if (auto t = fs::last_write_time(f, ec); !ec && t < begun && t < at) found.push_back({rep.rel(f.string()) + " is older than " + rep.rel(newest.string()) + ", and the release command did not write it anew. Is it the newest version?", !made}); }
        for (auto& x : cfg.all("starts")) {     // does it open at all? Only when the project names the program, because a window appears
            double wait = atof(cfg.get("starts_seconds", "5").c_str()); auto q = run(x, root, wait); if (!q.late && q.code) found.push_back({"`" + x + "` ended with code " + std::to_string(q.code) + " after " + secs(q.secs) + (q.code == -1073741819 ? ", it crashed" : q.code == -1073741515 ? ", a library is missing" : "") + (trim(q.out).empty() ? "" : ":\n" + Reporter::tail(q.out, 8)), true});
        }
        std::stable_sort(found.begin(), found.end(), [](auto& a, auto& b) { return a.stops > b.stops; }); size_t stops = (size_t)std::count_if(found.begin(), found.end(), [](auto& x) { return x.stops; });
        if (!bad.empty()) { printf("pitstop: %s FAILED on the version for customers, %zu passed%s\n", plural(bad.size(), "test").c_str(), ran - std::min(ran, bad.size()), spent.c_str()); if (trim(split(read_file(home / "state"), '\n')[0]) == "0") printf("they pass in the usual check, so the optimizer or NDEBUG makes the difference: memory that is never set, an overflow, or code inside assert()\n"); for (size_t i = 0; i < bad.size() && i < (full ? 1000u : 3u); i++) printf("\n%s: %s\n%s", bad[i].name.c_str(), bad[i].how.c_str(), rep.failure(bad[i].text).c_str()); }
        else if (stops) printf("pitstop: NOT ready to send out, %s%s\n", plural(stops, "problem").c_str(), spent.c_str());
        else printf("pitstop: release ok%s%s%s\n", tests.empty() ? "" : (", " + plural(ran, "test") + " passed on the version for customers").c_str(), spent.c_str(), tests.empty() ? ", with no tests to run on it" : "");
        if (!found.empty() && !bad.empty()) printf("\n"); for (auto& x : found) printf("  %s %s\n", x.stops ? "PROBLEM:" : "note:", x.what.c_str());
        if (!ship.empty()) { string o; for (size_t i = 0; i < ship.size() && i < 6; i++) o += (i ? ", " : "") + rep.rel(ship[i].string()); printf("looked at %s%s%s\n", o.c_str(), ship.size() > 6 ? (" and " + std::to_string(ship.size() - 6) + " more").c_str() : "", ships.empty() ? ". Name the files that customers get as `ships` in .pitstop.conf, if these are not the ones" : ""); }
        return !bad.empty() || stops ? TESTS_FAILED : OK;
    }

    // ---------------------------------------------------------------- where the time goes
    string slow() {
        if (!locate()) return "pitstop: no project here\n"; string o; double built = 0, tested = 0; size_t n = 0, most = full ? 100 : 6; auto h = split(read_file(home / "history"), '\n');
        for (size_t i = h.size() > 101 ? h.size() - 101 : 0; i < h.size(); i++) if (auto f = split(h[i], '\t'); f.size() == 5) { n++; built += atof(f[2].c_str()); tested += atof(f[3].c_str()); } if (!n) return "pitstop: no check ran here yet, so there is nothing to compare\n";
        auto span = [](double s) { char b[40]; if (s < 60) snprintf(b, 40, "%.1fs", s); else snprintf(b, 40, "%dm %02ds", (int)s / 60, (int)s % 60); return string(b); };
        o = "The last " + plural(n, "check") + " took " + span(built + tested) + ": " + span(built) + " building, " + span(tested) + " in tests\n"; vector<string> tips;
        // ---- tests
        vector<std::pair<double, string>> t; double all_ = 0; for (auto& l : split(read_file(home / "times"), '\n')) if (size_t p = l.rfind('\t'); p != l.npos) { t.push_back({atof(l.c_str() + p + 1), l.substr(0, p)}); if (!has(l, " > ")) all_ += t.back().first; } std::sort(t.rbegin(), t.rend());
        if (!t.empty() && t[0].first > .05) { o += "\nSlowest tests\n"; size_t k = 0; for (auto& [s, name] : t) { if (k++ == most || s < .05) break; o += "  " + span(s) + "  " + name + "\n"; } for (auto& [s, name] : t) if (!has(name, " > ")) { if (s > 5 && s > all_ * .5 && t.size() > 1) tips.push_back(name + " alone is " + std::to_string((int)(s / all_ * 100)) + "% of the test time. Look for sleeps and for work that is done again for every case"); break; } }
        // ---- files and headers, from what Ninja wrote down
        if (string nj = read_file(build / ".ninja_log"); !nj.empty()) {
            std::map<string, double> obj; for (auto& l : split(nj, '\n')) if (auto f = split(l, '\t'); f.size() >= 5) if (string e = fs::path(f[3]).extension().string(); e == ".o" || e == ".obj") obj[slashes(f[3])] = (atof(f[1].c_str()) - atof(f[0].c_str())) / 1000;
            std::map<string, string> src; Json db = Json::parse(read_file(build / "compile_commands.json")); for (auto& c : db.items) { string out = slashes(c["output"].text), f = rep.rel(fs::path(c["file"].text).lexically_normal().string()); if (out.empty()) { string cmd = c["command"].text; size_t p = cmd.find(" -o "); if (p == cmd.npos) p = cmd.find(" /Fo"); if (p != cmd.npos) out = slashes(cmd.substr(p + 4, cmd.find(' ', p + 4) - p - 4)); } src[out] = f; }
            vector<std::pair<double, string>> v; for (auto& [f, s] : obj) v.push_back({s, src.count(f) ? src[f] : f}); std::sort(v.rbegin(), v.rend());
            if (!v.empty() && v[0].first > .3) { o += "\nFiles that take longest to compile, of " + std::to_string(v.size()) + "\n"; for (size_t i = 0; i < v.size() && i < most; i++) o += "  " + span(v[i].first) + "  " + v[i].second + "\n"; }
            visual_studio(); string ninja = find_program("ninja"); if (!ninja.empty() && !v.empty()) {
                auto d = run(quote(ninja) + " -C " + quote(build.string()) + " -t deps"); std::map<string, std::pair<size_t, double>> heads; double cost = 0; 
                for (auto& l : split(d.out, '\n')) { if (!l.empty() && l[0] != ' ') { size_t p = l.find(": #deps"); cost = p == l.npos ? 0 : obj.count(slashes(l.substr(0, p))) ? obj[slashes(l.substr(0, p))] : 0; continue; } string f = trim(l); if (f.empty()) continue; fs::path p = f; if (p.is_relative()) p = build / p; f = rep.rel(p.lexically_normal().string()); string e = lower(fs::path(f).extension().string()); if (!rep.ours(f) || (e.size() > 1 && e[1] == 'c')) continue; auto& x = heads[f]; x.first++; x.second += cost; }
                vector<std::pair<double, string>> w; for (auto& [f, x] : heads) w.push_back({x.second, f}); std::erase_if(w, [](auto& x) { return Galaxy::copied_in(x.second); });
                std::map<string, int> edits; auto g = run("git -C " + quote(root.string()) + " log -n 300 --format= --name-only --relative"); if (!g.code) for (auto& l : split(g.out, '\n')) edits[trim(l)]++; std::sort(w.begin(), w.end(), [&](auto& a, auto& b) { return a.first * (1 + edits[a.second]) > b.first * (1 + edits[b.second]); });
                if (!w.empty() && w[0].first > 2) { o += "\nHeaders that cost most: the time to compile all that include them, and how often they changed in the last 300 commits\n"; for (size_t i = 0; i < w.size() && i < most; i++) o += "  " + span(w[i].first) + "  " + w[i].second + ", in " + plural(heads[w[i].second].first, "file") + (edits[w[i].second] ? ", changed " + plural((size_t)edits[w[i].second], "time") : "") + "\n"; if (w[0].first > 20 && heads[w[0].second].first > 10) tips.push_back("every edit to " + w[0].second + " compiles " + std::to_string(heads[w[0].second].first) + " files again. Move code out of it into a .cpp, or give what changes often a header of its own"); }
            }
        }
        if (mode == "dotnet" && lower(cfg.get("analyzers")) != "off") { string projects; walk(root, [&](const fs::path& p) { string e = lower(p.extension().string()); if (is_project(p) || e == ".props" || e == ".targets" || p.filename() == ".editorconfig" || p.filename() == ".globalconfig") projects += read_file(p); }); if (analyzers_matter(projects) && built / (double)n > 5) tips.push_back("code analyzers can stop this build, so they run in every check, and they often take most of the time. `analyzers = off` in .pitstop.conf leaves them to `pitstop release`"); }
        if (!tips.empty()) { o += "\nWhat would help\n"; for (auto& x : tips) o += "  - " + x + "\n"; } return o;
    }
    // How long each test took the last time it ran, and what every check cost.
    void times(const vector<const Test*>& todo, std::map<int, Did>& did) {
        std::map<string, string> t; for (auto& l : split(read_file(home / "times"), '\n')) if (size_t p = l.rfind('\t'); p != l.npos) t[l.substr(0, p)] = l.substr(p + 1);
        char b[32]; auto put = [&](const string& n, double s) { snprintf(b, 32, "%.3f", s); t[n] = b; };
        for (auto* x : todo) { auto& d = did[x->index]; if (d.ran) put(x->name, d.secs); std::sort(d.times.rbegin(), d.times.rend()); for (size_t i = 0; i < d.times.size() && i < 50; i++) if (d.times[i].first > .05) put(x->name + " > " + d.times[i].second, d.times[i].first); }
        string s; for (auto& [n, v] : t) s += n + "\t" + v + "\n"; write_file(home / "times", s);
    }
    void note(int code, double built, double tested, size_t n) {
        char b[96]; snprintf(b, 96, "%lld\t%d\t%.2f\t%.2f\t%zu\n", (long long)time(nullptr), code, built, tested, n); string s = read_file(home / "history"); if (s.size() > 60000) s = s.substr(s.find('\n', 20000) + 1); write_file(home / "history", s + b);
    }

    // ---------------------------------------------------------------- map and init
    string map() {
        struct D { size_t files = 0, lines = 0; }; std::map<string, D> dirs; vector<std::pair<size_t, string>> big; size_t files = 0, lines = 0; string mains, targets; int nm = 0, nt = 0;
        walk(root, [&](const fs::path& p) {
            string e = lower(p.extension().string()), r = rep.rel(p.string());
            bool code = std::set<string>{".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".cs", ".cppm", ".ixx"}.count(e) || script_file(p);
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
            if ((has(s, "int main(") || has(s, "WinMain(") || (lang_of(p) == Lang::Python && (has(s, "__name__ == \"__main__\"") || has(s, "__name__ == '__main__'")))) && !has(lower(r), "test") && nm++ < 8) mains += "  " + r + "\n";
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
        Source o; o.path = p; o.rel = rep.rel(fs::absolute(p).lexically_normal().string()); o.load(); string out = o.rel + ": " + plural(o.starts.size(), "line") + "\n"; size_t n = 0, most = full ? 100000 : 300;
        for (auto& i : o.items) { if (i.kind == Item::Other) continue; if (n++ < most) out += range(i) + string(1 + i.depth * 2, ' ') + Outline::show(i) + "\n"; }
        if (n > most) out += "  + " + std::to_string(n - most) + " more, shown by --full\n";
        return n ? out : out + "  nothing found to list\n";
    }
    static string range(const Item& i) { string r = std::to_string(i.line); if (i.end != i.line) r += "-" + std::to_string(i.end); return r + string(r.size() < 12 ? 12 - r.size() : 1, ' '); }
    string find(const string& name) {
        string want = name; for (size_t d; want.find_first_of(" /\\") == want.npos && (d = want.find('.')) != want.npos && d;) want.replace(d, 1, "::");      // Cart.Total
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
            Source o; o.path = p; o.rel = r; o.text = s; o.read();
            for (auto& i : o.items) {
                if (i.name != last && !i.name.ends_with("::" + last)) continue;
                if (last != want && !i.name.ends_with(want)) { string outer = want.substr(0, c - 1); bool in = false; for (auto& q : o.items) in = in || (q.kind == Item::Type && q.line <= i.line && q.end >= i.end && (q.name == outer || outer.ends_with("::" + q.name))); if (!in) continue; }
                (i.kind == Item::Declaration ? decls : defs).push_back(r + ":" + std::to_string(i.line) + (i.end != i.line ? "-" + std::to_string(i.end) : "") + "  " + Outline::show(i));
            }
        });
        if (!total) { string o = similar(sources(), name); return "pitstop: nothing is called " + name + " here" + (o.empty() ? "\n" : ". Similar names:\n" + o); }
        string out; size_t most = full ? 100000 : 12;
        auto show = [&](const char* title, auto& v, auto text) { if (v.empty()) return; out += string(title) + "\n"; for (size_t i = 0; i < v.size() && i < most; i++) out += "  " + text(v[i]) + "\n"; if (v.size() > most) out += "  + " + std::to_string(v.size() - most) + " more, shown by --full\n"; };
        show("Defined", defs, [](auto& x) { return x; }); show("Declared", decls, [](auto& x) { return x; });
        std::stable_sort(uses.begin(), uses.end(), [](auto& a, auto& b) { return a.first > b.first; });
        show(("Mentioned " + plural(total, "time") + " in " + plural(uses.size(), "file")).c_str(), uses, [](auto& x) { return x.second; });
        return out;
    }

    // ---------------------------------------------------------------- show and rename
    static bool is_cpp(const fs::path& p) { return is_source(p) && p.filename() != "CMakeLists.txt" && p.extension() != ".cmake"; }
    vector<Source> sources(bool windows = false) {      // windows: those written in XAML too
        vector<Source> v; walk(root, [&](const fs::path& p) { if (is_cpp(p) || (windows && is_markup(p))) { v.emplace_back(); v.back().path = p; v.back().rel = rep.rel(p.string()); } });
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.rel < b.rel; });
        std::atomic<size_t> next{0}; vector<std::thread> t; size_t n = std::min<size_t>(8, std::max(1u, std::thread::hardware_concurrency()));
        for (size_t k = 0; k < n; k++) t.emplace_back([&] { for (size_t i; (i = next++) < v.size();) { v[i].load(); } });
        for (auto& x : t) x.join();
        return v;
    }
    // The function, and of a long one only the part around a line that matters.
    string body(const Source& f, const Item& i, int at = 0) {
        string out = f.rel + ":" + std::to_string(i.line) + "\n"; int most = full ? 1000000 : 160, n = 0; bool part = at && !full && i.end - i.line > 80;
        for (int l = i.line; l <= i.end; l++) { if (part && l > i.line + 1 && l < at - 15) { out += "  ...\n"; l = at - 15; } if (part && l > at + 20) { out += "  ... up to line " + std::to_string(i.end) + "\n"; break; } if (++n > most) { out += "  ... " + std::to_string(i.end - l + 1) + " more lines, up to line " + std::to_string(i.end) + "\n"; break; } string no = std::to_string(l); out += string(no.size() < 5 ? 5 - no.size() : 0, ' ') + no + "  " + clip(f.line(l), 300) + "\n"; }
        return out;
    }
    static string place(const Source& f, int line) { auto* i = f.around(line, true); return f.rel + ":" + std::to_string(line) + (i ? "  in " + clip(Outline::show(*i), 110) : ""); }
    string show(const string& want) {
        auto all_ = sources(true); vector<string> names; for (auto& w : split(want, ' ')) if (!w.empty()) names.push_back(w); string out;
        // "Cart.Total" is Cart::Total in C#, and a test in C++
        auto find_ = [&](string n, vector<std::pair<const Source*, const Item*>>& defs, vector<std::pair<const Source*, const Item*>>& decls) {
            if (n.size() > 2 && n.ends_with("()")) n.resize(n.size() - 2); for (auto& f : all_) for (auto& i : f.items) if (!f.sharp() && i.kind == Item::Function && i.name.find("TEST") != i.name.npos && Galaxy::test_name(i) == n) defs.push_back({&f, &i}); if (!defs.empty()) return;
            if (has(n, ".") && n.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.~") == n.npos) for (size_t d; (d = n.find('.')) != n.npos;) n.replace(d, 1, "::");
            string last = Source::last(n), outer = n.size() > last.size() ? Source::last(n.substr(0, n.size() - last.size() - 2)) : ""; if (last.empty()) return;
            for (auto& f : all_) for (auto& i : f.items) if (Source::last(i.name) == last && (outer.empty() || f.owner(i) == outer)) (i.kind == Item::Declaration || i.kind == Item::Other ? decls : defs).push_back({&f, &i});
            if (defs.empty() && decls.empty() && !outer.empty()) for (auto& f : all_) for (auto& i : f.items) if (i.name == last && i.space.ends_with(outer)) (i.kind == Item::Declaration || i.kind == Item::Other ? decls : defs).push_back({&f, &i});
            if (string rough = roughly(last); defs.empty() && decls.empty()) for (auto& f : all_) for (auto& i : f.items) if (i.kind != Item::Other && roughly(Source::last(i.name)) == rough && (outer.empty() || roughly(f.owner(i)) == roughly(outer))) (i.kind == Item::Declaration ? decls : defs).push_back({&f, &i});
        };
        vector<std::pair<vector<std::pair<const Source*, const Item*>>, vector<std::pair<const Source*, const Item*>>>> found(names.size()); bool every = !names.empty();
        for (size_t i = 0; i < names.size(); i++) { find_(names[i], found[i].first, found[i].second); every = every && (!found[i].first.empty() || !found[i].second.empty()); }
        if (!every) {
            out = show_text(all_, want); vector<string> have, not_; for (size_t i = 0; i < names.size(); i++) (found[i].first.empty() && found[i].second.empty() ? not_ : have).push_back(names[i]); if (have.size() < not_.size() || names.size() > 6 || !out.starts_with("pitstop: nothing here")) return out;
            string l, rest; for (auto& n : not_) l += (l.empty() ? "" : " or ") + n; for (auto& n : have) rest += (rest.empty() ? "" : " ") + n; return "pitstop: nothing here is called " + l + "\n" + show(rest);       // some of the names do exist
        }
        Galaxy g(all_); std::map<string, int> at; for (size_t i = 0; i < g.fns.size(); i++) at[g.at((int)i) + " " + g.fns[i].name] = (int)i;
        for (size_t i = 0; i < names.size(); i++) out += (i ? "\n----------\n" : "") + show_one(all_, g, at, names[i], found[i].first, found[i].second, names.size() > 1);
        return out;
    }
    string show_one(const vector<Source>& all_, const Galaxy& g, const std::map<string, int>& at, const string& want, vector<std::pair<const Source*, const Item*>>& defs, const vector<std::pair<const Source*, const Item*>>& decls, bool brief) {
        string name = want; if (size_t d = name.find_last_of(".:"); d != name.npos) name = name.substr(d + 1); if (string real = Source::last((defs.empty() ? decls : defs)[0].second->name); roughly(real) == roughly(name)) name = real; string last = name, out; size_t most = full ? 100000 : brief ? 6 : 15;
        auto list = [&](const string& title, const vector<string>& v) { if (v.empty()) return; out += "\n" + title + "\n"; for (size_t i = 0; i < v.size() && i < most; i++) out += "  " + v[i] + "\n"; if (v.size() > most) out += "  + " + std::to_string(v.size() - most) + " more, shown by --full\n"; };
        // A class before its constructors
        std::stable_sort(defs.begin(), defs.end(), [](auto& a, auto& b) { return (a.second->kind == Item::Type) > (b.second->kind == Item::Type); });
        for (size_t i = 0; i < defs.size() && i < (full ? 1000 : brief ? 1 : 3); i++) out += (i ? "\n" : "") + body(*defs[i].first, *defs[i].second);
        vector<string> rest; for (size_t i = full ? defs.size() : brief ? 1 : 3; i < defs.size(); i++) rest.push_back(defs[i].first->rel + ":" + std::to_string(defs[i].second->line) + "  " + Outline::show(*defs[i].second)); list("Also defined", rest);
        rest.clear(); for (auto& [f, i] : decls) rest.push_back(f->rel + ":" + std::to_string(i->line) + "  " + Outline::show(*i)); list("Declared", rest);

        // For a function, the map knows who calls it, and who calls those. For anything else, where its name stands.
        vector<int> own; for (auto& [f, i] : defs) if (string t = f->sharp() ? "" : Galaxy::test_name(*i); i->kind == Item::Function) if (auto x = at.find(f->rel + ":" + std::to_string(i->line) + " " + (t.empty() ? f->full(*i) : t)); x != at.end()) own.push_back(x->second); bool mapped = !own.empty() && own.size() == defs.size();
        auto line = [&](int i) { return g.at(i) + "  " + g.fns[(size_t)i].name; };
        if (mapped) {
            auto by = g.callers(); std::set<int> mine(own.begin(), own.end()), near, maybe; for (int i : own) for (int a : by[(size_t)i]) if (!mine.count(a)) near.insert(a); for (auto& [a, b] : g.maybe) if (mine.count(b) && !mine.count(a) && !near.count(a)) maybe.insert(a);
            auto split_up = [&](const std::set<int>& v, vector<string>& code, vector<string>& tests) { for (int i : v) (g.fns[(size_t)i].test ? tests : code).push_back(line(i)); };
            vector<string> code, tests; split_up(near, code, tests); list("Called by", code); rest.clear(); for (auto& f : all_) if (is_markup(f.rel)) each_name(f.code, last, [&](size_t p) { int l = f.line_of(p); rest.push_back(f.rel + ":" + std::to_string(l) + "  " + clip(trim(f.line(l)), 110)); }); bool window = !rest.empty(); list("Used in a window", rest); rest.clear(); vector<string> mt; split_up(maybe, rest, mt); rest.insert(rest.end(), mt.begin(), mt.end()); list("Perhaps called by", rest);
            auto r = Galaxy::reach(by, own); vector<std::pair<int, int>> far; std::set<int> places; size_t n = 0, deepest = 0; vector<std::pair<int, string>> reached;
            for (size_t i = 0; i < g.fns.size(); i++) if (r.steps[i] > 0) { bool t = g.fns[i].test || g.files[(size_t)g.fns[i].file].test; if (g.fns[i].test) reached.push_back({r.steps[i], g.fns[i].name}); else if (t && g.fns[i].name == "main") reached.push_back({r.steps[i], g.at((int)i)}); if (!t) { n++; places.insert(g.fns[i].file); deepest = std::max(deepest, (size_t)r.steps[i]); if (r.steps[i] > 1) far.push_back({r.steps[i], (int)i}); } }
            if (!far.empty()) { std::stable_sort(far.begin(), far.end()); rest.clear(); for (auto& [s, i] : far) rest.push_back(line(i) + "  (" + std::to_string(s) + " steps)"); size_t keep = most; if (!full) most = brief ? 3 : 8; list("In all, " + plural(n, "function") + " in " + plural(places.size(), "file") + " depend" + (n == 1 ? "s" : "") + " on it. Further away than one call", rest); most = keep; }
            std::stable_sort(reached.begin(), reached.end()); if (!reached.empty()) { out += "\n" + plural(reached.size(), "test") + (reached.size() == 1 ? " reaches it: " : " reach it: "); size_t k = 0; for (auto& [s, t] : reached) { if (k++ == (full ? 100000 : brief ? 4 : 10)) { out += ", ..."; break; } out += (k > 1 ? ", " : "") + t; } out += "\n"; } else if (near.empty() && maybe.empty() && !window) out += "\nNo call to it was found in this project\n"; else if (!g.fns.empty() && std::any_of(g.files.begin(), g.files.end(), [](auto& f) { return f.test; }) && std::none_of(own.begin(), own.end(), [&](int i) { return g.fns[(size_t)i].test; })) out += "\nNo test was found that reaches it\n";
        } else {
            std::map<string, std::pair<int, string>> seen; vector<string> order;
            for (auto& f : all_) {
                std::set<size_t> mine; for (auto& i : f.items) if (Source::last(i.name) == last) { bool first = true; each_name(f.code, last, [&](size_t p) { if (first && p >= f.starts[(size_t)i.line - 1]) mine.insert(p), first = false; }); }
                each_name(f.code, last, [&](size_t p) { if (mine.count(p)) return; int l = f.line_of(p); auto* in = f.around(l, true); string k = f.rel + "|" + (in ? std::to_string(in->line) : "top"); auto& e = seen[k]; if (!e.first++) { e.second = place(f, l); order.push_back(k); } });
            }
            rest.clear(); for (auto& k : order) rest.push_back(seen[k].second + (seen[k].first > 1 ? "  (" + std::to_string(seen[k].first) + " times)" : "")); list("Used by", rest);
        }
        // What it uses
        if (mapped && !brief) { std::set<int> uses; for (auto& [a, b] : g.calls) if (std::find(own.begin(), own.end(), a) != own.end()) uses.insert(b); rest.clear(); for (int i : uses) rest.push_back(line(i)); list("It uses", rest); }
        return out;
    }
    // Words from the screen, a log or an error message lead to the code that holds them.
    string show_text(const vector<Source>& all_, const string& want) {
        string low = lower(want), out; if (trim(want).empty()) return "pitstop: show what?\n"; vector<std::pair<int, string>> hits; struct In { const Source* f; const Item* i; int at; }; vector<In> in;
        auto add = [&](const Source& f, int l) { hits.push_back({order(f.rel), place(f, l) + "\n      " + clip(trim(f.line(l)), 140)}); auto* x = f.around(l); if (x && std::none_of(in.begin(), in.end(), [&](auto& y) { return y.i == x; })) in.push_back({&f, x, l}); };
        for (auto& f : all_) { string t = lower(f.text); int before = 0; for (size_t i = t.find(low); i != t.npos; i = t.find(low, i + low.size())) { int l = f.line_of(i); if (l != before) add(f, l); before = l; } }
        static const std::set<string> other = {".rc", ".ui", ".qml", ".json", ".xml", ".ini", ".resx", ".lua", ".toml", ".yaml", ".yml"}; std::error_code ec;
        walk(root, [&](const fs::path& p) { if (!other.count(lower(p.extension().string())) || fs::file_size(p, ec) > 2000000) return; string s = read_file(p), t = lower(s); size_t i = t.find(low); if (i != t.npos) hits.push_back({order(rep.rel(p.string())), rep.rel(p.string()) + ":" + std::to_string(1 + std::count(s.begin(), s.begin() + (long)i, '\n'))}); });
        bool exact = !hits.empty(); if (!exact && trim(want).find_first_of(" \t\n") != want.npos) for (auto& [f, l] : said(all_, want)) add(*f, l);
        if (hits.empty()) { out = similar(all_, trim(want)); return "pitstop: nothing here is called or says " + want + (out.empty() ? "\n" : ". Similar names:\n" + out); }
        std::stable_sort(hits.begin(), hits.end(), [](auto& a, auto& b) { return a.first < b.first; }); std::stable_sort(in.begin(), in.end(), [](auto& a, auto& b) { return order(a.f->rel) < order(b.f->rel); });
        size_t most = full ? 100000 : exact ? 12 : 5; out = exact ? plural(hits.size(), "line") + " with this text\n" : "No line has exactly this text. It is put together here, with values filled in\n"; for (size_t i = 0; i < hits.size() && i < most; i++) out += "  " + hits[i].second + "\n"; if (hits.size() > most) out += "  + " + std::to_string(hits.size() - most) + " more, shown by --full\n";
        size_t own = (size_t)std::count_if(in.begin(), in.end(), [&](auto& x) { return order(x.f->rel) == order(in[0].f->rel); }); if (own <= (full ? 1 : 2)) for (size_t i = 0; i < own; i++) out += "\n" + body(*in[i].f, *in[i].i, in[i].at);
        return out;
    }
    int rename(const string& from, const string& to) {
        auto good = [](const string& n) { return !n.empty() && !isdigit((unsigned char)n[0]) && std::all_of(n.begin(), n.end(), name_char); };
        if (!good(from) || !good(to) || from == to) { printf("pitstop: rename needs two different names, such as `pitstop rename old_name new_name`\n"); return NOT_SET_UP; }
        auto all_ = sources(true); std::map<string, string> owners; size_t places = 0, files = 0, texts = 0; string taken, text_at; std::set<Lang> in;
        for (auto& f : all_) for (auto& i : f.items) if (Source::last(i.name) == from || i.name == from) in.insert(is_script(f.lang()) ? f.lang() : Lang::Cpp); if (!in.empty()) std::erase_if(all_, [&](auto& f) { return !in.count(is_script(f.lang()) ? f.lang() : Lang::Cpp); });        // the same word in another language is another thing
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
    void remember(const std::map<string, string>& before, const vector<Failure>& bad) {
        auto old = good_stamps(), now_ = stamps(); string s, b; std::error_code ec; fs::create_directories(home / "good", ec);
        for (auto& [f, t] : now_) { auto o = old.find(f); bool same = o != old.end() && o->second == t; auto was = before.find(f); if (!same && was != before.end() && was->second == t) { fs::copy_file(root / f, kept(f), fs::copy_options::overwrite_existing, ec); same = !ec; } if (same) s += f + "\t" + t + "\n"; else if (o != old.end()) s += f + "\t" + o->second + "\n"; }
        for (auto& [f, t] : old) if (!now_.count(f)) fs::remove(kept(f), ec);
        for (auto& t : bad) b += t.name + "\n";
        write_file(home / "good" / "files", s); write_file(home / "good" / "failing", b);
    }
    string since_good(vector<std::pair<string, int>>* spots = nullptr) {
        auto old = good_stamps(), now_ = stamps(); if (old.empty()) return ""; string out; size_t n = 0, more = 0, most = full ? 1000 : 6;
        for (auto& [f, t] : now_) {
            auto o = old.find(f); if (o != old.end() && o->second == t) continue;
            if (o == old.end()) { if (n++ < most) out += "  " + f + " is new\n"; else more++; continue; }
            Source s; s.rel = f; s.text = read_file(root / f); s.read(); string was = read_file(kept(f)); if (was == s.text) continue;
            string last; for (auto& h : differences(split(was, '\n'), split(s.text, '\n'))) {
                bool blank = true; for (auto* v : {&h.old, &h.now}) for (auto& l : *v) blank = blank && trim(l).empty(); if (blank) continue; if (spots) for (int k = 0; k < std::max(1, (int)h.now.size()); k++) spots->push_back({f, h.line + k});
                if (n++ >= most) { more++; continue; }
                out += "  " + place(s, h.line) + "\n"; if (h.old.size() + h.now.size() <= 6) { for (auto& l : h.old) out += "    - " + clip(trim(l), 140) + "\n"; for (auto& l : h.now) out += "    + " + clip(trim(l), 140) + "\n"; }
            }
        }
        for (auto& [f, t] : old) if (!now_.count(f)) { if (n++ < most) out += "  " + f + " is gone\n"; else more++; }
        if (more) out += "  + " + std::to_string(more) + " more\n";
        return out;
    }

    // ---------------------------------------------------------------- called by the agent itself
    // Who depends on the function that was just edited. Said once for each function, and only when somebody does.
    string after_edit(const fs::path& mark, string& told) {
        std::error_code ec; auto since = fs::exists(mark, ec) ? fs::last_write_time(mark, ec) : fs::file_time_type::min(); vector<std::pair<string, int>> spots, fresh; since_good(&spots); std::map<string, bool> is_new;
        for (auto& x : spots) { auto [i, first] = is_new.insert({x.first, false}); if (first) i->second = fs::last_write_time(root / x.first, ec) >= since; if (i->second) fresh.push_back(x); } if (fresh.empty() || fresh.size() > 600) return "";
        Galaxy g(sources()); auto by = g.callers(); std::set<int> fns; for (auto& [f, l] : fresh) if (int i = g.around(f, l); i >= 0) fns.insert(i); string out; int n = 0;
        for (int i : fns) {
            auto& f = g.fns[(size_t)i]; if (f.test || g.files[(size_t)f.file].test || has(told, f.key + "\n")) continue; auto r = Galaxy::reach(by, {i}); vector<int> near; size_t all_ = 0, tests = 0;
            for (size_t k = 0; k < g.fns.size(); k++) if (r.steps[k] > 0) { if (g.fns[k].test) tests++; else if (!g.files[(size_t)g.fns[k].file].test) { all_++; if (r.steps[k] == 1) near.push_back((int)k); } } if (near.empty() || ++n > 3) continue; told += f.key + "\n";
            out += f.name + " is called by "; for (size_t k = 0; k < near.size() && k < 4; k++) out += (k ? ", " : "") + g.fns[(size_t)near[k]].name + " (" + g.at(near[k]) + ")"; if (near.size() > 4) out += " and " + std::to_string(near.size() - 4) + " more";
            if (all_ > near.size()) out += "; " + plural(all_, "function") + " depend on it in all"; out += tests ? "; " + plural(tests, "test") + (tests == 1 ? " reaches it" : " reach it") : "; no test reaches it"; out += ".\n";
        }
        return out.empty() ? "" : "From pitstop, about the code you just edited: " + trim(out);
    }
    // Names of code, file names and quoted words in what the person wrote, with the places they stand for.
    string in_prompt(const string& text) {
        if (text.size() > 20000) return ""; std::set<string> names, files, words;
        for (size_t i = 0; i < text.size();) {
            if (!name_char(text[i]) || (unsigned char)text[i] >= 128) { i++; continue; } size_t a = i; while (i < text.size() && ((name_char(text[i]) && (unsigned char)text[i] < 128) || (text[i] == ':' && i + 2 < text.size() && text[i + 1] == ':' && name_char(text[i + 2])) || (text[i] == ':' && text[i - 1] == ':') || (text[i] == '.' && i + 1 < text.size() && isalnum((unsigned char)text[i + 1])))) i++; string w = text.substr(a, i - a); if (w.size() < 4 || w.size() > 90) continue;
            string e = lower(fs::path(w).extension().string()); if (is_source("x" + e) && e != "") { files.insert(w); continue; } bool mixed = false; for (size_t k = 1; k < w.size(); k++) mixed = mixed || w[k] == '_' || w[k] == ':' || (isupper((unsigned char)w[k]) && islower((unsigned char)w[k - 1])) || (w[k] == '.' && k + 1 < w.size() && isupper((unsigned char)w[k + 1])); if (mixed || text.compare(i, 1, "(") == 0) names.insert(w);
        }
        for (auto& [o, c] : vector<std::pair<string, string>>{{"\"", "\""}, {"\xe2\x80\x9c", "\xe2\x80\x9d"}, {"\xc2\xab", "\xc2\xbb"}}) for (size_t p = text.find(o); p != text.npos;) { size_t a = p + o.size(), e = text.find(c, a); if (e == text.npos) break; if (string w = trim(text.substr(a, e - a)); w.size() > 4 && w.size() < 100 && !has(w, "\n") && !names.count(w) && !files.count(w)) words.insert(w); p = text.find(o, e + c.size()); }
        if (names.empty() && files.empty() && words.empty()) return ""; auto all_ = sources(); if (all_.empty()) return ""; vector<string> out; std::set<string> once; auto add = [&](const string& s) { if (out.size() < 8 && once.insert(s).second) out.push_back(s); };
        for (string n : names) {
            for (size_t d; (d = n.find('.')) != n.npos;) n.replace(d, 1, "::"); string last = Source::last(n), outer = n.size() > last.size() ? Source::last(n.substr(0, n.size() - last.size() - 2)) : ""; vector<string> hits;
            for (auto& f : all_) for (auto& i : f.items) if (Source::last(i.name) == last && (i.kind == Item::Function || i.kind == Item::Type) && (outer.empty() || f.owner(i) == outer)) hits.push_back(f.rel + ":" + std::to_string(i.line) + (i.end > i.line ? "-" + std::to_string(i.end) : "") + "  " + clip(Outline::show(i), 110)); if (hits.size() <= 3) for (auto& h : hits) add(h);
        }
        for (auto& n : files) { vector<string> hits; for (auto& f : all_) if (f.rel == n || f.rel.ends_with("/" + n)) hits.push_back(f.rel); if (hits.size() <= 2) for (auto& h : hits) if (h != n) add(n + " is " + h); }
        for (auto& w : words) { vector<string> hits; for (auto& f : all_) for (size_t p = f.text.find(w); p != f.text.npos && hits.size() < 4; p = f.text.find(w, p + w.size())) hits.push_back(place(f, f.line_of(p))); if (hits.empty()) for (auto& [f, l] : said(all_, w)) hits.push_back(place(*f, l)); if (hits.size() <= 3) for (auto& h : hits) add("\"" + w + "\" is in " + h); }
        if (out.empty()) return ""; string s = "From pitstop, where this is in the code:"; for (auto& o : out) s += "\n  " + o; return s;
    }
    int hook(const string& self) {
        string in(std::istreambuf_iterator<char>(std::cin), {}); Json j = Json::parse(in); string ev = lower(j["hook_event_name"].text), dir = j["cwd"].text; std::error_code ec;
        if (dir.empty() && !j["workspace_roots"].items.empty()) dir = j["workspace_roots"].items[0].text;
        if (kWindows && dir.size() > 2 && dir[0] == '/' && dir[2] == ':') dir = dir.substr(1);
        if (!dir.empty()) fs::current_path(dir, ec);
        string who = j["conversation_id"].text + j["session_id"].text + j["agent_id"].text;
        if (ev == "pretooluse" || ev == "beforetool") {
            bool script = false; string to, cmd = instead_of(j["tool_input"]["command"].text, to, &script); if (cmd.empty()) return OK;
            if (!to.empty()) fs::current_path(to, ec);
            if (ec || !locate() || script != (mode == "scripts")) return OK;
            if (script) { string t = Json::parse(read_file(root / "package.json"))["scripts"]["test"].text; for (const char* w : {"lint", "prettier", "biome", "standard", "xo"}) if (has(t, w)) return OK; }        // that one looks at more than Pitstop does
            Json input = j["tool_input"]; field(input, "command", Json::Str).text = cmd;
            printf("{\"hookSpecificOutput\":{\"hookEventName\":%s,\"%s\":%s}}\n", escape(j["hook_event_name"].text).c_str(), ev == "beforetool" ? "tool_input" : "updatedInput", to_text(input).c_str()); return OK;
        }
        if (!locate()) return OK;
        if (ev == "userpromptsubmit") { if (string s = in_prompt(j["prompt"].text); !s.empty()) printf("{\"hookSpecificOutput\":{\"hookEventName\":\"UserPromptSubmit\",\"additionalContext\":%s}}\n", escape(s).c_str()); return OK; }
        fs::path mark = home / "edited" / hash_bytes(who).str();
        if (ev == "posttooluse" || ev == "aftertool") {
            string f = j["tool_input"]["file_path"].text; if (!f.empty() && !is_source(f)) return OK;
            if (!fs::exists(home / ".gitignore", ec)) write_file(home / ".gitignore", "*\n");
            note_project(root); string told = read_file(mark), more = after_edit(mark, told); write_file(mark, told); start_alone(self, "ahead", root);
            if (!more.empty()) printf(ev == "posttooluse" && j["hook_event_name"].text == "postToolUse" ? "{\"additional_context\":%s}\n" : "{\"hookSpecificOutput\":{\"hookEventName\":\"" "%s\",\"additionalContext\":%s}}\n", j["hook_event_name"].text == "postToolUse" ? escape(more).c_str() : j["hook_event_name"].text.c_str(), escape(more).c_str());
            return OK;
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
        if (s.size() < 2) return answer("You changed code and nothing has checked it yet. Run pitstop, and finish when it prints ok.");   // the first build can be long, so it is not done here
        put_env("PITSTOP_RUNNING", "");
        auto r = run(quote(self), root); s = split(read_file(home / "state"), '\n');
        if (r.code == OK || r.code == NOT_SET_UP || (s.size() > 1 && s[1] == "old")) return OK;
        return answer("The code is not finished yet. This is what pitstop says now:\n\n" + r.out + "\nFix it and run pitstop again. If you cannot fix it, tell the user plainly what still fails.");
    }
    int uninit() {
        locate(); std::error_code ec; if (fs::exists(home / "ahead", ec)) { write_file(home / "stop", ""); Lock lock(home / "lock", true); } for (auto& a : kAgents) printf("%s", set_hooks(root, a, false).c_str());
        string s = read_file(root / "AGENTS.md"); size_t b = s.find(kStart), e = s.find(kEnd);
        if (b != s.npos && e != s.npos) { s.erase(b, e + strlen(kEnd) - b); s = trim(s); if (s.empty()) fs::remove(root / "AGENTS.md", ec); else write_file(root / "AGENTS.md", s + "\n"); printf("removed the instructions from AGENTS.md\n"); }
        string c = read_file(root / "CLAUDE.md"); if (!fs::exists(root / "AGENTS.md", ec) && trim(c) == "@AGENTS.md") fs::remove(root / "CLAUDE.md", ec);
        fs::remove_all(home, ec); printf("pitstop: gone from this project\n"); return OK;
    }
    static constexpr const char *kStart = "<!-- pitstop:start -->", *kEnd = "<!-- pitstop:end -->";
    int init() {
        bool ready = locate(); std::error_code ec;
        if (!ready) {
            string sln, build_cmd = ""; bool net = false;
            walk(root, [&](const fs::path& p) { string e = lower(p.extension().string()); if ((e == ".sln" || e == ".slnx") && (sln.empty() || p.string().size() < sln.size())) sln = p.string(); net = net || is_project(p); });
            if (!sln.empty()) build_cmd = "msbuild " + quote(rep.rel(sln)) + " /m /v:m /nologo" + (net ? " /restore" : "") + " /p:Configuration=Debug" + (net ? "" : " /p:Platform=x64");
            write_file(root / ".pitstop.conf", "# The command that builds the project, run from this folder.\nbuild = " + build_cmd + "\n\n# The test programs it produces. * matches anything. Repeat the line for more.\ntests = *Debug/*test*.exe\ntests = *Debug/*Test*.exe\n" + (net ? "tests = *bin/Debug/*Tests.dll\n" : "") + "\n# For `pitstop release`: what customers get, and how it is built if not with Release in place of Debug.\n# ships = dist/*.exe\n# release = build-for-customers.bat\n");
            printf("pitstop: wrote .pitstop.conf%s\n", sln.empty() ? ", fill in `build` and `tests`" : ", check `build` and `tests`");
        }
        // Short on purpose. Agents know how to fix errors and write tests; they cannot know that this program exists.
        // Everything else is said by pitstop itself, at the moment it matters.
        bool scripts = mode == "scripts", cpp = mode != "dotnet"; string lang = mode == "custom" ? "code" : cpp ? "C++ code" : "C# code"; if (scripts) { std::set<string> in; walk(root, [&](const fs::path& p) { if (!script_file(p)) return; Lang l = lang_of(p); string e = lower(p.extension().string()); in.insert(l == Lang::Python ? "Python" : l == Lang::Luau ? "Luau" : has(e, "ts") ? "TypeScript" : "JavaScript"); }); lang = in.size() == 1 ? *in.begin() + " code" : "code"; }
        string a = "<!-- pitstop:start -->\nAfter editing " + lang + ", run `pitstop` instead of the " + (scripts ? "tests" : cpp ? "compiler or the tests" : "build or the tests") + ". The work is done when it prints `ok`.\n\n"
            "- `pitstop show <name>` prints a function, all that depends on it and the tests that reach it. It takes several names, and text from the screen or a log. `pitstop map <file>` lists a file.\n"
            "- `pitstop rename <old> <new>` changes a name everywhere and checks the result.\n" + (mode == "cmake" ? "- `pitstop check --asan` also finds memory bugs.\n" : "") +
            (scripts ? "" : "- `pitstop release` checks the version that customers get. Run it before publishing.\n") + "- A bug fix comes with a test that fails without it. Never weaken a test to make it pass.\n<!-- pitstop:end -->\n";
        string s = read_file(root / "AGENTS.md"); size_t b = s.find(kStart), e = s.find(kEnd);
        if (b != s.npos && e != s.npos) s.replace(b, e + strlen(kEnd) + (s[e + strlen(kEnd)] == '\n') - b, a); else s += (s.empty() ? "" : "\n") + a;
        write_file(root / "AGENTS.md", s); printf("pitstop: wrote the instructions for coding agents to AGENTS.md\n");
        string cl = read_file(root / "CLAUDE.md"); if (!has(cl, "AGENTS.md")) { write_file(root / "CLAUDE.md", "@AGENTS.md\n" + (cl.empty() ? "" : "\n" + cl)); printf("pitstop: CLAUDE.md now includes it\n"); }
        bool none = true; for (auto& g : kAgents) none = none && !fs::exists(root / g.sign, ec);
        for (auto& g : kAgents) if (fs::exists(root / g.sign, ec) || (none && &g == kAgents)) printf("pitstop: %s", set_hooks(root, g, true).c_str());
        if (!fs::exists(user_dir(".agents/skills/pitstop"), ec)) printf("pitstop: `pitstop plugin`, once on this computer, adds /pitstop and the live map to the ChatGPT and Claude apps\n");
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
        else if (!named && std::set<string>{"check", "init", "uninit", "map", "find", "show", "rename", "hook", "galaxy", "serve", "plugin", "ahead", "release", "slow"}.count(a)) { cmd = a; named = true; }
        else if ((cmd == "map" || cmd == "find" || cmd == "show" || cmd == "rename") && what.empty() && a[0] != '-') what = a;
        else if (cmd == "rename" && to.empty() && a[0] != '-') to = a;
        else if (cmd == "show" && a[0] != '-') what += " " + a;
        else {
            printf("pitstop %s: tells a coding agent whether its edit is good, in C++, C#, Python, JavaScript, TypeScript and Roblox Lua\n\n"
                "  pitstop                 look for mistakes, build, and run only the tests the edit reached\n  pitstop check --asan    the same, looking for memory bugs (C++ with CMake)\n"
                "  pitstop check --all     build and run everything again\n  pitstop check --full    print every error\n"
                "  pitstop release         build the version that customers get, test it, and look at the files they receive\n"
                "  pitstop show <name>     a function, all that depends on it, and the tests that reach it; also finds text, such as an error message\n  pitstop find <name>     where something is defined and used\n"
                "  pitstop map             a short tour of the project\n  pitstop map <file>      what is in a file, with line numbers\n"
                "  pitstop rename <a> <b>  change a name everywhere, check, and undo it if that breaks something\n"
                "  pitstop slow            what takes the time: tests, files and headers\n"
                "  pitstop init            connect the coding agents of this project\n  pitstop uninit          undo that\n"
                "  pitstop plugin          add the live map and /pitstop to the ChatGPT and Claude apps on this computer\n  pitstop galaxy          make the file that opens the map of this project in ChatGPT\n", VERSION);
            return a == "--help" || a == "-h" ? OK : NOT_SET_UP;
        }
    }
    if (cmd == "map") { t.locate(); printf("%s", (what.empty() ? t.map() : t.map_file(what)).c_str()); return OK; }
    if (cmd == "find") { t.locate(); printf("%s", t.find(what).c_str()); return OK; }
    if (cmd == "show") { t.locate(); tell(t.home, "{\"look\":" + escape(what) + "}"); printf("%s", t.show(what).c_str()); return OK; }
    if (cmd == "serve") return Serve().run();
    if (cmd == "ahead") return t.ahead();
    if (cmd == "release") return t.release();
    if (cmd == "slow") { printf("%s", t.slow().c_str()); return OK; }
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
