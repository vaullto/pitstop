// Which parts of which files a JavaScript test can run. Every file that is loaded runs its own statements, and from there on
// only what is named can be reached: a function that nobody names is never called. So an edit inside of a function reaches
// the tests that lead to it by name, and a comment reaches none. Where a name is worked out while the code runs, everything counts.
#pragma once
#include "scripts.h"

class ScriptLoads : Scripts {
    struct Use { int mod; int part; string name; };      // part >= 0: this one.  Else an export of a module, "*" for all of them
    struct Part { int mod = -1; uint64_t hash = 0; bool runs = false, open = false, reads = false; vector<Use> uses = {}; vector<int> loads = {}; vector<string> data = {}; };
    struct Alias { int mod; string name; };              // what an import or `const x = require(...)` stands for
    struct Shape { int first = 0, count = 0; bool whole = false; std::map<string, vector<Use>> gives = {}; vector<int> stars = {}; bool loose = false; };      // gives: its exports.  loose: something else may be exported too
    vector<Part> parts; vector<Shape> shape; std::unordered_map<int, vector<int>> declares; std::unordered_map<int, Alias> alias; std::unordered_set<int> outside_; std::set<string> reading_, running_; std::unordered_set<int> reads_slot, spawns_slot;

    static bool is_require(const Node* n) { return n && n->k == N::Call && !n->is(N::New) && n->x && n->x->k == N::Name && n->x->ref < 0 && n->x->s == "require" && n->n == 1; }
    static bool reads(string_view s) { if (s.starts_with("node:")) s = s.substr(5); return is_one(s, {"fs", "fs/promises", "fs-extra", "graceful-fs", "glob", "fast-glob", "globby", "readdirp", "original-fs", "memfs"}); }
    static bool spawns(string_view s) { if (s.starts_with("node:")) s = s.substr(5); return is_one(s, {"child_process", "worker_threads", "cluster", "vm", "execa", "cross-spawn", "zx", "shelljs", "tinyexec", "module", "jiti", "tsx", "esbuild", "rollup", "webpack", "vite", "puppeteer", "playwright", "electron"}); }
    // Where an import of a file leads: the number of a module, -1 for a real package, or it makes the part open.
    int target(Part& p, const string& spec) {
        Module& m = mods[(size_t)p.mod]; string s = spec.substr(0, spec.find('?')); int x = script_module(m, spec); if (x >= 0) { p.loads.push_back(x); return x; }
        std::error_code ec; if (s.empty()) return -1; if (s[0] == '.' || s[0] == '/') { string f = fs::path((m.dir.empty() ? "" : m.dir + "/") + s).lexically_normal().generic_string(); if (s[0] == '/') f = s.substr(1); p.data.push_back(f); for (const char* e : {".js", ".json", ".cjs", ".mjs", ".ts", "/index.js", "/package.json"}) if (fs::exists(root + f + e, ec)) p.data.push_back(f + e); return -1; }
        if (has(s, ":") || s[0] == '#') { if (!s.starts_with("node:") && !s.starts_with("bun:")) p.open = true; return -1; } string name = s.substr(0, s.find('/', s[0] == '@' ? s.find('/') + 1 : 0)); if (node_module(name)) return -1; for (fs::path d = fs::path(root) / m.dir;; d = d.parent_path()) { if (fs::exists(d / "node_modules" / name, ec)) return -1; if (!d.has_parent_path() || d == d.parent_path()) break; } p.open = true; return -1;
    }
    static bool pure(string_view w) { return is_one(w, {"Map", "Set", "WeakMap", "WeakSet", "WeakRef", "Symbol", "RegExp", "Date", "Error", "Array", "freeze", "createContext", "memo", "forwardRef", "lazy", "createRef", "Object", "String", "Number", "Boolean", "AbortController", "EventEmitter", "TextEncoder", "TextDecoder"}); }
    // Does making this value run any code of the project?
    bool inert(const Node* n) {
        if (!n) return true; switch (n->k) {
            case N::Str: case N::Lit: return true; case N::Func: return !n->z || !n->z->n; case N::Name: return n->ref >= 0 || n->s == "undefined"; case N::Class: return inert_class(n);
            case N::Cast: return inert(n->x); case N::Spread: return false; case N::Field: return inert(n->x) && inert(n->y); case N::List: case N::Dict: case N::Alt: if (n->k != N::Alt && n->x && !inert(n->x)) return false; for (auto* c : *n) if (!inert(c)) return false; return n->k != N::Alt || inert(n->x);
            case N::Op: if (n->s == "++" || n->s == "--" || n->s == "delete") return false; for (auto* c : *n) if (!inert(c)) return false; return true; case N::Attr: { const Node* x = n; while (x && x->k == N::Attr) x = x->x; return x && ((x->k == N::Name && (x->ref < 0 || outside_.count(x->ref))) || is_require(x)); }
            case N::Call: if (is_require(n)) return n->v[0]->k == N::Str; if (n->is(N::Jsx)) return false; { const Node* f = n->x; while (f && f->k == N::Attr) f = f->x; if (!f || f->k != N::Name || (f->ref >= 0 && !outside_.count(f->ref)) || !pure(n->x->s)) return false; for (auto* a : *n) if (!inert(a)) return false; return true; }
            default: return false;
        }
    }
    bool inert_class(const Node* c) { if (c->is(N::Iface)) return true; if (c->is(N::Enum)) return false; if (c->z && c->z->n) return false; if (c->x) for (auto* b : *c->x) if (!b->is(N::Iface) && !inert(b)) return false; for (auto* m : *c) { if (m->k == N::Func) { if (m->z && m->z->n) return false; } else if (m->k == N::Field) { if (m->is(N::Static) && !inert(m->x)) return false; if (m->z && m->z->n) return false; } else return false; } return true; }
    bool inert_statement(const Node* n) { if (!n) return true; if (n->k == N::Func) return true; if (n->k == N::Class) return inert_class(n); if (n->k == N::Import) return n->n > 0; if (n->k == N::Export) return n->x ? inert_statement(n->x) : true; if (n->k == N::Assign) return n->is(N::TypeOnly) || (n->is(N::Decl) && !n->is(N::Star) && inert(n->x) && (n->n != 1 || n->v[0]->k == N::Name || is_require(n->x))); return inert(n); }

    void declared(Node* t, int part) { if (!t) return; if (t->k == N::Name) { if (t->ref >= 0) declares[t->ref].push_back(part); return; } if (t->k == N::Assign) { if (t->n) declared(t->v[0], part); return; } if (t->k == N::Field || t->k == N::Spread) { declared(t->x, part); return; } for (auto* c : *t) declared(c, part); }
    void names_of(Node* n, int part, Module& m) { if (!n) return; if (n->k == N::Export) { names_of(n->x, part, m); return; } if ((n->k == N::Func || n->k == N::Class) && n->is(N::Decl) && !n->s.empty()) { if (int s = find(m.obj, id(n->s)); s >= 0) declares[s].push_back(part); } if (n->k == N::Assign && n->is(N::Decl)) for (auto* t : *n) declared(t, part); }
    void use_slot(Part& p, int s, const string& member) {
        if (reads_slot.count(s)) p.reads = true; if (spawns_slot.count(s)) p.open = true; if (outside_.count(s)) return; auto& o = slots[(size_t)s]; Module& m = mods[(size_t)p.mod];
        if (auto a = alias.find(s); a != alias.end()) { p.uses.push_back({a->second.mod, -1, a->second.name == "*" ? member.empty() ? string("*") : member : a->second.name}); return; } if (o.owner != m.obj) return;
        if (auto d = declares.find(s); d != declares.end()) { for (int x : d->second) p.uses.push_back({p.mod, x, ""}); return; } if (o.decl && !m.tree->units.empty()) { auto& sh = shape[(size_t)p.mod]; for (int k = 0; k < sh.count; k++) { auto& u = m.tree->units[(size_t)k]; if (u.a <= o.decl->a && o.decl->a < u.b) p.uses.push_back({p.mod, sh.first + k, ""}); } }
    }
    void need(Part& p, Node* call, const string& member) { int t = call->v[0]->k == N::Str && !call->v[0]->s.empty() && !call->v[0]->is(N::Tpl) ? target(p, string(call->v[0]->s)) : (p.open = true, -1); if (reads(call->v[0]->s)) p.reads = true; if (spawns(call->v[0]->s)) p.open = true; if (t >= 0) p.uses.push_back({t, -1, member.empty() ? "*" : member}); }
    void walk(Node* n, Part& p) {
        if (!n || n->is(N::TypeOnly)) return;
        switch (n->k) {
            case N::Name: if (n->ref >= 0) use_slot(p, n->ref, ""); else if (auto i = page_names.find(id(n->s)); i != page_names.end()) { for (int s : i->second) if (auto d = declares.find(s); d != declares.end()) for (int x : d->second) { p.uses.push_back({parts[(size_t)x].mod, x, ""}); p.loads.push_back(parts[(size_t)x].mod); } } if (n->ref < 0 && (n->s == "eval" || n->s == "Worker" || n->s == "importScripts")) p.open = true; return;
            case N::Attr: { Node* x = n->x; if (x && x->k == N::Name && x->ref >= 0) { use_slot(p, x->ref, string(n->s)); return; } if (is_require(x)) { need(p, x, string(n->s)); return; } if (x && x->k == N::Name && x->s == "require" && x->ref < 0 && n->s == "context") p.open = true; if (n->s == "glob" || n->s == "globEager") p.open = true; walk(x, p); return; }
            case N::Call: if (is_require(n)) { need(p, n, ""); return; } if (n->x && n->x->k == N::Name && n->x->ref < 0 && n->x->s == "import" && n->n) { need(p, n, ""); return; } break;
            case N::Assign: if (n->n == 1 && is_require(n->x) && n->v[0]->k == N::Dict) { bool all = false; for (auto* f : *n->v[0]) if (f->k != N::Field || f->s.empty()) all = true; if (all) need(p, n->x, ""); else for (auto* f : *n->v[0]) need(p, n->x, string(f->s)); walk(n->v[0], p); return; } break;
            case N::Import: case N::Cast: if (n->k == N::Import) return; walk(n->x, p); return; case N::Class: if (n->is(N::Iface)) return; break; case N::Param: if (n->x) walk(n->x, p); walk(n->z, p); return;
            case N::Func: if (n->z) for (auto* d : *n->z) walk(d, p); for (auto* q : *n) walk(q, p); walk(n->x, p); return; default: break;
        }
        walk(n->x, p); if (n->k != N::Assign && n->k != N::Field) walk(n->y, p); else if (n->k == N::Field && n->y && !n->y->is(N::TypeOnly)) walk(n->y, p); walk(n->z, p); for (auto* c : *n) walk(c, p);
    }
    int virtual_part(int mod, Node* value) { parts.push_back({mod, 0, false}); int k = (int)parts.size() - 1; Part p = parts.back(); walk(value, p); parts[(size_t)k] = p; return k; }
    static int cjs_name(const Node* t, string& name) {     // 1: module.exports itself  2: one of its names
        if (!t || t->k != N::Attr || !t->x) return 0; if (t->x->k == N::Name && t->x->ref < 0) { if (t->x->s == "module" && t->s == "exports") return 1; if (t->x->s == "exports") { name = string(t->s); return 2; } } if (t->x->k == N::Attr && t->x->s == "exports" && t->x->x && t->x->x->k == N::Name && t->x->x->s == "module") { name = string(t->s); return 2; } return 0;
    }
public:
    explicit ScriptLoads(const vector<const Source*>& srcs) : Scripts(srcs, Names{}) {
        shape.resize(mods.size()); for (auto& l : js_links) if (l.slot >= 0 && !l.out && l.bind) { if (l.target < 0) { outside_.insert(l.slot); if (reads(l.import->s)) reads_slot.insert(l.slot); if (spawns(l.import->s)) spawns_slot.insert(l.slot); } else alias[l.slot] = {l.target, string(l.bind->t)}; }
        for (auto& m : mods) {
            auto& sh = shape[(size_t)m.index]; sh.first = (int)parts.size(); if (m.tree->lang != Lang::Script) { sh.whole = true; continue; } if (m.tree->units.empty()) { sh.whole = true; sh.count = 1; parts.push_back({m.index, hash_bytes(*m.tree->text).a, true}); continue; } sh.count = (int)m.tree->units.size();
            for (int k = 0; k < sh.count; k++) { auto& u = m.tree->units[(size_t)k]; parts.push_back({m.index, u.hash, false}); for (uint32_t i = u.from; i < u.to && i < m.tree->top->n; i++) { Node* n = m.tree->top->v[i]; names_of(n, sh.first + k, m); Node* d = n->k == N::Export ? n->x : n;
                if (d && d->k == N::Assign && d->is(N::Decl) && d->n == 1 && d->x) { Node* r = d->x; string part; if (r->k == N::Attr && is_require(r->x)) { part = string(r->s); r = r->x; } if (is_require(r) && r->v[0]->k == N::Str) { string spec(r->v[0]->s); int t = script_module(m, spec); auto give = [&](Node* x, const string& name) { if (!x || x->k != N::Name || x->ref < 0) return; if (t >= 0) alias[x->ref] = {t, name}; else { outside_.insert(x->ref); if (reads(spec)) reads_slot.insert(x->ref); if (spawns(spec)) spawns_slot.insert(x->ref); } }; if (d->v[0]->k == N::Name) give(d->v[0], part.empty() ? "*" : part); else if (d->v[0]->k == N::Dict && part.empty()) for (auto* f : *d->v[0]) if (f->k == N::Field && !f->s.empty()) give(f->x && f->x->k == N::Assign && f->x->n ? f->x->v[0] : f->x, string(f->s)); } } } }
        }
        for (auto& m : mods) {
            auto& sh = shape[(size_t)m.index]; if (sh.whole && m.tree->lang != Lang::Script) continue; if (m.tree->units.empty()) { Part p = parts[(size_t)sh.first]; walk(m.tree->top, p); for (auto& l : js_links) if (l.mod == m.index) { target(p, string(l.import->s)); if (l.target >= 0) p.uses.push_back({l.target, -1, "*"}); } for (auto& s : m.tree->scripts) target(p, s.starts_with(".") ? s : "./" + s); parts[(size_t)sh.first] = p; continue; }
            for (int k = 0; k < sh.count; k++) {
                auto& u = m.tree->units[(size_t)k]; Part p = parts[(size_t)(sh.first + k)]; for (uint32_t i = u.from; i < u.to && i < m.tree->top->n; i++) {
                    Node* n = m.tree->top->v[i]; if (n->k == N::Import) { bool types = n->is(N::TypeOnly) || n->n > 0; for (auto* b : *n) types = types && (b->is(N::TypeOnly) || n->is(N::TypeOnly)); if (types && n->n) continue; target(p, string(n->s)); p.runs = true; continue; }
                    if (n->k == N::Export && !n->s.empty()) { int t = target(p, string(n->s)); p.runs = true; for (auto* b : *n) { if (b->s == "*" && b->t == "*") { if (t >= 0) sh.stars.push_back(t); } else if (t >= 0) sh.gives[string(b->s)].push_back({t, -1, b->t == "*" ? "*" : string(b->t)}); else sh.gives[string(b->s)]; } continue; }
                    if (n->k == N::Export) { for (auto* b : *n) if (b->ref >= 0) { Part q{m.index, 0}; use_slot(q, b->ref, ""); auto& g = sh.gives[string(b->s)]; g.insert(g.end(), q.uses.begin(), q.uses.end()); p.runs = p.runs || false; } if (n->is(N::Default)) { sh.gives["default"].push_back({m.index, sh.first + k, ""}); if (n->is(N::Star)) sh.loose = true; } if (n->x) { std::function<void(Node*)> give = [&](Node* t) { if (!t) return; if (t->k == N::Name) { sh.gives[string(t->s)].push_back({m.index, sh.first + k, ""}); return; } if (t->k == N::Assign) { if (t->n) give(t->v[0]); return; } if (t->k == N::Field || t->k == N::Spread) { give(t->x); return; } for (auto* c : *t) give(c); }; if (n->x->k == N::Assign) for (auto* t : *n->x) give(t); else if (!n->x->s.empty()) sh.gives[string(n->x->s)].push_back({m.index, sh.first + k, ""}); } }
                    string name; if (n->k == N::Assign && !n->is(N::Decl) && n->n == 1) { int c = cjs_name(n->v[0], name); if (c == 2 && inert(n->x)) { sh.gives[name].push_back({m.index, sh.first + k, ""}); p.runs = p.runs || false; walk(n->x, p); continue; }
                        if (c == 1) { Node* x = n->x; p.runs = true; if (x && x->k == N::Dict && !x->x && std::all_of(x->v, x->v + x->n, [&](Node* f) { return f->k == N::Field && !f->s.empty() && inert(f->x); })) { for (auto* f : *x) { int v = virtual_part(m.index, f->x); sh.gives[string(f->s)].push_back({m.index, v, ""}); } continue; } if (x && inert(x)) { int v = virtual_part(m.index, x); sh.gives["module.exports"].push_back({m.index, v, ""}); sh.loose = true; continue; } } }
                    if (!inert_statement(n)) p.runs = true; walk(n, p);
                }
                parts[(size_t)(sh.first + k)] = p;
            }
        }
    }
    bool knows(const string& rel) const { return by_path.count(rel); }
    // One number for all the code but these files.
    string but(const std::function<bool(const string&)>& skip) const { string o; for (auto& m : mods) if (!skip(m.src->rel)) { auto& sh = shape[(size_t)m.index]; o += m.src->rel; for (int k = 0; k < sh.count; k++) o += std::to_string(parts[(size_t)(sh.first + k)].hash) + " "; } return hash_bytes(o).str(); }

    // The number of a test file changes when something changes that it can reach. names: what it reached, for --why.
    struct Found { uint64_t hash = 0; bool open = false, reads = false; size_t parts = 0; std::set<string> files, data; };
    Found reach(const vector<string>& entries) {
        Found out; std::unordered_set<int> in, loaded, all_; vector<int> todo, mods_todo; auto part = [&](int p) { if (in.insert(p).second) todo.push_back(p); }; auto load = [&](int m) { if (loaded.insert(m).second) mods_todo.push_back(m); }; std::set<std::pair<int, string>> asked_;
        std::function<bool(int, const string&, int)> give = [&](int m, const string& name, int deep) -> bool {
            load(m); auto& sh = shape[(size_t)m]; if (sh.whole) { for (int k = 0; k < sh.count; k++) part(sh.first + k); return true; } if (!asked_.insert({m, name}).second) return true; if (deep > 30) return false; auto follow = [&](const vector<Use>& v) { for (auto& u : v) { if (u.part >= 0) part(u.part); else give(u.mod, u.name, deep + 1); } };
            if (name == "*") { for (auto& [n, v] : sh.gives) follow(v); for (int t : sh.stars) give(t, "*", deep + 1); return true; } bool got = false; if (auto i = sh.gives.find(name); i != sh.gives.end()) { follow(i->second); got = true; } if (!got) for (int t : sh.stars) got = give_if(t, name, give, deep + 1) || got; if (!got || sh.loose) { for (auto& [n, v] : sh.gives) follow(v); } return true;
        };
        for (auto& e : entries) if (auto i = by_path.find(e); i != by_path.end()) { load(i->second); auto& sh = shape[(size_t)i->second]; for (int k = 0; k < sh.count; k++) part(sh.first + k); }
        while (!todo.empty() || !mods_todo.empty()) {
            if (!mods_todo.empty()) { int m = mods_todo.back(); mods_todo.pop_back(); auto& sh = shape[(size_t)m]; for (int k = 0; k < sh.count; k++) if (parts[(size_t)(sh.first + k)].runs || sh.whole) part(sh.first + k); continue; }
            int k = todo.back(); todo.pop_back(); auto& p = parts[(size_t)k]; out.open = out.open || p.open; out.reads = out.reads || p.reads; for (auto& d : p.data) out.data.insert(d); for (int m : p.loads) load(m); for (auto& u : p.uses) { if (u.part >= 0) { part(u.part); if (u.mod != p.mod) load(u.mod); } else give(u.mod, u.name, 0); }
        }
        vector<int> mine(in.begin(), in.end()); std::sort(mine.begin(), mine.end()); vector<uint64_t> quiet; string order; for (int k : mine) { auto& p = parts[(size_t)k]; string f = mods[(size_t)p.mod].src->rel; out.files.insert(f); if (!p.hash) continue; uint64_t h = p.hash ^ hash_bytes(f).a * 31; if (p.runs) order += std::to_string(h) + " "; else quiet.push_back(h); } std::sort(quiet.begin(), quiet.end()); for (auto h : quiet) order += std::to_string(h) + ","; out.parts = mine.size(); out.hash = hash_bytes(order).a; return out;
    }
private:
    bool give_if(int m, const string& name, const std::function<bool(int, const string&, int)>& give, int deep) { std::set<int> been; std::function<bool(int)> gives = [&](int x) -> bool { if (!been.insert(x).second) return false; auto& sh = shape[(size_t)x]; if (sh.whole || sh.loose || sh.gives.count(name)) return true; for (int t : sh.stars) if (gives(t)) return true; return false; }; return gives(m) && give(m, name, deep); }
};
