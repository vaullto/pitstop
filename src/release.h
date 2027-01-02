// The files that customers get. What works on the computer that built them can still fail on every other one, or
// carry something out that nobody meant to give away.
#pragma once
#include "image.h"

struct Shipped { string what; bool stops; };       // stops: not fit to be sent out

// Libraries that are part of Windows.
inline bool of_windows(string n) {
    n = lower(n); if (n.starts_with("api-ms-win-") || n.starts_with("ext-ms-")) return true; if (size_t d = n.rfind('.'); d != n.npos) n.resize(d);
    static const std::set<string> x = {"kernel32", "user32", "gdi32", "gdi32full", "advapi32", "shell32", "ole32", "oleaut32", "ws2_32", "wsock32", "d3d9", "d3d10", "d3d10_1", "d3d11", "d3d12", "dxgi", "dxva2", "dwmapi", "dwrite", "d2d1", "dcomp", "winmm", "comctl32", "comdlg32", "version", "setupapi", "hid", "crypt32", "bcrypt", "bcryptprimitives", "ncrypt", "ntdll", "msvcrt", "ucrtbase", "opengl32", "glu32", "imm32", "shlwapi", "dbghelp", "psapi", "iphlpapi", "winhttp", "wininet", "mf", "mfplat", "mfreadwrite", "mfuuid", "mfcore", "avrt", "xinput1_4", "xinput9_1_0", "dsound", "dinput8", "windowscodecs", "uxtheme", "userenv", "wtsapi32", "powrprof", "cfgmgr32", "secur32", "netapi32", "rpcrt4", "propsys", "gdiplus", "wlanapi", "bthprops", "d3dcompiler_47", "xaudio2_8", "xaudio2_9", "msimg32", "wintrust", "normaliz", "mswsock", "dnsapi", "urlmon", "oleacc", "cabinet", "msi", "usp10", "winspool", "mpr", "credui", "mscoree", "shcore", "ksuser", "mmdevapi", "audioses", "combase", "runtimeobject", "coremessaging", "sensapi", "rstrtmgr", "pdh", "wer", "taskschd", "virtdisk", "fltlib", "avicap32", "msvfw32", "avifil32", "evr", "quartz", "winusb", "bluetoothapis", "ntmarta", "authz", "esent", "odbc32", "activeds", "wldap32", "winscard", "cryptui", "cryptbase", "sspicli", "samcli", "srvcli", "profapi", "hlink", "htmlhelp", "msacm32", "dwmcore", "inkobjcore", "dxcore", "directml", "imagehlp", "devobj", "newdev", "slc", "sfc", "tdh", "wevtapi", "webservices", "websocket", "fwpuclnt", "icmp", "kernelbase", "win32u", "sechost", "windows.storage"}; return x.count(n) > 0;
}
inline bool debug_runtime(const string& name) { string n = lower(name); return n == "ucrtbased.dll" || ((n.starts_with("vcruntime") || n.starts_with("msvcp") || n.starts_with("msvcr") || n.starts_with("concrt") || n.starts_with("mfc") || n.starts_with("vcomp")) && (n.ends_with("d.dll") || has(n, "d_"))); }
inline bool visual_runtime(const string& name) { string n = lower(name); return !debug_runtime(n) && (n.starts_with("vcruntime") || n.starts_with("msvcp1") || n.starts_with("msvcr1") || n.starts_with("concrt") || n.starts_with("vcomp") || n.starts_with("mfc1")); }

// Keys that open an account, as they look in the services that hand them out.
inline string secret_in(const string& d) {
    struct Kind { const char *start, *what; size_t least; }; static const Kind kinds[] = {{"sk-ant-", "an Anthropic key", 40}, {"sk-proj-", "an OpenAI key", 40}, {"AKIA", "an Amazon key", 20}, {"ghp_", "a GitHub token", 40}, {"github_pat_", "a GitHub token", 60}, {"AIza", "a Google key", 39}, {"xoxb-", "a Slack token", 40}, {"sk_live_", "a Stripe key", 30}, {"-----BEGIN PRIVATE KEY", "a private key", 20}, {"-----BEGIN RSA PRIVATE KEY", "a private key", 20}, {"discord.com/api/webhooks/", "a Discord webhook", 60}, {"api.telegram.org/bot", "a Telegram bot", 50}};
    auto good = [](char c) { return isalnum((unsigned char)c) || strchr("-_/.:", c); };
    for (auto& k : kinds) for (bool wide : {false, true}) {
        string w; for (const char* p = k.start; *p; p++) { w += *p; if (wide) w += '\0'; } size_t step = wide ? 2 : 1;
        for (size_t p = d.find(w); p != d.npos; p = d.find(w, p + 1)) { if (k.start[0] == '-') return k.what; string s; for (size_t i = p; i < d.size() && s.size() < 200 && d[i] && good(d[i]) && (!wide || (i + 1 < d.size() && !d[i + 1])); i += step) s += d[i]; if (s.size() >= k.least && std::count_if(s.begin(), s.end(), [](unsigned char c) { return isdigit(c); }) > 2) return string(k.what) + " (" + s.substr(0, strlen(k.start) + 4) + "...)"; }
    }
    return "";
}
inline bool holds(const string& d, const string& w) { if (w.size() < 6) return false; if (has(d, w)) return true; string wide; for (char c : w) { wide += c; wide += '\0'; } return has(d, wide); }

// All that can be told from the files themselves. folder: where the program was built, whose name should stay there.
inline vector<Shipped> look_at(const vector<fs::path>& files, const fs::path& folder) {
    vector<Shipped> v; std::error_code ec; std::map<string, std::set<string>> who; std::set<string> beside; std::map<fs::path, int> bits; auto name = [](const fs::path& p) { return p.filename().string(); };
    for (auto& f : files) for (fs::directory_iterator i(f.parent_path(), ec), e; !ec && i != e; i.increment(ec)) beside.insert(lower(i->path().filename().string()));
    std::set<string> unsigned_, runtime; 
    for (auto& f : files) {
        string d = read_file(f); Image m(d); if (d.empty()) { v.push_back({name(f) + " is empty", true}); continue; }
        if (m.ok) {
            bits[f] = m.bits(); bool dbg = false; for (auto& n : m.needs()) { if (debug_runtime(n)) { if (!dbg) v.push_back({name(f) + " needs " + n + ", which only exists where Visual Studio is installed. Build it as Release", true}); dbg = true; } else if (beside.count(lower(n)) || of_windows(n)) {} else if (visual_runtime(n)) runtime.insert(name(f)); else who[n].insert(name(f)); }
            if (!m.is_signed() && !m.library()) unsigned_.insert(name(f));
            string pdb = slashes(m.debug_file()); string home = slashes(user_folder()); if (!pdb.empty() && !home.empty() && lower(pdb).starts_with(lower(home) + "/")) v.push_back({name(f) + " shows a folder of this computer to everybody: " + m.debug_file() + ". The linker option /PDBALTPATH:%_PDB% removes it", false});
        }
        if (string s = secret_in(d); !s.empty()) v.push_back({name(f) + " holds " + s + ". Anybody who has the file can read it", true});
        string at = folder.string(); if (!folder.empty() && (holds(d, at) || holds(d, slashes(at))) && !(m.ok && has(slashes(m.debug_file()), slashes(at)))) v.push_back({name(f) + " holds paths of this computer, such as " + at + ". They come from __FILE__, assert or [CallerFilePath]", false});
    }
    for (auto& [n, f] : who) { string o; for (auto& x : f) o += (o.empty() ? "" : ", ") + x; v.push_back({o + (f.size() > 1 ? " need " : " needs ") + n + ", which is not beside " + (f.size() > 1 ? "them" : "it"), true}); }
    for (auto& [f, b] : bits) for (auto& [g, c] : bits) if (f.parent_path() == g.parent_path() && b == 64 && c == 32 && lower(f.extension().string()) == ".exe" && lower(g.extension().string()) == ".dll") v.push_back({name(f) + " is 64-bit and cannot load " + name(g) + ", which is 32-bit", true});
    if (!runtime.empty()) { string o; for (auto& x : runtime) o += (o.empty() ? "" : ", ") + x; v.push_back({o + (runtime.size() > 1 ? " need" : " needs") + " the Visual C++ runtime, which not every computer has. Build with /MT, or install vc_redist together with the program", false}); }
    std::set<string> extra; for (auto& f : files) for (fs::directory_iterator i(f.parent_path(), ec), e; !ec && i != e; i.increment(ec)) { string x = lower(i->path().extension().string()); if (x == ".pdb" || x == ".map" || x == ".ilk" || x == ".exp") extra.insert(name(i->path())); }
    if (!extra.empty()) { string o; size_t k = 0; for (auto& x : extra) { if (k++ == 4) { o += " and " + std::to_string(extra.size() - 4) + " more"; break; } o += (k > 1 ? ", " : "") + x; } v.push_back({"beside the program lies what helps to take it apart: " + o + ". Do not send that out", false}); }
    if (!unsigned_.empty()) { string o; for (auto& x : unsigned_) o += (o.empty() ? "" : ", ") + x; v.push_back({o + (unsigned_.size() > 1 ? " are" : " is") + " not signed, so Windows warns whoever opens " + (unsigned_.size() > 1 ? "them" : "it"), false}); }
    std::stable_sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.stops > b.stops; }); return v;
}
