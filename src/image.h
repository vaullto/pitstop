// Windows programs and libraries, looked at from the outside.
#pragma once
#include "util.h"

// The bytes of a Windows program or library. Everything that looks for something in one goes through here.
struct Image {
    string& d; size_t pe = 0, opt = 0, dirs = 0, sections = 0; int count = 0; bool ok = false, wide = false;
    explicit Image(string& bytes) : d(bytes) {
        if (d.size() < 0x100 || d[0] != 'M' || d[1] != 'Z') return; pe = u32(0x3c); if (pe + 0x100 > d.size() || d.compare(pe, 4, string("PE\0\0", 4)) != 0) return;
        count = u16(pe + 6); opt = pe + 24; wide = u16(opt) == 0x20b; dirs = opt + (wide ? 112 : 96); sections = opt + u16(pe + 20); ok = sections + (size_t)count * 40 <= d.size();
    }
    uint32_t u32(size_t at) const { uint32_t v = 0; if (at + 4 <= d.size()) memcpy(&v, d.data() + at, 4); return v; }
    uint16_t u16(size_t at) const { uint16_t v = 0; if (at + 2 <= d.size()) memcpy(&v, d.data() + at, 2); return v; }
    size_t place(uint32_t rva) const { for (int i = 0; i < count; i++) { size_t s = sections + (size_t)i * 40; uint32_t a = u32(s + 12), n = std::max(u32(s + 8), u32(s + 16)); if (rva >= a && rva < a + n) return rva - a + u32(s + 20); } return string::npos; }
    std::pair<size_t, uint32_t> directory(int i) const { uint32_t rva = u32(dirs + (size_t)i * 8), n = u32(dirs + (size_t)i * 8 + 4); return {rva ? place(rva) : string::npos, n}; }
    void wipe(size_t at, size_t n) { if (at < d.size()) memset(d.data() + at, 0, std::min(n, d.size() - at)); }
    string word(size_t at) const { string s; while (at < d.size() && d[at] && s.size() < 300) s += d[at++]; return s; }
    bool managed() const { return ok && directory(14).first != string::npos && directory(14).second; }
    bool library() const { return ok && u16(pe + 22) & 0x2000; }
    bool is_signed() const { return ok && u32(dirs + 32) && u32(dirs + 36); }
    int bits() const { uint16_t m = u16(pe + 4); return m == 0x8664 || m == 0xaa64 ? 64 : m == 0x14c ? 32 : 0; }
    // The libraries that Windows has to find before the program starts.
    vector<string> needs() const { vector<string> v; auto [at, n] = directory(1); if (at == string::npos || !ok) return v; for (; at + 20 <= d.size() && u32(at + 12); at += 20) if (size_t p = place(u32(at + 12)); p != string::npos) v.push_back(word(p)); return v; }
    // Where the linker put the debug file, as it is written inside.
    string debug_file() const { auto [at, n] = directory(6); if (!ok || at == string::npos) return ""; for (uint32_t i = 0; i + 28 <= n; i += 28) if (u32(at + i + 12) == 2) if (size_t p = u32(at + i + 24); d.compare(p, 4, "RSDS") == 0) return word(p + 24); return ""; }
};
// A library compiled anew from the same code differs only in marks that no program looks at: when and from which
// files it was made, and an identity drawn from that. Without them, a changed comment changes nothing.
inline string without_marks(string d) {
    Image m(d); if (!m.ok) return d; m.wipe(m.pe + 8, 4); m.wipe(m.opt + 64, 4);
    if (auto [at, n] = m.directory(6); at != d.npos) { for (uint32_t i = 0; i + 28 <= n; i += 28) m.wipe(m.u32(at + i + 24), m.u32(at + i + 16)); m.wipe(at, n); }
    if (auto [cli, n] = m.directory(14); cli != d.npos && n) {
        if (uint32_t sig = m.u32(cli + 32), len = m.u32(cli + 36); sig && len) if (size_t at = m.place(sig); at != d.npos) m.wipe(at, len);
        size_t meta = m.place(m.u32(cli + 8)); if (meta == d.npos || m.u32(meta) != 0x424a5342) return d; size_t p = meta + 16 + m.u32(meta + 12); int streams = m.u16(p + 2); p += 4;
        for (int i = 0; i < streams && p + 8 < d.size(); i++) { uint32_t off = m.u32(p), size = m.u32(p + 4); string name = m.word(p + 8); if (name == "#GUID") m.wipe(meta + off, size); p += 8 + (name.size() + 4) / 4 * 4; }
    }
    return d;
}
