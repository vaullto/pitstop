// The tests of scripts. Python runs them in one process that writes down which functions each test used, which files it
// loaded and which it read. An edit is compared with that part by part, so a comment reaches nothing, and a change
// inside of one function reaches only the tests that went through it.
#pragma once
#include "galaxy.h"
#include "script_files.h"

struct Outcome { struct Bad { string name, how, text; }; size_t ran = 0, same = 0; vector<Bad> bad; vector<std::pair<double, string>> times; string log, trouble; bool found = false; };     // trouble: why nothing could run.  found: there are tests

inline uint64_t word(string_view s) { return hash_bytes(s).a; }
inline bool comment_at(const string& t, size_t a, Lang l) { char c = t[a], d = a + 1 < t.size() ? t[a + 1] : 0; if (a && (t[a - 1] == '"' || t[a - 1] == '\'' || t[a - 1] == '`')) return false; return l == Lang::Python ? c == '#' : l == Lang::Luau ? c == '-' && d == '-' : c == '/' && (d == '/' || d == '*'); }

// A file in the parts that can change on their own: its functions, its constants, and the rest.
struct Parts {
    struct Part { uint64_t hash = 0, head = 0; bool loud = false, asks = false, keeps = false; vector<uint64_t> words; int line = 0; string last; };      // loud: a change of it shows beyond those who call it.  asks: looks names up while it runs.  keeps: remembers its result
    std::map<string, Part> functions; std::map<string, uint64_t> names; uint64_t rest = 0; vector<uint64_t> rest_words; struct Span { int from, to; string key; }; vector<Span> spans; vector<std::pair<string, string>> imports;      // from where, and which name

    static void words_in(string_view s, vector<uint64_t>& out) { for (size_t i = 0; i < s.size();) { if (!name_char(s[i]) || isdigit((unsigned char)s[i])) { i++; continue; } size_t a = i; while (i < s.size() && name_char(s[i])) i++; out.push_back(word(s.substr(a, i - a))); } }
    static void tidy(vector<uint64_t>& v) { std::sort(v.begin(), v.end()); v.erase(std::unique(v.begin(), v.end()), v.end()); }
    // own: the classes of the project
    Parts(const Source& f, const std::set<string>& own) {
        const Lang lang = f.lang(); string clean = f.text; if (f.tree) for (auto [a, b] : f.tree->blank) if (comment_at(f.text, a, lang)) for (size_t k = a; k < b && k < clean.size(); k++) if (clean[k] != '\n') clean[k] = ' ';
        vector<char> owner(f.starts.size() + 2, 0); vector<const Item*> fns; for (auto& i : f.items) if (i.kind == Item::Function) fns.push_back(&i); auto line = [&](int l, const string& t) { size_t b = f.starts[(size_t)l - 1], e = (size_t)l < f.starts.size() ? f.starts[(size_t)l] : t.size(); string s = t.substr(b, e - b); while (!s.empty() && isspace((unsigned char)s.back())) s.pop_back(); return s; };
        std::map<string, int> twins; for (auto* i : fns) {
            string key = Source::last(i->name); for (int p = i->parent; p >= 0; p = f.items[(size_t)p].parent) key = Source::last(f.items[(size_t)p].name) + "." + key; if (int n = twins[key]++) key += "#" + std::to_string(n); Part p; p.line = i->line; p.last = Source::last(i->name); string t, c, head; bool in_head = true;
            for (int l = i->line; l <= i->end && l <= (int)f.starts.size(); l++) { bool inner = false; for (auto* j : fns) if (j != i && j->line >= i->line && j->end <= i->end && (j->line > i->line || j->end < i->end) && j->line == l) { t += "def " + j->name + " " + j->text + "\n"; l = j->end; inner = true; break; } if (inner) continue; string s = line(l, clean); if (trim(s).empty()) continue; t += s + "\n"; c += line(l, f.code) + "\n"; if (in_head && trim(s).starts_with("@")) head += trim(s) + "\n"; else in_head = false; }
            p.hash = word(t); p.head = word(head + i->text); words_in(c, p.words); tidy(p.words); for (const char* w : {"getattr", "hasattr", "setattr", "globals", "vars", "__dict__", "__subclasses__", "import_module", "inspect", "dir", "patch", "monkeypatch"}) if (std::binary_search(p.words.begin(), p.words.end(), word(w))) { p.asks = true; break; }
            string low = lower(c); p.keeps = has(lower(head), "cache") || has("\n" + c, " global ") || has(low, "cache") || has(low, "memo") || has(low, "_instance") || has(low, "singleton"); for (auto& l : split(head, '\n')) if (!l.empty() && !quiet(l)) p.loud = true; if (p.last.starts_with("__") || (i->parent >= 0 && f.items[(size_t)i->parent].kind == Item::Type && from_outside(f.items[(size_t)i->parent], own))) p.loud = p.loud || !i->test; spans.push_back({i->line, i->end, key}); functions[key] = std::move(p);
            for (int l = i->line; l <= i->end && l < (int)owner.size(); l++) owner[(size_t)l] = 1;
        }
        std::map<uint64_t, uint64_t> alias; std::set<int> imports; if (f.tree && f.tree->top) scan(f.tree->top, f.text, owner, alias, imports, clean); string t, c; for (int l = 1; l <= (int)f.starts.size(); l++) if (!owner[(size_t)l]) { string s = line(l, clean); if (trim(s).empty()) continue; t += s + "\n"; if (!imports.count(l)) c += line(l, f.code) + "\n"; }
        if (f.tree && f.tree->top) gather(f.tree->top); rest = word(t); words_in(c, rest_words); auto also = [&](vector<uint64_t>& v) { for (size_t k = 0, n = v.size(); k < n; k++) if (auto i = alias.find(v[k]); i != alias.end()) v.push_back(i->second); tidy(v); }; also(rest_words); for (auto& [k, p] : functions) also(p.words);
    }
    Parts() {}
private:
    void gather(const Node* n) { if (!n) return; if (n->k == Node::Import) { for (auto* b : *n) imports.push_back(n->is(Node::Member) ? std::pair(string(n->s), string(b->t)) : std::pair(string(b->t), string())); return; } if (n->k == Node::Name || n->k == Node::Str || n->k == Node::Lit) return; for (auto* x : {n->x, n->y, n->z}) gather(x); for (auto* c : *n) gather(c); }
    static bool quiet(const string& deco) { for (const char* w : {"@staticmethod", "@classmethod", "@property", "@functools.", "@cached_property", "@lru_cache", "@cache", "@wraps", "@abstractmethod", "@abc.", "@override", "@typing.", "@t.", "@overload", "@final", "@contextmanager", "@contextlib.", "@asynccontextmanager", "@pytest.mark", "@dataclass", "@mock.patch", "@patch", "@unittest.", "@skip"}) if (deco.starts_with(w)) return true; return deco.ends_with(".setter") || deco.ends_with(".getter") || deco.ends_with(".deleter"); }
    // Its base may call a method that nobody here calls.
    static bool from_outside(const Item& c, const std::set<string>& own) {
        size_t p = c.text.find('('); if (p == c.text.npos) return false; string b = c.text.substr(p + 1), w; for (char x : b + ")") { if (name_char(x)) { w += x; continue; } if (x == '.' || w.empty()) { w.clear(); continue; } if (x == '[' || x == ',' || x == ')' || x == ' ') { static const std::set<string> plain = {"object", "ABC", "Protocol", "Generic", "Exception", "ValueError", "RuntimeError", "Enum", "IntEnum", "StrEnum", "NamedTuple", "TypedDict"}; if (!own.count(w) && !plain.count(w)) return true; if (x == '[') return false; } w.clear(); } return false;
    }
    // Constants, at the top of the file and in its classes, and the lines of its imports.
    void scan(const Node* n, const string& text, vector<char>& owner, std::map<uint64_t, uint64_t>& alias, std::set<int>& imports, const string& clean) {
        std::map<string, int> count; for (auto* c : *n) if (c->k == Node::Assign) for (auto* t : *c) if (t->k == Node::Name) count[string(t->s)]++;
        for (auto* c : *n) {
            if (c->k == Node::Import) { for (int l = c->line; l <= c->last; l++) imports.insert(l); for (auto* b : *c) if (b->s != b->t && !b->t.empty()) { string_view t = b->t; if (size_t d = t.rfind('.'); d != t.npos) t = t.substr(d + 1); alias[word(b->s)] = word(t); } continue; }
            if (c->k == Node::Class) { scan(c, text, owner, alias, imports, clean); continue; } if (c->k != Node::Assign || c->n != 1 || c->v[0]->k != Node::Name || c->is(Node::Aug) || count[string(c->v[0]->s)] > 1 || c->v[0]->s.starts_with("__")) continue; bool free_ = true; for (int l = c->line; l <= c->last && l < (int)owner.size(); l++) free_ = free_ && !owner[(size_t)l]; if (!free_ || c->x == nullptr || c->x->k == Node::Func || c->x->k == Node::Class) continue;
            string s = clean.substr(c->a, c->b > c->a ? c->b - c->a : 0); string key(c->v[0]->s); uint64_t& h = names[key]; h = h * 31 + word(s); for (int l = c->line; l <= c->last && l < (int)owner.size(); l++) owner[(size_t)l] = 2;
        }
    }
};

// Which file an import means.
class PythonModules {
    std::unordered_set<string> files, dirs; static string up(const string& d) { size_t c = d.rfind('/'); return c == d.npos ? "" : d.substr(0, c); }
    bool package(const string& d) const { return files.count(d.empty() ? "__init__.py" : d + "/__init__.py"); }
    static string join(const string& d, string_view dotted) { string p = d; for (size_t i = 0; i < dotted.size();) { size_t e = dotted.find('.', i); if (e == dotted.npos) e = dotted.size(); if (e > i) p += (p.empty() ? "" : "/") + string(dotted.substr(i, e - i)); i = e + 1; } return p; }
    bool there(const string& p) const { return files.count(p + ".py") || dirs.count(p); }
    // The files that are loaded on the way to a.b.c below this folder.
    void way(const string& d, string_view dotted, std::set<string>& out) const { for (size_t i = 0; i <= dotted.size();) { size_t e = dotted.find('.', i); if (e == dotted.npos) e = dotted.size(); string p = join(d, dotted.substr(0, e)); if (files.count(p + ".py")) out.insert(p + ".py"); if (package(p)) out.insert(p + "/__init__.py"); i = e + 1; } }
public:
    explicit PythonModules(const std::map<string, Parts>& parts) { for (auto& [f, p] : parts) { files.insert(f); for (string d = up(f);; d = up(d)) { if (!dirs.insert(d).second || d.empty()) break; } } }
    void find(const string& from, const string& dotted, const string& name, std::set<string>& out) const {
        string here = up(from), full = dotted; if (full.starts_with(".")) { size_t k = 1; for (; k < full.size() && full[k] == '.'; k++) here = up(here); full = full.substr(k); if (package(here)) out.insert(here.empty() ? "__init__.py" : here + "/__init__.py"); if (full.empty()) { way(here, name, out); return; } way(here, full, out); way(join(here, full), name, out); return; }
        string first = full.substr(0, full.find('.')); vector<string> at; for (string d = here;; d = up(d)) { at.push_back(d); if (d.empty()) break; } for (const char* d : {"src", "lib", "python", "source", "app"}) at.push_back(d); for (auto& d : dirs) if (!package(d)) at.push_back(d);
        for (auto& d : at) if (there(join(d, first))) { way(d, full, out); if (!name.empty() && name != "*") way(join(d, full), name, out); return; }
    }
};

class PythonTests {
    struct Kept { uint64_t rest = 0; std::map<string, std::pair<uint64_t, std::pair<uint64_t, bool>>> functions; std::map<string, uint64_t> names; };
    struct One { string file; char state = 'n'; double secs = 0; bool all = false; vector<int> code, loads, reads; };        // state: p passed, f failed, s skipped, n has to run
    fs::path root, dir, python_file; string python, runner, extra, about; double limit; std::map<string, Kept> was; std::map<string, Parts> parts; std::map<string, One> tests; vector<string> table, paths; std::map<string, int> table_at, path_at; std::map<string, string> data; std::set<string> whole, empty, dynamic, early;      // whole: files whose tests need each other.  empty: files that look like tests and have none.  dynamic: loaded by a name that is put together while the program runs.  early: functions that ran while files were loaded
    const vector<Source>& all;
    int fn(const string& k) { auto [i, fresh] = table_at.insert({k, (int)table.size()}); if (fresh) table.push_back(k); return i->second; }
    int path(const string& k) { auto [i, fresh] = path_at.insert({k, (int)paths.size()}); if (fresh) paths.push_back(k); return i->second; }
    static string line_safe(const string& s) { string o; for (char c : s) o += c == '\n' ? string("\\n") : c == '\t' ? string("\\t") : c == '\\' ? string("\\\\") : string(1, c); return o; }
    static string line_back(const string& s) { string o; for (size_t i = 0; i < s.size(); i++) { if (s[i] == '\\' && i + 1 < s.size()) { i++; o += s[i] == 'n' ? '\n' : s[i] == 't' ? '\t' : s[i]; } else o += s[i]; } return o; }
    static vector<int> ints(string_view s) { vector<int> v; int n = 0; bool in = false; for (char c : s) { if (c >= '0' && c <= '9') { n = n * 10 + (c - '0'); in = true; } else { if (in) v.push_back(n); n = 0; in = false; } } if (in) v.push_back(n); return v; }
    static vector<std::pair<int, int>> pairs(string_view f) { vector<std::pair<int, int>> v; for (size_t i = 0; i < f.size();) { int a = 0, b = 0; while (i < f.size() && isdigit((unsigned char)f[i])) a = a * 10 + (f[i++] - '0'); i++; while (i < f.size() && isdigit((unsigned char)f[i])) b = b * 10 + (f[i++] - '0'); i++; v.push_back({a, b}); } return v; }
    static string listed(const vector<int>& v) { string o; for (int x : v) { o += std::to_string(x); o += ' '; } return o; }

    void load() {
        string t = read_file(dir / "python.record"); string file, test; size_t i = 0; if (!t.starts_with("pitstop 1 ")) return;
        while (i < t.size()) {
            size_t e = t.find('\n', i); if (e == t.npos) e = t.size(); string_view l(t.data() + i, e - i); i = e + 1; if (l.size() < 2) continue; char k = l[0]; string_view r = l.substr(2);
            auto next = [&] { size_t s = r.find('\t'); string_view w = r.substr(0, s); r = s == r.npos ? string_view() : r.substr(s + 1); return w; };
            if (l.starts_with("pitstop 1 ")) about = string(l.substr(10)); else if (k == 'E') empty.insert(string(r)); else if (k == 'K') table.push_back(string(r)), table_at[table.back()] = (int)table.size() - 1; else if (k == 'A') paths.push_back(string(r)), path_at[paths.back()] = (int)paths.size() - 1;
            else if (k == 'P') { file = string(next()); was[file].rest = strtoull(string(next()).c_str(), nullptr, 16); } else if (k == 'f') { uint64_t a = strtoull(string(next()).c_str(), nullptr, 16), b = strtoull(string(next()).c_str(), nullptr, 16); bool loud = next() == "1"; was[file].functions[string(r)] = {a, {b, loud}}; } else if (k == 'c') { uint64_t a = strtoull(string(next()).c_str(), nullptr, 16); was[file].names[string(r)] = a; }
            else if (k == 'Y') dynamic.insert(string(r)); else if (k == 'O') early.insert(string(r)); else if (k == 'W') whole.insert(string(r)); else if (k == 'D') { string h(next()); data[string(r)] = h; }
            else if (k == 'T') { One o; o.state = next()[0]; o.secs = atof(string(next()).c_str()); o.all = next() == "1"; o.file = string(next()); test = line_back(string(r)); tests[test] = o; } else if (k == 'F') tests[test].code = ints(r); else if (k == 'M') tests[test].loads = ints(r); else if (k == 'R') tests[test].reads = ints(r);
        }
    }
    void save() {
        string o = "pitstop 1 " + about + "\n"; char b[80]; for (auto& x : table) o += "K " + x + "\n"; for (auto& x : paths) o += "A " + x + "\n";
        for (auto& [f, p] : parts) { snprintf(b, 80, "%llx", (unsigned long long)p.rest); o += "P " + f + "\t" + b + "\n"; for (auto& [k, x] : p.functions) { snprintf(b, 80, "%llx\t%llx\t%d\t", (unsigned long long)x.hash, (unsigned long long)x.head, (int)x.loud); o += "f " + string(b) + k + "\n"; } for (auto& [k, h] : p.names) { snprintf(b, 80, "%llx\t", (unsigned long long)h); o += "c " + string(b) + k + "\n"; } }
        for (auto& f : dynamic) o += "Y " + f + "\n"; for (auto& f : early) o += "O " + f + "\n"; for (auto& f : whole) o += "W " + f + "\n"; for (auto& f : empty) o += "E " + f + "\n"; std::set<int> read_; for (auto& [n, t] : tests) read_.insert(t.reads.begin(), t.reads.end()); for (auto& [f, h] : data) if (auto i = path_at.find(f); i != path_at.end() && read_.count(i->second)) o += "D " + h + "\t" + f + "\n";
        for (auto& [n, t] : tests) { snprintf(b, 80, "%c\t%.4f\t%d\t", t.state, t.secs, (int)t.all); o += "T " + string(b) + t.file + "\t" + line_safe(n) + "\n"; if (!t.code.empty()) o += "F " + listed(t.code) + "\n"; if (!t.loads.empty()) o += "M " + listed(t.loads) + "\n"; if (!t.reads.empty()) o += "R " + listed(t.reads) + "\n"; }
        write_file(dir / "python.record", o);
    }
    // What a test read from disk: a file by its content, a folder by what is in it.
    string content(const string& rel) const { std::error_code ec; fs::path p = root / rel; if (fs::is_directory(p, ec)) { std::set<string> n; for (fs::directory_iterator i(p, ec), e; !ec && i != e; i.increment(ec)) if (string f = i->path().filename().string(); f != "__pycache__" && f != ".pytest_cache") n.insert(f); string o; for (auto& x : n) o += x + "|"; return "d" + hash_bytes(o).str(); } if (!fs::exists(p, ec)) return "-"; return hash_bytes(read_file(p)).str(); }
    static bool test_file(const string& rel, const vector<string>& patterns) { string f = rel.substr(rel.rfind('/') == rel.npos ? 0 : rel.rfind('/') + 1); return std::any_of(patterns.begin(), patterns.end(), [&](auto& p) { return glob(p, f); }); }
public:
    vector<string> patterns = {"test_*.py", "*_test.py"}, test_paths; string config;
    PythonTests(const fs::path& r, const fs::path& d, const vector<Source>& sources, double limit_, const string& extra_) : root(r), dir(d), extra(extra_), limit(limit_), all(sources) {
        // What pytest is told in the files of the project
        for (const char* f : {"pytest.ini", ".pytest.ini", "pyproject.toml", "tox.ini", "setup.cfg"}) { string t = read_file(root / f); if (t.empty()) continue; for (const char* h : {"[pytest]", "[tool.pytest.ini_options]", "[tool:pytest]", "[tool.pytest]"}) if (size_t a = t.find(h); a != t.npos) { size_t e = t.find("\n[", a + 1); while (e != t.npos && t.compare(e, 7, "\n[tool.") != 0 && t.compare(e, 2, "\n[") == 0 && !isalpha((unsigned char)t[e + 2])) e = t.find("\n[", e + 1); config += t.substr(a, e == t.npos ? e : e - a); } }
        auto value = [&](const char* k) { vector<string> v; size_t a = config.find(string("\n") + k); if (a == config.npos) return v; size_t e = config.find('=', a); if (e == config.npos) return v; string s; for (size_t i = e + 1; i < config.size(); i++) { if (config[i] == '\n' && i + 1 < config.size() && !isspace((unsigned char)config[i + 1]) && config[i + 1] != '"' && config[i + 1] != '\'' && config[i + 1] != ']') break; s += config[i]; } for (char& c : s) if (strchr("[]\"',\n\t\r", c)) c = ' '; for (auto& w : split(s, ' ')) if (!w.empty()) v.push_back(w); return v; };
        if (auto v = value("python_files"); !v.empty()) patterns = v; test_paths = value("testpaths");
    }
    vector<string> files_with_tests() const { vector<string> v; for (auto& f : all) if (f.lang() == Lang::Python && test_file(f.rel, patterns) && (test_paths.empty() || std::any_of(test_paths.begin(), test_paths.end(), [&](auto& p) { string q = p; while (!q.empty() && q.back() == '/') q.pop_back(); return q == "." || f.rel.starts_with(q + "/") || glob(q + "/*", f.rel) || f.rel == q; }))) v.push_back(f.rel); return v; }

    // Finds the Python of the project: what .pitstop.conf says, its virtual environment, or the one on PATH.
    string find_python(const string& told) {
        std::error_code ec; if (!told.empty()) return told; vector<fs::path> at; for (const char* d : {".venv", "venv", "env", ".env"}) at.push_back(root / d); if (const char* v = getenv("VIRTUAL_ENV")) at.push_back(v); if (const char* v = getenv("CONDA_PREFIX")) at.push_back(v);
        for (auto& d : at) for (const char* p : {"bin/python", "Scripts/python.exe", "python.exe", "bin/python3"}) if (fs::is_regular_file(d / p, ec)) return quote((d / p).make_preferred().string());
        if (fs::exists(root / "uv.lock", ec) && !find_program("uv").empty()) return "uv run python"; if (fs::exists(root / "poetry.lock", ec) && !find_program("poetry").empty()) return "poetry run python";
        for (const char* p : {"python3", "python", "py"}) if (string f = find_program(p); !f.empty() && !has(slashes(f), "/WindowsApps/")) return quote(f); for (const char* p : {"python3", "python"}) if (string f = find_program(p); !f.empty()) return quote(f); return "";
    }
    // Runs what the edit can reach. only: nothing but these, for a second try.
    Outcome run_(const string& told, bool everything, const vector<string>* only = nullptr) {
        Outcome out; auto files = files_with_tests(); out.found = !files.empty(); if (!out.found) return out; python = find_python(told); if (python.empty()) { out.trouble = "the tests need Python, which is not installed or not on PATH (https://www.python.org/downloads)"; return out; }
        forget(); load(); vector<std::thread> t; std::mutex m; vector<const Source*> py; std::set<string> own; for (auto& f : all) if (f.lang() == Lang::Python) { py.push_back(&f); for (auto& i : f.items) if (i.kind == Item::Type) own.insert(Source::last(i.name)); } std::atomic<size_t> next{0}; auto work = [&] { for (size_t i; (i = next++) < py.size();) { Parts p(*py[i], own); std::lock_guard k(m); parts[py[i]->rel] = std::move(p); } }; for (size_t k = 1; k < std::min<size_t>(8, std::max(1u, std::thread::hardware_concurrency())) && py.size() > 20; k++) t.emplace_back(work); work(); for (auto& x : t) x.join();
        string now_about = environment(); if (now_about.empty()) { auto r = run(python + " -c " + quote("import sys; print(sys.version)"), root, 60); out.trouble = r.code ? "the Python of this project does not start: " + python + "\n" + Reporter::tail(r.out, 6) : "the tests need pytest, which this Python does not have: " + python + "\nInstall it with `" + python + " -m pip install pytest`"; return out; }
        if (everything || about != now_about) { for (auto& [n, x] : tests) x.state = 'n'; if (about != now_about) { tests.clear(); data.clear(); } } about = now_about;
        if (!only) reach(files); else for (auto& n : *only) if (auto i = tests.find(n); i != tests.end()) i->second.state = 'n';
        // Files to look into: those with a test that has to run, and those that Pitstop has not seen yet.
        std::set<string> known, go; for (auto& [n, x] : tests) { known.insert(x.file); if (x.state == 'n' || (x.state == 'f' && !only)) go.insert(x.file); } if (only) { go.clear(); for (auto& n : *only) if (auto i = tests.find(n); i != tests.end()) go.insert(i->second.file); } else for (auto& f : files) if ((!known.count(f) && !empty.count(f)) || changed_tests.count(f)) go.insert(f);
        for (auto i = tests.begin(); i != tests.end();) { std::error_code ec; if (!i->second.file.empty() && !fs::exists(root / i->second.file, ec)) i = tests.erase(i); else ++i; } std::erase_if(go, [&](auto& f) { std::error_code ec; return f.empty() ? false : !fs::exists(root / f, ec); });
        size_t before = tests.size(); if (go.empty()) { out.same = tests.size(); save(); return out; } for (auto& f : go) if (whole.count(f)) for (auto& [n, x] : tests) if (x.file == f) x.state = 'n'; save(); (void)before;

        write_file(dir / "tests.py", string(reinterpret_cast<const char*>(k_tests_py), sizeof k_tests_py)); fresh_code(); std::set<string> done, crashed; double t0 = now();
        for (int round = 0; round < 6; round++) {
            string skip, files_, only_, args; if (only) { for (auto& n : *only) if (!done.count(n)) only_ += (only_.empty() ? "" : ",") + escape(n); if (only_.empty()) break; } else for (auto& [n, x] : tests) if (go.count(x.file) && x.state != 'n' && x.state != 'f') skip += (skip.empty() ? "" : ",") + escape(n); if (!only) for (auto& n : done) skip += (skip.empty() ? "" : ",") + escape(n);
            bool every = !only && go.size() >= files.size() && known.empty(); for (auto& f : go) if (!f.empty()) files_ += (files_.empty() ? "" : ",") + escape(f); if (every && runner == "pytest") files_.clear(); for (auto& a : split(extra, ' ')) if (!a.empty()) args += (args.empty() ? "" : ",") + escape(a);
            write_file(dir / "plan.json", "{\"root\":" + escape(root.string()) + ",\"runner\":" + escape(runner) + ",\"files\":[" + files_ + "],\"skip\":[" + skip + "],\"only\":[" + only_ + "],\"args\":[" + args + "]}"); std::error_code ec; fs::remove(dir / "answers", ec);
            auto r = run(python + " " + quote((dir / "tests.py").string()) + " " + quote((dir / "plan.json").string()) + " " + quote((dir / "answers").string()), root, limit > 0 ? limit : 900); out.log += r.out + "\n"; string begun = read_answers(out, done, only != nullptr); if (begun.empty()) { if (!ended) out.bad.push_back({runner, r.late ? "ran longer than " + std::to_string((int)limit) + " seconds" : "could not start the tests", Reporter::tail(r.out, 20)}); break; }
            // It never came back from a test. That one failed, and the others still have to run.
            auto& x = tests[begun]; x.state = 'f'; if (x.file.empty()) x.file = begun.substr(0, begun.find("::")); out.bad.push_back({begun, r.late ? "ran longer than " + std::to_string((int)(now() - t0)) + " seconds" : "ended Python itself (exit code " + std::to_string(r.code) + ")", Reporter::tail(r.out, 12)}); out.ran++; done.insert(begun); if (r.late) { for (auto& [n, y] : tests) if (y.state == 'n') y.state = 'n'; break; }
        }
        if (!only && out.bad.empty()) { std::set<string> have; for (auto& [n, x] : tests) have.insert(x.file); empty.clear(); for (auto& f : files) if (!have.count(f)) empty.insert(f); }
        (void)crashed; out.same = tests.size() > done.size() ? tests.size() - done.size() : 0; save(); return out;
    }
    void run_whole(const string& file) { string t = read_file(dir / "python.record"); write_file(dir / "python.record", t + "W " + file + "\n"); }       // its tests need each other
    string file_of(const string& test) const { auto i = tests.find(test); return i == tests.end() ? test.substr(0, test.find("::")) : i->second.file; }
    size_t in_file(const string& f) const { size_t n = 0; for (auto& [k, x] : tests) n += x.file == f; return n; }
    vector<string> all_of_loaded(const string& f) { if (tests.empty()) { load(); auto v = all_of(f); forget(); return v; } return all_of(f); }
    void forget() { was.clear(); parts.clear(); tests.clear(); table.clear(); paths.clear(); table_at.clear(); path_at.clear(); data.clear(); whole.clear(); empty.clear(); dynamic.clear(); early.clear(); around.clear(); }
    vector<string> all_of(const string& f) const { vector<string> v; for (auto& [k, x] : tests) if (x.file == f) v.push_back(k); return v; }
private:
    // Python tells an old compiled file from a new one by its size and the second it was written in. Two edits in one second
    // that leave the size as it was would run the old code, so what was compiled of a changed file goes away first.
    void fresh_code() {
        std::map<string, string> old; for (auto& l : split(read_file(dir / "compiled"), '\n')) if (size_t t = l.rfind('\t'); t != l.npos) old[l.substr(0, t)] = l.substr(t + 1); std::error_code ec; string s;
        for (auto& f : all) if (f.lang() == Lang::Python) {
            string t = std::to_string(fs::file_size(f.path, ec)) + "." + std::to_string(fs::last_write_time(f.path, ec).time_since_epoch().count()); s += f.rel + "\t" + t + "\n"; if (old[f.rel] == t) continue;
            fs::path d = f.path.parent_path() / "__pycache__"; string stem = f.path.stem().string() + "."; vector<fs::path> gone; for (fs::directory_iterator i(d, ec), e; !ec && i != e; i.increment(ec)) if (string n = i->path().filename().string(); n.starts_with(stem) && n.ends_with(".pyc")) gone.push_back(i->path()); for (auto& x : gone) fs::remove(x, ec);
        }
        write_file(dir / "compiled", s);
    }
    std::set<string> changed_tests; bool ended = false; std::map<string, std::set<string>> around;
    // All files that are loaded for the tests of this one.
    const std::set<string>& loaded_by(const string& file) {
        if (auto i = around.find(file); i != around.end()) return i->second; std::set<string> out = {file}; vector<string> todo = {file}; for (string d = file;;) { size_t c = d.rfind('/'); d = c == d.npos ? "" : d.substr(0, c); string f = d.empty() ? "conftest.py" : d + "/conftest.py"; if (parts.count(f) && out.insert(f).second) todo.push_back(f); if (d.empty()) break; }
        PythonModules m(parts); while (!todo.empty()) { string f = todo.back(); todo.pop_back(); auto p = parts.find(f); if (p == parts.end()) continue; if (!next_to.count(f)) { std::set<string> v; for (auto& [from, name] : p->second.imports) m.find(f, from, name, v); next_to[f] = v; } for (auto& x : next_to[f]) if (out.insert(x).second) todo.push_back(x); } return around[file] = out;
    }
    std::map<string, std::set<string>> next_to;
    // The version of Python, whether it has pytest, and which packages are installed. Asked once, and again when a package changes.
    string environment() {
        string id, keep = read_file(dir / "python"); auto l = split(keep, '\n'); std::error_code ec; auto sites = [&](const vector<string>& v) { string o; for (auto& p : v) { std::set<string> n; for (fs::directory_iterator i(p, ec), e; !ec && i != e; i.increment(ec)) if (string f = i->path().filename().string(); f.ends_with("-info") || f.ends_with(".egg-link") || f.ends_with(".pth")) n.insert(f); for (auto& x : n) o += x + "|"; } return hash_bytes(o).str(); };
        if (l.size() > 3 && l[0] == python) { runner = l[1]; vector<string> v(l.begin() + 3, l.end()); std::erase_if(v, [](auto& x) { return x.empty(); }); id = l[2] + sites(v); if (runner == "pytest" || !needs_pytest()) if (read_file(dir / "python.sites") == sites(v)) return about_of(id); }
        auto r = run(python + " -c " + quote("import sys,site,importlib.util as u;print('PIT',sys.version.split()[0],'pytest' if u.find_spec('pytest') else 'unittest');[print('SITE',p) for p in site.getsitepackages()+[site.getusersitepackages()]]"), root, 60); string version; vector<string> v; for (auto& x : split(r.out, '\n')) { if (x.starts_with("PIT ")) { auto w = split(x, ' '); if (w.size() > 2) { version = w[1]; runner = trim(w[2]); } } else if (x.starts_with("SITE ")) v.push_back(trim(x.substr(5))); } if (version.empty()) return ""; if (runner == "unittest" && needs_pytest()) return "";
        string s = python + "\n" + runner + "\n" + version + "\n"; for (auto& p : v) s += p + "\n"; write_file(dir / "python", s); write_file(dir / "python.sites", sites(v)); return about_of(version + sites(v));
    }
    string about_of(const string& id) const { return runner + "-" + word_text(id + config + extra); }
    static string word_text(const string& s) { char b[20]; snprintf(b, 20, "%llx", (unsigned long long)word(s)); return b; }
    bool needs_pytest() const { bool plain = false; for (auto& [f, p] : parts) if (test_file(f, patterns)) for (auto& [from, name] : p.imports) { if (from == "pytest" || from.starts_with("pytest.") || from.starts_with("_pytest")) return true; if (from.starts_with("unittest") || from == "django.test") plain = true; } return !plain; }

    // ---------------------------------------------------------------- which tests the edit reaches
    void reach(const vector<string>& files) {
        changed_tests.clear(); if (was.empty()) return; std::set<string> loud, moved; std::set<uint64_t> names; std::set<std::pair<string, string>> hit; bool defs = false, any = false;
        for (auto& [f, p] : parts) {
            auto o = was.find(f); if (o == was.end()) { any = true; if (f.ends_with("conftest.py")) { for (auto& [n, x] : tests) if (x.state != 'f') x.state = 'n'; return; } for (auto& [k, x] : p.functions) { names.insert(word(x.last)); defs = true; } continue; } auto& q = o->second; if (p.rest != q.rest) { loud.insert(f); any = true; }
            for (auto& [k, x] : p.functions) { auto i = q.functions.find(k); if (i == q.functions.end()) { any = true; if (x.last.starts_with("test") && !x.loud) { changed_tests.insert(f); continue; } defs = true; if (x.loud) loud.insert(f); else names.insert(word(x.last)); } else if (i->second.first != x.hash) { any = true; hit.insert({f, k}); if (i->second.second.first != x.head && (x.loud || i->second.second.second) && !x.last.starts_with("__")) loud.insert(f); if (x.last.starts_with("test") || i->second.second.first != x.head) changed_tests.insert(f); } }
            for (auto& [k, x] : q.functions) if (!p.functions.count(k)) { any = defs = true; hit.insert({f, k}); if (x.second.second) loud.insert(f); else names.insert(word(k.substr(k.rfind('.') == k.npos ? 0 : k.rfind('.') + 1))); changed_tests.insert(f); }
            for (auto& [k, h] : p.names) if (auto i = q.names.find(k); i == q.names.end() || i->second != h) { any = true; names.insert(word(k)); } for (auto& [k, h] : q.names) if (!p.names.count(k)) { any = true; names.insert(word(k)); } if (loud.count(f)) changed_tests.insert(f);
        }
        for (auto& [f, q] : was) if (!parts.count(f)) { any = true; loud.insert(f); } std::set<string> data_changed; for (auto& [f, h] : data) if (content(f) != h) { data_changed.insert(f); } any = any || !data_changed.empty(); if (!any) return;
        for (auto& f : loud) if (f.ends_with("conftest.py")) { string d = f.substr(0, f.size() - 11); for (auto& [n, x] : tests) if (x.file.starts_with(d) && x.state != 'f') x.state = 'n'; }
        // A result that was kept from an earlier test hides who depends on it. Those who mention such a function count as its users.
        auto touches = [&](const string& f, const string& k, const Parts::Part& x) { if (hit.count({f, k})) return true; if (x.asks && defs) return true; for (auto w : x.words) if (names.count(w)) return true; return false; };
        std::unordered_map<uint64_t, vector<std::pair<string, string>>> by_name; for (auto& [f, p] : parts) for (auto& [k, x] : p.functions) by_name[word(x.last)].push_back({f, k});
        std::set<std::pair<string, string>> kept_bad; for (auto& [f, p] : parts) for (auto& [k, x] : p.functions) if (x.keeps) { std::set<std::pair<string, string>> seen = {{f, k}}; vector<std::pair<string, string>> todo = {{f, k}}; bool bad = false; while (!todo.empty() && !bad && seen.size() < 400) { auto [a, b] = todo.back(); todo.pop_back(); auto& y = parts[a].functions[b]; if (touches(a, b, y) || loud.count(a)) { bad = true; break; } for (auto w : y.words) if (auto i = by_name.find(w); i != by_name.end() && i->second.size() < 6) for (auto& z : i->second) if (seen.insert(z).second) todo.push_back(z); } if (bad) { names.insert(word(x.last)); kept_bad.insert({f, k}); } } hit.insert(kept_bad.begin(), kept_bad.end());
        for (auto i = early.begin(); i != early.end();) { size_t c = i->find('|'); string f = i->substr(0, c), k = i->substr(c + 1); auto p = parts.find(f); auto x = p == parts.end() ? decltype(p->second.functions.find(k))() : p->second.functions.find(k); bool gone = p == parts.end() || x == p->second.functions.end(); if (gone || touches(f, k, x->second)) loud.insert(f); if (gone) i = early.erase(i); else ++i; }
        vector<char> code(table.size(), 0), load_(paths.size(), 0), read_(paths.size(), 0); for (size_t i = 0; i < table.size(); i++) { size_t c = table[i].find('|'); string f = table[i].substr(0, c), k = table[i].substr(c + 1); auto p = parts.find(f); if (p == parts.end()) { code[i] = 1; continue; } auto x = p->second.functions.find(k); code[i] = x == p->second.functions.end() || touches(f, k, x->second); }
        for (size_t i = 0; i < paths.size(); i++) { load_[i] = data_changed.count(paths[i]) != 0; read_[i] = load_[i]; }
        std::map<string, bool> module_hit, file_hit; auto module = [&](const string& f) { auto [i, fresh_] = module_hit.insert({f, false}); if (fresh_) { bool h = loud.count(f) != 0; if (auto p = parts.find(f); !h && p != parts.end()) for (auto w : p->second.rest_words) if (names.count(w)) { h = true; break; } i->second = h; } return i->second; };
        for (auto& f : dynamic) if (module(f)) { for (auto& [n, x] : tests) if (x.state != 'f') x.state = 'n'; return; } auto group = [&](const string& f) { auto [i, fresh_] = file_hit.insert({f, false}); if (fresh_) { bool h = false; for (auto& x : loaded_by(f)) if (module(x)) { h = true; break; } i->second = h; } return i->second; };
        for (auto& [n, x] : tests) { if (x.state == 'f' || x.state == 'n') continue; bool h = x.all || group(x.file); for (int c : x.code) if (h || code[(size_t)c]) { h = true; break; } for (int c : x.loads) h = h || load_[(size_t)c] || (parts.count(paths[(size_t)c]) && group(paths[(size_t)c])); for (int c : x.reads) h = h || read_[(size_t)c]; if (h) x.state = 'n'; } (void)files; (void)moved;
    }
    // Takes in what the run wrote down. Returns the test that had begun and never ended.
    string read_answers(Outcome& out, std::set<string>& done, bool second) {
        std::map<int, int> file; std::map<int, string> name; string begun; ended = false; std::set<string> came;
        for (auto& l : split(read_file(dir / "answers"), '\n')) {
            if (l.empty()) continue; Json j = Json::parse(l); if (j["file"].type == Json::Num && j["path"].type == Json::Str) { int n = atoi(j["file"].text.c_str()); name[n] = j["path"].text; file[n] = path(j["path"].text); continue; }
            if (j["begin"].type == Json::Str) { begun = j["begin"].text; continue; } if (j["collected"].type == Json::Obj) { if (second) continue; for (auto& [f, v] : j["collected"].fields) { std::set<string> ids; for (auto& x : v.items) ids.insert(x.text); for (auto i = tests.begin(); i != tests.end();) if (i->second.file == f && !ids.count(i->first)) i = tests.erase(i); else ++i; for (auto& x : ids) if (!tests.count(x)) { One o; o.file = f; tests[x] = o; } } continue; }
            if (j["loaded"].type == Json::Str) { for (int n : ints(j["loaded"].text)) if (auto i = name.find(n); i != name.end() && parts.count(i->second)) came.insert(i->second); for (auto& [f, l_] : pairs(j["early"].text)) if (auto n = name.find(f); n != name.end()) if (auto p = parts.find(n->second); p != parts.end()) if (string k = function_at(p->second, l_); !k.empty()) early.insert(n->second + "|" + k); continue; } if (j["done"].type == Json::Num) { ended = true; begun.clear(); continue; }
            if (j["t"].type != Json::Str) continue; string t = j["t"].text, o = j["o"].text; auto& x = tests[t]; x.file = j["file"].text; x.secs = atof(j["s"].text.c_str()); x.all = j["a"].text == "true"; x.state = o == "passed" ? 'p' : o == "skipped" ? 's' : 'f'; x.code.clear(); x.loads.clear(); x.reads.clear(); std::set<int> c;
            for (auto& [a, b] : pairs(j["f"].text)) { auto n = name.find(a); if (n == name.end()) continue; auto p = parts.find(n->second); if (p == parts.end()) continue; string k = function_at(p->second, b); if (!k.empty()) c.insert(fn(n->second + "|" + k)); }
            x.code.assign(c.begin(), c.end()); for (int n : ints(j["m"].text)) if (file.count(n)) x.loads.push_back(file[n]); for (int n : ints(j["d"].text)) if (file.count(n)) { x.reads.push_back(file[n]); string r = name[n]; if (!data.count(r) || fresh.insert(r).second) data[r] = content(r); } begun.clear(); if (done.insert(t).second) out.ran += x.state != 's'; if (x.secs > .05) out.times.push_back({x.secs, t}); if (x.state == 'f') out.bad.push_back({t, o == "error" ? "could not be loaded" : "failed", j["x"].text});
        }
        if (!came.empty()) { std::set<string> files; for (auto& [n, x] : tests) files.insert(x.file); for (auto& f : files) for (auto& x : loaded_by(f)) came.erase(x); dynamic.insert(came.begin(), came.end()); } return begun;
    }
    std::set<string> fresh;
    static string function_at(const Parts& p, int line) { const Parts::Span* r = nullptr; for (auto& s : p.spans) if (s.from <= line && line <= s.to && (!r || s.from >= r->from)) r = &s; return r ? r->key : ""; }
};
