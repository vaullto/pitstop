// Python, JavaScript, TypeScript and Luau, each read into the same small tree: what is defined, assigned, called and
// returned, and where. Reading goes on after a mistake, because the code of an agent is often half written.
#pragma once
#include "outline.h"
#include <memory>

enum class Lang : char { None, Cpp, Sharp, Python, Script, Luau };
inline Lang lang_of(const fs::path& p) {
    static const std::map<string, Lang> known = {{".cs", Lang::Sharp}, {".py", Lang::Python}, {".pyw", Lang::Python}, {".lua", Lang::Luau}, {".luau", Lang::Luau},
        {".js", Lang::Script}, {".mjs", Lang::Script}, {".cjs", Lang::Script}, {".jsx", Lang::Script}, {".ts", Lang::Script}, {".mts", Lang::Script}, {".cts", Lang::Script}, {".tsx", Lang::Script},
        {".html", Lang::Script}, {".htm", Lang::Script}, {".vue", Lang::Script}, {".svelte", Lang::Script}};
    auto i = known.find(lower(p.extension().string())); return i == known.end() ? Lang::Cpp : i->second;
}
inline bool is_script(Lang l) { return l == Lang::Python || l == Lang::Script || l == Lang::Luau; }
// A file that people write, and not one that a tool put together from many others.
inline bool script_file(const fs::path& p) {
    if (!is_script(lang_of(p))) return false; string f = lower(p.filename().string()); for (const char* w : {".min.", ".bundle.", ".d.ts", ".d.mts", ".d.cts", ".d.lua", ".generated.", "-min.", ".pnp."}) if (has(f, w)) return false;
    std::error_code ec; auto n = fs::file_size(p, ec); return ec || n < 1500000;
}

// ---------------------------------------------------------------- the tree
struct Node {
    enum Kind : unsigned char {
        Seq,        // v: statements, or whatever is worked out one after the other
        Func,       // s: name  v: Param...  x: body  y: type of the result  z: decorators
        Param,      // s: name, or x: pattern  y: type  z: default
        Class,      // s: name  v: members  x: bases  z: decorators
        Assign,     // v: targets  x: value  y: type
        Import,     // s: from where  n_: dots before it (Python)  v: Bind...
        Bind,       // s: name here  t: name there, "*" for all of it
        Export,     // x: a declaration or a value  v: Bind...  s: from where
        Return,     // x, also for yield
        Each,       // v: targets  x: what it goes through
        With,       // v: targets  x: value
        Global,     // v: Name...
        Name, Attr, // s: name  x: of what
        Index,      // x[y]
        Call,       // x(v...)
        Kw,         // s = x, in a call
        Spread,     // ...x
        Dict,       // v: Field, Spread
        Field,      // s: name, or y: key  x: value
        List,       // v: elements  x: the loops of a comprehension
        Str, Lit,
        Alt,        // one of v  x: what decides
        Op,         // s: operator  v
        Cast        // x as y
    };
    enum Flag : unsigned { Async = 1, Static = 2, ClassM = 4, Getter = 8, Setter = 16, Rest = 32, KwRest = 64, Arrow = 128, New = 256, Colon = 512, Decl = 1024, Scope = 2048, Star = 4096, Default = 8192, TypeOnly = 16384,
        Aug = 32768, Var = 65536, Maybe = 131072, Yield = 262144, Const = 1u << 19, Test = 1u << 20, Tpl = 1u << 21, Jsx = 1u << 22, Tuple = 1u << 23, NoBody = 1u << 24, Iface = 1u << 25, Enum = 1u << 26, Loops = 1u << 27, Ctor = 1u << 28, Member = 1u << 29, Fixed = 1u << 30 };
    Kind k; unsigned f; int line, last; uint32_t a, b; string_view s, t; Node** v; uint32_t n; Node *x, *y, *z; int ref, aux;
    Node* const* begin() const { return v; }
    Node* const* end() const { return v + n; }
    bool is(unsigned flag) const { return f & flag; }
};
class Arena {
    vector<std::unique_ptr<char[]>> blocks; size_t left = 0; char* at = nullptr;
public:
    void* get(size_t n) { n = (n + 7) & ~size_t(7); if (n > left) { left = std::max<size_t>(n, 65536); blocks.emplace_back(new char[left]); at = blocks.back().get(); } void* r = at; at += n; left -= n; return r; }
};
struct Tree {
    std::shared_ptr<const string> text; Arena arena; Node* top = nullptr; Lang lang = Lang::None; bool module_ = false; int lines = 1;
    vector<std::pair<uint32_t, uint32_t>> blank;        // comments and the insides of strings
    string error; int error_line = 0; vector<string_view> known;       // names that a comment declares: /* global $ */
    vector<string> scripts;                             // <script src="...">
    bool odd = false;                                   // uses exec, loadstring and the like, so nothing is sure to be missing
    struct Unit { int line, last; uint32_t a, b, from, to; uint64_t hash; }; vector<Unit> units;      // JavaScript: one statement at the top of the file, its nodes in `top`, and a number that only code changes
    Node* make(Node::Kind k, int line, size_t a, string_view name = {}) { auto* n = new (arena.get(sizeof(Node))) Node{}; n->k = k; n->line = n->last = line; n->a = n->b = (uint32_t)a; n->s = name; n->ref = n->aux = -1; return n; }
    void kids(Node* n, const vector<Node*>& v) { n->n = (uint32_t)v.size(); n->v = v.empty() ? nullptr : (Node**)arena.get(v.size() * sizeof(Node*)); for (size_t i = 0; i < v.size(); i++) n->v[i] = v[i]; }
};
struct Token { char k; int line; uint32_t a, b; };        // n: name  #: number  s: string  o: sign  N: end of a line  > <: further in and out  0: the end

inline bool letter(char c) { return isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }
inline bool letter_or_digit(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }

class TokenReader {
protected:
    Tree& T; string_view s; vector<Token> t; size_t p = 0; int deep = 0;
    using N = Node;
    TokenReader(Tree& tree, string_view text) : T(tree), s(text) {}
    string_view text(size_t i) const { return s.substr(t[i].a, t[i].b - t[i].a); }
    bool is(size_t i, string_view w) const { return i < t.size() && (t[i].k == 'o' || t[i].k == 'n') && text(i) == w; }
    bool at(string_view w) const { return is(p, w); }
    bool eat(string_view w) { if (!at(w)) return false; p++; return true; }
    Node* make(Node::Kind k, size_t tok, string_view name = {}) { return T.make(k, t[tok].line, t[tok].a, name); }
    Node* ended(Node* n) { size_t q = p ? p - 1 : 0; while (q && (t[q].k == 'N' || t[q].k == '<' || t[q].k == '>')) q--; int l = t[q].line; if (t[q].k == 's') l += (int)std::count(s.begin() + t[q].a, s.begin() + t[q].b, '\n'); n->last = std::max(n->line, l); n->b = t[q].b; return n; }
    Node* seq(const vector<Node*>& v, size_t from) { auto* n = make(N::Seq, from); T.kids(n, v); return ended(n); }
    void wrong(const string& what, int line = 0) { if (T.error.empty()) { T.error = what; T.error_line = line ? line : t[std::min(p, t.size() - 1)].line; } }
    string shown() const { return t[p].k == 0 ? "the end of the file" : t[p].k == 'N' ? "the end of the line" : "'" + clip(string(text(p)), 40) + "'"; }
    struct Deeper { int& d; explicit Deeper(int& x) : d(x) { d++; } ~Deeper() { d--; } };
    void hide(size_t a, size_t b) { if (b > a) T.blank.push_back({(uint32_t)a, (uint32_t)b}); }
};

// ---------------------------------------------------------------- Python
class PythonReader : TokenReader {
    bool in_type = false;
    static bool prefix(char c) { return c && strchr("rRbBuUfFtT", c); }
    void scan(size_t i, const size_t n, int line, bool inside) {
        vector<int> in = {0}; int depth = inside ? 1 : 0; bool fresh = !inside; auto push = [&](char k, size_t a, size_t b) { t.push_back({k, line, (uint32_t)a, (uint32_t)b}); };
        while (i < n) {
            if (fresh && !depth) {
                int col = 0; size_t q = i; for (; q < n && (s[q] == ' ' || s[q] == '\t' || s[q] == '\f'); q++) col = s[q] == '\t' ? (col / 8 + 1) * 8 : s[q] == '\f' ? 0 : col + 1;
                if (q < n && s[q] == '#') { size_t a = q; while (q < n && s[q] != '\n') q++; hide(a, q); } if (q < n && s[q] == '\r') q++; if (q >= n) { i = n; break; } if (s[q] == '\n') { line++; i = q + 1; continue; }
                i = q; if (col > in.back()) { in.push_back(col); push('>', i, i); } else while (col < in.back()) { in.pop_back(); push('<', i, i); } if (col != in.back()) { t.push_back({'N', line, (uint32_t)i, (uint32_t)i}); wrong("unindent does not match any outer indentation level", line); in.push_back(col); } fresh = false;
            }
            char c = s[i], d = i + 1 < n ? s[i + 1] : 0;
            if (c == '\n') { if (!depth && !t.empty() && t.back().k != 'N') push('N', i, i); fresh = !depth; line++; i++; continue; }
            if (isspace((unsigned char)c)) { i++; continue; }
            if (c == '\\' && (d == '\n' || d == '\r')) { i += d == '\r' ? 3 : 2; line++; continue; }
            if (c == '#') { size_t a = i; while (i < n && s[i] != '\n') i++; hide(a, i); continue; }
            size_t q = i; if (prefix(c)) { q++; if (q < n && prefix(s[q]) && tolower((unsigned char)s[q]) != tolower((unsigned char)c)) q++; } if (q < n && (s[q] == '"' || s[q] == '\'')) {
                char e = s[q]; bool three = s.substr(q, 3) == string(3, e), raw = false; bool holes = false; for (size_t k = i; k < q; k++) { char x = (char)tolower((unsigned char)s[k]); raw = raw || x == 'r'; holes = holes || x == 'f' || x == 't'; } size_t k = q + (three ? 3 : 1); int from = line;
                while (k < n) { if (holes && s[k] == '{') { if (k + 1 < n && s[k + 1] == '{') { k += 2; continue; } if (size_t z = past_hole(k + 1, n, e, three); z != s.npos) { for (; k < z; k++) if (s[k] == '\n') line++; continue; } } if (s[k] == '\\') { if (!raw && s.substr(k, 3) == "\\N{") { k += 2; while (k < n && s[k] != '}' && s[k] != '\n') k++; continue; } if (k + 1 < n && s[k + 1] == '\n') line++; k += 2; continue; } if (s[k] == '\n') { if (!three) break; line++; } if (s[k] == e && (!three || s.substr(k, 3) == string(3, e))) { k += three ? 3 : 1; goto closed; } k++; }
                k = std::min(k, n); wrong("this string is never closed", from);
            closed: t.push_back({'s', from, (uint32_t)i, (uint32_t)k}); i = k; continue; }
            if (letter(c)) { size_t a = i; while (i < n && letter_or_digit(s[i])) i++; push('n', a, i); continue; }
            if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)d))) { size_t a = i; while (i < n && (letter_or_digit(s[i]) || s[i] == '.' || ((s[i] == '+' || s[i] == '-') && tolower((unsigned char)s[i - 1]) == 'e' && !s.substr(a, 2).starts_with("0x")))) i++; push('#', a, i); continue; }
            size_t w = 1; for (const char* o : {"**=", "//=", ">>=", "<<=", "...", "!=", "->", ":=", "==", "<=", ">=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "@=", "**", "//", "<<", ">>"}) if (size_t l = strlen(o); i + l <= n && s.compare(i, l, o) == 0) { w = l; break; }
            if (c == '(' || c == '[' || c == '{') depth++; else if ((c == ')' || c == ']' || c == '}') && depth) depth--; push('o', i, i + w); i += w;
        }
        if (!inside) { if (!t.empty() && t.back().k != 'N') push('N', n, n); while (in.size() > 1) { in.pop_back(); push('<', n, n); } } push(0, n, n); T.lines = std::max(T.lines, line);
    }
    // Past the } of a hole that begins at k, or npos when it never ends. Quotes in it are those of other strings.
    size_t past_hole(size_t k, size_t n, char quote, bool three) const {
        for (int d = 0; k < n; k++) {
            char c = s[k]; if (c == '\n' && !three) return s.npos; if (c == '{' || c == '[' || c == '(') d++; else if (c == ']' || c == ')') d--; else if (c == '}') { if (d <= 0) return k + 1; d--; }
            else if (c == '"' || c == '\'') { bool t3 = s.substr(k, 3) == string(3, c); if (three && t3 && c == quote) return s.npos; size_t z = k + (t3 ? 3 : 1); for (;; z++) { if (z >= n || (s[z] == '\n' && !t3)) return s.npos; if (s[z] == '\\') { z++; continue; } if (s[z] == c && (!t3 || s.substr(z, 3) == string(3, c))) break; } k = z + (t3 ? 2 : 0); }
        }
        return s.npos;
    }
    PythonReader(Tree& tree, string_view all, size_t a, size_t b, int line) : TokenReader(tree, all) { scan(a, b, line, true); }

    // ---- values
    static bool keyword(string_view w) { static const std::set<string_view> k = {"and", "or", "not", "if", "else", "elif", "for", "in", "is", "lambda", "def", "class", "return", "while", "with", "as", "try", "except", "finally", "raise", "import", "from", "pass", "break", "continue", "global", "nonlocal", "del", "assert", "async", "await", "yield"}; return k.count(w); }
    Node* strings() {
        auto* n = make(N::Str, p); vector<Node*> holes; bool plain = true;
        for (size_t from = p; t[p].k == 's'; p++) {
            size_t a = t[p].a, b = t[p].b, q = a; bool f = false, raw = false; while (s[q] != '"' && s[q] != '\'') { char c = (char)tolower((unsigned char)s[q]); f = f || c == 'f' || c == 't'; raw = raw || c == 'r'; q++; }
            bool three = b - q >= 6 && s.substr(q, 3) == string(3, s[q]); size_t i = q + (three ? 3 : 1), e = b - (three ? 3 : 1); if (e < i || b > s.size()) e = i; hide(a, q); size_t at_ = q + 1; if (p == from && !f) n->s = s.substr(i, e - i); else plain = false; int line = t[p].line; for (size_t k = q; k < i; k++) if (s[k] == '\n') line++;
            if (f) hole(i, e, line, at_, holes, raw); hide(at_, b);
            if (in_type && !f && e > i && e - i < 300 && p == from) { string was = T.error; PythonReader r(T, s, i, e, line); r.in_type = true; auto* x = r.value(); bool fine = r.t[r.p].k == 0 && T.error == was; T.error = was; if (fine) { p++; return x; } }
        }
        if (!plain) n->s = {}; if (!holes.empty()) { n->k = N::Op; n->f |= N::Tpl; T.kids(n, holes); } return ended(n);
    }
    void hole(size_t i, size_t e, int line, size_t& shown_to, vector<Node*>& out, bool raw) {
        for (; i < e; i++) {
            if (s[i] == '\n') line++; if (s[i] == '\\' && !raw) { if (s.substr(i, 3) == "\\N{") while (i < e && s[i] != '}') i++; else i++; continue; } if (s[i] != '{') continue; if (i + 1 < e && s[i + 1] == '{') { i++; continue; }
            size_t a = i + 1, k = a, stop = 0; int d = 0, l2 = line; char in = 0;
            for (; k < e; k++) { char c = s[k]; if (c == '\n') l2++; if (in) { if (c == '\\') k++; else if (c == in) in = 0; continue; } if (c == '"' || c == '\'') { in = c; continue; } if (c == '(' || c == '[' || c == '{') d++; else if ((c == ')' || c == ']') && d) d--; else if (c == '}') { if (!d) break; d--; } else if (!d && !stop && (c == ':' || (c == '!' && k + 1 < e && s[k + 1] != '='))) stop = k; else if (!d && !stop && c == '=' && k + 1 < e && (s[k + 1] == '}' || s[k + 1] == ':' || s[k + 1] == '!') && !strchr("=!<>", s[k - 1])) stop = k; }
            size_t z = stop ? stop : k; hide(shown_to, a); PythonReader r(T, s, a, z, line); if (r.t[0].k) out.push_back(r.values()); shown_to = z; if (stop && s[stop] == ':') hole(stop + 1, k, l2, shown_to, out, raw); i = k; line = l2;
        }
    }
    Node* name(size_t i) { auto* n = make(N::Name, i, text(i)); n->b = t[i].b; if (in_type) n->f |= N::TypeOnly; return n; }
    void loops(Node* to, size_t from) {        // for x in y if z ...
        vector<Node*> v; while (at("for") || (at("async") && is(p + 1, "for"))) { eat("async"); auto* e = make(N::Each, p); p++; vector<Node*> g; targets(g, "in"); T.kids(e, g); if (!eat("in")) wrong("expected 'in' after the names of this loop, got " + shown()); e->x = operators(); v.push_back(ended(e)); while (eat("if")) v.push_back(operators()); }
        to->x = seq(v, from); to->x->f |= N::Scope;
    }
    void targets(vector<Node*>& v, string_view until) { do { if (at(until)) break; if (eat("*")) {} v.push_back(trailers(atom())); } while (eat(",")); }
    Node* atom() {
        Deeper d(deep); size_t from = p; const Token c = t[p]; if (deep > 300) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); }
        if (c.k == 's') return strings(); if (c.k == '#') { p++; return make(N::Lit, from, text(from)); }
        if (c.k == 'n') {
            string_view w = text(p); if (w == "lambda") { p++; auto* f = make(N::Func, from); f->f |= N::Arrow; f->v = nullptr; params(f, ":"); eat(":"); f->x = value(); return ended(f); }
            if (w == "await") { p++; return trailers(atom()); } if (w == "not") { p++; auto* o = make(N::Op, from, "not"); T.kids(o, {operand()}); return o; }
            if (w == "yield") { p++; auto* y = make(N::Return, from); y->f |= N::Yield; bool all = eat("from"); if (t[p].k && t[p].k != 'N' && !at(")") && !at("]") && !at("}") && !at("=")) y->x = values(); if (all && y->x) { auto* e = make(N::Spread, from); e->x = y->x; y->x = e; } return ended(y); }
            if (w == "None" || w == "True" || w == "False") { p++; return make(N::Lit, from, w); } if (keyword(w)) { wrong("unexpected " + shown()); return make(N::Lit, from); } p++; return name(from);
        }
        if (at("(")) {
            p++; if (eat(")")) { auto* l = make(N::List, from); l->f |= N::Tuple; return ended(l); } auto* first = at("*") ? star() : value();
            if (at("for") || at("async")) { auto* l = make(N::List, from); T.kids(l, {first}); loops(l, from); close(")", from); return ended(l); }
            if (at(",")) { vector<Node*> v = {first}; while (eat(",")) { if (at(")")) break; v.push_back(at("*") ? star() : value()); } close(")", from); auto* l = make(N::List, from); l->f |= N::Tuple; T.kids(l, v); return ended(l); }
            close(")", from); return first;
        }
        if (at("[")) { p++; auto* l = make(N::List, from); vector<Node*> v; while (t[p].k && !at("]")) { size_t was = p; v.push_back(at("*") ? star() : value()); if (v.size() == 1 && (at("for") || at("async"))) { T.kids(l, v); loops(l, from); break; } if (!eat(",")) break; if (p == was) break; } T.kids(l, v); close("]", from); return ended(l); }
        if (at("{")) {
            p++; auto* l = make(N::Dict, from); vector<Node*> v; bool set = false;
            while (t[p].k && !at("}")) {
                size_t was = p; if (eat("**")) { auto* e = make(N::Spread, was); e->x = operand_all(); v.push_back(e); } else if (at("*")) { set = true; v.push_back(star()); }
                else { auto* key = value(); if (eat(":")) { auto* f = make(N::Field, was); f->x = value(); if (key->k == N::Str && key->s.size()) f->s = key->s; else f->y = key; v.push_back(ended(f)); } else { set = true; v.push_back(key); } }
                if (v.size() == 1 && (at("for") || at("async"))) { T.kids(l, v); loops(l, from); break; } if (!eat(",") || p == was) break;
            }
            if (set) l->k = N::List; T.kids(l, v); close("}", from); return ended(l);
        }
        if (at("...") ) { p++; return make(N::Lit, from); }
        if (at("-") || at("+") || at("~")) { auto op = text(p); p++; auto* o = make(N::Op, from, op); T.kids(o, {operand()}); return o; }
        if (at("*") || at("**")) return star();
        wrong("unexpected " + shown()); if (t[p].k == 'o' && !at(")") && !at("]") && !at("}") && !at(":") && !at(",") && !at("=")) p++; return make(N::Lit, from);
    }
    void close(string_view w, size_t from) { if (!eat(w)) { wrong("expected '" + string(w) + "' to close '" + string(text(from)) + "'" + (t[from].line != t[p].line ? " from line " + std::to_string(t[from].line) : "") + ", got " + shown()); } }
    Node* star() { size_t from = p; p++; auto* e = make(N::Spread, from); e->x = operand_all(); return ended(e); }
    Node* trailers(Node* n) {
        for (;;) {
            size_t from = p; if (at(".") ) { p++; if (t[p].k != 'n') { wrong("expected a name after '.', got " + shown()); return n; } auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; p++; a->x = n; n = a; }
            else if (at("(")) { auto* c = make(N::Call, from); c->a = n->a; c->line = n->line; c->x = n; p++; vector<Node*> v; arguments(v, ")"); close(")", from); T.kids(c, v); n = ended(c); }
            else if (at("[")) {
                auto* c = make(N::Index, from); c->x = n; p++; vector<Node*> v; bool was_type = in_type; if (n->s == "Literal") in_type = false; do { if (at("]")) break; size_t q = p; Node* e = at(":") ? nullptr : at("*") ? star() : value(); if (at(":")) { vector<Node*> parts; if (e) parts.push_back(e); while (eat(":")) if (!at(":") && !at("]") && !at(",")) parts.push_back(value()); e = make(N::Op, q, ":"); T.kids(e, parts); } v.push_back(e); } while (eat(","));
                in_type = was_type; close("]", from); if (v.size() == 1) c->y = v[0]; else { c->y = make(N::List, from); c->y->f |= N::Tuple; T.kids(c->y, v); } n = ended(c);
            } else return n;
        }
    }
    void arguments(vector<Node*>& v, string_view until) {
        bool was = in_type; in_type = false;
        while (t[p].k && !at(until)) {
            size_t from = p; if (eat("**")) { auto* e = make(N::Spread, from); e->f |= N::KwRest; e->x = value(); v.push_back(e); } else if (at("*")) v.push_back(star());
            else if (t[p].k == 'n' && is(p + 1, "=")) { auto* k = make(N::Kw, p, text(p)); p += 2; k->x = value(); v.push_back(ended(k)); }
            else { auto* e = value(); if (at("for") || at("async")) { auto* l = make(N::List, from); T.kids(l, {e}); loops(l, from); e = l; } v.push_back(e); }
            if (!eat(",")) break; if (p == from) break;
        }
        in_type = was;
    }
    Node* operand() { auto* n = atom(); if (n->k == N::Lit && t[p].k != 'o') return n; return trailers(n); }
    bool operator_here(string_view& op) const {
        if (t[p].k == 'n') { op = text(p); if (op == "and" || op == "or" || op == "in" || op == "is") return true; if (op == "not" && is(p + 1, "in")) return true; return false; }
        if (t[p].k != 'o') return false; static const std::set<string_view> o = {"+", "-", "*", "/", "//", "%", "@", "**", "<<", ">>", "&", "|", "^", "<", ">", "<=", ">=", "==", "!="}; op = text(p); return o.count(op);
    }
    Node* operand_all() { return operators(); }
    Node* operators() {
        size_t from = p; vector<Node*> alts, seg = {operand()}; string_view op, first; int ops = 0;
        auto done = [&] { Node* n = seg[0]; if (seg.size() > 1) { n = make(N::Op, from, ops == 1 ? first : string_view("?")); if (ops > 1 && first == "|") n->s = first; n->a = seg[0]->a; T.kids(n, seg); ended(n); } seg.clear(); ops = 0; return n; };
        while (operator_here(op)) {
            bool either = op == "and" || op == "or"; p++; if (op == "not") p++; if (op == "is") eat("not"); if (either) alts.push_back(done()); else { if (!ops++) first = op; else if (first != op) first = "?"; } seg.push_back(operand());
        }
        auto* n = done(); if (alts.empty()) return n; alts.push_back(n); auto* a = make(N::Alt, from); a->a = alts[0]->a; T.kids(a, alts); return ended(a);
    }
    Node* value() {        // with := and ... if ... else ...
        Deeper d(deep); size_t from = p; if (t[p].k == 'n' && is(p + 1, ":=")) { auto* a = make(N::Assign, p); a->f |= N::Decl; auto* n = name(p); p += 2; a->x = value(); T.kids(a, {n}); return ended(a); }
        auto* n = operators(); if (at("if")) { p++; auto* c = operators(); auto* a = make(N::Alt, from); a->a = n->a; a->x = c; if (!eat("else")) { if (!at(")") && !at("]") && !at("}")) wrong("expected 'else' after the condition, got " + shown()); T.kids(a, {n}); } else T.kids(a, {n, value()}); return ended(a); }
        return n;
    }
    Node* pattern() { size_t from = p; auto* n = at("*") ? star() : operators(); if (!at(",")) return n; vector<Node*> v = {n}; while (eat(",")) { if (at(":") || at("if")) break; v.push_back(at("*") ? star() : operators()); } auto* l = make(N::List, from); T.kids(l, v); return ended(l); }
    Node* values() {       // a, b, *c
        size_t from = p; auto* n = at("*") ? star() : value(); if (!at(",")) return n; vector<Node*> v = {n}; while (eat(",")) { if (t[p].k == 'N' || t[p].k == 0 || at("=") || at(")") || at("]") || at("}") || at(":") || at(";") || at("in")) break; size_t was = p; v.push_back(at("*") ? star() : value()); if (p == was) break; }
        auto* l = make(N::List, from); l->f |= N::Tuple; T.kids(l, v); return ended(l);
    }
    Node* typed() { bool was = in_type; in_type = true; auto* n = value(); in_type = was; return n; }

    // ---- statements
    void params(Node* f, string_view until) {
        vector<Node*> v; bool kwonly = false;
        while (t[p].k && !at(until)) {
            size_t from = p; unsigned fl = 0; if (eat("/")) { if (!eat(",")) break; continue; } if (eat("**")) fl = N::KwRest; else if (eat("*")) { if (eat(",")) { kwonly = true; continue; } fl = N::Rest; }
            if (t[p].k != 'n' || keyword(text(p))) { wrong("expected the name of a parameter, got " + shown()); break; } auto* q = make(N::Param, p, text(p)); q->b = t[p].b; p++; q->f |= fl | (kwonly ? (unsigned)N::Const : 0u); if (fl == N::Rest) kwonly = true;
            if (until == ")" && eat(":")) q->y = at("*") ? star() : typed(); if (eat("=")) q->z = value(); v.push_back(q); if (!eat(",")) break; if (p == from) break;
        }
        T.kids(f, v);
    }
    void skip_brackets() { int d = 0; do { if (at("[") || at("(") || at("{")) d++; else if (at("]") || at(")") || at("}")) d--; p++; } while (t[p].k && d > 0); }
    void rest_of_line() { while (t[p].k && t[p].k != 'N') p++; if (t[p].k == 'N') p++; }
    Node* block() {
        vector<Node*> v; size_t from = p; if (!eat(":")) { wrong("expected ':', got " + shown()); rest_of_line(); if (t[p].k != '>') return seq(v, from); } else if (t[p].k != 'N') { line(v); return seq(v, from); } else p++;
        if (t[p].k != '>') { wrong("expected an indented block after line " + std::to_string(t[from].line)); return seq(v, from); } p++; body(v); return seq(v, from);
    }
    void body(vector<Node*>& v) { while (t[p].k && t[p].k != '<') { size_t was = p; if (t[p].k == '>') { wrong("unexpected indent"); p++; body(v); continue; } statement(v); if (p == was) p++; } if (t[p].k == '<') p++; }
    void line(vector<Node*>& v) { do { if (t[p].k == 'N') break; size_t was = p; small(v); if (p == was) break; } while (eat(";")); if (t[p].k == 'N') p++; else if (t[p].k && t[p].k != '<') { wrong("unexpected " + shown()); rest_of_line(); } }
    Node* dotted() { size_t from = p; while (at(".") || at("...")) p++; if (t[p].k == 'n' && !at("import")) { p++; while (at(".") && p + 1 < t.size() && t[p + 1].k == 'n') p += 2; } auto* n = make(N::Name, from); if (p > from) { n->s = s.substr(t[from].a, t[p - 1].b - t[from].a); n->b = t[p - 1].b; } return n; }
    void small(vector<Node*>& v) {
        size_t from = p; if (t[p].k == 'n') {
            string_view w = text(p);
            if (w == "return") { p++; auto* r = make(N::Return, from); if (t[p].k != 'N' && !at(";")) r->x = values(); v.push_back(ended(r)); return; }
            if (w == "pass" || w == "break" || w == "continue") { p++; return; }
            if (w == "raise") { p++; if (t[p].k == 'N' || at(";")) return; v.push_back(value()); if (eat("from")) v.push_back(value()); return; }
            if (w == "global" || w == "nonlocal") { p++; auto* g = make(N::Global, from, w); vector<Node*> g2; while (t[p].k == 'n') { g2.push_back(name(p)); p++; if (!eat(",")) break; } T.kids(g, g2); v.push_back(g); return; }
            if (w == "del") { p++; auto* d = make(N::Seq, from); vector<Node*> q = {values()}; T.kids(d, q); v.push_back(d); return; }
            if (w == "assert") { p++; v.push_back(value()); if (eat(",")) v.push_back(value()); return; }
            if (w == "import") { p++; auto* i = make(N::Import, from); vector<Node*> b; do { auto* d = dotted(); if (d->s.empty()) { wrong("expected a module after 'import', got " + shown()); break; } auto* x = make(N::Bind, p - 1, d->s); x->a = d->a; x->b = d->b; x->line = d->line; x->t = d->s; x->f |= N::Star; if (eat("as") && t[p].k == 'n') { x->s = text(p); x->f &= ~(unsigned)N::Star; x->a = t[p].a; x->b = t[p].b; p++; } b.push_back(x); } while (eat(",")); T.kids(i, b); v.push_back(ended(i)); return; }
            if (w == "from" ) {
                p++; auto* i = make(N::Import, from); auto* d = dotted(); i->s = d->s; i->a = d->a; i->b = d->b; i->f |= N::Member; if (!eat("import")) { wrong("expected 'import', got " + shown()); return; } size_t open = p; bool many = eat("("); vector<Node*> b;
                if (at("*")) { auto* x = make(N::Bind, p, "*"); x->t = "*"; p++; b.push_back(x); i->f |= N::Star; } else while (t[p].k == 'n') { auto* x = make(N::Bind, p, text(p)); x->t = text(p); x->b = t[p].b; p++; if (eat("as") && t[p].k == 'n') { x->s = text(p); p++; } b.push_back(x); if (!eat(",")) break; }
                if (many) close(")", open); if (b.empty()) wrong("expected a name after 'import', got " + shown()); T.kids(i, b); v.push_back(ended(i)); return;
            }
            if (w == "type" && p + 1 < t.size() && t[p + 1].k == 'n' && (is(p + 2, "=") || is(p + 2, "["))) { p++; auto* a = make(N::Assign, from); a->f |= N::Decl | N::TypeOnly; auto* n = name(p++); if (at("[")) skip_brackets(); if (eat("=")) a->x = typed(); T.kids(a, {n}); v.push_back(ended(a)); return; }
        }
        auto* n = values();
        if (at(":") && (n->k == N::Name || n->k == N::Attr || n->k == N::Index)) { p++; auto* a = make(N::Assign, from); a->f |= N::Decl; a->y = typed(); if (eat("=")) a->x = values(); T.kids(a, {n}); v.push_back(ended(a)); return; }
        if (at("=")) { vector<Node*> g = {n}; Node* x = nullptr; while (eat("=")) { if (x) g.push_back(x); x = values(); } auto* a = make(N::Assign, from); a->f |= N::Decl; a->x = x; T.kids(a, g); v.push_back(ended(a)); return; }
        if (t[p].k == 'o' && text(p).size() > 1 && text(p).back() == '=' && !at("==") && !at("!=") && !at("<=") && !at(">=") && !at(":=")) { auto op = text(p); p++; auto* a = make(N::Assign, from, op); a->f |= N::Decl | N::Aug; a->x = values(); T.kids(a, {n}); v.push_back(ended(a)); return; }
        v.push_back(n);
    }
    static void captured(Node* n, vector<Node*>& v, Tree& T) {        // the names that a pattern of `case` binds
        if (!n) return; if (n->k == N::Name) { if (n->s != "_") v.push_back(n); return; } if (n->k == N::Attr) return; if (n->k == N::Call || n->k == N::List || n->k == N::Dict || n->k == N::Alt || n->k == N::Op) for (auto* c : *n) captured(c, v, T);
        if (n->k == N::Kw || n->k == N::Field || n->k == N::Spread) captured(n->x, v, T);
    }
    bool match_here() const { if (!is(p, "match") || is(p + 1, "=") || is(p + 1, ".") || is(p + 1, ",") || is(p + 1, ")") || is(p + 1, ":")) return false; size_t q = p; while (q < t.size() && t[q].k && t[q].k != 'N') q++; return q > p + 1 && is(q - 1, ":") && q + 2 < t.size() && t[q + 1].k == '>' && is(q + 2, "case"); }
    void statement(vector<Node*>& v) {
        Deeper d(deep); size_t from = p; if (deep > 200) { wrong("too many blocks inside each other"); p = t.size() - 1; return; } vector<Node*> deco; while (at("@")) { p++; deco.push_back(value()); if (t[p].k == 'N') p++; }
        bool async = false; if (at("async") && (is(p + 1, "def") || is(p + 1, "for") || is(p + 1, "with"))) { p++; async = true; }
        if (at("def")) {
            size_t def = p; p++; auto* f = make(N::Func, from); f->f |= N::Decl | (async ? (unsigned)N::Async : 0u); if (t[p].k == 'n') { f->s = text(p); f->a = t[p].a; f->aux = t[p].line; p++; } else wrong("expected the name of the function, got " + shown());
            if (!deco.empty()) f->z = seq(deco, from); if (at("[")) skip_brackets(); size_t open = p; if (eat("(")) { params(f, ")"); close(")", open); } else wrong("expected '(' after the name of the function, got " + shown()); if (eat("->")) f->y = typed(); f->t = s.substr(t[def].a, t[p].a - t[def].a); f->x = block(); v.push_back(ended(f)); return;
        }
        if (at("class")) {
            size_t def = p; p++; auto* c = make(N::Class, from); if (t[p].k == 'n') { c->s = text(p); c->a = t[p].a; c->aux = t[p].line; p++; } else wrong("expected the name of the class, got " + shown()); if (!deco.empty()) c->z = seq(deco, from); if (at("[")) skip_brackets();
            if (at("(")) { size_t open = p++; vector<Node*> b; arguments(b, ")"); close(")", open); c->x = seq(b, open); } c->t = s.substr(t[def].a, t[p].a - t[def].a); auto* q = block(); c->v = q->v; c->n = q->n; v.push_back(ended(c)); return;
        }
        if (!deco.empty()) { wrong("expected a function or a class after the decorator, got " + shown()); return; }
        if (at("if") || at("while")) { p++; v.push_back(value()); v.push_back(block()); while (at("elif")) { p++; v.push_back(value()); v.push_back(block()); } if (at("else")) { p++; v.push_back(block()); } return; }
        if (at("for")) { auto* e = make(N::Each, p); p++; vector<Node*> g; size_t open = p; if (eat("(")) { targets(g, ")"); if (!eat(")") || (!at("in") && !at(","))) { p = open; g.clear(); targets(g, "in"); } else if (eat(",")) targets(g, "in"); } else targets(g, "in"); T.kids(e, g); if (!eat("in")) wrong("expected 'in' after the names of this loop, got " + shown()); e->x = values(); v.push_back(ended(e)); v.push_back(block()); if (at("else")) { p++; v.push_back(block()); } return; }
        if (at("try")) { p++; v.push_back(block()); while (at("except")) { p++; eat("*"); if (!at(":")) { size_t q = p; auto* x = values(); if (eat("as") && t[p].k == 'n') { auto* w = make(N::With, q); w->x = x; w->f |= N::TypeOnly; T.kids(w, {name(p++)}); v.push_back(w); } else v.push_back(x); } v.push_back(block()); } if (at("else")) { p++; v.push_back(block()); } if (at("finally")) { p++; v.push_back(block()); } return; }
        if (at("with")) {
            p++; size_t open = p; auto items = [&](bool inside) { do { if (inside && at(")")) break; size_t q = p; auto* x = value(); auto* w = make(N::With, q); w->x = x; if (eat("as")) { vector<Node*> g; size_t b = p; if (eat("(")) { targets(g, ")"); eat(")"); } else g.push_back(trailers(atom())); (void)b; T.kids(w, g); } v.push_back(ended(w)); } while (eat(",")); };
            // with (a as b, c as d):   or   with (yield x):   or   with (a): - the first is told by what stands after the bracket
            size_t had = v.size(); bool many = false; if (at("(")) { int k = 0; size_t q = p; do { if (is(q, "(") || is(q, "[") || is(q, "{")) k++; else if (is(q, ")") || is(q, "]") || is(q, "}")) k--; else if (k == 1 && (is(q, "as") || is(q, ","))) many = true; q++; } while (q < t.size() && t[q].k && k > 0); many = many && is(q, ":"); }
            if (many) { p++; items(true); close(")", open); } else items(false); (void)had; v.push_back(block()); return;
        }
        if (match_here()) { p++; v.push_back(values()); p++; if (t[p].k == 'N') p++; p++; while (at("case")) { p++; size_t q = p; auto* pat = pattern(); while (eat("as") && t[p].k == 'n') { auto* l = make(N::List, q); T.kids(l, {pat, name(p++)}); pat = l; if (at("|") || at(",")) { p++; auto* l2 = make(N::List, q); T.kids(l2, {pat, pattern()}); pat = l2; } } vector<Node*> g; captured(pat, g, T); auto* w = make(N::With, q); w->f |= N::TypeOnly; T.kids(w, g); v.push_back(w); v.push_back(pat); if (eat("if")) v.push_back(value()); v.push_back(block()); } if (t[p].k == '<') p++; return; }
        if (at("elif") || at("else") || at("except") || at("finally")) { wrong("'" + string(text(p)) + "' without its beginning"); p++; while (t[p].k && t[p].k != 'N' && !at(":")) p++; v.push_back(block()); return; }
        line(v);
    }
public:
    explicit PythonReader(Tree& tree) : TokenReader(tree, *tree.text) { size_t bom = s.starts_with("\xef\xbb\xbf") ? 3 : 0; scan(bom, s.size(), 1, false); vector<Node*> v; while (t[p].k) { size_t was = p; if (t[p].k == '>') { wrong("unexpected indent"); p++; continue; } if (t[p].k == '<') { p++; continue; } statement(v); if (p == was) p++; } T.top = seq(v, 0); T.top->line = 1; T.top->last = T.lines; T.module_ = true; }
};

// ---------------------------------------------------------------- Luau, and plain Lua
class LuauReader : TokenReader {
    size_t long_open(size_t i, size_t n) const { if (i >= n || s[i] != '[') return 0; size_t q = i + 1; while (q < n && s[q] == '=') q++; return q < n && s[q] == '[' ? q - i + 1 : 0; }
    size_t long_close(size_t i, size_t n, size_t open, int& line) const { string c = "]" + string(open - 2, '=') + "]"; size_t e = s.find(c, i); size_t z = e == s.npos || e >= n ? s.npos : e + c.size(); for (size_t q = i; q < std::min(z, n); q++) if (s[q] == '\n') line++; return z; }
    void scan(size_t i, const size_t n, int line) {
        auto push = [&](char k, size_t a, size_t b) { t.push_back({k, line, (uint32_t)a, (uint32_t)b}); };
        while (i < n) {
            char c = s[i], d = i + 1 < n ? s[i + 1] : 0; if (c == '\n') { line++; i++; continue; } if (isspace((unsigned char)c)) { i++; continue; }
            if (c == '-' && d == '-') { size_t a = i; if (size_t o = long_open(i + 2, n)) { int from = line; i = long_close(i + 2 + o, n, o, line); if (i == s.npos) { i = n; wrong("this comment is never closed", from); } } else while (i < n && s[i] != '\n') i++; hide(a, i); continue; }
            if (size_t o = long_open(i, n)) { int from = line; size_t a = i; i = long_close(i + o, n, o, line); if (i == s.npos) { i = n; wrong("this string is never closed", from); } t.push_back({'s', from, (uint32_t)a, (uint32_t)i}); continue; }
            if (c == '"' || c == '\'' || c == '`') {
                size_t k = i + 1; int from = line; for (; k < n; k++) { if (s[k] == '\\') { k++; if (k < n && s[k] == '\n') line++; else if (k < n && s[k] == 'z') while (k + 1 < n && isspace((unsigned char)s[k + 1])) { k++; if (s[k] == '\n') line++; } continue; } if (c == '`') { if (s[k] == '{') { int inner = line; size_t z = hole_end(k + 1, n, inner); line = inner; k = z; if (k >= n) break; continue; } if (s[k] == '\n') break; } if (s[k] == '\n' || s[k] == c) break; }
                if (k >= n || s[k] != c) wrong("this string is never closed", from); else k++; k = std::min(k, n); t.push_back({'s', from, (uint32_t)i, (uint32_t)k}); i = k; continue;
            }
            if (letter(c)) { size_t a = i; while (i < n && letter_or_digit(s[i])) i++; push('n', a, i); continue; }
            if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)d))) { size_t a = i; bool hex = c == '0' && (d == 'x' || d == 'X'); while (i < n && (letter_or_digit(s[i]) || (s[i] == '.' && !(i + 1 < n && s[i + 1] == '.')) || ((s[i] == '+' || s[i] == '-') && !hex && tolower((unsigned char)s[i - 1]) == 'e'))) i++; push('#', a, i); continue; }
            size_t w = 1; for (const char* o : {"...", "..=", "//=", "..", "::", "->", "==", "~=", "<=", ">=", "+=", "-=", "*=", "/=", "%=", "^=", "//"}) if (size_t l = strlen(o); i + l <= n && s.compare(i, l, o) == 0) { w = l; break; } push('o', i, i + w); i += w;
        }
        push(0, n, n); T.lines = std::max(T.lines, line);
    }
    size_t hole_end(size_t k, size_t n, int& line) const { int d = 0; for (; k < n; k++) { char c = s[k]; if (c == '\n') line++; else if (c == '{') d++; else if (c == '}') { if (!d--) return k; } else if (c == '"' || c == '\'' || c == '`') { char q = c; for (k++; k < n && s[k] != q; k++) { if (s[k] == '\\') k++; else if (q == '`' && s[k] == '{') k = hole_end(k + 1, n, line); } } } return n; }
    LuauReader(Tree& tree, string_view all, size_t a, size_t b, int line) : TokenReader(tree, all) { scan(a, b, line); }
    static bool keyword(string_view w) { static const std::set<string_view> k = {"and", "break", "do", "else", "elseif", "end", "false", "for", "function", "if", "in", "local", "nil", "not", "or", "repeat", "return", "then", "true", "until", "while"}; return k.count(w); }
    bool named(size_t i) const { return i < t.size() && t[i].k == 'n' && !keyword(text(i)); }
    bool expect(string_view w, size_t open = 0, string_view what = {}) { if (eat(w)) return true; wrong("expected '" + string(w) + "'" + (what.empty() ? string() : " to close '" + string(what) + "'" + (t[open].line != t[p].line ? " from line " + std::to_string(t[open].line) : "")) + ", got " + shown()); return false; }
    Node* name(size_t i) { auto* n = make(N::Name, i, text(i)); n->b = t[i].b; if (in_type) n->f |= N::TypeOnly; return n; }

    // ---- types
    bool in_type = false;
    void generics() { size_t open = p; if (!eat("<")) return; while (t[p].k && !at(">")) { size_t was = p; if (named(p)) p++; else wrong("expected a name, got " + shown()); eat("..."); if (eat("=")) type_or_pack(); if (!eat(",")) break; if (at(">")) wrong("expected a name, got '>'"); if (p == was) break; } expect(">", open, "<"); }
    Node* type_or_pack() { if (at("...")) { size_t f = p++; if (!at(",") && !at(">") && !at(")")) return type(); return make(N::Lit, f); } if (at("(") ) { auto* n = type(); eat("..."); return n; } auto* n = type(); eat("..."); return n; }
    Node* type() {
        Deeper d(deep); size_t from = p; if (deep > 300) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } vector<Node*> v; eat("|") || eat("&"); bool was = in_type; in_type = true;
        do { auto* n = simple_type(); while (eat("?")) {} v.push_back(n); } while (eat("|") || eat("&")); in_type = was; if (v.size() == 1) return v[0]; auto* a = make(N::Alt, from); T.kids(a, v); return ended(a);
    }
    Node* simple_type() {
        size_t from = p; if (t[p].k == 's') { hide(t[p].a + 1, t[p].b); p++; return make(N::Lit, from); } if (at("nil") || at("true") || at("false")) { p++; return make(N::Lit, from); }
        if (at("typeof") && is(p + 1, "(")) { p += 2; auto* c = make(N::Cast, from); bool was = in_type; in_type = false; c->x = value(); in_type = was; c->f |= N::TypeOnly; expect(")", from + 1, "("); return ended(c); }
        if (named(p)) {
            Node* n = name(p++); if (eat(".")) { if (named(p)) { auto* a = make(N::Attr, p, text(p)); a->x = n; p++; n = a; } else wrong("expected a name after '.', got " + shown()); }
            if (at("<")) { size_t open = p++; vector<Node*> v; while (t[p].k && !at(">")) { size_t was = p; v.push_back(type_or_pack()); if (!eat(",")) break; if (p == was) break; } expect(">", open, "<"); auto* i = make(N::Index, from); i->x = n; i->y = make(N::List, from); T.kids(i->y, v); n = ended(i); } return n;
        }
        if (at("{")) {
            size_t open = p++; auto* d = make(N::Dict, from); d->f |= N::TypeOnly; vector<Node*> v; Node* elem = nullptr;
            while (t[p].k && !at("}")) {
                size_t was = p; if ((at("read") || at("write")) && (named(p + 1) || is(p + 1, "["))) p++; auto* f = make(N::Field, p);
                if (at("[") ) { size_t b = p++; if (t[p].k == 's' && is(p + 1, "]")) { f->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); p++; } else f->y = type(); expect("]", b, "["); expect(":"); f->x = type(); if (f->y) elem = f->x; v.push_back(ended(f)); }
                else if (named(p) && is(p + 1, ":")) { f->s = text(p); p += 2; f->x = type(); v.push_back(ended(f)); } else { elem = type(); } if (!eat(",") && !eat(";")) break; if (p == was) break;
            }
            expect("}", open, "{"); if (elem && v.empty()) { d->k = N::List; T.kids(d, {elem}); } else { T.kids(d, v); d->y = elem; } return ended(d);
        }
        if (at("<")) generics();
        if (at("(")) {
            size_t open = p++; auto* f = make(N::Func, from); f->f |= N::TypeOnly | N::NoBody; vector<Node*> v, plain; while (t[p].k && !at(")")) { size_t was = p; if (eat("...")) { auto* q = make(N::Param, was); q->f |= N::Rest; if (!at(")") && !at(",")) q->y = type(); v.push_back(q); } else { string_view nm; if (named(p) && is(p + 1, ":")) { nm = text(p); p += 2; } auto* q = make(N::Param, was, nm); q->y = type(); eat("..."); v.push_back(q); plain.push_back(q->y); } if (!eat(",")) break; if (p == was) break; }
            expect(")", open, "("); T.kids(f, v); if (eat("->")) { f->y = type_or_pack(); return ended(f); } return plain.size() == 1 ? plain[0] : ended(f);
        }
        if (at("...")) { p++; return type(); }
        wrong("expected a type, got " + shown()); if (t[p].k == 'o' && !at(")") && !at("}") && !at("]") && !at(",")) p++; return make(N::Lit, from);
    }

    // ---- values
    Node* string_() {
        size_t from = p++; const Token c = t[from]; auto* n = make(N::Str, from); size_t a = c.a, b = c.b; n->b = c.b; if (s[a] == '[') { size_t o = long_open(a, b); hide(a, b); n->s = b - a >= 2 * o ? s.substr(a + o, b - a - 2 * o) : string_view(); return n; }
        if (s[a] != '`') { hide(a + 1, b); if (b > a + 1) n->s = s.substr(a + 1, b - a - 2); return n; }
        vector<Node*> v; size_t seen = a + 1; int line = c.line; for (size_t k = a + 1; k + 1 < b; k++) { if (s[k] == '\n') line++; if (s[k] == '\\') { k++; continue; } if (s[k] != '{') continue; int l2 = line; size_t e = hole_end(k + 1, b, l2); hide(seen, k + 1); LuauReader r(T, s, k + 1, e, line); if (r.t[0].k) v.push_back(r.value()); seen = e; k = e; line = l2; } hide(seen, b); n->k = N::Op; n->f |= N::Tpl; T.kids(n, v); return n;
    }
    Node* table() {
        size_t open = p++; auto* d = make(N::Dict, open); vector<Node*> v; bool keyed = false, listed = false;
        while (t[p].k && !at("}")) {
            size_t was = p; if (eat("[")) { auto* f = make(N::Field, was); auto* key = value(); expect("]", was, "["); expect("="); f->x = value(); if (key->k == N::Str) f->s = key->s; else f->y = key; v.push_back(ended(f)); keyed = true; }
            else if (named(p) && is(p + 1, "=")) { auto* f = make(N::Field, p, text(p)); p += 2; f->x = value(); v.push_back(ended(f)); keyed = true; } else { v.push_back(value()); listed = true; }
            if (!eat(",") && !eat(";")) break; if (p == was) break;
        }
        expect("}", open, "{"); if (listed && !keyed) d->k = N::List; T.kids(d, v); return ended(d);
    }
    Node* function(size_t from, bool self, string_view nm) {        // after the name: (params) ... end
        auto* f = make(N::Func, from, nm); f->f |= self ? (unsigned)N::Colon : 0u; if (at("<")) generics(); size_t open = p; vector<Node*> v; if (expect("(")) {
            while (t[p].k && !at(")")) { size_t was = p; if (eat("...")) { auto* q = make(N::Param, was, "..."); q->f |= N::Rest; if (eat(":")) { q->y = type(); eat("..."); } v.push_back(q); break; } if (!named(p)) { wrong("expected the name of a parameter, got " + shown()); break; } auto* q = make(N::Param, p, text(p)); q->b = t[p].b; p++; if (eat(":")) q->y = type(); v.push_back(q); if (!eat(",")) break; }
            expect(")", open, "("); }
        if (eat(":")) f->y = type_or_pack(); T.kids(f, v); f->t = s.substr(t[from].a, t[p].a - t[from].a); vector<Node*> b; size_t q = p; block(b); f->x = seq(b, std::min(q, t.size() - 1)); expect("end", from, "function"); return ended(f);
    }
    Node* atom() {
        Deeper d(deep); size_t from = p; if (deep > 200) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } const Token c = t[p]; if (c.k == 's') return string_(); if (c.k == '#') { p++; return make(N::Lit, from, text(from)); }
        if (at("nil") || at("true") || at("false") || at("...")) { auto w = text(p); p++; return make(N::Lit, from, w); } if (at("function")) { p++; return function(from, false, {}); } if (at("{")) return table();
        if (at("@")) { while (eat("@")) { if (at("[")) { int k = 0; do { if (at("[")) k++; else if (at("]")) k--; p++; } while (t[p].k && k > 0); } else p++; } if (at("function")) { from = p++; return function(from, false, {}); } }
        if (at("if")) { p++; auto* a = make(N::Alt, from); vector<Node*> v, c2; c2.push_back(value()); expect("then"); v.push_back(value()); while (at("elseif")) { p++; c2.push_back(value()); expect("then"); v.push_back(value()); } expect("else"); v.push_back(value()); a->x = seq(c2, from); T.kids(a, v); return ended(a); }
        if (at("-") || at("#") || at("not")) { auto op = text(p); p++; auto* o = make(N::Op, from, op); T.kids(o, {operand()}); return ended(o); }
        return primary();
    }
    Node* primary() {
        size_t from = p; Node* n; if (eat("(")) { n = value(); expect(")", from, "("); } else if (named(p)) n = name(p++); else { wrong("unexpected " + shown()); if (t[p].k == 'o' && !at(")") && !at("}") && !at("]") && !at(",") && !at(";") && !at("=")) p++; return make(N::Lit, from); }
        if (n->k == N::Func && from < p) { auto* c = make(N::Cast, from); c->x = n; c->y = nullptr; n = c; }
        for (;;) {
            size_t q = p; if (eat(".")) { if (!named(p)) { wrong("expected a name after '.', got " + shown()); return n; } auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->x = n; p++; n = a; }
            else if (at("[")) { p++; auto* i = make(N::Index, q); i->x = n; i->y = value(); expect("]", q, "["); n = ended(i); }
            else if (at(":") && named(p + 1)) { p++; auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->f |= N::Colon; a->x = n; p++; if (at("<") && is(p + 1, "<")) { int k = 0; do { if (at("<")) k++; else if (at(">")) k--; p++; } while (t[p].k && k > 0); } if (!at("(") && !at("{") && t[p].k != 's') { wrong("expected '(' after '" + string(a->s) + "', got " + shown()); return a; } n = call(a); }
            else if (at("(") || at("{") || t[p].k == 's') n = call(n); else return n;
        }
    }
    Node* call(Node* f) { size_t open = p; auto* c = make(N::Call, p); c->a = f->a; c->line = f->line; c->x = f; vector<Node*> v; if (eat("(")) { while (t[p].k && !at(")")) { size_t was = p; v.push_back(value()); if (!eat(",")) break; if (at(")")) wrong("expected a value after ',', got ')'"); if (p == was) break; } expect(")", open, "("); } else v.push_back(at("{") ? table() : string_()); T.kids(c, v); return ended(c); }
    Node* operand() { auto* n = atom(); while (at("::")) { size_t q = p++; auto* c = make(N::Cast, q); c->x = n; c->y = type(); n = ended(c); } return n; }
    bool operator_here(string_view& op) const { op = text(p); if (t[p].k == 'n') return op == "and" || op == "or"; if (t[p].k != 'o') return false; static const std::set<string_view> o = {"+", "-", "*", "/", "//", "%", "^", "..", "<", ">", "<=", ">=", "==", "~="}; return o.count(op); }
    Node* value() {
        size_t from = p; vector<Node*> alts, seg = {operand()}; string_view op, first; int ops = 0; auto done = [&] { Node* n = seg[0]; if (seg.size() > 1) { n = make(N::Op, from, ops == 1 ? first : string_view("?")); n->a = seg[0]->a; T.kids(n, seg); ended(n); } seg.clear(); ops = 0; return n; };
        while (operator_here(op)) { p++; if (op == "and" || op == "or") alts.push_back(done()); else if (!ops++) first = op; seg.push_back(operand()); } auto* n = done(); if (alts.empty()) return n; alts.push_back(n); auto* a = make(N::Alt, from); a->a = alts[0]->a; T.kids(a, alts); return ended(a);
    }
    Node* values() { size_t from = p; auto* n = value(); if (!at(",")) return n; vector<Node*> v = {n}; while (eat(",")) v.push_back(value()); auto* l = make(N::List, from); l->f |= N::Tuple; T.kids(l, v); return ended(l); }

    // ---- statements
    bool closes() const { return !t[p].k || at("end") || at("else") || at("elseif") || at("until"); }
    void block(vector<Node*>& v) { Deeper d(deep); while (!closes()) { size_t was = p; if (deep > 200) { wrong("too many blocks inside each other"); p = t.size() - 1; return; } statement(v); if (p == was) { wrong("unexpected " + shown()); p++; } } }
    Node* scope(size_t from) { vector<Node*> v; block(v); auto* n = seq(v, std::min(from, t.size() - 1)); n->f |= N::Scope; return n; }
    void statement(vector<Node*>& v) {
        size_t from = p; if (eat(";")) return; while (at("@")) { p++; if (at("[")) { int k = 0; do { if (at("[")) k++; else if (at("]")) k--; p++; } while (t[p].k && k > 0); } else p++; }
        if (at("if")) { p++; size_t open = from; v.push_back(value()); expect("then"); v.push_back(scope(p)); while (at("elseif")) { p++; v.push_back(value()); expect("then"); v.push_back(scope(p)); } if (at("else")) { p++; v.push_back(scope(p)); } expect("end", open, "if"); return; }
        if (at("while")) { p++; v.push_back(value()); size_t open = p; expect("do"); v.push_back(scope(p)); expect("end", open, "do"); return; } if (at("do")) { p++; v.push_back(scope(p)); expect("end", from, "do"); return; }
        if (at("repeat")) { p++; vector<Node*> b; size_t q = p; block(b); if (expect("until", from, "repeat")) b.push_back(value()); auto* n = seq(b, q); n->f |= N::Scope; v.push_back(n); return; }
        if (at("for")) {
            p++; auto* e = make(N::Each, from); vector<Node*> g; while (named(p)) { g.push_back(name(p++)); if (eat(":")) type(); if (!eat(",")) break; } if (g.empty()) wrong("expected a name after 'for', got " + shown()); T.kids(e, g); vector<Node*> b;
            if (eat("=")) { e->f |= N::Const; e->x = values(); } else { expect("in"); e->x = values(); } b.push_back(ended(e)); size_t open = p; expect("do"); size_t q = p; b.push_back(scope(q)); expect("end", open, "do"); auto* n = seq(b, from); n->f |= N::Scope; v.push_back(n); return;
        }
        if (at("function")) {
            p++; size_t q = p; if (!named(p)) { wrong("expected the name of the function, got " + shown()); return; } Node* n = name(p++); bool self = false; while (at(".") || at(":")) { self = at(":"); p++; if (!named(p)) { wrong("expected a name, got " + shown()); break; } auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->x = n; p++; n = a; if (self) break; }
            auto* a = make(N::Assign, from); a->x = function(from, self, text(p ? p - 1 : q)); a->x->aux = t[q].line; T.kids(a, {n}); v.push_back(ended(a)); return;
        }
        if (at("return")) { p++; auto* r = make(N::Return, from); if (!closes() && !at(";")) r->x = values(); eat(";"); v.push_back(ended(r)); if (!closes()) wrong("'return' must be the last statement of its block"); return; }
        if (at("break")) { p++; return; } if (at("continue") && (p + 1 >= t.size() || t[p + 1].k != 'o' || is(p + 1, ";"))) { p++; return; }
        if (at("local") || (at("const") && p + 1 < t.size() && (t[p + 1].k == 'n'))) {
            p++; if (at("function")) { p++; auto* a = make(N::Assign, from); a->f |= N::Decl | N::Member; if (!named(p)) { wrong("expected the name of the function, got " + shown()); return; } auto* n = name(p++); a->x = function(from, false, n->s); a->x->aux = n->line; T.kids(a, {n}); v.push_back(ended(a)); return; }
            auto* a = make(N::Assign, from); a->f |= N::Decl; vector<Node*> g; while (named(p)) { auto* n = name(p++); g.push_back(n); if (eat("<")) { p++; eat(">"); } if (eat(":")) { auto* y = type(); if (g.size() == 1) a->y = y; } if (!eat(",")) break; } if (g.empty()) wrong("expected a name after 'local', got " + shown()); if (eat("=")) a->x = values(); T.kids(a, g); v.push_back(ended(a)); return;
        }
        bool ex = at("export") && is(p + 1, "type"); if (ex || (at("type") && (named(p + 1) || is(p + 1, "function")) && !is(p + 1, "="))) {
            if (ex) p++; p++; if (at("function")) { p++; if (named(p)) p++; function(from, false, {}); return; } if (!named(p)) { wrong("expected the name of the type, got " + shown()); return; } auto* a = make(N::Assign, from); a->f |= N::Decl | N::TypeOnly | (ex ? (unsigned)N::Member : 0u); auto* n = name(p++); if (at("<")) generics(); if (expect("=")) a->x = type(); T.kids(a, {n}); v.push_back(ended(a)); return;
        }
        auto* n = primary(); if (at("=") || at(",")) { vector<Node*> g = {n}; while (eat(",")) g.push_back(primary()); auto* a = make(N::Assign, from); if (expect("=")) a->x = values(); T.kids(a, g); v.push_back(ended(a)); return; }
        if (t[p].k == 'o' && text(p).size() > 1 && text(p).back() == '=' && !at("==") && !at("~=") && !at("<=") && !at(">=")) { p++; auto* a = make(N::Assign, from); a->f |= N::Aug; a->x = value(); T.kids(a, {n}); v.push_back(ended(a)); return; }
        if (n->k != N::Call && !(n->k == N::Cast)) wrong("this is a value, not a statement: " + clip(string(s.substr(n->a, n->b > n->a ? n->b - n->a : 1)), 60), n->line); v.push_back(n);
    }
public:
    explicit LuauReader(Tree& tree) : TokenReader(tree, *tree.text) {
        size_t i = s.starts_with("\xef\xbb\xbf") ? 3 : 0; if (s.substr(i, 2) == "#!") { size_t a = i; while (i < s.size() && s[i] != '\n') i++; hide(a, i); } scan(i, s.size(), 1); vector<Node*> v; block(v); while (t[p].k) { wrong("unexpected " + shown()); p++; block(v); } T.top = seq(v, 0); T.top->line = 1; T.top->last = T.lines; T.module_ = true;
    }
};

// ---------------------------------------------------------------- JavaScript, TypeScript, JSX, and the scripts in HTML, Vue and Svelte
class ScriptReader : TokenReader {
    bool ts = false, jsx = true, in_class = false; vector<int> mate; int conds = 0;
    static bool word_before_regex(string_view w) { static const std::set<string_view> k = {"return", "typeof", "case", "in", "of", "delete", "void", "throw", "new", "else", "do", "yield", "await", "instanceof", "extends", "default"}; return k.count(w); }
    static bool id_char(char c) { return letter_or_digit(c) || c == '$'; }
    static bool id_start(char c) { return letter(c) || c == '$'; }
    // Cuts the text from i on into tokens. hole: ends at the } that closes what was open before i, and says where that is.
    size_t scan(size_t i, const size_t n, int& line, vector<Token>* out, bool hole) {
        vector<char> open; vector<char> paren; Token last{0, 0, 0, 0}; bool after_paren = false, after_brace = true; auto push = [&](char k, size_t a, size_t b, int l) { last = {k, l, (uint32_t)a, (uint32_t)b}; if (out) out->push_back(last); };
        auto operand = [&] { if (!last.k) return true; if (last.k == 'n') { string_view w = s.substr(last.a, last.b - last.a); return word_before_regex(w) && !(last.a && s[last.a - 1] == '.'); } if (last.k != 'o') return false; char c = s[last.b - 1]; if (c == ')') return after_paren; if (c == ']') return false; if (c == '}') return after_brace; if (last.b - last.a == 2 && (c == '+' || c == '-')) return false; if (c == '!' && ts && last.b - last.a == 1) { size_t q = last.a; while (q && (s[q - 1] == ' ')) q--; size_t e = q; while (q && id_char(s[q - 1])) q--; if (q < e) return word_before_regex(s.substr(q, e - q)) && !(q && s[q - 1] == '.'); return !(e && (s[e - 1] == ')' || s[e - 1] == ']')); } return true; };
        while (i < n) {
            char c = s[i], d = i + 1 < n ? s[i + 1] : 0; if (c == '\n') { line++; i++; continue; } if (isspace((unsigned char)c)) { i++; continue; } if ((unsigned char)c >= 0xc2 && (s.substr(i, 2) == "\xc2\xa0" || s.substr(i, 3) == "\xe2\x80\xa8" || s.substr(i, 3) == "\xe2\x80\xa9" || s.substr(i, 3) == "\xef\xbb\xbf")) { i += s.substr(i, 2) == "\xc2\xa0" ? 2 : 3; continue; }
            if (c == '/' && d == '/') { size_t a = i; while (i < n && s[i] != '\n') i++; if (out) { hide(a, i); comment(a, i); } continue; }
            if (c == '/' && d == '*') { size_t a = i, e = s.find("*/", i + 2); int from = line; if (e == s.npos || e >= n) { e = n; if (out) wrong("this comment is never closed", from); } else e += 2; for (; i < e; i++) if (s[i] == '\n') line++; if (out) { hide(a, e); comment(a, e); } continue; }
            if (c == '<' && s.substr(i, 4) == "<!--" && !T.module_) { size_t a = i; while (i < n && s[i] != '\n') i++; if (out) hide(a, i); continue; } if (c == '#' && d == '!' && i < 4) { size_t a = i; while (i < n && s[i] != '\n') i++; if (out) hide(a, i); continue; }
            if (c == '"' || c == '\'') { size_t k = i + 1; int from = line; for (; k < n && s[k] != c && s[k] != '\n'; k++) if (s[k] == '\\') { k++; if (k < n && s[k] == '\r' && k + 1 < n && s[k + 1] == '\n') k++; if (k < n && s[k] == '\n') line++; } if (k >= n || s[k] != c) { if (out) wrong("this string is never closed", from); } else k++; k = std::min(k, n); push('s', i, k, from); i = k; continue; }
            if (c == '`') { int from = line; size_t k = i + 1; for (; k < n && s[k] != '`'; k++) { if (s[k] == '\\') { k++; if (k < n && s[k] == '\n') line++; continue; } if (s[k] == '\n') line++; else if (s[k] == '$' && k + 1 < n && s[k + 1] == '{') k = scan(k + 2, n, line, nullptr, true); } if (k >= n) { if (out) wrong("this template is never closed", from); k = n; } else k++; push('s', i, k, from); i = k; continue; }
            if (id_start(c) || (c == '#' && id_start(d)) || (c == '\\' && d == 'u')) { size_t a = i; i++; while (i < n && (id_char(s[i]) || (s[i] == '\\' && i + 1 < n && s[i + 1] == 'u') || (s[i] == '{' && s[i - 1] == 'u' && i > 1 && s[i - 2] == '\\'))) { if (s[i] == '{') while (i < n && s[i] != '}') i++; i++; } push('n', a, i, line); continue; }
            if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)d))) { size_t a = i; bool hex = c == '0' && (d == 'x' || d == 'X'); while (i < n && (id_char(s[i]) || s[i] == '.' || ((s[i] == '+' || s[i] == '-') && !hex && tolower((unsigned char)s[i - 1]) == 'e'))) i++; push('#', a, i, line); continue; }
            if (c == '/' && operand()) { size_t k = i + 1; bool set = false; for (; k < n && s[k] != '\n' && (s[k] != '/' || set); k++) { if (s[k] == '\\') k++; else if (s[k] == '[') set = true; else if (s[k] == ']') set = false; } if (k < n && s[k] == '/') { k++; while (k < n && id_char(s[k])) k++; push('r', i, k, line); i = k; continue; } }
            if (c == '<' && jsx && (id_start(d) || d == '>') && operand() && !(ts && generic_arrow(i, n))) { int from = line; size_t k = element(i, n, line, nullptr); if (k != s.npos) { push('j', i, k, from); i = k; continue; } line = from; }
            size_t w = 1; for (const char* o : {"===", "!==", "**=", "<<=", "&&=", "||=", "\?\?=", "...", "=>", "==", "!=", "<=", "&&", "||", "\?\?", "?.", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", "**"}) if (size_t l = strlen(o); i + l <= n && s.compare(i, l, o) == 0) { if (l == 2 && o[0] == '?' && o[1] == '.' && i + 2 < n && isdigit((unsigned char)s[i + 2])) continue; w = l; break; }
            if (w == 1) {
                if (c == '(') { bool flow = false; if (last.k == 'n') { string_view q = s.substr(last.a, last.b - last.a); flow = q == "if" || q == "while" || q == "for" || q == "with"; } paren.push_back(flow); } else if (c == ')') { after_paren = !paren.empty() && paren.back(); if (!paren.empty()) paren.pop_back(); }
                else if (c == '{') { bool value = false; if (last.k == 'o') { char x = s[last.b - 1]; value = x != ')' && x != ';' && x != '{' && x != '}' && !(x == '>' && last.b - last.a == 2) && !(x == ':' && open.size() && open.back() != 'v'); } else if (last.k == 'n') { string_view q = s.substr(last.a, last.b - last.a); value = q == "return" || q == "typeof" || q == "in" || q == "of" || q == "yield" || q == "await" || q == "case" || q == "default" || q == "new"; } open.push_back(value ? 'v' : 'b'); }
                else if (c == '}') { if (open.empty()) { if (hole) return i; } else { after_brace = open.back() != 'v'; open.pop_back(); } }
            }
            push('o', i, i + w, line); i += w;
        }
        return n;
    }
    // <T>(x) => ... and <T, U>(x) => ... in a file that also has tags
    bool generic_arrow(size_t i, size_t n) const { size_t k = i + 1; while (k < n && id_char(s[k])) k++; while (k < n && s[k] == ' ') k++; if (k < n && s[k] == ',') return true; return s.substr(k, 8) == "extends "; }
    void comment(size_t a, size_t b) { string_view c = s.substr(a + 2, b - a - 2); size_t i = 0; while (i < c.size() && isspace((unsigned char)c[i])) i++; for (const char* w : {"globals ", "global ", "exported "}) if (c.substr(i).starts_with(w)) { size_t k = i + strlen(w); while (k < c.size()) { while (k < c.size() && !id_start(c[k])) { if (c[k] == '*') return; k++; } size_t e = k; while (e < c.size() && id_char(c[e])) e++; if (e > k) T.known.push_back(c.substr(k, e - k)); k = e; if (k < c.size() && c[k] == ':') while (k < c.size() && c[k] != ',') k++; } return; } }

    // A tag with all that is in it. Without `to` only its end is looked for.
    size_t element(size_t i, size_t n, int& line, Node* to) {
        size_t k = i + 1; auto space = [&] { for (;;) { while (k < n && isspace((unsigned char)s[k])) { if (s[k] == '\n') line++; k++; } if (s.substr(k, 2) == "/*") { size_t e = s.find("*/", k); if (e == s.npos) return; for (; k < e + 2; k++) if (s[k] == '\n') line++; } else if (s.substr(k, 2) == "//") { while (k < n && s[k] != '\n') k++; } else return; } }; size_t a = k; while (k < n && (id_char(s[k]) || s[k] == '.' || s[k] == '-' || s[k] == ':')) k++; string_view tag = s.substr(a, k - a); vector<Node*> kids; size_t shown = i + 1;
        if (to) { if (!tag.empty() && (isupper((unsigned char)tag[0]) || has(tag, ".") || tag[0] == '_' || tag[0] == '$')) { Node* x = nullptr; size_t q = 0; while (q <= tag.size()) { size_t e = tag.find('.', q); if (e == tag.npos) e = tag.size(); auto* m = T.make(x ? N::Attr : N::Name, line, a + q, tag.substr(q, e - q)); m->b = (uint32_t)(a + e); m->x = x; x = m; q = e + 1; } to->x = x; shown = k; } }
        auto put = [&](Node* x) { if (x) kids.push_back(x); }; if (ts && k < n && s[k] == '<') { int d = 0; for (; k < n; k++) { if (s[k] == '<') d++; else if (s[k] == '>' && --d == 0) { k++; break; } } }
        for (;;) {      // its attributes
            space(); if (k >= n) return s.npos; if (s[k] == '/' && k + 1 < n && s[k + 1] == '>') { k += 2; goto done; } if (s[k] == '>') { k++; break; }
            if (s[k] == '{') { int l = line; size_t h = k + 1, e = scan(h, n, line, nullptr, true); if (e >= n) return s.npos; if (to) { hide(shown, h); shown = e; ScriptReader r(T, s, h, e, l, ts, jsx); if (r.at("...")) { r.p++; auto* x = T.make(N::Spread, l, h); x->x = r.value(); put(x); } } k = e + 1; continue; }
            size_t b = k; while (k < n && (id_char(s[k]) || s[k] == '-' || s[k] == ':' || s[k] == '.')) k++; if (k == b) return s.npos; string_view name_ = s.substr(b, k - b); space(); Node* f = nullptr; if (to) { f = T.make(N::Field, line, b, name_); f->b = (uint32_t)(b + name_.size()); hide(shown, b); shown = b + name_.size(); }
            if (k < n && s[k] == '=') { k++; space(); if (k >= n) return s.npos; if (s[k] == '"' || s[k] == '\'') { char q = s[k]; size_t v = k + 1; for (k++; k < n && s[k] != q; k++) if (s[k] == '\n') line++; if (k >= n) return s.npos; if (f) f->x = T.make(N::Str, line, v, s.substr(v, k - v)); k++; } else if (s[k] == '{') { int l = line; size_t h = k + 1, e = scan(h, n, line, nullptr, true); if (e >= n) return s.npos; if (f) { hide(shown, h); shown = e; ScriptReader r(T, s, h, e, l, ts, jsx); f->x = r.value(); } k = e + 1; } else if (s[k] == '<') { int l = line; (void)l; auto* x = to ? T.make(N::Call, line, k) : nullptr; if (x) { x->f |= N::Jsx; hide(shown, k); } size_t e = element(k, n, line, x); if (e == s.npos) return e; if (f) f->x = x; k = e; shown = e; } else return s.npos; }
            if (f) put(f);
        }
        for (;;) {      // and its children
            if (k >= n) return s.npos; if (s[k] == '\n') { line++; k++; continue; } if (s[k] == '{') { int l = line; size_t h = k + 1, e = scan(h, n, line, nullptr, true); if (e >= n) return s.npos; if (to) { hide(shown, h); shown = e; ScriptReader r(T, s, h, e, l, ts, jsx); if (r.t[0].k) { if (r.at("...")) r.p++; put(r.value()); } } k = e + 1; continue; }
            if (s[k] == '<') { if (k + 1 < n && s[k + 1] == '/') { k += 2; while (k < n && s[k] != '>') { if (s[k] == '\n') line++; k++; } if (k >= n) return s.npos; k++; goto done; } auto* x = to ? T.make(N::Call, line, k) : nullptr; if (x) { x->f |= N::Jsx; hide(shown, k); } size_t e = element(k, n, line, x); if (e == s.npos) return e; if (to) put(x); k = e; shown = e; continue; } k++;
        }
    done: if (to) { hide(shown, k); T.kids(to, kids); to->b = (uint32_t)k; to->last = line; } return k;
    }
    void pair_up() { mate.assign(t.size(), -1); vector<int> st; for (size_t i = 0; i < t.size(); i++) if (t[i].k == 'o' && t[i].b - t[i].a == 1) { char c = s[t[i].a]; if (c == '(' || c == '[' || c == '{') st.push_back((int)i); else if ((c == ')' || c == ']' || c == '}') && !st.empty()) { mate[(size_t)st.back()] = (int)i; mate[i] = st.back(); st.pop_back(); } } }
    ScriptReader(Tree& tree, string_view all, size_t a, size_t b, int line, bool ts_, bool jsx_) : TokenReader(tree, all), ts(ts_), jsx(jsx_) { int l = line; scan(a, b, l, &t, false); t.push_back({0, l, (uint32_t)b, (uint32_t)b}); pair_up(); }

    // ---- small help
    bool newline(size_t i) const { if (!i || i >= t.size()) return true; for (size_t k = t[i - 1].b; k < t[i].a; k++) if (s[k] == '\n') return true; return false; }
    bool id(size_t i) const { return i < t.size() && t[i].k == 'n' && !reserved(text(i)); }
    static bool reserved(string_view w) { static const std::set<string_view> k = {"break", "case", "catch", "class", "const", "continue", "debugger", "default", "delete", "do", "else", "export", "extends", "finally", "for", "function", "if", "import", "in", "instanceof", "new", "return", "super", "switch", "this", "throw", "try", "typeof", "var", "void", "while", "with", "null", "true", "false", "enum"}; return k.count(w); }
    bool word(size_t i) const { return i < t.size() && t[i].k == 'n'; }
    bool expect(string_view w, size_t open = s_none, string_view what = {}) { if (eat(w)) return true; wrong("expected '" + string(w) + "'" + (what.empty() ? string() : " to close '" + string(what) + "'" + (t[open].line != t[p].line ? " from line " + std::to_string(t[open].line) : "")) + ", got " + shown()); return false; } static constexpr size_t s_none = 0;
    void end_statement() { if (eat(";") || t[p].k == 0 || at("}") || newline(p)) return; wrong("expected ';', got " + shown()); }
    Node* name(size_t i) { auto* n = make(N::Name, i, text(i)); n->b = t[i].b; return n; }
    // > > is one sign in a >> b and two in Map<string, Array<number>>
    size_t signs() const { size_t k = p; if (!at(">")) return 1; while (is(k + 1, ">") && t[k + 1].a == t[k].b) k++; if (k + 1 < t.size() && t[k + 1].k == 'o' && s[t[k + 1].a] == '=' && t[k + 1].a == t[k].b && !is(k + 1, "=>")) k++; return k - p + 1; }

    // ---- types, as far as they say what a value is
    Node* type() {
        Deeper d(deep); size_t from = p; if (deep > 250) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } if (at("asserts") && word(p + 1) && !newline(p + 1) && !is(p + 1, "is")) p++; if ((id(p) || at("this")) && is(p + 1, "is") && !newline(p + 1)) { p += 2; type(); return make(N::Lit, from); }
        auto* n = union_(); if (at("extends") && !newline(p) && !no_extends) { p++; no_extends = true; union_(); no_extends = false; if (eat("?")) { auto* a = type(); expect(":"); auto* b = type(); auto* x = make(N::Alt, from); T.kids(x, {a, b}); return ended(x); } } return n;
    }
    bool no_extends = false; struct Inside { bool &a, &b, was_a, was_b; Inside(bool& x, bool& y) : a(x), b(y), was_a(x), was_b(y) { a = b = false; } ~Inside() { a = was_a; b = was_b; } };      // between brackets neither of the two rules holds
    bool function_type() const {       // (a: T) => U and not (() => T)
        if (mate[p] < 0 || !is((size_t)mate[p] + 1, "=>")) return false; size_t q = p + 1; if (is(q, ")") || is(q, "...")) return true; if (is(q, "{") || is(q, "[")) { if (mate[q] < 0) return false; q = (size_t)mate[q]; } else if (!word(q)) return false; return is(q + 1, ":") || is(q + 1, ",") || is(q + 1, "?") || is(q + 1, "=") || is(q + 1, ")");
    }
    Node* function_like() {
        size_t from = p; if (at("new") || (at("abstract") && is(p + 1, "new"))) { eat("abstract"); p++; generics(); if (at("(")) skip(); auto* f = make(N::Func, from); f->f |= N::TypeOnly | N::NoBody; if (eat("=>")) f->y = type(); return ended(f); }
        if (at("<") || (at("(") && function_type())) { generics(); auto* f = make(N::Func, from); f->f |= N::TypeOnly | N::NoBody; if (at("(")) { size_t open = p; params(f); expect(")", open, "("); } if (expect("=>")) { Inside in(no_extends, no_in); f->y = type(); } return ended(f); } return suffix();
    }
    void split_angle() { if (!at("<<")) return; Token q = t[p]; t[p].b = q.a + 1; q.a++; t.insert(t.begin() + (long)p + 1, q); pair_up(); }       // Foo<<T>(x: T) => void>
    Node* union_() { size_t from = p; if (!eat("|")) eat("&"); vector<Node*> v = {function_like()}; while (at("|") || at("&")) { p++; v.push_back(function_like()); } if (v.size() == 1) return v[0]; auto* a = make(N::Alt, from); T.kids(a, v); return ended(a); }
    Node* suffix() {
        size_t from = p; if (word(p) && (at("keyof") || at("unique") || at("infer")) && (word(p + 1) || is(p + 1, "(") || is(p + 1, "{"))) { bool inf = at("infer"); p++; auto* n = suffix(); if (inf && at("extends") && no_extends) { p++; union_(); } (void)n; return make(N::Lit, from); } if (at("readonly") && (word(p + 1) || is(p + 1, "[") || is(p + 1, "("))) { p++; return suffix(); }
        Node* n = simple(); while (at("[") && !newline(p)) { size_t open = p++; if (eat("]")) { auto* l = make(N::List, from); T.kids(l, {n}); l->f |= N::TypeOnly; n = ended(l); } else { type(); expect("]", open, "["); n = make(N::Lit, from); } } return n;
    }
    Node* simple() {
        size_t from = p; if (t[p].k == 's') { hide(t[p].a + 1, t[p].b); p++; return make(N::Lit, from); } if (t[p].k == '#') { p++; return make(N::Lit, from); } if (at("-") ) { p++; if (t[p].k == '#') p++; return make(N::Lit, from); }
        if (at("(")) { Inside in(no_extends, no_in); size_t open = p++; auto* n = type(); expect(")", open, "("); return n; } if (at("[")) { Inside in(no_extends, no_in); size_t open = p++; vector<Node*> v; while (t[p].k && !at("]")) { size_t was = p; eat("..."); if (word(p) && (is(p + 1, ":") || (is(p + 1, "?") && is(p + 2, ":")))) { p++; eat("?"); p++; } v.push_back(type()); eat("?"); if (!eat(",")) break; if (p == was) break; } expect("]", open, "["); auto* l = make(N::List, from); l->f |= N::Tuple | N::TypeOnly; T.kids(l, v); return ended(l); }
        if (at("{")) return object_type(); if (at("typeof")) { p++; if (at("import")) { import_type(); return make(N::Lit, from); } auto* c = make(N::Cast, from); c->f |= N::TypeOnly; c->x = type_name(); if (at("<") && !newline(p)) arguments_of_type(); return ended(c); } if (at("import")) { import_type(); return make(N::Lit, from); }
        if (word(p)) { if (at("this") || at("null") || at("void") || at("true") || at("false")) { p++; return make(N::Lit, from, text(from)); } Node* n = type_name(); if ((at("<") || at("<<")) && !newline(p)) { auto v = arguments_of_type(); auto* i = make(N::Index, from); i->x = n; i->y = make(N::List, from); T.kids(i->y, v); n = ended(i); } return n; }
        wrong("expected a type, got " + shown()); if (t[p].k == 'o' && !at(")") && !at("}") && !at("]") && !at(",") && !at(";") && !at(">") && !at("=")) p++; return make(N::Lit, from);
    }
    void import_type() { p++; if (at("(")) skip(); while (eat(".")) if (word(p)) p++; if (at("<")) arguments_of_type(); }
    Node* type_name() { Node* n = name(p++); n->f |= N::TypeOnly; while (at(".") && word(p + 1)) { p++; auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->x = n; p++; n = a; } return n; }
    vector<Node*> arguments_of_type() { Inside in(no_extends, no_in); split_angle(); size_t open = p; vector<Node*> v; if (!eat("<")) return v; while (t[p].k && !at(">")) { size_t was = p; v.push_back(type()); if (!eat(",")) break; if (p == was) break; } expect(">", open, "<"); return v; }
    void skip() { if (p < mate.size() && mate[p] >= 0) p = (size_t)mate[p] + 1; else { wrong("'" + string(text(p)) + "' is never closed"); p = t.size() - 1; } }
    void generics() { size_t open = p; if (!eat("<")) return; while (t[p].k && !at(">")) { size_t was = p; while ((at("const") || at("in") || at("out")) && word(p + 1)) p++; if (word(p)) p++; else wrong("expected a name, got " + shown()); if (eat("extends")) { type(); } if (eat("=")) type(); if (eat(":")) type(); if (!eat(",")) break; if (p == was) break; } expect(">", open, "<"); }
    Node* object_type() {
        Inside in(no_extends, no_in); size_t open = p++; auto* d = make(N::Dict, open); d->f |= N::TypeOnly; vector<Node*> v; eat("|"); while (t[p].k && !at("}")) { size_t was = p; member_type(v); if (!eat(";") && !eat(",") && !at("}") && !newline(p) && !at("|")) { wrong("expected '}', got " + shown()); break; } eat("|"); if (p == was) p++; } expect("}", open, "{"); T.kids(d, v); return ended(d);
    }
    void member_type(vector<Node*>& v) {
        size_t from = p; if (at("...")) { p++; if (!at("}") && !at(",")) type(); return; } if (at("+") || at("-")) p++; if (at("readonly") && !is(p + 1, ":") && !is(p + 1, "?") && !is(p + 1, "(")) p++; if (at("(") || at("<")) { auto* f = make(N::Field, p, "()"); auto* m = make(N::Func, from, "()"); m->f |= N::NoBody | N::TypeOnly; generics(); size_t open = p; if (at("(")) { params(m); expect(")", open, "("); } if (eat(":")) m->y = type(); f->x = ended(m); v.push_back(ended(f)); return; }
        if (at("new") && (is(p + 1, "(") || is(p + 1, "<"))) { p++; generics(); if (at("(")) skip(); if (eat(":")) type(); return; } bool get = (at("get") || at("set")) && (word(p + 1) || (p + 1 < t.size() && t[p + 1].k == 's')) && !newline(p + 1); if (get) p++; if (at("static") && word(p + 1)) p++;
        if (at("[")) { size_t e = mate[p] >= 0 ? (size_t)mate[p] : p; if (word(p + 1) && (is(p + 2, ":") || is(p + 2, "in"))) { p = e + 1; if (at("+") || at("-")) p++; eat("?"); if (eat(":")) type(); return; } p = e + 1; if (at("?")) p++; if (at("(") || at("<")) { generics(); skip(); } if (eat(":")) type(); return; }
        if (!word(p) && t[p].k != 's' && t[p].k != '#') { wrong("expected a name, got " + shown()); return; } string_view nm = t[p].k == 's' ? s.substr(t[p].a + 1, t[p].b - t[p].a - 2) : text(p); auto* f = make(N::Field, p, nm); f->b = t[p].b; if (t[p].k == 's') hide(t[p].a + 1, t[p].b); p++; eat("?"); (void)from;
        if (at("(") || at("<")) { auto* m = make(N::Func, from, nm); m->f |= N::NoBody | N::TypeOnly; generics(); size_t open = p; if (at("(")) { params(m); expect(")", open, "("); } else wrong("expected '(', got " + shown()); if (eat(":")) m->y = type(); f->x = ended(m); f->f |= get ? N::Getter : 0u; } else if (eat(":")) f->x = type(); v.push_back(ended(f));
    }

    // ---- values
    Node* template_or_string() {
        size_t from = p++; const Token c = t[from]; auto* n = make(N::Str, from); n->b = c.b; size_t a = c.a, b = c.b; n->last = c.line + (int)std::count(s.begin() + a, s.begin() + b, '\n'); if (s[a] != '`') { hide(a + 1, b); if (b > a + 1) n->s = s.substr(a + 1, b - a - 2); return n; }
        vector<Node*> v; size_t seen = a + 1; int line = c.line; for (size_t k = a + 1; k + 1 < b; k++) { if (s[k] == '\n') line++; if (s[k] == '\\') { k++; if (k < b && s[k] == '\n') line++; continue; } if (s[k] != '$' || s[k + 1] != '{') continue; int l = line; size_t e = scan(k + 2, b, line, nullptr, true); hide(seen, k + 2); ScriptReader r(T, s, k + 2, e, l, ts, jsx); if (r.t[0].k) v.push_back(r.comma()); seen = e; k = e; } hide(seen, b);
        if (v.empty()) { n->s = s.substr(a + 1, b - a >= 2 ? b - a - 2 : 0); return n; } n->k = N::Op; n->f |= N::Tpl; T.kids(n, v); return n;
    }
    void params(Node* f) {      // up to the closing bracket, which stays
        Inside in(no_extends, no_in); size_t open = p++; vector<Node*> v; (void)open; while (t[p].k && !at(")")) {
            size_t was = p; while (at("@")) { p++; postfix(primary()); } unsigned fl = 0; while (word(p) && (at("public") || at("private") || at("protected") || at("readonly") || at("override")) && (word(p + 1) || is(p + 1, "{") || is(p + 1, "["))) { p++; fl |= N::Member; } if (eat("...")) fl |= N::Rest;
            auto* q = make(N::Param, p); q->f |= fl; if (at("{") || at("[")) q->x = pattern(); else if (word(p)) { q->s = text(p); q->b = t[p].b; p++; } else { wrong("expected the name of a parameter, got " + shown()); break; } if (eat("?")) q->f |= N::Maybe; if (ts && eat(":")) q->y = type(); if (eat("=")) q->z = value(); v.push_back(ended(q)); if (!eat(",")) break; if (p == was) break;
        }
        T.kids(f, v);
    }
    Node* pattern() {       // {a, b: c, d = 1, ...rest} and [a, , b]
        Deeper d(deep); size_t from = p; if (deep > 250) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } auto with_default = [&](Node* x, size_t q) { if (!eat("=")) return x; auto* a = make(N::Assign, q); a->f |= N::Default; a->x = value(); T.kids(a, {x}); return ended(a); };
        if (at("[")) { p++; vector<Node*> v; while (t[p].k && !at("]")) { size_t q = p; if (at(",")) { p++; v.push_back(make(N::Lit, q)); continue; } if (eat("...")) { auto* e = make(N::Spread, q); e->x = pattern(); v.push_back(ended(e)); } else v.push_back(with_default(pattern(), q)); if (!eat(",")) break; } expect("]", from, "["); auto* l = make(N::List, from); l->f |= N::Tuple; T.kids(l, v); return ended(l); }
        if (at("{")) {
            p++; vector<Node*> v; while (t[p].k && !at("}")) { size_t q = p; if (eat("...")) { auto* e = make(N::Spread, q); e->x = pattern(); v.push_back(ended(e)); } else { auto* f = make(N::Field, q); if (at("[")) { p++; f->y = value(); expect("]", q, "["); } else if (t[p].k == 's') { f->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); p++; } else if (word(p) || t[p].k == '#') { f->s = text(p); f->b = t[p].b; p++; } else { wrong("expected a name, got " + shown()); break; } if (eat(":")) { size_t z = p; f->x = with_default(pattern(), z); } else { f->f |= N::Member; f->x = with_default(name(q), q); } v.push_back(ended(f)); } if (!eat(",")) break; }
            expect("}", from, "{"); auto* o = make(N::Dict, from); T.kids(o, v); return ended(o);
        }
        if (word(p) || at("this")) return postfix(name(p++)); wrong("expected a name, got " + shown()); return make(N::Lit, from);
    }
    // After the name: type parameters, parameters, the type of the result and the body.
    Node* rest_of_function(Node* f) {
        if (at("<")) generics(); size_t open = p; if (at("(")) { params(f); expect(")", open, "("); } else { wrong("expected '(', got " + shown()); return ended(f); } if (ts && eat(":")) f->y = type(); f->t = s.substr(f->a, t[p].a - f->a);
        if (at("{")) { bool was = in_class; in_class = false; Node* w = waits; waits = f->is(N::Async) ? nullptr : f; f->x = block(); waits = w; in_class = was; } else { f->f |= N::NoBody; if (!ts) wrong("expected '{', got " + shown()); } return ended(f);
    }
    Node* arrow(size_t from, bool async) {      // at the parameters
        auto* f = make(N::Func, from); f->f |= N::Arrow | (async ? (unsigned)N::Async : 0u); if (at("<")) generics(); if (at("(")) { size_t open = p; params(f); expect(")", open, "("); if (ts && eat(":")) f->y = type(); } else { auto* q = make(N::Param, p, text(p)); q->b = t[p].b; p++; T.kids(f, {q}); }
        f->t = s.substr(f->a, t[p].a - f->a); expect("=>"); Node* was = waits; waits = async ? nullptr : f; if (at("{")) f->x = block(); else { f->x = value(); } waits = was; return ended(f);
    }
    Node* waits = nullptr;      // the function around this place, when it is not async
    bool arrow_here() {     // at ( or at <, or at a name
        if (id(p) || (word(p) && (at("async") || at("await")))) return is(p + 1, "=>") && !newline(p + 1); size_t q = p; if (at("<")) { int d = 0; while (q < t.size() && t[q].k) { if (is(q, "<")) d++; else if (is(q, ">") && --d == 0) { q++; break; } else if (is(q, ";")) return false; q++; } } if (!is(q, "(") || mate[q] < 0) return false; size_t e = (size_t)mate[q]; if (is(e + 1, "=>")) return true;
        if (!ts || !is(e + 1, ":")) return false; if (e == q + 1 || (word(q + 1) && (is(q + 2, ":") || is(q + 2, "?"))) || (is(q + 1, "{") || is(q + 1, "...") || word(q + 1) || is(q + 1, "["))) { size_t was = p; string err = T.error; int el = T.error_line; size_t hidden = T.blank.size(); p = e + 2; type(); bool yes = at("=>"); if (yes && conds) { p++; if (at("{") && mate[p] >= 0) { yes = is((size_t)mate[p] + 1, ":") || is((size_t)mate[p] + 1, ")"); } else { value(); yes = at(":"); } } p = was; T.error = err; T.error_line = el; T.blank.resize(hidden); return yes; } return false;
    }
    Node* primary() {
        Deeper d(deep); size_t from = p; const Token c = t[p]; if (deep > 400) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } if (c.k == 's') return template_or_string(); if (c.k == '#') { p++; return make(N::Lit, from, text(from)); } if (c.k == 'r') { p++; hide(c.a + 1, c.b); auto* l = make(N::Lit, from, "/"); l->b = c.b; return l; }
        if (c.k == 'j') { p++; auto* x = make(N::Call, from); x->f |= N::Jsx; int line = c.line; element(c.a, c.b, line, x); return x; }
        if (c.k == 'n') {
            string_view w = text(p); if (w == "async" && !newline(p + 1)) { if (is(p + 1, "function")) { p++; return function(from, N::Async); } size_t was = p; if ((id(p + 1) && is(p + 2, "=>"))) { p++; return arrow(from, true); } if (is(p + 1, "(") || is(p + 1, "<")) { p++; if (arrow_here()) return arrow(from, true); p = was; } }
            if (arrow_here()) return arrow(from, false); if (w == "function") return function(from, 0); if (w == "class") return class_(from, {}); if (w == "new") { p++; if (eat(".")) { p++; return make(N::Lit, from); } Node* x = at("new") ? primary() : primary(); for (;;) { if (at(".") && word(p + 1)) { p++; auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->x = x; p++; x = a; } else if (at("[")) { size_t q = p++; auto* i = make(N::Index, q); i->x = x; i->y = comma(); expect("]", q, "["); x = ended(i); } else break; } if (ts && at("<")) type_arguments_here(); auto* n = make(N::Call, from); n->f |= N::New; n->x = x; if (at("(")) { size_t open = p; auto v = arguments(); expect(")", open, "("); T.kids(n, v); } return ended(n); }
            if (w == "this" || w == "super") { p++; return name(from); } if (w == "null" || w == "true" || w == "false") { p++; return make(N::Lit, from, w); } if (w == "import") { p++; if (eat(".")) { if (word(p)) p++; if (at("(")) {} return make(N::Lit, from); } auto* n = name(from); return n; } if (w == "import" || !reserved(w)) { p++; return name(from); } wrong("unexpected " + shown()); return make(N::Lit, from);
        }
        if (at("(")) { if (arrow_here()) return arrow(from, false); Inside in(no_extends, no_in); p++; int was = conds; conds = 0; auto* n = at(")") ? make(N::Lit, from) : comma(); if (ts && eat(":")) { auto* c2 = make(N::Cast, from); c2->x = n; c2->y = type(); n = ended(c2); } conds = was; expect(")", from, "("); if (n->k == N::Func && !n->is(N::Arrow)) { auto* c2 = make(N::Cast, from); c2->x = n; n = c2; } return n; }
        if (at("[")) { Inside in(no_extends, no_in); p++; int was = conds; conds = 0; vector<Node*> v; while (t[p].k && !at("]")) { size_t q = p; if (at(",")) { p++; v.push_back(make(N::Lit, q, "undefined")); continue; } v.push_back(spread()); if (!eat(",")) break; if (p == q) break; } conds = was; expect("]", from, "["); auto* l = make(N::List, from); if (v.size() < 6) l->f |= N::Tuple; T.kids(l, v); return ended(l); }
        if (at("{")) return object(); if (at("<") && ts) { if (arrow_here()) return arrow(from, false); size_t open = p++; auto* c2 = make(N::Cast, from); if (at("const")) p++; else c2->y = type(); expect(">", open, "<"); c2->x = unary(); return ended(c2); } if (at("@")) { vector<Node*> deco; decorators(deco); return class_(from, deco); }
        wrong("unexpected " + shown()); if (t[p].k == 'o' && !at(")") && !at("]") && !at("}") && !at(",") && !at(";") && !at(":") && !at("=")) p++; return make(N::Lit, from);
    }
    void decorators(vector<Node*>& v) { while (at("@")) { p++; v.push_back(postfix(primary())); } }
    Node* function(size_t from, unsigned fl) { p++; auto* f = make(N::Func, from); f->f |= fl; if (eat("*")) f->f |= N::Star; if (word(p) && !at("(")) { f->s = text(p); f->a = t[from].a; p++; } return rest_of_function(f); }
    Node* spread() { size_t from = p; if (!eat("...")) return value(); auto* e = make(N::Spread, from); e->x = value(); return ended(e); }
    vector<Node*> arguments() { Inside in(no_extends, no_in); vector<Node*> v; p++; int was = conds; conds = 0; while (t[p].k && !at(")")) { size_t q = p; v.push_back(spread()); if (!eat(",")) break; if (p == q) break; } conds = was; return v; }
    Node* object() {
        Inside in(no_extends, no_in); size_t open = p++; int was = conds; conds = 0; auto* d = make(N::Dict, open); vector<Node*> v;
        while (t[p].k && !at("}")) {
            size_t q = p; if (at("...")) { v.push_back(spread()); if (!eat(",")) break; continue; } while (at("@")) { p++; postfix(primary()); } auto* f = make(N::Field, p); unsigned fl = 0; auto key_next = [&] { return word(p + 1) || (p + 1 < t.size() && (t[p + 1].k == 's' || t[p + 1].k == '#')) || is(p + 1, "["); };
            if (at("async") && (key_next() || is(p + 1, "*")) && !newline(p + 1)) { p++; fl |= N::Async; } if (eat("*")) fl |= N::Star; if ((at("get") || at("set")) && key_next()) { fl |= at("get") ? N::Getter : N::Setter; p++; } size_t k = p;
            if (at("[")) { size_t b = p++; f->y = value(); if (f->y->k == N::Str && !f->y->s.empty()) { f->s = f->y->s; f->y = nullptr; } expect("]", b, "["); } else if (t[p].k == 's') { f->s = s.substr(t[p].a + 1, t[p].b - t[p].a >= 2 ? t[p].b - t[p].a - 2 : 0); hide(t[p].a + 1, t[p].b); p++; } else if (word(p) || t[p].k == '#') { f->s = text(p); f->a = t[p].a; f->b = t[p].b; p++; } else { wrong("expected the name of a property, got " + shown()); break; }
            if (at("(") || at("<")) { auto* m = make(N::Func, k, f->s); m->a = t[q].a; m->line = t[q].line; m->f |= fl | N::Member; f->x = rest_of_function(m); f->f |= fl & (N::Getter | N::Setter); } else if (eat(":")) f->x = value(); else { f->x = name(k); f->f |= N::Member; if (at("=")) { p++; auto* a = make(N::Assign, k); a->f |= N::Default; a->x = value(); T.kids(a, {f->x}); f->x = ended(a); } }
            v.push_back(ended(f)); if (!eat(",")) break;
        }
        conds = was; expect("}", open, "{"); T.kids(d, v); return ended(d);
    }
    bool generic_call() const { size_t q = t[p].b; while (q < s.size() && id_char(s[q])) q++; return q < s.size() && (s[q] == '>' || s[q] == ',' || s.substr(q, 9) == " extends "); }
    bool type_arguments_here() { size_t was = p, hidden = T.blank.size(); string err = T.error; int el = T.error_line; T.error.clear(); arguments_of_type(); bool fine = T.error.empty(); T.error = err; T.error_line = el; if (fine && (at("(") || t[p].k == 's' || at(")") || at("]") || at(",") || at(";") || at(".") || at("?.") || at("}") || at(":") || at("?") || !t[p].k || newline(p) || at("==") || at("===") || at("&&") || at("||"))) return true; p = was; T.blank.resize(hidden); return false; }
    Node* postfix(Node* n) {
        for (;;) {
            size_t from = p; if (at(".") || at("?.")) {
                bool q = at("?."); p++; if (q && at("(")) { n = call(n, from); continue; } if (q && at("[")) { from = p++; auto* i = make(N::Index, from); i->x = n; i->y = comma(); expect("]", from, "["); n = ended(i); continue; } if (!word(p)) { wrong("expected a name after '.', got " + shown()); return n; } auto* a = make(N::Attr, p, text(p)); a->b = t[p].b; a->f |= q ? N::Maybe : 0u; p++; a->x = n; n = a;
            } else if (at("(")) n = call(n, from); else if (at("[")) { p++; auto* i = make(N::Index, from); i->x = n; i->y = comma(); expect("]", from, "["); n = ended(i); } else if (t[p].k == 's' && s[t[p].a] == '`') { auto* c = make(N::Call, from); c->a = n->a; c->line = n->line; c->x = n; auto* x = template_or_string(); T.kids(c, {x}); c->f |= N::Tpl; n = ended(c); }
            else if (ts && at("!") && !newline(p) && !is(p + 1, "=")) p++; else if (ts && (at("<") || (at("<<") && generic_call())) && type_arguments_here()) {} else return n;
        }
    }
    Node* call(Node* n, size_t from) { auto* c = make(N::Call, from); c->a = n->a; c->line = n->k == N::Attr ? n->line : n->line; c->x = n; size_t open = p; auto v = arguments(); expect(")", open, "("); T.kids(c, v); return ended(c); }
    Node* unary() {
        Deeper d(deep); size_t from = p; if (deep > 400) { wrong("too many brackets inside each other"); p = t.size() - 1; return make(N::Lit, from); } if (at("!") || at("-") || at("+") || at("~") || at("typeof") || at("void") || at("delete") || at("++") || at("--")) { auto op = text(p); p++; auto* x = unary(); auto* o = make(N::Op, from, op); T.kids(o, {x}); return ended(o); }
        if (at("await") && waits && (id(p + 1) || (p + 1 < t.size() && (t[p + 1].k == 's' || t[p + 1].k == '#')) || is(p + 1, "new")) && !newline(p + 1)) wrong("'await' works only in an async function, and " + (waits->s.empty() ? "this one" : string(waits->s) + "()") + " is not async"); if (at("await") && !is(p + 1, "=>") && !is(p + 1, ")") && !is(p + 1, ",") && !is(p + 1, "=") && !is(p + 1, ".") && !is(p + 1, ";")) { p++; return unary(); } auto* n = postfix(primary()); if ((at("++") || at("--")) && !newline(p)) { p++; auto* o = make(N::Op, from, "++"); T.kids(o, {n}); return ended(o); } return n;
    }
    bool no_in = false;
    bool operator_here(string_view& op, size_t& many) const {
        many = 1; op = text(p); if (t[p].k == 'n') return op == "instanceof" || (op == "in" && !no_in) || (ts && (op == "as" || op == "satisfies") && !newline(p)); if (t[p].k != 'o') return false; if (op == ">") { many = signs(); op = s.substr(t[p].a, t[p + many - 1].b - t[p].a); return !(op.size() > 2 && op.back() == '=' && op != ">="); }
        static const std::set<string_view> o = {"+", "-", "*", "/", "%", "**", "<<", "&", "|", "^", "<", "<=", "==", "!=", "===", "!==", "&&", "||", "\?\?"}; return o.count(op);
    }
    Node* operators() {
        size_t from = p; vector<Node*> alts, seg = {unary()}; string_view op, first; int ops = 0; size_t many; auto done = [&] { Node* n = seg[0]; if (seg.size() > 1) { n = make(N::Op, from, ops == 1 ? first : string_view("?")); n->a = seg[0]->a; T.kids(n, seg); ended(n); } seg.clear(); ops = 0; return n; };
        while (operator_here(op, many)) { if (op == "as" || op == "satisfies") { p++; auto* c = make(N::Cast, from); c->x = seg.back(); if (at("const")) p++; else c->y = type(); seg.back() = ended(c); continue; } p += many; if (op == "&&" || op == "||" || op == "\?\?") alts.push_back(done()); else if (!ops++) first = op; else if (first != op) first = "?"; seg.push_back(unary()); }
        auto* n = done(); if (alts.empty()) return n; alts.push_back(n); auto* a = make(N::Alt, from); a->a = alts[0]->a; T.kids(a, alts); return ended(a);
    }
    Node* value() {
        Deeper d(deep); size_t from = p; if (at("yield") && !is(p + 1, "=>") && !is(p + 1, "=")) { p++; auto* y = make(N::Return, from); y->f |= N::Yield; bool all = eat("*"); if (!newline(p) && t[p].k && !at(")") && !at("]") && !at("}") && !at(",") && !at(";") && !at(":")) y->x = value(); if (all && y->x) { auto* e = make(N::Spread, from); e->x = y->x; y->x = e; } return ended(y); }
        auto* n = operators(); if (at("?")) { p++; conds++; auto* a = value(); conds--; expect(":"); auto* b = value(); auto* x = make(N::Alt, from); x->a = n->a; x->x = n; T.kids(x, {a, b}); return ended(x); }
        if (t[p].k == 'o') { auto op = text(p); size_t many = 1; if (op == ">") { many = signs(); op = s.substr(t[p].a, t[p + many - 1].b - t[p].a); } bool assign = op == "=" || (op.size() > 1 && op.back() == '=' && op != "==" && op != "===" && op != "!=" && op != "!==" && op != "<=" && op != ">="); if (assign) { if (n->k != N::Name && n->k != N::Attr && n->k != N::Index && n->k != N::List && n->k != N::Dict && n->k != N::Cast && n->k != N::Call) wrong("this cannot be assigned to: " + clip(string(s.substr(n->a, t[p].a - n->a)), 60)); p += many; auto* a = make(N::Assign, from, op == "=" ? string_view() : op); if (op != "=") a->f |= N::Aug; a->x = value(); T.kids(a, {n->k == N::Cast && n->x ? n->x : n}); return ended(a); } }
        return n;
    }
    Node* comma() { size_t from = p; auto* n = value(); if (!at(",")) return n; vector<Node*> v = {n}; while (eat(",")) v.push_back(value()); return seq(v, from); }

    // ---- statements
    Node* block() { Inside in(no_extends, no_in); size_t open = p; if (!expect("{")) return seq({}, open); vector<Node*> v; body(v); expect("}", open, "{"); auto* n = seq(v, open); n->f |= N::Scope; return n; }
    void body(vector<Node*>& v) { Deeper d(deep); while (t[p].k && !at("}")) { size_t was = p; if (deep > 400) { wrong("too many blocks inside each other"); p = t.size() - 1; return; } statement(v); if (p == was) { wrong("unexpected " + shown()); p++; } } }
    void one(vector<Node*>& v) { if (at("{")) { v.push_back(block()); return; } size_t from = p; vector<Node*> q; statement(q); auto* n = seq(q, from); n->f |= N::Scope; v.push_back(n); }
    Node* class_(size_t from, const vector<Node*>& deco) {
        eat("abstract"); size_t at_ = p; p++; auto* c = make(N::Class, from); if (id(p) && !at("implements") && !at("extends")) { c->s = text(p); p++; } if (!deco.empty()) c->z = seq(deco, from); (void)at_; if (at("<")) generics(); vector<Node*> up; size_t q = p; if (eat("extends")) { bool was = ts; auto* x = postfix(primary()); ts = was; up.push_back(x); if (at("<")) arguments_of_type(); } if (word(p) && at("implements")) { p++; do { auto* y = type(); y->f |= N::Iface; up.push_back(y); } while (eat(",")); } c->x = seq(up, q); c->t = s.substr(c->a, t[p].a - c->a);
        size_t open = p; if (!expect("{")) return ended(c); vector<Node*> v; while (t[p].k && !at("}")) { size_t was = p; if (eat(";")) continue; member(v); if (p == was) { wrong("unexpected " + shown()); p++; } } expect("}", open, "{"); T.kids(c, v); return ended(c);
    }
    void member(vector<Node*>& v) {
        size_t from = p; vector<Node*> deco; decorators(deco); unsigned fl = 0; auto more = [&] { return p + 1 < t.size() && !is(p + 1, "(") && !is(p + 1, "=") && !is(p + 1, ";") && !is(p + 1, ":") && !is(p + 1, "}") && !is(p + 1, "?") && !is(p + 1, "!") && !is(p + 1, "<") && !is(p + 1, ","); }; bool abstract_ = false;
        while (word(p) && more()) { if (at("static")) { if (is(p + 1, "{")) { p++; v.push_back(block()); return; } fl |= N::Static; } else if (at("abstract")) abstract_ = true; else if (!at("public") && !at("private") && !at("protected") && !at("readonly") && !at("override") && !at("declare") && !(at("accessor") && !newline(p + 1))) break; p++; }
        if (at("async") && more() && !newline(p + 1)) { p++; fl |= N::Async; } if (eat("*")) fl |= N::Star; if ((at("get") || at("set")) && more() && !newline(p + 1)) { fl |= at("get") ? N::Getter : N::Setter; p++; } size_t k = p; string_view nm; Node* computed = nullptr;
        if (at("[")) { if (ts && word(p + 1) && is(p + 2, ":")) { skip(); if (eat(":")) type(); end_statement(); return; } size_t b = p++; computed = value(); if (computed->k == N::Attr && computed->x && computed->x->s == "Symbol") nm = s.substr(computed->x->a, computed->b - computed->x->a); expect("]", b, "["); } else if (t[p].k == 's') { nm = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); p++; } else if (word(p) || t[p].k == '#') { nm = text(p); p++; } else { wrong("expected a method or a field, got " + shown()); return; } eat("?"); if (ts && at("!")) p++;
        if (at("(") || at("<")) { auto* f = make(N::Func, k, nm); f->a = t[from].a; f->line = t[from].line; f->f |= fl; if (nm == "constructor" && !(fl & N::Static)) f->f |= N::Ctor; if (!deco.empty()) f->z = seq(deco, from); auto* m = rest_of_function(f); if (m->is(N::NoBody)) end_statement(); (void)abstract_; v.push_back(m); return; }
        auto* f = make(N::Field, k, nm); f->b = t[p ? p - 1 : 0].b; f->f |= fl & N::Static; f->z = computed; if (eat(":")) f->y = type(); if (eat("=")) { f->x = value(); } for (auto* d : deco) v.push_back(d); v.push_back(ended(f)); end_statement();
    }
    void declaration(vector<Node*>& v) {        // let a = 1, {b} = c
        size_t from = p; bool var = at("var"), fixed = at("const"); if (at("await")) p++; p++; do { size_t q = p; auto* a = make(N::Assign, q == from + 1 ? from : q); a->f |= N::Decl | (var ? (unsigned)N::Var : fixed ? (unsigned)N::Const : 0u); Node* n = at("{") || at("[") ? pattern() : word(p) ? name(p++) : nullptr; if (!n) { wrong("expected a name, got " + shown()); return; } if (ts && at("!")) p++; if (eat(":")) a->y = type(); if (eat("=")) a->x = value(); T.kids(a, {n}); v.push_back(ended(a)); } while (eat(","));
    }
    void import_(vector<Node*>& v) {
        size_t from = p++; auto* i = make(N::Import, from); vector<Node*> b; T.module_ = true; if (t[p].k == 's') { i->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); i->a = t[p].a + 1; i->b = t[p].b - 1; hide(t[p].a + 1, t[p].b); p++; attributes(); v.push_back(ended_keep(i)); end_statement(); return; }
        bool types = at("type") && (id(p + 1) || is(p + 1, "{") || is(p + 1, "*")) && !is(p + 1, "from") ; if (at("type") && is(p + 1, "from") && is(p + 2, "from")) types = true; if (types) p++; if ((at("defer") || at("source")) && ((word(p + 1) && !is(p + 1, "from")) || is(p + 1, "*") || (is(p + 1, "from") && is(p + 2, "from")))) p++;
        if (id(p)) { auto* x = make(N::Bind, p, text(p)); x->t = "default"; x->b = t[p].b; p++; b.push_back(x); if (at("=")) { p++; auto* a = make(N::Assign, from); a->f |= N::Decl; auto* n = make(N::Name, from, x->s); n->a = x->a; n->b = x->b; a->x = value(); T.kids(a, {n}); v.push_back(ended(a)); end_statement(); return; } eat(","); }
        if (at("*")) { size_t q = p++; expect("as"); auto* x = make(N::Bind, p, word(p) ? text(p) : string_view()); x->t = "*"; x->b = t[p].b; (void)q; p++; b.push_back(x); } else if (at("{")) { size_t open = p++; while (t[p].k && !at("}")) { bool ty = at("type") && (word(p + 1) || t[p + 1].k == 's') && !is(p + 1, "as"); if (at("type") && is(p + 1, "as") && is(p + 2, "as")) ty = true; if (ty) p++; auto* x = make(N::Bind, p); if (t[p].k == 's') { x->t = x->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); } else if (word(p)) x->t = x->s = text(p); else { wrong("expected a name, got " + shown()); break; } x->b = t[p].b; p++; if (eat("as") && word(p)) { x->s = text(p); p++; } if (ty || types) x->f |= N::TypeOnly; b.push_back(x); if (!eat(",")) break; } expect("}", open, "{"); }
        if (types) for (auto* x : b) x->f |= N::TypeOnly; expect("from"); if (t[p].k == 's') { i->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); i->a = t[p].a + 1; i->b = t[p].b - 1; hide(t[p].a + 1, t[p].b); p++; } else wrong("expected the file to import from, got " + shown()); attributes(); T.kids(i, b); v.push_back(ended_keep(i)); end_statement();
    }
    Node* ended_keep(Node* n) { uint32_t b = n->b; ended(n); n->b = b; return n; }
    void attributes() { if ((at("with") || (at("assert") && !newline(p))) && is(p + 1, "{")) { p++; skip(); } }
    void export_(vector<Node*>& v) {
        size_t from = p++; auto* e = make(N::Export, from); T.module_ = true; if (at("=")) { p++; e->f |= N::Default | N::Star; e->x = value(); v.push_back(ended(e)); end_statement(); return; } if (at("as") && is(p + 1, "namespace")) { p += 3; end_statement(); return; }
        if (eat("default")) { e->f |= N::Default; if (at("function") || (at("async") && is(p + 1, "function") && !newline(p + 1))) { size_t q = p; unsigned fl = N::Decl; if (eat("async")) fl |= N::Async; e->x = function(q, fl); e->x->a = t[q].a; eat(";"); } else if (at("class") || (at("abstract") && is(p + 1, "class"))) { size_t q = p; e->x = class_(q, {}); e->x->f |= N::Decl; } else if (at("@")) { size_t q = p; vector<Node*> deco; decorators(deco); e->x = class_(q, deco); } else if (ts && at("interface")) { vector<Node*> w; statement(w); if (!w.empty()) v.push_back(w[0]); return; } else { e->x = value(); end_statement(); } v.push_back(ended(e)); return; }
        bool types = at("type") && (is(p + 1, "{") || is(p + 1, "*")); if (types) p++; if (at("*")) { size_t q = p++; auto* x = make(N::Bind, q, "*"); x->t = "*"; if (eat("as")) { if (t[p].k == 's') hide(t[p].a + 1, t[p].b), x->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); else x->s = text(p); p++; } expect("from"); source(e); T.kids(e, {x}); v.push_back(ended_keep(e)); end_statement(); return; }
        if (at("{")) { size_t open = p++; vector<Node*> b; while (t[p].k && !at("}")) { if (at("type") && word(p + 1) && !is(p + 1, "as")) { p++; types = types || false; } auto* x = make(N::Bind, p); if (t[p].k == 's') { x->t = x->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); } else if (word(p)) x->t = x->s = text(p); else { wrong("expected a name, got " + shown()); break; } x->b = t[p].b; p++; if (eat("as")) { if (t[p].k == 's') { x->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); } else x->s = text(p); p++; } if (types) x->f |= N::TypeOnly; b.push_back(x); if (!eat(",")) break; } expect("}", open, "{"); T.kids(e, b); if (eat("from")) source(e); v.push_back(ended_keep(e)); end_statement(); return; }
        vector<Node*> w; size_t q = p; statement(w); for (auto* x : w) { auto* e2 = make(N::Export, q); e2->x = x; e2->a = t[from].a; e2->line = t[from].line; v.push_back(ended(e2)); }
    }
    void source(Node* e) { if (t[p].k == 's') { e->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); e->a = t[p].a + 1; e->b = t[p].b - 1; hide(t[p].a + 1, t[p].b); p++; attributes(); } else wrong("expected the file to take it from, got " + shown()); }
    void statement(vector<Node*>& v) {
        size_t from = p; if (eat(";")) return; if (at("{")) { v.push_back(block()); return; } if (t[p].k == 'n') {
            string_view w = text(p); bool next_word = word(p + 1) && !newline(p + 1);
            if (w == "var" || (w == "const" && !(ts && is(p + 1, "enum"))) || (w == "let" && (id(p + 1) || is(p + 1, "{") || is(p + 1, "["))) || (w == "using" && next_word && id(p + 1) && !is(p + 1, "in") && !is(p + 1, "of")) || (w == "await" && is(p + 1, "using") && word(p + 2))) { declaration(v); end_statement(); return; }
            if (w == "function" || (w == "async" && is(p + 1, "function") && !newline(p + 1))) { unsigned fl = N::Decl; if (eat("async")) fl |= N::Async; auto* f = function(p, fl); f->a = t[from].a; f->line = t[from].line; if (f->is(N::NoBody)) end_statement(); v.push_back(f); return; } if (w == "class" || (ts && w == "abstract" && is(p + 1, "class"))) { auto* c = class_(from, {}); c->f |= N::Decl; v.push_back(c); return; }
            if (w == "if") { p++; condition(v); one(v); if (at("else")) { p++; one(v); } return; } if (w == "while") { p++; condition(v); one(v); return; } if (w == "do") { p++; one(v); if (expect("while")) condition(v); eat(";"); return; } if (w == "with") { p++; T.odd = true; condition(v); one(v); return; }
            if (w == "for") {
                p++; eat("await"); size_t open = p; vector<Node*> q; if (!expect("(")) return; size_t close = mate[open] >= 0 ? (size_t)mate[open] : t.size() - 1; if (!at(";")) {
                    bool decl = at("var") || at("const") || (at("let") && !is(p + 1, "in") && !is(p + 1, "of")) || (at("using") && id(p + 1) && !is(p + 1, "of")) || (at("await") && is(p + 1, "using")); bool var = at("var"); size_t b = p; if (decl) { if (at("await")) p++; p++; } no_in = true; Node* x = decl ? pattern() : nullptr; if (ts && decl && eat(":")) type(); if (!decl) { if (at("async") && is(p + 1, "of")) x = name(p++); else x = comma(); }
                    if (at("of") || at("in")) { no_in = false; auto* e = make(N::Each, b); e->f |= (at("in") ? (unsigned)N::Const : 0u) | (decl ? (unsigned)N::Decl : 0u) | (var ? (unsigned)N::Var : 0u); p++; e->x = comma(); T.kids(e, {x}); q.push_back(ended(e)); } else { if (decl) { auto* a = make(N::Assign, b); a->f |= N::Decl | (var ? (unsigned)N::Var : 0u); if (eat("=")) a->x = value(); T.kids(a, {x}); q.push_back(ended(a)); while (eat(",")) { size_t z = p; auto* a2 = make(N::Assign, z); a2->f |= N::Decl | (var ? (unsigned)N::Var : 0u); auto* y = pattern(); if (ts && eat(":")) type(); if (eat("=")) a2->x = value(); T.kids(a2, {y}); q.push_back(ended(a2)); } } else if (x) q.push_back(x); no_in = false; expect(";"); if (!at(";")) q.push_back(comma()); expect(";"); if (!at(")")) q.push_back(comma()); }
                } else { p++; if (!at(";")) q.push_back(comma()); expect(";"); if (!at(")")) q.push_back(comma()); } no_in = false; (void)close; expect(")", open, "("); one(q); auto* n = seq(q, from); n->f |= N::Scope; v.push_back(n); return;
            }
            if (w == "return") { p++; auto* r = make(N::Return, from); if (t[p].k && !at(";") && !at("}") && !newline(p)) r->x = comma(); v.push_back(ended(r)); end_statement(); return; } if (w == "throw") { p++; v.push_back(comma()); end_statement(); return; } if (w == "break" || w == "continue") { p++; if (word(p) && !newline(p)) p++; end_statement(); return; } if (w == "debugger") { p++; end_statement(); return; }
            if (w == "switch") { p++; condition(v); size_t open = p; if (!expect("{")) return; vector<Node*> q; while (t[p].k && !at("}")) { if (at("case")) { p++; q.push_back(comma()); expect(":"); } else if (at("default")) { p++; expect(":"); } else { wrong("expected 'case', got " + shown()); p++; } while (t[p].k && !at("}") && !at("case") && !(at("default") && is(p + 1, ":"))) { size_t was = p; statement(q); if (p == was) { wrong("unexpected " + shown()); p++; } } } expect("}", open, "{"); auto* n = seq(q, open); n->f |= N::Scope; v.push_back(n); return; }
            if (w == "try") { p++; v.push_back(block()); if (at("catch")) { p++; vector<Node*> q; size_t b = p; if (eat("(")) { auto* h = make(N::With, p); h->f |= N::TypeOnly | N::Decl; auto* x = pattern(); if (eat(":")) type(); T.kids(h, {x}); q.push_back(h); expect(")", b, "("); } q.push_back(block()); auto* n = seq(q, b); n->f |= N::Scope; v.push_back(n); } if (at("finally")) { p++; v.push_back(block()); } return; }
            if (w == "import" && !is(p + 1, "(") && !is(p + 1, ".")) { import_(v); return; } if (w == "export") { export_(v); return; } if (id(p) && is(p + 1, ":") ) { p += 2; statement(v); return; }
            if (ts || w == "enum") {
                if (w == "declare" && next_word) { p++; if (at("global") && is(p + 1, "{")) { p++; block(); return; } bool mod = at("module") || at("namespace"); vector<Node*> q; statement(q); for (auto* x : q) { x->f |= N::NoBody; if (!mod) v.push_back(x); } return; } if (w == "interface" && next_word) { interface(v); return; } if (w == "type" && next_word && (is(p + 2, "=") || is(p + 2, "<"))) { p++; auto* a = make(N::Assign, from); a->f |= N::Decl | N::TypeOnly; auto* n = name(p++); if (at("<")) generics(); expect("="); a->x = type(); T.kids(a, {n}); v.push_back(ended(a)); end_statement(); return; }
                if (w == "enum" || (w == "const" && is(p + 1, "enum"))) { if (at("const")) p++; p++; auto* c = make(N::Class, from); c->f |= N::Enum | N::Decl; if (word(p)) c->s = text(p++); c->t = s.substr(c->a, t[p].a - c->a); size_t open = p; if (!expect("{")) return; vector<Node*> q; while (t[p].k && !at("}")) { auto* f = make(N::Field, p); f->f |= N::Static; if (t[p].k == 's') { f->s = s.substr(t[p].a + 1, t[p].b - t[p].a - 2); hide(t[p].a + 1, t[p].b); p++; } else if (word(p)) { f->s = text(p); f->b = t[p].b; p++; } else if (at("[")) { skip(); } else { wrong("expected a name, got " + shown()); break; } if (eat("=")) f->x = value(); q.push_back(ended(f)); if (!eat(",")) break; } expect("}", open, "{"); T.kids(c, q); v.push_back(ended(c)); return; }
                if ((w == "namespace" || w == "module") && (next_word || (p + 1 < t.size() && t[p + 1].k == 's' && !newline(p + 1)))) { p++; bool quoted = t[p].k == 's'; string_view nm = text(p); size_t q = p; p++; while (eat(".")) if (word(p)) p++; if (!at("{")) { end_statement(); return; } bool was = T.module_; auto* b = block(); T.module_ = was; if (quoted) return; auto* a = make(N::Assign, from); a->f |= N::Decl; auto* n = make(N::Name, q, nm); auto* f = make(N::Func, from); f->f |= N::Arrow | N::Static; f->x = b; a->x = f; a->f |= N::Star; T.kids(a, {n}); v.push_back(ended(a)); return; } if (w == "global" && is(p + 1, "{")) { p++; block(); return; }
            }
        }
        if (at("@")) { vector<Node*> deco; decorators(deco); if (at("export")) { vector<Node*> q; export_(q); for (auto* x : q) { if (x->x && x->x->k == N::Class) x->x->z = seq(deco, from); v.push_back(x); } return; } auto* c = class_(from, deco); c->f |= N::Decl; v.push_back(c); return; }
        v.push_back(comma()); end_statement();
    }
    void condition(vector<Node*>& v) { size_t open = p; if (!expect("(")) return; v.push_back(comma()); expect(")", open, "("); }
    void interface(vector<Node*>& v) {
        size_t from = p++; auto* c = make(N::Class, from); c->f |= N::Iface | N::Decl; c->s = text(p); p++; if (at("<")) generics(); vector<Node*> up; size_t q = p; if (eat("extends")) do up.push_back(type()); while (eat(",")); c->x = seq(up, q); c->t = s.substr(c->a, t[p].a - c->a); if (!at("{")) { wrong("expected '{', got " + shown()); return; } auto* d = object_type(); vector<Node*> m; for (auto* f : *d) if (f->x && f->x->k == N::Func) { f->x->f &= ~(unsigned)N::TypeOnly; f->x->f |= f->f & N::Getter; if (f->x->s.empty()) { f->x->s = f->s; f->x->a = f->a; f->x->line = f->line; } m.push_back(f->x); } else { auto* g = T.make(N::Field, f->line, f->a, f->s); g->b = f->b; g->last = f->last; g->y = f->x; m.push_back(g); } T.kids(c, m); v.push_back(ended(c));
    }
    Node* whole() {
        vector<Node*> v; while (t[p].k) { size_t was = p, k = v.size(); statement(v); if (p == was) { wrong("unexpected " + shown()); p++; }
            uint64_t h = 1469598103934665603ull; auto put = [&](char c) { h = (h ^ (unsigned char)c) * 1099511628211ull; }; for (size_t i = was; i < p; i++) { if (i > was && t[i].line != t[i - 1].line && t[i - 1].k == 'n') put('\n'); for (char c : s.substr(t[i].a, t[i].b - t[i].a)) put(c); put(1); } if (single) T.units.push_back({t[was].line, t[p ? p - 1 : 0].line, t[was].a, t[p ? p - 1 : 0].b, (uint32_t)k, (uint32_t)v.size(), h}); }
        auto* n = seq(v, 0); return n;
    }
    bool single = false;

    // ---- HTML, Vue, Svelte: the scripts, and the code in attributes such as onclick="save()"
    static bool tag_at(string_view s, size_t i, string_view w) { if (i + w.size() >= s.size()) return false; for (size_t k = 0; k < w.size(); k++) if (tolower((unsigned char)s[i + k]) != w[k]) return false; char c = s[i + w.size()]; return isspace((unsigned char)c) || c == '>' || c == '/'; }
    void page(bool component) {
        vector<Node*> v; size_t i = 0, n = s.size(), shown = 0; int line = 1; auto lines = [&](size_t a, size_t b) { return (int)std::count(s.begin() + (long)a, s.begin() + (long)std::min(b, n), '\n'); };
        auto code = [&](size_t a, size_t b, int l, bool statements, bool ts_) { hide(shown, a); shown = b; string err = T.error; int el = T.error_line; ScriptReader r(T, s, a, b, l, ts_, component); if (!r.t[0].k) return; if (statements) { auto* x = r.whole(); v.push_back(x); } else { v.push_back(r.comma()); } if (!statements && !T.error.empty() && err.empty()) { T.error = err; T.error_line = el; } };
        while (i < n) {
            if (component && svelte && s[i] == '{' && i + 1 < n && strchr("#:@", s[i + 1])) { size_t e = std::min(s.find('}', i), n); string_view w = s.substr(i, e - i); for (const char* q : {" as ", ":then ", ":catch ", " then ", "#snippet ", "@const "}) if (size_t at_ = w.find(q); at_ != w.npos) names_in(w.substr(at_ + strlen(q))); }
            if (s[i] == '\n') { line++; i++; continue; } if (component && s.substr(i, 2) == "{{") { size_t e = s.find("}}", i); if (e != s.npos) { code(i + 2, e, line, false, true); line += lines(i, e); i = e + 2; continue; } } if (component && svelte && s[i] == '{' && i + 1 < n && !strchr("#:/@", s[i + 1])) { int l = line; size_t e = scan(i + 1, n, line, nullptr, true); if (e < n) { code(i + 1, e, l, false, true); i = e + 1; continue; } line = l; }
            if (s[i] != '<') { i++; continue; } if (s.substr(i, 4) == "<!--") { size_t e = s.find("-->", i); if (e == s.npos) e = n; line += lines(i, e); i = e; continue; } if (i + 1 >= n || !isalpha((unsigned char)s[i + 1])) { i++; continue; }
            bool script = tag_at(s, i + 1, "script"), style = tag_at(s, i + 1, "style"); size_t k = i + 1; string kind, src; bool other = false, ts_ = false; while (k < n && !isspace((unsigned char)s[k]) && s[k] != '>' && s[k] != '/') k++;
            while (k < n && s[k] != '>') {
                if (s[k] == '\n') { line++; k++; continue; } if (isspace((unsigned char)s[k]) || s[k] == '/') { k++; continue; } size_t a = k; while (k < n && !isspace((unsigned char)s[k]) && s[k] != '=' && s[k] != '>' && s[k] != '/') k++; string attr = lower(string(s.substr(a, k - a))); if (k == a) { k++; continue; } while (k < n && isspace((unsigned char)s[k])) { if (s[k] == '\n') line++; k++; } if (k >= n || s[k] != '=') continue; k++; while (k < n && isspace((unsigned char)s[k])) { if (s[k] == '\n') line++; k++; }
                size_t b = k, e; int l = line; if (k < n && (s[k] == '"' || s[k] == '\'')) { char q = s[k]; b = k + 1; e = s.find(q, b); if (e == s.npos) e = n; k = std::min(n, e + 1); } else if (k < n && s[k] == '{' && svelte) { b = k + 1; e = scan(b, n, line, nullptr, true); line = l; k = std::min(n, e + 1); } else { while (k < n && !isspace((unsigned char)s[k]) && s[k] != '>') k++; e = k; } line += lines(b, e); string_view val = s.substr(b, std::min(e, n) - b);
                if (script && attr == "type") { kind = lower(string(val)); other = !kind.empty() && kind != "module" && !has(kind, "javascript") && !has(kind, "ecmascript") && kind != "text/babel" && kind != "text/jsx" && !has(kind, "typescript"); } if (component) { if (attr == "v-for") names_in(val.substr(0, std::min(val.find(" in "), val.find(" of ")))); else if (attr.starts_with("v-slot") || attr[0] == '#' || attr == "slot-scope") names_in(val); else if (attr.starts_with("let:")) names_in(string_view(s).substr(a + 4, k - a)); } if (script && attr == "lang") ts_ = has(val, "ts"); if (script && attr == "src") src = string(val);
                bool handler = (attr.size() > 3 && attr.starts_with("on") && !has(attr, ":") && !svelte && std::all_of(attr.begin(), attr.end(), [](unsigned char c) { return isalpha(c); })) || (component && (attr[0] == '@' || attr[0] == ':' || attr.starts_with("v-on:") || attr.starts_with("v-bind:") || attr.starts_with("v-if") || attr.starts_with("v-else-if") || attr.starts_with("v-show") || attr.starts_with("v-model") || attr.starts_with("v-html") || attr.starts_with("v-text"))) || (svelte && e > b && s[b - 1] == '{'); if (handler && !val.empty()) code(b, std::min(e, n), l, attr[0] != ':' && !attr.starts_with("v-b") && !svelte, component);
            }
            if (k < n) k++; i = k; if (script || style) { size_t e = k; string close = script ? "</script" : "</style"; for (; e < n; e++) if (s[e] == '<' && e + 1 < n && s[e + 1] == '/' && lower(string(s.substr(e, close.size()))) == close) break; if (script && !other && e > k) { bool was = T.module_; T.module_ = kind == "module" || component; code(k, e, line, true, ts_); T.module_ = T.module_ || was; } if (script && !src.empty()) T.scripts.push_back(src); line += lines(k, e); i = e; }
        }
        hide(shown, n); T.top = T.make(N::Seq, 1, 0); T.kids(T.top, v); T.top->last = T.lines = line; T.top->b = (uint32_t)n;
    }
    bool svelte = false;
    void names_in(string_view w) { for (size_t i = 0; i < w.size();) { if (!id_start(w[i])) { i++; continue; } size_t a = i; while (i < w.size() && id_char(w[i])) i++; T.known.push_back(w.substr(a, i - a)); } }       // what a loop or a slot of the page defines
public:
    ScriptReader(Tree& tree, const string& ext) : TokenReader(tree, *tree.text) {
        if (ext == ".html" || ext == ".htm" || ext == ".vue" || ext == ".svelte") { svelte = ext == ".svelte"; t.push_back({0, 1, 0, 0}); page(ext == ".vue" || ext == ".svelte"); return; } ts = ext == ".ts" || ext == ".mts" || ext == ".cts" || ext == ".tsx" || has(s.substr(0, 1500), "@flow"); jsx = ext != ".ts" && ext != ".mts" && ext != ".cts"; if (ext == ".mjs" || ext == ".cjs") T.module_ = true;
        int line = 1; scan(0, s.size(), line, &t, false); t.push_back({0, line, (uint32_t)s.size(), (uint32_t)s.size()}); T.lines = line; pair_up(); single = true; T.top = whole(); T.top->line = 1; T.top->last = T.lines;
    }
};

// ---------------------------------------------------------------- what a file defines, as Outline finds it for C++ and C#
// Every function that has a name is listed, also one inside of another: outer.inner. Of Node::aux it makes the number of
// the item, or -1 for a function without a name, whose code counts as part of the function around it.
class TreeItems {
    Tree& T; string_view s; vector<Item>& items; bool tests; string titles; using N = Node; std::set<std::pair<int, string>> seen;
    static string squash(string_view t) { string o; for (char c : t) if (!isspace((unsigned char)c)) o += c; else if (!o.empty() && o.back() != ' ') o += ' '; while (!o.empty() && o.back() == ' ') o.pop_back(); return o; }
    int depth(int parent) const { return parent < 0 ? 0 : items[(size_t)parent].depth + 1; }
    int add(Item::Kind k, const Node* n, const string& name, const string& text, int parent, int last) { items.push_back({n->line, std::max(n->line, last), depth(parent), k, name, clip(text, 400), parent, "", false}); return (int)items.size() - 1; }
    string head(const Node* from, const Node* f) const {        // from the beginning of the statement to the body
        size_t a = from->a, b = f->x ? f->x->a : f->b; if (!f->t.empty() && from == f) return squash(f->t); if (b <= a || b > s.size()) b = std::min(s.size(), a + 120); string o = squash(s.substr(a, b - a)); while (!o.empty() && (o.back() == '{' || o.back() == ' ')) o.pop_back(); return o;
    }
    // cart.total -> cart, total. Of a longer chain only the last two names count.
    static bool path(const Node* n, string& owner, string& name) {
        if (!n) return false; if (n->k == N::Name) { name = string(n->s); return true; } if (n->k != N::Attr) return false; name = string(n->s); const Node* x = n->x; if (x && x->k == N::Attr && x->s == "prototype") x = x->x;
        if (x && (x->k == N::Name || x->k == N::Attr)) { owner = string(x->s); if (owner == "exports" || owner == "module" || owner == "self" || owner == "this" || owner == "cls" || owner == "window" || owner == "globalThis") owner.clear(); } return true;
    }
    bool is_test_class(int parent) const { if (parent < 0) return false; auto& c = items[(size_t)parent]; return c.kind == Item::Type && (c.name.starts_with("Test") || has(c.text, "TestCase")); }
    void function(Node* from, Node* f, const string& name, int parent, string text = {}) {
        bool only_said = false; if (T.lang == Lang::Python && f->z) for (auto* d : *f->z) only_said = only_said || d->s == "overload";      // @overload: the real one comes below
        int it = add(only_said ? Item::Declaration : Item::Function, from, name, text.empty() ? head(from, f) : text, parent, std::max(from->last, f->last)); f->aux = only_said ? -1 : it; if (only_said) return;
        if (T.lang == Lang::Python && name.starts_with("test") && (parent < 0 ? tests : is_test_class(parent))) items[(size_t)it].test = true;
        inside(f, it);
    }
    void inside(Node* f, int parent) { if (f->z) for (auto* d : *f->z) visit(d, parent, {}); for (auto* p : *f) if (p->z) visit(p->z, parent, {}); visit(f->x, parent, {}); }
    void variable(Node* n, const string& owner, const string& name, int parent, const Node* from) {
        string full = owner.empty() ? name : owner + "::" + name; if (name.empty() || name == "_" || name == "exports" || !seen.insert({parent, full}).second) return;
        size_t b = s.find('\n', from->a); add(Item::Other, n, full, squash(s.substr(from->a, std::min(b, (size_t)from->a + 200) - from->a)), parent, n->line);
    }
    int class_of(int parent) const { while (parent >= 0 && items[(size_t)parent].kind != Item::Type) parent = items[(size_t)parent].parent; return parent; }
    void assign(Node* n, int parent, const string& owner) {
        if (n->is(N::TypeOnly)) { if (parent < 0) for (auto* t : *n) variable(t, "", string(t->s), parent, n); return; }
        Node* x = n->x; while (x && x->k == N::Cast && x->x && T.lang != Lang::Luau) x = x->x; string o, name;
        if (x && x->k == N::Func && n->n == 1 && path(n->v[0], o, name)) { if (!o.empty() && parent >= 0 && Source_last(items[(size_t)parent].name) == o) o.clear(); function(n, x, (o.empty() ? "" : o + "::") + name, parent); return; }
        if (x && x->k == N::Class && n->n == 1 && path(n->v[0], o, name)) { type(x, parent, name, n); return; }
        for (auto* t : *n) target(t, n, parent);
        if (n->n == 1 && x && (x->k == N::Dict || x->k == N::List) && path(n->v[0], o, name)) { for (auto* c : *x) visit(c, parent, name == "exports" ? "" : name); visit(x->x, parent, {}); return; }
        visit(x, parent, owner);
    }
    static string Source_last(const string& n) { size_t c = n.rfind("::"); return c == n.npos ? n : n.substr(c + 2); }
    void target(Node* t, Node* from, int parent) {
        if (!t) return; if (t->k == N::List || t->k == N::Dict) { for (auto* c : *t) target(c->k == N::Field ? c->x : c, from, parent); return; } if (t->k == N::Spread) { target(t->x, from, parent); return; }
        if (t->k == N::Name) { if (parent < 0 || items[(size_t)parent].kind == Item::Type) variable(t, "", string(t->s), parent, from); return; }
        if (t->k == N::Attr && t->x && t->x->k == N::Name && (t->x->s == "self" || t->x->s == "this")) { int c = class_of(parent); string o; if (c < 0 && parent >= 0) { string& p = items[(size_t)parent].name; if (size_t q = p.rfind("::"); q != p.npos) o = p.substr(0, q); } if (c >= 0 || !o.empty()) variable(t, o, string(t->s), c, from); return; }
        if (t->k == N::Attr && parent < 0) { string o, name; if (path(t, o, name)) variable(t, o, name, parent, from); }
    }
    void type(Node* c, int parent, const string& name, Node* from) {
        int it = add(Item::Type, from, name, head_of_class(c, from), parent, std::max(from->last, c->last)); c->aux = it; if (c->z) for (auto* d : *c->z) visit(d, parent, {}); if (c->x) visit(c->x, parent, {});
        for (auto* m : *c) { if (m->k == N::Field) { string n(m->s); if (m->x && m->x->k == N::Func) function(m, m->x, n, it); else { if (!n.empty()) variable(m, "", n, it, m); visit(m->x, it, {}); } } else if (m->k == N::Func && !m->s.empty()) { if (m->is(N::NoBody)) add(Item::Declaration, m, string(m->s), head(m, m), it, m->last); else function(m, m, string(m->s), it); } else visit(m, it, {}); }
    }
    string head_of_class(Node* c, Node* from) const { if (!c->t.empty() && from == c) return squash(c->t); size_t a = from->a, b = s.find_first_of("{\n", a); return squash(s.substr(a, std::min(b == s.npos ? s.size() : b, a + 200) - a)); }
    // describe("cart", ...) and it("adds up", ...)
    bool test_call(Node* n, int parent) {
        static const std::set<string_view> hooks = {"beforeEach", "beforeAll", "afterEach", "afterAll", "before", "after", "setup", "teardown"}; if (tests && n->n && n->v[0]->k == N::Func && n->x && n->x->k == N::Name && hooks.count(n->x->s)) { int it = add(Item::Function, n, (titles.empty() ? "" : titles + " > ") + string(n->x->s), string(n->x->s) + "(...)", parent, n->last); n->v[0]->aux = it; inside(n->v[0], it); return true; }
        if (!tests || !n->n || n->v[0]->k != N::Str) return false; Node* f = n->x; while (f && (f->k == N::Attr || f->k == N::Call)) f = f->x; if (!f || f->k != N::Name) return false; static const std::set<string_view> one = {"it", "test", "itSKIP", "itFOCUS", "itFIXME", "fit", "xit", "specify"}, many = {"describe", "suite", "context", "describeSKIP", "describeFOCUS", "fdescribe", "xdescribe"};
        Node* body = nullptr; for (auto* a : *n) if (a->k == N::Func) body = a; if (!body) return false; bool t = one.count(f->s), m = many.count(f->s); if (!t && !m) return false; string was = titles, title = plain(n->v[0]->s); titles += (titles.empty() ? "" : " > ") + title;
        if (t) { int it = add(Item::Function, n, titles, string(f->s) + "(\"" + title + "\")", parent, n->last); items[(size_t)it].test = true; body->aux = it; inside(body, it); } else { body->aux = -1; inside(body, parent); }
        titles = was; return true;
    }
    static string plain(string_view t) { string o = squash(t); for (size_t i; (i = o.find("::")) != o.npos;) o.erase(i, 1); return o; }
    // ipcMain.handle("save", async () => { ... }), remote.OnServerEvent:Connect(function() ... end): code that waits for something
    // to happen is listed under what it waits for.
    bool handler(Node* n, int parent) {
        static const std::set<string_view> words = {"on", "once", "handle", "handleOnce", "addEventListener", "addListener", "prependListener", "subscribe", "listen", "get", "post", "put", "patch", "delete", "del", "head", "options", "all", "use", "route", "command", "action", "register", "registerCommand", "task", "event", "when", "watch", "bind", "live", "delegate"};
        if (tests || !n->n || !n->x || n->x->k != N::Attr || n->is(N::New) || n->is(N::Jsx) || T.lang == Lang::Python) return false; Node* f = n->v[n->n - 1]; if (f->k != N::Func || !f->x || f->x->k != N::Seq || f->last <= f->line) return false; string o, name, what;
        if (T.lang == Lang::Luau) { string_view w = n->x->s; if (!n->x->is(N::Colon) || (w != "Connect" && w != "Once" && w != "ConnectParallel" && w != "connect") || !path(n->x->x, o, name)) return false; what = plain(name) + ":" + string(w); }
        else { if (n->n < 2 || n->v[0]->k != N::Str || n->v[0]->s.empty() || n->v[0]->s.size() > 80 || !words.count(n->x->s)) return false; path(n->x, o, name); what = string(n->x->s) + " " + plain(n->v[0]->s); }
        visit(n->x->x, parent, {}); for (auto* a : *n) if (a != f) visit(a, parent, {}); size_t from = n->a, b = std::min((size_t)f->x->a, s.size()); for (Node* q = n->x; q; q = q->x) from = std::min(from, (size_t)q->a); string text = squash(s.substr(from, b > from ? b - from : 0)); while (!text.empty() && (text.back() == '{' || text.back() == ' ')) text.pop_back();
        int it = add(Item::Function, n, (o.empty() ? "" : plain(o) + "::") + what, text, parent, n->last); f->aux = it; inside(f, it); return true;
    }
    void visit(Node* n, int parent, const string& owner) {
        if (!n) return;
        switch (n->k) {
            case N::Func: if (n->is(N::TypeOnly)) return; if (n->is(N::Decl) && !n->s.empty()) { function(n, n, string(n->s), parent); return; } n->aux = -1; inside(n, parent); return;
            case N::Class: type(n, parent, n->s.empty() ? string("class") : string(n->s), n); return;
            case N::Assign: assign(n, parent, owner); return;
            case N::Field: if (n->x && n->x->k == N::Func && !n->s.empty()) { function(n, n->x, (owner.empty() ? "" : owner + "::") + string(n->s), parent); return; } visit(n->y, parent, {}); if (n->x && n->x->k == N::Dict) { for (auto* c : *n->x) visit(c, parent, string(n->s)); return; } visit(n->x, parent, {}); return;
            case N::Call: if (test_call(n, parent) || handler(n, parent)) return; if (n->is(N::Jsx)) { for (auto* c : *n) { Node* x = c->k == N::Field ? c->x : c; if (x && x->k == N::Func) { x->aux = -1; inside(x, parent); } else visit(x, parent, {}); } return; } break;
            case N::Return: if (n->x && n->x->k == N::Dict) { for (auto* c : *n->x) visit(c, parent, {}); return; } break;
            case N::Import: case N::Global: case N::Name: case N::Str: case N::Lit: return;
            case N::Cast: visit(n->x, parent, {}); return;
            case N::Dict: if (n->is(N::TypeOnly)) return; for (auto* c : *n) visit(c, parent, owner); visit(n->x, parent, {}); return;
            default: break;
        }
        visit(n->x, parent, {}); visit(n->y, parent, {}); if (n->k != N::Param) visit(n->z, parent, {}); for (auto* c : *n) visit(c, parent, {});
    }
public:
    TreeItems(Tree& tree, vector<Item>& out, bool test_file) : T(tree), s(*tree.text), items(out), tests(test_file) {
        visit(T.top, -1, {});
        if (T.lang == Lang::Luau) {     // a table with functions of its own is what a class is in other languages
            std::set<string> owners; for (auto& i : items) if (i.kind == Item::Function) if (size_t c = i.name.rfind("::"); c != i.name.npos) owners.insert(i.name.substr(0, c));
            for (auto& i : items) if (i.kind == Item::Other && i.parent < 0 && owners.count(i.name)) i.kind = Item::Type;
        }
        vector<int> order(items.size()), to(items.size()); for (size_t i = 0; i < order.size(); i++) order[i] = (int)i; (void)to;
    }
};
