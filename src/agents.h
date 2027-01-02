// The settings files of coding agents, and the hooks that `pitstop init` adds to them.
#pragma once
#include "util.h"

inline string escape(const string& s) {
    string o = "\""; char b[8];
    for (char c : s) switch (c) {
        case '"': o += "\\\""; break; case '\\': o += "\\\\"; break; case '\n': o += "\\n"; break; case '\t': o += "\\t"; break; case '\r': o += "\\r"; break;
        default: if ((unsigned char)c < 32) { snprintf(b, 8, "\\u%04x", c); o += b; } else o += c;
    }
    return o + "\"";
}
inline string to_text(const Json& j, int indent = -1, int at = 0) {     // indent < 0: on one line
    string nl = indent < 0 ? "" : "\n" + string((at + 1) * indent, ' '), end = indent < 0 ? "" : "\n" + string(at * indent, ' '), o;
    if (j.type == Json::Obj) { for (auto& [k, v] : j.fields) o += (o.empty() ? "" : ",") + nl + escape(k) + (indent < 0 ? ":" : ": ") + to_text(v, indent, at + 1); return o.empty() ? "{}" : "{" + o + end + "}"; }
    if (j.type == Json::Arr) { for (auto& v : j.items) o += (o.empty() ? "" : ",") + nl + to_text(v, indent, at + 1); return o.empty() ? "[]" : "[" + o + end + "]"; }
    return j.type == Json::Str ? escape(j.text) : j.text.empty() ? "null" : j.text;
}
inline string squeeze(string_view s) {      // JSON without the spaces between its parts
    string o; bool in = false;
    for (size_t i = 0; i < s.size(); i++) { if (in && s[i] == '\\') { o += s[i++]; if (i < s.size()) o += s[i]; continue; } if (s[i] == '"') in = !in; if (in || !isspace((unsigned char)s[i])) o += s[i]; }
    return o;
}
inline Json& field(Json& j, const string& k, decltype(Json::type) t) {
    j.type = Json::Obj; for (auto& f : j.fields) if (f.first == k) return f.second;
    j.fields.emplace_back(k, Json{}); j.fields.back().second.type = t; return j.fields.back().second;
}
inline Json text_json(const string& s) { Json j; j.type = Json::Str; j.text = s; return j; }

struct Agent { const char *name, *sign, *file, *edit, *edit_match, *shell, *shell_match, *stop, *prompt; int unit; bool flat; };
inline const Agent kAgents[] = {
    {"Claude Code", ".claude", ".claude/settings.json", "PostToolUse", "Edit|Write|MultiEdit", "PreToolUse", "Bash", "Stop", "UserPromptSubmit", 1, false},
    {"Codex", ".codex", ".codex/hooks.json", "PostToolUse", "^apply_patch$", nullptr, nullptr, "Stop", "UserPromptSubmit", 1, false},
    {"Gemini CLI", ".gemini", ".gemini/settings.json", "AfterTool", "write_file|replace", "BeforeTool", "run_shell_command", "AfterAgent", nullptr, 1000, false},
    {"Cursor", ".cursor", ".cursor/hooks.json", "postToolUse", "Write|StrReplace", nullptr, nullptr, "stop", nullptr, 1, true},
};
inline bool is_ours(const Json& h) { return h["command"].text.starts_with("pitstop hook"); }
inline void drop_ours(Json& hooks) {
    for (auto& [event, groups] : hooks.fields) {
        for (auto& g : groups.items) for (auto& f : g.fields) if (f.first == "hooks") std::erase_if(f.second.items, is_ours);
        std::erase_if(groups.items, [](const Json& g) { return is_ours(g) || (g["hooks"].type == Json::Arr && g["hooks"].items.empty()); });
    }
    std::erase_if(hooks.fields, [](auto& f) { return f.second.type == Json::Arr && f.second.items.empty(); });
}
// Returns what happened, for the person to read. Settings that would not survive a round trip are left alone.
inline string set_hooks(const fs::path& root, const Agent& a, bool on) {
    fs::path p = root / a.file; string old = read_file(p); Json j = Json::parse(old);
    if (trim(old).empty()) { if (!on) return ""; j = Json{}; j.type = Json::Obj; }
    else if (squeeze(to_text(j)) != squeeze(old)) return !on && !has(old, "pitstop hook") ? "" : string(a.file) + " has comments or unusual text, so it was not changed\n";
    if (!on && !has(old, "pitstop hook")) return "";
    Json& hooks = field(j, "hooks", Json::Obj); drop_ours(hooks);
    auto add = [&](const char* event, const char* match, int secs) {
        if (!event) return;
        Json h; h.type = Json::Obj; if (!a.flat) h.fields.emplace_back("type", text_json("command"));
        h.fields.emplace_back("command", text_json("pitstop hook")); if (a.flat && match) h.fields.emplace_back("matcher", text_json(match));
        Json t; t.type = Json::Num; t.text = std::to_string(secs * a.unit); h.fields.emplace_back("timeout", t);
        if (!a.flat) { Json g, l; g.type = Json::Obj; l.type = Json::Arr; l.items.push_back(h); if (match) g.fields.emplace_back("matcher", text_json(match)); g.fields.emplace_back("hooks", l); h = g; }
        field(hooks, event, Json::Arr).items.push_back(h);
    };
    if (on) {
        if (a.flat && j["version"].type == Json::Null) { Json v; v.type = Json::Num; v.text = "1"; j.fields.insert(j.fields.begin(), {"version", v}); }
        add(a.edit, a.edit_match, 10); add(a.shell, a.shell_match, 10); add(a.prompt, nullptr, 10); add(a.stop, nullptr, 600);
    } else {
        if (hooks.fields.empty()) std::erase_if(j.fields, [](auto& f) { return f.first == "hooks"; });
        if (j.fields.empty() || (a.flat && j.fields.size() == 1 && j.fields[0].first == "version")) { std::error_code ec; fs::remove(p, ec); return string("removed the hooks from ") + a.file + "\n"; }
    }
    write_file(p, to_text(j, 2) + "\n");
    return on ? string(a.name) + " now has to pass pitstop before it can finish (" + a.file + ")\n" : string("removed the hooks from ") + a.file + "\n";
}

// "cmake --build build && ctest --test-dir build | tail", or "dotnet test", asks what pitstop answers better. Anything
// less plain than that returns "" and runs as it was written. cd_to: the folder the command moved to.  script: it runs the
// tests of Python or JavaScript, all of them and not just some.
inline bool whole_script_tests(const string& part) {
    vector<string> w; for (auto& x : split(part, ' ')) if (!x.empty()) w.push_back(x); size_t i = 0; auto at = [&](size_t k) { return k < w.size() ? w[k] : string(); }; auto is = [](const string& x, std::initializer_list<const char*> v) { return std::any_of(v.begin(), v.end(), [&](auto* y) { return x == y; }); };
    if ((at(0) == "uv" || at(0) == "poetry" || at(0) == "pipenv" || at(0) == "hatch") && at(1) == "run") i = 2; else if (is(at(0), {"npx", "bunx"})) i = 1; else if (is(at(0), {"pnpm", "yarn", "npm", "bun"}) && at(1) == "exec") i = 2;
    bool py = false; if (is(at(i), {"python", "python3", "py"}) && at(i + 1) == "-m" && is(at(i + 2), {"pytest", "unittest"})) { py = true; i += 3; if (at(i) == "discover") i++; } else if (at(i) == "pytest") { py = true; i++; }
    else if (is(at(i), {"npm", "pnpm", "yarn", "bun"}) && i == 0) { i++; if (at(0) == "bun" && at(i) == "test") return false; if (at(i) == "run" || at(i) == "run-script") i++; if (at(i) != "test" && !(at(0) == "npm" && at(i) == "t")) return false; i++; if (at(i) == "--") i++; }
    else if (at(i) == "node" && at(i + 1) == "--test") i += 2; else if (at(i) == "vitest" || (at(i) == "pnpm" && at(i + 1) == "vitest")) i += at(i) == "pnpm" ? 2 : 1; else if (is(at(i), {"jest", "mocha"})) i++; else return false;
    for (; i < w.size(); i++) { const string& x = w[i]; if (py ? is(x, {"-q", "-qq", "-v", "-vv", "-x", "-s", "-ra", "-rf", "-l", "--no-header", "--color=no", "--disable-warnings"}) || x.starts_with("--tb=") || x.starts_with("--maxfail") : is(x, {"run", "--run", "--silent", "-s", "--verbose", "--ci", "--no-color", "--colors=false", "--watch=false", "--watchAll=false", "--passWithNoTests", "--bail", "--no-coverage", "--runInBand", "-i"}) || x.starts_with("--reporter=") || x.starts_with("--bail=")) continue; return false; } return true;
}
inline string instead_of(string c, string& cd_to, bool* script = nullptr) {
    string l = lower(c); if (has(l, "release") || has(l, "relwithdebinfo")) return "";
    for (const char* cut : {"| tail", "| head"}) if (size_t p = c.find(cut); p != c.npos && c.find_first_of("&;|", p + 1) == c.npos) c = c.substr(0, p);
    for (size_t p; (p = c.find("2>&1")) != c.npos;) c.erase(p, 4);
    if (c.find_first_of(";|<>$`\n(){}") != c.npos) return "";
    bool tests = false; string out;
    for (size_t p = 0; p <= c.size();) {
        size_t e = c.find("&&", p); string part = trim(c.substr(p, e == c.npos ? e : e - p)); p = e == c.npos ? c.size() + 1 : e + 2;
        if (has(part, "&")) return "";
        string w = part.substr(0, part.find(' '));
        if (w == "cd" && out.empty() && !tests) { cd_to = trim(part.substr(2)); if (cd_to.size() > 1 && (cd_to[0] == '"' || cd_to[0] == '\'')) cd_to = cd_to.substr(1, cd_to.size() - 2); out = part + " && "; }
        else if (part == "dotnet test" || part.starts_with("dotnet test ")) { for (const char* no : {"--filter", "--list-tests", "--collect", "--logger", "--settings", " -s ", " -l ", " -t", "--framework", " -f ", "--help", " -h", "--blame", ".dll", " -p:", "--no-build"}) if (has(part, no)) return ""; tests = true; }
        else if (script && whole_script_tests(part)) { tests = true; *script = true; }
        else if (script && (part == "npx tsc --noEmit" || part == "tsc --noEmit" || part == "npm run typecheck" || part == "npm run type-check")) { *script = true; }
        else if (part.starts_with("dotnet build") || part == "dotnet restore") {}
        else if (w == "ctest") { for (const char* no : {"--version", "--help", " -N", "--show-only", " -S", " -D", " -T", " -M", "--repeat", "--print-labels", "--rerun"}) if (has(part, no)) return ""; tests = true; }
        else if (!(part.starts_with("cmake --build") && !has(part, "--target install")) && !part.starts_with("cmake -") && w != "ninja" && w != "make") return "";
    }
    return tests ? out + "pitstop" : "";
}
