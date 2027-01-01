/* inflate: raw deflate, zlib and gzip out of memory. cut streams keep what they gave. */
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ur {
namespace detail {

struct Huff {
    uint16_t fast[1 << 10];
    uint16_t cnt[16];
    uint16_t sym[288];
};

inline bool huffBuild(Huff& h, const uint8_t* len, int n, bool lone) {
    uint16_t offs[16];
    std::memset(h.cnt, 0, sizeof h.cnt); std::memset(h.fast, 0, sizeof h.fast);
    for (int i = 0; i < n; i++) h.cnt[len[i]]++;
    h.cnt[0] = 0;
    int left = 1, tot = 0, mx = 0;
    for (int l = 1; l < 16; l++) {
        left <<= 1; left -= h.cnt[l]; tot += h.cnt[l];
        if (h.cnt[l]) mx = l;
        if (left < 0) return false;
    }
    if (left > 0 && tot && !(lone && mx == 1)) return false;
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = uint16_t(offs[l] + h.cnt[l]);
    for (int i = 0; i < n; i++) if (len[i]) h.sym[offs[len[i]]++] = uint16_t(i);
    unsigned code = 0, k = 0;
    for (int l = 1; l <= 10; l++, code <<= 1)
        for (unsigned j = 0; j < h.cnt[l]; j++, k++, code++) {
            unsigned r = 0;
            for (int b = 0; b < l; b++) r |= ((code >> b) & 1) << (l - 1 - b);
            for (; r < 1024; r += 1u << l) h.fast[r] = uint16_t(h.sym[k] << 4 | l);
        }
    return true;
}

inline int huffDec(const Huff& h, uint32_t v, int& n) {
    unsigned e = h.fast[v & 1023];
    if (e) { n = e & 15; return int(e >> 4); }
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l < 16; l++) {
        code |= (v >> (l - 1)) & 1;
        int c = h.cnt[l];
        if (code - c < first) { n = l; return h.sym[idx + code - first]; }
        idx += c; first = (first + c) << 1; code <<= 1;
    }
    return -1;
}

struct Bits {
    const uint8_t* d; std::size_t n, p = 0; uint64_t b = 0; int c = 0;
    void fill() {
        if (p + 8 <= n) while (c <= 56) { b |= uint64_t(d[p++]) << c; c += 8; }
        else while (c <= 56) { b |= uint64_t(p < n ? d[p] : 0) << c; p++; c += 8; }
    }
    uint32_t peek(int k) const { return uint32_t(b & ((uint64_t(1) << k) - 1)); }
    void drop(int k) { b >>= k; c -= k; }
    uint32_t get(int k) { fill(); uint32_t v = peek(k); drop(k); return v; }
    std::size_t used() const { return p * 8 - std::size_t(c); }
    bool over() const { return used() > n * 8; }
};

enum St { Run, Done, Cut, Cap, Err };

struct Fixed {
    Huff l, d;
    Fixed() {
        uint8_t v[288];
        std::memset(v, 8, 144); std::memset(v + 144, 9, 112); std::memset(v + 256, 7, 24); std::memset(v + 280, 8, 8);
        huffBuild(l, v, 288, false);
        std::memset(v, 5, 32);
        huffBuild(d, v, 32, false);
    }
};

inline St inflateCore(const uint8_t* d, std::size_t n, std::string& out, std::size_t cap, std::size_t& used) {
    static const uint16_t lb[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t  le[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t db[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t  de[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const uint8_t  ord[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    static const Fixed fx;
    Huff dl, dd;
    Bits s{d, n};
    std::size_t o = 0;
    out.clear();
    auto room = [&](std::size_t k) {
        if (o + k > out.size()) out.resize(std::min(cap, std::max(o + k, out.size() * 2 + 1024)));
    };
    St st = Run;
    bool last = false;
    while (st == Run && !last) {
        uint32_t h = s.get(3);
        if (s.over()) { st = Cut; break; }
        last = h & 1;
        const Huff *lt = &fx.l, *dt = &fx.d;
        if ((h >> 1) == 0) {
            s.drop(s.c & 7);
            std::size_t q = s.used() >> 3;
            s.p = q; s.b = 0; s.c = 0;
            if (q + 4 > n) { st = Cut; break; }
            unsigned len = d[q] | d[q + 1] << 8, nl = d[q + 2] | d[q + 3] << 8;
            if (len != (~nl & 0xFFFF)) { st = Err; break; }
            q += 4;
            std::size_t k = std::min<std::size_t>({len, n - q, cap - o});
            room(k); std::memcpy(&out[o], d + q, k); o += k; q += k; s.p = q;
            if (k < len) st = o == cap ? Cap : Cut;
            continue;
        }
        if ((h >> 1) == 3) { st = Err; break; }
        if ((h >> 1) == 2) {
            uint8_t v[320], cl[19] = {};
            unsigned hl = s.get(5) + 257, hd = s.get(5) + 1, hc = s.get(4) + 4;
            if (hl > 286 || hd > 30) { st = Err; break; }
            for (unsigned i = 0; i < hc; i++) cl[ord[i]] = uint8_t(s.get(3));
            if (s.over()) { st = Cut; break; }
            if (!huffBuild(dl, cl, 19, false)) { st = Err; break; }
            unsigned i = 0;
            while (i < hl + hd) {
                s.fill();
                int k, y = huffDec(dl, s.peek(15), k);
                if (y < 0) { st = Err; break; }
                s.drop(k);
                if (y < 16) { v[i++] = uint8_t(y); continue; }
                unsigned r; uint8_t x = 0;
                if (y == 16) { if (!i) { st = Err; break; } x = v[i - 1]; r = 3 + s.get(2); }
                else if (y == 17) r = 3 + s.get(3);
                else r = 11 + s.get(7);
                if (i + r > hl + hd) { st = Err; break; }
                while (r--) v[i++] = x;
            }
            if (s.over()) { st = Cut; break; }
            if (st != Run) break;
            if (!v[256] || !huffBuild(dl, v, int(hl), true) || !huffBuild(dd, v + hl, int(hd), true)) { st = Err; break; }
            lt = &dl; dt = &dd;
        }
        for (;;) {
            s.fill();
            int k, y = huffDec(*lt, s.peek(15), k);
            if (y < 0) { st = Err; break; }
            s.drop(k);
            if (y < 256) {
                if (s.over()) { st = Cut; break; }
                if (o == cap) { st = Cap; break; }
                room(1); out[o++] = char(y);
                continue;
            }
            if (y == 256) { if (s.over()) st = Cut; break; }
            if (y > 285) { st = Err; break; }
            y -= 257;
            std::size_t len = lb[y] + s.peek(le[y]); s.drop(le[y]);
            int z = huffDec(*dt, s.peek(15), k);
            if (z < 0 || z > 29) { st = s.over() ? Cut : Err; break; }
            s.drop(k);
            std::size_t dist = db[z] + s.peek(de[z]); s.drop(de[z]);
            if (s.over()) { st = Cut; break; }
            if (dist > o) { st = Err; break; }
            if (o == cap) { st = Cap; break; }
            if (len > cap - o) { len = cap - o; st = Cap; }
            room(len);
            char* w = &out[o]; const char* r = w - dist;
            if (dist >= len) std::memcpy(w, r, len);
            else for (std::size_t j = 0; j < len; j++) w[j] = r[j];
            o += len;
            if (st != Run) break;
        }
        if (st == Err && s.used() + 16 > n * 8) st = Cut;
    }
    if (st == Run) st = Done;
    out.resize(o);
    used = std::min(n, (s.used() + 7) >> 3);
    return st;
}

inline std::size_t wrapHdr(const uint8_t* d, std::size_t n, std::size_t& trail) {
    if (n >= 2 && (d[0] & 15) == 8 && (d[0] >> 4) <= 7 && !(d[1] & 0x20) && (d[0] * 256u + d[1]) % 31 == 0) { trail = 4; return 2; }
    if (n < 10 || d[0] != 0x1F || d[1] != 0x8B || d[2] != 8 || (d[3] & 0xE0)) return 0;
    trail = 8;
    std::size_t p = 10; uint8_t f = d[3];
    if (f & 4) { if (p + 2 > n) return 0; p += 2 + (d[p] | d[p + 1] << 8); }
    for (int b : {8, 16}) if (f & b) {
        while (p < n && d[p]) p++;
        if (p++ >= n) return 0;
    }
    if (f & 2) p += 2;
    return p < n ? p : 0;
}

inline uint32_t adler32(const std::string& s) {
    uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < s.size();) {
        for (std::size_t e = std::min(s.size(), i + 5552); i < e; i++) { a += uint8_t(s[i]); b += a; }
        a %= 65521; b %= 65521;
    }
    return b << 16 | a;
}

inline uint32_t crc32(const std::string& s) {
    static const struct T { uint32_t t[256]; T() { for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1))); t[i] = c; } } } tb;
    uint32_t c = ~0u;
    for (char x : s) c = tb.t[(c ^ uint8_t(x)) & 255] ^ c >> 8;
    return ~c;
}

inline St inflateWrapped(const uint8_t* d, std::size_t n, std::string& out, std::size_t cap, std::size_t& used, bool* sum = nullptr) {
    std::size_t t = 0, h = wrapHdr(d, n, t);
    out.clear(); used = 0;
    if (sum) *sum = false;
    if (!h) return Err;
    St st = inflateCore(d + h, n - h, out, cap, used);
    used += h;
    if (st != Done) return st;
    if (sum && used + t <= n) {
        const uint8_t* q = d + used;
        *sum = t == 4 ? (uint32_t(q[0]) << 24 | q[1] << 16 | q[2] << 8 | q[3]) == adler32(out)
                      : (q[0] | q[1] << 8 | q[2] << 16 | uint32_t(q[3]) << 24) == crc32(out) &&
                        (q[4] | q[5] << 8 | q[6] << 16 | uint32_t(q[7]) << 24) == uint32_t(out.size());
    }
    used = std::min(n, used + t);
    return st;
}

}  // namespace detail

inline bool inflateRaw(const uint8_t* d, std::size_t n, std::string& out, std::size_t cap, bool* complete, std::size_t* consumed) {
    std::size_t u = 0;
    detail::St st = detail::inflateCore(d, n, out, cap, u);
    if (complete) *complete = st == detail::Done;
    if (consumed) *consumed = u;
    return st == detail::Done || !out.empty();
}

inline bool inflateStream(const uint8_t* d, std::size_t n, std::string& out, std::size_t cap = 4u << 20,
                          bool* complete = nullptr, std::size_t* consumed = nullptr) {
    std::size_t u = 0;
    detail::St st = detail::inflateWrapped(d, n, out, cap, u);
    if (complete) *complete = st == detail::Done;
    if (consumed) *consumed = u;
    return st == detail::Done || !out.empty();
}

inline std::vector<std::size_t> findStreamHeaders(const uint8_t* d, std::size_t n, std::size_t maxHits = 64) {
    std::vector<std::size_t> r;
    if (n < 3) return r;
    std::string t;
    auto next = [&](uint8_t v, std::size_t from) -> std::size_t {
        if (from + 3 > n) return n;
        auto* p = static_cast<const uint8_t*>(std::memchr(d + from, v, n - 2 - from));
        return p ? std::size_t(p - d) : n;
    };
    /* gzip 1F 8B 08, zlib 78 xx (32 KiB window, the one everybody uses) */
    for (std::size_t z = next(0x78, 0), g = next(0x1F, 0); ;) {
        const std::size_t i = std::min(z, g);
        if (i >= n) break;
        if (i == z) z = next(0x78, i + 1); else g = next(0x1F, i + 1);
        const unsigned w = unsigned(d[i]) << 8 | d[i + 1], bt = d[i + 2] >> 1 & 3;
        if (d[i] == 0x1F) { if (d[i + 1] != 0x8B || d[i + 2] != 8) continue; }
        else if ((d[i + 1] & 0x20) || w % 31 || bt == 3 ||
                 (!bt && (i + 7 > n || (d[i + 3] ^ d[i + 5]) != 0xFF || (d[i + 4] ^ d[i + 6]) != 0xFF))) continue;
        std::size_t u; bool ok;
        detail::St st = detail::inflateWrapped(d + i, n - i, t, 2048, u, &ok);
        if (ok || t.size() == 2048 || (st == detail::Cut && !t.empty())) { r.push_back(i); if (r.size() >= maxHits) break; }
    }
    return r;
}

}  // namespace ur
