// A compiler says that a name is wrong. The project knows which one would be right: the declaration behind a call
// with wrong arguments, the nearest member of the class, the header that was not included.
#pragma once
#include "galaxy.h"
#include "report.h"

inline size_t distance(const string& a, const string& b) {
    vector<size_t> r(b.size() + 1); for (size_t j = 0; j <= b.size(); j++) r[j] = j;
    for (size_t i = 1; i <= a.size(); i++) { size_t d = r[0]; r[0] = i; for (size_t j = 1; j <= b.size(); j++) { size_t t = r[j]; r[j] = std::min({r[j] + 1, r[j - 1] + 1, d + (tolower((unsigned char)a[i - 1]) != tolower((unsigned char)b[j - 1]))}); d = t; } }
    return r[b.size()];
}
// The words of a name: saveToFile, SaveToFile and save_to_file are the same three.
inline std::set<string> words_of(const string& n) {
    std::set<string> v; string w; auto cut = [&] { if (!w.empty()) v.insert(lower(w)); w.clear(); };
    for (size_t i = 0; i < n.size(); i++) { if (!name_char(n[i]) || n[i] == '_') { cut(); continue; } if (isupper((unsigned char)n[i]) && i && (!isupper((unsigned char)n[i - 1]) || (i + 1 < n.size() && islower((unsigned char)n[i + 1])))) cut(); w += n[i]; } cut(); return v;
}
// saveToFile and save_to_file are the same name to somebody who remembers it only roughly.
inline string roughly(const string& n) { string o; for (char c : n) if (c != '_') o += (char)tolower((unsigned char)c); return o; }
// The project's own code first, then its tests, then libraries that were copied in.
inline int order(const string& rel) { return Galaxy::copied_in(rel) * 2 + Galaxy::is_test(rel); }
// What the project calls something like this, for a name that was guessed.
inline string similar(const vector<Source>& all, const string& want) {
    string last = want, outer; if (size_t c = last.find_last_of(".:"); c != last.npos) { outer = last.substr(0, c); last = last.substr(c + 1); while (!outer.empty() && outer.back() == ':') outer.pop_back(); if (size_t o = outer.find_last_of(".:"); o != outer.npos) outer = outer.substr(o + 1); }
    if (last.size() < 3 || !std::all_of(last.begin(), last.end(), name_char)) return ""; auto W = words_of(last); std::map<string, std::pair<size_t, string>> v; auto in = [](auto& a, auto& b) { return std::includes(b.begin(), b.end(), a.begin(), a.end()); };
    for (auto& f : all) for (auto& i : f.items) {
        string n = Source::last(i.name); if (i.kind == Item::Other || n.size() < 3 || !name_char(n[0])) continue; size_t d = distance(last, n), rank;
        if (d <= std::max<size_t>(1, last.size() / 4)) rank = d; else if (auto N = words_of(n); W.size() > 1 && in(W, N)) rank = 10 + N.size(); else if (N.size() > 1 && in(N, W)) rank = 40 - std::min<size_t>(N.size(), 20); else if (W.size() == 1 && last.size() > 3 && in(W, N)) rank = 40 + N.size(); else continue;
        string own = f.owner(i), name = i.kind == Item::Type ? n : f.full(i); if (!outer.empty() && own != outer) rank += 100; rank = rank * 4 + (size_t)order(f.rel); auto& x = v[name]; if (x.second.empty() || rank < x.first) x = {rank, "  " + name + "  (" + f.rel + ":" + std::to_string(i.line) + ")\n"};
    }
    vector<std::pair<size_t, string>> o; for (auto& [n, x] : v) o.push_back(x); std::stable_sort(o.begin(), o.end(), [](auto& a, auto& b) { return a.first < b.first; }); string out; for (size_t i = 0; i < o.size() && i < 6 && o[i].first / 40 <= o[0].first / 40; i++) out += o[i].second; return out;
}
class Help {
    const vector<Source>& all; struct Hit { const Source* f; const Item* i; }; std::unordered_map<string, vector<Hit>> by;
    // What stands between quotes: 'x', or ‘x’ from GCC.
    static vector<string> quoted(const string& t) {
        vector<string> v; for (size_t i = 0; i < t.size();) { bool fancy = t.compare(i, 3, "\xe2\x80\x98") == 0; if (!fancy && t[i] != '\'') { i++; continue; } size_t a = i + (fancy ? 3 : 1), e = fancy ? t.find("\xe2\x80\x99", a) : t.find('\'', a); if (e == t.npos) break; v.push_back(t.substr(a, e - a)); i = e + (fancy ? 3 : 1); } return v;
    }
    // 'class shop::Cart<int>' -> Cart,  'void Cart::add(int)' -> Cart, add
    static vector<string> path(string t) {
        if (size_t p = t.find('('); p != t.npos) t.resize(p); string o; int d = 0; for (char c : t) { if (c == '<') d++; else if (c == '>') d--; else if (!d) o += c; } o = trim(o); while (!o.empty() && strchr("*& ", o.back())) o.pop_back();
        if (size_t s = o.find_last_of(" *&"); s != o.npos) o = o.substr(s + 1); vector<string> v; string cur; for (char c : o) { if (name_char(c) || c == '~') cur += c; else if (!cur.empty()) { v.push_back(cur); cur.clear(); } } if (!cur.empty()) v.push_back(cur); return v;
    }
    static string where(const Hit& h) { return clip(Outline::show(*h.i), 160) + "  (" + h.f->rel + ":" + std::to_string(h.i->line) + ")"; }
    static bool near(const string& a, const string& b) { size_t d = distance(a, b); return d <= std::max<size_t>(1, std::min(a.size(), b.size()) / 3) || (a.size() > 3 && b.size() > 3 && (has(lower(b), lower(a)) || has(lower(a), lower(b)))); }
    vector<Hit> members(const string& cls) const { vector<Hit> v; for (auto& f : all) for (auto& i : f.items) if (i.kind != Item::Type && !i.name.empty() && f.owner(i) == cls && Source::last(i.name) != cls) v.push_back({&f, &i}); return v; }
    // A declaration in a header says more than the code in a .cpp, and one of both is enough.
    static void fewer(vector<Hit>& v) { bool decl = std::any_of(v.begin(), v.end(), [](auto& h) { return h.i->kind == Item::Declaration; }); if (decl) std::erase_if(v, [](auto& h) { string e = lower(fs::path(h.f->rel).extension().string()); return h.i->kind == Item::Function && (e == ".cpp" || e == ".cc" || e == ".cxx" || e == ".c"); }); }
    string calls(const string& cls, const string& name) const {
        auto i = by.find(name); if (i == by.end()) return ""; vector<Hit> v; for (auto& h : i->second) if (h.i->kind != Item::Type && h.i->kind != Item::Other && (cls.empty() || h.f->owner(*h.i) == cls)) v.push_back(h); fewer(v); if (v.empty() || v.size() > 6) return "";
        string o; for (auto& h : v) o += "    here it is " + where(h) + "\n"; return o;
    }
    // The message does not name the function, but it stands on the line.
    string on_line(const Issue& e) const {
        for (auto& f : all) if (f.rel == e.file && e.line > 0) { size_t b = f.starts[std::min((size_t)e.line, f.starts.size()) - 1], z = (size_t)e.line < f.starts.size() ? f.starts[(size_t)e.line] : f.code.size(); string l = f.code.substr(b, z - b), o; int n = 0; for (size_t i = 0; i < l.size();) { if (!name_char(l[i])) { i++; continue; } size_t a = i; while (i < l.size() && name_char(l[i])) i++; string w = l.substr(a, i - a); if (i < l.size() && l[i] == '(' && std::none_of(f.items.begin(), f.items.end(), [&](auto& x) { return x.line <= e.line && x.kind == Item::Function && x.line + 2 > e.line && Source::last(x.name) == w; })) if (string x = calls("", w); !x.empty()) { o = x; n++; } } return n == 1 ? o : ""; }
        return "";
    }
public:
    explicit Help(const vector<Source>& a) : all(a) { for (auto& f : all) for (auto& i : f.items) if (!i.name.empty()) by[Source::last(i.name)].push_back({&f, &i}); }
    string about(const Issue& e, const fs::path& root) const {
        const string& t = e.text; if (has(t, "to function call")) return on_line(e); auto q = quoted(t); auto any = [&](std::initializer_list<const char*> w) { return std::any_of(w.begin(), w.end(), [&](auto* x) { return has(t, x); }); }; if (q.empty()) return "";
        // ---- a member that the class does not have
        if (any({"C2039", "has no member named", "no member named", "CS1061", "CS0117"}) && q.size() > 1) {
            bool first = any({"C2039", "no member named '"}) && !has(t, "has no member named"); auto c = path(q[first ? 1 : 0]), n = path(q[first ? 0 : 1]); if (c.empty() || n.empty()) return ""; auto v = members(c.back()); fewer(v); if (v.empty()) return "";
            const Hit* best = nullptr; size_t d = 99; for (auto& h : v) { string m = Source::last(h.i->name); if (near(n.back(), m)) if (size_t x = distance(n.back(), m); x < d) { d = x; best = &h; } } if (best) return "    " + c.back() + " has " + where(*best) + "\n";
            std::set<string> names; for (auto& h : v) if (Source::last(h.i->name)[0] != '~' && !has(h.i->name, "operator")) names.insert(Source::last(h.i->name)); string o; size_t k = 0; for (auto& m : names) { if (k++ == 12) { o += ", ..."; break; } o += (k > 1 ? ", " : "") + m; } return o.empty() ? "" : "    " + c.back() + " has " + o + "\n";
        }
        // ---- wrong arguments
        if (any({"C2660", "C2661", "C2664", "C2665", "C2672", "no matching function", "no matching member function", "no matching constructor", "too few arguments", "too many arguments", "CS1501", "CS7036", "CS1729", "CS1739", "CS1744"})) {
            for (auto& x : q) { auto p = path(x); if (p.empty()) continue; string name = p.back(), cls = p.size() > 1 ? p[p.size() - 2] : ""; if (any({"CS1729", "no matching constructor"})) cls = name; if (string o = calls(cls, name); !o.empty()) return o; if (string o = calls("", name); !o.empty()) return o; }
            return "";
        }
        if (any({"CS1503", "cannot convert", "could not convert", "no known conversion", "invalid conversion"})) return on_line(e);
        // ---- a name that is not known in this place
        if (any({"C2065", "C3861", "C2061", "C2027", "C2143", "was not declared", "has not been declared", "undeclared identifier", "does not name a type", "unknown type name", "incomplete type", "CS0103", "CS0246", "undeclared (first use"})) {
            auto p = path(q[0]); if (p.empty()) return ""; string name = p.back(); auto i = by.find(name);
            if (i != by.end()) {
                vector<Hit> v; for (auto& h : i->second) if (h.f->rel != e.file) v.push_back(h); fewer(v); if (v.empty() || v.size() > 6) return ""; auto& h = v[0]; string cls = h.f->owner(*h.i); if (cls == name) cls.clear();
                if (!cls.empty() && h.i->kind != Item::Type) return "    it belongs to " + cls + ": " + where(h) + "\n";
                if (h.f->sharp()) return h.i->space.empty() ? "" : "    it is in namespace " + h.i->space + ": " + where(h) + "\n"; string ext = lower(fs::path(h.f->rel).extension().string()); bool head = ext.size() > 1 && ext[1] == 'h'; string here; for (auto& f : all) if (f.rel == e.file) here = f.text;
                if (head && !has(here, fs::path(h.f->rel).filename().string() + "\"") && !has(here, fs::path(h.f->rel).filename().string() + ">")) return "    it is in " + h.f->rel + ":" + std::to_string(h.i->line) + ", which this file does not include" + (h.i->space.empty() || h.i->space == "-" ? "" : ", in namespace " + h.i->space) + "\n"; return "    it is here: " + where(h) + (h.i->space.empty() || h.i->space == "-" ? "" : ", in namespace " + h.i->space) + "\n";
            }
            if (has(t, "did you mean") || name.size() < 4) return ""; const Hit* best = nullptr; size_t d = 99; for (auto& [n, v] : by) if (size_t x = distance(name, n); x < d && x <= name.size() / 4) { d = x; best = &v[0]; } return best ? "    the nearest name is " + where(*best) + "\n" : "";
        }
        (void)root; return "";
    }
};
