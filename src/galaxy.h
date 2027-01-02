// The project as a map that people can look at: every file, every function, and which function calls which.
// Read from the text alone. What is certain is drawn as a line; where a call could mean several functions, or the
// type behind it is not known, it is kept apart as a guess.
#pragma once
#include "agents.h"
#include "links.h"
#include "scripts.h"

struct Galaxy {
    struct File { string path; int lines = 0; bool test = false; vector<string> exts; };                     // db/log.h and db/log.cc are one file here
    struct Fn { string name; int file, ext, line, lines; bool test; Hash text; string key; };
    vector<File> files; vector<Fn> fns; vector<std::pair<int, int>> calls, maybe;

    static bool is_test(const string& rel) { string l = lower(rel); size_t a = l.rfind('/'); string f = a == l.npos ? l : l.substr(a + 1); return has("/" + l, "/test/") || has("/" + l, "/tests/") || has("/" + l, "/unittests/") || f.starts_with("test") || has(f, "_test") || has(f, "test.") || has(f, "tests.") || has(f, "_unittest") || has(f, "-test") || (is_script(lang_of(rel)) && (has("/" + l, "/__tests__/") || has(f, ".spec.") || has(f, "_spec.") || f == "conftest.py")); }
    // TEST(Cart, Total) is called Cart.Total, TEST_CASE("adds up") is called adds up.
    static string test_name(const Item& i) {
        if (!i.name.starts_with("TEST") && !i.name.starts_with("TYPED_TEST") && i.name != "SCENARIO" && i.name != "BOOST_AUTO_TEST_CASE") return "";
        size_t a = i.text.find(i.name + "("); if (a == i.text.npos) return ""; a += i.name.size() + 1; size_t b = i.text.rfind(')'); if (b == i.text.npos || b <= a) return "";
        string in = trim(i.text.substr(a, b - a)); if (in[0] == '"') return in.substr(1, in.find('"', 1) - 1);
        auto p = split(in, ','); return p.size() > 1 ? trim(p[0]) + "." + trim(p[1]) : trim(p[0]);
    }
    // Libraries that were copied in are not what anybody here is working on.
    static bool copied_in(const string& rel) { string l = "/" + lower(rel); for (const char* d : {"/third_party/", "/thirdparty/", "/third-party/", "/3rdparty/", "/3rd_party/", "/external/", "/externals/", "/extern/", "/vendor/", "/vendored/", "/deps/", "/_deps/", "/vcpkg/", "/vcpkg_installed/", "/packages/"}) if (has(l, d) && (d[1] != 'p' || !is_script(lang_of(rel)))) return true; if (is_script(lang_of(rel))) for (const char* d : {"/node_modules/", "/site-packages/", "/bower_components/", "/_index/", "/roblox_packages/", "/lune_packages/", "/_vendor/", "/typings/"}) if (has(l, d)) return true; return false; }
    explicit Galaxy(const vector<Source>& all) {
        vector<const Source*> src; for (auto& f : all) if (!copied_in(f.rel) && !is_markup(f.rel)) src.push_back(&f);
        if (src.empty()) for (auto& f : all) if (!is_markup(f.rel)) src.push_back(&f);
        std::map<string, int> at; std::unordered_map<string, int> twins; vector<Links::Input> in; vector<int> file_of, cpp_fn; vector<Scripts::Input> scripts; vector<int> script_fn; vector<const Source*> cpp_src, script_src; struct Top { const Source* f; int file, ext, input; }; vector<Top> tops;
        for (auto* f : src) {
            string ext = fs::path(f->rel).extension().string(), stem = f->rel.substr(0, f->rel.size() - ext.size()); auto [it, fresh] = at.insert({stem, (int)files.size()}); if (fresh) files.push_back({stem, 0, is_test(f->rel), {}});
            auto& file = files[it->second]; file.lines += (int)f->starts.size(); file.exts.push_back(ext); const bool script = is_script(f->lang()); if (script) script_src.push_back(f); else { cpp_src.push_back(f); file_of.push_back(it->second); } const char* dot = f->dot(); vector<std::pair<int, int>> inner;
            if (script) for (auto& i : f->items) if (i.kind == Item::Function) inner.push_back({i.line, i.end});
            for (auto& i : f->items) {
                if (i.kind != Item::Function || i.name.empty()) continue;
                string t = f->sharp() || script ? i.test && script ? f->full(i) : "" : test_name(i), last = Source::last(i.name), owner = t.empty() ? f->owner(i) : ""; if (t.empty() && (last.empty() || (!name_char(last[0]) && last[0] != '~'))) continue;
                string name = !t.empty() ? t : owner.empty() ? last : owner + dot + last, key = stem + "|" + name; int n = twins[key]++;
                size_t b = f->starts[i.line - 1], e = i.end < (int)f->starts.size() ? f->starts[i.end] : f->text.size(); bool test = !t.empty() || i.test;
                fns.push_back({name, it->second, (int)file.exts.size() - 1, i.line, i.end - i.line + 1, test, script ? without(*f, i.line, i.end, inner) : hash_bytes(string_view(f->text).substr(b, e - b)), key + (n ? "#" + std::to_string(n) : "")});
                if (script) { scripts.push_back({f, &i, it->second, file.test || test}); script_fn.push_back((int)fns.size() - 1); } else { in.push_back({f, &i, it->second, file.test || test}); cpp_fn.push_back((int)fns.size() - 1); }
            }
            if (script) { tops.push_back({f, it->second, (int)file.exts.size() - 1, (int)scripts.size()}); scripts.push_back({f, nullptr, it->second, file.test}); script_fn.push_back(-1); }
        }
        auto take = [&](const vector<vector<int>>& sure, const vector<vector<int>>& wide, const vector<int>& to) { for (size_t a = 0; a < to.size(); a++) { if (to[a] < 0) continue; for (int b : sure[a]) if (to[(size_t)b] >= 0) calls.push_back({to[a], to[(size_t)b]}); for (int b : wide[a]) if (to[(size_t)b] >= 0 && std::find(sure[a].begin(), sure[a].end(), b) == sure[a].end()) maybe.push_back({to[a], to[(size_t)b]}); } };
        if (!cpp_src.empty()) { Links links(cpp_src, file_of, in); take(links.sure, links.maybe, cpp_fn); } if (script_src.empty()) return;
        // What a script does outside of its functions, when it is loaded, is a star of its own, named after the file.
        Scripts links(script_src, scripts); for (auto& t : tops) if (!links.sure[(size_t)t.input].empty() || !links.maybe[(size_t)t.input].empty()) { string stem = files[(size_t)t.file].path; vector<std::pair<int, int>> inner; for (auto& i : t.f->items) if (i.kind == Item::Function) inner.push_back({i.line, i.end}); fns.push_back({fs::path(t.f->rel).filename().string(), t.file, t.ext, 1, (int)t.f->starts.size(), false, without(*t.f, 1, (int)t.f->starts.size(), inner), stem + "|" + files[(size_t)t.file].exts[(size_t)t.ext]}); script_fn[(size_t)t.input] = (int)fns.size() - 1; }
        take(links.sure, links.maybe, script_fn);
    }
    // The text of a function without the functions inside of it, which have a star of their own.
    static Hash without(const Source& f, int from, int to, const vector<std::pair<int, int>>& inner) {
        string t; for (int l = from; l <= to; l++) { int skip = 0; for (auto& [a, b] : inner) if (a == l && (a > from || b < to) && b > skip && !(a == from && b == to)) skip = b; if (skip > l || (skip == l && l > from)) { l = skip; continue; } t += f.line(l); t += '\n'; } return hash_bytes(t);
    }
    // Who calls each function. wide: also the calls that are only probable.
    vector<vector<int>> callers(bool wide = false) const { vector<vector<int>> by(fns.size()); for (auto* v : {&calls, &maybe}) if (v == &calls || wide) for (auto& [a, b] : *v) by[(size_t)b].push_back(a); return by; }
    // Everything that depends on these functions, step by step. steps: 0 for themselves, -1 for what they never reach.
    struct Reach { vector<int> steps, from; };
    static Reach reach(const vector<vector<int>>& by, const vector<int>& start) {
        Reach r{vector<int>(by.size(), -1), vector<int>(by.size(), -1)}; vector<int> todo; for (int i : start) if (r.steps[(size_t)i] < 0) { r.steps[(size_t)i] = 0; todo.push_back(i); }
        for (size_t k = 0; k < todo.size(); k++) for (int a : by[(size_t)todo[k]]) if (r.steps[(size_t)a] < 0) { r.steps[(size_t)a] = r.steps[(size_t)todo[k]] + 1; r.from[(size_t)a] = todo[k]; todo.push_back(a); }
        return r;
    }
    string at(int i) const { auto& f = fns[(size_t)i]; return files[(size_t)f.file].path + files[(size_t)f.file].exts[(size_t)f.ext] + ":" + std::to_string(f.line); }
    // The function that holds this line.
    int around(const string& rel, int line) const { int r = -1; for (size_t i = 0; i < fns.size(); i++) { auto& f = fns[i]; if (f.line <= line && line < f.line + f.lines && files[(size_t)f.file].path + files[(size_t)f.file].exts[(size_t)f.ext] == rel && (r < 0 || f.line >= fns[(size_t)r].line)) r = (int)i; } return r; }
    // The test on the map for a name that a test program printed: Cart.Total, or Shop.Tests.CartTests.Total(count: 3)
    // it("adds %i to %i"), test(`reads ${file}`): what stands for other words becomes a *
    static string pattern(const string& t) { string o; for (size_t i = 0; i < t.size(); i++) { if (t[i] == '%' && i + 1 < t.size() && (isalpha((unsigned char)t[i + 1]) || t[i + 1] == '#')) { o += '*'; i++; continue; } if (t[i] == '$' && i + 1 < t.size() && (t[i + 1] == '{' || isalpha((unsigned char)t[i + 1]))) { o += '*'; if (t[i + 1] == '{') { int d = 0; for (i++; i < t.size(); i++) { if (t[i] == '{') d++; else if (t[i] == '}' && --d == 0) break; } } else while (i + 1 < t.size() && (name_char(t[i + 1]) || t[i + 1] == '.')) i++; continue; } o += t[i]; } return o; }
    int test(const string& name) const {
        if (size_t c = name.find("::"); c != name.npos && lang_of(name.substr(0, c)) == Lang::Script) {      // tests/cart.test.js::cart > adds up
            string path_ = name.substr(0, c), title = name.substr(c + 2); int r = -1; for (size_t i = 0; i < fns.size(); i++) if (fns[i].test && files[(size_t)fns[i].file].path + files[(size_t)fns[i].file].exts[(size_t)fns[i].ext] == path_) { if (fns[i].name == title) return (int)i; if (r < 0 && fns[i].name.find_first_of("%$") != string::npos && glob(pattern(fns[i].name), title)) r = (int)i; } return r;
        }
        if (size_t c = name.rfind("::"); c != name.npos) {      // tests/test_cart.py::TestCart::test_total[3]
            string last = name.substr(c + 2), path_ = name.substr(0, name.find("::")), cls = name.size() > path_.size() + 2 && c > path_.size() ? name.substr(path_.size() + 2, c - path_.size() - 2) : ""; if (size_t b = last.find('['); b != last.npos) last.resize(b); if (size_t d = cls.rfind("::"); d != cls.npos) cls = cls.substr(d + 2);
            for (size_t i = 0; i < fns.size(); i++) if (fns[i].test && fns[i].name == (cls.empty() ? last : cls + "." + last) && files[(size_t)fns[i].file].path + files[(size_t)fns[i].file].exts[(size_t)fns[i].ext] == path_) return (int)i;
        }
        string n = name.substr(0, name.find('(')), two = n; if (size_t d = n.rfind('.'); d != n.npos && d) if (size_t c = n.rfind('.', d - 1); c != n.npos) two = n.substr(c + 1); int r = -1;
        for (size_t i = 0; i < fns.size(); i++) if (fns[i].test && (fns[i].name == n || fns[i].name == name)) return (int)i; else if (fns[i].test && fns[i].name == two) r = (int)i; return r;
    }
    string json() const {
        string o = "\"files\":["; for (auto& f : files) { o += (o.back() == '[' ? "[" : ",[") + escape(f.path) + "," + std::to_string(f.lines) + "," + (f.test ? "1" : "0"); for (auto& e : f.exts) o += "," + escape(e); o += "]"; }
        o += "],\"fns\":["; for (auto& f : fns) o += (o.back() == '[' ? "[" : ",[") + escape(f.name) + "," + std::to_string(f.file) + "," + std::to_string(f.ext) + "," + std::to_string(f.line) + "," + std::to_string(f.lines) + "," + (f.test ? "1]" : "0]");
        for (auto* v : {&calls, &maybe}) { o += v == &calls ? "],\"calls\":[" : "],\"maybe\":["; for (auto& [a, b] : *v) o += (o.back() == '[' ? "" : ",") + std::to_string(a) + "," + std::to_string(b); }
        return o + "]";
    }
    // The same map apart from line numbers: then a page needs only those.
    string shape() const { string o; for (auto& f : files) o += f.path + "\n"; for (auto& f : fns) o += f.key + "\n"; for (auto& [a, b] : calls) o += std::to_string(a) + ">" + std::to_string(b) + " "; return hash_bytes(o).str(); }
    // What a test program printed, as the functions on the map that failed: by name, else by file and line, else the test's own file.
    std::set<string> broken(const string& test, const string& out) const {
        std::set<string> r; std::map<string, const Fn*> tests; for (auto& f : fns) if (f.test) tests[f.name] = &f;
        for (auto& l : split(out, '\n')) if (size_t p = l.find("[  FAILED  ] "); p != l.npos) { string n = l.substr(p + 13); n = n.substr(0, n.find_first_of(" ,(")); if (auto i = tests.find(n); i != tests.end()) r.insert(i->second->key); }
        if (int i = r.empty() ? this->test(test) : -1; i >= 0) return {fns[(size_t)i].key};
        if (r.empty()) for (auto& l : split(slashes(out), '\n')) for (auto& f : fns) { if (!files[f.file].test && !f.test) continue; string at = files[f.file].path + files[f.file].exts[f.ext]; size_t p = l.find(at); if (p == l.npos) { at = at.substr(at.rfind('/') + 1); p = l.find(at); if (p == l.npos || (p && l[p - 1] != '/')) continue; } p += at.size(); if (p + 1 < l.size() && (l[p] == ':' || l[p] == '(')) { int n = atoi(l.c_str() + p + (l.compare(p, 6, ":line ") == 0 ? 6 : 1)); if (n >= f.line && n < f.line + f.lines) r.insert(f.key); } }
        if (r.empty()) { string t = lower(fs::path(slashes(test)).stem().string()); for (auto& f : files) if (lower(f.path.substr(f.path.rfind('/') + 1)) == t) r.insert(f.path); }
        return r;
    }
};

// Written by check and show while somebody watches, one line for each step. Nobody watching: no file, no cost.
inline void tell(const fs::path& home, const string& line) { std::error_code ec; auto n = fs::file_size(home / "live", ec); if (!ec && n < 4000000) std::ofstream(home / "live", std::ios::app | std::ios::binary) << line << "\n"; }

inline fs::path user_dir(const char* name) { string h = user_folder(); return h.empty() ? fs::path() : fs::path(h) / name; }
inline fs::path recent_file() { const char* l = getenv("LOCALAPPDATA"); return (kWindows && l ? fs::path(l) / "Pitstop" : user_dir(".cache/pitstop")) / "recent"; }
// Which project the person is working in, for a map opened without naming one. Kept only once the plugin is installed.
inline void note_project(const fs::path& root) { std::error_code ec; auto f = recent_file(); if (fs::exists(f.parent_path(), ec) && trim(read_file(f)) != root.string()) write_file(f, root.string() + "\n"); }
