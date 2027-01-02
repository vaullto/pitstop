// C# projects: which of the built files are tests, whether a library really changed, and what a run of its tests said.
#pragma once
#include "image.h"

struct NetTests { fs::path dll; string name, framework; bool runs_itself = false; };
// Folders of programs with a test framework in them. Of a project built for several versions of .NET the newest comes first.
inline vector<NetTests> net_tests(const fs::path& out) {
    vector<NetTests> v; std::error_code ec;
    auto look = [&](const fs::path& dir) {
        bool frame = false, host = false, self = false, v3 = false; vector<fs::path> mains; std::error_code e;
        for (fs::directory_iterator i(dir, e), z; !e && i != z; i.increment(e)) {
            string n = lower(i->path().filename().string());
            if (n == "xunit.core.dll" || n == "xunit.v3.core.dll" || n == "nunit.framework.dll" || n == "mstest.testframework.dll" || n == "microsoft.visualstudio.testplatform.testframework.dll" || n == "tunit.core.dll") frame = true;
            v3 = v3 || n == "xunit.v3.core.dll"; self = self || n == "microsoft.testing.platform.dll"; host = host || n.starts_with("testhost.") || n.starts_with("xunit.runner.visualstudio");
            if (n.ends_with(".runtimeconfig.json")) mains.push_back(dir / (i->path().filename().string().substr(0, n.size() - 19) + ".dll")); else if (n.ends_with(".dll.config")) mains.push_back(dir / i->path().filename().string().substr(0, n.size() - 7));
        }
        if (!frame) return; if (mains.empty()) for (fs::directory_iterator i(dir, e), z; !e && i != z; i.increment(e)) if (string n = lower(i->path().filename().string()); n.ends_with("tests.dll") || n.ends_with(".test.dll") || n.ends_with("specs.dll")) mains.push_back(i->path());
        for (auto& m : mains) if (fs::exists(m, e) && !lower(m.filename().string()).starts_with("testhost")) { string c = read_file(m.parent_path() / (m.stem().string() + ".runtimeconfig.json")), f; if (size_t a = c.find("\"tfm\""); a != c.npos) { a = c.find('"', a + 5); f = c.substr(a + 1, c.find('"', a + 1) - a - 1); } else if (string d = lower(dir.filename().string()); has(d, "net4")) f = d.substr(d.find("net4")); v.push_back({m, m.stem().string(), f, (v3 || self) && !host}); }
    };
    for (fs::recursive_directory_iterator i(out, fs::directory_options::skip_permission_denied, ec), z; !ec && i != z; i.increment(ec)) if (i->is_directory(ec)) { string n = lower(i->path().filename().string()); if (i.depth() > 4 || n == "runtimes" || n == "ref" || n == "refint" || n == "testresults") i.disable_recursion_pending(); else look(i->path()); }
    look(out); auto age = [](const string& f) { double n = f.size() > 3 ? atof(f.c_str() + 3) : 0; return n > 40 ? n / 100 : n; };       // net481 is older than net10.0
    std::sort(v.begin(), v.end(), [&](auto& a, auto& b) { return a.name != b.name ? a.name < b.name : age(a.framework) > age(b.framework); }); return v;
}

// What a run of tests says: how many, which failed and why, and how long each took.
struct Ran { size_t total = 0, skipped = 0; vector<std::pair<string, string>> failed; vector<std::pair<double, string>> times; bool clear = false; };
inline string from_xml(string_view s) {
    string o; for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { o += s[i]; continue; } size_t e = s.find(';', i); if (e == s.npos || e - i > 9) { o += s[i]; continue; } string n(s.substr(i + 1, e - i - 1));
        if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "amp") o += '&'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\''; else if (n[0] == '#') { long c = n[1] == 'x' ? strtol(n.c_str() + 2, nullptr, 16) : atol(n.c_str() + 1); if (c == 13) {} else if (c < 128) o += (char)c; else { string j = "\"\\u"; char b[8]; snprintf(b, 8, "%04lx", c & 0xffff); o += Json::parse(j + b + "\"").text; } } i = e;
    }
    return o;
}
inline Ran read_trx(const string& x) {
    Ran r; if (!has(x, "</TestRun>")) return r; r.clear = true; std::map<string, string> full;
    auto attr = [&](size_t a, const char* n) { size_t e = x.find('>', a); string w = string(" ") + n + "=\""; size_t p = x.find(w, a); if (p == x.npos || p > e) return string(); p += w.size(); return from_xml(string_view(x).substr(p, x.find('"', p) - p)); };
    auto inside = [&](size_t a, size_t e, const char* n) { string o = string("<") + n + ">"; size_t p = x.find(o, a); if (p == x.npos || p > e) return string(); p += o.size(); return from_xml(string_view(x).substr(p, x.find(string("</") + n, p) - p)); };
    for (size_t p = x.find("<UnitTest "); p != x.npos; p = x.find("<UnitTest ", p + 1)) if (size_t m = x.find("<TestMethod ", p); m != x.npos) { string c = attr(m, "className"); c = c.substr(0, c.find(',')); string n = attr(m, "name"); full[attr(p, "id")] = n.starts_with(c + ".") ? n : c + "." + n; }
    for (size_t p = x.find("<UnitTestResult "); p != x.npos; p = x.find("<UnitTestResult ", p + 1)) {
        string how = attr(p, "outcome"), name = attr(p, "testName"), id = attr(p, "testId"); size_t close = x.find('>', p), e = x[close - 1] == '/' ? close : x.find("</UnitTestResult>", p); r.total++;
        if (auto f = full.find(id); f != full.end() && !has(name.substr(0, name.find('(')), ".")) { size_t a = name.find('('); name = f->second + (a == name.npos || has(f->second, "(") ? "" : name.substr(a)); }
        if (string d = attr(p, "duration"); d.size() > 8) r.times.push_back({atoi(d.c_str()) * 3600 + atoi(d.c_str() + 3) * 60 + atof(d.c_str() + 6), name});
        if (how == "NotExecuted" || how == "Pending") r.skipped++; else if (how != "Passed" && how != "Completed" && how != "Warning") r.failed.push_back({name, inside(p, e, "Message") + "\n" + inside(p, e, "StackTrace") + "\n" + inside(p, e, "StdOut")});
    }
    return r;
}
// The same from the text on the screen:  "Shop.CartTests.Total [FAIL]",  "failed Shop.CartTests.Total (12ms)"  or  "Failed Total [12 ms]"
inline Ran read_run(const string& out) {
    Ran r; string* cur = nullptr; auto L = split(out, '\n');
    for (auto& l : L) {
        string t = trim(l); size_t ind = l.find_first_not_of(' '); string name;
        if (t.ends_with(" [FAIL]")) name = trim(t.substr(0, t.size() - 7)); else if (t.ends_with(" [SKIP]")) cur = nullptr;
        else if (t.starts_with("failed ") && t.ends_with(")") && t.rfind(" (") != t.npos && isdigit((unsigned char)t[t.rfind(" (") + 2])) name = t.substr(7, t.rfind(" (") - 7);
        else if (t.starts_with("Failed ") && t.ends_with("]") && t.rfind(" [") != t.npos) name = t.substr(7, t.rfind(" [") - 7);
        if (!name.empty()) { r.failed.push_back({name, ""}); cur = &r.failed.back().second; continue; }
        if (ind == 0 || t.starts_with("Finished:") || t.starts_with("===") || t.starts_with("Passed ") || t.starts_with("Skipped ") || t.starts_with("passed ") || t.starts_with("skipped ")) { if (!t.empty()) cur = nullptr; }
        else if (cur && cur->size() < 6000 && !t.empty()) *cur += t + "\n";
        for (const char* w : {"Total: ", "total: ", "Total tests: "}) if (size_t p = l.find(w); p != l.npos && !cur) { r.total = std::max(r.total, (size_t)atoi(l.c_str() + p + strlen(w))); r.clear = true; }
    }
    return r;
}
// Can analyzers stop the build? When they can only warn, a check has no use for them, and they take most of its time.
inline bool analyzers_matter(const string& settings) {
    string s = lower(settings); for (const char* w : {"<treatwarningsaserrors>true", "<codeanalysistreatwarningsaserrors>true", "<msbuildtreatwarningsaserrors>true", "<enforcecodestyleinbuild>true", "<warningsaserrors>", "severity = error", "severity=error", ":error"}) if (has(s, w)) return true; return false;
}
