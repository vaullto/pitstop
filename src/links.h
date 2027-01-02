// Which function calls which, worked out from the text alone. To know what `cart->items().front().price()` calls,
// it follows the types: what cart was declared as, what items() returns, what that holds. That is enough for most
// code, and where it is not, the call is reported as a guess instead of as a fact.
#pragma once
#include "explore.h"

struct TypeRef { string name, outer; vector<TypeRef> args; int stars = 0; bool known() const { return !name.empty(); } };

struct Tok { char k; string_view s; };        // k: a word, 0 number, " text, S ::, M ->, L =>, else the character itself
inline vector<Tok> tokens(string_view c, bool sharp) {
    vector<Tok> v; v.reserve(c.size() / 4); size_t i = 0, n = c.size();
    while (i < n) {
        char x = c[i]; if (isspace((unsigned char)x)) { i++; continue; }
        size_t a = i; char y = i + 1 < n ? c[i + 1] : 0;
        if (isdigit((unsigned char)x)) { while (i < n && (name_char(c[i]) || (c[i] == '\'' && !sharp) || (c[i] == '.' && i + 1 < n && isdigit((unsigned char)c[i + 1])))) i++; v.push_back({'0', c.substr(a, i - a)}); continue; }
        if (x == '\'') { i++; v.push_back({'0', c.substr(a, 1)}); continue; }
        if (name_char(x)) { while (i < n && name_char(c[i])) i++; v.push_back({'a', c.substr(a, i - a)}); continue; }
        char k = x == ':' && y == ':' ? 'S' : x == '-' && y == '>' ? 'M' : sharp && x == '?' && y == '.' && !(i + 2 < n && isdigit((unsigned char)c[i + 2])) ? '.' : sharp && x == '=' && y == '>' ? 'L' : 0;
        i += k ? 2 : 1; v.push_back({k ? k : x, c.substr(a, i - a)});
    }
    return v;
}

class Links {
public:
    struct Input { const Source* src; const Item* item; int file; bool test; };     // one function; file: .h and .cc together
    std::vector<vector<int>> sure, maybe;       // for each function, the functions it calls

    Links(const vector<const Source*>& srcs, const vector<int>& file_of, const vector<Input>& in) : sure(in.size()), maybe(in.size()), fns(in) {
        std::unordered_map<const Item*, int> fn_of; for (size_t i = 0; i < in.size(); i++) fn_of[in[i].item] = (int)i;
        fn_cls.assign(in.size(), -1); projects(srcs, file_of); heads.assign(project.size() + 1, 1); for (size_t k = 0; k < srcs.size(); k++) if (!header(srcs[k]->rel)) heads[file_of[k]] = 0;
        for (size_t k = 0; k < srcs.size(); k++) types(*srcs[k], file_of[k]);
        for (size_t k = 0; k < srcs.size(); k++) members(*srcs[k], file_of[k], fn_of);
        for (size_t c = 0; c < cls.size(); c++) for (auto& b : cls[c].bases) { Here h{cls[c].file, cls[c].outer, cls[c].space}; int u = find_class(b, h); if (u >= 0 && u != (int)c) { cls[c].up.push_back(u); cls[u].down.push_back((int)c); } }
        for (int c = 0; c < (int)cls.size(); c++) for (auto& [n, v] : cls[c].methods) for (auto& m : v) if (!m.virt) for (int u : above(c)) if (auto i = cls[u].methods.find(n); i != cls[u].methods.end()) for (auto& q : i->second) if (q.virt || cls[u].face) { m.virt = true; }
        for (size_t k = 0; k < srcs.size(); k++) for (auto& i : srcs[k]->items) if (i.kind == Item::Other && !i.name.empty() && i.text.starts_with("#define") && macros.count(i.name)) { Body b(*this); auto got = b.macro(*srcs[k], i, file_of[k]); auto& m = macros[i.name]; for (auto& g : got) if (std::find(m.begin(), m.end(), g) == m.end()) m.push_back(g); }
        std::atomic<size_t> next{0}; vector<std::thread> t; size_t n = std::min<size_t>(8, std::max(1u, std::thread::hardware_concurrency()));
        auto work = [&] { Body b(*this); for (size_t i; (i = next.fetch_add(32)) < fns.size();) for (size_t k = i; k < std::min(i + 32, fns.size()); k++) b.read((int)k); };
        for (size_t k = 1; k < n && fns.size() > 400; k++) t.emplace_back(work);
        work(); for (auto& x : t) x.join();
    }
    int class_of(int fn) const { return fn_cls[fn]; }

private:
    struct Method { int fn = -1, owner = -1, project = 0; string name; TypeRef ret; vector<TypeRef> params; vector<string> names, generics; int lo = 0, hi = 0; bool fixed = false, hidden = false; bool virt = false, prop = false, ext = false, test = false; int file = -1; string space; };
    struct Cls {
        string name, space; int outer = -1, file = -1, project = 0; bool sharp = false, face = false, choice = false, local = false; vector<TypeRef> bases; vector<string> generics; vector<int> up, down;      // choice: an enum; local: of one .cpp
        std::unordered_map<string, TypeRef> vars, alias; std::unordered_map<string, vector<Method>> methods; std::unordered_map<string, int> inner;
    };
    struct Here { int file; int cls; string space; };       // where a name is used
    vector<Input> fns; vector<int> fn_cls; vector<Method> own; vector<Cls> cls; std::unordered_map<string, int> keys; std::unordered_map<string, vector<int>> named;
    std::unordered_map<string, vector<Method>> free, exts; std::unordered_map<string, vector<std::pair<int, string>>> by_method;
    std::unordered_map<string, TypeRef> file_vars, file_alias; std::unordered_map<string, vector<TypeRef>> any_var, any_alias; std::set<string> spaces; std::unordered_map<string, int> values; std::unordered_map<string, vector<std::pair<int, bool>>> macros; vector<int> project; vector<char> heads;
    std::unordered_map<const Item*, int> cls_of;

    static bool is(const std::set<string, std::less<>>& s, string_view w) { return s.find(w) != s.end(); }
    using Words = std::set<string, std::less<>>;
    static const Words& modifiers(bool sharp) {
        static const Words cpp = {"const", "volatile", "mutable", "static", "inline", "constexpr", "consteval", "constinit", "virtual", "extern", "explicit", "friend", "typename", "struct", "class", "enum", "union", "register", "thread_local", "public", "private", "protected", "override", "new", "this", "using"}, cs = {"const", "volatile", "static", "virtual", "extern", "explicit", "implicit", "struct", "class", "enum", "public", "private", "protected", "internal", "readonly", "sealed", "abstract", "override", "partial", "async", "unsafe", "new", "ref", "out", "in", "params", "scoped", "required", "event", "fixed", "file", "delegate", "this", "using", "await"}; return sharp ? cs : cpp;
    }
    static const Words& builtin() { static const Words w = {"int", "char", "bool", "float", "double", "void", "long", "short", "unsigned", "signed", "size_t", "string", "object", "decimal", "byte", "sbyte", "uint", "ulong", "ushort", "nint", "nuint", "dynamic", "wchar_t", "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t", "intptr_t", "uintptr_t", "ptrdiff_t", "auto", "var"}; return w; }
    static const Words& flow(bool sharp) {
        static const Words cpp = {"return", "else", "do", "throw", "case", "goto", "co_return", "co_yield", "if", "while", "for", "switch", "catch", "try", "default", "break", "continue", "and", "or", "not", "xor", "template", "true", "false", "nullptr", "delete", "asm"}, cs = {"return", "else", "do", "throw", "case", "goto", "yield", "if", "while", "for", "foreach", "switch", "catch", "try", "finally", "default", "break", "continue", "lock", "checked", "unchecked", "when", "where", "and", "or", "not", "select", "orderby", "descending", "ascending", "into", "let", "group", "by", "on", "equals", "join", "true", "false", "null", "stackalloc", "with"}; return sharp ? cs : cpp;
    }
    static bool holds_pointer(const string& n) { static const Words w = {"unique_ptr", "shared_ptr", "weak_ptr", "scoped_refptr", "RefPtr", "ComPtr", "CComPtr", "optional", "intrusive_ptr", "reference_wrapper", "QPointer", "QSharedPointer", "QScopedPointer", "TSharedPtr", "TUniquePtr", "iterator", "const_iterator", "scoped_ptr", "ClosureOnce"}; return is(w, n); }
    static bool holds_pairs(const string& n) { static const Words w = {"map", "unordered_map", "multimap", "unordered_multimap", "flat_hash_map", "node_hash_map", "btree_map", "flat_map", "QMap", "QHash", "Dictionary", "IDictionary", "IReadOnlyDictionary", "ConcurrentDictionary", "SortedDictionary", "SortedList", "ImmutableDictionary", "FrozenDictionary"}; return is(w, n); }
    static bool holds_many(const string& n) { static const Words w = {"[]", "vector", "list", "deque", "set", "multiset", "unordered_set", "array", "span", "Span", "initializer_list", "forward_list", "queue", "stack", "priority_queue", "InlinedVector", "FixedArray", "flat_hash_set", "btree_set", "QList", "QVector", "ImVector", "TArray", "List", "IList", "IEnumerable", "ICollection", "IReadOnlyList", "IReadOnlyCollection", "HashSet", "ISet", "SortedSet", "Queue", "Stack", "ObservableCollection", "Collection", "ConcurrentBag", "ConcurrentQueue", "ConcurrentStack", "BlockingCollection", "LinkedList", "ImmutableArray", "ImmutableList", "ReadOnlySpan", "Memory", "ReadOnlyMemory", "ArraySegment", "IAsyncEnumerable", "IQueryable", "IOrderedEnumerable", "ReadOnlyCollection", "ConcurrentHashSet"}; return is(w, n); }

    // ---------------------------------------------------------------- reading types
    struct Reader {
        const vector<Tok>& t; bool sharp; int n;
        Reader(const vector<Tok>& v, bool s) : t(v), sharp(s), n((int)v.size()) {}
        char k(int i) const { return i >= 0 && i < n ? t[i].k : 0; }
        string_view w(int i) const { return i >= 0 && i < n ? t[i].s : string_view(); }
        // After Foo< at i, where the > is; -1 when it is a comparison.
        int angle(int i) const {
            int d = 0, round = 0;
            for (int j = i; j < n && j < i + 160; j++) switch (k(j)) {
                case '<': d++; break;
                case '>': if (round == 0 && --d == 0) return j; break;
                case '(': case '[': round++; break;
                case ')': case ']': if (--round < 0) return -1; break;
                case '&': case '*': if (char q = k(j + 1); q == '0' || q == '"' || (q == 'a' && w(j + 1) != "const" && round == 0) || (q == '(' && round == 0)) return -1; break;
                case 'a': case '0': case ',': case 'S': case '.': case '?': case ':': break;
                case '-': case '\'': case '"': if (d == 0) return -1; break;
                default: if (round == 0) return -1;
            }
            return -1;
        }
        vector<string> letters(int a, int e) const {       // <class K, typename V = int> gives K and V
            vector<string> r; string last; int d = 0; bool done = false; for (int j = a + 1; j <= e; j++) { char c = k(j); if (c == '<' || c == '(') d++; else if (c == ')' || (c == '>' && j < e)) d--; if (d == 0 && (c == ',' || j == e)) { if (!last.empty()) r.push_back(last); last.clear(); done = false; } else if (d == 0 && c == '=') done = true; else if (d == 0 && c == 'a' && !done) last = string(w(j)); } return r;
        }
        bool type(int& i, TypeRef& r) const {
            int j = i; r = {}; bool number = false;
            for (;; j++) { if (k(j) == 'S') continue; if (k(j) != 'a') break; auto x = w(j); if (x == "unsigned" || x == "signed" || x == "long" || x == "short") { number = true; continue; } if (x == "const" || x == "volatile" || x == "typename" || x == "struct" || x == "class" || x == "enum" || x == "readonly" || x == "ref" || x == "out" || x == "in" || x == "params" || x == "scoped" || x == "this") continue; break; }
            if (sharp && k(j) == '(') {     // (int a, Foo b)
                int d = 0, e = j; for (; e < n; e++) { if (k(e) == '(') d++; else if (k(e) == ')' && --d == 0) break; } if (e >= n || k(e - 1) == '(') return false;
                r.name = "()"; j = e + 1;
            } else if (number && (k(j) != 'a' || !is(builtin(), w(j)))) r.name = "int";
            else {
                if (k(j) != 'a' || is(flow(sharp), w(j)) || w(j) == "new" || w(j) == "operator") return false;
                for (;;) {
                    string x(w(j++)); vector<TypeRef> args;
                    if (k(j) == '<') if (int e = angle(j); e > 0) { for (int a = j + 1; a < e;) { TypeRef q; int b = a; if (!type(b, q) || b > e) q = {}; args.push_back(q); int d = 0; for (; a < e; a++) { char c = k(a); if (c == '<' || c == '(' || c == '[') d++; else if (c == '>' || c == ')' || c == ']') d--; else if (c == ',' && d == 0) break; } a++; } j = e + 1; }
                    if ((k(j) == 'S' || (sharp && k(j) == '.')) && k(j + 1) == 'a') { r.outer += (r.outer.empty() ? "" : "::") + x; j++; if (w(j) == "template") j++; continue; }
                    r.name = x; r.args = args; break;
                }
            }
            for (;;) {
                if (k(j) == '*' || k(j) == '&' || (k(j) == 'a' && (w(j) == "const" || w(j) == "volatile"))) { r.stars += k(j) == '*'; j++; continue; }
                if (sharp && k(j) == '?' && k(j + 1) != '?') { j++; continue; }
                if (sharp && k(j) == '[') { int e = j + 1; while (k(e) == ',') e++; if (k(e) == ']') { TypeRef q; q.name = "[]"; q.args = {r}; r = q; j = e + 1; continue; } }
                break;
            }
            i = j; return true;
        }
        // "static const Foo* bar_ = ..." gives Foo and bar_; the position after the name comes back in i
        bool variable(int& i, TypeRef& r, string& name) const {
            int j = i; while (k(j) == 'a' && (is(modifiers(sharp), w(j)) || (k(j + 1) == 'a' && k(j + 2) == 'a' && caps(w(j))))) j++;
            if (k(j) == '[' && k(j + 1) == '[') { int d = 0; for (; j < n; j++) { if (k(j) == '[') d++; else if (k(j) == ']' && --d == 0) { j++; break; } } }
            if (!type(j, r) || k(j) != 'a') return false;
            name = string(w(j)); i = j + 1; return true;
        }
        static bool caps(string_view x) { bool up = false; for (char c : x) { if (islower((unsigned char)c)) return false; up = up || isupper((unsigned char)c); } return up && x.size() > 2; }
    };
    // What stands before the name of a function, and between its brackets.
    static Method signature(const Item& it, bool sharp) {
        Method m; static const string none; const string& text = it.text; auto t = tokens(text, sharp); Reader r(t, sharp); string last = Source::last(it.name); int p = -1, n = r.n, a = 0;
        if (r.w(0) == "template") { int e = r.angle(1); a = e > 0 ? e + 1 : 0; if (e > 0) m.generics = r.letters(1, e); }
        bool op = has(last, "operator"); int d = 0; if (sharp) for (size_t q = text.find(last); q != text.npos; q = text.find(last, q + 1)) if (q > 1 && text[q - 1] == '.' && (name_char(text[q - 2]) || text[q - 2] == '>')) { size_t e = q + last.size(); if (e >= text.size() || text[e] == '(' || text[e] == '<' || text[e] == ' ') m.hidden = text.find('(') >= q; break; }
        for (int i = a; i < n; i++) { char c = r.k(i); if (c == '<') { int e = r.angle(i); if (e > 0) { i = e; continue; } } if (c == '(' && d == 0 && i && (op ? true : r.w(i - 1) == last || (r.k(i - 1) == '>' && i > 1) || r.w(i - 1) == last.substr(last[0] == '~' ? 1 : 0))) { if (op && r.w(i - 1) == "operator") { i++; continue; } p = i; break; } if (c == '(' || c == '[') d++; else if (c == ')' || c == ']') d--; }
        for (int i = 0; i < (p < 0 ? n : p); i++) if (auto w = r.w(i); w == "virtual" || w == "override" || w == "abstract") m.virt = true; else if (w == "static") m.fixed = true;
        int i = a; while (i < n && r.k(i) == 'a' && (is(modifiers(sharp), r.w(i)) || (r.k(i + 1) == 'a' && (r.k(i + 2) == 'a' || r.k(i + 2) == '<') && Reader::caps(r.w(i)) && !is(builtin(), r.w(i))))) i++;
        if (r.k(i) == '[') { int e = 0; for (; i < n; i++) { if (r.k(i) == '[') e++; else if (r.k(i) == ']' && --e == 0) { i++; break; } } }
        if (!op && !(r.k(i) == 'a' && r.k(i + 1) == '(' ) && r.k(i) != '~') { TypeRef x; int j = i; if (r.type(j, x) && (p < 0 || j < p)) m.ret = x; }
        if (p < 0) { m.prop = true; return m; }
        if (sharp && p > 1 && r.k(p - 1) == '>') { int q = p - 1, z = 0; for (; q > 0; q--) { if (r.k(q) == '>') z++; else if (r.k(q) == '<' && --z == 0) break; } m.generics = r.letters(q, p - 1); }
        d = 0; int e = p; for (; e < n; e++) { char c = r.k(e); if (c == '(' || c == '[' || c == '{') d++; else if ((c == ')' || c == ']' || c == '}') && --d == 0) break; }
        for (int j = p + 1; j < e;) {
            if (r.w(j) == "this") m.ext = true;
            bool many = r.w(j) == "params"; while (r.k(j) == '[') { int q = 0; for (; j < e; j++) { if (r.k(j) == '[') q++; else if (r.k(j) == ']' && --q == 0) { j++; break; } } }
            TypeRef x; string nm; int b = j; if (!r.variable(b, x, nm)) { nm = ""; b = j; if (!r.type(b, x)) x = {}; } else if (!sharp && r.k(b) == '[') x.stars++;
            int q = j, z = 0; bool def = false, dots = false; for (; q < e; q++) { char c = r.k(q); if (c == '<') { int g = r.angle(q); if (g > 0 && !def) { q = g; continue; } } if (c == '(' || c == '[' || c == '{') z++; else if (c == ')' || c == ']' || c == '}') z--; else if (c == ',' && z == 0) break; else if (c == '=' && z == 0) def = true; else if (c == '.' && r.k(q + 1) == '.') dots = true; }
            if (x.name == "void" && nm.empty() && m.params.empty() && q >= e) break;
            m.params.push_back(x); m.names.push_back(nm); m.hi = many || dots ? 99 : m.hi >= 99 ? 99 : m.hi + 1; if (!def && !many && !dots) m.lo = (int)m.params.size();
            j = q + 1;
        }
        for (int j = e + 1; j < n; j++) { auto w = r.w(j); if (w == "override" || w == "final") m.virt = true; if (r.k(j) == 'M' && m.ret.name == "auto") { TypeRef x; int b = j + 1; if (r.type(b, x)) m.ret = x; } if (r.k(j) == ':') break; }
        return m;
    }

    static bool alike(const Method& a, const Method& b) { return a.params.size() == b.params.size() && std::equal(a.params.begin(), a.params.end(), b.params.begin(), [](auto& x, auto& y) { return x.name == y.name && x.args.size() == y.args.size(); }); }

    // ---------------------------------------------------------------- what the project defines
    static bool header(const string& rel) { string e = lower(fs::path(rel).extension().string()); return e != ".c" && e != ".cc" && e != ".cpp" && e != ".cxx"; }
    // C#: the same class may be in two projects, one of them for tests. A file belongs to the .csproj nearest above it.
    void projects(const vector<const Source*>& srcs, const vector<int>& file_of) {
        int files = 0; for (int f : file_of) files = std::max(files, f + 1); project.assign(files, 0); std::map<string, int> at;
        std::function<int(const fs::path&, int)> of = [&](const fs::path& d, int deep) -> int {
            if (auto i = at.find(slashes(d.string())); i != at.end()) return i->second; std::error_code e; int r = 0; for (fs::directory_iterator i(d, e), z; !e && i != z; i.increment(e)) if (i->path().extension() == ".csproj") { r = (int)at.size() + 1; break; }
            if (!r && deep > 0 && d.has_parent_path() && d.parent_path() != d) r = of(d.parent_path(), deep - 1); at[slashes(d.string())] = r; return r;
        };
        for (size_t k = 0; k < srcs.size(); k++) if (srcs[k]->sharp() && !srcs[k]->path.empty()) project[file_of[k]] = of(srcs[k]->path.parent_path(), (int)std::count(srcs[k]->rel.begin(), srcs[k]->rel.end(), '/'));
    }
    void types(const Source& f, int file) {
        bool sharp = is_sharp(f.path), head = header(f.rel);
        for (auto& i : f.items) {
            if (i.kind != Item::Type || i.name.empty()) continue;
            string name = Source::last(i.name); int outer = i.parent >= 0 ? cls_at(&f.items[i.parent]) : -1;
            if (outer < 0 && i.name.size() > name.size() + 2) { Here h{file, -1, i.space}; TypeRef o; o.name = Source::last(i.name.substr(0, i.name.size() - name.size() - 2)); outer = find_class(o, h); }
            vector<string> letters; size_t a = i.text.find(name); for (; a != i.text.npos; a = i.text.find(name, a + 1)) if ((!a || !name_char(i.text[a - 1])) && !name_char(a + name.size() < i.text.size() ? i.text[a + name.size()] : ' ')) break;
            if (sharp ? a != i.text.npos && i.text.compare(a + name.size(), 1, "<") == 0 : i.text.starts_with("template")) { string g = sharp ? i.text.substr(a + name.size()) : i.text.substr(8); auto t = tokens(g, sharp); Reader r(t, sharp); if (int e = r.angle(0); e > 0) letters = r.letters(0, e); }
            bool local = !sharp && !(head && i.space != "-"); int pro = project[file];
            string key = (outer >= 0 ? std::to_string(outer) + "/" : i.space + "|") + name + (sharp ? "`" + std::to_string(letters.size()) + "@" + std::to_string(pro) : local ? "@" + std::to_string(file) : "");
            auto [it, fresh] = keys.insert({key, (int)cls.size()}); int c = it->second;
            if (fresh) { cls.emplace_back(); auto& x = cls[c]; x.name = name; x.space = i.space; x.outer = outer; x.file = file; x.sharp = sharp; x.project = pro; x.local = local; x.generics = letters; named[name].push_back(c); if (outer >= 0) cls[outer].inner.insert({name, c}); if (!i.space.empty()) for (auto& p : split(i.space, sharp ? '.' : ':')) if (!p.empty()) spaces.insert(p); }
            cls_of[&i] = c; auto& x = cls[c]; if (string before = i.text.substr(0, a); has(before, "interface")) x.face = true; else if (has(before, "enum")) x.choice = true;
            if (x.choice && !sharp) {        // enum Color { Red, Green = 4 }: what Red is
                size_t b = f.starts[i.line - 1], e = i.end < (int)f.starts.size() ? f.starts[i.end] : f.code.size(); b = std::min(f.code.find('{', b), e); auto t = tokens(string_view(f.code).substr(b, e - b), false);
                for (size_t j = 1; j < t.size(); j++) { if (t[j].k == '#') { while (j + 1 < t.size() && f.code.find('\n', t[j].s.data() - f.code.data()) > size_t(t[j + 1].s.data() - f.code.data())) j++; continue; } if (t[j].k == 'a') values.insert({string(t[j].s), c}); int d = 0; while (j < t.size() && !(d == 0 && (t[j].k == ',' || t[j].k == '}')) && t[j].k != '#') { if (t[j].k == '(') d++; else if (t[j].k == ')') d--; j++; } if (j < t.size() && t[j].k == '#') j--; }
            }
            size_t colon = i.text.npos; int d = 0; for (size_t p = 0; p < i.text.size(); p++) { char q = i.text[p]; if (q == '(' || q == '<') d++; else if (q == ')' || q == '>') d--; else if (q == ':' && d <= 0 && (p + 1 >= i.text.size() || i.text[p + 1] != ':') && (!p || i.text[p - 1] != ':')) { colon = p; break; } }
            if (colon != i.text.npos) {
                string b = i.text.substr(colon + 1); if (size_t w = b.find(" where "); sharp && w != b.npos) b.resize(w);
                auto t = tokens(b, sharp); Reader r(t, sharp); for (int j = 0; j < r.n;) { while (r.k(j) == 'a' && (is(modifiers(sharp), r.w(j)))) j++; TypeRef y; if (!r.type(j, y)) { j++; continue; } if (y.known()) x.bases.push_back(y); while (j < r.n && r.k(j) != ',') j++; j++; }
            }
            if (sharp) if (size_t p = i.text.find('('); a != i.text.npos && p != i.text.npos && p > a && (colon == i.text.npos || p < colon)) { Item h; h.kind = Item::Function; h.name = name; h.text = i.text.substr(a, colon == i.text.npos ? colon : colon - a); Method m = signature(h, true); for (size_t k = 0; k < m.names.size(); k++) if (!m.names[k].empty()) x.vars[m.names[k]] = m.params[k]; }        // record Point(int X, int Y)
        }
    }
    int cls_at(const Item* i) const { auto c = cls_of.find(i); return c == cls_of.end() ? -1 : c->second; }
    void members(const Source& f, int file, const std::unordered_map<const Item*, int>& fn_of) {
        bool sharp = is_sharp(f.path); string at = std::to_string(file) + "|"; if (own.empty()) own.resize(fns.size());
        for (auto& i : f.items) {
            int c = i.parent >= 0 ? cls_at(&f.items[i.parent]) : -1;
            if (i.kind == Item::Other) {
                if (i.text.starts_with("#define")) { if (i.text.size() > 8 + i.name.size() && i.text[8 + i.name.size()] == '(') macros[i.name]; continue; }
                bool use = i.text.starts_with("using "), def = i.text.starts_with("typedef "); string text = i.text; if (size_t z = text.rfind(" /"); z != text.npos && text.substr(z + 2) == i.name) text.resize(z);
                auto t = tokens(text, sharp); Reader r(t, sharp); TypeRef x; string nm; int j = use || def ? 1 : 0;
                if (use) { while (j < r.n && r.k(j) != '=') j++; j++; if (r.w(j) == "typename") j++; if (!r.type(j, x)) continue; nm = i.name; if (c >= 0) cls[c].alias[nm] = x; else { file_alias[at + nm] = x; any_alias[nm].push_back(x); } continue; }
                if (def) { if (!r.type(j, x)) continue; nm = i.name.empty() ? string(r.w(r.n - 1)) : i.name; if (c >= 0) cls[c].alias[nm] = x; else { file_alias[at + nm] = x; any_alias[nm].push_back(x); } continue; }
                if (!r.variable(j, x, nm)) continue; if (!sharp && r.k(j) == '[') x.stars++;
                auto put = [&](const string& name) { if (c >= 0) cls[c].vars[name] = x; else { file_vars[at + name] = x; any_var[name].push_back(x); } };
                put(nm); if (!i.name.empty()) put(i.name);
                for (; j < r.n; j++) { char q = r.k(j); if (q == '(' || q == '{' || q == '[') { int d = 0; for (; j < r.n; j++) { char g = r.k(j); if (g == '(' || g == '{' || g == '[') d++; else if ((g == ')' || g == '}' || g == ']') && --d == 0) break; } continue; } if (q == ',') { int b = j + 1; while (r.k(b) == '*' || r.k(b) == '&') b++; if (r.k(b) == 'a') put(string(r.w(b))); } }
                continue;
            }
            if (i.kind != Item::Function && i.kind != Item::Declaration) continue;
            auto fi = fn_of.find(&i); Method m = signature(i, sharp); m.file = file; m.space = i.space; if (i.kind == Item::Function) m.fn = fi == fn_of.end() ? -1 : fi->second; m.test = m.fn >= 0 && fns[m.fn].test;
            string last = Source::last(i.name); if (c < 0 && i.name.size() > last.size() + 2) { Here h{file, -1, i.space}; TypeRef o; string q = i.name.substr(0, i.name.size() - last.size() - 2); o.name = Source::last(q); if (q.size() > o.name.size() + 2) o.outer = q.substr(0, q.size() - o.name.size() - 2); c = find_class(o, h); if (c < 0) { m.space = o.name; spaces.insert(o.name); } }
            if (m.fn >= 0) { fn_cls[m.fn] = c; own[m.fn] = m; }
            m.owner = c; m.name = last; m.project = project[file]; if (m.ext && sharp) exts[last].push_back(m);
            if (c < 0) { free[last].push_back(m); continue; }
            if (cls[c].face && i.kind == Item::Declaration) m.virt = true;
            if (m.prop) cls[c].vars[last] = m.ret;
            auto& v = cls[c].methods[last]; bool done = false;
            auto same = [](const Method& a, const Method& b) { return a.params.size() == b.params.size() && std::equal(a.params.begin(), a.params.end(), b.params.begin(), [](auto& x, auto& y) { return x.name == y.name; }); };
            if (m.fn >= 0 && (sharp || i.name.size() > last.size() || i.parent < 0)) {      // declared in the class, written outside of it
                for (int pass = 0; pass < 2 && !done; pass++) for (auto& q : v) if (q.fn < 0 && (pass ? q.params.size() == m.params.size() : same(q, m))) { q.fn = m.fn; q.file = m.file; if (!q.ret.known()) q.ret = m.ret; q.test = m.test; own[m.fn].virt = q.virt = q.virt || m.virt; done = true; break; }
            } else if (m.fn < 0 && !sharp) {        // the other way round
                for (auto& q : v) if (q.fn >= 0 && same(q, m)) { q.lo = std::min(q.lo, m.lo); own[q.fn].virt = q.virt = q.virt || m.virt; done = true; break; }
            }
            if (!done) v.push_back(m);
        }
    }

    // ---------------------------------------------------------------- what a name means at some place
    vector<int> above(int c) const { vector<int> r, todo = {c}; for (size_t i = 0; i < todo.size() && i < 64; i++) for (int u : cls[todo[i]].up) if (std::find(todo.begin(), todo.end(), u) == todo.end()) { todo.push_back(u); r.push_back(u); } return r; }
    vector<int> below(int c) const { vector<int> r, todo = {c}; for (size_t i = 0; i < todo.size() && i < 400; i++) for (int u : cls[todo[i]].down) if (std::find(todo.begin(), todo.end(), u) == todo.end()) { todo.push_back(u); r.push_back(u); } return r; }
    // The class itself, what it inherits, and the classes around it.
    template <class F> bool around(int c, F f) const { for (int o = c, n = 0; o >= 0 && n < 12; o = cls[o].outer, n++) { if (f(o)) return true; for (int u : above(o)) if (f(u)) return true; } return false; }
    TypeRef plain(TypeRef t, const Here& h, int deep = 0) const {       // without the names that stand for other types
        if (deep > 6 || !t.known()) return t; const TypeRef* to = nullptr;
        if (t.outer.empty()) {
            around(h.cls, [&](int o) { auto a = cls[o].alias.find(t.name); if (a == cls[o].alias.end()) return false; to = &a->second; return true; });
            if (!to) if (auto a = file_alias.find(std::to_string(h.file) + "|" + t.name); a != file_alias.end()) to = &a->second;
        } else { TypeRef o; o.name = Source::last(t.outer); if (t.outer.size() > o.name.size() + 2) o.outer = t.outer.substr(0, t.outer.size() - o.name.size() - 2); if (int c = find_class(o, h, deep + 1); c >= 0) around(c, [&](int q) { auto a = cls[q].alias.find(t.name); if (a == cls[q].alias.end()) return false; to = &a->second; return true; }); }
        if (!to && !named.count(t.name)) if (auto a = any_alias.find(t.name); a != any_alias.end()) to = &a->second[0];
        if (!to || (to->name == t.name && to->outer == t.outer)) return t;
        TypeRef r = *to; if (r.args.empty()) r.args = t.args; return plain(r, h, deep + 1);
    }
    int find_class(const TypeRef& t0, const Here& h, int deep = 0) const {
        if (deep > 6) return -1; TypeRef t = t0; if (!t.known()) return -1;
        if (!t.outer.empty() && t.outer != "std") {
            TypeRef o; o.name = Source::last(t.outer); if (t.outer.size() > o.name.size() + 2) o.outer = t.outer.substr(0, t.outer.size() - o.name.size() - 2);
            o = plain(o, h, deep + 1);
            if (int c = find_class(o, h, deep + 1); c >= 0) { int r = -1; around(c, [&](int q) { auto a = cls[q].inner.find(t.name); if (a == cls[q].inner.end()) { if (auto l = cls[q].alias.find(t.name); l != cls[q].alias.end()) { Here in{cls[q].file, q, cls[q].space}; r = find_class(plain(l->second, in, deep + 1), in, deep + 1); return true; } return false; } r = a->second; return true; }); return r; }
        }
        if (t.outer == "std") return -1;
        auto n = named.find(t.name); if (n == named.end()) return -1; int best = -1, top = -1; bool tie = false;
        for (int c : n->second) {
            int s = 0; auto& x = cls[c]; bool near = false;
            if (x.outer >= 0) { around(h.cls, [&](int o) { near = near || o == x.outer; return near; }); s = near ? 90 : t.outer.empty() ? -20 : 0; }
            if (x.sharp && x.generics.size() != t.args.size()) s -= t.args.empty() && deep == 0 ? 30 : 60; if (x.sharp && h.file >= 0 && x.project == project[h.file]) s += 15; if (x.local && x.file != h.file) s -= 30;
            if (x.file == h.file) s += 40; if (x.space == h.space) s += 20; else if (!h.space.empty() && !x.space.empty() && (h.space.starts_with(x.space) || x.space.starts_with(h.space))) s += 10;
            if (x.space == "-" && x.file != h.file) continue;
            if (!t.outer.empty()) s += has(x.space, t.outer) ? 50 : -10;
            if (s > top) { top = s; best = c; tie = false; } else if (s == top) tie = true;
        }
        return tie ? -2 - best : best;       // -2 and below: several fit equally well
    }

    struct Val { TypeRef t, gives; int cls = -1; char back = 0; bool type = false, space = false; bool known() const { return cls >= 0 || t.known(); } };      // gives, back: what a lambda returns, and whether: v nothing, x something
    Val value(const TypeRef& t, const Here& h) const { Val v; v.t = plain(t, h); v.cls = find_class(v.t, h); if (v.cls < -1) { v.cls = -1; v.t = {}; } return v; }
    int project_of(int file) const { return file >= 0 ? project[file] : 0; }
    Here place(int c) const { return {cls[c].file, c, cls[c].space}; }

    // What T, TResult and the like stand for.
    using Bound = std::map<string, TypeRef>;
    static TypeRef filled(const TypeRef& t, const Bound& b, int deep = 0) { if (b.empty() || deep > 8) return t; if (t.outer.empty() && t.args.empty()) if (auto i = b.find(t.name); i != b.end()) { TypeRef r = i->second; r.stars += t.stars; return r; } TypeRef r = t; for (auto& a : r.args) a = filled(a, b, deep + 1); return r; }
    Bound bound(int c, const TypeRef& t) const { Bound b; if (c >= 0) for (size_t k = 0; k < cls[c].generics.size() && k < t.args.size(); k++) b[cls[c].generics[k]] = t.args[k]; return b; }
    // Foo : Base<int> seen as its Base
    bool seen_as(int c, const TypeRef& t, const string& name, TypeRef& r, int deep = 0) const {
        if (c < 0 || deep > 8) return false; if (cls[c].name == name) { r = t; return true; } Bound b = bound(c, t);
        for (auto& q : cls[c].bases) { TypeRef f = filled(q, b); if (f.name == name) { r = f; return true; } if (int u = find_class(f, place(c)); u >= 0 && u != c && seen_as(u, f, name, r, deep + 1)) return true; } return false;
    }
    void bind(const TypeRef& p, const TypeRef& a, int c, const vector<string>& g, Bound& b, int deep = 0) const {
        if (g.empty() || !a.known() || deep > 6 || a.name == "?" || a.name == "@" || a.name == "lambda" || a.name == "function") return;
        if (p.outer.empty() && p.args.empty()) { if (std::find(g.begin(), g.end(), p.name) != g.end()) { TypeRef x = a; if (x.name == "\"") x.name = "string"; else if (x.name == "0") x.name = "int"; else if (x.name == "0.") x.name = "double"; x.stars = std::max(0, x.stars - p.stars); b.insert({p.name, x}); } return; }
        TypeRef x = a; if (p.name != a.name && !(holds_many(p.name) && holds_many(a.name)) && !seen_as(c, a, p.name, x)) return;
        for (size_t k = 0; k < p.args.size() && k < x.args.size(); k++) bind(p.args[k], x.args[k], -1, g, b, deep + 1);
    }

    // ---------------------------------------------------------------- one function after the other
    struct Body {
        const Links& L; explicit Body(const Links& l) : L(l) {}
        vector<Tok> t; vector<int> mate; int i = 0, me = 0, deep = 0, steps = 0, most = 0; bool sharp = false, test = false; Here h; std::unordered_map<string, Val> vars; vector<int>*sure = nullptr, *maybe = nullptr;
        vector<Val> gets;       // what the next lambda receives
        Val wanted, mine, out_type; Val* lambda = nullptr;       // what new() makes, what this function returns, what "out var" becomes, the lambda we are in
        char k(int j) const { return j >= 0 && j < (int)t.size() ? t[j].k : 0; }
        string_view w(int j) const { return j >= 0 && j < (int)t.size() ? t[j].s : string_view(); }

        void read(int fn) {
            auto& in = L.fns[fn]; const Source& f = *in.src; const Item& it = *in.item; me = fn; test = in.test; sharp = is_sharp(f.path); h = {in.file, L.fn_cls[fn], it.space}; sure = const_cast<vector<int>*>(&L.sure[fn]); maybe = const_cast<vector<int>*>(&L.maybe[fn]); vars.clear(); gets.clear(); wanted = mine = out_type = {}; lambda = nullptr; deep = steps = 0;
            size_t b = f.starts[it.line - 1], e = it.end < (int)f.starts.size() ? f.starts[it.end] : f.code.size();
            if (it.line == it.end) for (size_t p = f.code.find(Source::last(it.name), b); p < e; p = f.code.find(Source::last(it.name), p + 1)) {       // several on one line: only its own part
                size_t z = p + Source::last(it.name).size(); if ((p && name_char(f.code[p - 1])) || (z < e && name_char(f.code[z]))) continue; size_t q = f.code.find_first_not_of(" ", z); if (q >= e || !strchr("({<=", f.code[q])) continue;
                int d = 0; for (; q < e; q++) { char c = f.code[q]; if (c == '(' || c == '{' || c == '[') d++; else if (c == ')' || c == ']') d--; else if (c == '}') { if (--d <= 0) { q++; break; } } else if (c == ';' && d == 0) { q++; break; } } b = p; e = q; break;
            }
            t = tokens(string_view(f.code).substr(b, e - b), sharp); pair_up(); int n = (int)t.size();
            // The name, its parameters, then the code
            string last = Source::last(it.name); int p = -1; const Method& m = L.own[fn];
            if (h.cls < 0) { if (size_t d = it.name.rfind("::"); d != it.name.npos) h.space = Source::last(it.name.substr(0, d)); if (it.name.starts_with("TEST") || it.name.starts_with("TYPED_TEST")) { int j = 0; while (j < n && k(j) != '(') j++; TypeRef x; x.name = string(w(j + 1)); h.cls = std::max(-1, L.find_class(x, h)); i = j < n && mate[j] > 0 && mate[j] < n ? mate[j] + 1 : 0; code(n); return; } }
            if (it.text == "top-level statements") { i = 0; code(n); return; }
            if (!m.prop) { bool op = has(last, "operator"); for (int j = 0; j < n && p < 0; j++) if (k(j) == '(' && (op ? j && w(j - 1) != "operator" && std::any_of(t.begin(), t.begin() + j, [](auto& x) { return x.s == "operator"; }) : w(j - 1) == last || (!last.empty() && last[0] == '~' && w(j - 1) == string_view(last).substr(1)) || (k(j - 1) == '>' && sharp))) p = j; else if (k(j) == '[' && sharp && mate[j] > j) j = mate[j]; }
            for (size_t q = 0; q < m.names.size(); q++) if (!m.names[q].empty()) vars[m.names[q]] = val(m.params[q]);
            if (p >= 0 && mate[p] > p && mate[p] < n) i = mate[p] + 1; else { i = 0; while (i < n && k(i) != '{' && k(i) != 'L') i++; }
            mine = val(m.ret); for (size_t q = i; (int)q < n && k((int)q) != '{' && k((int)q) != 'L'; q++) {} if (std::any_of(t.begin(), t.begin() + std::max(0, std::min(i, n)), [](auto& x) { return x.s == "async"; })) mine = task(mine);
            if (sharp && h.cls >= 0) vars["value"] = mine;
            code(n);
        }
        // #define CHECK_OK(x) EXPECT_TRUE(IsOk(x)): who uses it calls IsOk
        vector<std::pair<int, bool>> macro(const Source& f, const Item& it, int file) {
            vector<int> yes, no; sure = &yes; maybe = &no; me = -1; test = true; h = {file, -1, it.space}; size_t b = f.starts[it.line - 1], e = it.end < (int)f.starts.size() ? f.starts[it.end] : f.code.size(); if (e - b > 4000) return {};
            string c = f.code.substr(b, e - b); std::replace(c.begin(), c.end(), '\\', ' '); size_t p = c.find(it.name); p = p == c.npos ? p : c.find(')', p); if (p == c.npos) return {};
            t = tokens(string_view(c).substr(p + 1), false); pair_up(); code((int)t.size()); vector<std::pair<int, bool>> r; for (int x : yes) r.push_back({x, true}); for (int x : no) r.push_back({x, false}); return r;
        }
        void pair_up() {
            int n = (int)t.size(); most = 2000 + n * 12; mate.assign(n, -1); vector<int> open;
            for (int j = 0; j < n; j++) { char c = t[j].k; if (c == '(' || c == '[' || c == '{') open.push_back(j); else if (c == ')' || c == ']' || c == '}') { char o = c == ')' ? '(' : c == ']' ? '[' : '{'; while (!open.empty() && t[open.back()].k != o) open.pop_back(); if (!open.empty()) { mate[open.back()] = j; mate[j] = open.back(); open.pop_back(); } } }
            for (int j : open) mate[j] = n;      // never closed
        }
        // Code that is half written has brackets that fit nothing. Whatever they make of it, every step goes forward, and there is an end to the steps.
        void on(int was) { if (i <= was) i = was + 1; }
        void past(int e) { i = std::max(i, std::min(e + 1, (int)t.size())); }
        void code(int end) { while (i < end) { int was = i; expr(end, false); on(was); } }

        // ------------------------------------------------------------ links
        void link(int fn, bool good) { if (fn < 0 || fn == me) return; auto& v = good ? *sure : *maybe; if (std::find(v.begin(), v.end(), fn) == v.end()) v.push_back(fn); }
        static bool real(string_view x) { return x.size() > 1 && !(x[1] == 'x' || x[1] == 'X') && (x.find('.') != x.npos || x.back() == 'f' || x.back() == 'd' || x.back() == 'm'); }
        static bool real_type(const string& n) { return n == "float" || n == "double" || n == "decimal"; }
        static bool text_type(const string& n) { static const Words x = {"string", "string_view", "char", "Slice", "StringRef", "StringPiece", "QString", "CString", "ReadOnlySpan", "String", "str", "FormattableString"}; return is(x, n); }
        static bool number_type(const string& n) { static const Words x = {"int", "long", "uint", "size_t", "double", "float", "int32_t", "int64_t", "uint32_t", "uint64_t", "short", "byte", "decimal", "unsigned", "ulong", "uint8_t", "int8_t", "int16_t", "uint16_t", "ushort", "sbyte", "ImGuiID", "ImU32", "nint", "DWORD", "UINT", "Int32", "Int64", "Double", "ptrdiff_t"}; return is(x, n); }
        static bool call_type(const string& n) { static const Words x = {"Func", "Action", "Predicate", "function", "Comparison", "Delegate", "EventHandler", "Converter", "FunctionRef", "Expression", "move_only_function"}; return is(x, n); }
        static bool letter(const TypeRef& p, const Method& m, const Links& L, int c) { if (!p.outer.empty() || !p.args.empty()) return false; if (std::find(m.generics.begin(), m.generics.end(), p.name) != m.generics.end()) return true; return c >= 0 && std::find(L.cls[c].generics.begin(), L.cls[c].generics.end(), p.name) != L.cls[c].generics.end(); }
        // How well these values fit the parameters of m.
        int worth(const Method& m, int c, const vector<Val>& a) const {
            int s = 0; size_t off = m.ext && m.params.size() > a.size() ? 1 : 0;
            for (size_t j = 0; j < a.size() && !m.params.empty(); j++) {
                size_t z = m.params.size() - 1; if (j + off > z && m.hi < 99) break; const TypeRef& p0 = m.params[std::min(j + off, z)]; auto& x = a[j]; bool rest = sharp && m.hi >= 99 && j + off >= z && p0.name == "[]" && !p0.args.empty() && !holds_many(x.t.name) && x.known(); auto& p = rest ? p0.args[0] : p0; bool takes = call_type(p.name), any = letter(p, m, L, c) || p.name == "object" || p.name == "auto" || p.name == "dynamic" || p.name == "var"; const string& n = x.t.name;
                if (n == "lambda") {
                    if (!takes) { s += any ? -2 : is(builtin(), p.name) || number_type(p.name) || text_type(p.name) ? -8 : p.name == "Task" || p.name == "TimeSpan" || p.name == "CancellationToken" || L.named.count(p.name) ? -5 : 0; continue; }
                    s += 3; if (p.name == "Expression") continue; bool func = p.name == "Func" || p.name == "function"; int in = p.name == "Predicate" ? 1 : p.name == "Comparison" ? 2 : p.name == "EventHandler" ? 2 : (int)p.args.size() - (p.name == "Func");
                    if (sharp && x.back != 'd' && p.name != "Delegate") s += in == (int)x.t.args.size() ? 3 : -6;
                    if (sharp && p.name == "Action") { s += x.back == 'v' ? 3 : x.back == 'x' ? -3 : x.gives.name == "Task" ? -3 : 0; }
                    if (sharp && func && !p.args.empty()) { auto& g = p.args.back(); bool later = g.name == "Task" || g.name == "ValueTask"; if (x.back == 'v') s -= 5; else if (x.gives.known() && x.gives.name != "?") { if (g.name == x.gives.name) s += g.args.size() == x.gives.args.size() ? 4 : -2; else s += later || x.gives.name == "Task" || x.gives.name == "ValueTask" ? -4 : letter(g, m, L, c) ? 1 : x.gives.name == "lambda" ? -3 : x.gives.name[0] == '0' ? (number_type(g.name) ? 2 : -3) : x.gives.name == "\"" ? (g.name == "string" ? 2 : -3) : -2; } else if (later) s -= 1; }
                    continue;
                }
                if (takes) { if (n == p.name) s += x.t.args.size() == p.args.size() ? 6 : -4; else s += n == "function" ? 3 : n.empty() ? 0 : n == "?" ? -1 : -5; continue; }
                if (n.empty() || n == "?") continue; if (n == "function") { s -= 2; continue; } if (any) { s += x.type ? 0 : 1; continue; }
                if (n == "\"") s += text_type(p.name) ? 3 : number_type(p.name) || p.name == "bool" ? -5 : sharp ? -3 : p.stars ? -1 : 0;
                else if (n == "0.") s += real_type(p.name) ? 4 : number_type(p.name) ? 0 : sharp || L.named.count(p.name) || text_type(p.name) ? -4 : 0;
                else if (n == "0") s += real_type(p.name) ? 2 : number_type(p.name) ? 3 : p.name == "bool" ? (sharp ? -3 : 0) : p.name == "char" && !sharp && !p.stars ? 0 : text_type(p.name) ? -4 : sharp ? -3 : 0;
                else if (!sharp && x.cls >= 0 && L.cls[x.cls].choice) s += n == p.name || (n.size() == p.name.size() + 1 && n.back() == '_' && n.starts_with(p.name)) ? 6 : is(builtin(), p.name) && !p.stars ? 1 : L.named.count(p.name) ? -5 : -1;
                else if (n == p.name) s += x.t.args.size() == p.args.size() ? (x.t.stars == p.stars || sharp ? 6 : 3) : 1;
                else if (x.cls >= 0) { TypeRef b; s += L.seen_as(x.cls, x.t, p.name, b) ? 4 : is(builtin(), p.name) || text_type(p.name) ? (sharp ? -5 : -2) : sharp || L.named.count(p.name) ? -3 : 0; }
                else if (holds_many(n) && holds_many(p.name)) s += 2; else if (number_type(n) && number_type(p.name)) s += 1; else if (text_type(n) && text_type(p.name)) s += 2; else if (is(builtin(), n) && is(builtin(), p.name)) s -= 3; else if (sharp && (is(builtin(), n) || is(builtin(), p.name) || L.named.count(p.name))) s -= 3; else if (sharp) s -= 2;
            }
            return s;
        }
        mutable const Method* twin = nullptr; mutable char how = 0;      // another one that fits as well; how the function is reached: t through its type, v through a value
        const Method* choose(const vector<Method>& v, int c, int n, const vector<Val>* a = nullptr, bool ext = false, int letters = 0) const {
            const Method* r = nullptr; int best = -1000; twin = nullptr;
            for (auto& m : v) { int lo = m.lo - (ext && m.ext), hi = m.hi >= 99 ? 99 : m.hi - (ext && m.ext), s = m.prop || n < 0 ? 0 : n >= lo && n <= hi ? 20 : -20 - std::abs(n - hi); if (a) s += worth(m, c, *a); if (n >= 0 && m.hi >= 99) s--; if (letters) s += (int)m.generics.size() == letters ? 6 : -6; if (how && sharp && !m.prop) s -= m.fixed != (how == 't') ? 9 : 0; if (m.hidden) s -= 15; if (m.fn >= 0) s++; if (s > best) { best = s; r = &m; twin = nullptr; } else if (s == best && m.fn >= 0 && r && r->fn >= 0 && m.fn != r->fn && !m.prop) twin = &m; }
            return r;
        }
        // The function called name that c has or inherits, with the class where it was found.
        const Method* look(int c, const string& name, int n, const vector<Val>* a, int* where = nullptr, int letters = 0) const {
            const Method* far = nullptr; int at = -1;
            auto in = [&](int o) -> const Method* { auto m = L.cls[o].methods.find(name); if (m == L.cls[o].methods.end()) return nullptr; auto* x = choose(m->second, o, n, a, false, letters); if (x && n >= 0 && !x->prop && (n < x->lo || n > x->hi)) { if (!far) far = x, at = o; return nullptr; } if (where) *where = o; return x; };
            if (auto* m = in(c)) return m; for (int u : L.above(c)) if (auto* m = in(u)) return m; if (far && where) *where = at; return far;
        }
        void take(const Method& m, int c, const string& name, int n, bool good = true) {      // and those that replace it in derived classes
            if (twin && twin != &m && n >= 0 && !alike(*twin, m)) { good = false; link(twin->fn, false); } twin = nullptr;
            if (m.fn >= 0) link(m.fn, good);
            if (c >= 0 && !sharp) if (auto q = L.cls[c].methods.find(name); q != L.cls[c].methods.end() && q->second.size() > 1) for (auto& x : q->second) if (&x != &m && x.fn >= 0 && x.file != m.file && alike(x, m)) link(x.fn, good);       // written once for each system
            if (m.virt || (c >= 0 && L.cls[c].face)) for (int d : L.below(c)) if (auto q = L.cls[d].methods.find(name); q != L.cls[d].methods.end()) { const Method* x = nullptr; for (auto& y : q->second) if (alike(y, m)) { x = &y; break; } if (!x) { x = choose(q->second, d, n < 0 && !m.prop ? (int)m.params.size() : n); if (x && x->params.size() != m.params.size()) x = nullptr; } if (x && x->fn >= 0 && (!x->test || test)) link(x->fn, good); }
        }
        void build(const Val& v, int n, const vector<Val>* a = nullptr) {
            int c = v.cls; if (c < 0) return; auto m = L.cls[c].methods.find(L.cls[c].name); if (m == L.cls[c].methods.end()) return; auto* x = choose(m->second, c, n, a);
            if (n == 1 && a && (*a)[0].cls == c && !(*a)[0].t.stars && !(x && x->params.size() && x->params[0].name == L.cls[c].name)) return;       // a copy
            if (x && x->fn >= 0 && n >= x->lo && n <= x->hi) link(x->fn, true);
        }
        // What m returns, called on "on" with these values.
        Val result(const Method& m, int where, const Val& on, const vector<Val>& a, const vector<TypeRef>& letters) const {
            Bound b; if (where >= 0 && on.cls >= 0 && !L.cls[where].generics.empty()) { TypeRef q; if (L.seen_as(on.cls, on.t, L.cls[where].name, q)) b = L.bound(where, q); }
            for (size_t j = 0; j < letters.size() && j < m.generics.size(); j++) b[m.generics[j]] = letters[j];
            if (!m.generics.empty()) {
                size_t off = m.ext && m.params.size() && on.known() && !on.type ? 1 : 0; if (off) L.bind(m.params[0], on.t, on.cls, m.generics, b);
                for (size_t j = 0; j < a.size() && j + off < m.params.size(); j++) { auto& p = m.params[j + off]; if (a[j].t.name == "lambda") { if ((p.name == "Func" || p.name == "function") && !p.args.empty()) L.bind(p.args.back(), a[j].gives, -1, m.generics, b); } else L.bind(p, a[j].t, a[j].cls, m.generics, b); }
            }
            TypeRef r = filled(m.ret, b); Val v = L.value(r, where >= 0 ? L.place(where) : Here{m.file, -1, m.space}); if (v.cls < 0) if (Val q = val(r); q.cls >= 0) v = q; return v;
        }

        // ------------------------------------------------------------ types of things
        Val val(const TypeRef& r) const { return L.value(r, h); }
        Val arg(const Val& v, size_t n) const { Val r; if (n < v.t.args.size()) r = L.value(v.t.args[n], h); return r; }
        Val thing(const char* name) const { Val v; v.t.name = name; return v; }
        Val many(const TypeRef& of) const { Val r = thing("IEnumerable"); r.t.args = {of}; return r; }
        Val element(const Val& v) const {
            if (v.t.stars && v.cls >= 0) { Val r = v; r.t.stars--; return r; }
            if (holds_pairs(v.t.name) && v.t.args.size() > 1) { Val r; r.t.name = sharp ? "KeyValuePair" : "pair"; r.t.args = v.t.args; return r; }
            if (holds_many(v.t.name) || v.t.name == "pair") return arg(v, 0);
            if (v.cls >= 0) { for (const char* f : {"begin", "GetEnumerator"}) { int c = v.cls; if (auto* m = look(v.cls, f, 0, nullptr, &c)) { Val r = result(*m, c, v, {}, {}); return r.t.name == "IEnumerator" ? arg(r, 0) : pointed(r); } } TypeRef q; for (const char* f : {"IEnumerable", "IReadOnlyList", "IReadOnlyCollection", "IAsyncEnumerable", "List", "Collection", "ObservableCollection", "vector"}) if (L.seen_as(v.cls, v.t, f, q) && !q.args.empty()) return val(q.args[0]); }
            return {};
        }
        Val pointed(const Val& v) const { if (v.t.stars) { Val r = v; r.t.stars--; return r; } return holds_pointer(v.t.name) && !v.t.args.empty() && v.cls < 0 ? arg(v, 0) : v; }
        Val index(const Val& v) const {
            if (v.t.stars) { Val r = v; r.t.stars--; return r; } if (holds_pairs(v.t.name)) return arg(v, 1); if (holds_many(v.t.name)) return arg(v, 0);
            if (v.cls >= 0) { for (const char* f : {"operator[]", "this[]"}) { int c = v.cls; if (auto* m = look(v.cls, f, -1, nullptr, &c)) return result(*m, c, v, {}, {}); } Val e = element(v); return e.known() || sharp ? e : v; }
            return v.t.name == "string" ? thing("char") : Val{};
        }
        Val task(const Val& v) const { static const Words x = {"Task", "ValueTask", "task", "ConfiguredTaskAwaitable"}; return !is(x, v.t.name) ? v : v.t.args.empty() ? thing("void") : arg(v, 0); }
        // A variable, a field or a property. A property with code of its own is called by being used.
        bool variable(const string& n, Val& v) {
            if (auto x = vars.find(n); x != vars.end()) { v = x->second; return true; }
            int at = -1; if (L.around(h.cls, [&](int o) { if (!L.cls[o].vars.count(n)) return false; at = o; return true; })) { property(at, n); v = L.value(L.cls[at].vars.at(n), L.place(at)); return true; }
            if (auto x = L.file_vars.find(std::to_string(h.file) + "|" + n); x != L.file_vars.end()) { v = val(x->second); return true; }
            if (!sharp && !L.free.count(n)) if (auto x = L.any_var.find(n); x != L.any_var.end()) { v = val(x->second[0]); return true; }
            return false;
        }
        void property(int c, const string& n) { if (!sharp || c < 0) return; if (auto m = L.cls[c].methods.find(n); m != L.cls[c].methods.end() && !m->second.empty() && m->second[0].prop) take(m->second[0], c, n, -1); }
        Val member(const Val& v, const string& n) {
            if (v.cls >= 0) {
                int at = -1; auto in = [&](int o) { if (!L.cls[o].vars.count(n)) return false; at = o; return true; };
                if (!in(v.cls)) for (int u : L.above(v.cls)) if (in(u)) break;
                if (at >= 0) { property(at, n); TypeRef f = L.cls[at].vars.at(n); if (!L.cls[at].generics.empty()) { TypeRef q; if (L.seen_as(v.cls, v.t, L.cls[at].name, q)) f = filled(f, L.bound(at, q)); } Val r = L.value(f, L.place(at)); if (r.cls < 0) if (Val z = val(f); z.cls >= 0) return z; return r; }
                if (auto x = L.cls[v.cls].inner.find(n); x != L.cls[v.cls].inner.end()) { Val r; r.cls = x->second; r.t.name = n; r.type = true; return r; }
                if (L.cls[v.cls].choice) { Val r = v; r.type = false; return r; }
                if (auto* m = look(v.cls, n, -1, nullptr); m && !m->prop) { take(*m, v.cls, n, -1); return thing("function"); }       // passed on without being called
                return {};
            }
            const string& tn = v.t.name;
            if (tn == "pair" || tn == "KeyValuePair" || tn == "iterator") { if (n == "first" || n == "Key") return arg(v, 0); if (n == "second" || n == "Value") return arg(v, 1); }
            if (sharp) { if ((n == "Value" || n == "Result") && tn != "?" && tn != "@") return v.t.args.empty() ? v : arg(v, 0); if (holds_pairs(tn) && (n == "Values" || n == "Keys")) return v.t.args.size() > 1 ? many(v.t.args[n == "Values"]) : thing("?"); if (n == "Count" || n == "Length") return thing("int"); if (own_values(tn)) return n.starts_with("Total") || n == "Ticks" ? thing("double") : v; }
            return v.known() ? thing("?") : Val{};
        }
        static bool own_values(const string& n) { static const Words x = {"TimeSpan", "DateTime", "DateTimeOffset", "Guid", "CancellationToken", "Color", "Encoding", "Vector2", "Vector3", "Vector4", "Matrix4x4", "BigInteger", "StringComparer", "CultureInfo", "Thickness", "Version", "TimeProvider"}; return is(x, n); }
        static bool linq(const string& n) { static const Words x = {"Select", "Where", "First", "Last", "Any", "All", "Count", "Sum", "Min", "Max", "Order", "OrderBy", "Distinct", "DistinctBy", "Take", "Skip", "TakeWhile", "GroupBy", "ToDictionary", "ToList", "ToArray", "ToHashSet", "Reverse", "Union", "Except", "Zip", "Chunk", "Append", "Prepend", "Concat", "Contains", "Aggregate", "Cast", "OfType", "Single", "FirstOrDefault", "Join", "Average", "Index", "Shuffle", "GetResult", "Enqueue", "Add", "Remove"}; return is(x, n); }
        static bool theirs(const string& n) { static const Words x = {"size", "data", "empty", "clear", "begin", "end", "find", "count", "insert", "erase", "push_back", "pop_back", "emplace_back", "front", "back", "at", "get", "reset", "release", "str", "c_str", "append", "substr", "resize", "reserve", "swap", "open", "close", "read", "write", "lock", "unlock", "wait", "load", "store", "value", "length", "push", "pop", "top", "join", "detach", "emplace", "compare", "assign", "contains", "flush", "what", "good", "fail", "capacity", "notify_one", "notify_all", "ToString", "Equals", "GetHashCode", "Dispose", "Add", "Remove", "Clear", "Contains", "Count", "First", "Last", "Any", "All", "Select", "Where", "ToList", "ToArray", "Invoke", "Append", "Write", "Read", "Close", "Open", "Start", "Stop", "Wait", "Get", "Set", "Copy", "CopyTo", "Insert", "IndexOf", "Replace", "Split", "Trim", "Format", "Parse", "Join", "Length", "GetType", "Max", "Min", "Sum", "Single", "Concat", "Find", "Cancel", "Run", "Create", "Next", "Reset", "Flush", "Push", "Pop", "Peek", "Exists", "Log", "For"}; return is(x, n); }

        // A static function whose first parameter is "this Foo foo" is called as if Foo had it.
        const Method* extension(const vector<Method>& v, const Val& on, int c, const vector<Val>& a, int letters, bool* tie = nullptr) const {
            const Method* r = nullptr; int best = 0; bool two = false;
            for (auto& q : v) {
                if (q.params.empty() || c < q.lo - 1 || (q.hi < 99 && c > q.hi - 1)) continue; auto& p = q.params[0]; int s = 10; TypeRef b; bool any = letter(p, q, L, -1) || p.name == "object";
                if (!on.known() || on.t.name == "?") { if (linq(q.name)) continue; } else if (p.name == on.t.name) s += p.args.size() == on.t.args.size() ? 20 : 2; else if (on.cls >= 0 && L.seen_as(on.cls, on.t, p.name, b)) s += p.args.size() == b.args.size() ? 14 : 2; else if (holds_many(p.name) && holds_many(on.t.name)) { if (!p.args.empty() && !letter(p.args[0], q, L, -1)) { if (on.t.args.empty() ? linq(q.name) : on.t.args[0].name != p.args[0].name && !L.seen_as(L.find_class(on.t.args[0], h), on.t.args[0], p.args[0].name, b)) continue; s += 8; } else s += linq(q.name) ? 1 : 8; } else if (any) s += 4; else if (p.name == "IDictionary" && holds_pairs(on.t.name)) s += 8; else continue;
                if (q.project == L.project_of(h.file)) s += 2; s += worth(q, -1, a) + (letters ? ((int)q.generics.size() == letters ? 6 : -6) : 0); if (s > best) { best = s; r = &q; two = false; } else if (s == best && r && q.owner != r->owner) two = true;
            }
            if (tie) *tie = two; return r;
        }
        // v.name(args), or v->name(args)
        Val method(const Val& v, const string& n, const vector<Val>& a, const vector<TypeRef>& letters) {
            int c = (int)a.size(), z = (int)letters.size(); const string& tn = v.t.name;
            if (v.cls >= 0) {
                int where = v.cls; how = v.type ? 't' : 'v'; const Method* m = look(v.cls, n, c, &a, &where, z); how = 0;
                if (sharp && (!m || c < m->lo || c > m->hi)) if (auto x = L.exts.find(n); x != L.exts.end()) if (auto* e = extension(x->second, v, c, a, z)) { link(e->fn, true); return result(*e, -1, v, a, letters); }
                if (!m) { if (L.cls[v.cls].vars.count(n)) { member(v, n); return {}; } return sharp && holds_enumerable(v) ? listed(many(element(v).t), n, a) : Val{}; }
                take(*m, where, n, c); return result(*m, where, v, a, letters);
            }
            if (tn == "@") return thing("?");
            if (n == "GetAwaiter" && sharp && !v.known()) return thing("Awaiter");
            if (v.known() && tn != "?") {
                if (holds_pointer(tn) && !v.t.args.empty()) { if (n == "get" || n == "value" || n == "Get") { Val r = arg(v, 0); if (n == "get") r.t.stars++; return r; } if (n == "lock") return v; return thing("?"); }
                if (sharp) if (auto x = L.exts.find(n); x != L.exts.end()) if (auto* e = extension(x->second, v, c, a, z)) { link(e->fn, true); return result(*e, -1, v, a, letters); }
                if (holds_many(tn) || holds_pairs(tn)) return listed(v, n, a);
                if (sharp && (n == "ConfigureAwait" || n == "AsTask")) return v; if (sharp && n == "GetAwaiter") { Val r = thing("Awaiter"); r.t.args = v.t.args; return r; } if (tn == "Awaiter") return v.t.args.empty() ? thing("void") : arg(v, 0); if (n == "ToString") return thing("string"); if (sharp && own_values(tn)) return v;
                return thing("?");
            }
            guess(n, a, v, letters); return tn == "?" ? thing("?") : Val{};
        }
        bool holds_enumerable(const Val& v) const { return element(v).known(); }
        Val listed(const Val& v, const string& n, const vector<Val>& a) const {       // what lists and dictionaries can do
            static const Words one = {"front", "back", "at", "top", "First", "FirstOrDefault", "Last", "LastOrDefault", "Single", "SingleOrDefault", "ElementAt", "ElementAtOrDefault", "Dequeue", "Pop", "Peek", "Find", "MinBy", "MaxBy", "GetValueOrDefault", "GetOrAdd", "Random"}, same = {"Where", "OrderBy", "OrderByDescending", "ThenBy", "ThenByDescending", "ToList", "ToArray", "Skip", "Take", "Reverse", "Distinct", "Concat", "AsEnumerable", "AsReadOnly", "TakeWhile", "SkipWhile", "Union", "Except", "Intersect", "DistinctBy", "ToHashSet", "Append", "Prepend", "FindAll", "AsSpan", "Slice", "ToImmutableArray", "Cast", "OfType", "AsParallel", "Order"}, place = {"begin", "end", "find", "rbegin", "cbegin", "cend", "lower_bound", "upper_bound", "insert", "erase", "emplace"};
            if (is(one, n)) return n == "at" || n == "GetValueOrDefault" || n == "GetOrAdd" ? index(v) : element(v);
            if ((n == "Select" || n == "SelectMany" || n == "ConvertAll") && !a.empty()) { TypeRef g = a[0].gives; if (!g.known() || g.name == "?") return thing("?"); if (n == "SelectMany") { if (g.args.empty()) return thing("?"); g = g.args[0]; } return many(g); }
            if (n == "Any" || n == "All" || n == "Contains" || n == "TryGetValue") return thing("bool"); if (n == "Count" || n == "IndexOf") return thing("int");
            if (is(same, n)) { if (holds_pairs(v.t.name)) return many(element(v).t); return v; }
            if (is(place, n)) { Val r = thing("iterator"); Val e = element(v); if (e.t.name == "pair") r = e; else if (!v.t.args.empty()) r.t.args = {v.t.args[0]}; return r; }
            return thing("?");
        }
        // Nothing says what v is. When all functions of this name belong to one class and its relatives, it is probably that.
        void guess(const string& n, const vector<Val>& a, const Val& on, const vector<TypeRef>& letters) {
            int c = (int)a.size();
            if (sharp) if (auto x = L.exts.find(n); x != L.exts.end()) { bool tie = false; if (auto* e = extension(x->second, on, c, a, (int)letters.size(), &tie)) { link(e->fn, !tie && !theirs(n)); return; } }
            if (theirs(n)) return; auto it = L.by_name().find(n); if (it == L.by_name().end()) return;
            vector<std::pair<int, const Method*>> can; for (auto& [o, m] : it->second) if (m->fn >= 0 && !m->prop && c >= m->lo && c <= m->hi && (!m->test || test) && L.cls[o].sharp == sharp) can.push_back({o, m});
            if (can.empty()) return; std::set<int> roots; for (auto& [o, m] : can) { int r = o; for (int u : L.above(o)) if (L.cls[u].methods.count(n)) r = u; roots.insert(r); }
            if (roots.size() > 3) return; for (auto& [o, m] : can) link(m->fn, roots.size() == 1 && can.size() == 1 && on.t.name != "?");
        }

        // ------------------------------------------------------------ expressions
        int count(int open) const { int e = mate[open], n = 0; if (e <= open + 1) return 0; n = 1; for (int j = open + 1; j < e; j++) { if (k(j) == ',') n++; else if (k(j) == '<') { Reader r(t, sharp); int z = r.angle(j); if (z > 0 && z < e && (k(z + 1) == '(' || k(z + 1) == '{' || k(z + 1) == '>' || k(z + 1) == 'S')) j = z; } else if ((k(j) == '(' || k(j) == '[' || k(j) == '{') && mate[j] > j) j = mate[j]; } if (k(e - 1) == ',') n--; return n; }
        // The values between brackets. m: the function they go to, as far as known, which says what its lambdas receive.
        vector<Val> args(const Method* m, const Val& on, int where = -1, const vector<TypeRef>& letters = {}) {
            vector<Val> r; int open = i, e = std::min(std::max(mate[open], open + 1), (int)t.size()); i++; int n = 0; size_t off = m && m->ext && m->params.size() && on.known() && !on.type ? 1 : 0; Bound b; const vector<string>* g = m ? &m->generics : nullptr;
            if (m) { if (where >= 0 && on.cls >= 0 && !L.cls[where].generics.empty()) { TypeRef q; if (L.seen_as(on.cls, on.t, L.cls[where].name, q)) b = L.bound(where, q); } for (size_t j = 0; j < letters.size() && j < g->size(); j++) b[(*g)[j]] = letters[j]; if (off) L.bind(m->params[0], on.t, on.cls, *g, b); }
            auto keep = gets; Val kept = wanted;
            while (i < e) {
                size_t at = (size_t)n + off; gets.clear(); wanted = {}; if (!m) { Val one = element(on); for (auto& x : r) if (!one.known()) one = element(x); gets = {one, one}; }
                if (m && at < m->params.size()) { TypeRef p = filled(m->params[at], b); Here in = where >= 0 ? L.place(where) : Here{m->file, -1, m->space}; if (call_type(p.name)) { if (p.name == "Expression" && p.args.size()) { TypeRef q = p.args[0]; p = q; } size_t z = p.args.size() - (p.name == "Func" && p.args.size()); for (size_t j = 0; j < z; j++) { Val v = L.value(p.args[j], in); gets.push_back(v.cls >= 0 ? v : val(p.args[j])); } } else wanted = L.value(p, in); }
                if (k(i) == 'a' && k(i + 1) == ':' && sharp) i += 2;      // name: value
                Val v = expr(e, true); r.push_back(v); if (m && at < m->params.size() && !g->empty()) { auto& p = m->params[at]; if (v.t.name == "lambda") { if (p.name == "Func" && !p.args.empty()) L.bind(p.args.back(), v.gives, -1, *g, b); } else L.bind(p, v.t, v.cls, *g, b); }
                n++; if (i < e) i++;
            }
            gets = keep; wanted = kept; past(e); return r;
        }
        // The code of a lambda, whose parameters are read. Returns what it gives.
        void inside_lambda(Val& l, int end, bool block, bool later) {
            auto keep = gets; gets.clear(); Val* out = lambda; lambda = &l; Val kept = wanted; wanted = {};
            if (block) { int e = std::min(mate[i], end); i++; while (i < e) { int was = i; expr(e, false); on(was); } past(e); if (!l.back) l.back = 'v'; }
            else { bool thrown = w(i) == "throw"; int from = i; Val v = expr(end, true); l.gives = v.t; if (thrown) l.back = 0; else if (v.t.name == "void") l.back = 'v'; else { bool sets = false; for (int j = from, d = 0; j < i; j++) { char c = k(j); if (c == '(' || c == '[' || c == '{') d++; else if (c == ')' || c == ']' || c == '}') d--; else if (d == 0 && c == '=' && k(j + 1) != '=' && !strchr("=!<>", k(j - 1))) sets = true; else if (d == 0 && c == '+' && k(j + 1) == '+') sets = true; } l.back = sets ? 0 : v.known() && v.t.name != "?" ? 'x' : 0; } }
            if (later) { TypeRef g; g.name = "Task"; if (l.back == 'x' && l.gives.known()) g.args = {l.gives}; else if (l.back == 'x') g.args = {TypeRef{"?", "", {}, 0}}; l.gives = g; l.back = 'x'; }
            lambda = out; gets = keep; wanted = kept;
        }
        // Up to a comma (in brackets), a semicolon or the end. Returns its type when that is clear.
        Val expr(int end, bool inside) {
            Val r; bool first = true; int start = i; struct Level { int& d; explicit Level(int& x) : d(x) { d++; } ~Level() { d--; } } level(deep); if (deep > 120 || ++steps > most) { i = std::max(i, end); return r; }
            while (i < end) {
                char c = k(i);
                if (c == ',' || c == ';') { if (!inside) i++; return r; }
                if (c == '"') { if (first) r = thing("\""); first = false; i++; continue; }
                if (c == '0') { if (first) r = thing(real(w(i)) ? "0." : "0"); first = false; i++; continue; }
                if (c == '{') { int e = std::min(mate[i], end); i++; while (i < e) { int was = i; expr(e, false); on(was); } past(e); first = true; if (!inside) return r; continue; }
                if (c == '}') { i++; first = true; continue; }
                if (c == '[' && !sharp && (i == start || strchr("(,={&|;:?+!", k(i - 1)) || w(i - 1) == "return")) {      // [&](Foo f) { }
                    i = mate[i] > i ? std::min(mate[i] + 1, end) : i + 1; Val l = thing("lambda"); if (k(i) == '(' && mate[i] > i) { l.t.args.resize(count(i)); params(i, mate[i]); i = mate[i] + 1; }
                    while (i < end && k(i) != '{' && k(i) != ',' && k(i) != ';' && k(i) != ')') { if (k(i) == 'M') { Reader rd(t, sharp); TypeRef x; int j = i + 1; if (rd.type(j, x)) l.gives = x; i = j; } else i++; } if (k(i) == '{') inside_lambda(l, end, true, false); if (first) r = l; first = false; continue;
                }
                if (c == '[' && sharp && first && mate[i] > i) { int e = std::min(mate[i], end); i++; Val of; Val kept = wanted; Val el = element(wanted); while (i < e) { wanted = el; int was = i; Val v = expr(e, true); if (!of.known()) of = v; if (i <= was) on(was); else if (k(i) == ',') i++; } wanted = kept; past(e); r = thing("[]"); if (kept.known()) r = kept; else if (of.known()) r.t.args = {of.t}; first = false; continue; }
                if (c == 'a' && w(i) == "is" && sharp && !first) { i++; if (w(i) == "not") i++; Val z = r; TypeRef y; Reader rd(t, sharp); int j = i; if (k(i) != '{' && k(i) != '(' && k(i) != '[' && rd.type(j, y) && !is(flow(sharp), y.name)) { z = val(y); i = j; } if (k(i) == '{') fill(z, end); if (k(i) == 'a' && !is(flow(sharp), w(i)) && w(i) != "is") { if (strchr(");&|,?:", k(i + 1)) || w(i + 1) == "when" || w(i + 1) == "and" || w(i + 1) == "or") vars[string(w(i))] = z; i++; } r = thing("bool"); continue; }
                if (w(i) == "delegate" && sharp) { Val l = thing("lambda"); l.back = 'd'; i++; if (k(i) == '(' && mate[i] > i) { l.back = 0; l.t.args.resize(count(i)); params(i, mate[i]); i = mate[i] + 1; } bool any = l.back; l.back = 0; if (k(i) == '{') inside_lambda(l, end, true, w(i - 2) == "async"); if (any) l.back = 'd'; if (first) r = l; first = false; continue; }
                if ((c == 'a' && k(i + 1) == 'L') || (c == '(' && mate[i] > i && k(mate[i] + 1) == 'L')) {      // x => ..., (a, b) => ...
                    Val l = thing("lambda"); bool later = w(i - 1) == "async"; if (c == 'a') { vars[string(w(i))] = gets.empty() ? Val{} : gets[0]; l.t.args.resize(1); i += 2; } else { l.t.args.resize(count(i)); params(i, mate[i]); i = mate[i] + 2; }
                    inside_lambda(l, end, k(i) == '{', later); if (first) r = l; first = false; if (!inside) return r; continue;
                }
                if (c == 'a' && w(i) == "return") { i++; if (k(i) == ';') { if (lambda && !lambda->back) lambda->back = 'v'; continue; } wanted = lambda ? Val{} : mine; Val v = expr(end, false); if (lambda) { lambda->back = 'x'; if (!lambda->gives.known() || lambda->gives.name == "?") lambda->gives = v.t; } return {}; }
                if (c == 'L') { i++; wanted = mine; first = true; continue; }
                if (c == '!' || (c == '=' && k(i + 1) == '=')) { i += c == '=' ? 2 : 1; bool was = first; Val q = unary(end); (void)q; if (c == '=' || was) r = thing("bool"); first = false; continue; }
                if (c == 'a' || c == '(') { int was = i; char before = k(was - 1); Val v = chain(end); on(was); if (first) r = v; else if (strchr("+-*/%<>&|^", before)) { if (before == '<' || before == '>') r = thing("bool"); else if (!(was - 1 == start)) r = r.cls >= 0 ? r : is(builtin(), r.t.name) || r.t.name == "\"" || r.t.name[0] == '0' ? r : Val{}; else { r = v; if (before == '*') r = pointed(r); else if (before == '&') r.t.stars++; } } first = false; continue; }
                if (c == '?' && k(i + 1) == '?') { i += 2; if (k(i) == '=') i++; Val v = unary(end); if (!r.known()) r = v; continue; }
                if (c == '?' && !first) { i++; Val v = unary(end); r = v; while (i < end && k(i) != ':' && k(i) != ',' && k(i) != ';') { int was = i; if (k(i) == 'a' || k(i) == '(') chain(end); on(was); } if (k(i) == ':') { i++; Val z = unary(end); if (!r.known()) r = z; } continue; }
                if (c == '=' ) { Val to = r; i++; wanted = to; Val v = k(i) == '{' ? Val{} : expr(end, inside); wanted = {}; (void)v; if (k(i - 1) == ';' || !inside) return r; continue; }
                i++;
            }
            return r;
        }
        void params(int a, int e) { Reader r(t, sharp); size_t n = 0; for (int j = a + 1; j < e; n++) { TypeRef x; string v; int b = j; if (r.variable(b, x, v) && b <= e && x.name != "auto" && x.name != "var") vars[v] = val(x); else if (k(b = j) == 'a') { while (b + 1 < e && k(b + 1) != ',') b++; if (k(b) == 'a') vars[string(w(b))] = n < gets.size() ? gets[n] : Val{}; } int d = 0; for (; j < e; j++) { char c = k(j); if (c == '<') { int z = r.angle(j); if (z > 0) { j = z; continue; } } if (c == '(' || c == '[' || c == '{') d++; else if (c == ')' || c == ']' || c == '}') d--; else if (c == ',' && d == 0) break; } j++; } }
        Val unary(int end) {
            int star = 0; bool wait = false, no = false;
            while (i < end && (strchr("!~-+&*", k(i)) || w(i) == "await" || w(i) == "co_await" || w(i) == "ref" || w(i) == "const")) { star += (k(i) == '*') - (k(i) == '&'); no = no || k(i) == '!'; wait = wait || w(i) == "await" || w(i) == "co_await"; i++; }
            if (i >= end) return {}; if (k(i) == '"') { i++; return thing("\""); } if (k(i) == '0') { i++; return thing(real(w(i - 1)) ? "0." : "0"); } if (k(i) != 'a' && k(i) != '(') return {};
            int was = i; Val v = chain(end); on(was); for (; star > 0; star--) v = pointed(v); if (star < 0) v.t.stars++; if (wait) v = task(v); if (no) return thing("bool");
            if (k(i) == '?' && k(i + 1) != '?' && k(i + 1) != '.') { i++; v = unary(end); if (k(i) == ':') { i++; Val z = unary(end); if (!v.known()) v = z; } }
            return v;
        }
        // new Foo(...), new() and new[] { ... }
        Val create(int end, const Val& want) {
            i++; Reader r(t, sharp); TypeRef x; Val v; int j = i;
            if (k(i) == '(' && !sharp) { args(nullptr, {}); j = i; }       // new (place) Foo
            if (k(j) == '(' || k(j) == '[' || k(j) == '{') v = want; else if (r.type(j, x)) { v = val(x); i = j; } else return {};
            if (k(i) == '[') { if (mate[i] > i) { int e = mate[i]; i++; while (i < e) { int was = i; expr(e, true); if (i <= was) on(was); else if (k(i) == ',') i++; } past(e); } if (!sharp) { v.t.stars++; return v; } Val a = thing("[]"); a.t.args = {v.t}; if (k(i) == '{') fill(Val{}, end); return a; }
            if (k(i) == '(') { int n = count(i); const Method* m = nullptr; if (v.cls >= 0) if (auto q = L.cls[v.cls].methods.find(L.cls[v.cls].name); q != L.cls[v.cls].methods.end()) m = choose(q->second, v.cls, n); auto a = args(m, v, v.cls); build(v, n, &a); } else if (k(i) == '{' && !sharp) { auto a = args(nullptr, {}); build(v, (int)a.size(), &a); } else if (sharp) build(v, 0);
            if (sharp && k(i) == '{') fill(v, end);
            if (!sharp) v.t.stars++; return v;
        }
        void fill(const Val& v, int end) {      // new Foo { Price = 1, Items = { a, b } }
            int e = std::min(mate[i], end); i++; Val kept = wanted; auto keep = gets;
            while (i < e) { wanted = {}; gets.clear(); if (k(i) == 'a' && k(i + 1) == '=' && k(i + 2) != '=' && v.known()) { Val m = member(v, string(w(i))); i += 2; if (k(i) == '{') fill(m, e); else { wanted = m; if (call_type(m.t.name)) { size_t z = m.t.args.size() - (m.t.name == "Func" && m.t.args.size()); for (size_t j = 0; j < z; j++) gets.push_back(arg(m, j)); } } } int was = i; expr(e, true); if (i <= was) on(was); else if (k(i) == ',') i++; }
            past(e); wanted = kept; gets = keep;
        }
        bool declares(int j, const TypeRef& x, int from) const {        // is t[j] the name of a new variable of type x?
            if (k(j) != 'a' || is(flow(sharp), w(j)) || (sharp && (w(j) == "is" || w(j) == "as" || w(j) == "in")) || w(j) == "operator" || w(j) == "override" || w(j) == "const" || w(j) == "noexcept" || w(j) == "final") return false;
            char c = k(j + 1); if (!(c == ';' || c == ',' || (c == '=' && k(j + 2) != '=') || c == '(' || c == '{' || c == '[' || c == ')' || (c == ':' && !sharp) || (sharp && (w(j + 1) == "in" || (c == '&' && k(j + 2) == '&') || (c == '|' && k(j + 2) == '|') || w(j + 1) == "when" || w(j + 1) == "and")))) return false;
            bool mark = k(j - 1) == '*' || k(j - 1) == '&' || (sharp && k(j - 1) == '?');
            return !mark || is(builtin(), x.name) || !x.args.empty() || L.named.count(x.name) || (!x.outer.empty() && !sharp) || L.any_alias.count(x.name) || (from == 0 || strchr(";{}(", k(from - 1)));
        }
        Val chain(int end) {
            Reader r(t, sharp); Val v; string_view x = w(i);
            if (k(i) == 'a') {
                if (x == "new") { Val want = k(i - 1) == 'L' && !lambda ? mine : wanted; v = create(end, want); return suffix(v, end); }
                if (x == "await" || x == "co_await") { return unary(end); }
                if (x == "this") { i++; v.cls = h.cls; if (h.cls >= 0) { v.t.name = L.cls[h.cls].name; for (auto& g : L.cls[h.cls].generics) { TypeRef q; q.name = g; v.t.args.push_back(q); } if (!sharp) v.t.stars = 1; } return suffix(v, end); }
                if (x == "base" && sharp) { i++; if (h.cls >= 0) for (auto& b : L.cls[h.cls].bases) if (int u = L.find_class(b, h); u >= 0 && !L.cls[u].face) { v.cls = u; v.t = b; break; } if (k(i) == '(') { int n = count(i); auto a = args(nullptr, {}); build(v, n, &a); return {}; } return suffix(v, end); }
                if (x == "static_cast" || x == "dynamic_cast" || x == "reinterpret_cast" || x == "const_cast" || x == "down_cast" || x == "static_pointer_cast" || x == "dynamic_pointer_cast") { i++; TypeRef y; if (k(i) == '<') { int e = r.angle(i), j = i + 1; if (e > 0) { if (r.type(j, y)) v = val(y); i = e + 1; } } if (k(i) == '(') args(nullptr, {}); return suffix(v, end); }
                if (x == "sizeof" || x == "typeof" || x == "nameof" || x == "decltype" || x == "alignof" || x == "noexcept" || x == "static_assert" || x == "__attribute__" || x == "__declspec") { i++; if (k(i) == '(') i = mate[i] > i ? mate[i] + 1 : i + 1; return x == "nameof" ? thing("\"") : thing("?"); }
                if (x == "auto" || x == "var") { infer(end); return {}; }
                if (x == "true" || x == "false") { i++; return thing("bool"); }
                if (x == "from" && sharp && k(i + 1) == 'a' && w(i + 2) == "in") { string n(w(i + 1)); i += 3; Val s = unary(end); vars[n] = element(s); return {}; }
                if (sharp && (x == "is" || x == "as")) { bool as = x == "as"; i++; if (w(i) == "not") i++; TypeRef y; int j = i; if (r.type(j, y)) { Val z = val(y); if (k(j) == '{') { i = j; fill(z, end); j = i; } if (k(j) == 'a' && declares(j, y, i)) { vars[string(w(j))] = z; j++; } i = j; if (as) return z; } return thing("bool"); }
                if (is(flow(sharp), x) || (is(modifiers(sharp), x) && x != "this" && x != "new" && x != "file")) { i++; return {}; }
                if (sharp && k(i + 1) == ':' && (k(i - 1) == '{' || k(i - 1) == ';' || k(i - 1) == '}')) { i += 2; return {}; }
                // Foo bar; is a variable, unless foo is one itself
                TypeRef y; int j = i; if (r.type(j, y) && declares(j, y, i) && !(y.args.empty() && y.outer.empty() && vars.count(y.name))) return declare(j, y, end);
                return suffix(name(end), end);
            }
            // ( ... )
            int e = mate[i] > i ? std::min(mate[i], end) : end, j = i + 1; TypeRef y;
            if (r.type(j, y) && j == e) {       // a cast: (Foo*)x
                char c = k(e + 1); string_view nx = w(e + 1); bool thing_ = is(builtin(), y.name) || L.named.count(y.name) || !y.args.empty() || k(e - 1) == '*' || L.any_alias.count(y.name) || (sharp && own_values(y.name));
                if (thing_ && !vars.count(y.name) && ((c == 'a' && nx != "is" && nx != "as" && !is(flow(sharp), nx)) || c == '(' || c == '"' || c == '0' || (nx == "null" || nx == "true" || nx == "false") || ((c == '-' || c == '~' || c == '!' || c == '&' || c == '*') && (is(builtin(), y.name) || k(e - 1) == '*')))) { i = e + 1; unary(end); return val(y); }
            }
            i++; int star = 0; for (int q = i; k(q) == '*'; q++) star++; v = expr(e, false); while (i < e) { int was = i; expr(e, false); on(was); } past(e); (void)star; return suffix(v, end);
        }
        Val declare(int j, const TypeRef& y, int end) {
            Val v = val(y); string n(w(j)); i = j + 1; bool inside = false; for (int b = j - 1, d = 0; b >= 0 && b > j - 60; b--) { if (k(b) == ')' || k(b) == '}') d++; else if (k(b) == '(' || k(b) == '{') { if (d-- == 0) { inside = k(b) == '('; break; } } else if (k(b) == ';') break; }
            bool local = sharp && k(i) == '(' && mate[i] > i && (k(mate[i] + 1) == '{' || k(mate[i] + 1) == 'L');       // a function inside the function
            if (local) { Val f = thing("function"); f.gives = v.t; vars[n] = f; params(i, mate[i]); i = mate[i] + 1; Val l = thing("lambda"); bool block = k(i) == '{'; if (!block) i++; Val keep = wanted; inside_lambda(l, end, block, false); wanted = keep; return {}; }
            if (k(i) == '[' && !sharp) { Val a = v; a.t.stars++; v = a; }
            if (w(i) == "in" && sharp) { i++; unary(end); vars[n] = v; return {}; }
            if (k(i) == ':' && !sharp) { i++; unary(end); vars[n] = v; return {}; }
            if (k(i) == '(' || (k(i) == '{' && !sharp)) { int c = count(i); const Method* m = nullptr; if (v.cls >= 0) if (auto q = L.cls[v.cls].methods.find(L.cls[v.cls].name); q != L.cls[v.cls].methods.end()) m = choose(q->second, v.cls, c); auto a = args(m, {}); build(v, c, &a); }
            else if (k(i) == '=') { i++; auto keep = gets; gets.clear(); if (call_type(v.t.name)) { size_t z = v.t.args.size() - (v.t.name == "Func" && v.t.args.size()); for (size_t q = 0; q < z; q++) gets.push_back(arg(v, q)); } Val kept = wanted; wanted = v; vars[n] = v; if (w(i) == "new") { Val q = create(end, v); suffix(q, end); } else if (k(i) == '{') args(nullptr, {}); else expr(end, true); gets = keep; wanted = kept; }
            else if (!sharp && k(i) == ';' && !v.t.stars && k(j - 1) != '&') build(v, 0);
            vars[n] = v;
            if (!inside) while (k(i) == ',') { int b = i + 1; while (k(b) == '*' || k(b) == '&') b++; if (k(b) != 'a' || !strchr(",;=({[", k(b + 1))) break; vars[string(w(b))] = v; i = b + 1; if (k(i) == '=') { i++; int was = i; expr(end, true); on(was); } else if (k(i) == '(' || k(i) == '{') args(nullptr, {}); }
            return {};
        }
        void infer(int end) {        // auto x = ..., foreach (var x in ...), for (auto& x : ...)
            i++; while (k(i) == '*' || k(i) == '&' || w(i) == "const") i++;
            vector<string> names; if (k(i) == '[' || k(i) == '(') { int e = mate[i]; if (e < i) return; for (int j = i + 1; j < e; j++) if (k(j) == 'a') names.push_back(string(w(j))); i = e + 1; } else if (k(i) == 'a') names.push_back(string(w(i++))); else return;
            bool each = (k(i) == ':' && !sharp) || (w(i) == "in" && sharp); Val v; if (each) { i++; v = element(unary(end)); } else if (k(i) == '=' && k(i + 1) != '=') { i++; auto keep = gets; gets.clear(); Val kept = wanted; wanted = {}; v = expr(end, true); gets = keep; wanted = kept; } else if (k(i) == '(' || k(i) == '{') { auto a = args(nullptr, {}); if (a.size() == 1) v = a[0]; } else if (out_type.known()) v = out_type;
            if (v.t.name == "\"") v.t.name = "string"; else if (v.t.name == "0") v.t.name = "int"; else if (v.t.name == "0.") v.t.name = "double"; if (names.size() == 2 && (v.t.name == "pair" || v.t.name == "KeyValuePair")) { vars[names[0]] = arg(v, 0); vars[names[1]] = arg(v, 1); return; }
            for (auto& n : names) vars[n] = names.size() == 1 ? v : Val{};
        }
        void read_letters(int j, int e, vector<TypeRef>& r) const { Reader rd(t, sharp); for (int a = j + 1; a < e;) { TypeRef q; int b = a; if (!rd.type(b, q) || b > e) q = {}; r.push_back(q); int d = 0; for (; a < e; a++) { char c = k(a); if (c == '<' || c == '(' || c == '[') d++; else if (c == '>' || c == ')' || c == ']') d--; else if (c == ',' && d == 0) break; } a++; } }
        // Foo, ns::foo(...), Foo::bar(...), foo(...), foo<T>(...)
        Val name(int end) {
            Reader r(t, sharp); int j = i; vector<string> path; vector<TypeRef> letters; if (k(j) == 'S') j++;
            for (;;) {
                path.push_back(string(w(j++))); letters.clear();
                if (k(j) == '<') if (int e = r.angle(j); e > 0 && e < end && strchr("(S{.)>,;", k(e + 1)) && !(k(e + 1) != '(' && k(e + 1) != 'S' && k(e + 1) != '{' && k(e + 1) != '.' && !L.named.count(path.back()))) { read_letters(j, e, letters); j = e + 1; }
                if (k(j) == 'S' && k(j + 1) == '~') { i = j + 3; return {}; }
                if (k(j) == 'S' && k(j + 1) == 'a') { j++; if (w(j) == "template") j++; if (w(j) == "operator") { i = j; return {}; } continue; }
                break;
            }
            string n = path.back(); path.pop_back(); string outer; for (auto& p : path) outer += (outer.empty() ? "" : "::") + p; bool call = k(j) == '(', addr = k(i - 1) == '&' && k(i - 2) != 'a' && k(i - 2) != ')'; int at = i; i = j; Val v;
            if (!outer.empty()) return scoped(outer, n, letters, call, addr);
            if (!call) {
                if (variable(n, v)) return v;
                TypeRef x; x.name = n; x.args = letters; int c = L.find_class(L.plain(x, h), h); if (c >= 0) { v.cls = c; v.t = x; v.type = true; if (k(i) == '{' && !sharp) { auto a = args(nullptr, {}); v.type = false; build(v, (int)a.size(), &a); } return v; }
                if (is(builtin(), n)) { v.t = x; v.type = true; return v; }
                if (!sharp) if (auto q = L.values.find(n); q != L.values.end()) { v.cls = q->second; v.t.name = L.cls[q->second].name; return v; }
                char b = k(at - 1), f = k(i); bool passed = (f == ',' || f == ')' || f == ';' || f == '}') && (b == '(' || b == ',' || b == '=' || b == '&' || b == '{' || b == '?' || b == ':' || w(at - 1) == "return" || b == ')');
                if (passed) { int w_ = -1; if (L.around(h.cls, [&](int o) { if (!L.cls[o].methods.count(n)) return false; w_ = o; return true; })) { if (auto* m = look(w_, n, -1, nullptr); m && !m->prop) { take(*m, w_, n, -1); return thing("function"); } } if (auto q = L.free.find(n); q != L.free.end() && !sharp) { if (auto* m = pick(q->second, -1, nullptr)) link(m->fn, true); return thing("function"); } }
                if (sharp && L.spaces.count(n) && f == '.') { v.space = true; v.t.name = n; return v; }
                if (sharp && f == '.' && own_values(n)) { v.t.name = n; v.type = true; return v; }
                return sharp && isupper((unsigned char)n[0]) && f == '.' ? thing("@") : Val{};
            }
            int c = count(i), z = (int)letters.size();
            if (vars.count(n)) { Val f = vars[n]; auto a = args(nullptr, {}); if (f.cls >= 0 && !sharp) { if (auto* m = look(f.cls, "operator()", (int)a.size(), &a)) { link(m->fn, true); return val(m->ret); } } if (f.t.name == "Func" && !f.t.args.empty()) return arg(f, f.t.args.size() - 1); if (f.t.name == "function" && f.gives.known()) return val(f.gives); return f.t.name == "lambda" && f.gives.known() ? val(f.gives) : Val{}; }
            // a function of this class, of those it inherits, or of those around it
            int where = -1; const Method* m = nullptr; if (L.around(h.cls, [&](int o) { auto q = L.cls[o].methods.find(n); if (q == L.cls[o].methods.end() || (q->second[0].prop)) return false; m = choose(q->second, o, c, nullptr, false, z); if (c < m->lo || c > m->hi) { if (where < 0) where = o; return false; } where = o; return true; }) || where >= 0) if (!(n == L.cls[where].name && !sharp)) { m = look(where, n, c, nullptr, &where, z); Val self; self.cls = h.cls; if (h.cls >= 0) { self.t.name = L.cls[h.cls].name; for (auto& g : L.cls[h.cls].generics) { TypeRef q; q.name = g; self.t.args.push_back(q); } } auto a = args(m, self, where, letters); m = look(where, n, c, &a, &where, z); take(*m, where, n, c); return result(*m, where, self, a, letters); }
            if (!sharp) {
                TypeRef x; x.name = n; x.args = letters; TypeRef pl = L.plain(x, h); int cl = L.find_class(pl, h); if (cl >= 0) { auto a = args(nullptr, {}); v.cls = cl; v.t = pl; build(v, c, &a); return v; }
                if (L.around(h.cls, [&](int o) { return L.cls[o].vars.count(n) > 0; })) { variable(n, v); auto a = args(nullptr, {}); if (k(at - 1) == ':' || k(at - 1) == ',') { if (!v.t.stars) build(v, c, &a); } else if (v.cls >= 0) if (auto* q = look(v.cls, "operator()", c, &a)) link(q->fn, true); return {}; }       // a_(x) before the body
                if (auto q = L.macros.find(n); q != L.macros.end()) { for (auto& [fn, good] : q->second) if (test || !L.fns[fn].test) link(fn, good); args(nullptr, {}); return {}; }
            }
            if (auto q = L.free.find(n); q != L.free.end()) { const Method* g = pick(q->second, c, nullptr); auto a = args(g, {}, -1, letters); bool tie = false; g = pick(q->second, c, &a, &tie); if (g) { if (tie) { for (auto& o : q->second) if (o.fn >= 0 && c >= o.lo && c <= o.hi && (!o.test || test)) link(o.fn, false); } else link(g->fn, true); return result(*g, -1, {}, a, letters); } return {}; }
            // using static Foo;
            if (sharp && !is(builtin(), n)) if (auto q = L.by_name().find(n); q != L.by_name().end() && !theirs(n)) {
                int one = -1; bool two = false; for (auto& [o, mm] : q->second) if (L.cls[o].sharp && !mm->prop && mm->fixed && c >= mm->lo && c <= mm->hi && (!mm->test || test)) { two = two || (one >= 0 && one != o); one = o; }
                if (one >= 0) { m = look(one, n, c, nullptr, &one, z); auto a = args(m, {}, one, letters); m = look(one, n, c, &a, &one, z); if (!two && m) { take(*m, one, n, c); return result(*m, one, {}, a, letters); } return {}; }
            }
            auto a = args(nullptr, {});
            if (is(builtin(), n)) { v.t.name = n; return v; }
            if (n == "move" || n == "forward" || n == "exchange" || n == "ref" || n == "as_const") return a.empty() ? v : a[0];
            if ((n == "make_unique" || n == "make_shared") && !letters.empty()) { v.t.name = "unique_ptr"; v.t.args = {letters[0]}; return v; }
            return thing("?");
        }
        // Free functions of one name: those nearest to here.
        const Method* pick(const vector<Method>& v, int n, const vector<Val>* a, bool* tie = nullptr) const {
            const Method* r = nullptr; int best = -1000; bool two = false;
            for (int pass = 0; pass < 2 && !r; pass++) for (auto& m : v) {
                bool hidden = (m.space == "-" || (m.fn >= 0 && L.fns[m.fn].item->text.starts_with("static "))) && m.file != h.file; if ((hidden && !(pass && L.heads[h.file])) || (m.test && !test)) continue;       // a .h may use what the .cpp that includes it has
                int s = (n < 0 || (n >= m.lo && n <= m.hi) ? 20 : -20) + (m.file == h.file ? 12 : 0) + (m.space == h.space ? 6 : !m.space.empty() && !h.space.empty() && (h.space.starts_with(m.space) || h.space.ends_with(m.space)) ? 4 : m.space.empty() ? 2 : 0) + (m.fn >= 0 ? 3 : 0); if (a) s += 3 * worth(m, -1, *a);
                if (s > best) { best = s; r = &m; two = false; } else if (s == best && m.fn >= 0 && r && r->fn >= 0 && m.file != r->file) two = true;
            }
            if (r && r->fn < 0) for (auto& m : v) if (m.fn >= 0 && (!m.test || test) && m.space != "-" && !L.fns[m.fn].item->text.starts_with("static ") && alike(m, *r)) { r = &m; break; }       // declared here, written elsewhere
            if (tie) *tie = two; return best < -10 && n >= 0 ? nullptr : r;
        }
        Val scoped(const string& outer, const string& n, const vector<TypeRef>& letters, bool call, bool addr) {
            TypeRef o; o.name = Source::last(outer); if (outer.size() > o.name.size() + 2) o.outer = outer.substr(0, outer.size() - o.name.size() - 2); Val v, on; int c = o.name == "std" ? -1 : L.find_class(L.plain(o, h), h);
            TypeRef full; full.name = n; full.outer = outer; full.args = letters; on.cls = c; on.t = o; on.type = true;
            if (!call) {
                if (c >= 0) { if (L.cls[c].choice) { on.type = false; return on; } if (L.cls[c].vars.count(n)) return L.value(L.cls[c].vars.at(n), L.place(c)); if (auto* m = look(c, n, -1, nullptr)) { link(m->fn, true); return thing("function"); } }
                int q = L.find_class(L.plain(full, h), h); if (q >= 0) { v.cls = q; v.t = full; v.type = true; if (k(i) == '{') { auto a = args(nullptr, {}); v.type = false; build(v, (int)a.size(), &a); } return v; }
                if (c < 0 && o.name != "std") if (auto f = L.free.find(n); f != L.free.end() && (addr || strchr(",);}", k(i)))) { if (auto* m = pick(f->second, -1, nullptr)) link(m->fn, true); return thing("function"); }
                return thing("?");
            }
            int cnt = count(i), z = (int)letters.size();
            if (c >= 0) {
                int where = c; const Method* m = look(c, n, cnt, nullptr, &where, z); auto a = args(m, {}, where, letters); if (m) { m = look(c, n, cnt, &a, &where, z); link(m->fn, true); return result(*m, where, {}, a, letters); }
                int q = L.find_class(L.plain(full, h), h); if (q >= 0) { v.cls = q; v.t = full; build(v, cnt, &a); return v; }
                if (n == L.cls[c].name) { on.type = false; build(on, cnt, &a); return on; } return {};
            }
            if (o.name == "std" || o.name == "chrono" || o.name == "filesystem") { auto a = args(nullptr, {}); if (n == "move" || n == "forward" || n == "exchange" || n == "ref" || n == "as_const") return a.empty() ? v : a[0]; if ((n == "make_unique" || n == "make_shared" || n == "make_optional") && !letters.empty()) { Val mk = val(letters[0]); build(mk, cnt, &a); v.t.name = "unique_ptr"; v.t.args = {letters[0]}; return v; } return n == "to_string" ? thing("string") : thing("?"); }
            int q = L.find_class(L.plain(full, h), h); auto f = L.free.find(n); if (q >= 0 && f == L.free.end()) { auto a = args(nullptr, {}); v.cls = q; v.t = full; build(v, cnt, &a); return v; }
            if (f != L.free.end()) { string keep = h.space; h.space = o.name; const Method* g = pick(f->second, cnt, nullptr); h.space = keep; auto a = args(g, {}, -1, letters); h.space = o.name; g = pick(f->second, cnt, &a); h.space = keep; bool inside = g && (g->space.empty() || has(g->space, o.name) || L.spaces.count(o.name) || L.any_alias.count(o.name)); if (g && inside) { link(g->fn, true); return result(*g, -1, {}, a, letters); } return {}; }
            args(nullptr, {}); return thing("?");
        }
        Val suffix(Val v, int end) {
            Reader r(t, sharp);
            for (int n = 0; i < end && n < 400; n++) {
                char c = k(i);
                if (sharp && c == '!' && (k(i + 1) == '.' || k(i + 1) == '[' || k(i + 1) == ')' || k(i + 1) == ';' || k(i + 1) == ',')) { i++; continue; }
                if ((c == '.' || c == 'M') && k(i + 1) == 'a') {
                    if (c == 'M' || (sharp && v.t.name == "Nullable")) v = pointed(v); i++; if (w(i) == "template") i++; string m(w(i++)); vector<TypeRef> letters;
                    if (k(i) == '<') if (int e = r.angle(i); e > 0 && (k(e + 1) == '(' || (sharp && strchr(".);,", k(e + 1))))) { read_letters(i, e, letters); i = e + 1; }
                    if (v.space) { TypeRef x; x.name = m; x.args = letters; int q = L.find_class(x, h); if (q >= 0) { v = {}; v.cls = q; v.t = x; v.type = true; } else if (!L.spaces.count(m)) v = own_values(m) ? thing(m.c_str()) : thing("@"); if (k(i) != '(') continue; }
                    if (k(i) != '(') { v = member(v, m); continue; }
                    int cnt = count(i), where = v.cls, z = (int)letters.size(); const Method* g = v.cls >= 0 ? look(v.cls, m, cnt, nullptr, &where, z) : nullptr; if (g && !(cnt >= g->lo && cnt <= g->hi)) g = nullptr; if (!g && sharp && v.t.name != "@") if (auto x = L.exts.find(m); x != L.exts.end()) { g = extension(x->second, v, cnt, {}, z); where = -1; }
                    Val keep = out_type; out_type = sharp && m.starts_with("Try") && v.cls < 0 ? (holds_pairs(v.t.name) ? arg(v, 1) : arg(v, 0)) : Val{}; auto a = args(g, v, where, letters); out_type = keep; Val u = method(v, m, a, letters);
                    if (sharp && letters.size() == 1 && (!u.known() || u.t.name == "?") && (v.t.name == "@" || m.starts_with("Get") || m.starts_with("Resolve") || m.starts_with("Find") || m == "OfType" || m == "Cast" || m.starts_with("Create"))) u = m == "OfType" || m == "Cast" || m == "Empty" || (m.ends_with("s") && !m.ends_with("ows")) ? many(letters[0]) : val(letters[0]);
                    v = u; continue;
                }
                if (c == '[' && (sharp || k(i + 1) != '[')) { int e = std::min(mate[i], end); if (mate[i] < i) break; i++; while (i < e) { int was = i; expr(e, true); if (i <= was) on(was); else if (k(i) == ',') i++; } past(e); v = index(v); continue; }
                if (c == '(') { auto a = args(nullptr, {}); if (v.cls >= 0 && !v.type && !sharp) { if (auto* m = look(v.cls, "operator()", (int)a.size(), &a)) { link(m->fn, true); v = val(m->ret); continue; } } v = {}; continue; }
                if ((c == '+' && k(i + 1) == '+') || (c == '-' && k(i + 1) == '-')) { i += 2; continue; }
                break;
            }
            return v;
        }
    };
    using ByName = std::unordered_map<string, vector<std::pair<int, const Method*>>>;
    mutable ByName by_name_; mutable std::once_flag once_;
    const ByName& by_name() const { std::call_once(once_, [&] { for (int c = 0; c < (int)cls.size(); c++) for (auto& [n, v] : cls[c].methods) for (auto& m : v) by_name_[n].push_back({c, &m}); }); return by_name_; }
};
