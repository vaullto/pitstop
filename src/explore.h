// The project's own code as an agent needs it: one function with everything around it, one name changed
// everywhere, and what is different since the tests last passed.
#pragma once
#include "tree.h"
#include <atomic>
#include <functional>
#include <mutex>

inline bool name_char(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }

// The same text with comments, strings and #include lines blanked, so that only names of code remain. Of a string
// its first quote stays, to show that something was there.
inline string code_only(const string& s, bool sharp = false) {
    string o = s; size_t i = 0, n = s.size(); auto blank = [&](size_t a, size_t b) { for (; a < b && a < n; a++) if (o[a] != '\n') o[a] = ' '; };
    while (i < n) {
        char c = s[i], d = i + 1 < n ? s[i + 1] : 0; size_t b = i;
        if (sharp && (c == '"' || c == '\'' || ((c == '$' || c == '@') && (d == '"' || d == '$' || d == '@')))) {
            vector<std::pair<size_t, size_t>> code; size_t e = sharp_text(s, i, [&](size_t x, size_t y) { code.push_back({x, y}); });
            if (e != i) { std::sort(code.begin(), code.end()); size_t at = i; for (auto& [x, y] : code) { if (x < at) continue; blank(at, x); if (string in = code_only(s.substr(x, y - x), true); true) o.replace(x, y - x, in); at = y; } blank(at, e); o[i] = c == '\'' ? '\'' : '"'; i = e; continue; }
        }
        if (sharp && c == '#' && (!i || s.find_last_not_of(" \t", i - 1) == s.npos || s[s.find_last_not_of(" \t", i - 1)] == '\n')) { while (i < n && s[i] != '\n') i++; blank(b, i); continue; }
        if (c == '/' && d == '/') { while (i < n && (s[i] != '\n' || s[i - 1] == '\\')) i++; blank(b, i); }
        else if (c == '/' && d == '*') { i = s.find("*/", i + 2); i = i == s.npos ? n : i + 2; blank(b, i); }
        else if (c == '"' && i && s[i - 1] == 'R' && s.find('(', i) != s.npos && s.find('(', i) - i < 18) { size_t p = s.find('(', i); string close = ")" + s.substr(i + 1, p - i - 1) + "\""; i = s.find(close, p); i = i == s.npos ? n : i + close.size(); blank(b + 1, i); }
        else if (c == '"' || (c == '\'' && !(i && isalnum((unsigned char)s[i - 1]) && isalnum((unsigned char)d)))) { for (i++; i < n && s[i] != c && s[i] != '\n'; i++) if (s[i] == '\\') i++; i++; blank(b + 1, i); }
        else if (c == '#' && s.compare(s.find_first_not_of(" \t", i + 1) == s.npos ? n : s.find_first_not_of(" \t", i + 1), 7, "include") == 0) { while (i < n && s[i] != '\n') i++; blank(b, i); }
        else i++;
    }
    return o;
}
// A window described in XAML. Names of code are its tags and attributes, handlers such as Click="Save", and what stands
// in braces. Words that the person reads, such as Text="Save", are not.
inline bool is_markup(const fs::path& p) { string e = lower(p.extension().string()); return e == ".xaml" || e == ".axaml"; }
inline string markup_code(const string& s) {
    static const std::set<string> words = {"Text", "Content", "Header", "ToolTip", "ToolTip.Tip", "Title", "Watermark", "PlaceholderText", "Description", "Caption", "Label", "StringFormat", "AutomationProperties.Name", "AutomationProperties.HelpText", "Subtitle", "Message", "Source", "Icon", "FontFamily"};
    string o(s.size(), ' '); size_t i = 0, n = s.size(); for (size_t k = 0; k < n; k++) if (s[k] == '\n') o[k] = '\n';
    while (i < n) {
        if (s[i] != '<') { i++; continue; } if (s.compare(i, 4, "<!--") == 0) { size_t e = s.find("-->", i); i = e == s.npos ? n : e + 3; continue; }
        string attr; for (i++; i < n && s[i] != '>';) {
            if (s[i] == '"' || s[i] == '\'') {
                char q = s[i]; size_t a = i + 1, e = s.find(q, a); if (e == s.npos) e = n; o[i] = '"'; string local = attr.substr(attr.find(':') == attr.npos ? 0 : attr.find(':') + 1); bool code = s[a] == '{' ? s.compare(a, 2, "{}") != 0 : !words.count(local) && !attr.starts_with("xmlns");
                if (code) { for (size_t k = a; k < e; k++) o[k] = s[k]; for (const char* w : {"StringFormat=", "FallbackValue=", "TargetNullValue="}) if (size_t p = s.find(w, a); p < e) for (size_t k = p; k < e && s[k] != ',' && s[k] != '}'; k++) o[k] = ' '; } i = e + 1; attr.clear(); continue;
            }
            if (name_char(s[i]) || s[i] == ':' || s[i] == '.') { size_t a = i; while (i < n && (name_char(s[i]) || s[i] == ':' || s[i] == '.')) o[i] = s[i], i++; attr = s.substr(a, i - a); continue; } o[i] = s[i]; i++;
        }
    }
    return o;
}
template <class F> void each_name(const string& code, const string& name, F f) {
    for (size_t i = code.find(name); i != code.npos; i = code.find(name, i + name.size())) if (!(i && name_char(code[i - 1])) && !(i + name.size() < code.size() && name_char(code[i + name.size()]))) f(i);
}

struct Source {
    fs::path path; string rel, text, code; vector<Item> items; vector<size_t> starts;
    int line_of(size_t at) const { return int(std::upper_bound(starts.begin(), starts.end(), at) - starts.begin()); }
    string line(int n) const { if (n < 1 || n > (int)starts.size()) return ""; size_t b = starts[n - 1], e = n < (int)starts.size() ? starts[n] - 1 : text.size(); string l = text.substr(b, e - b); if (!l.empty() && l.back() == '\r') l.pop_back(); return l; }
    void split_lines() { starts = {0}; for (size_t i = 0; i < text.size(); i++) if (text[i] == '\n') starts.push_back(i + 1); }
    const Item* around(int l, bool type = false) const { const Item* r = nullptr; for (auto& i : items) if (i.line <= l && i.end >= l && (i.kind == Item::Function || (type && i.kind == Item::Type))) if (!r || i.line >= r->line) r = &i; return r; }
    bool sharp() const { return lang() == Lang::Sharp; }
    Lang lang() const { return lang_of(path.empty() ? fs::path(rel) : path); }
    const char* dot() const { return lang() == Lang::Cpp ? "::" : "."; }
    std::shared_ptr<Tree> tree;     // of a script
    void load() { text = read_file(path); read(); }
    void read() { if (is_markup(rel)) { code = markup_code(text); split_lines(); return; } size_t bom = text.starts_with("\xef\xbb\xbf") ? 3 : 0; split_lines(); if (is_script(lang())) { read_script(); return; } code = code_only(text, sharp()); code.replace(0, bom, bom, ' '); items = Outline(string_view(text).substr(bom), sharp()).items; }
    void read_script() {
        tree = std::make_shared<Tree>(); tree->text = std::make_shared<const string>(text); tree->lang = lang(); items.clear(); code = text; if (text.starts_with("\xef\xbb\xbf")) code.replace(0, 3, 3, ' ');
        if (tree->lang == Lang::Python) PythonReader r(*tree); else if (tree->lang == Lang::Luau) LuauReader r(*tree); else ScriptReader r(*tree, lower(fs::path(rel).extension().string()));
        for (auto [a, b] : tree->blank) for (size_t k = a; k < b && k < code.size(); k++) if (code[k] != '\n') code[k] = ' ';
        string f = lower(rel.substr(rel.rfind('/') == rel.npos ? 0 : rel.rfind('/') + 1)), where = "/" + lower(rel); bool folder = false; if (tree->lang != Lang::Python) for (const char* d : {"/test/", "/tests/", "/spec/", "/specs/", "/e2e/", "/cypress/"}) folder = folder || has(where, d); TreeItems(*tree, items, folder || f.starts_with("test") || has(f, "_test.") || has(f, ".test.") || has(f, ".spec.") || has(f, "_spec.") || f == "conftest.py" || has("/" + lower(rel), "/__tests__/"));
    }
    string owner(const Item& i) const {     // the class it belongs to
        if (size_t c = i.name.rfind("::"); c != i.name.npos) return last(i.name.substr(0, c));
        return i.parent >= 0 && i.parent < (int)items.size() ? last(items[i.parent].name) : "";
    }
    // Cart::total, and in C# Cart.Total
    string full(const Item& i) const { string n = last(i.name), o = owner(i); return o.empty() ? n : o + dot() + n; }
    static string last(const string& n) { size_t c = n.rfind("::"); return c == n.npos ? n : n.substr(c + 2); }
};

// A message as it stands in the code, in its fixed parts: "Could not save %s: {0}" -> "could not save", ":". The values are
// filled in when the program runs, so what the person sees on the screen is not in the code as it is.
struct Phrase { size_t at; vector<string> parts; };
inline size_t letters(const string& s) { return (size_t)std::count_if(s.begin(), s.end(), [](unsigned char c) { return isalnum(c) || c >= 0xc0; }); }
inline vector<Phrase> phrases(const Source& f) {
    vector<Phrase> v; const string& s = f.text; if (is_markup(f.rel)) return v; bool script = is_script(f.lang()); const char* marks = !script ? "\"" : f.lang() == Lang::Python ? "\"'" : "\"'`";
    for (size_t i = f.code.find_first_of(marks); i != f.code.npos; i = f.code.find_first_of(marks, i + 1)) {
        size_t a = i, e = s.size(), next = i; bool raw = false;
        if (script) { bool three = f.lang() == Lang::Python && f.code.compare(i, 3, string(3, s[i])) == 0; size_t w = three ? 3 : 1; a = e = i + w; raw = f.lang() == Lang::Python && i && (s[i - 1] == 'r' || s[i - 1] == 'R');
            for (; e < s.size(); e++) { if (s[e] == '\\') { e++; continue; } if (s[e] == s[i] && (!three || s.compare(e, 3, string(3, s[i])) == 0)) break; if (s[e] == '\n' && !three && s[i] != '`') break; if (s[i] == '`' && s[e] == '{') for (int n = 0; e < s.size(); e++) { n += (s[e] == '{') - (s[e] == '}'); if (!n) break; } } next = e + w - 1; }
        else if (f.sharp()) { e = sharp_text(s, i, [](size_t, size_t) {}); if (e <= i) continue; for (; a < e && s[a] != '"'; a++) raw = raw || s[a] == '@'; while (a < e && s[a] == '"') a++; while (e > a && s[e - 1] == '"') e--; }
        else if (size_t p = s.find('(', i); i && s[i - 1] == 'R' && p != s.npos && p - i < 18) { raw = true; e = std::min(e, s.find(")" + s.substr(i + 1, p - i - 1) + "\"", p)); a = p + 1; }
        else for (a = i + 1, e = a; e < s.size() && s[e] != '"' && s[e] != '\n'; e++) if (s[e] == '\\') e++;
        e = std::min(e, s.size()); Phrase p{i, {}}; string t; auto cut = [&] { t = trim(t); if (!t.empty()) p.parts.push_back(lower(t)); t.clear(); };
        for (size_t k = a; k < e; k++) {
            char c = s[k], d = k + 1 < e ? s[k + 1] : 0;
            if (c == '\\' && !raw) { k++; if (d == '"' || d == '\\' || d == '\'') t += d; else cut(); }
            else if ((c == '{' || c == '}' || c == '%') && d == c) { t += c; k++; }
            else if (c == '$' && d == '{' && s[i] == '`') {}
            else if (c == '{') { size_t z = k; for (int n = 0; z < e; z++) if (s[z] == '{') n++; else if (s[z] == '}' && !--n) break; if (z < e) { cut(); k = z; } else t += c; }
            else if (c == '%') { size_t z = k + 1; while (z < e && (isdigit((unsigned char)s[z]) || (s[z] && strchr("-+#.*$lhzjtLqI", s[z])))) z++; if (z < e && isalpha((unsigned char)s[z])) { cut(); k = z; } else if (z > k + 1) { cut(); k = z - 1; } else t += c; }
            else if (isspace((unsigned char)c)) { if (!t.empty() && t.back() != ' ') t += ' '; } else t += c;
        }
        cut(); if (!p.parts.empty()) v.push_back(std::move(p)); i = next;
    }
    return v;
}
// The lines whose messages make up most of this text, the best first. All of them stand in it about equally well.
inline vector<std::pair<const Source*, int>> said(const vector<Source>& all, const string& want) {
    string low; for (char c : lower(want)) if (!isspace((unsigned char)c)) low += c; else if (!low.empty() && low.back() != ' ') low += ' '; vector<std::pair<size_t, std::pair<const Source*, int>>> v; size_t best = 0;
    for (auto& f : all) {
        std::map<int, std::pair<size_t, std::set<size_t>>> lines;      // of each line: how much of the text it explains, and where
        for (auto& p : phrases(f)) { size_t at = 0, n = 0, first = low.npos; bool whole = true; for (auto& x : p.parts) { size_t q = low.find(x, at); auto word = [](unsigned char c) { return isalpha(c) || c >= 128; }; while (q != low.npos && ((q && word(low[q - 1]) && word(x[0])) || (q + x.size() < low.size() && word(low[q + x.size()]) && word(x.back())))) q = low.find(x, q + 1); if (q == low.npos) { whole = false; break; } first = std::min(first, q); at = q + x.size(); n += letters(x); } if (n < 3) continue; auto& l = lines[f.line_of(p.at)]; if (l.second.insert(first).second) l.first += whole ? n * 2 : n; }
        for (auto& [l, n] : lines) if (n.first >= 16) { v.push_back({n.first, {&f, l}}); best = std::max(best, n.first); }
    }
    std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first > b.first; }); vector<std::pair<const Source*, int>> out; for (auto& [n, x] : v) if (n * 4 >= best * 3) out.push_back(x); return out;
}

struct Hunk { int line; vector<string> old, now; };     // line: in the new text
inline vector<Hunk> differences(const vector<string>& a, const vector<string>& b) {
    size_t p = 0, x = a.size(), y = b.size(); while (p < x && p < y && a[p] == b[p]) p++; while (x > p && y > p && a[x - 1] == b[y - 1]) x--, y--;
    vector<Hunk> out; size_t n = x - p, m = y - p; if (!n && !m) return out;
    if (n * m > 4000000) return {{int(p) + 1, {a.begin() + (long)p, a.begin() + (long)x}, {b.begin() + (long)p, b.begin() + (long)y}}};
    vector<vector<int>> t(n + 1, vector<int>(m + 1)); for (size_t i = n; i--;) for (size_t j = m; j--;) t[i][j] = a[p + i] == b[p + j] ? t[i + 1][j + 1] + 1 : std::max(t[i + 1][j], t[i][j + 1]);
    for (size_t i = 0, j = 0; i < n || j < m;) {
        if (i < n && j < m && a[p + i] == b[p + j]) { i++, j++; continue; }
        Hunk h{int(p + j) + 1, {}, {}};
        while ((i < n || j < m) && !(i < n && j < m && a[p + i] == b[p + j])) { if (j >= m || (i < n && t[i + 1][j] >= t[i][j + 1])) h.old.push_back(a[p + i++]); else h.now.push_back(b[p + j++]); }
        out.push_back(h);
    }
    return out;
}
