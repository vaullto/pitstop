// Where things are defined, read from the text alone: no compiler, no index, nothing to keep up to date.
#pragma once
#include "util.h"

struct Item { int line, end, depth; enum Kind { Type, Function, Declaration, Other } kind; string name, text; };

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
    explicit Outline(string_view src) : s(src) { scan(); }

private:
    string_view s; size_t i = 0; string head; int head_line = 0;
    struct Frame { bool scope; int item; }; vector<Frame> stack; vector<vector<Frame>> saved;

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
        size_t e = p; while (p && (word(h[p - 1]) || h[p - 1] == ':' || h[p - 1] == '~')) p--;
        return h.substr(p, e - p);
    }
    static string type_name(const string& h) {
        size_t e = h.size(); for (size_t p = 1; p < h.size(); p++) if (h[p] == ':' && h[p - 1] != ':' && (p + 1 == h.size() || h[p + 1] != ':')) { e = p; break; }
        string t = trim(h.substr(0, e)); if (t.ends_with(" final")) t = trim(t.substr(0, t.size() - 6));
        if (size_t a = t.find('<'); a != t.npos) t = trim(t.substr(0, a));
        size_t p = t.size(); while (p && (word(t[p - 1]) || t[p - 1] == ':')) p--;
        return t.substr(p);
    }
    int depth() const { int d = 0; for (auto& f : stack) d += f.item >= 0; return d; }
    bool in_scope() const { return stack.empty() || stack.back().scope; }
    int push(Item::Kind k, string name) { items.push_back({head_line, lines, depth(), k, std::move(name), trim(head)}); return (int)items.size() - 1; }

    void open_brace() {
        string h = bare(trim(head));
        if (starts(h, "namespace") || starts(h, "inline namespace") || h == "namespace" || starts(h, "extern \"\"") || h == "extern \"C\"") { stack.push_back({true, -1}); reset(); i++; return; }
        bool type = starts(h, "class") || starts(h, "struct") || starts(h, "union") || starts(h, "enum") || starts(h, "typedef struct") || starts(h, "typedef enum") || h == "struct" || h == "union" || h == "enum";
        size_t p = open_paren(h);
        if (type && (p == h.npos || !h.ends_with(")"))) {
            int it = push(Item::Type, type_name(h)); reset();
            if (has(h.substr(0, 14), "enum")) { balanced(); items[it].end = lines; } else { stack.push_back({true, it}); i++; }
            return;
        }
        size_t eq = h.find('='); bool value = h.empty() || std::count(h.begin(), h.end(), '(') > std::count(h.begin(), h.end(), ')') || p == h.npos || (eq != h.npos && eq < p && !has(h, "operator"));
        if (value) { balanced(); add('{'); add('}'); return; }
        // Foo() : a{1}, b(2) { ... }   the first brace belongs to a
        size_t close = h.rfind(')'), colon = h.npos; int d = 0;
        for (size_t q = p; q < h.size(); q++) { if (h[q] == '(') d++; else if (h[q] == ')') d--; else if (!d && h[q] == ':' && h[q - 1] != ':' && q + 1 < h.size() && h[q + 1] != ':') { colon = q; break; } }
        if (colon != h.npos && (word(h.back()) || h.back() == '>') && (close < colon || h.size() > close + 1)) { balanced(); add('{'); add('}'); return; }
        int it = push(Item::Function, name_before(h, p)); reset(); balanced(); items[it].end = lines;
    }
    void directive() {
        int at = lines; string d = directive_text();
        if (d.starts_with("if")) { saved.push_back(stack); int none = 0; if (d == "if 0") skip_branch(none); }
        else if (d.starts_with("el") && !saved.empty()) { stack = saved.back(); reset(); }
        else if (d.starts_with("endif") && !saved.empty()) saved.pop_back();
        else if (d.starts_with("define")) { string r = trim(d.substr(6)); size_t e = 0; while (e < r.size() && word(r[e])) e++; items.push_back({at, lines, 0, Item::Other, r.substr(0, e), "#define " + clip(trim(split(r, '\n')[0]), 100)}); }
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
            if (c == '}') { if (!stack.empty()) { if (stack.back().item >= 0) items[stack.back().item].end = lines; stack.pop_back(); } reset(); i++; continue; }
            if (c == ';') {
                string h = bare(trim(head)); size_t p = open_paren(h), eq = h.find('=');
                if (starts(h, "using") && eq != h.npos) push(Item::Other, trim(h.substr(6, eq - 6)));
                else if (starts(h, "typedef")) push(Item::Other, p == h.npos ? type_name(h) : "");
                else if (p != h.npos && p && !starts(h, "friend") && !starts(h, "static_assert") && (eq == h.npos || eq > p || has(h, "operator")) && !name_before(h, p).empty() && (!stack.empty() || has(h.substr(0, p), " "))) push(Item::Declaration, name_before(h, p));
                else if (p == h.npos || (eq != h.npos && eq < p)) { string v = trim(h.substr(0, std::min(eq, h.find('{')))); size_t q = v.size(); while (q && word(v[q - 1])) q--; if (q && q < v.size() && !starts(h, "class") && !starts(h, "struct") && !starts(h, "using") && !starts(h, "friend")) push(Item::Other, v.substr(q)); }
                reset(); i++; continue;
            }
            if (c == ':' && (head == "public" || head == "private" || head == "protected" || head.ends_with(" slots") || head == "signals")) { reset(); i++; continue; }
            add(c); line(); i++;
        }
    }
};
