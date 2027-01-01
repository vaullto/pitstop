// The project's own code as an agent needs it: one function with everything around it, one name changed
// everywhere, and what is different since the tests last passed.
#pragma once
#include "outline.h"
#include <functional>

inline bool name_char(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }

// The same text with comments, strings and #include lines blanked, so that only names of code remain.
inline string code_only(const string& s) {
    string o = s; size_t i = 0, n = s.size(); auto blank = [&](size_t a, size_t b) { for (; a < b && a < n; a++) if (o[a] != '\n') o[a] = ' '; };
    while (i < n) {
        char c = s[i], d = i + 1 < n ? s[i + 1] : 0; size_t b = i;
        if (c == '/' && d == '/') { while (i < n && (s[i] != '\n' || s[i - 1] == '\\')) i++; blank(b, i); }
        else if (c == '/' && d == '*') { i = s.find("*/", i + 2); i = i == s.npos ? n : i + 2; blank(b, i); }
        else if (c == '"' && i && s[i - 1] == 'R' && s.find('(', i) != s.npos && s.find('(', i) - i < 18) { size_t p = s.find('(', i); string close = ")" + s.substr(i + 1, p - i - 1) + "\""; i = s.find(close, p); i = i == s.npos ? n : i + close.size(); blank(b, i); }
        else if (c == '"' || (c == '\'' && !(i && isalnum((unsigned char)s[i - 1]) && isalnum((unsigned char)d)))) { for (i++; i < n && s[i] != c && s[i] != '\n'; i++) if (s[i] == '\\') i++; i++; blank(b, i); }
        else if (c == '#' && s.compare(s.find_first_not_of(" \t", i + 1) == s.npos ? n : s.find_first_not_of(" \t", i + 1), 7, "include") == 0) { while (i < n && s[i] != '\n') i++; blank(b, i); }
        else i++;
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
    void load() { text = read_file(path); code = code_only(text); split_lines(); items = Outline(text).items; }
    string owner(const Item& i) const {     // the class it belongs to
        if (size_t c = i.name.rfind("::"); c != i.name.npos) return last(i.name.substr(0, c));
        const Item* r = nullptr; for (auto& q : items) if (&q != &i && q.kind == Item::Type && q.line <= i.line && q.end >= i.end && (!r || q.line >= r->line)) r = &q;
        return r ? last(r->name) : "";
    }
    static string last(const string& n) { size_t c = n.rfind("::"); return c == n.npos ? n : n.substr(c + 2); }
};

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
