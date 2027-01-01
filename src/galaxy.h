// The project as a map that people can look at: every file, every function, and which function calls which.
// Read from the text alone. A call is left out when its name could mean several functions, so a line that is
// drawn can be trusted more than a line that is missing.
#pragma once
#include "agents.h"
#include "explore.h"

struct Galaxy {
    struct File { string path; int lines = 0; bool test = false; vector<string> exts; };                     // db/log.h and db/log.cc are one file here
    struct Fn { string name; int file, ext, line, lines; bool test; Hash text; string key; };
    vector<File> files; vector<Fn> fns; vector<std::pair<int, int>> calls;

    static bool is_test(const string& rel) { string l = lower(rel); size_t a = l.rfind('/'); string f = a == l.npos ? l : l.substr(a + 1); return has("/" + l, "/test/") || has("/" + l, "/tests/") || has("/" + l, "/unittests/") || f.starts_with("test") || has(f, "_test") || has(f, "test.") || has(f, "tests.") || has(f, "_unittest") || has(f, "-test"); }
    // TEST(Cart, Total) is called Cart.Total, TEST_CASE("adds up") is called adds up.
    static string test_name(const Item& i) {
        if (!i.name.starts_with("TEST") && !i.name.starts_with("TYPED_TEST") && i.name != "SCENARIO" && i.name != "BOOST_AUTO_TEST_CASE") return "";
        size_t a = i.text.find(i.name + "("); if (a == i.text.npos) return ""; a += i.name.size() + 1; size_t b = i.text.rfind(')'); if (b == i.text.npos || b <= a) return "";
        string in = trim(i.text.substr(a, b - a)); if (in[0] == '"') return in.substr(1, in.find('"', 1) - 1);
        auto p = split(in, ','); return p.size() > 1 ? trim(p[0]) + "." + trim(p[1]) : trim(p[0]);
    }
    // Libraries that were copied in are not what anybody here is working on.
    static bool copied_in(const string& rel) { string l = "/" + lower(rel); for (const char* d : {"/third_party/", "/thirdparty/", "/third-party/", "/3rdparty/", "/3rd_party/", "/external/", "/externals/", "/extern/", "/vendor/", "/vendored/", "/deps/", "/_deps/", "/vcpkg/", "/vcpkg_installed/", "/packages/"}) if (has(l, d)) return true; return false; }
    explicit Galaxy(const vector<Source>& all) {
        vector<const Source*> src; for (auto& f : all) if (!copied_in(f.rel)) src.push_back(&f);
        if (src.empty()) for (auto& f : all) src.push_back(&f);
        struct Known { int fn; string owner; const Source* f; bool local, test; }; std::unordered_map<string, vector<Known>> named; std::map<string, int> at; std::unordered_map<string, int> twins; vector<std::pair<const Source*, const Item*>> where; vector<string> owners;
        std::unordered_map<string, std::set<string>> parents;       // a class may call what the classes it derives from define
        for (auto* s : src) {
            auto& f = *s; for (auto& i : f.items) if (i.kind == Item::Type) if (size_t c = i.text.find(" : "); c != i.text.npos) for (size_t a = c + 3, n = i.text.size(); a < n;) { if (!name_char(i.text[a])) { a++; continue; } size_t b = a; while (a < n && name_char(i.text[a])) a++; parents[Source::last(i.name)].insert(i.text.substr(b, a - b)); }
            fs::path p = f.rel; string ext = p.extension().string(), stem = f.rel.substr(0, f.rel.size() - ext.size()); auto [it, fresh] = at.insert({stem, (int)files.size()}); if (fresh) files.push_back({stem, 0, is_test(f.rel), {}});
            auto& file = files[it->second]; file.lines += (int)f.starts.size(); file.exts.push_back(ext);
            for (auto& i : f.items) {
                if (i.kind != Item::Function || i.name.empty()) continue;
                string t = test_name(i), last = Source::last(i.name), owner = t.empty() ? f.owner(i) : ""; if (t.empty() && (last.empty() || (!name_char(last[0]) && last[0] != '~'))) continue;
                string name = !t.empty() ? t : owner.empty() ? last : owner + "::" + last, key = stem + "|" + name; int n = twins[key]++;
                size_t b = f.starts[i.line - 1], e = i.end < (int)f.starts.size() ? f.starts[i.end] : f.text.size();
                if (t.empty()) named[last].push_back({(int)fns.size(), owner, &f, owner.empty() && i.text.starts_with("static "), file.test});
                fns.push_back({name, it->second, (int)file.exts.size() - 1, i.line, i.end - i.line + 1, !t.empty(), hash_bytes(string_view(f.text).substr(b, e - b)), key + (n ? "#" + std::to_string(n) : "")}); where.push_back({&f, &i}); owners.push_back(t.empty() ? owner : t.substr(0, t.find('.')));      // TEST_F(CartTest, Total) can use what CartTest has
            }
        }
        // What the variables of a file are: in "DB* db_;" db_ is a DB. Then db_->Put() can only mean a few things.
        std::set<string> classes; for (auto& o : owners) classes.insert(o); for (auto& [c, p] : parents) classes.insert(c); classes.erase("");
        std::unordered_map<string, std::set<string>> children; for (auto& [c, ps] : parents) for (auto& p : ps) children[p].insert(c);
        auto related = [](auto& tree, const string& from) { std::set<string> r; vector<string> todo = {from}; while (!todo.empty()) { string c = todo.back(); todo.pop_back(); if (auto i = tree.find(c); i != tree.end()) for (auto& n : i->second) if (n != from && r.insert(n).second) todo.push_back(n); } return r; };
        std::map<string, std::unordered_map<string, std::set<string>>> vars;
        for (auto* f : src) {
            const string& c = f->code; auto& v = vars[f->rel.substr(0, f->rel.size() - fs::path(f->rel).extension().string().size())]; string was; size_t was_end = 0;
            for (size_t i = 0; i < c.size();) {
                if (!name_char(c[i])) { i++; continue; } size_t a = i; while (i < c.size() && name_char(c[i])) i++; string w = c.substr(a, i - a); if (w == "const" && !was.empty()) continue;
                if (!was.empty() && a > was_end && a - was_end < 8) { bool gap = true; for (size_t k = was_end; k < a; k++) gap = gap && strchr(" *&>\n", c[k]); size_t q = i; while (q < c.size() && c[q] == ' ') q++; if (gap && q < c.size() && strchr(";,=)({[:", c[q])) v[w].insert(was); }
                was = classes.count(w) ? w : ""; was_end = i;
            }
        }
        // Names that containers and streams of the standard library have too: after a dot they are probably theirs.
        static const std::set<string> theirs = {"size", "data", "empty", "clear", "begin", "end", "find", "count", "insert", "erase", "push_back", "pop_back", "emplace_back", "front", "back", "at", "get", "reset", "release", "str", "c_str", "append", "substr", "resize", "reserve", "swap", "open", "close", "read", "write", "lock", "unlock", "wait", "load", "store", "first", "second", "value", "length", "push", "pop", "top", "join", "detach", "emplace", "compare", "assign", "contains", "flush", "what", "good", "fail", "capacity", "notify_one", "notify_all"};
        static const std::set<string> words = {"if", "for", "while", "switch", "return", "sizeof", "catch", "new", "delete", "throw", "else", "do", "case", "defined", "assert", "decltype", "alignof", "static_cast", "reinterpret_cast", "const_cast", "dynamic_cast"};
        for (size_t me = 0; me < fns.size(); me++) {
            auto& [f, item] = where[me]; const string& c = f->code; size_t i = f->starts[item->line - 1], e = item->end < (int)f->starts.size() ? f->starts[item->end] : c.size(); std::set<int> seen; const string& own = owners[me];
            size_t open = c.find('{', i); if (open < e) i = open;
            while (i < e) {
                if (!name_char(c[i])) { i++; continue; }
                size_t a = i; while (i < e && name_char(c[i])) i++;
                if (isdigit((unsigned char)c[a])) continue;
                string w = c.substr(a, i - a); auto it = named.find(w); if (it == named.end() || words.count(w)) continue;
                size_t q = i; while (q < e && c[q] == ' ') q++;
                if (q < e && c[q] == '<') { int d = 0; size_t z = q; for (; z < e && z < q + 120; z++) { if (c[z] == '<') d++; else if (c[z] == '>' && --d == 0) { q = z + 1; break; } else if (c[z] == ';' || c[z] == '{') break; } }
                bool call = q < e && c[q] == '(', member = a && (c[a - 1] == '.' || (c[a - 1] == '>' && a > 1 && c[a - 2] == '-')), self = member && a > 5 && c.compare(a - 6, 6, "this->") == 0, scoped = a > 1 && c[a - 1] == ':' && c[a - 2] == ':';
                string type; if (member && !self) { size_t z = a - (c[a - 1] == '.' ? 1 : 2), y = z; while (y && name_char(c[y - 1])) y--; auto& v = vars[files[fns[me].file].path]; if (auto t = v.find(c.substr(y, z - y)); y < z && t != v.end() && t->second.size() == 1) type = *t->second.begin(); }
                if (!type.empty()) {        // its own function, or the one it inherits, and those that replace it in derived classes
                    auto up = related(parents, type), down = related(children, type); std::set<int> to; const Known* mine = nullptr; bool tests = files[fns[me].file].test;
                    for (auto& k : it->second) if (k.owner == type || (!mine && up.count(k.owner))) mine = &k;
                    if (mine) to.insert(mine->fn);
                    for (auto& k : it->second) {
                        if (to.size() > 3 || !down.count(k.owner) || (k.test && !(tests && k.f == f))) continue;
                        bool twin = false; for (int t : to) twin = twin || fns[t].name == fns[k.fn].name;
                        if (!twin) to.insert(k.fn);
                    }
                    for (int t : to) if (t != (int)me && seen.insert(t).second) calls.push_back({(int)me, t});
                    continue;
                }
                if (member && !self && theirs.count(w)) continue;
                string outer; if (scoped) { size_t z = a - 2, y = z; while (y && name_char(c[y - 1])) y--; outer = c.substr(y, z - y); if (outer == "std") continue; }
                vector<const Known*> can; for (auto& k : it->second) if (!(k.local && k.f != f) && !(k.test && !files[fns[me].file].test)) can.push_back(&k);
                auto keep = [&](auto ok) { vector<const Known*> v; for (auto* k : can) if (ok(*k)) v.push_back(k); if (!v.empty()) can = v; return !v.empty(); };
                if (!call) { if (member || can.size() != 1 || !can[0]->owner.empty() || w.size() < 5) continue; }      // passed on by name, as a callback
                // Slice input(text) makes a variable, it does not call a function called input
                size_t z = a; while (z && (c[z - 1] == ' ' || c[z - 1] == '\n')) z--; if (call && !member && !scoped && z && z < a && name_char(c[z - 1])) { size_t y = z; while (y && name_char(c[y - 1])) y--; static const std::set<string> before = {"return", "else", "do", "case", "throw", "co_return", "co_await", "co_yield", "and", "or", "not", "new", "in"}; if (!before.count(c.substr(y, z - y))) continue; }
                if (call && !member && !scoped && z == a && z && c[z - 1] == '>') continue;
                if (scoped && !outer.empty()) { if (!keep([&](auto& k) { return k.owner == outer; }) && !keep([](auto& k) { return k.owner.empty(); })) continue; }
                else if (member && !self) { if (!keep([](auto& k) { return !k.owner.empty(); })) continue; }
                else if (!(!own.empty() && keep([&](auto& k) { return k.owner == own; })) && !keep([](auto& k) { return k.owner.empty(); })) { auto up = related(parents, own), down = related(children, own); if (!keep([&](auto& k) { return k.owner == w || up.count(k.owner); }) && !keep([&](auto& k) { return down.count(k.owner) && !k.test; })) continue; }
                auto one = [&] { for (auto* k : can) if (k->owner != can[0]->owner || fns[k->fn].file != fns[can[0]->fn].file) return false; return !can.empty(); };
                if (!one()) keep([&](auto& k) { return fns[k.fn].file == fns[me].file; });
                if (!one()) continue;
                if (int to = can[0]->fn; to != (int)me && seen.insert(to).second) calls.push_back({(int)me, to});
            }
        }
    }
    string json() const {
        string o = "\"files\":["; for (auto& f : files) { o += (o.back() == '[' ? "[" : ",[") + escape(f.path) + "," + std::to_string(f.lines) + "," + (f.test ? "1" : "0"); for (auto& e : f.exts) o += "," + escape(e); o += "]"; }
        o += "],\"fns\":["; for (auto& f : fns) o += (o.back() == '[' ? "[" : ",[") + escape(f.name) + "," + std::to_string(f.file) + "," + std::to_string(f.ext) + "," + std::to_string(f.line) + "," + std::to_string(f.lines) + "," + (f.test ? "1]" : "0]");
        o += "],\"calls\":["; for (auto& [a, b] : calls) o += (o.back() == '[' ? "" : ",") + std::to_string(a) + "," + std::to_string(b);
        return o + "]";
    }
    // The same map apart from line numbers: then a page needs only those.
    string shape() const { string o; for (auto& f : files) o += f.path + "\n"; for (auto& f : fns) o += f.key + "\n"; for (auto& [a, b] : calls) o += std::to_string(a) + ">" + std::to_string(b) + " "; return hash_bytes(o).str(); }
    // What a test program printed, as the functions on the map that failed: by name, else by file and line, else the test's own file.
    std::set<string> broken(const string& test, const string& out) const {
        std::set<string> r; std::map<string, const Fn*> tests; for (auto& f : fns) if (f.test) tests[f.name] = &f;
        for (auto& l : split(out, '\n')) if (size_t p = l.find("[  FAILED  ] "); p != l.npos) { string n = l.substr(p + 13); n = n.substr(0, n.find_first_of(" ,(")); if (auto i = tests.find(n); i != tests.end()) r.insert(i->second->key); }
        if (auto i = tests.find(test); r.empty() && i != tests.end()) r.insert(i->second->key);
        if (r.empty()) for (auto& l : split(slashes(out), '\n')) for (auto& f : fns) { if (!files[f.file].test && !f.test) continue; string at = files[f.file].path + files[f.file].exts[f.ext]; size_t p = l.find(at); if (p == l.npos) { at = at.substr(at.rfind('/') + 1); p = l.find(at); if (p == l.npos || (p && l[p - 1] != '/')) continue; } p += at.size(); if (p + 1 < l.size() && (l[p] == ':' || l[p] == '(')) { int n = atoi(l.c_str() + p + 1); if (n >= f.line && n < f.line + f.lines) r.insert(f.key); } }
        if (r.empty()) { string t = lower(fs::path(slashes(test)).stem().string()); for (auto& f : files) if (lower(f.path.substr(f.path.rfind('/') + 1)) == t) r.insert(f.path); }
        return r;
    }
};

// Written by check and show while somebody watches, one line for each step. Nobody watching: no file, no cost.
inline void tell(const fs::path& home, const string& line) { std::error_code ec; auto n = fs::file_size(home / "live", ec); if (!ec && n < 4000000) std::ofstream(home / "live", std::ios::app | std::ios::binary) << line << "\n"; }

inline fs::path user_dir(const char* name) { const char* h = getenv(kWindows ? "USERPROFILE" : "HOME"); return h ? fs::path(h) / name : fs::path(); }
inline fs::path recent_file() { const char* l = getenv("LOCALAPPDATA"); return (kWindows && l ? fs::path(l) / "Pitstop" : user_dir(".cache/pitstop")) / "recent"; }
// Which project the person is working in, for a map opened without naming one. Kept only once the plugin is installed.
inline void note_project(const fs::path& root) { std::error_code ec; auto f = recent_file(); if (fs::exists(f.parent_path(), ec) && trim(read_file(f)) != root.string()) write_file(f, root.string() + "\n"); }
