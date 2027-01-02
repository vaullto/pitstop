// Which function calls which in Python, JavaScript, TypeScript and Luau. Nothing there says what a variable holds, so the
// values themselves are followed from where they are made to where they are used: through assignments, arguments,
// results, fields and modules. What cannot be known that way is kept apart as a guess, or left out.
#pragma once
#include "explore.h"
#include "names.h"
#include <deque>

class Scripts {
public:
    struct Input { const Source* src; const Item* item; int file; bool test; };     // no item: the code that runs when the file is loaded
    struct Problem { const Source* src; int line; string text, help, key; };        // key: the same for the same mistake on another line
    vector<vector<int>> sure, maybe; vector<Problem> problems;

    Scripts(const vector<const Source*>& srcs, const vector<Input>& in, bool look = false) : sure(in.size()), maybe(in.size()), looking(look), fns_in(in) {
        for (auto* f : srcs) if (f->tree && f->tree->top) { mods.push_back({f, f->tree.get(), (int)mods.size()}); by_path[f->rel] = (int)mods.size() - 1; }
        std::unordered_map<const Item*, int> at; std::unordered_map<const Source*, int> top; for (size_t i = 0; i < in.size(); i++) if (in[i].item) at[in[i].item] = (int)i; else top[in[i].src] = (int)i;
        for (auto& m : mods) { auto t = top.find(m.src); m.item = t == top.end() ? -1 : t->second; item_index[m.index].resize(m.src->items.size(), -1); for (size_t k = 0; k < m.src->items.size(); k++) if (auto i = at.find(&m.src->items[k]); i != at.end()) item_index[m.index][k] = i->second; }
        names_first(); fixtures();
        size_t bytes = 0; for (auto& m : mods) bytes += m.tree->text->size(); int most = bytes > 20000000 ? 3 : bytes > 4000000 ? 4 : 6;
        for (int k = 0; k < most; k++) { changed = false; pass(); if (!changed) break; } recording = true; pass(); link_messages(); frameworks(); if (looking) look_around();
        for (auto* v : {&sure, &maybe}) for (auto& x : *v) { std::sort(x.begin(), x.end()); x.erase(std::unique(x.begin(), x.end()), x.end()); }
    }

    static string without_comments(const string& t) { string o; bool in = false; for (size_t i = 0; i < t.size(); i++) { if (in) { o += t[i]; if (t[i] == '\\' && i + 1 < t.size()) o += t[++i]; else if (t[i] == '"') in = false; continue; } if (t[i] == '"') { in = true; o += t[i]; } else if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '/') { while (i < t.size() && t[i] != '\n') i++; } else if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '*') { i = t.find("*/", i + 2); if (i == t.npos) break; i++; } else o += t[i]; } return o; }
protected:
    // Only what each name means, without following what the variables hold.
    struct Names {}; static const vector<Input>& nobody() { static const vector<Input> v; return v; }
    Scripts(const vector<const Source*>& srcs, Names) : looking(false), fns_in(nobody()) { for (auto* f : srcs) if (f->tree && f->tree->top) { mods.push_back({f, f->tree.get(), (int)mods.size()}); by_path[f->rel] = (int)mods.size() - 1; } for (auto& m : mods) item_index[m.index].resize(m.src->items.size(), -1); names_first(); }
    static void forget(Node* n) { if (!n) return; n->ref = -1; n->f &= ~(unsigned)N::Fixed; forget(n->x); forget(n->y); forget(n->z); for (auto* c : *n) forget(c); }       // the numbers of an earlier round say nothing here
    void names_first() { for (auto& m : mods) forget(m.tree->top); places(); for (auto& m : mods) m.obj = object(Mod, m.index, m.tree->top); game(); packages(); folders(); for (auto& m : mods) bind(m); loose(); loose_js(); }
    using N = Node; enum : unsigned char { Any = 1, Via = 2, Full = 4 };        // Any: unknown things may be in it too.  Via: it came in through a parameter.  Full: too many things to be told apart
    struct Val { int set = 0; unsigned char f = 0; }; static unsigned char soft(Val v) { return v.f & (Any | Via); }
    enum Kind : char { Frame, Mod, Cls, Inst, Fun, Bnd, Way, Tab, Lst, Ext, Place };      // Bnd: a method with its self.  Way: a function that came in through a parameter
    // names: what the object has, each with its slot.  a: of a class its instance, of an instance its class, of a function its number, of anything from outside its name
    struct Obj { Kind k; int mod; Node* n; int outer = -1, a = -1, b = -1, elem = -1; vector<std::pair<int, int>> has = {}; vector<int> up = {}, down = {}; bool open = false, tuple = false; };
    struct Slot { Val v; int owner, name; Node* decl; char kind; };      // kind: v variable, p parameter, f function, c class, i import, m member
    struct Func { Node* n; int mod, frame, obj, ret, yield, self, item, cls, outer; vector<int> params; unsigned back = 0; bool gen = false, still = false, classm = false, getter = false, setter = false, lambda = false, wrapped = false, loose = false; int gen_obj = -1, named = -1; Val told = {}; };      // loose: reached through a name that is not known here.  told: what its declared type says, when that is from outside
    struct Module { const Source* src; Tree* tree; int index; int obj = -1, item = -1, top = -1, out = -1, cjs = -1; bool esm = false, common = false; vector<int> stars = {}; vector<std::pair<Node*, int>> free = {}; vector<std::pair<Node*, string>> missing = {}, asks = {}; bool is_package = false; string dir = {}; bool paged = false, more = false; };      // paged: an HTML page loads it with <script src>.  more: what it or its page loads besides is not here to read, so names may come from there
    struct Arg { int name; Val v; bool rest = false, all = false; Node* n = nullptr; };

    bool looking, recording = false, changed = false; const vector<Input>& fns_in; vector<Module> mods; std::map<int, vector<int>> item_index; std::unordered_map<string, int> by_path;
    std::unordered_map<string_view, int> ids; vector<string_view> names{""}; std::deque<string> own;
    vector<vector<int>> sets{{}}; vector<int> single{0}; std::unordered_map<uint64_t, int> unions; std::unordered_map<uint64_t, vector<int>> by_hash;
    vector<Obj> objs; vector<Slot> slots; vector<Func> fns;
    struct Flat { vector<uint64_t> k = vector<uint64_t>(1024); vector<int> v = vector<int>(1024); size_t n = 0; static size_t mix(uint64_t x) { x ^= x >> 31; x *= 0x9e3779b97f4a7c15ull; return (size_t)(x ^ x >> 29); }
        int find(uint64_t x) const { for (size_t i = mix(++x) & (k.size() - 1);; i = (i + 1) & (k.size() - 1)) { if (k[i] == x) return v[i]; if (!k[i]) return -1; } }
        void put(uint64_t x, int y) { if (n * 2 > k.size()) { auto a = std::move(k); auto b = std::move(v); k.assign(a.size() * 2, 0); v.assign(a.size() * 2, 0); n = 0; for (size_t i = 0; i < a.size(); i++) if (a[i]) put(a[i] - 1, b[i]); } x++; size_t i = mix(x) & (k.size() - 1); while (k[i] && k[i] != x) i = (i + 1) & (k.size() - 1); if (!k[i]) n++; k[i] = x; v[i] = y; } } at;
    int cur = -1, cur_mod = 0, cur_item = -1, cur_cls = -1; Lang lang = Lang::None;

    // ---------------------------------------------------------------- names, sets of values, objects
    int id(string_view s) { auto i = ids.find(s); if (i != ids.end()) return i->second; names.push_back(s); ids.emplace(s, (int)names.size() - 1); return (int)names.size() - 1; }
    int id_of(string s) { auto i = ids.find(s); if (i != ids.end()) return i->second; own.push_back(std::move(s)); return id(own.back()); }
    static uint64_t key(int a, int b) { return (uint64_t)(unsigned)a << 32 | (unsigned)b; }
    int keep(vector<int> v) { uint64_t h = 1469598103934665603ull; for (int x : v) h = (h ^ (uint64_t)x) * 1099511628211ull; auto& b = by_hash[h]; for (int s : b) if (sets[(size_t)s] == v) return s; sets.push_back(std::move(v)); b.push_back((int)sets.size() - 1); return b.back(); }
    Val one(int o) { if (o < 0) return {}; if (single.size() <= (size_t)o) single.resize(objs.size() + 64, 0); int& s = single[(size_t)o]; if (!s) s = keep({o}); return {s, 0}; }
    Val both(Val a, Val b) {
        unsigned char f = a.f | b.f; if (a.set == b.set || !b.set) return {a.set, f}; if (!a.set) return {b.set, f}; auto [i, fresh] = unions.insert({key(std::min(a.set, b.set), std::max(a.set, b.set)), 0}); if (!fresh) { if (i->second < 0) return {-i->second, (unsigned char)(f | Any | Full)}; return {i->second, f}; }
        vector<int> v; std::set_union(sets[(size_t)a.set].begin(), sets[(size_t)a.set].end(), sets[(size_t)b.set].begin(), sets[(size_t)b.set].end(), std::back_inserter(v)); 
        // A set that grows too large says little. What came in through parameters or from outside goes first.
        bool cut = false; if (v.size() > 16) { size_t ways = 0, out = 0, n = 0; for (int o : v) { auto k = objs[(size_t)o].k; if ((k == Way && ++ways > 10) || (k == Ext && ++out > 10) || n >= 80) { cut = true; continue; } v[n++] = o; } v.resize(n); }
        int s = keep(std::move(v)); i->second = cut ? -s : s; return {s, (unsigned char)(cut ? f | Any | Full : f)};
    }
    const vector<int>& of(Val v) const { return sets[(size_t)v.set]; }
    void join(int slot, Val v) { if (slot < 0) return; Val& s = slots[(size_t)slot].v; if (s.f & Full) return; Val n = both(s, v); if (n.set != s.set || n.f != s.f) { s = n; changed = true; } }
    Val val(int slot) const { return slot < 0 ? Val{} : slots[(size_t)slot].v; }
    int object(Kind k, int mod, Node* n, int outer = -1) { objs.push_back({k, mod, n, outer}); return (int)objs.size() - 1; }
    int loose_slot(int owner, int name, char kind, Node* decl = nullptr) { slots.push_back({{}, owner, name, decl, kind}); return (int)slots.size() - 1; }
    int find(int owner, int name) const { return at.find(key(owner, name)); }
    int slot(int owner, int name, char kind, Node* decl = nullptr) { int s = find(owner, name); if (s >= 0) { if (decl && !slots[(size_t)s].decl) slots[(size_t)s].decl = decl; return s; } s = loose_slot(owner, name, kind, decl); at.put(key(owner, name), s); objs[(size_t)owner].has.push_back({name, s}); return s; }
    void same(int owner, int name, int s) { if (find(owner, name) < 0) { at.put(key(owner, name), s); objs[(size_t)owner].has.push_back({name, s}); } }
    int elem(int o) { if (objs[(size_t)o].elem < 0) { int s = loose_slot(o, 0, 'm'); objs[(size_t)o].elem = s; } return objs[(size_t)o].elem; }
    int inst(int c) { if (objs[(size_t)c].a < 0) { int i = object(Inst, objs[(size_t)c].mod, objs[(size_t)c].n); objs[(size_t)i].a = c; objs[(size_t)c].a = i; } return objs[(size_t)c].a; }
    std::unordered_map<int, int> exts; int ext(const string& path) { int n = id_of(path.size() > 90 ? "?" : path); auto [i, fresh] = exts.insert({n, -1}); if (fresh) { int o = object(Ext, -1, nullptr); objs[(size_t)o].a = n; i->second = o; } return i->second; }
    string_view outside_name(int o) const { return names[(size_t)objs[(size_t)o].a]; }
    int at_call(Node* n, Kind k, int extra = 0) { if (n->ref < 0) { n->ref = object(k, cur_mod, n); for (int i = 0; i < extra; i++) object(Lst, cur_mod, n); } return n->ref; }

    // ---------------------------------------------------------------- where the files are
    std::unordered_map<string, int> dirs;        // folders of Python files, as objects
    string root;
    void places() {
        if (mods.empty()) return; string p = slashes(mods[0].src->path.string()), r = mods[0].src->rel; root = p.size() > r.size() && p.ends_with(r) ? p.substr(0, p.size() - r.size()) : "";
        for (auto& m : mods) { size_t c = m.src->rel.rfind('/'); m.dir = c == string::npos ? "" : m.src->rel.substr(0, c); m.is_package = m.tree->lang == Lang::Python && m.src->rel.ends_with("__init__.py"); }
    }
    void folders() { for (auto& m : mods) if (m.tree->lang == Lang::Python) for (string d = m.dir;;) { if (!dirs.count(d)) { auto i = by_path.find(d.empty() ? "__init__.py" : d + "/__init__.py"); dirs[d] = i != by_path.end() ? mods[(size_t)i->second].obj : object(Mod, -1, nullptr); objs[(size_t)dirs[d]].b = id_of(d); } if (d.empty()) break; size_t c = d.rfind('/'); d = c == string::npos ? "" : d.substr(0, c); } }
    // a.b inside of a folder: a/b.py, a/b/__init__.py or the folder a/b
    int python_in(const string& dir, string_view dotted) const { string p = dir; if (!dotted.empty()) { if (!p.empty()) p += '/'; for (char c : dotted) p += c == '.' ? '/' : c; } if (auto i = by_path.find(p + ".py"); i != by_path.end()) return mods[(size_t)i->second].obj; if (auto i = dirs.find(p); i != dirs.end()) return i->second; if (auto i = by_path.find(p + ".pyw"); i != by_path.end()) return mods[(size_t)i->second].obj; return -1; }
    static string up_from(const string& d) { size_t c = d.rfind('/'); return c == d.npos ? "" : d.substr(0, c); }
    bool has_init(const string& d) const { return by_path.count(d.empty() ? "__init__.py" : d + "/__init__.py"); }
    static bool standard(string_view top) {
        static const std::set<string_view> k = {"__future__", "_thread", "abc", "argparse", "array", "ast", "asyncio", "atexit", "base64", "bdb", "binascii", "bisect", "builtins", "bz2", "calendar", "cmath", "cmd", "code", "codecs", "codeop", "collections", "colorsys", "compileall", "concurrent", "configparser", "contextlib", "contextvars", "copy", "copyreg", "cProfile", "csv", "ctypes", "curses", "dataclasses", "datetime", "dbm", "decimal", "difflib", "dis", "doctest", "email", "encodings", "ensurepip", "enum", "errno", "faulthandler", "fcntl", "filecmp", "fileinput", "fnmatch", "fractions", "ftplib", "functools", "gc", "getopt", "getpass", "gettext", "glob", "graphlib", "grp", "gzip", "hashlib", "heapq", "hmac", "html", "http", "idlelib", "imaplib", "importlib", "inspect", "io", "ipaddress", "itertools", "json", "keyword", "lib2to3", "linecache", "locale", "logging", "lzma", "mailbox", "marshal", "math", "mimetypes", "mmap", "modulefinder", "msvcrt", "multiprocessing", "netrc", "nt", "ntpath", "numbers", "opcode", "operator", "optparse", "os", "pathlib", "pdb", "pickle", "pickletools", "pkgutil", "platform", "plistlib", "poplib", "posix", "posixpath", "pprint", "profile", "pstats", "pty", "pwd", "py_compile", "pyclbr", "pydoc", "queue", "quopri", "random", "re", "readline", "reprlib", "resource", "rlcompleter", "runpy", "sched", "secrets", "select", "selectors", "shelve", "shlex", "shutil", "signal", "site", "smtplib", "socket", "socketserver", "sqlite3", "ssl", "stat", "statistics", "string", "stringprep", "struct", "subprocess", "symtable", "sys", "sysconfig", "syslog", "tabnanny", "tarfile", "tempfile", "termios", "test", "textwrap", "threading", "time", "timeit", "tkinter", "token", "tokenize", "tomllib", "trace", "traceback", "tracemalloc", "tty", "turtle", "types", "typing", "unicodedata", "unittest", "urllib", "uuid", "venv", "warnings", "wave", "weakref", "webbrowser", "winreg", "winsound", "wsgiref", "xml", "xmlrpc", "zipapp", "zipfile", "zipimport", "zlib", "zoneinfo", "distutils", "imp", "asyncore", "asynchat", "cgi", "crypt", "pipes", "telnetlib"};
        return k.count(top);
    }
    // import a.b, as the file m says it: a module of the project, or -1 when it comes from somewhere else.
    int python_module(const Module& m, string_view dotted) const {
        if (dotted.starts_with(".")) { string d = m.dir; size_t k = 1; for (; k < dotted.size() && dotted[k] == '.'; k++) d = up_from(d); return python_in(d, dotted.substr(k)); }
        string_view top = dotted.substr(0, dotted.find('.')); vector<string> places_; for (string d = m.dir;; d = up_from(d)) { if (!has_init(d)) places_.push_back(d); if (d.empty()) break; } if (standard(top)) { int o = m.src->rel.ends_with("__init__.py") || has_init(m.dir) ? -1 : python_in(m.dir, top); return o >= 0 && o != m.obj && objs[(size_t)o].a >= 0 ? python_in(m.dir, dotted) : -1; }
        for (auto& d : places_) if (int o = python_in(d, top); o >= 0) if (int x = python_in(d, dotted); x >= 0) return x;
        for (const char* d : {"src", "lib", "python", "source", "app"}) if (python_in(d, top) >= 0) return python_in(d, dotted);
        if (has_init(m.dir)) { if (int x = python_in(m.dir, dotted); x >= 0) return x; }       // a script inside of a package, started by itself
        int only = -1; for (auto& [d, o] : dirs) if (!d.empty() && !has_init(d) && python_in(d, top) >= 0) { int x = python_in(d, dotted); if (only >= 0 && x != only) return -1; only = x; } return only;
    }

    // ---------------------------------------------------------------- which variable a name means
    Module* M = nullptr;
    int lookup(int scope, int name, bool python) const { bool first = true; for (int s = scope; s >= 0; s = objs[(size_t)s].outer) { if (objs[(size_t)s].k == Cls && (!first || !python)) continue; if (int x = find(s, name); x >= 0) return x; if (python || objs[(size_t)s].k == Cls) first = false; } return -1; }
    void bind(Module& m) {
        M = &m; cur_mod = m.index; lang = m.tree->lang; objs[(size_t)m.obj].a = m.index; Func f{m.tree->top, m.index, m.obj, -1, loose_slot(m.obj, 0, 'm'), -1, -1, m.item, -1, -1, {}}; f.still = true; m.top = (int)fns.size(); fns.push_back(f); cur = m.top;
        if (lang == Lang::Script) { bind_js(m); return; } if (lang == Lang::Python) declare(m.tree->top, m.obj); resolve(m.tree->top, m.obj);
        if (lang == Lang::Luau) { for (auto& [n, scope] : m.free) if (int s = find(m.obj, id(n->s)); s >= 0) n->ref = s; std::erase_if(m.free, [](auto& x) { return x.first->ref >= 0; }); }
    }
    // Python: every name that is assigned anywhere in a function belongs to all of it.
    void declare_target(Node* t, int scope, char kind = 'v') { if (!t) return; if (t->k == N::Name) slot(scope, id(t->s), kind, t); else if (t->k == N::List) for (auto* c : *t) declare_target(c, scope, kind); else if (t->k == N::Spread) declare_target(t->x, scope, kind); }
    void declare(Node* n, int scope) {
        if (!n) return;
        switch (n->k) {
            case N::Global: for (auto* g : *n) { int s = n->s == "nonlocal" ? lookup(objs[(size_t)scope].outer, id(g->s), true) : slot(M->obj, id(g->s), 'v', g); if (s >= 0) same(scope, id(g->s), s); } return;
            case N::Func: if (!n->is(N::Arrow)) { slot(scope, id(n->s), 'f', n); if (n->z) declare(n->z, scope); } for (auto* p : *n) declare(p->z, scope); return;
            case N::Class: slot(scope, id(n->s), 'c', n); if (n->x) declare(n->x, scope); return;
            case N::Assign: for (auto* t : *n) { declare_target(t, scope); if (t->k != N::Name) declare(t, scope); } declare(n->x, scope); return;
            case N::Each: case N::With: for (auto* t : *n) declare_target(t, scope); declare(n->x, scope); return;
            case N::Import: for (auto* b : *n) if (!b->is(N::Star) || n->is(N::Member)) { if (b->s != "*") slot(scope, id(b->s), 'i', b); } else slot(scope, id(b->s.substr(0, b->s.find('.'))), 'i', b); return;
            case N::List: case N::Dict: if (n->x) { walrus(n, scope); return; } break;
            case N::Name: case N::Str: case N::Lit: return;
            default: break;
        }
        declare(n->x, scope); declare(n->y, scope); declare(n->z, scope); for (auto* c : *n) declare(c, scope);
    }
    void walrus(Node* n, int scope) { if (!n || n->k == N::Func) return; if (n->k == N::Assign) for (auto* t : *n) declare_target(t, scope); walrus(n->x, scope); walrus(n->y, scope); for (auto* c : *n) walrus(c, scope); }

    int function(Node* n, int scope, int cls) {
        int o = object(Fun, cur_mod, n, scope), frame = object(Frame, cur_mod, n, scope); n->ref = o; int k = (int)fns.size(), item = n->aux >= 0 ? item_index[cur_mod][(size_t)n->aux] : -1; Func f{n, cur_mod, frame, o, loose_slot(frame, 0, 'm'), loose_slot(frame, 0, 'm'), -1, item, cls, cur, {}}; objs[(size_t)o].a = k; f.lambda = n->is(N::Arrow);
        if ((lang == Lang::Luau && n->is(N::Colon)) || (lang == Lang::Script && !n->is(N::Arrow))) { f.self = loose_slot(frame, id(lang == Lang::Luau ? "self" : "this"), 'p'); same(frame, id(lang == Lang::Luau ? "self" : "this"), f.self); } fns.push_back(f); vector<int> params;
        for (auto* p : *n) {
            if (lang == Lang::Python) { resolve(p->z, scope); resolve(p->y, scope); } else { resolve(p->y, scope); }
            int s = p->s.empty() && p->x ? loose_slot(frame, 0, 'p', p) : slot(frame, id(p->s), 'p', p); params.push_back(s); if (p->is(N::Rest)) { int l = object(Lst, cur_mod, p); slots[(size_t)s].v = one(l); slots[(size_t)s].kind = 'v'; } else if (p->is(N::KwRest)) { int l = object(Tab, cur_mod, p); objs[(size_t)l].open = true; slots[(size_t)s].v = one(l); slots[(size_t)s].kind = 'v'; }
        }
        fns[(size_t)k].params = params; int was = cur; cur = k; if (n->x) { if (lang == Lang::Python) { if (n->is(N::Arrow)) walrus(n->x, frame); else declare(n->x, frame); } resolve(n->x, frame); } cur = was; resolve(n->y, scope); return o;
    }
    void resolve(Node* n, int scope) {
        if (lang == Lang::Script) { resolve_js(n, scope); return; } if (!n) return; n->f &= ~(unsigned)N::Fixed; if (n->k != N::Func && n->k != N::Class) n->ref = -1;
        switch (n->k) {
            case N::Name: n->ref = lookup(scope, id(n->s), lang == Lang::Python); if (n->ref < 0) M->free.push_back({n, scope}); return;
            case N::Attr: n->aux = id(n->s); resolve(n->x, scope); return;
            case N::Func: {
                if (n->is(N::TypeOnly)) { n->ref = -1; return; } bool in_class = objs[(size_t)scope].k == Cls; if (n->z) resolve(n->z, scope); int o = function(n, scope, in_class && n->is(N::Decl) ? scope : -1); auto& f = fns[(size_t)objs[(size_t)o].a]; if (n->is(N::Decl) && !n->s.empty()) f.named = lookup(scope, id(n->s), lang == Lang::Python);
                if (lang == Lang::Python && n->z) for (auto* d : *n->z) { Node* x = d->k == N::Call ? d->x : d; string_view w = x ? x->s : string_view(); if (w == "staticmethod") f.still = true; else if (w == "classmethod") f.classm = true; else if (w == "property" || w == "cached_property" || w == "abstractproperty" || w == "hybrid_property" || w == "getter" || w == "cached") f.getter = f.getter || w != "cached"; else if (w == "setter" || w == "deleter") f.getter = f.getter || x->k == N::Attr; else if (w != "abstractmethod" && w != "override" && w != "final" && w != "wraps") f.wrapped = true; }
                if (lang == Lang::Python && in_class && (n->s == "__new__" || n->s == "__init_subclass__" || n->s == "__class_getitem__")) (n->s == "__new__" ? f.still : f.classm) = true; return;
            }
            case N::Class: {
                int c = object(Cls, cur_mod, n, scope); n->ref = c; if (!n->s.empty()) objs[(size_t)c].b = lookup(scope, id(n->s), lang == Lang::Python); if (n->z) resolve(n->z, scope); if (n->x) resolve(n->x, scope);
                if (lang == Lang::Python) for (auto* m : *n) declare(m, c); for (auto* m : *n) resolve(m, c); return;
            }
            case N::List: case N::Dict: {
                int o = object(n->k == N::List ? Lst : Tab, cur_mod, n); n->ref = o; objs[(size_t)o].tuple = n->is(N::Tuple); int in = scope; if (n->x) { in = object(Frame, cur_mod, n, scope); for (auto* e : *n->x) if (e->k == N::Each) for (auto* t : *e) declare_target(t, in); bool first = true; for (auto* e : *n->x) { if (e->k == N::Each) { resolve(e->x, first ? scope : in); e->ref = -1; for (auto* t : *e) resolve(t, in); first = false; } else resolve(e, in); } }
                for (auto* c : *n) resolve(c, in); resolve(n->y, scope); return;
            }
            case N::Import: if (lang == Lang::Python) python_import(n, scope); return;
            case N::Assign: if (lang == Lang::Luau) { luau_assign(n, scope); return; } break;
            case N::Each: if (lang == Lang::Luau) { resolve(n->x, scope); for (auto* t : *n) { int s = loose_slot(scope, id(t->s), 'v', t); hide(scope, id(t->s), s); t->ref = s; } return; } break;
            case N::Seq: if (n->is(N::Scope) && lang == Lang::Luau) { int in = object(Frame, cur_mod, n, scope); for (auto* c : *n) resolve(c, in); return; } break;
            case N::Global: for (auto* g : *n) g->ref = lookup(scope, id(g->s), true); return;
            case N::Return: if (n->is(N::Yield) && cur >= 0) fns[(size_t)cur].gen = true; break;
            default: break;
        }
        resolve(n->x, scope); resolve(n->y, scope); resolve(n->z, scope); for (auto* c : *n) resolve(c, scope);
    }
    void hide(int scope, int name, int s) { int old = find(scope, name); at.put(key(scope, name), s); if (old < 0) objs[(size_t)scope].has.push_back({name, s}); }       // a second `local x` hides the first
    void luau_assign(Node* n, int scope) {
        if (n->is(N::TypeOnly)) { for (auto* t : *n) { t->ref = slot(M->obj, id_of("type " + string(t->s)), 'v', t); type_of[t->ref] = n->x; } resolve(n->x, scope); return; }
        bool fn = n->is(N::Member) && n->x && n->x->k == N::Func; auto declare_them = [&] { for (auto* t : *n) { int s = loose_slot(scope, id(t->s), fn ? 'f' : 'v', t); hide(scope, id(t->s), s); t->ref = s; } };
        if (!n->is(N::Decl)) { for (auto* t : *n) { resolve(t, scope); if (t->k == N::Name && t->ref < 0) { t->ref = slot(M->obj, id(t->s), n->x && n->x->k == N::Func ? 'f' : 'v', t); M->free.pop_back(); } } resolve(n->x, scope); return; }
        resolve(n->y, scope); if (fn) { declare_them(); resolve(n->x, scope); } else { resolve(n->x, scope); declare_them(); }
    }
    struct Link { int mod; Node* import; Node* bind; int slot, scope; }; vector<Link> links;
    void python_import(Node* n, int scope) {
        if (n->is(N::Star)) { int o = python_module(*M, n->s); if (o >= 0) M->stars.push_back(o); else { M->stars.push_back(-1); } links.push_back({cur_mod, n, nullptr, -1, scope}); return; }
        for (auto* b : *n) { string_view first = !n->is(N::Member) && b->is(N::Star) ? b->s.substr(0, b->s.find('.')) : b->s; b->ref = lookup(scope, id(first), true); links.push_back({cur_mod, n, b, b->ref, scope}); }
    }
    
    // What the imports of a file stand for. target: a module of the project, or nothing when it comes from outside.
    struct Alias { int mod, slot, target, name; string outside; Node* n; bool whole; }; vector<Alias> aliases;
    void loose() {
        for (auto& l : links) {
            Module& m = mods[(size_t)l.mod]; if (!l.bind) continue; string t(l.bind->t);
            if (!l.import->is(N::Member)) { bool star = l.bind->is(N::Star); string first = star ? t.substr(0, t.find('.')) : t; int o = python_module(m, first), whole = star ? python_module(m, t) : o; aliases.push_back({l.mod, l.slot, o, 0, first, l.bind, true}); if (o >= 0 && whole < 0) m.missing.push_back({l.bind, t}); continue; }
            int o = python_module(m, l.import->s); string from(l.import->s); if (o >= 0 && objs[(size_t)o].a < 0 && !from.starts_with(".")) { inside_module(o, id(l.bind->t)); if (!found_) o = -1; } aliases.push_back({l.mod, l.slot, o, id(l.bind->t), from + "." + t, l.bind, false}); if (o < 0 && from.starts_with(".")) m.missing.push_back({l.bind, from});
        }
    }
    Val inside_module(int o, int name, int deep = 0) {        // a name of a module, as an import or an attribute sees it
        Val v; bool got = false; int f = objs[(size_t)o].a; bool mine = false; if (int s = find(o, name); s >= 0) { v = val(s); got = true; mine = slots[(size_t)s].kind == 'i' && !v.set; }
        if (!got && f >= 0 && deep < 8) for (int x : mods[(size_t)f].stars) { if (x < 0 || (objs[(size_t)x].a >= 0 && mods[(size_t)objs[(size_t)x].a].tree->odd)) v.f |= Any; if (x < 0) continue; if (int s = find(x, name); s >= 0) { v = both(v, val(s)); got = true; } else { Val w = inside_module(x, name, deep + 1); v = both(v, w); got = got || found_; } }
        if (!got || mine) { string dir = f >= 0 ? (mods[(size_t)f].is_package ? mods[(size_t)f].dir : string("?")) : string(names[(size_t)objs[(size_t)o].b]); if (dir != "?") if (int x = python_in(dir, names[(size_t)name]); x >= 0 && x != o) { v = both(v, one(x)); got = true; } }
        found_ = got; return v;
    }
    bool found_ = false;

    // ---------------------------------------------------------------- pytest: what a test asks for by the name of its parameters
    struct Fixture { int slot, fn, user; }; vector<Fixture> given; vector<std::pair<int, int>> always_runs;
    void fixtures() {
        std::map<int, vector<int>> by; vector<int> automatic; auto decorated = [&](const Func& f, string_view w) -> Node* { if (f.n && f.n->k == N::Func && f.n->z) for (auto* d : *f.n->z) { Node* x = d->k == N::Call ? d->x : d; if (x && x->s == w) return d; } return nullptr; };
        for (size_t k = 0; k < fns.size(); k++) { auto& f = fns[k]; if (mods[(size_t)f.mod].tree->lang != Lang::Python) continue; if (Node* d = decorated(f, "fixture")) { string_view n = f.n->s; bool all = false; if (d->k == N::Call) for (auto* a : *d) { if (a->k == N::Kw && a->s == "name" && a->x && a->x->k == N::Str) n = a->x->s; if (a->k == N::Kw && a->s == "autouse" && a->x && a->x->s == "True") all = true; } by[id(n)].push_back((int)k); if (all) automatic.push_back((int)k); } }
        auto distance = [&](int from, int to) { auto &a = mods[(size_t)from], &b = mods[(size_t)to]; if (from == to) return 0; if (!b.src->rel.ends_with("conftest.py")) return 1000; if (!b.dir.empty() && a.dir != b.dir && !a.dir.starts_with(b.dir + "/")) return 2000; return 100 - (int)std::count(b.dir.begin(), b.dir.end(), '/') - (b.dir.empty() ? 0 : 1); };
        static const std::set<string_view> around = {"setUp", "tearDown", "setUpClass", "tearDownClass", "asyncSetUp", "asyncTearDown", "setup_method", "teardown_method", "setup_class", "teardown_class", "setUpModule", "tearDownModule", "setup_module", "teardown_module", "setup_function", "teardown_function"};
        for (size_t k = 0; k < fns.size(); k++) {
            auto& f = fns[k]; if (mods[(size_t)f.mod].tree->lang != Lang::Python || f.n->k != N::Func) continue; bool test = f.item >= 0 && fns_in[(size_t)f.item].item && fns_in[(size_t)f.item].item->test, fix = decorated(f, "fixture") != nullptr; if (!test && !fix) continue;
            for (size_t i = f.cls >= 0 && !f.still ? 1 : 0; i < f.params.size() && i < f.n->n; i++) { Node* p = f.n->v[i]; if (p->z || p->is(N::Rest) || p->is(N::KwRest)) continue; auto b = by.find(id(p->s)); if (b == by.end()) continue; int best = -1, d = 3000; for (int x : b->second) if (x != (int)k) if (int q = distance(f.mod, fns[(size_t)x].mod); q < d) { d = q; best = x; } if (best >= 0) { given.push_back({f.params[i], best, (int)k}); slots[(size_t)f.params[i]].kind = 'v'; } }
            if (test) { for (int x : automatic) if (distance(f.mod, fns[(size_t)x].mod) < 1000) always_runs.push_back({(int)k, x}); for (size_t x = 0; x < fns.size(); x++) if (fns[x].mod == f.mod && fns[x].cls < 0 && fns[x].n->k == N::Func && fns[x].outer == mods[(size_t)f.mod].top && around.count(fns[x].n->s)) always_runs.push_back({(int)k, (int)x}); }
        }
    }

    // ---------------------------------------------------------------- classes
    std::unordered_map<int, vector<int>> order_of, subs_of;
    const vector<int>& mro(int c) {
        if (auto i = order_of.find(c); i != order_of.end()) return i->second; vector<int> v; std::function<void(int, int)> go = [&](int x, int d) { if (d > 30 || v.size() > 200) return; v.push_back(x); for (int u : objs[(size_t)x].up) go(u, d + 1); }; go(c, 0);
        vector<int> out; std::unordered_set<int> had; for (size_t i = v.size(); i--;) if (had.insert(v[i]).second) out.push_back(v[i]); std::reverse(out.begin(), out.end()); return order_of[c] = out;
    }
    const vector<int>& subs(int c) { if (auto i = subs_of.find(c); i != subs_of.end()) return i->second; vector<int> v; std::unordered_set<int> had = {c}; vector<int> todo = {c}; while (!todo.empty() && v.size() < 300) { int x = todo.back(); todo.pop_back(); for (int d : objs[(size_t)x].down) if (had.insert(d).second) { v.push_back(d); todo.push_back(d); } } return subs_of[c] = v; }
    void base(int c, int u) { auto& up = objs[(size_t)c].up; if (u == c || std::find(up.begin(), up.end(), u) != up.end()) return; for (int x : mro(u)) if (x == c) return; objs[(size_t)c].up.push_back(u); objs[(size_t)u].down.push_back(c); order_of.clear(); subs_of.clear(); changed = true; }
    int func_of(int o) const { auto& x = objs[(size_t)o]; return x.k == Fun ? x.a : x.k == Bnd || x.k == Way ? func_of(x.a) : -1; }
    // Who hands a function to another one is who uses it. The other one only calls what it gets.
    std::unordered_map<int, int> way_of_set, way_of;
    Val through(Val v) {
        v.f |= Via; if (!v.set) return v; if (auto i = way_of_set.find(v.set); i != way_of_set.end()) return {i->second, v.f}; vector<int> out; bool any = false; for (int o : vector<int>(of(v))) { auto k = objs[(size_t)o].k; if (k != Fun && k != Bnd) { out.push_back(o); continue; } any = true; auto [i, fresh] = way_of.insert({o, -1}); if (fresh) { i->second = object(Way, objs[(size_t)o].mod, objs[(size_t)o].n); objs[(size_t)i->second].a = o; } out.push_back(i->second); }
        int s = v.set; if (any) { std::sort(out.begin(), out.end()); out.erase(std::unique(out.begin(), out.end()), out.end()); s = keep(out); } way_of_set[v.set] = s; return {s, v.f};
    }
    // A function as it comes out of an instance: self is filled in, a property is worked out.
    Val bound(Val v, bool by_class = false) {
        if (lang != Lang::Python) { bool special = false; for (int o : of(v)) if (int k = func_of(o); k >= 0 && (fns[(size_t)k].setter || fns[(size_t)k].getter)) { special = true; break; } if (!special) return {v.set, soft(v)}; }
        Val out{0, soft(v)}; for (int o : vector<int>(of(v))) { if (objs[(size_t)o].k != Fun || lang != Lang::Python) { int k = func_of(o); if (k >= 0 && fns[(size_t)k].setter) continue; if (k >= 0 && fns[(size_t)k].getter && objs[(size_t)o].k == Fun) { touch(k); out = both(out, result(k)); } else out = both(out, one(o)); continue; } auto& f = fns[(size_t)objs[(size_t)o].a]; int k = objs[(size_t)o].a;
            if (f.getter && !by_class) { touch(k); out = both(out, result(k)); continue; } if (f.still || (by_class && !f.classm)) { out = both(out, one(o)); continue; } if (objs[(size_t)o].b < 0) { int b = object(Bnd, objs[(size_t)o].mod, objs[(size_t)o].n); objs[(size_t)b].a = o; objs[(size_t)o].b = b; } out = both(out, one(objs[(size_t)o].b)); }
        return out;
    }
    std::unordered_set<int> set_somewhere, asked;        // names of fields that are written on something unknown, or that the code asks about
    Val of_instance(int o, int name, bool& none) {
        int c = objs[(size_t)o].a; Val v; bool got = false, open = false; if (objs[(size_t)c].k == Tab) return lang == Lang::Script ? of_js_instance(o, name, none) : of_table_instance(o, name, none); vector<int> line = mro(c);
        for (int x : line) { if (int i = objs[(size_t)x].a; i >= 0) if (int s = find(i, name); s >= 0) { v = both(v, val(s)); got = true; } if (int s = find(x, name); s >= 0) { v = both(v, bound(val(s))); got = true; break; } open = open || objs[(size_t)x].open; }
        for (int d : vector<int>(subs(c))) { if (int s = find(d, name); s >= 0) { v = both(v, bound(val(s))); got = true; } if (int i = objs[(size_t)d].a; i >= 0) if (int s = find(i, name); s >= 0) { v = both(v, val(s)); got = true; } }
        if (!got) for (int d : vector<int>(subs(c))) { for (int x : vector<int>(mro(d))) { if (int s = find(x, name); s >= 0) { v = both(v, bound(val(s))); got = true; } if (int i = objs[(size_t)x].a; i >= 0) if (int s = find(i, name); s >= 0) { v = both(v, val(s)); got = true; } open = open || objs[(size_t)x].open; } }
        if (got && (lang != Lang::Script || func_only(v))) return v; if (lang == Lang::Script) { bool had = got; if (!got || v.set) { got = false; for (int x : line) for (int y : {x, objs[(size_t)x].a}) if (y >= 0 && objs[(size_t)y].elem >= 0) { v = both(v, bound(val(objs[(size_t)y].elem))); got = true; } if (got) { v.f |= Any; return v; } } if (had) return v; } if (open) return ext_any(); for (int x : line) for (int g : {dyn1, dyn2}) if (int s = find(x, g); s >= 0) { used(val(s)); Val r; for (int q : of(val(s))) if (int k = func_of(q); k >= 0) r = both(r, result(k)); r.f |= Any; return r; }
        none = true; return {};
    }
    int dyn1 = id("__getattr__"), dyn2 = id("__getattribute__"), index_ = id("__index"), call_ = id("__call__"), init_ = id("__init__"), iter_ = id("__iter__"), next_ = id("__next__"), item_ = id("__getitem__"), zero = id("0"), one_ = id("1"), proto_ = id("prototype"), ctor_ = id("constructor");
    Val ext_any() { return {0, Any}; } Val text_ = one(ext("str")), number_ = one(ext("number")), bool_ = one(ext("bool"));
    // A table of nothing but words and numbers is looked at once.
    static bool constant(const Node* n) { if (!n) return true; if (n->k == N::Str || n->k == N::Lit) return true; if (n->k != N::Dict && n->k != N::List && n->k != N::Field) return false; if (n->k == N::List || n->k == N::Dict ? n->x != nullptr : !constant(n->x)) return false; if (!constant(n->y)) return false; for (auto* c : *n) if (!constant(c)) return false; return true; }
    Val member(int o, int name, bool& none) {
        auto k = objs[(size_t)o].k; string_view w = names[(size_t)name];
        if (k == Inst) { if (w == "__dict__") objs[(size_t)objs[(size_t)o].a].open = true; if (w == "__class__" || (w == "constructor" && lang == Lang::Script)) return one(objs[(size_t)o].a); Val v = of_instance(o, name, none); if (none && w.starts_with("__")) { none = false; return ext_any(); } return v; }
        if (k == Cls) {
            Val v; bool open = false; for (int x : vector<int>(mro(o))) { if (int s = find(x, name); s >= 0) { Val m = val(s); if (is_enum(x) && !func_only(m)) return one(inst(x)); return both(v, bound(m, true)); } open = open || objs[(size_t)x].open; if (int i = objs[(size_t)x].a; i >= 0) if (int s = find(i, name); s >= 0) return val(s); }
            for (int d : vector<int>(subs(o))) if (int s = find(d, name); s >= 0) { v = both(v, bound(val(s), true)); } if (v.set) return v; if (lang == Lang::Script) { if (w == "prototype") return one(o); if (w == "call" || w == "apply" || w == "bind") return one(o); if (is_one(w, {"name", "length", "toString"})) return text_; if (objs[(size_t)o].elem >= 0) { v = val(objs[(size_t)o].elem); v.f |= Any; any_name = true; return v; } } if (open || w.starts_with("__") || w == "mro") return ext_any(); none = true; return {};
        }
        if (k == Mod && lang == Lang::Script) return of_namespace(o, name, none); if (k == Mod) { Val v = inside_module(o, name); if (found_) return v; if (v.f || w.starts_with("__") || find(o, dyn1) >= 0 || (objs[(size_t)o].a >= 0 && mods[(size_t)objs[(size_t)o].a].tree->odd)) return ext_any(); none = true; return {}; }
        if (k == Ext) return one(ext(string(outside_name(o)) + "." + string(w)));
        if (k == Way) return member(objs[(size_t)o].a, name, none); if (k == Fun || k == Bnd) { if (lang == Lang::Script) return of_function(o, name); if (int s = find(o, name); s >= 0) return val(s); return ext_any(); }
        if (k == Tab && lang != Lang::Python) return of_table(o, name, none);
        if (k == Place) return of_place(o, name);
        return one(ext(k == Lst ? "list." + string(w) : "dict." + string(w)));
    }
    bool is_enum(int c) const { return (objs[(size_t)c].b & 0) == 0 && enums.count(c); } std::unordered_set<int> enums;
    bool func_only(Val v) const { for (int o : of(v)) if (func_of(o) >= 0) return true; return false; }
    bool nothing = false; int culprit = -1;      // after get(): whether every object is known and none of them has the name
    Val get(Val r, int name) { Val out; size_t n = 0, miss = 0; int who = -1; for (int o : vector<int>(of(r))) { bool none = false; out = both(out, member(o, name, none)); n++; if (none) { miss++; who = o; } } if (!n) out.f |= Any; nothing = n && miss == n && !r.f; culprit = who; return out; }
    void set(Val r, int name, Val v) {
        if (!r.set) set_somewhere.insert(name);
        if (lang == Lang::Script) { set_js(r, name, v); return; }
        for (int o : vector<int>(of(r))) { auto k = objs[(size_t)o].k; if (k == Inst || k == Cls || k == Mod || k == Tab || k == Fun) { if (k == Inst) { int c = objs[(size_t)o].a; if (objs[(size_t)c].k == Cls) for (int x : vector<int>(mro(c))) if (int s = find(x, name); s >= 0) { for (int q : of(val(s))) if (int f = func_of(q); f >= 0 && (fns[(size_t)f].getter || fns[(size_t)f].setter)) { touch(f); if (fns[(size_t)f].setter && !fns[(size_t)f].params.empty()) join(fns[(size_t)f].params[0], v); } break; } } int s = slot(o, name, 'm'); join(s, v); } else set_somewhere.insert(name); }
    }

    // ---------------------------------------------------------------- one round through all the code
    int item_of(int k) const { while (k >= 0 && fns[(size_t)k].item < 0) k = fns[(size_t)k].outer; return k < 0 ? -1 : fns[(size_t)k].item; }
    void touch(int k) { if (!recording || k < 0 || fns[(size_t)k].n->is(N::NoBody)) return; int to = item_of(k); if (to >= 0 && cur_item >= 0 && to != cur_item && (fns_in[(size_t)cur_item].test || !fns_in[(size_t)to].test)) (fns[(size_t)k].loose ? maybe : sure)[(size_t)cur_item].push_back(to); }
    bool with_body(int o) const { auto k = objs[(size_t)o].k; if (k != Fun && k != Bnd) return false; int f = func_of(o); return f >= 0 && !fns[(size_t)f].n->is(N::NoBody); }
    void perhaps(Val v) { if (!recording || cur_item < 0) return; if (lang != Lang::Python) { size_t n = 0; for (int o : of(v)) n += with_body(o); if (n > 12) return; } for (int o : of(v)) if (objs[(size_t)o].k != Way) if (int k = func_of(o); k >= 0) if (int to = item_of(k); to >= 0 && to != cur_item && (fns_in[(size_t)cur_item].test || !fns_in[(size_t)to].test)) maybe[(size_t)cur_item].push_back(to); }
    bool crowd(Val v) const { size_t n = 0; for (int o : of(v)) n += objs[(size_t)o].k == Inst; return n > 10; }
    // Called, or named where a function is meant. More than ten at once are guesses.
    void used(Val v) { if (!recording) return; const auto& s = of(v); if (s.size() > 10 && lang != Lang::Python) { size_t n = 0; for (int o : s) n += with_body(o); if (n > 10) { perhaps(v); return; } } for (int o : s) if (objs[(size_t)o].k != Way) touch(func_of(o)); }
    // A variable that is only named. It hands a function on when that is what it holds, and not one of many things.
    void named_(Val v) { if (!recording) return; if (lang == Lang::Python) { used(v); return; } size_t n = 0, other = 0; for (int o : of(v)) { auto k = objs[(size_t)o].k; if (k == Fun || k == Bnd) n += with_body(o); else if (k != Ext) other++; } if (!n) return; if (other > n || n > 4) perhaps(v); else used(v); }
    void enter(int k) { cur = k; cur_mod = fns[(size_t)k].mod; M = &mods[(size_t)cur_mod]; lang = M->tree->lang; cur_item = item_of(k); cur_cls = -1; for (int f = k; f >= 0; f = fns[(size_t)f].outer) if (fns[(size_t)f].cls >= 0) { cur_cls = fns[(size_t)f].cls; break; } }
    void pass() {
        turn++; shaped_seen.clear();
        for (auto& a : aliases) { cur_mod = a.mod; lang = Lang::Python; if (a.target < 0) { join(a.slot, one(ext(a.outside))); continue; } if (a.whole) { join(a.slot, one(a.target)); continue; } Val v = inside_module(a.target, a.name); join(a.slot, v); if (!found_ && !v.f && find(a.target, dyn1) < 0) { if (recording && looking) no_import(a); } else if (!found_) join(a.slot, ext_any()); }
        for (size_t k = 0; k < mods.size(); k++) if (mods[k].tree->lang == Lang::Script) { lang = Lang::Script; links_js(); break; }
        for (auto& g : given) join(g.slot, unwrapped(g.fn));
        for (auto& m : mods) { enter(m.top); eval(m.tree->top); }
        for (size_t k = 0; k < fns.size(); k++) if (fns[k].n->k == N::Func) body((int)k);
        if (!recording) return; for (auto& g : given) { cur_item = item_of(g.user); touch(g.fn); } for (auto& [t, x] : always_runs) { cur_item = item_of(t); touch(x); } around_tests();
    }
    // A class that builds on something from outside is called back by it: nobody here calls run() of a Thread, and still it runs
    // after start(). Which of them belong to which call nobody can tell, so these are guesses.
    std::set<std::pair<int, int>> handed_out;
    void frameworks() {
        std::unordered_set<int> in; for (auto& v : sure) for (int b : v) in.insert(b); std::unordered_map<int, vector<int>> by;
        for (size_t k = 0; k < fns.size(); k++) if (fns[k].cls >= 0 && fns[k].item >= 0 && objs[(size_t)fns[k].cls].k == Cls && !fns[k].n->s.starts_with("__") && !in.count(fns[k].item) && !(fns_in[(size_t)fns[k].item].item && fns_in[(size_t)fns[k].item].item->test)) by[fns[k].cls].push_back(fns[k].item);
        for (auto& [item, c] : handed_out) { vector<int> v; for (int x : vector<int>(mro(c))) if (auto i = by.find(x); i != by.end()) v.insert(v.end(), i->second.begin(), i->second.end()); if (v.size() <= 8) for (int b : v) if (b != item && (fns_in[(size_t)item].test || !fns_in[(size_t)b].test)) maybe[(size_t)item].push_back(b); }
    }
    Val unwrapped(int k) { auto& f = fns[(size_t)k]; return f.gen ? both(val(f.yield), val(f.ret)) : val(f.ret); }
    void around_tests() {       // unittest and pytest call these around every test of a class
        static const char* names_[] = {"setUp", "tearDown", "setUpClass", "tearDownClass", "asyncSetUp", "asyncTearDown", "setup_method", "teardown_method", "setup_class", "teardown_class", "setup", "teardown"};
        for (size_t k = 0; k < fns.size(); k++) { auto& f = fns[k]; if (f.cls < 0 || f.item < 0 || !fns_in[(size_t)f.item].item || !fns_in[(size_t)f.item].item->test || mods[(size_t)f.mod].tree->lang != Lang::Python) continue; cur_item = f.item; for (auto* w : names_) for (int c : vector<int>(mro(f.cls))) if (int s = find(c, id(w)); s >= 0) { for (int o : of(val(s))) touch(func_of(o)); break; } }
    }
    void body(int k) {
        enter(k); Node* n = fns[(size_t)k].n; { auto& f = fns[(size_t)k]; if (lang == Lang::Python && f.cls >= 0 && !f.still && !f.params.empty()) { int s = f.params[0]; static const std::set<string_view> own_ = {"self", "cls", "mcs", "mcls", "metacls", "klass", "this", "_self", "_cls", "self_", "cls_"}; if (own_.count(n->v[0]->s)) slots[(size_t)s].kind = 's'; if (f.classm) { Val v = one(f.cls); for (int d : subs(f.cls)) v = both(v, one(d)); join(s, v); } else join(s, one(inst(f.cls))); } }
        for (size_t i = 0; i < fns[(size_t)k].params.size() && i < n->n; i++) { Node* p = n->v[i]; int s = fns[(size_t)k].params[i]; if (p->y) { Val t = type_val(p->y); if (p->is(N::Rest) || p->is(N::KwRest)) { for (int o : vector<int>(of(val(s)))) if (objs[(size_t)o].k == Lst || objs[(size_t)o].k == Tab) join(elem(o), t); } else { if (t.set && slots[(size_t)s].kind == 'p') slots[(size_t)s].kind = 't'; join(s, t); } } if (p->x && p->s.empty()) { Val v = val(s); if (slots[(size_t)s].kind == 'p') v = through(v); assign(p->x, v); } if (p->is(N::Member) && lang == Lang::Script && fns[(size_t)k].cls >= 0) join(slot(inst(fns[(size_t)k].cls), id(p->s), 'm', p), val(s)); }
        Val v = eval(n->x); if (n->is(N::Arrow) && n->x && n->x->k != N::Seq) join(fns[(size_t)k].ret, v);
        if (n->y) { Val t = type_val(n->y); if (fns[(size_t)k].gen) { for (int o : vector<int>(of(t))) if (objs[(size_t)o].k == Lst) join(fns[(size_t)k].yield, val(elem(o))); } else { join(fns[(size_t)k].ret, t); if (lang == Lang::Script && !t.set) fns[(size_t)k].told = outside_type(n->y); } }
    }
    // What a call of this function gives. Of a generator: something to go through.
    Val result(int k) { auto& f = fns[(size_t)k]; if (!f.gen) return f.told.set ? f.told : val(f.ret); if (f.gen_obj < 0) { int o = object(Lst, f.mod, f.n); fns[(size_t)k].gen_obj = o; objs[(size_t)o].elem = fns[(size_t)k].yield; } return one(fns[(size_t)k].gen_obj); }

    static bool is_super(const Node* n) { return n && n->k == N::Call && n->x && n->x->k == N::Name && n->x->s == "super"; }
    Val of_super(int name) {
        if (cur_cls < 0) return ext_any(); Val v; bool open = objs[(size_t)cur_cls].open; vector<int> line = mro(cur_cls); for (size_t i = 1; i < line.size(); i++) { if (int s = find(line[i], name); s >= 0) return bound(val(s)); open = open || objs[(size_t)line[i]].open; }
        for (int d : vector<int>(subs(cur_cls))) { bool after = false; for (int x : vector<int>(mro(d))) { if (after) if (int s = find(x, name); s >= 0) { v = both(v, bound(val(s))); break; } after = after || x == cur_cls; } } if (!v.set) { nothing = !open && line.size() > 1; return open || line.size() <= 1 ? ext_any() : Val{}; } return v;
    }
    Val eval(Node* n) {
        if (!n) return {};
        switch (n->k) {
            case N::Seq: { Val v; bool raises = false; for (auto* c : *n) { if (raises) { expected++; v = eval(c); expected--; raises = false; } else v = eval(c); if (c->k == N::With && c->x && c->x->k == N::Call && c->x->x && (has(c->x->x->s, "aises") || c->x->x->s == "suppress")) raises = true; } return v; }
            case N::Func: {
                int o = n->ref; if (o < 0) return {}; int k = objs[(size_t)o].a; for (size_t i = 0; i < n->n; i++) if (n->v[i]->z && i < fns[(size_t)k].params.size()) join(fns[(size_t)k].params[i], eval(n->v[i]->z));
                Val v = one(o); if (lang == Lang::Script && fns[(size_t)k].self < 0) {} if (n->z) { for (auto* d : *n->z) if (d->s == "overload") return v; v = decorated(k, n, v); } if (fns[(size_t)k].named >= 0) join(fns[(size_t)k].named, v); return v;
            }
            case N::Class: return class_(n);
            case N::Assign: {
                if (n->is(N::TypeOnly)) return {}; if (lang == Lang::Luau) return luau_assigned(n); if (lang == Lang::Script && n->is(N::Star) && n->ref >= 0 && n->x && n->x->k == N::Func) { int was = space; space = n->ref; eval(n->x->x); space = was; Val v = one(n->ref); for (auto* t : *n) assign(t, v); return v; } if (lang == Lang::Script && n->n && given_out(n->v[0])) { Node* x = n->x; if (x && x->k == N::Name) { bool rec = recording; recording = false; Val v = eval(x); recording = rec; assign(n->v[0], v); return v; } giving = x; } Val v = eval(n->x); giving = nullptr; if (n->y) { Val t = type_val(n->y); if (lang == Lang::Script) shaped(t, v); v = both(v, t); }
                if (n->is(N::Aug) && n->n) { Val old = eval(n->v[0]); dunder(old, n->s); for (int o : vector<int>(of(old))) if (objs[(size_t)o].k == Lst) join(elem(o), iterate(v)); v = both(v, old); }
                for (auto* t : *n) assign(t, v, n->x); return v;
            }
            case N::Return: {
                Val v = eval(n->x); if (cur < 0) return v; auto& f = fns[(size_t)cur]; if (n->is(N::Yield)) { bool all = n->x && n->x->k == N::Spread; join(f.yield, all ? iterate(v) : v); return all ? v : Val{}; }
                if (n->x && n->x->k == N::Name && n->x->ref >= 0 && !f.params.empty()) for (size_t i = 0; i < f.params.size() && i < 31; i++) if (f.params[i] == n->x->ref && !written.count(n->x->ref)) { if (!(f.back >> i & 1)) { f.back |= 1u << i; changed = true; } return v; }
                join(f.ret, v); return v;
            }
            case N::Export: return export_js(n); case N::Each: { Val it = eval(n->x); if (lang == Lang::Script && n->is(N::Const)) { for (auto* t : *n) assign(t, text_); return {}; } if (lang == Lang::Luau) { luau_loop(n, it); return {}; } Val e = iterate(it); for (size_t i = 0; i < n->n; i++) assign(n->v[i], n->n == 1 ? e : nth(e, i)); return {}; }
            case N::With: { Val v = eval(n->x); if (n->is(N::TypeOnly)) { Val t; for (int o : vector<int>(of(v))) { if (objs[(size_t)o].k == Cls) t = both(t, one(inst(o))); else if (objs[(size_t)o].k == Lst) { for (int q : vector<int>(of(all_of(o)))) if (objs[(size_t)q].k == Cls) t = both(t, one(inst(q))); } } if (!t.set) t.f |= Any; v = t; } else v = opened(v); for (auto* t : *n) assign(t, v); return {}; }
            case N::Name: { if (n->ref < 0) { Val v = free_name(n); used(v); return v; } Val v = val(n->ref); char k = slots[(size_t)n->ref].kind; if (k == 'p') v = through(v); named_(v); return v; }
            case N::Attr: { if (lang == Lang::Script) return attr_js(n); if (is_super(n->x)) { Val v = of_super(n->aux); used(v); return v; } Val r = eval(n->x), v = get(r, n->aux); if (nothing) not_there(n, false); if (crowd(r)) perhaps(v); else used(v); if (!v.set) guess(r, n, -1); return v; }
            case N::Index: return indexed(n);
            case N::Call: return call(n);
            case N::Kw: case N::Spread: return eval(n->x);
            case N::Field: eval(n->y); return eval(n->x);
            case N::Dict: {
                int o = n->ref; if (o < 0) return {}; if (n->is(N::Fixed)) return one(o); if (n->n > 8 && constant(n)) n->f |= N::Fixed; if (n->x) eval(n->x);
                for (auto* c : *n) { if (c->k == N::Spread) { Val v = eval(c->x); for (int q : vector<int>(of(v))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Inst) { if (q != o) { for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) join(slot(o, nm, 'm'), val(sl)); if (objs[(size_t)q].elem >= 0) join(elem(o), val(objs[(size_t)q].elem)); } } else objs[(size_t)o].open = true; if (!v.set) objs[(size_t)o].open = true; } else if (c->k == N::Field) { bool rec = recording; if (giving == n && c->x && c->x->k == N::Name) recording = false; Val key = eval(c->y), v = eval(c->x); recording = rec; if (!c->s.empty()) { join(slot(o, id(c->s), 'm', c), v); own_function(o, c->x); } else { (void)key; join(elem(o), v); } } else join(elem(o), eval(c)); } return one(o);
            }
            case N::List: {
                int o = n->ref; if (o < 0) return {}; if (n->is(N::Fixed)) return one(o); if (n->n > 8 && constant(n)) n->f |= N::Fixed; if (n->x) eval(n->x); size_t i = 0; bool place = objs[(size_t)o].tuple; for (auto* c : *n) { Val v = eval(c); if (c->k == N::Spread) { join(elem(o), iterate(v)); place = false; } else if (place && i < 12) join(slot(o, id_of(std::to_string(i)), 'm'), v); else join(elem(o), v); i++; } return one(o);
            }
            case N::Str: return text_; case N::Lit: return n->s == "None" || n->s == "nil" || n->s == "null" || n->s == "undefined" ? Val{} : number_;
            case N::Alt: { eval(n->x); Val v; for (auto* c : *n) v = both(v, eval(c)); return v; }
            case N::Op: {
                Val v; bool first = true; for (auto* c : *n) { Val x = eval(c); v = first ? x : both(v, x); first = false; } if (n->is(N::Tpl)) { text_of(v); return text_; }
                Val r = dunder(v, n->s); if (r.set) return r; if (n->s == "+" || n->s == "|" || n->s == "*" || n->s == ":") { Val l; for (int o : of(v)) if (objs[(size_t)o].k == Lst || objs[(size_t)o].k == Tab) l = both(l, one(o)); if (l.set) return l; if (n->s == "|") return v; } return number_;
            }
            case N::Cast: { if (lang == Lang::Python) return eval(n->x); Val v = eval(n->x), t = n->y ? type_val(n->y) : Val{}; return t.set ? (v.set && !v.f ? both(v, t) : t) : v; }
            default: return {};
        }
    }
    int space = -1;      // inside of a namespace of TypeScript: its table
    Node* giving = nullptr;      // module.exports = { ... }: naming a function there is not using it
    static bool given_out(const Node* t) { if (!t || t->k != N::Attr || !t->x) return false; if (t->x->k == N::Name) return (t->x->s == "module" && t->s == "exports") || t->x->s == "exports"; return t->x->k == N::Attr && t->x->s == "exports" && t->x->x && t->x->x->s == "module"; }
    void declared_at(Val r, Node* t) { for (int o : of(r)) if (int s = find(o, t->aux); s >= 0 && !slots[(size_t)s].decl) slots[(size_t)s].decl = t; }
    int expected = 0;      // inside of `with pytest.raises(...)`, where a mistake is the point
    std::unordered_set<int> written;     // parameters that get another value inside of their function
    void assign(Node* t, Val v, Node* from = nullptr) {
        if (!t) return;
        switch (t->k) {
            case N::Name: if (t->ref >= 0) { char k = slots[(size_t)t->ref].kind; if (k == 'p' || k == 't' || k == 's') { if (written.insert(t->ref).second) changed = true; } join(t->ref, v); } return;
            case N::Assign: assign(t->n ? t->v[0] : nullptr, both(v, eval(t->x))); return;
            case N::Dict: { std::set<string_view> taken; for (auto* f : *t) { if (f->k == N::Spread) { int o = at_call(f, Tab); objs[(size_t)o].open = true; for (int q : vector<int>(of(v))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Inst) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) if (!taken.count(names[(size_t)nm])) join(slot(o, nm, 'm'), val(sl)); assign(f->x, one(o)); continue; } if (f->y) { eval(f->y); assign(f->x, {0, Any}); continue; } taken.insert(f->s); Val w = get(v, id(f->s)); if (nothing && lang == Lang::Script && !f->s.empty() && !(f->x && f->x->k == N::Assign)) js_not_there(f, v, id(f->s)); nothing = false; used(w); assign(f->x, w); } return; }
            case N::List: if (from && from->k == N::List && from->n == t->n) { for (size_t i = 0; i < t->n; i++) assign(t->v[i], t->v[i]->k == N::Spread ? eval(from->v[i]) : eval(from->v[i]), from->v[i]); return; } for (size_t i = 0; i < t->n; i++) assign(t->v[i], nth(v, i)); return;
            case N::Spread: { int o = at_call(t, Lst); join(elem(o), iterate(v)); assign(t->x, one(o)); return; }
            case N::Attr: { bool rec = recording; if (t->x && t->x->k != N::Call) recording = false; Val r = eval(t->x); recording = rec; set(r, t->aux, v); declared_at(r, t); return; }        // Cart.prototype.add = ... does not use Cart
            case N::Index: { Val r = eval(t->x); eval(t->y); bool word = t->y && t->y->k == N::Str && !t->y->s.empty(); for (int o : vector<int>(of(r))) { auto k = objs[(size_t)o].k; if (k == Tab && word) join(slot(o, id(t->y->s), 'm'), v); else if (k == Tab || k == Lst || (lang == Lang::Script && (k == Fun || k == Cls || k == Inst))) { if (word) join(slot(o, id(t->y->s), 'm'), v); else join(elem(o), v); } else if (k == Inst) used(get(one(o), id("__setitem__"))); else if (k == Ext && (outside_name(o) == "globals()" || (cur == M->top && (outside_name(o) == "locals()" || outside_name(o) == "vars()")) || outside_name(o) == "sys.modules")) M->tree->odd = true; } return; }
            default: eval(t);
        }
    }
    Val all_of(int o) { Val v = val(objs[(size_t)o].elem); for (auto [n, s] : vector<std::pair<int, int>>(objs[(size_t)o].has)) v = both(v, val(s)); return v; }
    Val nth(Val v, size_t i) { Val out{0, soft(v)}; string w = std::to_string(i); for (int o : vector<int>(of(v))) { auto& x = objs[(size_t)o]; if (x.k == Lst && x.tuple) { if (int s = find(o, id_of(w)); s >= 0) out = both(out, val(s)); else if (x.elem >= 0) out = both(out, val(x.elem)); } else out = both(out, iterate(one(o))); } return out; }
    Val iterate(Val v, int deep = 0) {
        Val out{0, soft(v)}; if (!v.set) out.f |= Any; for (int o : vector<int>(of(v))) switch (objs[(size_t)o].k) {
            case Lst: out = both(out, all_of(o)); break; case Tab: if (lang != Lang::Python) out = both(out, all_of(o)); else out = both(out, text_); break; case Ext: out = both(out, one(ext(string(outside_name(o)) + "[]"))); break; case Cls: if (enums.count(o)) out = both(out, one(inst(o))); break;
            case Inst: {
                if (lang != Lang::Python) { int c = objs[(size_t)o].a; Val m; if (objs[(size_t)c].k == Cls) for (int x : mro(c)) if (int s = find(x, symbol_); s >= 0) { m = val(s); break; } if (m.set && deep < 3) { used(m); for (int q : vector<int>(of(m))) if (int k = func_of(q); k >= 0) out = both(out, iterate(result(k), deep + 1)); } else out.f |= Any; break; }
                bool none = false; Val m = member(o, iter_, none); if (!none && m.set) { used(m); Val r; for (int q : vector<int>(of(m))) if (int k = func_of(q); k >= 0) r = both(r, result(k)); bool self = false; for (int q : of(r)) self = self || q == o || objs[(size_t)q].k == Inst; if (self) { Val n = get(r, next_); used(n); for (int q : vector<int>(of(n))) if (int k = func_of(q); k >= 0) out = both(out, result(k)); } else if (deep < 3) out = both(out, iterate(r, deep + 1)); } else { none = false; m = member(o, item_, none); if (!none) { used(m); for (int q : vector<int>(of(m))) if (int k = func_of(q); k >= 0) out = both(out, result(k)); } else out.f |= Any; } break; }
            default: out.f |= Any; }
        return out;
    }
    Val opened(Val v) {       // with v as ...
        Val out{0, soft(v)}; if (!v.set) out.f |= Any; for (int o : vector<int>(of(v))) { if (objs[(size_t)o].k == Inst) { for (const char* w : {"__enter__", "__aenter__"}) { bool none = false; Val m = member(o, id(w), none); if (none || !m.set) continue; used(m); for (int q : vector<int>(of(m))) if (int k = func_of(q); k >= 0) out = both(out, call_known(k, one(o))); } for (const char* w : {"__exit__", "__aexit__"}) { bool none = false; Val m = member(o, id(w), none); if (!none) used(m); } if (!out.set) out.f |= Any; } else if (objs[(size_t)o].k == Lst) out = both(out, all_of(o)); else if (objs[(size_t)o].k == Ext) out = both(out, one(ext(string(outside_name(o)) + ".enter"))); else out.f |= Any; } return out;
    }
    Val call_known(int k, Val self) { auto& f = fns[(size_t)k]; Val v = result(k); if (f.back & 1) v = both(v, self); return v; }
    // The function behind an operator, when the project defines it: a + b is a.__add__(b)
    Val dunder(Val v, string_view op) {
        static const std::map<string_view, vector<const char*>> ops = {{"+", {"__add__", "__radd__", "__iadd__"}}, {"-", {"__sub__", "__rsub__", "__neg__", "__isub__"}}, {"*", {"__mul__", "__rmul__", "__imul__"}}, {"/", {"__truediv__", "__rtruediv__"}}, {"//", {"__floordiv__"}}, {"%", {"__mod__", "__rmod__"}}, {"@", {"__matmul__"}}, {"**", {"__pow__"}}, {"|", {"__or__", "__ror__", "__ior__"}}, {"&", {"__and__", "__rand__"}}, {"^", {"__xor__"}}, {"<<", {"__lshift__"}}, {">>", {"__rshift__"}}, {"==", {"__eq__"}}, {"!=", {"__ne__", "__eq__"}}, {"<", {"__lt__", "__gt__"}}, {">", {"__gt__", "__lt__"}}, {"<=", {"__le__", "__ge__"}}, {">=", {"__ge__", "__le__"}}, {"in", {"__contains__"}}, {"~", {"__invert__"}}, {"not", {"__bool__"}},
            {"+=", {"__iadd__", "__add__"}}, {"-=", {"__isub__", "__sub__"}}, {"*=", {"__imul__", "__mul__"}}, {"|=", {"__ior__", "__or__"}}, {"/=", {"__itruediv__", "__truediv__"}}, {"&=", {"__iand__", "__and__"}}};
        static const std::map<string_view, vector<const char*>> lua = {{"+", {"__add"}}, {"-", {"__sub", "__unm"}}, {"*", {"__mul"}}, {"/", {"__div"}}, {"//", {"__idiv"}}, {"%", {"__mod"}}, {"^", {"__pow"}}, {"..", {"__concat"}}, {"==", {"__eq"}}, {"~=", {"__eq"}}, {"<", {"__lt"}}, {">", {"__lt"}}, {"<=", {"__le"}}, {">=", {"__le"}}, {"#", {"__len"}}};
        Val out; if (lang == Lang::Script || !v.set || crowd(v)) return out; auto& table = lang == Lang::Luau ? lua : ops; auto i = table.find(op); if (i == table.end()) return out;
        for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Inst) for (auto* w : i->second) { int c = objs[(size_t)o].a; for (int x : vector<int>(objs[(size_t)c].k == Tab ? vector<int>{c} : mro(c))) if (int s = find(x, id(w)); s >= 0) { used(val(s)); for (int q : vector<int>(of(val(s)))) if (int k = func_of(q); k >= 0) { auto& f = fns[(size_t)k]; size_t at_ = f.cls >= 0 && lang == Lang::Python ? 1 : 0; if (f.params.size() > at_) join(f.params[at_], v); out = both(out, result(k)); } break; } }
        return out;
    }
    void text_of(Val v) { if (!recording || lang != Lang::Python || crowd(v)) return; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Inst) { int c = objs[(size_t)o].a; if (objs[(size_t)c].k != Cls) continue; for (const char* w : {"__format__", "__str__", "__repr__"}) { bool got = false; for (int x : vector<int>(mro(c))) if (int s = find(x, id(w)); s >= 0) { used(val(s)); got = true; break; } if (got) break; } } }
    Val indexed(Node* n) {
        Val r = eval(n->x), k = eval(n->y); (void)k; Val out{0, soft(r)}; bool word = n->y && n->y->k == N::Str && !n->y->s.empty(), number = n->y && n->y->k == N::Lit && !n->y->s.empty() && isdigit((unsigned char)n->y->s[0]), part = n->y && n->y->k == N::Op && n->y->s == ":"; if (!r.set) out.f |= Any;
        for (int o : vector<int>(of(r))) { auto kind = objs[(size_t)o].k; if (kind == Lst) out = both(out, part ? one(o) : number && objs[(size_t)o].tuple ? nth(one(o), (size_t)atoi(string(n->y->s).c_str())) : all_of(o)); else if (kind == Tab) { bool none = false; if (word && lang != Lang::Python) out = both(out, member(o, id(n->y->s), none)); else if (word) { if (int s = find(o, id(n->y->s)); s >= 0) out = both(out, val(s)); else out = both(out, objs[(size_t)o].elem >= 0 ? val(objs[(size_t)o].elem) : ext_any()); } else out = both(out, all_of(o)); } else if (kind == Ext) out = both(out, one(ext(string(outside_name(o)) + "[]"))); else if (kind == Cls) out = both(out, enums.count(o) ? one(inst(o)) : one(o)); else if (kind == Inst && lang == Lang::Python) { bool none = false; Val m = member(o, item_, none); if (none) continue; used(m); for (int q : vector<int>(of(m))) if (int f = func_of(q); f >= 0) out = both(out, result(f)); if (!m.set) out.f |= Any; } else if (word) { bool none = false; out = both(out, member(o, id(n->y->s), none)); } else if (kind == Inst || kind == Mod) { Val a; for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)o].has)) a = both(a, val(sl)); if (objs[(size_t)o].elem >= 0) a = both(a, val(objs[(size_t)o].elem)); out = both(out, a); } else if (kind == Place) out.f |= Any; else out.f |= Any; }
        used(out); return out;
    }


    // ---------------------------------------------------------------- definitions
    Val decorated(int k, Node* n, Val v) {
        // At the top of a file the function itself depends on its decorator. Inside of another function that one calls it.
        Val extra; int was = cur_item, me = fns[(size_t)k].outer == M->top ? item_of(k) : was; for (auto* d : *n->z) {
            cur_item = me; Node* x = d->k == N::Call ? d->x : d; Val f = eval(x); for (int o : vector<int>(of(f))) if (int q = func_of(o); q >= 0) touch(q); else if (objs[(size_t)o].k == Cls) for (int c : vector<int>(mro(o))) if (int s = find(c, init_); s >= 0) { used(val(s)); break; }
            if (d->k == N::Call) { f = eval(d); used(f); } cur_item = was; if (x && (x->s == "property" || x->s == "staticmethod" || x->s == "classmethod" || x->s == "setter")) continue;
            vector<Arg> a = {{-1, through(v)}}; for (int o : vector<int>(of(f))) { if (objs[(size_t)o].k == Ext) continue; bool rec = recording; recording = false; Val r = invoke(o, d, a); recording = rec; for (int q : of(r)) if (objs[(size_t)q].k == Inst || objs[(size_t)q].k == Cls) extra = both(extra, one(q)); }
        }
        cur_item = was; extra.f = 0; return both(v, extra);
    }
    static bool plain_base(string_view w) { static const std::set<string_view> k = {"object", "typing.Generic[]", "typing.Generic", "typing.Protocol", "typing.Protocol[]", "abc.ABC", "typing_extensions.Protocol", "typing_extensions.Generic", "t.Generic[]", "t.Protocol"}; return k.count(w); }
    Val class_(Node* n) {
        int c = n->ref; if (c < 0) return {}; if (n->is(N::Enum)) return enum_js(n, c); bool open = false; if (n->x) for (auto* b : *n->x) { if (b->is(N::Iface) || (lang == Lang::Script && n->is(N::Iface))) { bool known = false; for (int o : vector<int>(of(ts_type(b)))) if (objs[(size_t)o].k == Inst && objs[(size_t)objs[(size_t)o].a].k == Cls) { base(c, objs[(size_t)o].a); known = true; } if (!known && n->is(N::Iface)) open = true; continue; } if (b->k == N::Kw) { Val m = eval(b->x); for (int o : of(m)) if (objs[(size_t)o].k != Ext || outside_name(o) != "abc.ABCMeta") open = b->s == "metaclass" || open; continue; } Val v = eval(b); if (!v.set || v.f) open = true; for (int o : vector<int>(of(v))) { if (objs[(size_t)o].k == Cls) base(c, o); else if (objs[(size_t)o].k == Fun && lang == Lang::Script) { base(c, proto(o)); } else if (objs[(size_t)o].k == Ext) { string_view w = outside_name(o); if (has(w, "Enum") || has(w, "Flag")) enums.insert(c); if (!plain_base(w) || has(w, "Protocol")) open = true; } else open = true; } }
        for (int u : objs[(size_t)c].up) if (enums.count(u)) enums.insert(c); if (lang == Lang::Python) for (int u : vector<int>(mro(c))) if (u != c) if (int s = find(u, id("__init_subclass__")); s >= 0) { used(val(s)); break; }
        if (n->z) for (auto* d : *n->z) { Node* x = d->k == N::Call ? d->x : d; string_view w = x ? x->s : string_view(); Val v = eval(d); (void)v; if (w == "global_enum") M->tree->odd = true; if (w != "dataclass" && w != "total_ordering" && w != "final" && w != "runtime_checkable" && w != "unique") open = true; }
        if (open) objs[(size_t)c].open = true; if (lang == Lang::Script) return class_js(n, c); for (auto* m : *n) eval(m);
        Val v = one(c); if (objs[(size_t)c].b >= 0) join(objs[(size_t)c].b, v); return v;
    }

    // ---------------------------------------------------------------- calls
    vector<Arg> arguments(Node* n) { vector<Arg> a; for (auto* x : *n) { Arg q{x->k == N::Kw ? id(x->s) : -1, eval(x), x->k == N::Spread && !x->is(N::KwRest), x->k == N::Spread && x->is(N::KwRest), x}; a.push_back(q); } return a; }
    Val call(Node* n) {
        Node* f = n->x; if (lang == Lang::Python && f->k == N::Name && f->ref < 0 && f->s == "super") { for (auto* a : *n) eval(a); return ext_any(); }
        if (lang == Lang::Luau) return luau_call(n); if (lang == Lang::Script) return js_call(n); Val recv, fv; bool attr = f->k == N::Attr;
        if (attr && f->s == "__setattr__") for (size_t i = 0; i < 2 && i + 1 < n->n; i++) if (n->v[i]->k == N::Str && !n->v[i]->s.empty()) { Val to = i ? eval(n->v[0]) : is_super(f->x) && cur_cls >= 0 ? one(inst(cur_cls)) : eval(f->x); set(to, id(n->v[i]->s), eval(n->v[i + 1])); break; }
        if (attr && is_super(f->x)) { fv = of_super(f->aux); used(fv); } else if (attr) { recv = eval(f->x); fv = get(recv, f->aux); if (nothing) not_there(f, true); if (crowd(recv)) perhaps(fv); else used(fv); } else { fv = eval(f); if (f->k != N::Name) used(fv); }
        auto a = arguments(n); Val out; out.f = fv.f & Any; if (!fv.set) out.f |= Any; for (int o : vector<int>(of(fv))) out = both(out, invoke(o, n, a)); if (attr) out = both(out, container(recv, names[(size_t)f->aux], a, n)); if (!fv.set && attr) { guess(recv, f, (int)n->n); if (recording && cur_item >= 0) for (int o : of(recv)) if (objs[(size_t)o].k == Inst && objs[(size_t)objs[(size_t)o].a].k == Cls) handed_out.insert({cur_item, objs[(size_t)o].a}); }
        if (recording && looking && of(fv).size() == 1 && !fv.f) count(of(fv)[0], n, a); return out;
    }
    Val invoke(int o, Node* n, vector<Arg>& a) {
        switch (objs[(size_t)o].k) {
            case Fun: return run(objs[(size_t)o].a, a, 0);
            case Bnd: return run(objs[(size_t)objs[(size_t)o].a].a, a, 1);
            case Cls: return make(o, a);
            case Way: return invoke(objs[(size_t)o].a, n, a);
            case Inst: { bool none = false; Val m = member(o, lang == Lang::Luau ? id("__call") : call_, none); if (none) return {}; used(m); Val out; for (int q : vector<int>(of(m))) if (objs[(size_t)q].k == Fun || objs[(size_t)q].k == Bnd) out = both(out, invoke(q, n, a)); if (!out.set) out.f |= Any; return out; }
            case Ext: return outside(o, n, a);
            default: return {0, Any};
        }
    }
    Val run(int k, vector<Arg>& a, size_t skip) {
        vector<int> params = fns[(size_t)k].params; Node* n = fns[(size_t)k].n; size_t i = skip; auto p = [&](size_t j) { return j < params.size() && j < n->n ? n->v[j] : nullptr; }; vector<std::pair<size_t, Val>> back; auto through = [&](Val v) { return v; };
        for (auto& x : a) {
            if (x.all) { for (size_t j = skip; j < params.size(); j++) if (p(j) && !p(j)->is(N::Rest) && !p(j)->is(N::KwRest)) join(params[j], {0, 0}); continue; }
            if (x.name >= 0) { bool got = false; for (size_t j = skip; j < params.size(); j++) if (p(j) && p(j)->s == names[(size_t)x.name]) { join(params[j], through(x.v)); back.push_back({j, x.v}); got = true; } if (!got) for (size_t j = skip; j < params.size(); j++) if (p(j) && p(j)->is(N::KwRest)) for (int o : vector<int>(of(val(params[j])))) if (objs[(size_t)o].k == Tab) { join(slot(o, x.name, 'm'), x.v); join(elem(o), x.v); } continue; }
            if (x.rest) { Val e = iterate(x.v); for (size_t j = i; j < params.size(); j++) { if (!p(j) || p(j)->is(N::KwRest) || p(j)->is(N::Const)) break; if (p(j)->is(N::Rest)) { for (int o : vector<int>(of(val(params[j])))) if (objs[(size_t)o].k == Lst) join(elem(o), e); break; } join(params[j], e); } i = params.size(); continue; }
            if (lang == Lang::Script && p(i) && p(i)->y && x.v.set) { Val t = type_val(p(i)->y); if (p(i)->is(N::Rest)) { Val e; for (int o : vector<int>(of(t))) if (objs[(size_t)o].k == Lst) e = both(e, all_of(o)); t = e; } shaped(t, x.v); }
            if (p(i) && p(i)->is(N::Rest)) { for (int o : vector<int>(of(val(params[i])))) if (objs[(size_t)o].k == Lst) join(elem(o), x.v); continue; } if (p(i) && !p(i)->is(N::KwRest) && !p(i)->is(N::Const)) { join(params[i], through(x.v)); back.push_back({i, x.v}); i++; }
        }
        Val v = result(k); unsigned b = fns[(size_t)k].back; if (b) { for (auto& [j, w] : back) if (j < 31 && b >> j & 1) v = both(v, w); if (b & 1 && skip) v = both(v, val(params[0])); } return v;
    }
    std::unordered_set<int> built;      // classes that something makes an object of
    Val make(int c, vector<Arg>& a) {
        int o = inst(c); built.insert(c); for (int x : vector<int>(mro(c))) { int s = find(x, lang == Lang::Script ? ctor_ : init_); if (s >= 0) { used(val(s)); for (int q : vector<int>(of(val(s)))) if (int k = func_of(q); k >= 0) run(k, a, lang == Lang::Python ? 1 : 0); break; } if (x == c || !objs[(size_t)x].n) fields(x, o, a); }
        if (lang == Lang::Python) for (const char* w : {"__new__", "__post_init__"}) for (int x : vector<int>(mro(c))) if (int s = find(x, id(w)); s >= 0) { used(val(s)); break; } return one(o);
    }
    void fields(int c, int o, vector<Arg>& a) {     // @dataclass: every annotated name is a parameter
        Node* n = objs[(size_t)c].n; if (!n || lang != Lang::Python) return; size_t i = 0; vector<int> f; for (auto* m : *n) if (m->k == N::Assign && m->y && m->n == 1 && m->v[0]->k == N::Name) f.push_back(id(m->v[0]->s)); if (f.empty()) return;
        for (auto& x : a) { if (x.name >= 0) { if (std::find(f.begin(), f.end(), x.name) != f.end()) join(slot(o, x.name, 'm'), x.v); } else if (!x.rest && !x.all && i < f.size()) join(slot(o, f[i++], 'm'), x.v); }
    }
    Val arg(const vector<Arg>& a, size_t i) const { size_t k = 0; for (auto& x : a) { if (x.name >= 0 || x.rest || x.all) continue; if (k++ == i) return x.v; } return {}; }
    Val arg(const vector<Arg>& a, string_view w) const { for (auto& x : a) if (x.name >= 0 && names[(size_t)x.name] == w) return x.v; return {}; }
    void feed(Val f, std::initializer_list<Val> v, Val* out = nullptr) { vector<Arg> a; for (auto& x : v) a.push_back({-1, x}); for (int o : vector<int>(of(f))) if (objs[(size_t)o].k != Ext) { bool rec = recording; recording = false; Val r = invoke(o, nullptr, a); recording = rec; if (out) *out = both(*out, r); } }
    Val list_at(Node* n, Val e) { if (!n) return {0, Any}; int o = at_call(n, Lst); join(elem(o), e); return one(o); }
    Val outside(int o, Node* n, vector<Arg>& a) {       // functions of Python itself that hand on what they get
        string path(outside_name(o)); if (lang == Lang::Script) return js_outside(o, path, n, a); string_view w = path; if (size_t d = path.rfind('.'); d != path.npos) w = w.substr(d + 1); auto is = [&](std::initializer_list<string_view> v) { return std::find(v.begin(), v.end(), w) != v.end(); }; Val x = arg(a, 0), y = arg(a, 1);
        if (is({"getattr"})) { if (n && n->n > 1) { Node* k = n->v[1]; if (k->k == N::Str && !k->s.empty()) { asked.insert(id(k->s)); Val v = get(x, id(k->s)); used(v); return both(v, arg(a, 2)); } string pre = beginning(k); if (pre.size() >= 2) { Val v; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst && objs[(size_t)objs[(size_t)q].a].k == Cls) { int c = objs[(size_t)q].a; vector<int> all = mro(c); for (int d : subs(c)) all.push_back(d); for (int z : all) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)z].has)) if (names[(size_t)nm].starts_with(pre)) v = both(v, bound(val(sl))); } else if (objs[(size_t)q].k == Mod) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) if (names[(size_t)nm].starts_with(pre)) v = both(v, val(sl)); used(v); v.f |= Any; return v; } } return ext_any(); }
        if (is({"hasattr", "delattr"})) { if (n && n->n > 1 && n->v[1]->k == N::Str) asked.insert(id(n->v[1]->s)); return bool_; }
        if (is({"setattr"})) { if (n && n->n > 2 && n->v[1]->k == N::Str) set(x, id(n->v[1]->s), arg(a, 2)); else for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst) objs[(size_t)objs[(size_t)q].a].open = true; else objs[(size_t)q].open = true; return {}; }
        if (is({"isinstance"}) && n && n->n == 2) { if (n->v[0]->k == N::Name && n->v[0]->ref >= 0) { Val t; for (int q : vector<int>(of(y))) { if (objs[(size_t)q].k == Cls) t = both(t, one(inst(q))); else if (objs[(size_t)q].k == Lst) for (int z : vector<int>(of(all_of(q)))) if (objs[(size_t)z].k == Cls) t = both(t, one(inst(z))); } if (t.set) { t.f |= Any; join(n->v[0]->ref, t); } } return bool_; }
        if (is({"cast"})) return y.set || !n || n->n < 1 ? both(y, type_val(n ? n->v[0] : nullptr)) : ext_any();
        if (is({"list", "tuple", "set", "frozenset", "deque", "reversed", "iter", "chain", "from_iterable", "islice", "cycle", "takewhile", "dropwhile", "sorted", "filter", "compress"})) { Val e = iterate(is({"filter", "takewhile", "dropwhile"}) ? y : x); if (is({"chain"})) for (auto& q : a) e = both(e, iterate(q.v)); if (is({"from_iterable"})) e = iterate(e); if (is({"filter", "takewhile", "dropwhile"})) feed(x, {e}); if (is({"sorted"})) feed(arg(a, "key"), {e}); if (a.empty()) e = {}; return list_at(n, e); }
        if (is({"map", "starmap"})) { Val r; feed(x, {iterate(y), iterate(arg(a, 2))}, &r); return list_at(n, r); }
        if (is({"reduce"})) { Val e = iterate(y), r; feed(x, {both(e, arg(a, 2)), e}, &r); return both(r, arg(a, 2)); }
        if (is({"max", "min"})) { Val e = a.size() > 1 && a[1].name < 0 ? both(x, y) : iterate(x); feed(arg(a, "key"), {e}); return both(e, arg(a, "default")); }
        if (is({"next", "anext"})) return both(iterate(x), y); if (is({"enumerate"}) && n) { int l = at_call(n, Lst, 1); objs[(size_t)l + 1].tuple = true; join(slot(l + 1, zero, 'm'), number_); join(slot(l + 1, one_, 'm'), iterate(x)); join(elem(l), one(l + 1)); return one(l); }
        if (is({"zip", "product", "zip_longest"}) && n) { int l = at_call(n, Lst, 1), i = 0; objs[(size_t)l + 1].tuple = true; for (auto& q : a) if (q.name < 0 && !q.rest) join(slot(l + 1, id_of(std::to_string(i++)), 'm'), iterate(q.v)); join(elem(l), one(l + 1)); return one(l); }
        if (is({"copy", "deepcopy", "replace", "proxy", "closing", "nullcontext", "staticmethod", "classmethod", "wraps", "shield", "create_task", "ensure_future", "run_until_complete", "wait_for", "cached_property", "property", "wrap_future", "unwrap"}) && x.set && !has(path, "str.")) { if (is({"property", "cached_property"})) return ext_any(); return x; } if (path == "asyncio.run" || path == "asyncio.run()" || path == "anyio.run" || path == "trio.run") return x; if (is({"gather"})) { Val e; for (auto& q : a) e = both(e, q.rest ? iterate(q.v) : q.v); return list_at(n, e); }
        if (is({"ref", "WeakMethod"}) && x.set) return x; if (is({"partial", "partialmethod", "partialmethod", "singledispatch", "total_ordering", "lru_cache", "cache"}) && x.set) return through(x); if (is({"defaultdict"}) && n) { int t = at_call(n, Tab); Val r; feed(x, {}, &r); for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Ext && (outside_name(q) == "list" || outside_name(q) == "set" || outside_name(q) == "deque")) { int l = loose_list(n, t); r = both(r, one(l)); } else if (objs[(size_t)q].k == Ext && outside_name(q) == "dict") r.f |= Any; join(elem(t), r); return one(t); }
        if (is({"dict", "OrderedDict", "ChainMap", "Counter", "WeakValueDictionary", "MappingProxyType"}) && n) { int t = at_call(n, Tab); for (auto& q : a) if (q.name >= 0) join(slot(t, q.name, 'm'), q.v); else for (int z : vector<int>(of(q.v))) if (objs[(size_t)z].k == Tab) { for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)z].has)) join(slot(t, nm, 'm'), val(sl)); if (objs[(size_t)z].elem >= 0) join(elem(t), val(objs[(size_t)z].elem)); } else if (objs[(size_t)z].k == Lst) join(elem(t), nth(all_of(z), 1)); return one(t); }
        if (is({"field", "ib", "Factory", "attrib"})) { Val r = arg(a, "default"); feed(both(arg(a, "default_factory"), arg(a, "factory")), {}, &r); if (is({"Factory"})) feed(x, {}, &r); for (int q : vector<int>(of(arg(a, "default_factory")))) if (objs[(size_t)q].k == Ext && n) { string_view z = outside_name(q); if (z == "list" || z == "set" || z == "collections.deque") r = both(r, one(at_call(n, Lst))); else if (z == "dict") r = both(r, one(at_call(n, Tab))); } return r; }
        if (is({"type"}) && a.size() == 1) { Val r; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst && objs[(size_t)objs[(size_t)q].a].k == Cls) r = both(r, one(objs[(size_t)q].a)); if (!r.set) r.f |= Any; return r; } if (is({"import_module"}) && n && n->n && n->v[0]->k == N::Str) { if (int m = python_module(*M, n->v[0]->s); m >= 0) return one(m); return ext_any(); }
        if (path == "str" || path == "repr" || path == "print" || path == "format") { for (auto& q : a) text_of(q.v); return text_; } if (path == "len") { for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst) { bool none = false; Val m = member(q, id("__len__"), none); used(m); } return number_; } if (path == "bool") { for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst) { bool none = false; used(member(q, id("__bool__"), none)); } return bool_; } if (path == "hash") { for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Inst) { bool none = false; used(member(q, id("__hash__"), none)); } return number_; }
        if (path == "exec" || w == "_convert_" || path == "globals().update" || path == "locals().update") M->tree->odd = true;
        return one(ext(path + "()"));
    }
    std::unordered_map<Node*, int> lists; int loose_list(Node* n, int t) { auto [i, fresh] = lists.insert({n, -1}); if (fresh) i->second = object(Lst, objs[(size_t)t].mod, n); return i->second; }
    // "visit_" of "visit_" + name and of f"visit_{name}"
    string beginning(Node* k) const { if (!k || k->k != N::Op) return ""; if (k->s == "+" && k->n && k->v[0]->k == N::Str) return string(k->v[0]->s); if (k->s == "%" && k->n && k->v[0]->k == N::Str) { string t(k->v[0]->s); return t.substr(0, t.find('%')); } if (!k->is(N::Tpl)) return ""; const string& s = *M->tree->text; size_t a = k->a; while (a < s.size() && s[a] != '"' && s[a] != '\'' && s[a] != '`') a++; while (a < s.size() && (s[a] == '"' || s[a] == '\'' || s[a] == '`')) a++; size_t e = a; while (e < s.size() && name_char(s[e])) e++; return e < s.size() && (s[e] == '{' || s[e] == '$') ? s.substr(a, e - a) : ""; }
    // append, pop, values and so on, of lists and dicts that the project fills itself
    Val container(Val recv, string_view w, vector<Arg>& a, Node* n) {
        Val out; auto is = [&](std::initializer_list<string_view> v) { return std::find(v.begin(), v.end(), w) != v.end(); };
        for (int o : vector<int>(of(recv))) {
            auto k = objs[(size_t)o].k; if (k == Lst) {
                if (is({"append", "add", "appendleft", "put", "put_nowait"})) join(elem(o), arg(a, 0)); else if (is({"insert"})) join(elem(o), arg(a, 1)); else if (is({"extend", "update", "extendleft"})) join(elem(o), iterate(arg(a, 0))); else if (is({"pop", "popleft", "get", "get_nowait"})) out = both(out, all_of(o)); else if (is({"copy", "union", "difference", "intersection", "symmetric_difference"})) { for (auto& x : a) join(elem(o), iterate(x.v)); out = both(out, one(o)); } else if (is({"sort"})) feed(arg(a, "key"), {all_of(o)}); else if (is({"send", "throw"})) out = both(out, all_of(o));
            } else if (k == Tab && lang == Lang::Python) {
                bool word = n->n && n->v[0]->k == N::Str && !n->v[0]->s.empty(); int s = word ? find(o, id(n->v[0]->s)) : -1;
                if (is({"get", "pop", "setdefault", "__getitem__"})) { if (is({"setdefault"})) join(word ? slot(o, id(n->v[0]->s), 'm') : elem(o), arg(a, 1)); out = both(both(out, s >= 0 ? val(s) : word && objs[(size_t)o].elem < 0 ? Val{} : all_of(o)), arg(a, 1)); } else if (is({"values"})) out = both(out, list_at(n, all_of(o))); else if (is({"copy"})) out = both(out, one(o));
                else if (is({"items"})) { int l = at_call(n, Lst, 1); objs[(size_t)l + 1].tuple = true; join(slot(l + 1, zero, 'm'), text_); join(slot(l + 1, one_, 'm'), all_of(o)); join(elem(l), one(l + 1)); out = both(out, one(l)); } else if (is({"popitem"})) { int l = at_call(n, Lst); objs[(size_t)l].tuple = true; join(slot(l, one_, 'm'), all_of(o)); out = both(out, one(l)); }
                else if (is({"update"})) { for (auto& x : a) if (x.name >= 0) join(slot(o, x.name, 'm'), x.v); else for (int z : vector<int>(of(x.v))) if (objs[(size_t)z].k == Tab) { for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)z].has)) join(slot(o, nm, 'm'), val(sl)); if (objs[(size_t)z].elem >= 0) join(elem(o), val(objs[(size_t)z].elem)); } }
            } else if (lang == Lang::Script && (k == Tab || k == Ext)) {}
        }
        return out;
    }

    // ---------------------------------------------------------------- what stands outside of this file
    static bool python_builtin(string_view w) {
        static const std::set<string_view> k = {"ArithmeticError", "AssertionError", "AttributeError", "BaseException", "BaseExceptionGroup", "BlockingIOError", "BrokenPipeError", "BufferError", "BytesWarning", "ChildProcessError", "ConnectionAbortedError", "ConnectionError", "ConnectionRefusedError", "ConnectionResetError", "DeprecationWarning", "EOFError", "Ellipsis", "EncodingWarning", "EnvironmentError", "Exception", "ExceptionGroup", "FileExistsError", "FileNotFoundError", "FloatingPointError", "FutureWarning", "GeneratorExit", "IOError", "ImportError", "ImportWarning", "IndentationError", "IndexError", "InterruptedError", "IsADirectoryError", "KeyError", "KeyboardInterrupt", "LookupError", "MemoryError", "ModuleNotFoundError", "NameError", "NotADirectoryError", "NotImplemented", "NotImplementedError", "OSError", "OverflowError", "PendingDeprecationWarning", "PermissionError", "ProcessLookupError", "PythonFinalizationError", "RecursionError", "ReferenceError", "ResourceWarning", "RuntimeError", "RuntimeWarning", "StopAsyncIteration", "StopIteration", "SyntaxError", "SyntaxWarning", "SystemError", "SystemExit", "TabError", "TimeoutError", "TypeError", "UnboundLocalError", "UnicodeDecodeError", "UnicodeEncodeError", "UnicodeError", "UnicodeTranslateError", "UnicodeWarning", "UserWarning", "ValueError", "Warning", "WindowsError", "ZeroDivisionError",
            "abs", "aiter", "all", "anext", "any", "ascii", "bin", "bool", "breakpoint", "bytearray", "bytes", "callable", "chr", "classmethod", "compile", "complex", "copyright", "credits", "delattr", "dict", "dir", "divmod", "enumerate", "eval", "exec", "exit", "filter", "float", "format", "frozenset", "getattr", "globals", "hasattr", "hash", "help", "hex", "id", "input", "int", "isinstance", "issubclass", "iter", "len", "license", "list", "locals", "map", "max", "memoryview", "min", "next", "object", "oct", "open", "ord", "pow", "print", "property", "quit", "range", "_IncompleteInputError", "repr", "reversed", "round", "set", "setattr", "slice", "sorted", "staticmethod", "str", "sum", "super", "tuple", "type", "vars", "zip", "_", "reveal_type", "reveal_locals", "unicode", "xrange", "raw_input", "basestring", "long", "unichr", "reduce", "execfile", "reload", "file", "cmp", "apply", "buffer", "intern", "coerce",
            "__build_class__", "__debug__", "__doc__", "__import__", "__loader__", "__name__", "__package__", "__spec__", "__file__", "__path__", "__builtins__", "__annotations__", "__module__", "__qualname__", "__class__", "__dict__", "__cached__", "__version__", "get_ipython", "display", "In", "Out", "spark", "dbutils"}; return k.count(w);
    }
    Val free_name(Node* n) {
        if (lang == Lang::Python) { int nm = id(n->s); Val v = inside_module(M->obj, nm); if (found_) return v; if (python_builtin(n->s)) return one(ext(string(n->s))); return v.f ? v : ext_any(); }
        if (lang == Lang::Luau) return luau_free(n); return js_free(n);
    }

    // ---------------------------------------------------------------- what an annotation stands for
    int type_deep = 0;
    Val type_val(Node* t) {
        struct Deep { int& d; explicit Deep(int& x) : d(x) { d++; } ~Deep() { d--; } } deep(type_deep); if (!t || type_deep > (lang == Lang::Script ? 60 : 12)) return {}; if (lang != Lang::Python) return lang == Lang::Luau ? luau_type(t) : ts_type(t);
        auto instances = [&](Val v) { Val out; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Cls) out = both(out, one(inst(o))); else if (objs[(size_t)o].k == Ext && !python_word(outside_name(o))) out = both(out, one(ext(string(outside_name(o)) + "()"))); return out; };
        switch (t->k) {
            case N::Name: case N::Attr: { bool rec = recording; recording = false; Val v = eval(t); recording = rec; if (string_view w = t->s; w == "Self" && cur_cls >= 0) return one(inst(cur_cls)); return instances(v); }
            case N::Op: { if (t->s != "|") return {}; Val v; for (auto* c : *t) v = both(v, type_val(c)); return v; }
            case N::List: { Val v; for (auto* c : *t) v = both(v, type_val(c)); return v; }
            case N::Index: {
                string_view w = t->x ? t->x->s : string_view(); auto is = [&](std::initializer_list<string_view> v) { return std::find(v.begin(), v.end(), w) != v.end(); }; auto part = [&](size_t i) -> Node* { if (!t->y) return nullptr; if (t->y->k == N::List && t->y->is(N::Tuple)) return i < t->y->n ? t->y->v[i] : nullptr; return i ? nullptr : t->y; };
                if (is({"Optional", "Union"})) return type_val(t->y); if (is({"Annotated", "Final", "ClassVar", "Required", "NotRequired", "ReadOnly", "Awaitable", "ContextManager", "AsyncContextManager", "TypeGuard", "TypeIs", "Ref"})) return type_val(part(0)); if (is({"Coroutine"})) return type_val(part(2)); if (is({"Callable", "Literal"})) return {};
                if (is({"list", "List", "Sequence", "Iterable", "Iterator", "Collection", "Set", "set", "frozenset", "FrozenSet", "Deque", "deque", "Generator", "AsyncIterator", "AsyncIterable", "AsyncGenerator", "MutableSequence", "AbstractSet", "MutableSet", "Queue", "KeysView", "ValuesView", "Reversible"})) { int o = at_call(t, Lst); join(elem(o), type_val(part(0))); return one(o); }
                if (is({"tuple", "Tuple"})) { int o = at_call(t, Lst); bool any_length = part(1) && part(1)->k == N::Lit && !part(2); objs[(size_t)o].tuple = !any_length; for (size_t i = 0; part(i) && i < 12; i++) if (any_length) { if (!i) join(elem(o), type_val(part(0))); } else join(slot(o, id_of(std::to_string(i)), 'm'), type_val(part(i))); return one(o); }
                if (is({"dict", "Dict", "Mapping", "MutableMapping", "DefaultDict", "defaultdict", "OrderedDict", "ChainMap", "WeakValueDictionary", "WeakKeyDictionary"})) { int o = at_call(t, Tab); join(elem(o), type_val(part(1))); return one(o); }
                if (is({"type", "Type"})) { bool rec = recording; recording = false; Val v = part(0) ? eval(part(0)) : Val{}, out; recording = rec; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Cls) { out = both(out, one(o)); for (int d : vector<int>(subs(o))) out = both(out, one(d)); } return out; }
                return type_val(t->x);
            }
            default: return {};
        }
    }
    static bool python_word(string_view w) { static const std::set<string_view> k = {"int", "str", "float", "bool", "bytes", "object", "typing.Any", "Any", "None", "complex", "list", "dict", "set", "tuple", "type", "callable", "typing.Callable", "collections.abc.Callable", "typing.Self"}; return k.count(w); }

    // ---------------------------------------------------------------- guesses: a method that only a few classes have, called on something unknown
    std::unordered_map<int, vector<int>> methods; bool listed = false;
    void guess(Val r, Node* at_, int args) {
        if (!recording || cur_item < 0) return; for (int o : of(r)) if (objs[(size_t)o].k == Ext || objs[(size_t)o].k == Lst || objs[(size_t)o].k == Place || (objs[(size_t)o].k == Tab && lang == Lang::Python)) return;
        static const std::set<string_view> common = {"append", "add", "insert", "remove", "pop", "get", "set", "update", "clear", "copy", "count", "index", "sort", "reverse", "extend", "keys", "values", "items", "join", "split", "strip", "replace", "format", "encode", "decode", "read", "write", "close", "open", "flush", "seek", "tell", "send", "recv", "connect", "bind", "listen", "start", "stop", "run", "put", "find", "match", "search", "group", "sub", "lower", "upper", "title", "startswith", "endswith", "push", "shift", "unshift", "slice", "splice", "concat", "map", "filter", "forEach", "reduce", "some", "every", "includes", "indexOf", "then", "catch", "finally", "on", "off", "once", "emit", "addEventListener", "removeEventListener", "call", "apply", "toString", "valueOf", "test", "exec", "next", "return", "throw", "name", "id", "type", "value", "key", "length", "size", "data", "init", "create", "destroy", "delete", "Connect", "Disconnect", "Fire", "Wait", "Destroy", "Clone", "new", "execute", "fetchone", "fetchall", "commit", "rollback", "log", "info", "debug", "warn", "warning", "error", "exception", "end", "has", "parse", "load", "save", "dump", "dumps", "loads", "render", "reset", "cancel", "wait", "done", "result", "exists", "is_set", "isoformat", "timestamp", "total_seconds", "trigger", "click", "focus", "blur", "submit", "use", "listen", "json", "text", "status", "head", "post", "patch", "options", "route", "register", "setup", "teardown", "register", "unregister", "describe", "help", "prototype", "constructor", "state", "props", "config", "path", "url", "message", "args", "kwargs", "code", "self", "parent", "children", "node", "item", "fn", "callback", "handler", "method", "string", "at", "fill", "flat", "flatMap", "play", "pause", "show", "hide", "enable", "disable", "toggle", "refresh", "submit", "fetch", "request", "response", "headers", "body", "query", "params", "cookies", "session", "user", "app", "GetChildren", "GetDescendants", "FindFirstChild", "WaitForChild", "IsA", "Play", "Stop", "Get", "Set", "Add", "Remove", "Update", "Start", "Init"};
        if (!listed) { listed = true; for (size_t k = 0; k < fns.size(); k++) if (fns[k].item >= 0 && fns[k].n->k == N::Func) { string_view n = fns[k].n->s; if (n.empty() && fns_in[(size_t)fns[k].item].item) { const string& q = fns_in[(size_t)fns[k].item].item->name; size_t c = q.rfind("::"); n = string_view(q).substr(c == q.npos ? 0 : c + 2); } bool of_class = fns[k].cls >= 0 || fns[k].self >= 0 || (fns_in[(size_t)fns[k].item].item && has(fns_in[(size_t)fns[k].item].item->name, "::")); if (of_class && !fns_in[(size_t)fns[k].item].test) methods[id(n)].push_back((int)k); }
            if (lang != Lang::Python) for (size_t o = 0; o < objs.size(); o++) if (objs[o].k == Tab) for (auto [n, s] : objs[o].has) { const auto& v = of(val(s)); if (v.size() > 3) continue; for (int q : v) if (objs[(size_t)q].k == Fun) { int k = objs[(size_t)q].a; if (fns[(size_t)k].item < 0 || fns_in[(size_t)fns[(size_t)k].item].test) continue; auto& l = methods[n]; if (std::find(l.begin(), l.end(), k) == l.end()) l.push_back(k); } } }        // res.set = res.header = function ...
        string_view w = names[(size_t)at_->aux]; bool usual = w.size() < 3 || common.count(w); if (w.size() < 2 || w.starts_with("__")) return; auto i = methods.find(at_->aux); if (i == methods.end()) return; vector<int> c; for (int k : i->second) { auto& f = fns[(size_t)k]; if (mods[(size_t)f.mod].tree->lang != lang) continue; if (args >= 0 && lang == Lang::Python) { int most = 0, least = 0; bool rest = false; for (size_t q = f.still ? 0 : 1; q < f.n->n; q++) { auto* p = f.n->v[q]; if (p->is(N::Rest) || p->is(N::KwRest)) rest = true; else { most++; if (!p->z) least++; } } if (args < least - 0 || (!rest && args > most)) continue; } c.push_back(k); }
        if (c.empty()) return; string who; Node* from = at_->x; while (from && from->k == N::Call && from->x && from->x->k == N::Attr && from->x->x) from = from->x->x; if (from) who = string(from->s); string rough; for (char x : who) if (x != '_') rough += (char)tolower((unsigned char)x);      // cart.total() and the class Cart
        if (usual) { vector<int> by; for (int k : c) { string p; if (auto* it = fns_in[(size_t)fns[(size_t)k].item].item) for (char x : lower(owner_name(k, it))) if (x != '_') p += x; if (rough.size() > 2 && p == rough) by.push_back(k); } c = by; } else if (c.size() > 1 && rough.size() > 2) { vector<int> by; for (int k : c) { string o; if (auto* it = fns_in[(size_t)fns[(size_t)k].item].item) o = lower(owner_name(k, it)); string p; for (char x : o) if (x != '_') p += x; if (!p.empty() && (p == rough || p.ends_with(rough) || rough.ends_with(p))) by.push_back(k); } if (!by.empty()) c = by; }
        if (c.size() > 3) return; for (int k : c) if (int to = item_of(k); to >= 0 && to != cur_item) maybe[(size_t)cur_item].push_back(to);
    }
    string owner_name(int k, const Item* it) const { return fns_in[(size_t)fns[(size_t)k].item].src->owner(*it); }

    // ---------------------------------------------------------------- mistakes that show without running anything
    // How many letters differ. Two that changed places count as one.
    static size_t far(const string& a, const string& b) { auto low = [](char c) { return tolower((unsigned char)c); }; vector<size_t> was, r(b.size() + 1), now; for (size_t j = 0; j <= b.size(); j++) r[j] = j; for (size_t i = 1; i <= a.size(); i++) { now.assign(b.size() + 1, i); for (size_t j = 1; j <= b.size(); j++) { now[j] = std::min({r[j] + 1, now[j - 1] + 1, r[j - 1] + (low(a[i - 1]) != low(b[j - 1]))}); if (i > 1 && j > 1 && low(a[i - 1]) == low(b[j - 2]) && low(a[i - 2]) == low(b[j - 1])) now[j] = std::min(now[j], was[j - 2] + 1); } was = r; r = now; } return r[b.size()]; }
    static bool excused(const string& t, int line) { size_t i = 0; for (int l = 1; l < line - 1; l++) { i = t.find('\n', i); if (i == t.npos) return false; i++; } if (line < 2) return false; string_view b = string_view(t).substr(i, t.find('\n', i) - i); return has(b, "@ts-expect-error") || has(b, "@ts-ignore") || has(b, "eslint-disable-next-line"); }
    void problem(const Source* f, int line, const string& text, const string& help, const string& key_) { if (f->lang() == Lang::Script && key_ != "syntax" && excused(f->text, line)) return; for (auto& p : problems) if (p.src == f && p.line == line && p.text == text) return; problems.push_back({f, line, text, help, key_}); }
    string where_slot(int s) const { Node* d = slots[(size_t)s].decl; if (!d) return ""; int m = objs[(size_t)slots[(size_t)s].owner].mod; if (m < 0) m = objs[(size_t)slots[(size_t)s].owner].k == Mod ? objs[(size_t)slots[(size_t)s].owner].a : -1; return m < 0 ? "" : "  (" + mods[(size_t)m].src->rel + ":" + std::to_string(d->line) + ")"; }
    // The names that an object has, its nearest first when one of them is near.
    string choice(int o, const string& want, const string& who) {
        std::map<string, int> all; auto take = [&](int x) { if (x >= 0) for (auto [n, s] : objs[(size_t)x].has) if (!names[(size_t)n].starts_with("__")) all.insert({string(names[(size_t)n]), s}); }; int c = objs[(size_t)o].k == Inst ? objs[(size_t)o].a : o; for (int x : vector<int>(mro(c))) { take(x); if (objs[(size_t)x].k == Cls || objs[(size_t)x].k == Tab) take(objs[(size_t)x].a); } take(o); all.erase(want);
        near_ = false; string best; size_t d = 99; for (auto& [n, s] : all) { size_t x = far(want, n); string a = lower(n), b = lower(want); if (x > std::max<size_t>(1, std::min(n.size(), want.size()) / 3) && !(n.size() > 3 && want.size() > 3 && (has(a, b) || has(b, a)))) continue; if (x < d) { d = x; best = n; } } near_ = !best.empty(); if (near_) return "    " + who + " has " + best + where_slot(all[best]) + "\n";
        string l; size_t k = 0; for (auto& [n, s] : all) { if (n.size() < 2 || slots[(size_t)s].kind == 'i') continue; if (k++ == 12) { l += ", ..."; break; } l += (k > 1 ? ", " : "") + n; } return l.empty() ? "" : "    " + who + " has " + l + "\n";
    }
    string called(int o) const { auto& x = objs[(size_t)o]; if (x.k == Inst) return called(x.a); if (x.k == Cls) return x.n ? string(x.n->s) : ""; if (x.k == Mod) return x.a >= 0 ? mods[(size_t)x.a].src->rel : string(names[(size_t)x.b]); return ""; }
    // A class calls something on itself that it does not have, and nobody here makes one or builds on it: others are meant to fill that in.
    bool unfinished(const Node* f) { if (!f->x || f->x->k != N::Name || objs[(size_t)culprit].k != Inst) return false; bool own = lang == Lang::Script ? f->x->s == "this" : f->x->ref >= 0 && slots[(size_t)f->x->ref].kind == 's'; int c = objs[(size_t)culprit].a; return own && !built.count(c) && subs(c).empty() && !near_; }
    bool near_ = false;
    void not_there(Node* f, bool call_) {
        nothing = false; if (!recording || !looking || culprit < 0 || expected) return; string n(f->s); if (n.empty() || asked.count(f->aux) || set_somewhere.count(f->aux)) return; string who = called(culprit); if (who.empty() || has(who, "Mixin") || has(who, "mixin")) return; (void)call_; auto k = objs[(size_t)culprit].k; if (lang == Lang::Luau) return;
        if (k == Mod && objs[(size_t)culprit].a >= 0 && mods[(size_t)objs[(size_t)culprit].a].tree->error.size()) return; string help = choice(culprit, n, who); if (unfinished(f)) return; problem(M->src, f->line, who + " has no '" + n + "'", help, "attr|" + who + "|" + n);
    }
    static bool generated(string_view n) { return n.starts_with("_version") || n == "version" || n == "__version__" || n.ends_with("_pb2") || n.ends_with("_pb2_grpc") || n.starts_with("_build") || n == "_generated"; }
    bool on_disk(const string& dir, string_view n) const { std::error_code ec; fs::path d = fs::path(root + dir); for (fs::directory_iterator i(d, ec), e; !ec && i != e; i.increment(ec)) { string f = i->path().filename().string(); if (f == n || (f.size() > n.size() && f.compare(0, n.size(), n) == 0 && f[n.size()] == '.')) return true; } return false; }
    void no_import(const Alias& a) {
        Module& m = mods[(size_t)a.mod]; string n(names[(size_t)a.name]), who = called(a.target); int f = objs[(size_t)a.target].a; if (generated(n) || n.starts_with("__") || (f >= 0 && (mods[(size_t)f].tree->error.size() || mods[(size_t)f].tree->odd))) return; for (int x : f >= 0 ? mods[(size_t)f].stars : vector<int>()) if (x < 0) return; if ((f < 0 || mods[(size_t)f].is_package) && on_disk(f < 0 ? who : mods[(size_t)f].dir, n)) return; if (f < 0 && a.n) who = "the folder " + who;
        problem(m.src, a.n ? a.n->line : 1, who + " has no '" + n + "' to import", choice(a.target, n, who), "import|" + who + "|" + n);
    }
    // Called with arguments that the function does not take. Only for what is surely meant, and only in Python, where it stops the program.
    void count(int o, Node* n, const vector<Arg>& a) {
        if (lang != Lang::Python || expected) return; size_t skip = 0; int k = -1; string who; if (objs[(size_t)o].k == Fun || objs[(size_t)o].k == Bnd) { k = func_of(o); skip = objs[(size_t)o].k == Bnd; who = string(fns[(size_t)k].n->s); } else if (objs[(size_t)o].k == Cls) { who = string(objs[(size_t)o].n->s); for (int x : mro(o)) { if (objs[(size_t)x].open || find(x, id("__new__")) >= 0) return; if (int s = find(x, init_); s >= 0) { if (of(val(s)).size() != 1) return; k = func_of(of(val(s))[0]); skip = 1; break; } } if (k < 0) return; } else return;
        if (k < 0) return; auto& f = fns[(size_t)k]; if (f.wrapped || f.getter || f.lambda || f.n->s.empty() || f.n->s == "__new__" || (f.cls >= 0 && objs[(size_t)o].k == Fun && !f.still)) return; size_t given_ = 0, most = 0; bool rest = false, all = false; std::set<string_view> by; for (auto& x : a) { if (x.rest || x.all) return; if (x.name >= 0) by.insert(names[(size_t)x.name]); else given_++; } vector<Node*> p; for (size_t i = skip; i < f.n->n; i++) { Node* q = f.n->v[i]; if (q->is(N::Rest)) rest = true; else if (q->is(N::KwRest)) all = true; else { p.push_back(q); if (!q->is(N::Const)) most++; } }
        string at_ = "    it is " + squash_(f.n->t) + "  (" + mods[(size_t)f.mod].src->rel + ":" + std::to_string(f.n->line) + ")\n", key_ = "args|" + who + "|" + std::to_string(n->a - (fns[(size_t)cur].n ? fns[(size_t)cur].n->a : 0)); if (given_ > most && !rest) { problem(M->src, n->line, who + "() takes " + std::to_string(most) + " argument" + (most == 1 ? "" : "s") + ", but " + std::to_string(given_) + (given_ == 1 ? " is" : " are") + " given", at_, key_); return; }
        for (auto w : by) if (!all && std::none_of(p.begin(), p.end(), [&](auto* q) { return q->s == w; })) { problem(M->src, n->line, who + "() has no parameter '" + string(w) + "'", at_, key_); return; } size_t i = 0; for (auto* q : p) { bool got = (!q->is(N::Const) && i < given_) || by.count(q->s) || q->z; if (!q->is(N::Const)) i++; if (!got) { problem(M->src, n->line, who + "() needs '" + string(q->s) + "', which is not given", at_, key_); return; } }
    }
    static string squash_(string_view t) { string o; for (char c : t) if (!isspace((unsigned char)c)) o += c; else if (!o.empty() && o.back() != ' ') o += ' '; while (!o.empty() && (o.back() == ' ' || o.back() == ':')) o.pop_back(); return clip(o, 160); }
    void look_around() {
        for (auto& m : mods) {
            if (!m.tree->error.empty()) { problem(m.src, m.tree->error_line, m.tree->error, "", "syntax"); continue; } cur_mod = m.index; M = &m; lang = m.tree->lang; if (lang == Lang::Script) { look_js(m); continue; } if (lang == Lang::Luau) { look_luau(m); continue; }
            for (auto& [n, t] : m.missing) { string last = t.substr(t.find_last_of('.') + 1); if (generated(last)) continue; size_t d = 0; string dir = m.dir; if (t.starts_with(".")) { for (d = 1; d < t.size() && t[d] == '.'; d++) dir = up_from(dir); if (d >= t.size()) continue; if (on_disk(dir, string_view(t).substr(d, t.find('.', d) - d))) continue; } if (int o = python_module(m, t.substr(0, t.find('.', d))); o >= 0 && objs[(size_t)o].a >= 0 && mods[(size_t)objs[(size_t)o].a].tree->odd) continue; problem(m.src, n->line, "there is no module '" + t + "'", near_module(t, m), "module|" + t); }
            if (m.tree->odd || has(*m.tree->text, "except NameError") || has(*m.tree->text, "NameError)")) continue; for (auto& [n, scope] : m.free) { if (python_builtin(n->s)) continue; Val v = inside_module(m.obj, id(n->s)); if (found_ || v.f) continue; problem(m.src, n->line, "'" + string(n->s) + "' is not defined", near_name(n, scope, m), "name|" + string(n->s)); }
        }
    }
    string near_module(const string& t, const Module& m) { string last = t.substr(t.find_last_of('.') + 1), best; size_t d = 99; for (auto& x : mods) { if (x.tree->lang != m.tree->lang) continue; string f = fs::path(x.src->rel).stem().string(); if (f == "__init__") f = fs::path(x.dir).filename().string(); if (size_t q = far(last, f); q < d && q <= std::max<size_t>(1, last.size() / 3)) { d = q; best = x.src->rel; } } return best.empty() ? "" : "    there is " + best + "\n"; }
    // What can be seen from this place first, then what the other files define.
    string near_name(Node* n, int scope, const Module& m) {
        string want(n->s), best, at_; size_t d = 99; auto see = [&](const string& x, const string& w, size_t more) { size_t q = far(want, x); if (q <= std::max<size_t>(1, want.size() / 3) && q + more < d) { d = q + more; best = x; at_ = w; } };
        for (int s = scope; s >= 0; s = objs[(size_t)s].outer) if (objs[(size_t)s].k != Cls || s == scope) for (auto [x, sl] : objs[(size_t)s].has) if (string(names[(size_t)x]) != want) see(string(names[(size_t)x]), slots[(size_t)sl].decl ? "line " + std::to_string(slots[(size_t)sl].decl->line) : "", 0);
        if (m.tree->lang == Lang::Script && !m.esm) for (auto& [x, v] : page_names) if (string w(names[(size_t)x]); w != want && !v.empty() && slots[(size_t)v[0]].decl) if (int o = objs[(size_t)slots[(size_t)v[0]].owner].a; o >= 0 && &mods[(size_t)o] != &m) see(w, mods[(size_t)o].src->rel + ":" + std::to_string(slots[(size_t)v[0]].decl->line), 0); if (!best.empty() && d <= 2) return "    the nearest name here is " + best + (at_.empty() ? "" : "  (" + at_ + ")") + "\n";
        string l; size_t k = 0; for (auto& x : mods) if (&x != &m && x.tree->lang == m.tree->lang) if (int s = find(x.obj, id(want)); s >= 0 && slots[(size_t)s].kind != 'i' && slots[(size_t)s].decl && k++ < 3) l += (l.empty() ? "" : ", ") + x.src->rel + ":" + std::to_string(slots[(size_t)s].decl->line); if (!l.empty()) return "    it is in " + l + ", and this file does not import it\n";
        for (int s = scope; s >= 0; s = objs[(size_t)s].outer) if (objs[(size_t)s].k == Frame) { int c = -1; for (auto& f : fns) if (f.frame == s && f.cls >= 0) c = f.cls; if (c >= 0) { bool none = false; Val v = member(inst(c), id(want), none); if (!none && (v.set || v.f == 0) && objs[(size_t)c].n) return "    " + string(objs[(size_t)c].n->s) + " has it, so it has to be " + (lang == Lang::Script ? "this." : "self.") + want + "\n"; break; } }
        return best.empty() ? "" : "    the nearest name here is " + best + (at_.empty() ? "" : "  (" + at_ + ")") + "\n";
    }

    // ---------------------------------------------------------------- Luau
    struct Spot { string name; int up = -1, mod = -1; std::map<string, int> in; }; vector<Spot> spots; vector<int> spot_of, spot_obj; bool rojo = false;
    int spot(int up, const string& name) { if (auto i = spots[(size_t)up].in.find(name); i != spots[(size_t)up].in.end()) return i->second; spots.push_back({name, up, -1, {}}); spots[(size_t)up].in[name] = (int)spots.size() - 1; return (int)spots.size() - 1; }
    static string script_name(string f) { for (const char* e : {".server.luau", ".client.luau", ".server.lua", ".client.lua", ".luau", ".lua"}) if (f.size() > strlen(e) && f.ends_with(e)) return f.substr(0, f.size() - strlen(e)); return ""; }
    void folder(int at_, const string& dir, int deep = 0) {        // the files of a folder, as Rojo puts them into the game
        if (deep > 20) return; std::error_code ec; fs::path p(root + dir); if (fs::is_regular_file(p, ec)) { if (auto i = by_path.find(dir); i != by_path.end()) { spots[(size_t)at_].mod = i->second; if (spot_of[(size_t)i->second] < 0) spot_of[(size_t)i->second] = at_; } return; }
        for (fs::directory_iterator i(p, ec), e; !ec && i != e; i.increment(ec)) {
            string f = i->path().filename().string(), rel = dir.empty() ? f : dir + "/" + f; if (i->is_directory(ec)) { if (f[0] == '.' || f == "node_modules") continue; if (fs::exists(i->path() / "default.project.json", ec)) { string t = read_file(i->path() / "default.project.json"); Json j = Json::parse(t); string n = j["name"].text.empty() ? f : f; project(spot(at_, n), j["tree"], rel, deep + 1); continue; } folder(spot(at_, f), rel, deep + 1); continue; }
            auto m = by_path.find(rel); if (m == by_path.end()) continue; string n = script_name(f); if (n.empty()) continue; int to = n == "init" ? at_ : spot(at_, n); if (spots[(size_t)to].mod < 0) spots[(size_t)to].mod = m->second; if (spot_of[(size_t)m->second] < 0) spot_of[(size_t)m->second] = to;
        }
    }
    void project(int at_, const Json& j, const string& dir, int deep) { if (deep > 20) return; string p = j["$path"].type == Json::Obj ? j["$path"]["optional"].text : j["$path"].text; if (!p.empty()) { string q = (fs::path(dir) / p).lexically_normal().generic_string(); while (q.size() > 1 && q.back() == '/') q.pop_back(); if (q == ".") q.clear(); folder(at_, q, deep + 1); } for (auto& [k, v] : j.fields) if (!k.starts_with("$") && v.type == Json::Obj) project(spot(at_, k), v, dir, deep + 1); }
    void game() {
        spot_of.assign(mods.size(), -1); bool any = false; for (auto& m : mods) any = any || m.tree->lang == Lang::Luau; if (!any) return; spots.push_back({"game", -1, -1, {}}); std::error_code ec; vector<string> files; for (fs::directory_iterator i(fs::path(root.empty() ? "." : root), ec), e; !ec && i != e; i.increment(ec)) if (string f = i->path().filename().string(); f.ends_with(".project.json")) files.push_back(f);
        std::sort(files.begin(), files.end(), [](auto& a, auto& b) { return (a == "default.project.json") > (b == "default.project.json") || ((a == "default.project.json") == (b == "default.project.json") && a < b); }); for (auto& f : files) { Json j = Json::parse(read_file(root + f)); if (j["tree"].type != Json::Obj) continue; rojo = true; int at_ = 0; if (&f != &files[0]) { spots.push_back({"game", -1, -1, {}}); at_ = (int)spots.size() - 1; } project(at_, j["tree"], "", 0); }
        // What no project file names keeps the place that its folder gives it.
        int rest = (int)spots.size(); spots.push_back({"game", -1, -1, {}}); for (auto& m : mods) if (m.tree->lang == Lang::Luau && spot_of[(size_t)m.index] < 0) { int at_ = rest; for (auto& d : split(m.dir, '/')) if (!d.empty()) at_ = spot(at_, d); string n = script_name(m.src->rel.substr(m.src->rel.rfind('/') == string::npos ? 0 : m.src->rel.rfind('/') + 1)); if (n != "init") at_ = spot(at_, n); spot_of[(size_t)m.index] = at_; if (spots[(size_t)at_].mod < 0) spots[(size_t)at_].mod = m.index; }
    }
    int place(int s) { if (spot_obj.size() < spots.size()) spot_obj.resize(spots.size(), -1); if (spot_obj[(size_t)s] < 0) { int o = object(Place, -1, nullptr); objs[(size_t)o].a = s; spot_obj[(size_t)s] = o; } return spot_obj[(size_t)s]; }
    Val of_place(int o, int name) { int s = objs[(size_t)o].a; string w(names[(size_t)name]); if (w == "Parent") return spots[(size_t)s].up >= 0 ? one(place(spots[(size_t)s].up)) : ext_any(); if (auto i = spots[(size_t)s].in.find(w); i != spots[(size_t)s].in.end()) return one(place(i->second)); return one(ext("instance." + w)); }
    Val given_by(int mod) { Val v = first(val(fns[(size_t)mods[(size_t)mod].top].ret)); return v; }      // what require() of it returns
    Val luau_free(Node* n) { string_view w = n->s; if (w == "script") return spot_of[(size_t)cur_mod] >= 0 ? one(place(spot_of[(size_t)cur_mod])) : ext_any(); if (w == "game") return one(place(0)); if (w == "workspace") return of_place(place(0), id("Workspace")); return one(ext(string(w))); }
    // Of several results the first, where only one is wanted.
    Val first(Val v) { bool many = false; for (int o : of(v)) many = many || (objs[(size_t)o].k == Lst && objs[(size_t)o].tuple); if (!many) return v; Val out{0, soft(v)}; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Lst && objs[(size_t)o].tuple) { if (int s = find(o, zero); s >= 0) out = both(out, first(val(s))); } else out = both(out, one(o)); return out; }
    Val value(Val v, size_t i) { Val out{0, soft(v)}; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Lst && objs[(size_t)o].tuple) { if (int s = find(o, id_of(std::to_string(i))); s >= 0) out = both(out, first(val(s))); else out.f |= Any; } else if (i == 0) out = both(out, one(o)); else out.f |= Any; return out; }
    Val self_of(int t) { Val v = one(t); if (objs[(size_t)t].k != Tab) return v; if (objs[(size_t)t].a >= 0) v = both(v, one(objs[(size_t)t].a)); if (objs[(size_t)t].b >= 0) v = both(v, one(inst(objs[(size_t)t].b))); for (int d : vector<int>(subs(t))) if (objs[(size_t)d].a >= 0) v = both(v, one(objs[(size_t)d].a)); return v; }
    void own_function(int o, Node* f) {     // a function in a table: self is the table, or what has it as its class
        while (f && f->k == N::Cast) f = f->x; if (!f || f->k != N::Func || f->ref < 0) return; int k = func_of(f->ref); if (k < 0) return; if (fns[(size_t)k].cls < 0) fns[(size_t)k].cls = o; if (lang == Lang::Script) { if (fns[(size_t)k].self >= 0) join(fns[(size_t)k].self, objs[(size_t)o].k == Cls ? one(inst(o)) : one(o)); return; }
        if (lang != Lang::Luau) return; int s = fns[(size_t)k].self; if (s < 0 && !fns[(size_t)k].params.empty() && f->n && f->v[0]->s == "self") { s = fns[(size_t)k].params[0]; slots[(size_t)s].kind = 's'; } if (s >= 0) { slots[(size_t)s].kind = 's'; join(s, self_of(o)); }
    }
    std::unordered_map<int, int> made; Val table_for(Node* x, Val r) {        // function X:go() where X is nothing that is known: X becomes a table of its own
        Val t; for (int o : of(r)) if (objs[(size_t)o].k == Tab) t = both(t, one(o)); if (t.set) return t; for (int o : of(r)) if (objs[(size_t)o].k == Inst || objs[(size_t)o].k == Lst) t = both(t, one(o)); if (t.set) return t; if (!x || (x->k != N::Name && x->k != N::Attr) || (x->k == N::Name && x->ref < 0)) return r; int key_ = x->k == N::Name ? x->ref : -2 - id(x->s);
        auto [i, fresh] = made.insert({key_, -1}); if (fresh) { i->second = object(Tab, cur_mod, x); objs[(size_t)i->second].open = true; } int o = i->second; if (x->k == N::Name) join(x->ref, one(o)); else set(first(eval(x->x)), x->aux, one(o)); return one(o);
    }
    Val luau_assigned(Node* n) {
        Node* x = n->x; if (x && x->k == N::Func && n->n == 1) {
            Val v = eval(x); Node* t = n->v[0]; if (t->k == N::Name) { if (t->ref >= 0) join(t->ref, v); return v; } if (t->k == N::Attr) { Val r = table_for(t->x, first(eval(t->x))); for (int o : vector<int>(of(r))) { own_function(o, x); if (objs[(size_t)o].k == Lst) objs[(size_t)o].k = Tab; } set(r, t->aux, v); declared_at(r, t); if (recording && (t->s == "OnServerInvoke" || t->s == "OnClientInvoke" || t->s == "OnInvoke")) if (string w = remote_name(t->x, r); !w.empty()) channels[(t->s == "OnServerInvoke" ? "server " : t->s == "OnClientInvoke" ? "client " : "own ") + w].first.push_back(v); return v; } assign(t, v); return v;
        }
        if (n->is(N::Aug)) { Val v = eval(x); dunder(eval(n->v[0]), "+"); return v; }
        if (x && x->k == N::List && x->is(N::Tuple)) { vector<Val> v; for (auto* c : *x) v.push_back(eval(c)); for (size_t i = 0; i < n->n; i++) assign(n->v[i], i + 1 < v.size() ? first(v[i]) : i < v.size() ? first(v[i]) : value(v.back(), i - v.size() + 1)); return {}; }
        Val v = eval(x); for (size_t i = 0; i < n->n; i++) { Val w = n->n == 1 ? first(v) : value(v, i); if (!i && n->y) w = both(w, type_val(n->y)); assign(n->v[i], w); } return v;
    }
    Val parts_of(int o) { Val v = val(objs[(size_t)o].elem); for (auto [n, s] : vector<std::pair<int, int>>(objs[(size_t)o].has)) v = both(v, val(s)); return v; }
    void luau_loop(Node* n, Val it) {
        if (n->is(N::Const)) { for (auto* t : *n) assign(t, number_); return; } Node* x = n->x; Val src = it; if (x && x->k == N::Call && x->x && x->x->k == N::Name && x->x->ref < 0 && (x->x->s == "pairs" || x->x->s == "ipairs") && x->n) src = eval(x->v[0]); else if (x && x->k == N::List && x->is(N::Tuple) && x->n > 1 && x->v[0]->s == "next") src = eval(x->v[1]); src = first(src); Val e{0, soft(src)}; if (!src.set) e.f |= Any;
        for (int o : vector<int>(of(src))) { auto kind = objs[(size_t)o].k; if (kind == Tab || kind == Lst || kind == Inst) e = both(e, parts_of(o)); else if (kind == Fun) { Val r = result(objs[(size_t)o].a); for (size_t i = 0; i < n->n; i++) assign(n->v[i], value(r, i)); return; } else if (kind == Ext) e = both(e, one(ext("instance"))); else e.f |= Any; } for (size_t i = 0; i < n->n; i++) assign(n->v[i], i == 0 ? one(ext("key")) : i == 1 ? e : Val{0, Any});
    }
    Val of_table(int o, int name, bool& none) {
        Val v; bool got = false, open = false; for (int x : vector<int>(mro(o))) { if (int s = find(x, name); s >= 0) { v = val(s); got = true; break; } open = open || objs[(size_t)x].open || objs[(size_t)x].elem >= 0; if (int i = find(x, index_); i >= 0 && x != o) for (int q : of(val(i))) if (func_of(q) >= 0) open = true; }
        if (!got) for (int d : vector<int>(subs(o))) if (int s = find(d, name); s >= 0) { v = both(v, val(s)); got = true; } if (got) { for (int q : vector<int>(of(v))) if (int k = func_of(q); k >= 0 && lang == Lang::Script && fns[(size_t)k].getter) { touch(k); return result(k); } return v; } if (objs[(size_t)o].elem >= 0) { v = val(objs[(size_t)o].elem); v.f |= Any; any_name = true; return v; } if (open) return ext_any(); none = true; return {};
    }
    Val of_table_instance(int o, int name, bool& none) {      // c is the metatable
        int c = objs[(size_t)o].a; Val v; bool got = false, open = false; if (int s = find(o, name); s >= 0) { v = val(s); got = true; } Val heads; if (int i = find(c, index_); i >= 0) heads = val(i); if (heads.f) open = true;
        for (int h : vector<int>(of(heads))) { if (objs[(size_t)h].k == Tab) { bool n2 = false; Val w = of_table(h, name, n2); if (!n2) { v = both(v, w); got = got || w.set || !w.f; open = open || w.f; } for (int d : vector<int>(subs(h))) if (int s = find(d, name); s >= 0) { v = both(v, val(s)); got = true; } } else if (int k = func_of(h); k >= 0) { touch(k); v = both(v, result(k)); open = true; } else open = true; }
        if (got) return v; if (objs[(size_t)o].elem >= 0) { v = both(v, val(objs[(size_t)o].elem)); v.f |= Any; any_name = true; return v; } if (open || objs[(size_t)c].open) return ext_any(); none = true; return {};
    }
    Val luau_call(Node* n) {
        Node* f = n->x; if (f->k == N::Name && f->s == "require" && (f->ref < 0 || (n->n == 1 && n->v[0]->k == N::Str))) return require_(n); Val recv, fv; bool colon = f->k == N::Attr && f->is(N::Colon);
        if (f->k == N::Attr) {
            recv = first(eval(f->x)); if (colon && n->n && n->v[0]->k == N::Str) { string_view w = f->s; if (w == "GetService" || w == "WaitForChild" || w == "FindFirstChild" || w == "FindService") { if (w == "GetService" && f->x && f->x->k == N::Name && f->x->s == "game") service(n, n->v[0]->s); Val out; for (int o : vector<int>(of(recv))) out = both(out, objs[(size_t)o].k == Place ? of_place(o, id(n->v[0]->s)) : one(ext("instance." + string(n->v[0]->s)))); if (!out.set) out.f |= Any; return out; } }
            any_name = false; fv = get(recv, f->aux); if (nothing) luau_not_there(f, recv); used_or_perhaps({}, fv); if (!fv.set) guess(recv, f, (int)n->n);
        } else { fv = first(eval(f)); if (f->k != N::Name) used(fv); }
        vector<Arg> a; for (size_t i = 0; i < n->n; i++) { Val v = eval(n->v[i]); if (i + 1 < n->n) a.push_back({-1, first(v)}); else { a.push_back({-1, first(v)}); for (int o : of(v)) if (objs[(size_t)o].k == Lst && objs[(size_t)o].tuple) { for (size_t k = 1; k < 6; k++) a.push_back({-1, value(v, k)}); break; } } } Val out; out.f = fv.f & Any; if (!fv.set) out.f |= Any;
        if (colon) remotes(f, recv, a);
        for (int o : vector<int>(of(fv))) {
            int k = func_of(o); if (k >= 0) { int self = fns[(size_t)k].self; if (colon && self >= 0) { Val r{recv.set, 0}; join(self, r); out = both(out, run(k, a, 0)); } else if (colon) { vector<Arg> b = {{-1, {recv.set, 0}}}; b.insert(b.end(), a.begin(), a.end()); out = both(out, run(k, b, 0)); } else if (self >= 0) { if (!a.empty()) join(self, {a[0].v.set, 0}); vector<Arg> b(a.begin() + (a.empty() ? 0 : 1), a.end()); out = both(out, run(k, b, 0)); } else out = both(out, run(k, a, 0)); continue; }
            if (objs[(size_t)o].k == Inst) { int c = objs[(size_t)o].a; if (int s = find(c, id("__call")); s >= 0) { used(val(s)); for (int q : vector<int>(of(val(s)))) if (int z = func_of(q); z >= 0) out = both(out, run(z, a, 1)); } else out.f |= Any; continue; } if (objs[(size_t)o].k == Ext) out = both(out, luau_outside(o, n, a)); else out.f |= Any;
        }
        return out;
    }
    // setmetatable(t, m). A table that is made right here stays itself and gets m behind it. What comes out of another function,
    // as in setmetatable(Base.new(), Cart), is a new thing with the same fields: otherwise every class built on Base would be one.
    Val set_meta(Val t, Val m, Node* n) {
        if (!m.set) return t; Val out{0, soft(t)}; auto in_here = [&](const Obj& o) { if (o.k != Tab || !o.n || o.mod != cur_mod || cur < 0) return false; Node* f = fns[(size_t)cur].n; return cur == M->top || (o.n->a >= f->a && o.n->a <= f->b); }; Node* a = n && n->n ? n->v[0] : nullptr; while (a && a->k == N::Cast) a = a->x;
        for (int x : vector<int>(of(m))) {
            if (objs[(size_t)x].k == Lst) objs[(size_t)x].k = Tab; if (objs[(size_t)x].k != Tab) { out = both(out, t); out.f |= Any; continue; } int i = inst(x); Val heads; if (int s = find(x, index_); s >= 0) heads = val(s); bool all = heads.set && !heads.f; for (int h : vector<int>(of(heads))) { if (objs[(size_t)h].k != Tab) all = false; else if (h != x && objs[(size_t)h].b < 0) objs[(size_t)h].b = x; }
            if (!all || find(x, id("__call")) >= 0) out = both(out, one(i)); vector<int> from = of(t); if (from.empty()) from.push_back(-1);
            for (int q : from) {
                if (q >= 0 && objs[(size_t)q].k == Lst) objs[(size_t)q].k = Tab; if (q >= 0 && objs[(size_t)q].k != Tab && objs[(size_t)q].k != Inst) { if (objs[(size_t)q].k != Ext) out = both(out, one(q)); continue; } int o = q;
                if (q < 0 || !in_here(objs[(size_t)q])) { if (!n) { out = both(out, one(i)); continue; } o = at_call(n, Tab); if (o == q) continue; if (q < 0) objs[(size_t)o].open = true; else { for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) if (!names[(size_t)nm].starts_with("__")) join(slot(o, nm, 'm', slots[(size_t)sl].decl), val(sl)); if (objs[(size_t)q].elem >= 0) join(elem(o), val(objs[(size_t)q].elem)); for (int u : vector<int>(objs[(size_t)q].k == Tab ? objs[(size_t)q].up : vector<int>{})) base(o, u); } if (a && a->k == N::Name && a->ref >= 0) join(a->ref, one(o)); }
                for (int h : vector<int>(of(heads))) if (objs[(size_t)h].k == Tab && h != o) base(o, h); out = both(out, one(o)); if (o == x) continue;
                for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)o].has)) if (!names[(size_t)nm].starts_with("__") && !is_method(val(sl))) join(slot(i, nm, 'm', slots[(size_t)sl].decl), val(sl)); if (objs[(size_t)o].elem >= 0) join(elem(i), val(objs[(size_t)o].elem));
            }
        }
        return out;
    }
    bool is_method(Val v) const { for (int o : of(v)) if (int k = func_of(o); k >= 0 && fns[(size_t)k].self >= 0) return true; return false; }
    Val luau_outside(int o, Node* n, vector<Arg>& a) {
        string path(outside_name(o)); auto is = [&](std::initializer_list<string_view> v) { return std::find(v.begin(), v.end(), path) != v.end(); }; Val x = a.empty() ? Val{} : a[0].v, y = a.size() > 1 ? a[1].v : Val{};
        if (path == "setmetatable") return set_meta(x, y, n); if (path == "getmetatable") { Val v; for (int q : of(x)) if (objs[(size_t)q].k == Inst) v = both(v, one(objs[(size_t)q].a)); if (!v.set) v.f |= Any; return v; } if (is({"assert", "table.freeze", "table.clone", "select"})) return path == "select" ? Val{0, Any} : x; if (is({"table.insert"})) { Val e = a.size() > 2 ? a[2].v : y; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Lst || objs[(size_t)q].k == Inst) join(elem(q), e); return {}; }
        if (is({"table.remove", "table.unpack", "unpack", "next", "table.find"})) { Val v; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Lst) v = both(v, parts_of(q)); if (!v.set) v.f |= Any; return v; } if (path == "rawget" && n && n->n > 1 && n->v[1]->k == N::Str) { bool none = false; Val v; for (int q : vector<int>(of(x))) v = both(v, member(q, id(n->v[1]->s), none)); return v; } if (path == "rawset" && n && n->n > 2 && n->v[1]->k == N::Str) { set(x, id(n->v[1]->s), a[2].v); return x; }
        bool later = is({"pcall", "xpcall", "task.spawn", "task.defer", "task.delay", "spawn", "delay", "coroutine.wrap", "coroutine.create", "coroutine.resume", "table.sort", "table.foreach"}); if (later) { Val out; size_t at_ = is({"task.delay", "delay", "table.sort"}) ? 1 : 0; Val f = at_ < a.size() ? a[at_].v : Val{}; vector<Arg> rest; for (size_t i = at_ + (path == "xpcall" ? 2 : 1); i < a.size(); i++) rest.push_back({-1, a[i].v}); for (int q : vector<int>(of(f))) if (int k = func_of(q); k >= 0) { Val r; if (fns[(size_t)k].self >= 0) { if (!rest.empty()) join(fns[(size_t)k].self, {rest[0].v.set, 0}); vector<Arg> b(rest.begin() + (rest.empty() ? 0 : 1), rest.end()); r = run(k, b, 0); } else r = run(k, rest, 0); out = both(out, r); } if (path == "coroutine.wrap") return f; if (!is({"pcall", "xpcall"}) || !n) return Val{0, Any}; int l = at_call(n, Lst); objs[(size_t)l].tuple = true; join(slot(l, zero, 'm'), bool_); join(slot(l, one_, 'm'), first(out)); return one(l); }
        if (is({"loadstring", "getfenv", "setfenv"})) M->tree->odd = true; return one(ext(path + "()"));
    }
    Val require_(Node* n) {
        if (!n->n) return ext_any(); Node* x = n->v[0]; if (x->k == N::Str) { int m = luau_file(string(x->s)); return m >= 0 ? given_by(m) : ext_any(); } Val v = first(eval(x)), out; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Place) if (int m = spots[(size_t)objs[(size_t)o].a].mod; m >= 0) out = both(out, given_by(m)); if (out.set || out.f) return out;
        for (int o : of(v)) if (objs[(size_t)o].k == Place && spots[(size_t)objs[(size_t)o].a].mod >= 0) return {}; if (recording && looking) no_child(x); string last; if (x->k == N::Attr || x->k == N::Name) last = string(x->s); else if (x->k == N::Index && x->y && x->y->k == N::Str) last = string(x->y->s); else if (x->k == N::Call && x->n && x->v[0]->k == N::Str) last = string(x->v[0]->s); if (x->k == N::Name || last.empty()) return ext_any(); int only = -1; for (auto& m : mods) if (m.tree->lang == Lang::Luau && spot_of[(size_t)m.index] >= 0 && spots[(size_t)spot_of[(size_t)m.index]].name == last) { if (only >= 0) return ext_any(); only = m.index; } return only >= 0 && only != cur_mod ? given_by(only) : ext_any();
    }
    // require(script.Parent.Bnk), where the folder has a Bank.
    void no_child(Node* x) {
        while (x && x->k == N::Cast) x = x->x; string want; Node* from = nullptr; if (x && x->k == N::Attr) { want = string(x->s); from = x->x; } else if (x && x->k == N::Call && x->x && x->x->k == N::Attr && x->x->s == "WaitForChild" && x->n && x->v[0]->k == N::Str) { want = string(x->v[0]->s); from = x->x->x; } if (!from || want.size() < 3) return;
        bool rec = recording; recording = false; Val v = first(eval(from)); recording = rec; if (of(v).size() != 1 || objs[(size_t)of(v)[0]].k != Place) return; auto& s = spots[(size_t)objs[(size_t)of(v)[0]].a]; if (s.in.count(want)) return; string best; size_t d = 99; int mod = -1; for (auto& [n, k] : s.in) if (size_t q = far(want, n); q < d && q <= std::max<size_t>(1, want.size() / 4) && spots[(size_t)k].mod >= 0) { d = q; best = n; mod = spots[(size_t)k].mod; }
        if (!best.empty() && !(lower(best) == lower(want) && has("/" + mods[(size_t)mod].src->rel, "/init."))) problem(M->src, x->line, "there is no '" + want + "' in " + s.name, "    there is " + best + "  (" + mods[(size_t)mod].src->rel + ")\n", "module|" + want);
    }
    static constexpr const char* kServices[] = {"Players", "Lighting", "ReplicatedStorage", "ReplicatedFirst", "ServerScriptService", "ServerStorage", "StarterGui", "StarterPack", "StarterPlayer", "Teams", "SoundService", "TextChatService", "Workspace", "RunService", "UserInputService", "ContextActionService", "TweenService", "HttpService", "DataStoreService", "MemoryStoreService", "MessagingService", "MarketplaceService", "TeleportService", "CollectionService", "PhysicsService", "PathfindingService", "GuiService", "HapticService", "VRService", "BadgeService", "GroupService", "PolicyService", "LocalizationService", "TextService", "Debris", "InsertService", "AssetService", "ContentProvider", "ProximityPromptService", "VoiceChatService", "AvatarEditorService", "AnalyticsService", "SocialService", "UserService", "LogService", "MaterialService", "TestService", "ScriptContext", "Chat", "Stats", "Selection", "ChangeHistoryService", "StudioService"};
    void service(Node* n, string_view w) { if (!recording || !looking) return; string best; size_t d = 99; for (string k : kServices) { if (k == w) return; if (size_t q = far(string(w), k); q < d) { d = q; best = k; } } if (d <= 2 && w.size() > 5) problem(M->src, n->line, "there is no service '" + string(w) + "'", "    there is " + best + "\n", "service|" + string(w)); }
    int luau_file(string p) const {     // require("./cart"), require("@shared/cart")
        string dir = M->dir, f = M->src->rel; bool init = has("/" + f, "/init."); if (p.starts_with("@self")) p = "." + p.substr(5); else if (p.starts_with("@")) { size_t c = p.find('/'); string name = p.substr(1, c == p.npos ? c : c - 1); for (string d = dir;; d = up_from(d)) { std::error_code ec; string t = read_file(root + (d.empty() ? "" : d + "/") + ".luaurc"); if (!t.empty()) { Json j = Json::parse(t); string a = j["aliases"][name].text; if (!a.empty()) { p = (fs::path(d) / a).lexically_normal().generic_string() + (c == p.npos ? "" : p.substr(c)); return luau_at(p); } } if (d.empty()) break; } return -1; } else if (init && p.starts_with(".")) dir = up_from(dir);
        int x = luau_at((fs::path(p.starts_with(".") ? dir : "") / p).lexically_normal().generic_string()); if (x >= 0 || has(p, "/")) return x;
        if (by_name.empty()) for (auto& m : mods) if (m.tree->lang == Lang::Luau) { string n = script_name(m.src->rel); n = n.substr(n.rfind('/') == n.npos ? 0 : n.rfind('/') + 1); if (n == "init") n = m.dir.substr(m.dir.rfind('/') == m.dir.npos ? 0 : m.dir.rfind('/') + 1); auto [i, fresh] = by_name.insert({n, m.index}); if (!fresh) i->second = -1; }
        auto i = by_name.find(p); return i == by_name.end() ? -1 : i->second;         // require("Maid"), where a loader finds the only file with that name
    }
    mutable std::unordered_map<string, int> by_name;
    int luau_at(string p) const { while (p.starts_with("./")) p = p.substr(2); for (const char* e : {"", ".luau", ".lua", "/init.luau", "/init.lua"}) if (auto i = by_path.find(p + e); i != by_path.end()) return i->second; return -1; }
    Val luau_type(Node* t) { if (!t) return {}; auto [i, fresh] = types_seen.insert({t, {turn, {}}}); if (!fresh && i->second.first == turn) return i->second.second; i->second = {turn, {}}; Val v = luau_type_of(t); types_seen[t] = {turn, v}; return v; }
    Val luau_type_of(Node* t) {
        switch (t->k) {
            case N::Name: { int s = find(M->obj, id_of("type " + string(t->s))); if (s < 0 || !slots[(size_t)s].decl) return {}; if (auto i = type_of.find(s); i != type_of.end()) return luau_type(i->second); return {}; }
            case N::Cast: return t->is(N::TypeOnly) ? first(eval(t->x)) : Val{}; case N::Index: return luau_type(t->x); case N::Alt: { Val v; for (auto* c : *t) v = both(v, type_val(c)); return v; }
            case N::Attr: { Val v; int nm = id_of("type " + string(t->s)); if (t->x && t->x->k == N::Name && t->x->ref >= 0) for (auto& m : mods) if (m.tree->lang == Lang::Luau) if (int s = find(m.obj, nm); s >= 0 && type_of.count(s)) { Val a = given_by(m.index), b = val(t->x->ref); bool same_ = false; for (int o : of(a)) same_ = same_ || std::find(of(b).begin(), of(b).end(), o) != of(b).end(); if (same_) { Module* was = M; int wm = cur_mod; M = &m; cur_mod = m.index; v = both(v, type_val(type_of[s])); M = was; cur_mod = wm; } } return v; }
            case N::Dict: { int o = t->ref >= 0 ? t->ref : object(Tab, cur_mod, t); t->ref = o; objs[(size_t)o].open = true; for (auto* f : *t) if (f->k == N::Field && !f->s.empty()) join(slot(o, id(f->s), 'm', f), type_val(f->x)); return one(o); }
            case N::List: { int o = t->ref >= 0 ? t->ref : object(Lst, cur_mod, t); t->ref = o; for (auto* c : *t) join(elem(o), type_val(c)); return one(o); }
            default: return {};
        }
    }
    std::unordered_map<int, Node*> type_of;
    std::set<string_view> luau_names;
    void look_luau(Module& m) {
        if (m.tree->odd) return; if (luau_names.empty()) { string_view all = kLuauNames; for (size_t i = 0; i < all.size();) { size_t e = std::min(all.find(' ', i), all.size()); luau_names.insert(all.substr(i, e - i)); i = e + 1; } }
        for (auto& [n, scope] : m.free) { if (n->is(N::TypeOnly) || luau_names.count(n->s) || n->s.size() < 2) continue; if (find(m.obj, id(n->s)) >= 0 || (looked_settings(), word_in(luau_settings, n->s))) continue; problem(m.src, n->line, "'" + string(n->s) + "' is not defined", near_name(n, scope, m), "name|" + string(n->s)); }
    }
    string luau_settings; bool settings_read = false; void looked_settings() { if (settings_read) return; settings_read = true; std::error_code ec; for (fs::directory_iterator i(fs::path(root.empty() ? "." : root), ec), e; !ec && i != e; i.increment(ec)) { string f = i->path().filename().string(); if (f.ends_with(".d.lua") || f.ends_with(".d.luau") || f.starts_with("selene") || f == ".luacheckrc" || f == ".luaurc" || (f.ends_with(".yml") && !f.starts_with("."))) luau_settings += read_file(i->path()) + "\n"; } }
    // A table of the project that is asked for something it does not have.
    void luau_not_there(Node* f, Val recv) {
        nothing = false; if (!recording || !looking || culprit < 0 || expected || recv.f || of(recv).size() != 1) return; auto& o = objs[(size_t)culprit]; if (o.k != Tab || !o.n || o.mod < 0) return; string n(f->s), who; if (n.empty() || n.starts_with("__") || asked.count(f->aux) || set_somewhere.count(f->aux)) return; bool any = false; vector<int> line = mro(culprit); for (int x : line) { auto& t = objs[(size_t)x]; if (t.k != Tab || t.open || t.elem >= 0 || !t.n) return; if (int i = find(x, index_); i >= 0) for (int q : of(val(i))) if (objs[(size_t)q].k != Tab) return; for (auto [nm, sl] : t.has) { Val v = val(sl); any = any || func_only(v); if (v.f & Full) return; } }
        if (!any) return; Module& t = mods[(size_t)o.mod]; if (!t.tree->error.empty() || t.tree->odd) return; Val gives = given_by(o.mod); const auto& g = of(gives); if (std::find(g.begin(), g.end(), culprit) != g.end() && o.mod != cur_mod) who = t.src->rel; else if (Node* x = f->x; x && x->k == N::Name) who = string(x->s); else if (x && x->k == N::Attr) who = string(x->s); if (who.empty() || who == "self" || has(who, "ixin")) return;
        problem(M->src, f->line, who + " has no '" + n + "'", choice(culprit, n, who), "attr|" + who + "|" + n);
    }
    // What a RemoteEvent is called, in the script that fires it and in the one that waits for it.
    string remote_name(const Node* x, Val v) const { for (int o : of(v)) { if (objs[(size_t)o].k == Place) return spots[(size_t)objs[(size_t)o].a].name; if (objs[(size_t)o].k == Ext && outside_name(o).starts_with("instance.")) { string w(outside_name(o).substr(9)); if (!has(w, ".") && !has(w, "(")) return w; } } while (x && x->k == N::Cast) x = x->x; if (x && (x->k == N::Attr || x->k == N::Name)) return string(x->s); return ""; }
    void remotes(Node* f, Val recv, vector<Arg>& a) {
        if (!recording) return; string_view w = f->s; if (w == "FireServer" || w == "InvokeServer" || w == "FireClient" || w == "FireAllClients" || w == "InvokeClient" || w == "Fire" || w == "Invoke" || w == "FireAllClientsExcept") { if (string n = remote_name(f->x, recv); !n.empty()) channels[(w.ends_with("Server") ? "server " : has(w, "Client") ? "client " : "own ") + n].second.push_back(cur_item); return; }
        if ((w == "Connect" || w == "Once" || w == "ConnectParallel" || w == "connect") && f->x && f->x->k == N::Attr && f->x->x) { string_view e = f->x->s; if (e != "OnServerEvent" && e != "OnClientEvent" && e != "Event") return; bool rec = recording; recording = false; Val r = first(eval(f->x->x)); recording = rec; if (string n = remote_name(f->x->x, r); !n.empty()) channels[(e == "OnServerEvent" ? "server " : e == "OnClientEvent" ? "client " : "own ") + n].first.push_back(arg(a, 0)); }
    }
    std::set<string_view> own_names; string typings; bool typed = false;
    static bool word_in(const string& t, string_view w) { for (size_t i = t.find(w); i != t.npos; i = t.find(w, i + 1)) { auto ok = [](char c) { return isalnum((unsigned char)c) || c == '_' || c == '$'; }; if ((!i || !ok(t[i - 1])) && (i + w.size() >= t.size() || !ok(t[i + w.size()]))) return true; } return false; }
    // Names that come from somewhere else: declared in a .d.ts file, in the settings of ESLint or of the bundler.
    bool declared_elsewhere(string_view w) {
        if (!typed) { typed = true; std::error_code ec; size_t n = 0; for (fs::recursive_directory_iterator i(fs::path(root), ec), e; !ec && i != e && n < 40000; i.increment(ec), n++) { string f = i->path().filename().string(); if (i->is_directory(ec)) { if (f.starts_with(".") || f == "node_modules" || f == "dist" || f == "build" || f == "out" || i.depth() > 8) i.disable_recursion_pending(); continue; } if (f.ends_with(".d.ts") || f.starts_with(".eslintrc") || f.starts_with("eslint.config") || f.starts_with("vite.config") || f.starts_with("vitest.config") || f.starts_with("electron.vite") || f.starts_with("rollup.") || f.starts_with("babel.config") || f.starts_with(".babelrc") || f.starts_with("jest.config") || f.starts_with("next.config") || f.starts_with("metro.config") || f.starts_with("webpack.") || f == ".oxlintrc.json" || f == "biome.json") typings += read_file(i->path()) + "\n"; } }
        return word_in(typings, w);
    }
    void asked_about(const Node* n, std::unordered_set<string_view>& out) { if (!n) return; if (n->k == N::Op && n->s == "typeof" && n->n && n->v[0]->k == N::Name) out.insert(n->v[0]->s); if (n->k == N::Assign && !n->is(N::Decl)) for (auto* t : *n) if (t->k == N::Name) out.insert(t->s); asked_about(n->x, out); asked_about(n->y, out); asked_about(n->z, out); for (auto* c : *n) asked_about(c, out); }
    // Does something else write to a constant?
    void constants(Node* n, Module& m) {
        if (!n) return; auto check = [&](auto&& self, Node* t) -> void { if (!t) return; if (t->k == N::Name) { if (t->ref < 0) return; auto& s = slots[(size_t)t->ref]; if ((s.kind == 'k' || (s.kind == 'i' && !s.decl->is(N::TypeOnly))) && s.decl) problem(m.src, t->line, "'" + string(t->s) + "' is " + (s.kind == 'k' ? "a const" : "an import") + ", so it cannot get another value", "    it is declared in line " + std::to_string(s.decl->line) + "\n", "const|" + string(t->s)); return; } if (t->k == N::Assign) { self(self, t->n ? t->v[0] : nullptr); return; } if (t->k == N::Field || t->k == N::Spread) { self(self, t->x); return; } if (t->k == N::List || t->k == N::Dict) for (auto* c : *t) self(self, c); };
        if ((n->k == N::Assign && !n->is(N::Decl) && !n->is(N::Default) && !n->is(N::TypeOnly)) || (n->k == N::Each && !n->is(N::Decl))) for (auto* t : *n) check(check, t); if (n->k == N::Op && n->n == 1 && (n->s == "++" || n->s == "--")) check(check, n->v[0]); constants(n->x, m); constants(n->y, m); constants(n->z, m); for (auto* c : *n) constants(c, m);
    }
    static bool node_module(string_view w) { static const std::set<string_view> k = {"assert", "async_hooks", "buffer", "child_process", "cluster", "console", "constants", "crypto", "dgram", "diagnostics_channel", "dns", "domain", "events", "fs", "http", "http2", "https", "inspector", "module", "net", "os", "path", "perf_hooks", "process", "punycode", "querystring", "readline", "repl", "sqlite", "stream", "string_decoder", "sys", "test", "timers", "tls", "trace_events", "tty", "url", "util", "v8", "vm", "wasi", "worker_threads", "zlib", "electron", "vscode", "bun", "original-fs", "atom"}; return k.count(w); }
    // A package that no package.json asks for and that no node_modules has.
    std::map<string, bool> has_package;
    bool installed(const Module& m, const string& spec) {
        if (spec.empty() || spec.starts_with("@std/") || has(spec, ":") || has(spec, "!") || has(spec, "$") || has(spec, "*") || !(islower((unsigned char)spec[0]) || (spec[0] == '@' && spec.size() > 1 && islower((unsigned char)spec[1]) && has(spec, "/")))) return true; for (char c : spec) if (isupper((unsigned char)c) || c == ' ') return true;
        string name = spec.substr(0, spec.find('/', spec[0] == '@' ? spec.find('/') + 1 : 0)); if (node_module(name) || package_at.count(name)) return true; auto [i, fresh] = has_package.insert({m.dir + "|" + name, true}); if (!fresh) return i->second; std::error_code ec; fs::path at_ = fs::path(root) / m.dir; bool any = false, yes = false; if (at_.empty()) at_ = "."; at_ = fs::absolute(at_, ec).lexically_normal(); if (!at_.has_filename()) at_ = at_.parent_path();
        for (int d = 0; d < 20 && !yes; d++) { string t = read_file(at_ / "package.json"); if (!t.empty()) { any = true; yes = has(t, "\"" + name + "\"") || has(t, "\"@types/" + name + "\""); } yes = yes || fs::exists(at_ / "node_modules" / name, ec) || fs::exists(at_ / "node_modules" / "@types" / name, ec); if (fs::exists(at_ / ".pnp.cjs", ec) || fs::exists(at_ / "deno.json", ec) || fs::exists(at_ / "deno.jsonc", ec) || fs::exists(at_ / "import_map.json", ec)) yes = true; for (const char* in : {"", "src"}) yes = yes || fs::exists(at_ / in / name.substr(0, name.find('/')), ec); if (!at_.has_parent_path() || at_ == at_.parent_path()) break; at_ = at_.parent_path(); }
        if (!any) yes = true; if (!yes) yes = declared_elsewhere(name) || declared_elsewhere(name.substr(0, name.find('/'))); return has_package[m.dir + "|" + name] = yes;
    }
    void look_js(Module& m) {
        constants(m.tree->top, m); for (auto& t : twice) if (t.mod == m.index) problem(m.src, t.n->line, "'" + string(t.n->s) + "' is declared twice", "    the first one is in line " + std::to_string(t.first) + "\n", "twice|" + string(t.n->s));
        auto need = [&](Node* at_line, const string& spec) { if (installed(m, spec)) return; string name = spec.substr(0, spec.find('/', spec[0] == '@' ? spec.find('/') + 1 : 0)); std::error_code ec; string with = fs::exists(fs::path(root) / "pnpm-lock.yaml", ec) ? "pnpm add " : fs::exists(fs::path(root) / "yarn.lock", ec) ? "yarn add " : fs::exists(fs::path(root) / "bun.lock", ec) || fs::exists(fs::path(root) / "bun.lockb", ec) ? "bun add " : "npm install "; problem(m.src, at_line->line, "the package '" + name + "' is not installed", "    " + with + name + "\n", "package|" + name); };
        Node* last = nullptr; for (auto& l : js_links) if (l.mod == m.index && l.target == -1 && l.import != last && !l.import->is(N::TypeOnly)) { last = l.import; bool types = l.import->n > 0; for (auto* b : *l.import) types = types && b->is(N::TypeOnly); if (!types) need(l.import, string(l.import->s)); } for (auto& [n, t] : m.asks) need(n, t);
        std::set<string> told; for (auto& [n, t] : m.missing) { if (!told.insert(t + std::to_string(n->line)).second) continue; std::error_code ec; string p = fs::path((m.dir.empty() ? "" : m.dir + "/") + t.substr(0, t.find('?'))).lexically_normal().generic_string(); bool there = false; for (const char* e : {"", ".js", ".ts", ".tsx", ".jsx", ".json", ".node", ".mjs", ".cjs", ".d.ts", ".css", ".vue", ".svelte", "/index.js", "/index.ts", "/index.d.ts", "/package.json"}) if (fs::exists(root + p + e, ec) || (t.starts_with("./") && fs::exists(root + t.substr(2) + e, ec))) { there = true; break; } if (there || has(t, "generated") || has(t, "node_modules/") || has(t, "/dist/") || has(t, "/build/") || t.starts_with("./dist") || t.starts_with("../dist") || t.starts_with("./build") || has(t, "${")) continue; problem(m.src, n->line, "there is no file '" + t + "'", near_module(t.substr(t.rfind('/') == t.npos ? 0 : t.rfind('/') + 1), m), "module|" + t); }
        if (m.tree->odd) return; own_name("");
        bool closed = (m.esm || m.common) && !m.paged && !m.more, page = false; std::unordered_set<string_view> sure_of; bool walked = false; const string& text = *m.tree->text; string stated; for (size_t i = text.find("/*"); i != text.npos && i < text.size(); i = text.find("/*", i + 2)) { size_t a = i + 2; while (a < text.size() && isspace((unsigned char)text[a])) a++; if (text.compare(a, 6, "global") == 0) { size_t e = text.find("*/", a); stated += text.substr(a, (e == text.npos ? text.size() : e) - a) + " "; } } (void)page;
        for (auto& [n, scope] : m.free) {
            string_view w = n->s; if (w.size() < 2 || own_names.count(w) || w.starts_with("__") || ((w.starts_with("GPU") || w.starts_with("XR") || w.starts_with("WebGL")) && w.size() > 3 && isupper((unsigned char)w[2])) || (w.starts_with("on") && w.size() > 3 && std::all_of(w.begin(), w.end(), [](unsigned char c) { return islower(c); })) || std::all_of(w.begin(), w.end(), [](unsigned char c) { return isupper(c) || isdigit(c) || c == '_'; })) continue;
            if (page_names.count(id(w)) || window_names.count(id(w)) || word_in(stated, w) || std::find(m.tree->known.begin(), m.tree->known.end(), w) != m.tree->known.end() || (w[0] == '$' && (m.src->rel.ends_with(".vue") || m.src->rel.ends_with(".svelte")))) continue; if (!walked) { walked = true; asked_about(m.tree->top, sure_of); } if (sure_of.count(w) || (m.src->rel.ends_with(".vue") && text.find(w, std::min(text.size(), text.find(w) + 1)) != text.npos)) continue; string help = near_name(n, scope, m); if (!closed && !(m.esm && !m.paged && has(help, "it is in")) && (!has(help, "nearest") || has(help, " is " + string(w) + "s ") || (w.back() == 's' && has(help, " is " + string(w.substr(0, w.size() - 1)) + " ")) || has(lower(help), " is " + lower(string(w)) + " "))) continue; if (declared_elsewhere(w)) continue; problem(m.src, n->line, "'" + string(w) + "' is not defined", help, "name|" + string(w));
        }
    }
    // ---------------------------------------------------------------- JavaScript and TypeScript: where a file name leads
    std::unordered_map<string, vector<string>> package_at; struct Paths { string dir, base; vector<std::pair<string, vector<string>>> to; }; vector<Paths> shortcuts;
    void packages() {
        std::set<string> d; for (auto& m : mods) if (m.tree->lang == Lang::Script) for (string x = m.dir;; x = up_from(x)) { if (!d.insert(x).second || x.empty()) break; }
        for (auto& x : d) { string at_ = root + (x.empty() ? "" : x + "/"); if (string t = read_file(at_ + "package.json"); !t.empty()) { Json j = Json::parse(t); if (string n = j["name"].text; !n.empty()) package_at[n].push_back(x); } for (const char* f : {"tsconfig.json", "jsconfig.json", "tsconfig.app.json"}) if (string t = read_file(at_ + f); !t.empty()) { Json j = Json::parse(without_comments(t)); const Json& c = j["compilerOptions"]; Paths p{x, c["baseUrl"].text, {}}; for (auto& [k, v] : c["paths"].fields) { vector<string> to; for (auto& i : v.items) to.push_back(i.text); p.to.push_back({k, to}); } if (!p.to.empty() || !p.base.empty()) shortcuts.push_back(p); } }
    }
    int script_at(string p) const {
        while (!p.empty() && p[0] == '/') p = p.substr(1); p = fs::path(p).lexically_normal().generic_string(); while (p.starts_with("./")) p = p.substr(2); while (!p.empty() && p.back() == '/') p.pop_back(); if (p == ".") p.clear(); auto at_ = [&](const string& x) { auto i = by_path.find(x); return i == by_path.end() ? -1 : i->second; }; if (int m = at_(p); m >= 0) return m; static const char* ends[] = {".ts", ".tsx", ".js", ".jsx", ".mjs", ".cjs", ".mts", ".cts", ".vue", ".svelte"};
        if (!p.empty()) for (auto* e : ends) if (int m = at_(p + e); m >= 0) return m; for (auto& [from, to] : std::initializer_list<std::pair<const char*, const char*>>{{".js", ".ts"}, {".js", ".tsx"}, {".jsx", ".tsx"}, {".mjs", ".mts"}, {".cjs", ".cts"}}) if (p.ends_with(from)) if (int m = at_(p.substr(0, p.size() - strlen(from)) + to); m >= 0) return m; for (auto* e : ends) if (int m = at_((p.empty() ? "" : p + "/") + "index" + e); m >= 0) return m; return -1;
    }
    // An import as the file m writes it: the number of a file here, -1 for a library, -2 for one that should be here and is not.
    int script_module(const Module& m, string spec) const {
        if (size_t q = spec.find('?'); q != spec.npos && q) spec.resize(q); if (spec.empty()) return -1; if (spec[0] == '.') { string p = (m.dir.empty() ? "" : m.dir + "/") + spec; int x = script_at(p); return x >= 0 ? x : -2; } if (spec[0] == '/') { for (string d = m.dir;; d = up_from(d)) { for (const char* in : {"", "public/", "src/"}) if (int x = script_at((d.empty() ? "" : d + "/") + in + spec.substr(1)); x >= 0) return x; if (d.empty()) break; } return -1; }
        const Paths* best = nullptr; for (auto& p : shortcuts) if (p.dir.empty() || m.dir == p.dir || m.dir.starts_with(p.dir + "/")) if (!best || p.dir.size() >= best->dir.size()) best = &p;
        if (best) { string base = best->dir + (best->dir.empty() ? "" : "/") + best->base; for (auto& [k, to] : best->to) { size_t star = k.find('*'); string rest; if (star == k.npos ? k != spec : !spec.starts_with(k.substr(0, star)) || !spec.ends_with(k.substr(star + 1)) || spec.size() + 1 < k.size()) continue; if (star != k.npos) rest = spec.substr(star, spec.size() - (k.size() - 1)); for (string t : to) { if (size_t q = t.find('*'); q != t.npos) t.replace(q, 1, rest); if (int x = script_at(base + "/" + t); x >= 0) return x; } } if (!best->base.empty()) if (int x = script_at(base + "/" + spec); x >= 0) return x; }
        string name = spec.substr(0, spec.find('/', spec[0] == '@' ? spec.find('/') + 1 : 0)), rest = spec.size() > name.size() ? spec.substr(name.size() + 1) : ""; if (spec[0] == '@' && spec.find('/') == spec.npos) name = spec;
        if (auto i = package_at.find(name); i != package_at.end()) { string d = i->second[0]; if (i->second.size() > 1) for (auto& x : i->second) if (!(x.empty() ? m.dir.empty() : m.dir == x || m.dir.starts_with(x + "/"))) d = x; if (i->second.size() > 1 && !d.empty() && (m.dir == d || m.dir.starts_with(d + "/"))) for (auto& x : i->second) if (x.size() < d.size()) d = x; if (!d.empty()) d += "/"; if (rest.empty()) { Json j = Json::parse(read_file(root + d + "package.json")); for (const char* k : {"source", "module", "main", "types"}) if (string f = j[k].text; !f.empty()) { if (int x = script_at(d + f); x >= 0) return x; } for (const char* f : {"src/index", "index", "src/main", "lib/index", "src"}) if (int x = script_at(d + f); x >= 0) return x; } else for (const char* f : {"", "src/", "lib/"}) if (int x = script_at(d + f + rest); x >= 0) return x; return -1; }
        for (auto& [from, to] : std::initializer_list<std::pair<const char*, const char*>>{{"@/", "src/"}, {"~/", "src/"}, {"~/", "app/"}, {"@/", ""}, {"~/", ""}, {"$lib/", "src/lib/"}, {"src/", "src/"}}) if (spec.starts_with(from)) for (string d = m.dir;; d = up_from(d)) { if (int x = script_at((d.empty() ? "" : d + "/") + to + spec.substr(strlen(from))); x >= 0) return x; if (d.empty()) break; } return -1;
    }

    // ---------------------------------------------------------------- JavaScript: which variable a name means
    int exports(Module& m) { if (m.out < 0) { m.out = object(Tab, m.index, nullptr); } return m.out; }
    void bind_js(Module& m) { m.esm = m.tree->module_ && !m.src->rel.ends_with(".cjs"); exports(m); m.cjs = loose_slot(m.obj, 0, 'm'); hoist(m.tree->top, m.obj, true); resolve_js(m.tree->top, m.obj); }
    struct Twice { int mod; Node* n; int first; }; vector<Twice> twice;
    void pattern_names(Node* t, int scope, char kind) {
        if (!t) return; if (t->k == N::Name) { int old = find(scope, id(t->s)); if (old >= 0 && slots[(size_t)old].decl && slots[(size_t)old].decl->k == N::Func && !slots[(size_t)old].decl->is(N::Decl)) { hide(scope, id(t->s), loose_slot(scope, id(t->s), kind, t)); return; } if ((kind == 'k' || kind == 'l') && old >= 0) { auto& s = slots[(size_t)old]; if (s.decl && s.decl != t && (s.kind == 'k' || s.kind == 'l' || s.kind == 'v' || s.kind == 'c' || s.kind == 'f' || (s.kind == 'i' && !s.decl->is(N::TypeOnly) && !M->src->rel.ends_with("ts") && !M->src->rel.ends_with("tsx"))) && !M->src->rel.ends_with(".vue") && !M->src->rel.ends_with(".svelte")) twice.push_back({cur_mod, t, s.decl->line}); } int s = slot(scope, id(t->s), kind, t); if (old >= 0 && kind != 'v' && slots[(size_t)s].kind == 'v') slots[(size_t)s].kind = kind; return; } if (t->k == N::Assign) { if (t->n) pattern_names(t->v[0], scope, kind); return; } if (t->k == N::Field || t->k == N::Spread) { pattern_names(t->x, scope, kind); return; } if (t->k == N::List || t->k == N::Dict) for (auto* c : *t) pattern_names(c, scope, kind); }
    // var and functions belong to the whole function, let, const and class to their block.
    void hoist(Node* n, int scope, bool outer) {
        if (!n) return; switch (n->k) {
            case N::Func: if (n->is(N::Decl) && !n->s.empty()) slot(scope, id(n->s), 'f', n); return; case N::Class: if (n->is(N::Decl) && !n->s.empty()) { if (!n->is(N::Iface)) slot(scope, id(n->s), 'c', n); slot(scope, id_of("type " + string(n->s)), 'c', n); } return;
            case N::Assign: if (n->is(N::Decl)) { if (n->is(N::TypeOnly)) { for (auto* t : *n) type_of[slot(scope, id_of("type " + string(t->s)), 'v', t)] = n->x; return; } for (auto* t : *n) pattern_names(t, scope, n->is(N::Const) ? 'k' : n->is(N::Var) || n->is(N::Star) ? 'v' : 'l'); } return;
            case N::Import: for (auto* b : *n) if (!b->s.empty()) slot(scope, id(b->s), 'i', b); return; case N::Export: hoist(n->x, scope, outer); return; case N::Seq: if (n == M->tree->top || !n->is(N::Scope)) for (auto* c : *n) hoist(c, scope, outer); if (n->is(N::Scope)) vars(n, scope); return;
            case N::Each: case N::With: if (n->is(N::Decl)) for (auto* t : *n) pattern_names(t, scope, 'v'); return; default: return;
        }
    }
    void vars(Node* n, int scope) { if (!n || n->k == N::Func || n->k == N::Class) { if (n && n->k == N::Func && n->is(N::Decl) && !n->s.empty() && find(scope, id(n->s)) < 0) slot(scope, id(n->s), 'f', n); return; } if ((n->k == N::Assign || n->k == N::Each) && n->is(N::Var)) for (auto* t : *n) pattern_names(t, scope, 'v'); if (n->k == N::Seq || n->k == N::Export) { vars(n->x, scope); for (auto* c : *n) vars(c, scope); } }
    void type_names(Node* n, int scope) {
        if (!n) return; n->ref = -1; if (n->k == N::Name) { n->ref = lookup(scope, id_of("type " + string(n->s)), false); if (n->ref < 0) n->ref = lookup(scope, id(n->s), false); return; } if (n->k == N::Attr) n->aux = id(n->s); if (n->k == N::Cast && n->is(N::TypeOnly)) { resolve_js(n->x, scope); return; } type_names(n->x, scope); type_names(n->y, scope); if (n->k != N::Func) type_names(n->z, scope); for (auto* c : *n) type_names(c->k == N::Param ? c->y : c, scope);
    }
    void resolve_js(Node* n, int scope) {
        if (!n) return; n->f &= ~(unsigned)N::Fixed; if (n->k != N::Func && n->k != N::Class) n->ref = -1;
        switch (n->k) {
            case N::Name: if (n->is(N::TypeOnly)) { type_names(n, scope); return; } n->ref = lookup(scope, id(n->s), false); if (n->ref < 0) M->free.push_back({n, scope}); return;
            case N::Attr: n->aux = id(n->s); resolve_js(n->x, scope); return;
            case N::Func: { if (n->is(N::TypeOnly)) { n->ref = -1; return; } js_function(n, scope, -1); return; }
            case N::Class: {
                if (n->is(N::Enum)) { int t = object(Tab, cur_mod, n, scope); n->ref = t; for (auto* f : *n) resolve_js(f->x, t); return; } int c = object(Cls, cur_mod, n, scope); n->ref = c; int in = object(Frame, cur_mod, n, scope); if (!n->s.empty()) { objs[(size_t)c].b = n->is(N::Iface) ? -1 : lookup(scope, id(n->s), false); int own_ = loose_slot(in, id(n->s), 'c', n); slots[(size_t)own_].v = one(c); same(in, id(n->s), own_); int ty = loose_slot(in, id_of("type " + string(n->s)), 'c', n); slots[(size_t)ty].v = one(c); same(in, id_of("type " + string(n->s)), ty); if (int t = lookup(scope, id_of("type " + string(n->s)), false); t >= 0 && n->is(N::Decl)) slots[(size_t)t].v = both(slots[(size_t)t].v, one(c)); }
                if (n->z) resolve_js(n->z, scope); if (n->x) for (auto* b : *n->x) { if (b->is(N::Iface) || n->is(N::Iface)) type_names(b, scope); else resolve_js(b, scope); } int mine = object(Frame, cur_mod, n, in), fixed = object(Frame, cur_mod, n, in); int th = loose_slot(mine, id("this"), 's'); slots[(size_t)th].v = one(inst(c)); same(mine, id("this"), th); int ts = loose_slot(fixed, id("this"), 's'); slots[(size_t)ts].v = one(c); same(fixed, id("this"), ts);
                for (auto* m : *n) { if (m->k == N::Func) { if (m->is(N::NoBody)) { js_function(m, in, c); continue; } int o = js_function(m, in, c); auto& f = fns[(size_t)objs[(size_t)o].a]; f.still = m->is(N::Static); f.getter = m->is(N::Getter); f.setter = m->is(N::Setter); if (f.self >= 0) { slots[(size_t)f.self].kind = 's'; slots[(size_t)f.self].v = one(f.still ? c : inst(c)); } } else if (m->k == N::Field) { m->ref = -1; resolve_js(m->x, m->is(N::Static) ? fixed : mine); resolve_js(m->z, in); type_names(m->y, in); } else resolve_js(m, m->k == N::Seq ? fixed : in); } return;
            }
            case N::List: case N::Dict: { if (n->is(N::TypeOnly)) { type_names(n, scope); return; } int o = object(n->k == N::List ? Lst : Tab, cur_mod, n); n->ref = o; objs[(size_t)o].tuple = n->is(N::Tuple); for (auto* c : *n) resolve_js(c, scope); return; }
            case N::Field: resolve_js(n->x, scope); resolve_js(n->y, scope); return;
            case N::Import: if (!n->n) alone.push_back({cur_mod, n}); for (auto* b : *n) { b->ref = lookup(scope, id(b->s), false); js_links.push_back({cur_mod, n, b, b->ref, false}); } return;
            case N::Export: if (!n->s.empty()) js_links.push_back({cur_mod, n, nullptr, -1, true}); else for (auto* b : *n) b->ref = lookup(scope, id(b->t), false); resolve_js(n->x, scope); return;
            case N::Assign: { if (n->is(N::TypeOnly)) { type_names(n->x, scope); return; } type_names(n->y, scope); if (n->is(N::Star) && n->x && n->x->k == N::Func) { int t = object(Tab, cur_mod, n, scope); n->ref = t; n->x->ref = -1; hoist_space(n->x->x, t); for (auto* c : *n->x->x) resolve_js(c, t); for (auto* x : *n) resolve_js(x, scope); return; } for (auto* t : *n) resolve_js(t, scope); resolve_js(n->x, scope); return; }
            case N::Seq: if (n->is(N::Scope) && n != M->tree->top) { int in = object(Frame, cur_mod, n, scope); for (auto* c : *n) hoist_block(c, in); for (auto* c : *n) resolve_js(c, in); return; } break;
            case N::Cast: type_names(n->y, scope); resolve_js(n->x, scope); return; case N::Return: if (n->is(N::Yield) && cur >= 0) fns[(size_t)cur].gen = true; break; default: break;
        }
        resolve_js(n->x, scope); resolve_js(n->y, scope); resolve_js(n->z, scope); for (auto* c : *n) resolve_js(c, scope);
    }
    void hoist_block(Node* c, int in) { if (c->k == N::Assign && c->is(N::Var)) return; hoist(c, in, false); } void hoist_space(Node* body, int t) { for (auto* c : *body) hoist(c, t, false); }
    int js_function(Node* n, int scope, int cls) {
        bool named = n->is(N::Decl) && !n->s.empty(); int o = object(Fun, cur_mod, n, scope), frame = object(Frame, cur_mod, n, scope); n->ref = o; int k = (int)fns.size(), item = n->aux >= 0 && (size_t)n->aux < item_index[cur_mod].size() ? item_index[cur_mod][(size_t)n->aux] : -1; Func f{n, cur_mod, frame, o, loose_slot(frame, 0, 'm'), loose_slot(frame, 0, 'm'), -1, item, cls, cur, {}}; f.lambda = n->is(N::Arrow); objs[(size_t)o].a = k;
        if (!f.lambda) { f.self = loose_slot(frame, id("this"), 'v'); same(frame, id("this"), f.self); } if (named) f.named = lookup(scope, id(n->s), false); else if (!n->s.empty() && cls < 0 && !f.lambda && !n->is(N::Member)) { int s = loose_slot(frame, id(n->s), 'v', n); slots[(size_t)s].v = one(o); same(frame, id(n->s), s); } fns.push_back(f); vector<int> params; if (n->z) resolve_js(n->z, scope);
        for (auto* p : *n) { type_names(p->y, scope); int s; if (p->x && p->s.empty()) { s = loose_slot(frame, 0, 'p', p); pattern_names(p->x, frame, 'p'); } else s = slot(frame, id(p->s), 'p', p); params.push_back(s); if (p->is(N::Rest)) { int l = object(Lst, cur_mod, p); slots[(size_t)s].v = one(l); slots[(size_t)s].kind = 'v'; } } fns[(size_t)k].params = params; int was = cur; cur = k; for (auto* p : *n) { resolve_js(p->z, frame); if (p->x && p->s.empty()) resolve_js(p->x, frame); }
        if (n->x) { if (n->x->k == N::Seq && n->x->is(N::Scope)) { n->x->ref = -1; vars(n->x, frame); for (auto* c : *n->x) hoist_block(c, frame); for (auto* c : *n->x) resolve_js(c, frame); } else resolve_js(n->x, frame); } cur = was; type_names(n->y, scope); return o;
    }
    struct JsLink { int mod; Node* import; Node* bind; int slot; bool out; int target = -1; }; vector<JsLink> js_links; vector<std::pair<int, Node*>> alone;      // alone: import 'file', for what it does
    // <script src="..."> in the pages. All scripts of a page see what the others define at their top.
    void pages() {
        for (auto& m : mods) if (string e = lower(fs::path(m.src->rel).extension().string()); e == ".html" || e == ".htm") {
            const string& t = m.src->text; vector<int> in; bool more = false;
            for (size_t i = t.find("<script"); i != t.npos; i = t.find("<script", i + 7)) { size_t e2 = t.find('>', i), a = t.find("src=", i); if (e2 == t.npos || a == t.npos || a > e2 || a + 5 >= t.size()) continue; char q = t[a + 4]; size_t z = t.find(q, a + 5); if ((q != '"' && q != '\'') || z == t.npos || z > e2) continue; string f = t.substr(a + 5, z - a - 5); f = f.substr(0, f.find_first_of("?#")); if (f.empty() || has(f, "//") || has(f, "{")) { more = true; continue; } f = fs::path(f[0] == '/' ? f.substr(1) : (m.dir.empty() ? "" : m.dir + "/") + f).lexically_normal().generic_string(); if (auto x = by_path.find(f); x != by_path.end()) in.push_back(x->second); else more = true; }
            for (int k : in) { mods[(size_t)k].paged = true; mods[(size_t)k].more = mods[(size_t)k].more || more; }
        }
    }
    void loose_js() {
        for (auto& l : js_links) { Module& m = mods[(size_t)l.mod]; l.target = script_module(m, string(l.import->s)); if (l.target == -2 && !l.import->is(N::TypeOnly)) m.missing.push_back({l.import, string(l.import->s)}); }
        for (auto& [k, n] : alone) { Module& m = mods[(size_t)k]; string f(n->s); string e = lower(fs::path(f).extension().string()); int t = script_module(m, f); if (t == -2) m.missing.push_back({n, f}); if (t < 0 && !is_one(e, {".css", ".scss", ".sass", ".less", ".styl", ".svg", ".png"}) && !is_one(f, {"dotenv/config", "reflect-metadata", "source-map-support/register", "server-only", "client-only", "tslib", "core-js", "core-js/stable", "regenerator-runtime/runtime"})) m.more = true; } pages();
        for (auto& m : mods) if (m.tree->lang == Lang::Script) for (auto& [n, scope] : m.free) { if (n->s == "module" || n->s == "exports") m.common = true; }
        // What a file without imports defines at its top belongs to all files of the page.
        for (auto& m : mods) if (m.tree->lang == Lang::Script && !m.esm && (!m.common || m.paged)) for (auto [n, s] : objs[(size_t)m.obj].has) page_names[n].push_back(s);
    }
    std::unordered_map<int, vector<int>> page_names; // What window.x and global.x hold: for everybody, or only for the tests when one of them set it. A name of the language that a file replaces counts in that file.
    std::map<std::pair<int, int>, int> window_; std::unordered_set<int> window_names;
    int on_window(int name) { int who = in_a_test() ? -1 : 0; if (own_name(names[(size_t)name])) who = cur_mod + 1; auto [i, fresh] = window_.insert({{who, name}, -1}); if (fresh) { int s = loose_slot(0, name, 'm'); window_[{who, name}] = s; window_names.insert(name); return s; } return i->second; }
    bool in_a_test() const { return M->item >= 0 && fns_in[(size_t)M->item].test; }
    Val window(int name) { Val v; if (!window_names.count(name)) return v; for (int who : {0, -1, cur_mod + 1}) if (who >= 0 || in_a_test()) if (auto i = window_.find({who, name}); i != window_.end()) v = both(v, val(i->second)); return v; }
    bool own_name(string_view w) { if (own_names.empty()) { string_view all = kScriptNames; for (size_t i = 0; i < all.size();) { size_t e = std::min(all.find(' ', i), all.size()); own_names.insert(all.substr(i, e - i)); i = e + 1; } } return own_names.count(w) > 0; }
    Val js_free(Node* n) {
        string_view w = n->s; if (w == "exports" && M->out >= 0) return one(M->out); if (w == "module") return one(ext("module")); if (w == "this") return M->common ? one(M->out) : one(ext("window")); Val v; if (auto i = page_names.find(id(w)); i != page_names.end()) for (int s : i->second) if (objs[(size_t)slots[(size_t)s].owner].a != cur_mod) v = both(v, val(s)); if (Val g = window(id(w)); g.set) v = both(v, g); if (v.set) return v; return one(ext(string(w)));
    }

    // ---------------------------------------------------------------- JavaScript: what things are
    int proto(int fun) { if (objs[(size_t)fun].k != Fun) return fun; if (objs[(size_t)fun].b < 0) { int t = object(Tab, objs[(size_t)fun].mod, objs[(size_t)fun].n); objs[(size_t)fun].b = t; objs[(size_t)t].b = fun; } return objs[(size_t)fun].b; }       // F.prototype
    int made_by(int fun) { int i = inst(proto(fun)); int k = objs[(size_t)fun].a; if (fns[(size_t)k].self >= 0) join(fns[(size_t)k].self, one(i)); return i; }
    Val plain(Val v) { bool special = false; for (int o : of(v)) if (int k = func_of(o); k >= 0 && (fns[(size_t)k].setter || fns[(size_t)k].getter)) special = true; if (!special) return v; Val out{0, v.f}; for (int q : vector<int>(of(v))) { int k = func_of(q); if (k >= 0 && objs[(size_t)q].k == Fun && fns[(size_t)k].setter) continue; if (k >= 0 && objs[(size_t)q].k == Fun && fns[(size_t)k].getter) { touch(k); out = both(out, result(k)); } else out = both(out, one(q)); } return out; }
    Val of_js_instance(int o, int name, bool& none) { int c = objs[(size_t)o].a; Val v; bool got = false, open = false; if (int s = find(o, name); s >= 0) { v = val(s); got = true; } for (int x : vector<int>(mro(c))) { if (int s = find(x, name); s >= 0) { v = both(v, plain(val(s))); got = true; break; } open = open || objs[(size_t)x].open; } for (int d : vector<int>(subs(c))) if (int s = find(d, name); s >= 0) { v = both(v, plain(val(s))); got = true; } if (got) return v; if (names[(size_t)name] == "constructor" && objs[(size_t)c].b >= 0) return one(objs[(size_t)c].b); if (open || objs[(size_t)o].elem >= 0) return ext_any(); none = true; return {}; }
    Val of_namespace(int o, int name, bool& none) { int f = objs[(size_t)o].a; if (f < 0) return ext_any(); Val v = exported(f, name); if (found_) return v; if (v.f) return v; none = true; return {}; }
    Val module_value(int m) { Val v = val(mods[(size_t)m].cjs); int out = mods[(size_t)m].out; if (!v.set || !objs[(size_t)out].has.empty()) v = both(v, one(out)); return v; }        // what require() gives
    Val exported(int m, int name, int deep = 0) {
        Module& x = mods[(size_t)m]; Val v; bool got = false; if (int s = find(x.out, name); s >= 0) { v = val(s); got = true; } if (!got && deep < 8) for (int t : x.stars) { if (t < 0) { v.f |= Any; continue; } Val w = exported(t, name, deep + 1); v = both(v, w); got = got || found_; }
        if (!got && !x.esm) { Val all = module_value(m); if (names[(size_t)name] == "default") { v = both(v, all); got = true; } else for (int o : vector<int>(of(all))) { if (o == x.out) continue; bool none = false; Val w = member(o, name, none); if (!none) { v = both(v, w); got = true; } } if (!got && !x.common) v.f |= Any; } if (!got && (x.src->rel.ends_with(".vue") || x.src->rel.ends_with(".svelte"))) { v.f |= Any; got = names[(size_t)name] == "default"; } found_ = got; return v;
    }
    Val export_js(Node* n) {
        Module& m = *M; int out = m.out; if (space >= 0) { eval(n->x); return {}; } if (!n->s.empty()) { if (n->x) eval(n->x); return {}; } if (n->is(N::Default)) { Val v = eval(n->x); if (n->x && n->x->k == N::Func && n->x->ref >= 0) v = one(n->x->ref); if (n->is(N::Star)) join(m.cjs, v); else join(slot(out, id("default"), 'm', n), v); return {}; }
        for (auto* b : *n) if (b->ref >= 0) { int s = slot(out, id(b->s), 'm', b); Val v = val(b->ref); join(s, v); } else if (!b->is(N::TypeOnly)) slot(out, id(b->s), 'm', b); if (!n->x) return {}; eval(n->x); std::function<void(Node*)> give = [&](Node* t) { if (!t) return; if (t->k == N::Name) { if (t->ref >= 0) { int s = slot(out, id(t->s), 'm', t); join(s, val(t->ref)); } return; } if (t->k == N::Assign) { if (t->n) give(t->v[0]); return; } if (t->k == N::Field || t->k == N::Spread) { give(t->x); return; } for (auto* c : *t) give(c); };
        if (n->x->k == N::Assign) { for (auto* t : *n->x) { if (n->x->is(N::TypeOnly)) slot(out, id_of("type " + string(t->s)), 'm', t); else give(t); } } else if ((n->x->k == N::Func || n->x->k == N::Class) && !n->x->s.empty()) { int s = slot(out, id(n->x->s), 'm', n->x); if (n->x->ref >= 0) join(s, one(n->x->ref)); if (n->x->k == N::Class) join(slot(out, id_of("type " + string(n->x->s)), 'm', n->x), one(n->x->ref)); } return {};
    }
    void set_js(Val r, int name, Val v) {
        string_view w = names[(size_t)name]; for (int o : vector<int>(of(r))) {
            auto k = objs[(size_t)o].k; if (k == Ext) { string_view e = outside_name(o); if (e == "module" && w == "exports") join(M->cjs, v); else if (e == "window" || e == "globalThis" || e == "self" || e == "global" || e == "root") join(on_window(name), v); else set_somewhere.insert(name); continue; }
            if (k == Fun && w == "prototype") { int p = proto(o); for (int q : vector<int>(of(v))) { if (objs[(size_t)q].k == Tab) { base(p, q); int i = made_by(o); for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) for (int z : of(val(sl))) if (int f = func_of(z); f >= 0 && fns[(size_t)f].self >= 0) join(fns[(size_t)f].self, one(i)); } else if (objs[(size_t)q].k == Inst && objs[(size_t)objs[(size_t)q].a].k == Tab) base(p, objs[(size_t)q].a); else if (objs[(size_t)q].k == Ext) objs[(size_t)p].open = true; } continue; }
            if (k == Inst && objs[(size_t)objs[(size_t)o].a].k == Cls) { for (int x : vector<int>(mro(objs[(size_t)o].a))) if (int s = find(x, name); s >= 0) { for (int q : vector<int>(of(val(s)))) if (int f = func_of(q); f >= 0 && fns[(size_t)f].setter) { touch(f); if (!fns[(size_t)f].params.empty()) join(fns[(size_t)f].params[0], v); } break; } }
            if (k == Inst || k == Cls || k == Tab || k == Fun || k == Lst) { join(slot(o, name, 'm'), v); for (int q : vector<int>(of(v))) if (int f = func_of(q); f >= 0 && objs[(size_t)q].k == Fun && fns[(size_t)f].self >= 0 && fns[(size_t)f].cls < 0) { int to = k == Tab && objs[(size_t)o].b >= 0 && objs[(size_t)objs[(size_t)o].b].k == Fun ? made_by(objs[(size_t)o].b) : o; join(fns[(size_t)f].self, one(to)); } } else if (k == Way) { Val u; u = one(objs[(size_t)o].a); set_js(u, name, v); }
        }
        if (!r.set) set_somewhere.insert(name);
    }
    Val class_js(Node* n, int c) {
        for (auto* m : *n) {
            if (m->k == N::Func) { Val v = one(m->ref); int k = func_of(m->ref); for (size_t i = 0; i < m->n && i < fns[(size_t)k].params.size(); i++) if (m->v[i]->z) join(fns[(size_t)k].params[i], eval(m->v[i]->z)); if (m->z) for (auto* d : *m->z) { Val f = eval(d); int was = cur_item; cur_item = item_of(k); used(f); cur_item = was; } if (!m->s.empty()) join(slot(c, id(m->s), 'm', m), v); continue; }
            if (m->k == N::Field) { Val v = n->is(N::Iface) && m->x && m->x->is(N::TypeOnly) ? type_val(m->x) : eval(m->x); eval(m->z); if (m->y) v = both(v, type_val(m->y)); if (!m->s.empty()) join(slot(m->is(N::Static) ? c : inst(c), id(m->s), 'm', m), v); else objs[(size_t)c].open = true; continue; } eval(m);
        }
        Val v = one(c); if (objs[(size_t)c].b >= 0) join(objs[(size_t)c].b, v); return v;
    }
    Val enum_js(Node* n, int t) { for (auto* f : *n) { Val v = eval(f->x); if (!f->s.empty()) join(slot(t, id(f->s), 'm', f), v.set ? v : number_); } if (!n->s.empty()) { int s = find(M->obj, id(n->s)); if (s >= 0) join(s, one(t)); } return one(t); }
    Val of_function(int o, int name) {
        string_view w = names[(size_t)name]; if (objs[(size_t)o].k == Bnd) return member(objs[(size_t)o].a, name, nothing_); if (w == "prototype") return one(proto(o)); if (w == "call" || w == "apply" || w == "bind") return one(o); if (int s = find(o, name); s >= 0) return val(s); if (w == "name" || w == "length" || w == "toString") return text_; if (objs[(size_t)o].elem >= 0) { Val v = val(objs[(size_t)o].elem); v.f |= Any; any_name = true; return v; } return ext_any();
    }
    // Something was stored under names that nobody can read here, such as app[method]. One or a few of them are what is meant, one of many is a guess.
    bool any_name = false; void used_or_perhaps(Val recv, Val v) { size_t n = 0; if (recording && any_name) for (int o : of(v)) n += with_body(o); any_name = false; if (n > 3 || crowd(recv)) perhaps(v); else used(v); }
    bool nothing_ = false; int called_ = id("()"), symbol_ = id("Symbol.iterator");
    Val member_of(int o, int name) { int c = objs[(size_t)o].k == Inst ? objs[(size_t)o].a : o; Val v; for (int x : vector<int>(mro(c))) { if (int s = find(x, name); s >= 0) v = both(v, val(s)); if (int i = objs[(size_t)x].a; i >= 0 && objs[(size_t)x].k == Cls) if (int s = find(i, name); s >= 0) v = both(v, val(s)); if (v.set) break; } return v; }
    // What a declared type says about a function that is handed over: with what it is going to be called.
    std::unordered_set<uint64_t> shaped_seen;
    void shaped(Val t, Val v, int deep = 0) {
        if (!t.set || !v.set || deep > 2 || !shaped_seen.insert(key(t.set, v.set)).second) return; bool any = false; for (int o : of(v)) { auto k = objs[(size_t)o].k; any = any || k == Fun || k == Way || k == Tab || k == Lst; } if (!any) return;
        for (int q : vector<int>(of(t))) {
            auto k = objs[(size_t)q].k; if (k == Fun && fns[(size_t)objs[(size_t)q].a].n->is(N::NoBody)) { Node* w = fns[(size_t)objs[(size_t)q].a].n; for (int o : vector<int>(of(v))) { int f = func_of(o); if (f < 0 || fns[(size_t)f].n->is(N::NoBody)) continue; Node* n = fns[(size_t)f].n; for (size_t z = 0; z < w->n && z < n->n && z < fns[(size_t)f].params.size(); z++) { Node* p = w->v[z]; if (p->y && !p->is(N::Rest) && !n->v[z]->y && !n->v[z]->is(N::Rest)) { int s = fns[(size_t)f].params[z]; Val x = type_val(p->y); if (x.set && slots[(size_t)s].kind == 'p') slots[(size_t)s].kind = 't'; join(s, x); } } } }
            else if (k == Inst && objs[(size_t)objs[(size_t)q].a].k == Cls && objs[(size_t)objs[(size_t)q].a].n && objs[(size_t)objs[(size_t)q].a].n->is(N::Iface)) { if (Val c = member_of(q, called_); c.set) shaped(c, v, deep + 1); for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Tab) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)o].has)) if (Val m = member_of(q, nm); m.set) shaped(m, val(sl), deep + 1); }
            else if (k == Tab) { for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Tab && o != q) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)o].has)) if (int s = find(q, nm); s >= 0) shaped(val(s), val(sl), deep + 1); }
            else if (k == Lst) { Val e; for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Lst) e = both(e, all_of(o)); shaped(all_of(q), e, deep + 1); }
        }
    }
    Val attr_js(Node* n) {
        if (n->x && n->x->k == N::Name && n->x->ref < 0) { string_view w = n->x->s; if (w == "module" && n->s == "exports") return module_value(cur_mod); if (w == "super") { Val v = of_super(n->aux); used(v); return v; } if (w == "window" || w == "globalThis" || w == "self" || w == "global") { Val v = window(n->aux); if (auto i = page_names.find(n->aux); i != page_names.end()) for (int s : i->second) v = both(v, val(s)); if (v.set) { used(v); return v; } } }
        Val r = eval(n->x); any_name = false; Val v = get(r, n->aux); used_or_perhaps(r, v); if (!v.set) guess(r, n, -1); return v;
    }

    // ---------------------------------------------------------------- JavaScript: calls
    std::map<string, std::pair<vector<Val>, vector<int>>> channels;      // a message between two parts of a program: who takes it, and who sends it
    Val props(Node* n) { int o = at_call(n, Tab); objs[(size_t)o].open = false; for (auto* c : *n) { if (c->k == N::Field) { Val v = c->x ? eval(c->x) : bool_; join(slot(o, id(c->s), 'm', c), v); } else if (c->k == N::Spread) { Val v = eval(c->x); for (int q : vector<int>(of(v))) if (objs[(size_t)q].k == Tab) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) join(slot(o, nm, 'm'), val(sl)); if (!v.set || v.f) objs[(size_t)o].open = true; } else join(slot(o, id("children"), 'm'), eval(c)); } return one(o); }
    Val js_call(Node* n) {
        Node* f = n->x; if (n->is(N::Jsx)) { Val p = props(n); if (!f) return one(ext("element")); Val c = eval(f); vector<Arg> a = {{-1, p}}; for (int o : vector<int>(of(c))) { if (func_of(o) >= 0) invoke(o, n, a); else if (objs[(size_t)o].k == Cls) { Val i = make(o, a); bool none = false; join(slot(inst(o), id("props"), 'm'), p); used(member(inst(o), id("render"), none)); (void)i; } } return one(ext("element")); }
        if (f->k == N::Name && f->ref < 0 && (f->s == "require" || f->s == "import") && n->n && n->v[0]->k == N::Str) { int m = script_module(*M, string(n->v[0]->s)); if (m < 0) { if (recording && looking) (m == -2 ? M->missing : M->asks).push_back({n, string(n->v[0]->s)}); return one(ext(string(n->v[0]->s))); } return f->s == "import" || mods[(size_t)m].esm ? one(mods[(size_t)m].obj) : module_value(m); }
        if (f->k == N::Name && f->ref < 0 && f->s == "super") { auto a = arguments(n); if (cur_cls >= 0) { auto line = mro(cur_cls); for (size_t i = 1; i < line.size(); i++) if (int s = find(line[i], ctor_); s >= 0) { used(val(s)); for (int q : vector<int>(of(val(s)))) if (int k = func_of(q); k >= 0) run(k, a, 0); break; } else if (objs[(size_t)line[i]].k == Tab && objs[(size_t)line[i]].b >= 0) { touch(func_of(objs[(size_t)line[i]].b)); break; } } return {}; }
        Val recv, fv; bool attr = f->k == N::Attr; string_view name = attr ? f->s : string_view(); if (attr) { bool plain_super = f->x && f->x->k == N::Name && f->x->ref < 0 && f->x->s == "super"; bool quick = f->x && f->x->k == N::Name && f->x->ref < 0 && (f->x->s == "module" || f->x->s == "window" || f->x->s == "globalThis" || plain_super); if (quick) fv = attr_js(f); else { recv = eval(f->x); any_name = false; fv = get(recv, f->aux); if (nothing && !n->is(N::New)) js_not_there(f, recv); nothing = false; used_or_perhaps(recv, fv); if (!fv.set) { guess(recv, f, (int)n->n); if (recording && cur_item >= 0) for (int o : of(recv)) if (objs[(size_t)o].k == Inst && objs[(size_t)objs[(size_t)o].a].k == Cls) handed_out.insert({cur_item, objs[(size_t)o].a}); } } } else { fv = eval(f); if (f->k != N::Name) used(fv); }
        auto a = arguments(n); Val out; out.f = fv.f & Any; if (!fv.set) out.f |= Any; if (n->is(N::New)) { for (int o : vector<int>(of(fv))) { if (objs[(size_t)o].k == Way) o = objs[(size_t)o].a; if (objs[(size_t)o].k == Cls) out = both(out, make(o, a)); else if (objs[(size_t)o].k == Fun) { int i = made_by(o); run(objs[(size_t)o].a, a, 0); out = both(out, one(i)); } else if (objs[(size_t)o].k == Ext) out = both(out, js_new(o, n, a)); else out.f |= Any; } return out; }
        for (int o : vector<int>(of(fv))) {
            int k = func_of(o); if (k >= 0 && attr && (name == "call" || name == "apply" || name == "bind") && (find(o, f->aux) < 0)) { if (fns[(size_t)k].self >= 0) join(fns[(size_t)k].self, {arg(a, 0).set, 0}); if (name == "bind") { out = both(out, one(o)); continue; } vector<Arg> b(a.begin() + (a.empty() ? 0 : 1), a.end()); if (name == "apply" && !b.empty()) b[0].rest = true; out = both(out, run(k, b, 0)); continue; }
            if (k >= 0) { int s = fns[(size_t)k].self; if (s >= 0 && attr && fns[(size_t)k].cls < 0 && !crowd(recv)) join(s, {recv.set, 0}); out = both(out, run(k, a, 0)); continue; }
            if (objs[(size_t)o].k == Inst) { Val c = member_of(o, called_); if (c.set) { for (int q : vector<int>(of(c))) if (int f2 = func_of(q); f2 >= 0) out = both(out, run(f2, a, 0)); continue; } } if (objs[(size_t)o].k == Ext) { string w(outside_name(o)); if (!w.starts_with("Object.") && !w.starts_with("console.") && !w.starts_with("JSON.") && !w.starts_with("Promise.")) for (auto& q : a) for (int z : of(q.v)) if (objs[(size_t)z].k == Tab) objs[(size_t)z].open = true; out = both(out, js_outside(o, w, n, a)); } else if (objs[(size_t)o].k == Cls) out = both(out, make(o, a)); else out.f |= Any;
        }
        if (attr) { out = both(out, js_container(recv, name, a, n, fv)); messages(f, recv, name, a, n); } return out;
    }
    Val js_new(int o, Node* n, vector<Arg>& a) {
        string_view w = outside_name(o); if (w == "Map" || w == "WeakMap" || w == "URLSearchParams") { int t = at_call(n, Tab, 1); objs[(size_t)t].open = true; for (int q : vector<int>(of(arg(a, 0)))) if (objs[(size_t)q].k == Lst) join(elem(t), nth(all_of(q), 1)); return one(t); } if (w == "Set" || w == "WeakSet" || w == "Array") { int l = at_call(n, Lst); if (w != "Array") join(elem(l), iterate(arg(a, 0))); return one(l); }
        if (w == "Promise") { Val f = arg(a, 0); for (int q : vector<int>(of(f))) if (int k = func_of(q); k >= 0 && !fns[(size_t)k].params.empty()) { int r = at_call(n, Lst); (void)r; } return {0, Any}; } if (w == "Proxy") return both(arg(a, 0), {0, Any}); if (w == "Vue") return ext_any(); return one(ext("new " + string(w)));
    }
    static bool is_one(string_view w, std::initializer_list<string_view> v) { return std::find(v.begin(), v.end(), w) != v.end(); }
    // { value: ... } or { get() { ... } }, as defineProperty takes it
    Val described(Val d) { Val g; for (int q : vector<int>(of(d))) if (objs[(size_t)q].k == Tab) { if (int s = find(q, id("value")); s >= 0) g = both(g, val(s)); if (int s = find(q, id("get")); s >= 0) for (int z : vector<int>(of(val(s)))) if (int k = func_of(z); k >= 0) { fns[(size_t)k].getter = true; g = both(g, one(z)); } } return g; }
    void set_any(Val r, Val v) { for (int o : vector<int>(of(r))) { auto k = objs[(size_t)o].k; if (k == Way) set_any(one(objs[(size_t)o].a), v); else if (k == Tab || k == Fun || k == Cls || k == Inst || k == Lst) join(elem(o), v); } }
    Val js_outside(int, const string& path, Node* n, vector<Arg>& a) {
        string_view w = path; if (size_t d = path.rfind('.'); d != path.npos) w = w.substr(d + 1); Val x = arg(a, 0), y = arg(a, 1); auto of_all = [&](Val v) { Val e; for (int q : vector<int>(of(v))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Lst || objs[(size_t)q].k == Inst) e = both(e, all_of(q)); else if (objs[(size_t)q].k == Mod && objs[(size_t)q].a >= 0) e = both(e, all_of(mods[(size_t)objs[(size_t)q].a].out)); return e; };
        if (path.starts_with("Object.") || path.starts_with("Reflect.") || path == "_.assign" || path == "_.extend" || path == "$.extend" || path == "jQuery.extend" || path == "extend" || path == "lodash.assign" || path == "merge-descriptors" || path == "object-assign" || path == "lodash.merge" || path == "lodash/assign" || path == "lodash/merge" || path == "lodash/extend" || path == "_.merge" || path == "deepmerge") {
            if (w == "defineProperties") { for (int q : vector<int>(of(y))) if (objs[(size_t)q].k == Tab) { for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) set_js(x, nm, described(val(sl))); if (objs[(size_t)q].elem >= 0) set_any(x, described(val(objs[(size_t)q].elem))); } return x; }
            if (is_one(w, {"assign", "extend", "merge-descriptors", "object-assign", "merge", "lodash/assign", "lodash/merge", "lodash/extend", "deepmerge"})) { Val to = x; for (size_t i = 1; i < a.size(); i++) for (int q : vector<int>(of(a[i].rest ? iterate(a[i].v) : a[i].v))) if (objs[(size_t)q].k == Tab || objs[(size_t)q].k == Inst) for (auto [nm, sl] : vector<std::pair<int, int>>(objs[(size_t)q].has)) set_js(to, nm, val(sl)); return to; } if (w == "create") { Val v; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Ext) { int t = at_call(n, Tab); objs[(size_t)t].open = true; v = both(v, one(t)); } else if (objs[(size_t)q].k == Tab) { int t = at_call(n, Tab); base(t, q); v = both(v, one(t)); } else if (objs[(size_t)q].k == Inst) v = both(v, one(q)); if (!v.set || v.f) { int t = at_call(n, Tab); if (!(n && n->n && n->v[0]->k == N::Lit)) objs[(size_t)t].open = true; v = both(v, one(t)); } return v; }
            if (w == "setPrototypeOf") { for (int q : vector<int>(of(x))) for (int z : vector<int>(of(y))) { int s = objs[(size_t)q].k, t = objs[(size_t)z].k; if (s == Tab && t == Tab) base(q, z); } return x; } if (w == "freeze" || w == "seal" || w == "preventExtensions" || w == "getPrototypeOf") return x; if (w == "keys" || w == "getOwnPropertyNames" || w == "ownKeys") return list_at(n, text_); if (w == "values") return list_at(n, of_all(x));
            if (w == "entries") { int l = at_call(n, Lst, 1); objs[(size_t)l + 1].tuple = true; join(slot(l + 1, zero, 'm'), text_); join(slot(l + 1, one_, 'm'), of_all(x)); join(elem(l), one(l + 1)); return one(l); } if (w == "fromEntries") { int t = at_call(n, Tab); join(elem(t), nth(iterate(x), 1)); return one(t); } if (w == "defineProperty" && n && n->n > 2) { Val g = described(arg(a, 2)); if (n->v[1]->k == N::Str) set_js(x, id(n->v[1]->s), g); else { set_any(x, g); if (Node* w = n->v[1]; w->k == N::Name && w->ref >= 0 && slots[(size_t)w->ref].kind == 'p') for (int q : of(g)) if (int f = func_of(q); f >= 0 && fns[(size_t)f].getter) fns[(size_t)f].loose = true; } return x; } return ext_any();
        }
        if (path == "Array.from" || path == "Array.of") { Val e = path == "Array.of" ? x : iterate(x), r; if (y.set) { feed(y, {e, number_}, &r); return list_at(n, r); } return list_at(n, e); } if (path == "Array.isArray") return bool_; if (path == "Promise.resolve" || path == "Promise.reject") return x; if (path == "Promise.all" || path == "Promise.allSettled" || path == "Promise.race" || path == "Promise.any") { Val e = iterate(x); if (w == "race" || w == "any") return e; for (int q : vector<int>(of(x))) if (objs[(size_t)q].k == Lst && objs[(size_t)q].tuple) return x; return list_at(n, e); }
        if (w == "promisify" || w == "debounce" || w == "throttle" || w == "once" || w == "memoize" || w == "useCallback" || w == "useEvent" || w == "memo" || w == "forwardRef" || w == "observer" || w == "markRaw" || w == "reactive" || w == "readonly" || w == "toRaw" || w == "structuredClone" || w == "cloneDeep" || w == "clone" || w == "asyncHandler" || w == "createReducer") return x; if (w == "inherits") { for (int q : vector<int>(of(x))) for (int z : vector<int>(of(y))) if (objs[(size_t)q].k == Fun) { if (objs[(size_t)z].k == Fun) base(proto(q), proto(z)); else objs[(size_t)proto(q)].open = true; } return {}; }
        if (w == "useMemo" || w == "computed") { Val r; feed(x, {}, &r); if (w == "computed" && n) { int t = at_call(n, Tab); join(slot(t, id("value"), 'm'), r); return one(t); } return r; } if (w == "useState" || w == "createSignal") { int l = at_call(n, Lst); objs[(size_t)l].tuple = true; Val r = x; feed(x, {}, &r); join(slot(l, zero, 'm'), r); join(slot(l, one_, 'm'), one(ext("setState"))); if (n->x && n->y == nullptr) {} return one(l); } if (w == "useRef" || w == "ref" || w == "shallowRef" || w == "createRef") { int t = at_call(n, Tab); objs[(size_t)t].open = true; join(slot(t, id(w == "ref" || w == "shallowRef" ? "value" : "current"), 'm'), x); return one(t); }
        if (w == "useReducer") { int l = at_call(n, Lst); objs[(size_t)l].tuple = true; Val r = y; feed(x, {y, {}}, &r); join(slot(l, zero, 'm'), r); join(slot(l, one_, 'm'), one(ext("dispatch"))); return one(l); } if (w == "lazy" || w == "defineAsyncComponent" || w == "dynamic") { Val r, v; feed(x, {}, &r); for (int q : vector<int>(of(r))) if (objs[(size_t)q].k == Mod && objs[(size_t)q].a >= 0) v = both(v, exported(objs[(size_t)q].a, id("default"))); return v.set ? v : r; } if (w == "defineComponent" || w == "defineStore" || w == "createSlice" || w == "createApp") { Val v = y.set ? y : x; return both(v, {0, Any}); }
        if (w == "exposeInMainWorld" && n && n->n > 1 && n->v[0]->k == N::Str) { join(on_window(id(n->v[0]->s)), y); return {}; } if (w == "setTimeout" || w == "setInterval" || w == "setImmediate" || w == "requestAnimationFrame" || w == "queueMicrotask" || w == "nextTick") return number_; if (w == "String" || w == "Number" || w == "Boolean" || w == "parseInt" || w == "parseFloat" || w == "stringify") return text_; return one(ext(path.size() > 60 ? string("?") : path + "()"));
    }
    // The methods of arrays, maps and promises, which hand on what they hold.
    Val js_container(Val recv, string_view w, vector<Arg>& a, Node* n, Val found) {
        Val out, x = arg(a, 0), y = arg(a, 1); if (is_one(w, {"then", "catch", "finally"}) && !found.set) { if (w != "then") { feed(x, {{0, Any}}); return recv; } Val r; feed(x, {recv}, &r); return r.set ? r : Val{0, Any}; } bool many = is_one(w, {"map", "forEach", "filter", "find", "findLast", "findIndex", "some", "every", "flatMap", "sort", "toSorted"});
        for (int o : vector<int>(of(recv))) {
            auto k = objs[(size_t)o].k; if (k == Lst) {
                if (many) { Val e = all_of(o), r; if (w == "sort" || w == "toSorted") { feed(x, {e, e}); out = both(out, one(o)); continue; } feed(x, {e, number_, one(o)}, &r); if (w == "map") { int l = at_call(n, Lst); join(elem(l), r); out = both(out, one(l)); } else if (w == "flatMap") { int l = at_call(n, Lst); join(elem(l), iterate(r)); out = both(out, one(l)); } else if (w == "filter") { int l = at_call(n, Lst); join(elem(l), e); out = both(out, one(l)); } else if (w == "find" || w == "findLast") out = both(out, e); continue; }
                if (w == "push" || w == "unshift" || w == "add") { for (auto& q : a) join(elem(o), q.rest ? iterate(q.v) : q.v); if (w == "add") out = both(out, one(o)); } else if (w == "pop" || w == "shift" || w == "at") out = both(out, all_of(o)); else if (is_one(w, {"slice", "reverse", "concat", "fill", "splice", "toReversed", "with", "values", "flat", "copyWithin"})) { if (w == "concat") for (auto& q : a) join(elem(o), iterate(q.v)); if (w == "splice") for (size_t i = 2; i < a.size(); i++) join(elem(o), a[i].v); if (w == "flat") { int l = at_call(n, Lst); join(elem(l), iterate(all_of(o))); out = both(out, one(l)); } else out = both(out, one(o)); } else if (w == "reduce" || w == "reduceRight") { Val e = all_of(o), r = y; feed(x, {both(y, a.size() > 1 ? Val{} : e), e, number_}, &r); for (int k2 = 0; k2 < 1; k2++) feed(x, {r, e, number_}, &r); out = both(out, r); } else if (w == "entries") { int l = at_call(n, Lst, 1); objs[(size_t)l + 1].tuple = true; join(slot(l + 1, zero, 'm'), number_); join(slot(l + 1, one_, 'm'), all_of(o)); join(elem(l), one(l + 1)); out = both(out, one(l)); }
            } else if (k == Tab && !found.set && objs[(size_t)o].open) {
                if (w == "set") { bool word = n->n && n->v[0]->k == N::Str && !n->v[0]->s.empty(); join(elem(o), y); (void)word; out = both(out, one(o)); } else if (w == "get") out = both(out, objs[(size_t)o].elem >= 0 ? val(objs[(size_t)o].elem) : Val{0, Any}); else if (w == "values") { int l = at_call(n, Lst); join(elem(l), all_of(o)); out = both(out, one(l)); } else if (w == "forEach") feed(x, {all_of(o), text_}); else if (w == "entries") { int l = at_call(n, Lst, 1); objs[(size_t)l + 1].tuple = true; join(slot(l + 1, zero, 'm'), text_); join(slot(l + 1, one_, 'm'), all_of(o)); join(elem(l), one(l + 1)); out = both(out, one(l)); }
            }
        }
        return out;
    }
    void messages(Node* f, Val recv, string_view w, vector<Arg>& a, Node* n) {
        if (!recording || !n->n || n->v[0]->k != N::Str || n->v[0]->s.empty()) return; string who; for (int o : of(recv)) if (objs[(size_t)o].k == Ext) who = string(outside_name(o)); string name(n->v[0]->s); (void)f; bool main = has(who, "ipcMain"), page = has(who, "ipcRenderer"), contents = has(who, "webContents") || has(who, "sender") || has(who, "BrowserWindow");
        if (is_one(w, {"on", "once", "handle", "handleOnce", "addListener", "addEventListener", "subscribe", "prependListener"}) && n->n > 1) channels[(main ? "main " : page ? "page " : "") + name].first.push_back(arg(a, 1)); else if (is_one(w, {"emit", "send", "invoke", "sendSync", "dispatch", "trigger", "publish", "fire", "postMessage"})) channels[(page ? "main " : contents ? "page " : "") + name].second.push_back(cur_item);
    }
    void link_messages() {
        for (auto& [name, c] : channels) { bool ipc = name.starts_with("main ") || name.starts_with("page ") || name.starts_with("server ") || name.starts_with("client "); vector<int> to; for (auto& v : c.first) for (int o : of(v)) if (int k = func_of(o); k >= 0) if (int i = item_of(k); i >= 0) to.push_back(i); if (!ipc && to.size() > 6) continue; for (int from : c.second) if (from >= 0) for (int i : to) if (i != from && (fns_in[(size_t)from].test || !fns_in[(size_t)i].test)) (ipc ? sure : maybe)[(size_t)from].push_back(i); }
        // beforeEach and the like belong to every test of their group.
        std::unordered_map<const Source*, vector<std::pair<string, int>>> hooks; auto last = [](const string& n) { size_t c = n.rfind(" > "); return c == n.npos ? n : n.substr(c + 3); }; for (size_t i = 0; i < fns_in.size(); i++) if (auto* it = fns_in[i].item; it && it->kind == Item::Function && !it->test && it->text.ends_with("(...)")) if (string l = last(it->name); is_one(l, {"beforeEach", "beforeAll", "afterEach", "afterAll", "before", "after", "setup", "teardown"})) hooks[fns_in[i].src].push_back({it->name.substr(0, it->name.size() - l.size()), (int)i});
        if (!hooks.empty()) for (size_t i = 0; i < fns_in.size(); i++) if (auto* it = fns_in[i].item; it && it->test) if (auto h = hooks.find(fns_in[i].src); h != hooks.end()) for (auto& [pre, k] : h->second) if (it->name.starts_with(pre)) sure[i].push_back(k);
    }
    // The file whose module.exports this table is, or -1.
    int exported_by(int o) const { int m = objs[(size_t)o].mod; if (m < 0 || mods[(size_t)m].tree->lang != Lang::Script) return -1; auto& x = mods[(size_t)m]; if (x.esm || !x.common) return -1; if (o == x.out) return m; const auto& v = of(val(x.cjs)); return !val(x.cjs).f && std::find(v.begin(), v.end(), o) != v.end() ? m : -1; }
    void js_not_there(Node* f, Val recv, int name = -1) {
        if (!recording || !looking || culprit < 0 || expected || recv.f) return; if (name < 0) name = f->aux; auto k = objs[(size_t)culprit].k; if (k != Inst && k != Mod && k != Cls && k != Tab) return; if (k == Inst && objs[(size_t)objs[(size_t)culprit].a].k != Cls) return; string n(f->s), who = k == Mod ? (objs[(size_t)culprit].a >= 0 ? mods[(size_t)objs[(size_t)culprit].a].src->rel : "") : called(culprit); int about = culprit;
        if (k == Tab) { if (of(recv).size() != 1 || (f->k == N::Attr && f->x && f->x->k == N::Name && f->x->s == "this")) return; if (int m = exported_by(culprit); m >= 0) { if (!mods[(size_t)m].tree->error.empty() || mods[(size_t)m].tree->odd) return; who = mods[(size_t)m].src->rel; } else { Node* x = f->k == N::Attr ? f->x : nullptr; auto& o = objs[(size_t)culprit]; if (!x || x->k != N::Name || x->ref < 0 || o.open || o.elem >= 0 || !o.n || o.n->k != N::Dict || !slots[(size_t)x->ref].decl || slots[(size_t)x->ref].decl->line != o.n->line) return; bool any = false; for (auto [nm, sl] : o.has) any = any || func_only(val(sl)); if (!any) return; who = string(x->s); } }
        if (who.empty() || n.empty() || asked.count(name) || set_somewhere.count(name) || has(who, "ixin") || is_one(n, {"then", "catch", "hasOwnProperty", "toString", "valueOf", "isPrototypeOf", "propertyIsEnumerable", "toLocaleString", "__proto__", "__defineGetter__", "default", "__esModule"})) return;
        if (k == Mod) { Module& m = mods[(size_t)objs[(size_t)culprit].a]; if (!m.tree->error.empty() || m.tree->odd) return; about = m.out; } string help = choice(about, n, who); if (k == Inst && unfinished(f)) return; problem(M->src, f->line, who + " has no '" + n + "'", help, "attr|" + who + "|" + n);
    }
    std::unordered_map<Node*, std::pair<int, Val>> types_seen; int turn = 0;      // what a type stands for, once in every round
    Val ts_type(Node* t) {
        if (!t) return {}; if (t->k == N::Lit || t->k == N::Str) return {}; auto [i, fresh] = types_seen.insert({t, {turn, {}}}); if (!fresh && i->second.first == turn) return i->second.second; i->second = {turn, {}}; Val v = ts_type_of(t); types_seen[t] = {turn, v}; return v;
    }
    Val ts_type_of(Node* t) {
        switch (t->k) {
            case N::Func: { if (t->ref < 0) { int o = object(Fun, cur_mod, t); t->ref = o; objs[(size_t)o].a = (int)fns.size(); int frame = object(Frame, cur_mod, t); Func f{t, cur_mod, frame, o, loose_slot(frame, 0, 'm'), loose_slot(frame, 0, 'm'), -1, -1, -1, cur, {}}; fns.push_back(f); changed = true; } return one(t->ref); }
            case N::Name: { if (t->ref < 0) return t->s == "this" && cur_cls >= 0 ? one(inst(cur_cls)) : Val{}; Val v = val(t->ref), out; if (auto i = type_of.find(t->ref); i != type_of.end()) return type_val(i->second); for (int o : vector<int>(of(v))) if (objs[(size_t)o].k == Cls) out = both(out, one(inst(o))); return out; }
            case N::Attr: { Val r = eval_type(t->x), out; for (int o : vector<int>(of(r))) { Val v; bool none = false; int nm = id_of("type " + string(t->s)); if (objs[(size_t)o].k == Mod && objs[(size_t)o].a >= 0) { v = exported(objs[(size_t)o].a, nm); if (!v.set) v = exported(objs[(size_t)o].a, id(t->s)); } else if (objs[(size_t)o].k == Tab) { if (int s = find(o, nm); s >= 0) v = val(s); else v = of_table(o, id(t->s), none); } for (int q : vector<int>(of(v))) if (objs[(size_t)q].k == Cls) out = both(out, one(inst(q))); } return out; }
            case N::Index: { string_view w = t->x ? t->x->s : string_view(); auto part = [&](size_t i) -> Node* { return t->y && i < t->y->n ? t->y->v[i] : nullptr; }; if (is_one(w, {"Array", "ReadonlyArray", "Set", "ReadonlySet", "Iterable", "IterableIterator", "Iterator", "Generator", "AsyncGenerator", "AsyncIterable"})) { int o = at_call(t, Lst); join(elem(o), type_val(part(0))); return one(o); } if (is_one(w, {"Promise", "Partial", "Readonly", "Required", "NonNullable", "Awaited", "PromiseLike", "Ref", "ComputedRef", "Pick", "Omit"})) return type_val(part(0)); if (is_one(w, {"Map", "ReadonlyMap", "WeakMap", "Record"})) { int o = at_call(t, Tab); objs[(size_t)o].open = true; join(elem(o), type_val(part(1))); return one(o); } if (is_one(w, {"ReturnType", "InstanceType"}) && part(0)) { Val v, r = part(0)->k == N::Cast ? eval(part(0)->x) : Val{}; for (int o : vector<int>(of(r))) { if (int k = func_of(o); k >= 0) v = both(v, result(k)); else if (objs[(size_t)o].k == Cls) v = both(v, one(inst(o))); } return v; } return type_val(t->x); }
            case N::Alt: { Val v; for (auto* c : *t) v = both(v, type_val(c)); return v; } case N::List: { int o = at_call(t, Lst); if (t->is(N::Tuple)) { objs[(size_t)o].tuple = true; size_t i = 0; for (auto* c : *t) join(slot(o, id_of(std::to_string(i++)), 'm'), type_val(c)); } else for (auto* c : *t) join(elem(o), type_val(c)); return one(o); }
            case N::Dict: { int o = at_call(t, Tab); objs[(size_t)o].open = true; for (auto* f : *t) if (f->k == N::Field && !f->s.empty() && f->x && f->x->k != N::Func) join(slot(o, id(f->s), 'm', f), type_val(f->x)); return one(o); } case N::Cast: return t->is(N::TypeOnly) ? eval(t->x) : Val{}; default: return {};
        }
    }
    // `string`, or `Response | Promise<Response>`: nothing of the project is behind such a type, whatever seems to come out of the function.
    Val outside_type(Node* t) {
        if (!t) return {}; if (t->k == N::Str) return text_; if (t->k == N::Alt) { Val v; for (auto* c : *t) { Val x = outside_type(c); if (!x.set) return {}; v = both(v, x); } return v; } if (t->k == N::Index && t->x && t->y && t->y->n && is_one(t->x->s, {"Promise", "PromiseLike"})) return outside_type(t->y->v[0]);
        if (t->k != N::Name || t->ref >= 0 || is_one(t->s, {"any", "unknown", "object", "Object", "Function", "this", "never", "Map", "Set", "WeakMap", "WeakSet", "Array", "Promise", "Proxy"})) return {}; if (t->s == "string") return text_; if (is_one(t->s, {"number", "bigint"})) return number_; if (is_one(t->s, {"boolean", "void", "undefined", "null"})) return bool_;
        return own_name(t->s) || t->s.starts_with("HTML") ? one(ext("new " + string(t->s))) : Val{};
    }
    Val eval_type(Node* t) { if (!t) return {}; if (t->k == N::Name) return t->ref >= 0 ? val(t->ref) : Val{}; if (t->k == N::Attr) { Val r = eval_type(t->x); return get(r, t->aux); } return {}; }
    void links_js() {
        for (auto& l : js_links) {
            Module& m = mods[(size_t)l.mod]; if (l.out) { if (l.target < 0) { for (auto* b : *l.import) if (b->s == "*") { if (std::find(m.stars.begin(), m.stars.end(), -1) == m.stars.end()) m.stars.push_back(-1); } else join(slot(m.out, id(b->s), 'm', b), ext_any()); continue; } for (auto* b : *l.import) { if (b->s == "*" && b->t == "*") { if (std::find(m.stars.begin(), m.stars.end(), l.target) == m.stars.end()) m.stars.push_back(l.target); } else if (b->t == "*") join(slot(m.out, id(b->s), 'm', b), one(mods[(size_t)l.target].obj)); else { Val v = exported(l.target, id(b->t)); int s = slot(m.out, id(b->s), 'm', b); join(s, v); int ty = id_of("type " + string(b->t)); Val w = exported(l.target, ty); if (found_) join(slot(m.out, id_of("type " + string(b->s)), 'm', b), w); else if (!found_ && !b->is(N::TypeOnly)) { exported(l.target, id(b->t)); if (!found_) js_no_import(m, b, l.target); } } } continue; }
            if (!l.bind || l.slot < 0) continue; if (l.target < 0) { join(l.slot, one(ext(l.bind->t == "*" || l.bind->t == "default" ? string(l.import->s) : string(l.import->s) + "." + string(l.bind->t)))); continue; } if (l.bind->t == "*") { join(l.slot, mods[(size_t)l.target].esm ? one(mods[(size_t)l.target].obj) : both(module_value(l.target), one(mods[(size_t)l.target].obj))); continue; }
            Val v = exported(l.target, id(l.bind->t)); bool got = found_ || v.f; join(l.slot, v); int tn = id_of("type " + string(l.bind->t)); Val w = exported(l.target, tn); if (found_) { got = true; int s = slot(m.obj, id_of("type " + string(l.bind->s)), 'i', l.bind); join(s, w); int from = type_slot(l.target, tn); if (from >= 0 && type_of.count(from)) type_of[s] = type_of[from]; } if (!got && !l.bind->is(N::TypeOnly)) js_no_import(m, l.bind, l.target);
        }
    }
    int type_slot(int m, int name, int deep = 0) { if (m < 0 || deep > 6) return -1; if (int s = find(mods[(size_t)m].obj, name); s >= 0) return s; for (int t : mods[(size_t)m].stars) if (int s = type_slot(t, name, deep + 1); s >= 0) return s; return -1; }
    void js_no_import(Module& m, Node* b, int target) {
        if (!recording || !looking) return; Module& t = mods[(size_t)target]; if (val(t.cjs).set && t.esm) return; if (string a = lower(fs::path(m.src->rel).extension().string()), b2 = lower(fs::path(t.src->rel).extension().string()); has(a, "ts") && has(b2, "js")) return; if (!t.tree->error.empty() || t.tree->odd || (!t.esm && !t.common) || t.src->rel.ends_with(".vue") || t.src->rel.ends_with(".svelte")) return; for (int x : t.stars) if (x < 0) return; if (!t.esm) { Val v = module_value(target); if (v.f) return; for (int o : of(v)) if (objs[(size_t)o].k != Tab || objs[(size_t)o].open || objs[(size_t)o].elem >= 0) return; }
        string n(b->t); if (n == "default") { problem(m.src, b->line, t.src->rel + " has no default export", choice(t.out, n, t.src->rel), "import|" + t.src->rel + "|default"); return; } problem(m.src, b->line, t.src->rel + " does not export '" + n + "'", hidden(target, n), "import|" + t.src->rel + "|" + n);
    }
    string hidden(int target, const string& n) { Module& t = mods[(size_t)target]; if (int s = find(t.obj, id_of(n)); s >= 0 && slots[(size_t)s].kind != 'i' && slots[(size_t)s].decl) return "    it is there, in line " + std::to_string(slots[(size_t)s].decl->line) + ", but not exported\n"; return choice(t.out, n, t.src->rel); }
};
