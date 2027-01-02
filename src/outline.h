// Where things are defined, read from the text alone: no compiler, no index, nothing to keep up to date.
#pragma once
#include "util.h"

inline bool is_sharp(const fs::path& p) { return lower(p.extension().string()) == ".cs"; }

// A C# string or character at s[i], with any of $ @ """ before it: returns where it ends, or i when there is none.
// What stands between the braces of $"..." is code, and hole(from, to) is called for it.
template <class F> size_t sharp_text(string_view s, size_t i, F hole) {
    size_t n = s.size(), q = i, dollars = 0; bool at = false; if (i >= n) return i;
    if (s[i] == '\'') { size_t e = i + 1; while (e < n && s[e] != '\'' && s[e] != '\n') e += s[e] == '\\' ? 2 : 1; return e < n && s[e] == '\'' ? e + 1 : i + 1; }
    while (q < n && (s[q] == '$' || s[q] == '@')) { if (s[q] == '$') dollars++; else at = true; q++; }
    if (q >= n || s[q] != '"') return i;
    size_t quotes = 0; while (q + quotes < n && s[q + quotes] == '"') quotes++;
    bool raw = quotes >= 3 && !at; size_t e = q + (raw ? quotes : 1);
    while (e < n) {
        char c = s[e];
        if (raw) { if (c == '"') { size_t k = 0; while (e + k < n && s[e + k] == '"') k++; if (k >= quotes) return e + k; e += k; continue; } }
        else if (c == '"') { if (at && e + 1 < n && s[e + 1] == '"') { e += 2; continue; } return e + 1; }
        else if (c == '\\' && !at) { e += 2; continue; }
        else if (c == '\n' && !at) return e;       // never closed
        if (c == '{' && dollars) {
            size_t k = 0; while (e + k < n && s[e + k] == '{') k++;
            if (raw ? k < dollars : k % 2 == 0) { e += k; continue; }       // {{ is a brace of the text
            size_t a = e += k, stop = 0; int d = 0;
            while (e < n) {
                size_t t = sharp_text(s, e, hole); if (t != e) { e = t; continue; }
                char x = s[e]; if (x == '}' && d <= 0) break;
                if (x == '(' || x == '[' || x == '{') d++; else if (x == ')' || x == ']' || x == '}') d--;
                else if ((x == ':' || x == ',') && d == 0 && !stop) stop = e;        // how to print it, not code
                e++;
            }
            hole(a, stop ? stop : e); e += raw ? dollars : 1; continue;
        }
        e++;
    }
    return n;
}

struct Item {
    int line, end, depth; enum Kind { Type, Function, Declaration, Other } kind; string name, text;
    int parent = -1;            // the type it stands in
    string space;               // the namespace; "-" when it has no name, so that nothing outside the file sees it
    bool test = false;          // C#: has [Fact], [Test] and the like
};

class Outline {
public:
    // One line that always includes the name.
    static string show(const Item& i) {
        string t = i.text; if (t.size() <= 140) return t;
        for (size_t a; (a = t.find("template <")) < 2 || (a = t.find("template<")) < 2;) { size_t p = t.find('<'); int d = 0; for (; p < t.size(); p++) { if (t[p] == '<') d++; else if (t[p] == '>' && t[p - 1] != '-' && --d == 0) break; } if (p >= t.size()) break; t = "[template] " + trim(t.substr(p + 1)); }
        size_t a = t.find(i.name + "("); if (a == t.npos) a = t.find(i.name);
        if (a != t.npos && a + i.name.size() > 100) t = (t.starts_with("[template]") ? "[template] ... " : "... ") + t.substr(a);
        return clip(t, 140);
    }
    vector<Item> items; int lines = 1;
    explicit Outline(string_view src, bool sharp_ = false) : s(src), sharp(sharp_) { if (sharp) scan_sharp(); else scan(); }

private:
    string_view s; bool sharp = false; size_t i = 0; string head; int head_line = 0;
    struct Frame { bool scope; int item; string space; }; vector<Frame> stack; vector<vector<Frame>> saved;

    static bool word(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }
    static bool starts(const string& h, string_view w) { return h.size() > w.size() && h.compare(0, w.size(), w) == 0 && !word(h[w.size()]); }
    void line() { if (s[i] == '\n') lines++; }
    void add(char c) {
        if (isspace((unsigned char)c)) { if (!head.empty() && head.back() != ' ') head += ' '; return; }
        if (head.empty()) head_line = lines;
        head += c;
    }
    void reset() { head.clear(); }

    // Comments, strings and character constants. True when it moved past one.
    bool skip(bool keep) {
        char c = s[i], n = i + 1 < s.size() ? s[i + 1] : 0;
        if (c == '/' && n == '/') { while (i < s.size() && (s[i] != '\n' || s[i - 1] == '\\')) { line(); i++; } return true; }
        if (c == '/' && n == '*') { for (i += 2; i < s.size() && !(s[i] == '*' && i + 1 < s.size() && s[i + 1] == '/'); i++) line(); i += 2; return true; }
        if (sharp) {
            size_t e = c == '"' || c == '\'' || c == '$' || c == '@' ? sharp_text(s, i, [](size_t, size_t) {}) : i; if (e == i) return false;
            if (keep) { string t(s.substr(i, e - i)); add('"'); for (char x : clip(t.substr(t.find_first_of("\"'") + 1), 60)) if (x != '"') add(x == '\n' ? ' ' : x); add('"'); }
            for (; i < e; i++) line();
            return true;
        }
        if (c == '"' && i && s[i - 1] == 'R') {
            size_t p = s.find('(', i); if (p == s.npos || p - i > 17) { i++; return true; }
            string close = ")" + string(s.substr(i + 1, p - i - 1)) + "\""; size_t e = s.find(close, p); e = e == s.npos ? s.size() : e + close.size();
            for (; i < e; i++) line();
            return true;
        }
        if (c == '"' || (c == '\'' && !(i && isalnum((unsigned char)s[i - 1]) && isalnum((unsigned char)n)))) {
            if (keep) add(c);
            for (i++; i < s.size() && s[i] != c && s[i] != '\n'; i++) { if (keep) add(s[i]); if (s[i] == '\\') { i++; if (i < s.size()) line(); } }
            if (keep) add(c);
            if (i < s.size() && s[i] == c) i++;
            return true;
        }
        return false;
    }
    bool starts_line() const { size_t b = i; while (b && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--; return b == 0 || s[b - 1] == '\n'; }
    string directive_text() {       // moves to the end of the line, and of the lines it continues on
        size_t b = i; while (i < s.size() && !(s[i] == '\n' && !(i && (s[i - 1] == '\\' || (s[i - 1] == '\r' && i > 1 && s[i - 2] == '\\'))))) { line(); i++; }
        return trim(s.substr(b + 1, i - b - 1));
    }
    void close_if(int& nest) { if (nest) nest--; else if (!saved.empty()) saved.pop_back(); }
    // Moves past the code up to the next #else or #endif of this level. True when it was the #endif.
    bool skip_branch(int& nest) {
        for (int deep = 0; i < s.size();) {
            if (s[i] == '#' && starts_line()) {
                string d = directive_text();
                if (d.starts_with("if")) deep++;
                else if (d.starts_with("endif") && deep-- == 0) { close_if(nest); return true; }
                else if (d.starts_with("el") && deep == 0) return false;
            } else { line(); i++; }
        }
        return true;
    }
    // From an opening bracket to just after its partner.
    void balanced() {
        int d = 0, nest = 0;
        while (i < s.size()) {
            if (s[i] == '#' && starts_line()) {     // of #if ... #else ... #endif only the first part counts
                string d = directive_text();
                if (d.starts_with("if")) { nest++; if (d == "if 0") skip_branch(nest); }
                else if (d.starts_with("el")) { while (i < s.size() && !skip_branch(nest)) {} }
                else if (d.starts_with("endif")) close_if(nest);
                continue;
            }
            if (skip(false)) continue;
            line(); char c = s[i++];
            if (c == '{') d++; else if (c == '}' && --d == 0) return;
        }
    }
    static string bare(string h) {          // without template<...>, attributes and leading macros
        for (;;) {
            size_t a = h.find_first_not_of(' '); h = a == h.npos ? "" : h.substr(a);
            if (starts(h, "template") || h.compare(0, 2, "[[") == 0) {
                char o = h[0] == '[' ? '[' : '<', c = o == '[' ? ']' : '>'; size_t p = h.find(o); int d = 0; if (p == h.npos) return h;
                for (; p < h.size(); p++) { if (h[p] == o) d++; else if (h[p] == c && !(c == '>' && p && h[p - 1] == '-') && --d == 0) break; }
                h = p < h.size() ? h.substr(p + 1) : ""; continue;
            }
            size_t e = 0; bool caps = false; while (e < h.size() && word(h[e])) { if (islower((unsigned char)h[e])) { e = 0; break; } caps = caps || isupper((unsigned char)h[e]); e++; }
            string rest = e > 2 && caps && e < h.size() && h[e] == ' ' ? h.substr(e + 1) + " " : "";
            if (!rest.empty() && (starts(rest, "class") || starts(rest, "struct") || starts(rest, "namespace") || starts(rest, "enum") || starts(rest, "template"))) { h = trim(rest); continue; }
            return h;
        }
    }
    static size_t open_paren(const string& h) {     // the one that starts the parameters
        size_t op = h.find("operator"); if (op != h.npos && (op == 0 || !word(h[op - 1]))) { size_t p = h.find('(', op); return p != h.npos && p + 1 < h.size() && h[p + 1] == ')' && h.find('(', p + 2) != h.npos ? h.find('(', p + 2) : p; }
        int d = 0;
        for (size_t p = 0; p < h.size(); p++) { if (h[p] == '<') d++; else if (h[p] == '>' && d && h[p - 1] != '-') d--; else if (h[p] == '(' && !d) { string before = trim(h.substr(0, p)); if (!before.ends_with("__declspec") && !before.ends_with("__attribute__") && !before.ends_with("alignas")) return p; p = h.find(')', p); if (p == h.npos) return p; } }
        return h.npos;
    }
    static string name_before(const string& h, size_t p) {
        if (size_t op = h.rfind("operator", p); op != h.npos && op < p && (op == 0 || !word(h[op - 1]))) { while (op && (word(h[op - 1]) || h[op - 1] == ':')) op--; return trim(h.substr(op, p - op)); }
        while (p && h[p - 1] == ' ') p--;
        string name;
        while (p) {
            char c = h[p - 1];
            if (c == '>' && name.starts_with("::")) { int d = 0; size_t q = p; while (q) { q--; if (h[q] == '>') d++; else if (h[q] == '<' && --d == 0) break; } if (d) break; p = q; continue; }      // SkipList<K, C>::Insert
            if (!word(c) && c != ':' && c != '~') break;
            name.insert(name.begin(), c); p--;
        }
        return name;
    }
    static string type_name(const string& h) {
        size_t e = h.size(); for (size_t p = 1; p < h.size(); p++) if (h[p] == ':' && h[p - 1] != ':' && (p + 1 == h.size() || h[p + 1] != ':')) { e = p; break; }
        string t = trim(h.substr(0, e)); if (t.ends_with(" final")) t = trim(t.substr(0, t.size() - 6));
        string n; for (size_t a = 0, d = 0; a < t.size(); a++) { if (t[a] == '<') d++; else if (t[a] == '>' && d) { if (--d == 0 && t.compare(a + 1, 2, "::") != 0) break; } else if (!d) n += t[a]; }      // SkipList<K, C>::Node
        n = trim(n); size_t p = n.size(); while (p && (word(n[p - 1]) || n[p - 1] == ':')) p--;
        return n.substr(p);
    }
    // typedef unsigned int Id; typedef void (*Callback)(int); typedef char Name[20];
    static string typedef_name(const string& h) {
        if (size_t a = h.find("(*"); a != h.npos) { size_t b = a + 2, e; while (b < h.size() && h[b] == ' ') b++; e = b; while (e < h.size() && word(h[e])) e++; return h.substr(b, e - b); }
        size_t e = h.size(); if (size_t p = open_paren(h); p != h.npos) e = p; else if (size_t q = h.find('['); q != h.npos) e = q; while (e && !word(h[e - 1])) e--; size_t b = e; while (b && word(h[b - 1])) b--; return h.substr(b, e - b);
    }
    // typedef struct { ... } Foo;   the name comes last
    void named_after(int it) { if (!starts(items[it].text, "typedef")) return; size_t a = i; while (a < s.size() && (isspace((unsigned char)s[a]) || s[a] == '*')) a++; size_t e = a; while (e < s.size() && word(s[e])) e++; if (e > a) { string n(s.substr(a, e - a)); string& old = items[it].name; if (old.empty() || old == "struct" || old == "enum" || old == "union") old = n; } }
    // size_t usage_ GUARDED_BY(mutex_)   is a variable
    static size_t marked(const string& h, size_t p) {
        size_t e = p; while (e && h[e - 1] == ' ') e--; size_t b = e; while (b && word(h[b - 1])) b--; if (e - b < 4 || b < 3 || h[b - 1] != ' ') return h.npos; for (size_t q = b; q < e; q++) if (islower((unsigned char)h[q])) return h.npos;
        size_t n = b - 1; while (n && h[n - 1] == ' ') n--; const size_t whole = n; if (n && h[n - 1] == ']') { n = h.rfind('[', n); if (n == h.npos) return n; while (n && h[n - 1] == ' ') n--; } size_t w = n; while (w && word(h[w - 1])) w--; if (n == w || !w || isdigit((unsigned char)h[w])) return h.npos; string v = h.substr(w, n - w); if (v == "const" || v == "static" || v == "inline" || v == "void" || v == "int" || v == "bool" || v == "char" || v == "float" || v == "double") return h.npos;
        bool type = false; for (size_t q = 0; q < w; q++) type = type || word(h[q]); size_t c = h.find(')', p); string in = c == h.npos ? "" : trim(h.substr(p + 1, c - p - 1)); return type && !in.empty() && !has(in, " ") && !has(in, "*") && !has(in, "&") ? whole : h.npos;
    }
    int depth() const { int d = 0; for (auto& f : stack) d += f.item >= 0; return d; }
    bool in_scope() const { return stack.empty() || stack.back().scope; }
    int push(Item::Kind k, string name) {
        Item x; x.line = head_line; x.end = lines; x.depth = depth(); x.kind = k; x.name = std::move(name); x.text = trim(head);
        for (auto& f : stack) { if (f.item >= 0) x.parent = f.item; else if (!f.space.empty()) x.space = f.space == "-" || x.space.empty() ? f.space : x.space == "-" ? x.space : x.space + "::" + f.space; }
        items.push_back(x); return (int)items.size() - 1;
    }

    void open_brace() {
        string h = bare(trim(head));
        if (starts(h, "namespace") || starts(h, "inline namespace") || h == "namespace" || starts(h, "extern \"\"") || h == "extern \"C\"") {
            string n = has(h, "namespace") ? trim(h.substr(h.find("namespace") + 9)) : ""; if (size_t a = n.find_last_of(" ]"); a != n.npos) n = n.substr(a + 1);
            stack.push_back({true, -1, has(h, "extern") ? "" : n.empty() ? "-" : n}); reset(); i++; return;
        }
        bool type = starts(h, "class") || starts(h, "struct") || starts(h, "union") || starts(h, "enum") || starts(h, "typedef struct") || starts(h, "typedef enum") || h == "struct" || h == "union" || h == "enum";
        size_t p = open_paren(h);
        if (type && (p == h.npos || !h.ends_with(")"))) {
            int it = push(Item::Type, type_name(h)); reset();
            if (has(h.substr(0, 14), "enum")) { balanced(); items[it].end = lines; named_after(it); } else { stack.push_back({true, it, ""}); i++; }
            return;
        }
        size_t eq = h.find('='); bool value = h.empty() || std::count(h.begin(), h.end(), '(') > std::count(h.begin(), h.end(), ')') || p == h.npos || (eq != h.npos && eq < p && !has(h, "operator"));
        if (value) { balanced(); add('{'); add('}'); return; }
        // Foo() : a{1}, b(2) { ... }   the first brace belongs to a
        size_t close = h.rfind(')'), colon = h.npos; int d = 0;
        for (size_t q = p; q < h.size(); q++) { if (h[q] == '(') d++; else if (h[q] == ')') d--; else if (!d && h[q] == ':' && h[q - 1] != ':' && q + 1 < h.size() && h[q + 1] != ':') { colon = q; break; } }
        if (colon != h.npos && (word(h.back()) || h.back() == '>') && (close < colon || h.size() > close + 1)) { balanced(); add('{'); add('}'); return; }
        string name = name_before(h, p);
        if (size_t n = name.size(); n > 3 && h.compare(0, n, name) == 0 && std::none_of(name.begin(), name.end(), [](unsigned char c) { return islower(c); }) && !has(name, "TEST") && !has(name, "BENCHMARK") && name != "SCENARIO") { size_t a = p + 1, e = a; while (e < h.size() && word(h[e])) e++; if (e > a && !isdigit((unsigned char)h[a]) && e < h.size() && (h[e] == ',' || h[e] == ')')) name = h.substr(a, e - a); }      // MATCHER(IsOK, "") { }
        int it = push(Item::Function, name); reset(); balanced(); items[it].end = lines;
    }
    void directive() {
        int at = lines; string d = directive_text();
        if (d.starts_with("if")) { saved.push_back(stack); int none = 0; if (d == "if 0") skip_branch(none); }
        else if (d.starts_with("el") && !saved.empty()) { stack = saved.back(); reset(); }
        else if (d.starts_with("endif") && !saved.empty()) saved.pop_back();
        else if (d.starts_with("define")) { string r = trim(d.substr(6)); size_t e = 0; while (e < r.size() && word(r[e])) e++; items.push_back({at, lines, 0, Item::Other, r.substr(0, e), "#define " + clip(trim(split(r, '\n')[0]), 100), -1, "", false}); }
    }
    // A line such as REGISTER(Shop) without a semicolon belongs to nothing that follows it.
    bool macro_call() const {
        string h = trim(head); if (h.empty() || h.back() != ')') return false;
        size_t p = 0; while (p < h.size() && word(h[p]) && !islower((unsigned char)h[p])) p++;
        if (p < 2 || p == h.size() || h[p] != '(') return false;
        int d = 0; for (size_t q = p; q < h.size(); q++) { if (h[q] == '(') d++; else if (h[q] == ')' && --d == 0 && q + 1 < h.size()) return false; }
        size_t n = i; while (n < s.size() && isspace((unsigned char)s[n])) n++;
        size_t e = n; while (e < s.size() && word(s[e]) && !islower((unsigned char)s[e])) e++;
        size_t b = e; while (b < s.size() && isspace((unsigned char)s[b])) b++;
        return d == 0 && n < s.size() && word(s[n]) && !(e > n && b < s.size() && s[b] == '{');     // TEST(a, b) SOME_ATTRIBUTE {
    }
    void scan() {
        bool fresh = true;      // nothing but spaces on this line so far
        while (i < s.size()) {
            char c = s[i];
            if (c == '#' && fresh) { directive(); continue; }
            if (c == '\n' && macro_call()) reset();
            if (c == '\n') fresh = true; else if (!isspace((unsigned char)c)) fresh = false;
            if (skip(true)) continue;
            if (c == '{') { open_brace(); continue; }
            if (c == '}') { if (!stack.empty()) { int it = stack.back().item; stack.pop_back(); i++; if (it >= 0) { items[it].end = lines; named_after(it); } } else i++; reset(); continue; }
            if (c == ';') {
                string h = bare(trim(head)); size_t p = open_paren(h), eq = h.find('='); if (p != h.npos) if (size_t m = marked(h, p); m != h.npos) { h.resize(m); head = h; p = eq = h.npos; }
                if (starts(h, "using") && eq != h.npos) push(Item::Other, trim(h.substr(6, eq - 6)));
                else if (starts(h, "typedef")) push(Item::Other, typedef_name(h));
                else if (p != h.npos && p && !starts(h, "friend") && !starts(h, "static_assert") && (eq == h.npos || eq > p || has(h, "operator")) && !name_before(h, p).empty() && (!stack.empty() || has(h.substr(0, p), " "))) push(Item::Declaration, name_before(h, p));
                else if (p == h.npos || (eq != h.npos && eq < p)) { string v = trim(h.substr(0, std::min(eq, h.find('{')))); size_t q = v.size(); while (q && word(v[q - 1])) q--; if (q && q < v.size() && !starts(h, "class") && !starts(h, "struct") && !starts(h, "using") && !starts(h, "friend")) push(Item::Other, v.substr(q)); }
                reset(); i++; continue;
            }
            if (c == ':' && (head == "public" || head == "private" || head == "protected" || head.ends_with(" slots") || head == "signals")) { reset(); i++; continue; }
            add(c); line(); i++;
        }
    }

    // ------------------------------------------------------------ C#
    static vector<string> words(const string& h) { vector<string> v; for (size_t a = 0; a < h.size();) { if (!word(h[a])) { a++; continue; } size_t b = a; while (a < h.size() && word(h[a])) a++; v.push_back(h.substr(b, a - b)); } return v; }
    // Where c stands outside of all brackets, or npos.
    static size_t outside(const string& h, string_view what, size_t from = 0) {
        int d = 0, angles = 0;
        for (size_t p = from; p < h.size(); p++) {
            char c = h[p]; if (c == '"') { p = h.find('"', p + 1); if (p == h.npos) return p; continue; }
            if (what == "," && c == '<' && p && word(h[p - 1])) angles++; else if (c == '>' && angles && h[p - 1] != '=') angles--;       // Func<int, int> f
            if (d == 0 && !angles && h.compare(p, what.size(), what) == 0 && (what != "=" || ((p + 1 == h.size() || (h[p + 1] != '=' && h[p + 1] != '>')) && (!p || !strchr("=!<>+-*/%&|^?", h[p - 1]))))) return p;
            if (c == '(' || c == '[' || c == '{') d++; else if (c == ')' || c == ']' || c == '}') d--;
        }
        return h.npos;
    }
    static size_t sharp_params(const string& h) {       // the bracket that opens the parameters: a name, perhaps <T>, stands before it
        int d = 0;
        for (size_t p = 0; p < h.size(); p++) {
            if (h[p] == '(' && !d) { size_t q = p; while (q && h[q - 1] == ' ') q--; if (q && (word(h[q - 1]) || h[q - 1] == '>' || has(h.substr(0, q), "operator"))) { string w; size_t e = q; while (q && word(h[q - 1])) q--; w = h.substr(q, e - q); if (w != "this" && w != "ref" && w != "readonly" && w != "new" && w != "public" && w != "private" && w != "static" && w != "protected" && w != "internal" && w != "async") return p; } }
            if (h[p] == '(' || h[p] == '[') d++; else if (h[p] == ')' || h[p] == ']') d--;
        }
        return h.npos;
    }
    static string sharp_name(const string& h, size_t p) {       // the name before h[p], without <T>
        while (p && h[p - 1] == ' ') p--;
        if (p && h[p - 1] == '>') { int d = 0; while (p) { p--; if (h[p] == '>') d++; else if (h[p] == '<' && --d == 0) break; } while (p && h[p - 1] == ' ') p--; }
        size_t e = p; while (p && word(h[p - 1])) p--;
        string n = h.substr(p, e - p); return p && h[p - 1] == '~' ? "~" + n : n;
    }
    static int sharp_type(const vector<string>& w) {        // the position of the word after class, struct and so on, or 0
        static const std::set<string> mod = {"public", "private", "protected", "internal", "static", "sealed", "abstract", "partial", "unsafe", "readonly", "ref", "new", "file"};
        size_t k = 0; while (k < w.size() && mod.count(w[k])) k++;
        if (k + 1 >= w.size()) return 0;
        if (w[k] == "class" || w[k] == "struct" || w[k] == "interface" || w[k] == "enum") return (int)k + 1;
        if (w[k] == "record") return (int)k + (w[k + 1] == "struct" || w[k + 1] == "class" ? 2 : 1) < (int)w.size() ? (int)k + (w[k + 1] == "struct" || w[k + 1] == "class" ? 2 : 1) : 0;
        return 0;
    }
    bool in_type() const { return !stack.empty() && stack.back().item >= 0; }
    bool is_test_ = false; int top_first = 0, top_last = 0;
    void sharp_reset() { head.clear(); is_test_ = false; }
    void attribute() {      // [Fact] and [InlineData(1)], which belong to what follows
        if (head.empty()) head_line = lines;
        static const std::set<string> marks = {"Fact", "Theory", "Test", "TestCase", "TestCaseSource", "TestMethod", "DataTestMethod", "Property", "SkippableFact", "SkippableTheory", "StaFact", "WpfFact", "UIFact"};
        int d = 0; string t; int first = lines;
        while (i < s.size()) { if (skip(false)) continue; char c = s[i]; line(); i++; t += c; if (c == '[') d++; else if (c == ']' && --d == 0) break; }
        for (auto& w : words(t)) if (marks.count(w) || marks.count(w.size() > 9 && w.ends_with("Attribute") ? w.substr(0, w.size() - 9) : "")) { is_test_ = true; break; }
        if (attr_line == 0) attr_line = first;
    }
    int attr_line = 0;
    int sharp_push(Item::Kind k, const string& name) { int it = push(k, name); if (attr_line) items[it].line = attr_line; items[it].test = is_test_ && k == Item::Function; attr_line = 0; return it; }
    void to_semicolon() {       // an expression up to and including its ;
        for (int d = 0; i < s.size();) { if (skip(false)) continue; char c = s[i]; line(); i++; if (c == '(' || c == '[' || c == '{') d++; else if (c == ')' || c == ']' || c == '}') d--; else if (c == ';' && d <= 0) return; }
    }
    void top() { if (!top_first) top_first = head.empty() ? lines : head_line; top_last = lines; }      // statements outside of any class
    void sharp_end() {      // at a ;
        string h = trim(head); auto w = words(h); if (w.empty()) { sharp_reset(); attr_line = 0; return; }
        if (w[0] == "namespace") { stack.clear(); stack.push_back({true, -1, trim(h.substr(9))}); sharp_reset(); attr_line = 0; return; }
        if (w[0] == "using" && !in_type()) { if (size_t e = outside(h, "="); e != h.npos && w.size() > 2) push(Item::Other, trim(h.substr(5, e - 5))); else if (e == h.npos && has(h, "(")) top(); sharp_reset(); attr_line = 0; return; }
        if (w[0] == "extern" || w[0] == "global") { sharp_reset(); attr_line = 0; return; }
        if (int t = sharp_type(w)) { sharp_push(Item::Type, w[t]); sharp_reset(); return; }
        size_t p = sharp_params(h), eq = outside(h, "=");
        bool called = std::find(w.begin(), w.end(), "delegate") != w.end();
        if (!in_type() && !called) { top(); sharp_reset(); attr_line = 0; return; }
        if (p != h.npos && (eq == h.npos || eq > p) && h.find(')') != h.npos) sharp_push(Item::Declaration, sharp_name(h, p));
        else if (h[0] != '=') {      // fields: int a = 1, b
            size_t b = 0; string all = head; bool first = true;
            for (;;) { size_t e = outside(h, ",", b); string one = trim(h.substr(b, e == h.npos ? e : e - b)); size_t q = outside(one, "="); string n = sharp_name(one, q == one.npos ? one.size() : q); if (!n.empty()) { int it = sharp_push(Item::Other, n); if (!first) items[it].text = all + " /" + n; } first = false; if (e == h.npos) break; b = e + 1; }
        }
        sharp_reset(); attr_line = 0;
    }
    void sharp_open() {     // at a {
        string h = trim(head); auto w = words(h);
        if (!w.empty() && w[0] == "namespace") { stack.push_back({true, -1, trim(h.substr(9))}); sharp_reset(); attr_line = 0; i++; return; }
        size_t eq = outside(h, "=");
        if (int t = sharp_type(w); t && eq == h.npos) {
            bool list = std::find(w.begin(), w.begin() + t, "enum") != w.begin() + t; int it = sharp_push(Item::Type, w[t]); sharp_reset();
            if (list) { balanced(); items[it].end = lines; } else { stack.push_back({true, it, ""}); i++; }
            return;
        }
        size_t p = sharp_params(h);
        static const std::set<string> flow = {"if", "for", "foreach", "while", "switch", "try", "catch", "finally", "else", "do", "using", "lock", "return", "await", "var", "fixed", "checked", "unchecked", "unsafe", "throw", "yield"};
        if (w.empty() || (!in_type() && (p == h.npos || flow.count(w[0]) || (eq != h.npos && eq < p)))) { top(); balanced(); top_last = lines; sharp_reset(); attr_line = 0; return; }
        if (eq != h.npos && !(has(h, "operator") && p != h.npos)) { balanced(); add('{'); add('}'); return; }      // int[] a = { 1, 2 }
        if (p != h.npos && (p < outside(h, " where ") || outside(h, " where ") == h.npos)) { int it = sharp_push(Item::Function, has(h.substr(0, p), "operator") ? trim(h.substr(h.find("operator"), p - h.find("operator"))) : sharp_name(h, p)); sharp_reset(); balanced(); items[it].end = lines; return; }
        // A property, an indexer or an event: with code of its own it counts as a function
        string n = h.ends_with("]") && h.rfind("this") != h.npos ? "this[]" : sharp_name(h, h.size()); int it = sharp_push(Item::Declaration, n); size_t a = i; sharp_reset(); balanced(); items[it].end = lines;
        bool code = false; int d = 0; for (size_t q = a; q < i; q++) { size_t t = s[q] == '"' || s[q] == '\'' || s[q] == '$' || s[q] == '@' ? sharp_text(s, q, [](size_t, size_t) {}) : q; if (t != q) { q = t - 1; continue; } if (s[q] == '{') d++; else if (s[q] == '}') d--; if (d > 1 || (s[q] == '=' && q + 1 < i && s[q + 1] == '>')) { code = true; break; } }
        if (code) items[it].kind = Item::Function; else items[it].text += " " + clip(trim(squash(s.substr(a, i - a))), 60);
    }
    static string squash(string_view t) { string o; for (char c : t) if (!isspace((unsigned char)c)) o += c; else if (!o.empty() && o.back() != ' ') o += ' '; return o; }
    void scan_sharp() {
        bool fresh = true; int parens = 0;
        while (i < s.size()) {
            char c = s[i];
            if (c == '#' && fresh) { string d = directive_text(); if (d.starts_with("if")) { saved.push_back(stack); int none = 0; if (d == "if false") skip_branch(none); } else if (d.starts_with("el") && !saved.empty()) { stack = saved.back(); reset(); } else if (d.starts_with("endif") && !saved.empty()) saved.pop_back(); continue; }
            if (c == '\n') fresh = true; else if (!isspace((unsigned char)c)) fresh = false;
            if (c == '/' && i + 1 < s.size() && (s[i + 1] == '/' || s[i + 1] == '*')) { skip(false); continue; }
            if (c == '[' && trim(head).empty()) { attribute(); continue; }
            if (skip(true)) continue;
            if (c == '(' || c == '[') parens++; else if (c == ')' || c == ']') parens = std::max(0, parens - 1);
            if (c == '{') { if (parens) { balanced(); add('{'); add('}'); } else sharp_open(); continue; }
            if (c == '}') { if (!stack.empty()) { if (stack.back().item >= 0) items[stack.back().item].end = lines; stack.pop_back(); } sharp_reset(); attr_line = 0; parens = 0; i++; continue; }
            if (c == ';' && !parens) { sharp_end(); i++; continue; }
            if (c == '=' && i + 1 < s.size() && s[i + 1] == '>' && !parens && in_type()) {       // int Total => a + b;
                string h = trim(head); size_t eq = outside(h, "="), p = sharp_params(h);
                if (eq == h.npos || (has(h, "operator") && p != h.npos)) {
                    string n = has(h, "operator") && p != h.npos ? trim(h.substr(h.find("operator"), p - h.find("operator"))) : p != h.npos ? sharp_name(h, p) : h.ends_with("]") && has(h, "this") ? "this[]" : sharp_name(h, h.size());
                    int it = sharp_push(Item::Function, n); sharp_reset(); i += 2; to_semicolon(); items[it].end = lines; continue;
                }
            }
            add(c); line(); i++;
        }
        if (top_first) { Item x; x.line = top_first; x.end = top_last; x.depth = 0; x.kind = Item::Function; x.name = "Main"; x.text = "top-level statements"; items.insert(items.begin(), x); for (auto& it : items) if (it.parent >= 0) it.parent++; }
    }
};
