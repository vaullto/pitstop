// Turns thousands of lines of compiler and test output into the few that explain the failure.
#pragma once
#include "util.h"

struct Issue { string file; int line = 0; string text, from, help; };

struct Reporter {
    fs::path root;
    // C:/my project/src/a.cpp, with either kind of slash, in the middle of a line becomes src/a.cpp
    void shorten(string& l) const {
        size_t p = slashes(l).find(slashes(root.string()) + "/"); if (p == l.npos) return;
        l.erase(p, root.string().size() + 1);
        for (; p < l.size() && !isspace((unsigned char)l[p]); p++) if (l[p] == '\\') l[p] = '/';
    }
    string rel(const string& p) const {
        string a = slashes(p), r = slashes(root.string()) + "/";
        if (kWindows ? lower(a).starts_with(lower(r)) : a.starts_with(r)) return a.substr(r.size());
        return a;
    }
    bool ours(const string& p) const {
        std::error_code ec; string r = rel(p);
        return !r.starts_with(".pitstop/") && !fs::path(r).is_absolute() && !r.starts_with("../") && fs::exists(root / r, ec);
    }
    // "path:12:5" or "path(12,5)", ending where the message starts
    static bool place(string_view s, string& file, int& line) {
        string t = trim(s);
        while (!t.empty() && (t.back() == ':' || t.back() == ' ')) t.pop_back();
        if (!t.empty() && t.back() == ')') {
            size_t p = t.rfind('('); if (p == t.npos || p + 1 >= t.size() || !isdigit((unsigned char)t[p + 1])) return false;
            file = t.substr(0, p); line = atoi(t.c_str() + p + 1); return true;
        }
        for (int k = 0; k < 2; k++) {
            size_t p = t.rfind(':'); if (p == t.npos || p + 1 >= t.size()) break;
            if (!std::all_of(t.begin() + (long)p + 1, t.end(), [](unsigned char c) { return isdigit(c); })) break;
            line = atoi(t.c_str() + p + 1); t.resize(p);
        }
        file = t; return line > 0 && !file.empty();
    }
    vector<Issue> errors(const string& out) const {
        vector<Issue> v; std::set<string> seen; auto L = split(out, '\n'); string from;
        auto add = [&](Issue i) { i.file = rel(i.file); if (seen.insert(i.file + std::to_string(i.line) + i.text).second) v.push_back(std::move(i)); };
        for (size_t n = 0; n < L.size(); n++) {
            const string& l = L[n]; Issue i; string f; int ln = 0;
            // GCC explains a template error before the error, Clang and MSVC after it.
            for (const char* w : {"required from"}) if (size_t p = l.find(w); p != l.npos && place(string_view(l).substr(0, p), f, ln) && ours(f)) from = rel(f) + ":" + std::to_string(ln);
            for (const char* w : {"requested here", "see reference to", "while compiling"}) if (has(l, w) && !v.empty() && v.back().from.empty() && !ours(v.back().file))
                if (size_t p = l.find(": note"); p != l.npos && place(string_view(l).substr(0, p), f, ln) && ours(f)) v.back().from = rel(f) + ":" + std::to_string(ln);
            size_t p = l.find(": error"), q = l.find(": fatal error");
            p = std::min(p, q);
            if (p == l.npos && (p = l.find(" : error")) == l.npos) p = l.find(" : fatal error");
            if (p != l.npos && place(string_view(l).substr(0, p), i.file, i.line)) {
                string m = trim(string_view(l).substr(p + 1)); while (!m.empty() && (m[0] == ':' || m[0] == ' ')) m.erase(0, 1);
                if (m.back() == ']') if (size_t b = m.rfind(" ["); b != m.npos && has(m.substr(b), "proj")) m.resize(b);
                i.text = clip(m, 300); if (!ours(i.file)) i.from = from; from.clear(); add(i); continue;
            }
            if (p != l.npos) {     // no line: "Shop.csproj : error NU1101: ...", "CSC : error CS5001: ..."
                size_t a = l.find("error", p); string m = trim(string_view(l).substr(a)), code = m.substr(6, m.find(':') == m.npos ? 0 : m.find(':') - 6); f = trim(string_view(l).substr(0, p)); while (!f.empty() && f.back() == ':') f = trim(f.substr(0, f.size() - 1));
                if (!code.empty() && code.size() < 14 && isupper((unsigned char)code[0]) && isdigit((unsigned char)code.back())) { if (m.back() == ']') if (size_t b = m.rfind(" ["); b != m.npos && has(m.substr(b), "proj")) { if (!ours(f)) f = m.substr(b + 2, m.size() - b - 3), f = f.substr(0, f.find("::")); m.resize(b); } if (ours(f)) i.file = f; i.text = clip(m, 300); add(i); continue; }
            }
            if (l.starts_with("CMake Error")) {
                size_t a = l.find(" at "), b = l.find(" (", a == l.npos ? 0 : a); string m;
                if (a != l.npos && place(string_view(l).substr(a + 4, b - a - 4), i.file, i.line)) {} else m = l;
                for (size_t k = n + 1, c = 0; k < L.size() && c < 4 && !L[k].starts_with("Call Stack") && !L[k].starts_with("CMake"); k++) if (auto t = trim(L[k]); !t.empty()) { m += (m.empty() ? "" : " ") + t; c++; }
                i.text = "CMake: " + clip(m, 400); if (!i.file.empty() && !ours(i.file) && ours((root / i.file).string())) i.file = rel((root / i.file).string()); add(i); continue;
            }
            for (const char* w : {"undefined reference to", "undefined symbol:", "unresolved external symbol", "multiple definition of", "duplicate symbol:", "cannot find -l", "error LNK", "No rule to make target"})
                if (size_t a = l.find(w); a != l.npos) {
                    i.text = clip("link: " + trim(has(w, "LNK") ? string_view(l) : string_view(l).substr(a)), 300);
                    if (size_t c = l.rfind(w); c > 0 && place(string_view(l).substr(0, c), f, ln) && ours(f)) { i.file = f; i.line = ln; }
                    for (size_t k = n + 1; k < L.size() && k < n + 3; k++) if (size_t r = L[k].find("referenced by "); r != l.npos && r != L[k].npos && i.file.empty()) i.from = trim(string_view(L[k]).substr(r + 14));
                    add(i); break;
                }
        }
        return v;
    }
    string show(const vector<Issue>& v, size_t most = 8) const {
        string s;
        for (size_t k = 0; k < v.size() && k < most; k++) {
            auto& i = v[k]; if (!i.file.empty()) s += i.file + (i.line ? ":" + std::to_string(i.line) : "") + ": ";
            s += i.text + "\n";
            string at = i.from; if (!at.empty()) s += "    reached from " + at + "\n";
            string f = i.file; int ln = i.line;
            if (!at.empty()) if (string g; place(at, g, ln)) f = g;
            if (ln > 0 && ours(f)) { auto L = split(read_file(root / f), '\n'); if ((size_t)ln <= L.size()) if (auto t = trim(L[(size_t)ln - 1]); !t.empty()) s += "    > " + clip(t, 160) + "\n"; }
            s += i.help;
        }
        if (v.size() > most) s += "+ " + std::to_string(v.size() - most) + " more (fix these first)\n";
        return s;
    }
    static string tail(const string& out, size_t n) {
        auto L = split(trim(out), '\n'); string s;
        for (size_t i = L.size() > n ? L.size() - n : 0; i < L.size(); i++) s += clip(L[i], 300) + "\n";
        return s;
    }
    // What a failing test printed, without the parts that passed.
    string failure(const string& out) const {
        vector<string> keep, calls; bool asan = has(out, "ERROR: AddressSanitizer");
        for (auto& l : split(out, '\n')) {
            string t = trim(l); if (t.empty()) continue;
            if (asan) {
                bool frame = t[0] == '#' && has(t, " in ");
                if (frame && !has(slashes(t), slashes(root.string()) + "/")) continue;
                if (!frame && !has(t, "ERROR: AddressSanitizer") && !has(t, "freed by") && !has(t, "previously allocated") && !has(t, "is located")) continue;
                shorten(t);
                keep.push_back((frame ? "    " : "") + clip(t, 220)); continue;
            }
            if (size_t d = t.find_first_not_of("0123456789"); d && d != t.npos && t.compare(d, 2, ") ") == 0 && trim(t.substr(d + 1)).starts_with("at ")) t = trim(t.substr(d + 1));       // NUnit counts them
            if (t.starts_with("at ") && (has(t, "(") || has(t, ":line "))) {       // .NET: "at Shop.Cart.Total(Int32 n) in /home/me/shop/Cart.cs:line 12". Only the project's own calls, each once
                size_t in = t.rfind(" in "), ln = t.rfind(":line "); if (in == t.npos || ln == t.npos || ln < in) continue; string f = rel(t.substr(in + 4, ln - in - 4)); if (!ours(f)) continue;
                string who = t.substr(3, std::min(t.find('('), in) - 3); who = who.substr(0, who.find('[')); if (size_t d = who.find(".<"); d != who.npos) { size_t a = who.find_first_not_of('<', d + 1), z = who.find('>', a); if (a != who.npos && z != who.npos) who = who.substr(0, d) + "." + who.substr(a, z - a); } size_t dot = who.rfind('.'); if (dot != who.npos && dot) if (size_t c = who.rfind('.', dot - 1); c != who.npos) who = who.substr(c + 1);
                string l_ = "at " + f + ":" + trim(t.substr(ln + 6)) + "  " + who; if (std::find(calls.begin(), calls.end(), l_) == calls.end()) calls.push_back(l_); continue;
            }
            if (t.starts_with("--- End of stack trace") || t.starts_with("----- Inner Stack") || t.starts_with("--- End of inner")) continue;
            bool noise = false;
            for (const char* w : {"[ RUN ", "[       OK", "[-----", "[=====", "[  PASSED", "Running main()", "Note: Google Test", "Note: Randomizing"}) noise |= t.starts_with(w);
            if (noise) continue;
            l = l.substr(0, l.find_last_not_of(" \t") + 1);
            shorten(l);
            keep.push_back(clip(l, 300));
        }
        for (size_t i = 0; i < calls.size(); i++) { if (calls.size() > 7 && i == 4) { keep.push_back("  ... " + std::to_string(calls.size() - 6) + " calls ..."); i = calls.size() - 2; } keep.push_back("  " + calls[i]); }
        string s; size_t n = keep.size();
        for (size_t i = 0; i < n; i++) { if (n > 26 && i == 16) { s += "  ... " + std::to_string(n - 24) + " lines ...\n"; i = n - 8; } s += "  " + keep[i] + "\n"; }
        return s;
    }
};
