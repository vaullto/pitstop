// The live map beside the chat. ChatGPT or Claude starts `pitstop serve`, shows the page it hands over, and the page keeps
// one question open: what happened since? The answer leaves the moment a file changes or a check ends.
// Included by main.cpp after the check, which it asks where a project begins and what its code is.
#pragma once
#include "galaxy.h"
#include "galaxy_page.h"
#include <condition_variable>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

struct Watch {
    Pitstop t; vector<Source> src; std::map<string, string> seen; std::unique_ptr<Galaxy> g; string shape; size_t live_at = 0; int seq = 0, moved = 0; double next = 0, wanted = 0;
    std::deque<std::pair<int, string>> events; std::set<string> edited, broken;

    explicit Watch(const fs::path& dir) {
        std::error_code ec; fs::current_path(dir, ec); t.locate();
        if (!fs::exists(t.home / ".gitignore", ec)) write_file(t.home / ".gitignore", "*\n");
        write_file(t.home / "live", ""); src = t.sources(); seen = stamps(); g = std::make_unique<Galaxy>(src); shape = g->shape(); next = now() + .3;
    }
    ~Watch() { std::error_code ec; fs::remove(t.home / "live", ec); }
    std::map<string, string> stamps() { std::map<string, string> m; std::error_code ec; walk(t.root, [&](const fs::path& p) { if (Pitstop::is_cpp(p)) m[t.rep.rel(p.string())] = std::to_string(fs::file_size(p, ec)) + "." + std::to_string(fs::last_write_time(p, ec).time_since_epoch().count()); }); return m; }
    void happened(const string& json) { events.push_back({++seq, json}); if (events.size() > 200) events.pop_front(); }
    static string list(const std::set<string>& s) { string o; for (auto& x : s) o += (o.empty() ? "" : ",") + escape(x); return "[" + o + "]"; }

    void tick() {
        double t0 = now(); if (t0 < next) return; code_changes(); steps(); next = now() + std::max(.25, (now() - t0) * 8);
    }
    void code_changes() {
        auto is = stamps(); if (is == seen) return;
        std::set<string> touched; for (auto& [f, s] : is) { auto o = seen.find(f); if (o == seen.end() || o->second != s) touched.insert(f); } size_t gone = 0; for (auto& [f, s] : seen) if (!is.count(f)) { gone++; std::erase_if(src, [&](auto& x) { return x.rel == f; }); }
        seen = std::move(is); std::set<string> moved_only;
        for (auto& f : touched) {
            auto i = std::lower_bound(src.begin(), src.end(), f, [](auto& a, auto& b) { return a.rel < b; }); bool fresh = i == src.end() || i->rel != f; if (fresh) { i = src.emplace(i); i->rel = f; i->path = t.root / f; }
            string was = i->text; i->load(); if (was != i->text) moved_only.insert(f);
        }
        if (moved_only.empty() && !gone) return;
        std::unordered_map<string, string> before; for (auto& f : g->fns) before[f.key] = f.text.str();
        auto n = std::make_unique<Galaxy>(src); std::set<string> keys, files;
        for (auto& f : n->fns) { auto o = before.find(f.key); if (o == before.end() || o->second != f.text.str()) { keys.insert(f.key); files.insert(f.key.substr(0, f.key.find('|'))); } }
        for (auto& f : moved_only) { string stem = f.substr(0, f.size() - fs::path(f).extension().string().size()); if (!files.count(stem)) keys.insert(stem); }
        g = std::move(n); shape = g->shape(); moved = ++seq;
        if (moved_only.size() > 12) return;         // another branch, not somebody at work
        if (keys.empty()) return;
        if (keys.size() <= 40) edited.insert(keys.begin(), keys.end());
        while (keys.size() > 40) keys.erase(std::prev(keys.end()));
        happened("{\"edit\":" + list(keys) + "}");
    }
    // What check and show wrote down since the last look.
    void steps() {
        std::error_code ec; auto size = fs::file_size(t.home / "live", ec); if (ec) { write_file(t.home / "live", ""); live_at = 0; return; } if (size <= live_at) return;
        string s = read_file(t.home / "live"); size_t end = s.rfind('\n'); if (end == s.npos || end < live_at) return; string fresh = s.substr(live_at, end - live_at); live_at = end + 1;
        for (auto& l : split(fresh, '\n')) {
            Json j = Json::parse(l); string c = j["check"].text;
            if (string w = j["look"].text; !w.empty()) { string last = Source::last(w); const Galaxy::Fn* f = nullptr; for (auto& x : g->fns) if (x.name == w || x.name.ends_with("::" + w) || x.name.ends_with("." + w)) { f = &x; break; } if (size_t d = last.rfind('.'); d != last.npos) last = last.substr(d + 1); if (!f) for (auto& x : g->fns) { string n = Source::last(x.name); if (size_t d = n.rfind('.'); d != n.npos && !x.test) n = n.substr(d + 1); if (n == last) { f = &x; break; } } if (f) happened("{\"look\":[" + escape(f->key) + "]}"); continue; }
            if (c == "ok") { edited.clear(); broken.clear(); }
            if (c == "bad") {
                std::set<string> fresh_; size_t n = 0; for (auto& x : j["tests"].items) if (x["old"].text != "1") { n++; auto b = g->broken(x["test"].text, x["out"].text); fresh_.insert(b.begin(), b.end()); }
                broken = fresh_; if (!n) { happened("{\"check\":\"old\"}"); continue; } happened("{\"check\":\"bad\",\"count\":" + std::to_string(n) + ",\"broken\":" + list(broken) + "}"); continue;
            }
            if (!c.empty()) happened("{\"check\":" + escape(c) + "}");
        }
    }
    bool news(const Json& a) const { return a["rev"].text != shape || atoi(a["seq"].text.c_str()) != seq; }
    string answer(const Json& a) const {
        bool first = a["rev"].text.empty(), map = a["rev"].text != shape; int from = atoi(a["seq"].text.c_str());
        string o = "{\"project\":" + escape(t.root.string()) + ",\"rev\":" + escape(shape) + ",\"seq\":" + std::to_string(seq);
        if (map) o += ",\"map\":{\"v\":1,\"name\":" + escape(t.root.filename().string()) + "," + g->json() + "}";
        else if (from < moved) { o += ",\"lines\":["; for (auto& f : g->fns) o += (o.back() == '[' ? "" : ",") + std::to_string(f.line); o += "]"; }
        if (first) o += ",\"now\":{\"edited\":" + list(edited) + ",\"broken\":" + list(broken) + "}";
        o += ",\"events\":["; for (auto& [n, e] : events) if (n > from && !first) o += (o.back() == '[' ? "" : ",") + e;
        return o + "]}";
    }
};

class Serve {
    std::map<string, std::unique_ptr<Watch>> watched; struct Parked { string id; Json args; Watch* w; double until; }; vector<Parked> parked;
    static string page() { return string(reinterpret_cast<const char*>(kGalaxyPage), sizeof kGalaxyPage); }
    static string uri() { return string("ui://pitstop/galaxy-") + VERSION; }
    static string valid(const string& s) {          // other encodings than UTF-8 would make the whole answer unreadable
        string o; o.reserve(s.size());
        for (size_t i = 0; i < s.size();) { unsigned char c = (unsigned char)s[i]; size_t n = c < 128 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0; bool ok = n && i + n <= s.size(); for (size_t k = 1; ok && k < n; k++) ok = ((unsigned char)s[i + k] & 0xc0) == 0x80; if (ok) { o.append(s, i, n); i += n; } else { o += '?'; i++; } }
        return o;
    }
    static void send(const string& id, const string& result) { string s = valid("{\"jsonrpc\":\"2.0\",\"id\":" + id + "," + result + "}\n"); fwrite(s.data(), 1, s.size(), stdout); fflush(stdout); }
    static void result(const string& id, const string& r) { send(id, "\"result\":" + r); }
    static void data(const string& id, const string& json, const string& text = "") { result(id, "{\"content\":[" + (text.empty() ? "" : "{\"type\":\"text\",\"text\":" + escape(text) + "}") + "],\"structuredContent\":" + json + "}"); }

    fs::path project(const Json& p) const {
        string a = p["arguments"]["project"].text, f = p["_meta"]["openai/resource"]["path"].text; std::error_code ec;
        for (const fs::path& d : {fs::path(a), f.empty() ? fs::path() : fs::path(f).parent_path(), fs::path(trim(read_file(recent_file())))}) if (!d.empty() && d.is_absolute() && fs::is_directory(d, ec)) return d;
        return {};
    }
    void call(const string& id, const Json& p) {
        string tool = p["name"].text; fs::path dir = project(p);
        if (tool == "open_galaxy") { data(id, dir.empty() ? "{}" : "{\"project\":" + escape(dir.string()) + "}", dir.empty() ? "The map is open, but it does not know which project to show. Call open_galaxy again with the absolute path of the project folder." : "The live map of " + dir.filename().string() + " is open beside the chat. It follows every edit and every pitstop check by itself."); return; }
        if (tool == "view_galaxy") { data(id, "{}"); return; }
        if (tool != "galaxy_state") { send(id, "\"error\":{\"code\":-32602,\"message\":\"no such tool\"}"); return; }
        if (dir.empty()) { result(id, "{\"isError\":true,\"content\":[{\"type\":\"text\",\"text\":\"no project\"}]}"); return; }
        auto& w = watched[dir.string()]; if (!w) { if (watched.size() > 4) for (auto i = watched.begin(); i != watched.end(); ++i) if (i->second && now() - i->second->wanted > 60) { watched.erase(i); break; } w = std::make_unique<Watch>(dir); }
        w->wanted = now(); double wait = std::min(25., atof(p["arguments"]["wait"].text.c_str()));
        if (wait > 0 && !w->news(p["arguments"])) parked.push_back({id, p["arguments"], w.get(), now() + wait}); else data(id, w->answer(p["arguments"]));
    }
    void handle(const string& line) {
        Json j = Json::parse(line); string m = j["method"].text, id = j["id"].type == Json::Str ? escape(j["id"].text) : j["id"].text; const Json& p = j["params"];
        if (id.empty()) { if (m == "notifications/cancelled") { string r = p["requestId"].type == Json::Str ? escape(p["requestId"].text) : p["requestId"].text; std::erase_if(parked, [&](auto& x) { return x.id == r; }); } return; }
        if (m.empty()) return;
        const string ui = "\"ui\":{\"resourceUri\":" + escape(uri()), app = ",\"visibility\":[\"app\"]}";
        if (m == "initialize") result(id, "{\"protocolVersion\":" + escape(p["protocolVersion"].text.empty() ? "2025-11-25" : p["protocolVersion"].text) + ",\"capabilities\":{\"tools\":{},\"resources\":{},\"extensions\":{\"io.modelcontextprotocol/ui\":{}}},\"serverInfo\":{\"name\":\"pitstop\",\"title\":\"Pitstop\",\"version\":" + escape(VERSION) + "}}");
        else if (m == "ping") result(id, "{}");
        else if (m == "tools/list") result(id, "{\"tools\":["
            "{\"name\":\"open_galaxy\",\"title\":\"Code galaxy\",\"description\":\"Shows the person a live map of the project beside the chat (C++, C#, Python, JavaScript, TypeScript or Roblox Lua): every function is a star, and the map flies to each edit and to each test that breaks. Use it when they ask to see the map or the galaxy.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"project\":{\"type\":\"string\",\"description\":\"Absolute path of the project folder\"}}},\"annotations\":{\"readOnlyHint\":true,\"openWorldHint\":false,\"destructiveHint\":false},\"_meta\":{" + ui + "},\"openai/ui\":{\"entrypoints\":[{\"type\":\"thread\"}]}}},"
            "{\"name\":\"view_galaxy\",\"title\":\"Code galaxy\",\"description\":\"Opens a .galaxy file\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"file\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"resourceUri\":{\"type\":\"string\"}},\"required\":[\"name\",\"resourceUri\"]}},\"required\":[\"file\"]},\"annotations\":{\"readOnlyHint\":true,\"openWorldHint\":false,\"destructiveHint\":false},\"_meta\":{" + ui + app + ",\"openai/ui\":{\"entrypoints\":[{\"type\":\"file\",\"extensions\":[\".galaxy\"]}]}}},"
            "{\"name\":\"galaxy_state\",\"title\":\"Galaxy state\",\"description\":\"What the open map shows\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"project\":{\"type\":\"string\"},\"rev\":{\"type\":\"string\"},\"seq\":{\"type\":\"integer\"},\"wait\":{\"type\":\"number\"}}},\"annotations\":{\"readOnlyHint\":true,\"openWorldHint\":false,\"destructiveHint\":false},\"_meta\":{\"ui\":{\"visibility\":[\"app\"]}}}]}");
        else if (m == "resources/list") result(id, "{\"resources\":[{\"uri\":" + escape(uri()) + ",\"name\":\"galaxy\",\"title\":\"Code galaxy\",\"mimeType\":\"text/html;profile=mcp-app\"}]}");
        else if (m == "resources/templates/list") result(id, "{\"resourceTemplates\":[]}");
        else if (m == "prompts/list") result(id, "{\"prompts\":[]}");
        else if (m == "resources/read" && p["uri"].text.starts_with("ui://pitstop/galaxy")) result(id, "{\"contents\":[{\"uri\":" + escape(p["uri"].text) + ",\"mimeType\":\"text/html;profile=mcp-app\",\"text\":" + escape(page()) + ",\"_meta\":{\"ui\":{\"prefersBorder\":false,\"preferredDisplayMode\":\"fullscreen\",\"availableDisplayModes\":[\"inline\",\"fullscreen\",\"pip\"]}}}]}");
        else if (m == "tools/call") call(id, p);
        else send(id, "\"error\":{\"code\":-32601,\"message\":\"not supported\"}");
    }
public:
    int run() {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        std::mutex m; std::condition_variable cv; std::deque<string> in; bool end = false;
        std::thread reader([&] { string l; while (std::getline(std::cin, l)) { { std::lock_guard k(m); in.push_back(l); } cv.notify_one(); } { std::lock_guard k(m); end = true; } cv.notify_one(); });
        for (;;) {
            std::deque<string> now_; bool busy = false; for (auto& [d, w] : watched) busy = busy || now() - w->wanted < 60;
            { std::unique_lock k(m); auto ready = [&] { return !in.empty() || end; }; if (busy) cv.wait_for(k, std::chrono::milliseconds(120), ready); else cv.wait(k, ready); now_.swap(in); if (end && now_.empty()) break; }
            for (auto& l : now_) handle(l);
            for (auto& [d, w] : watched) if (now() - w->wanted < 60) w->tick();      // nobody looks: nothing runs
            for (size_t i = 0; i < parked.size();) { auto& x = parked[i]; x.w->wanted = now(); if (!x.w->news(x.args) && now() < x.until) { i++; continue; } data(x.id, x.w->answer(x.args)); parked.erase(parked.begin() + (long)i); }
        }
        reader.join(); return 0;
    }
};

// Copies this program to a place of its own, so that building Pitstop anew never meets a file in use.
inline bool put_copy(const fs::path& self, const fs::path& exe) {
    std::error_code ec; fs::create_directories(exe.parent_path(), ec); if (fs::equivalent(self, exe, ec)) return true;
    fs::path old = exe; old += ".old"; fs::remove(old, ec); fs::rename(exe, old, ec); ec.clear(); fs::copy_file(self, exe, fs::copy_options::overwrite_existing, ec); if (ec) { printf("pitstop: could not write %s: %s\n", exe.string().c_str(), ec.message().c_str()); return false; } fs::remove(old, ec); return true;
}
inline fs::path claude_app() { std::error_code ec; const char* roam = getenv("APPDATA"); return kWindows ? (roam ? fs::path(roam) / "Claude" : fs::path()) : fs::exists(user_dir("Library/Application Support"), ec) ? user_dir("Library/Application Support/Claude") : user_dir(".config/Claude"); }
// The Claude app reads the programs it may start from one file. Nothing else in that file is touched.
inline void add_to_claude(const fs::path& self) {
    std::error_code ec; fs::path dir = claude_app(); if (dir.empty() || !fs::is_directory(dir, ec)) return;
    fs::path file = dir / "claude_desktop_config.json", exe = recent_file().parent_path() / (kWindows ? "pitstop.exe" : "pitstop"); string old = read_file(file); Json j = Json::parse(old); if (trim(old).empty()) { j = Json{}; j.type = Json::Obj; } else if (j.type != Json::Obj || squeeze(to_text(j)) != squeeze(old)) { printf("pitstop: %s has unusual text, so the Claude app was left as it is\n", file.string().c_str()); return; }
    if (!put_copy(self, exe)) return; exe.make_preferred(); Json& list = field(j, "mcpServers", Json::Obj); std::erase_if(list.fields, [](auto& f) { return f.first == "pitstop"; }); list.fields.emplace_back("pitstop", Json::parse("{\"command\":" + escape(exe.string()) + ",\"args\":[\"serve\"]}")); string text = to_text(j, 2) + "\n"; if (text != old) write_file(file, text);
    printf("pitstop: added to the Claude app. Restart it, then ask it in a chat to open the galaxy of your project\n");
}
constexpr const char* kIcon = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 64 64\"><defs><radialGradient id=\"c\"><stop offset=\"0\" stop-color=\"#fff3d6\"/><stop offset=\".4\" stop-color=\"#ffb454\"/><stop offset=\"1\" stop-color=\"#ffb454\" stop-opacity=\"0\"/></radialGradient></defs><rect width=\"64\" height=\"64\" rx=\"15\" fill=\"#080a1a\"/><g fill=\"none\" stroke-linecap=\"round\" stroke-width=\"4.5\"><path d=\"M32 32c0-9 9-15 17-11 7 4 8 13 4 20\" stroke=\"#6fa3ff\"/><path d=\"M32 32c0 9-9 15-17 11-7-4-8-13-4-20\" stroke=\"#b07bff\"/></g><circle cx=\"32\" cy=\"32\" r=\"13\" fill=\"url(#c)\"/><circle cx=\"32\" cy=\"32\" r=\"4\" fill=\"#fff\"/></svg>\n";
// /pitstop: what an agent does when the person wants the whole task done with Pitstop. One text for all of them.
inline void add_skill(const fs::path& exe) {
    string s = string(reinterpret_cast<const char*>(kSkill), sizeof kSkill) + "On this computer there is no need for that: it is at " + exe.string() + "\n"; std::error_code ec;
    fs::path all = user_dir(".agents/skills/pitstop"); write_file(all / "SKILL.md", s); write_file(all / "assets" / "icon.svg", kIcon);
    write_file(all / "agents" / "openai.yaml", "interface:\n  display_name: \"Pitstop\"\n  short_description: \"Code found, edited and checked with Pitstop\"\n  icon_small: \"./assets/icon.svg\"\n  icon_large: \"./assets/icon.svg\"\n  brand_color: \"#ffb454\"\n");
    bool claude = fs::is_directory(user_dir(".claude"), ec) || fs::is_directory(claude_app(), ec); if (claude) write_file(user_dir(".claude/skills/pitstop/SKILL.md"), s);
    printf("pitstop: /pitstop is ready in Codex%s, in every project\n", claude ? " and Claude Code" : "");
}
// Makes Pitstop a plugin of the ChatGPT app on this computer, and a part of the Claude app when that is there too.
inline int add_plugin(const fs::path& self) {
    std::error_code ec; fs::path home = user_dir(""), dir = user_dir(".codex/plugins/pitstop"), exe = dir / (kWindows ? "pitstop.exe" : "pitstop"), market = user_dir(".agents/plugins/marketplace.json");
    if (home.empty() || !fs::exists(self, ec)) { printf("pitstop: cannot tell where the home folder or this program is\n"); return 3; }
    fs::create_directories(dir / ".codex-plugin", ec); fs::create_directories(recent_file().parent_path(), ec); if (!put_copy(self, exe)) return 3; add_to_claude(self);
    write_file(dir / ".codex-plugin" / "plugin.json", string("{\n  \"name\": \"pitstop\",\n  \"version\": \"") + VERSION + "\",\n  \"description\": \"A live map of your project beside the chat. It flies to every edit and to every test that breaks.\",\n  \"author\": { \"name\": \"vaullto\" },\n  \"repository\": \"https://github.com/vaullto/pitstop\",\n  \"license\": \"MIT\",\n  \"mcpServers\": \"./.mcp.json\",\n  \"interface\": {\n    \"displayName\": \"Pitstop\",\n    \"shortDescription\": \"See your code as a galaxy, live\",\n    \"longDescription\": \"Every function is a star and every file a sun. While the agent works, the map flies to the code it edits, and shows the way from a change to the test it broke.\",\n    \"developerName\": \"vaullto\",\n    \"category\": \"Developer Tools\",\n    \"capabilities\": [\"Interactive\", \"Read\"],\n    \"composerIcon\": \"./icon.svg\",\n    \"logo\": \"./icon.svg\",\n    \"defaultPrompt\": [\"Open the galaxy of this project\"]\n  }\n}\n");
    exe.make_preferred(); dir.make_preferred();
    write_file(dir / ".mcp.json", "{\n  \"mcpServers\": {\n    \"pitstop\": { \"command\": " + escape(exe.string()) + ", \"args\": [\"serve\"] }\n  }\n}\n");
    write_file(dir / "icon.svg", kIcon); add_skill(exe);
    Json j = Json::parse(read_file(market)); if (j.type != Json::Obj) j = Json::parse("{\"name\":\"local\",\"interface\":{\"displayName\":\"On this computer\"},\"plugins\":[]}");
    Json& list = field(j, "plugins", Json::Arr); std::erase_if(list.items, [](auto& p) { return p["name"].text == "pitstop"; });
    list.items.push_back(Json::parse("{\"name\":\"pitstop\",\"source\":{\"source\":\"local\",\"path\":\"./.codex/plugins/pitstop\"},\"policy\":{\"installation\":\"AVAILABLE\",\"authentication\":\"ON_INSTALL\"},\"category\":\"Developer Tools\"}"));
    write_file(market, to_text(j, 2) + "\n");
    printf("pitstop: the plugin is ready in %s\nNow restart the ChatGPT app, open Plugins, and install Pitstop. Then run `pitstop galaxy` in a project and open the file it makes\n", dir.string().c_str()); return 0;
}
