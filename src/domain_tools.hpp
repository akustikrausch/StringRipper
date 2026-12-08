/* hosts: punycode (rfc 3492) and registrable domain per the public suffix list */
#pragma once

#include "psl_data.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace ur {

namespace pny {
constexpr uint32_t B = 36, TMIN = 1, TMAX = 26, SKEW = 38, DAMP = 700, BIAS = 72, N0 = 128;

inline uint32_t adapt(uint32_t d, uint32_t n, bool first) {
    d = first ? d / DAMP : d >> 1;
    d += d / n;
    uint32_t k = 0;
    for (; d > ((B - TMIN) * TMAX) / 2; k += B) d /= B - TMIN;
    return k + (B - TMIN + 1) * d / (d + SKEW);
}

inline bool utf8(std::string_view s, std::vector<uint32_t>& o) {
    for (std::size_t i = 0; i < s.size();) {
        uint32_t c = uint8_t(s[i]);
        int n = c < 0x80 ? 0 : c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : -1;
        if (n < 0 || i + n + 1 > s.size()) return false;
        if (n) c &= 0x3F >> n;
        for (int j = 1; j <= n; ++j) {
            uint8_t b = uint8_t(s[i + j]);
            if ((b & 0xC0) != 0x80) return false;
            c = c << 6 | (b & 0x3F);
        }
        if ((n == 2 && c < 0x800) || (n == 3 && (c < 0x10000 || c > 0x10FFFF)) || (c >= 0xD800 && c <= 0xDFFF)) return false;
        o.push_back(c); i += n + 1;
    }
    return true;
}

inline void put8(std::string& o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
}

inline bool decode(std::string_view s, std::string& out) {
    std::vector<uint32_t> o;
    std::size_t b = s.rfind('-'), i0 = 0;
    if (b != std::string_view::npos) {
        for (std::size_t j = 0; j < b; ++j) { if (uint8_t(s[j]) >= 0x80) return false; o.push_back(uint8_t(s[j])); }
        i0 = b + 1;
    }
    uint32_t n = N0, bias = BIAS, i = 0;
    for (std::size_t p = i0; p < s.size();) {
        uint32_t old = i, w = 1;
        for (uint32_t k = B;; k += B) {
            if (p >= s.size()) return false;
            char c = s[p++];
            uint32_t d = c >= '0' && c <= '9' ? c - 22 : c >= 'a' && c <= 'z' ? c - 'a' : c >= 'A' && c <= 'Z' ? c - 'A' : B;
            if (d >= B || d > (UINT32_MAX - i) / w) return false;
            i += d * w;
            uint32_t t = k <= bias ? TMIN : k >= bias + TMAX ? TMAX : k - bias;
            if (d < t) break;
            if (w > UINT32_MAX / (B - t)) return false;
            w *= B - t;
        }
        uint32_t len = uint32_t(o.size()) + 1;
        bias = adapt(i - old, len, old == 0);
        if (i / len > 0x10FFFF - n) return false;
        n += i / len; i %= len;
        if (n < 0xA0 || n > 0x10FFFF || (n >= 0xD800 && n <= 0xDFFF)) return false;
        o.insert(o.begin() + i++, n);
    }
    bool wide = false;
    for (uint32_t c : o) wide |= c >= 0x80;
    if (!wide) return false;
    for (uint32_t c : o) put8(out, c);
    return true;
}

inline bool encode(std::string_view s, std::string& out) {
    std::vector<uint32_t> in;
    if (!utf8(s, in)) return false;
    std::string o;
    for (uint32_t c : in) if (c < 0x80) o += char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    uint32_t h = uint32_t(o.size()), b = h, n = N0, bias = BIAS, d = 0;
    if (b) o += '-';
    while (h < in.size()) {
        uint32_t m = UINT32_MAX;
        for (uint32_t c : in) if (c >= n && c < m) m = c;
        d += (m - n) * (h + 1); n = m;
        for (uint32_t c : in) {
            if (c < n) ++d;
            if (c != n) continue;
            uint32_t q = d;
            for (uint32_t k = B;; k += B) {
                uint32_t t = k <= bias ? TMIN : k >= bias + TMAX ? TMAX : k - bias;
                if (q < t) break;
                uint32_t v = t + (q - t) % (B - t);
                o += char(v < 26 ? 'a' + v : '0' + v - 26);
                q = (q - t) / (B - t);
            }
            o += char(q < 26 ? 'a' + q : '0' + q - 26);
            bias = adapt(d, h + 1, h == b); d = 0; ++h;
        }
        ++d; ++n;
    }
    out += "xn--"; out += o;
    return true;
}

template <class F> std::string mapLabels(const std::string& host, F f) {
    std::string out;
    for (std::size_t p = 0;;) {
        std::size_t e = host.find('.', p);
        std::string_view l(host.data() + p, (e == std::string::npos ? host.size() : e) - p);
        std::size_t n = out.size();
        if (!f(l, out)) { out.resize(n); out += l; }
        if (e == std::string::npos) return out;
        out += '.'; p = e + 1;
    }
}
}

inline std::string punycodeDecodeHost(const std::string& host) {
    return pny::mapLabels(host, [](std::string_view l, std::string& o) {
        return l.size() > 4 && (l[0] | 32) == 'x' && (l[1] | 32) == 'n' && l[2] == '-' && l[3] == '-' && pny::decode(l.substr(4), o);
    });
}

inline std::string punycodeEncodeHost(const std::string& host) {
    return pny::mapLabels(host, [](std::string_view l, std::string& o) {
        for (char c : l) if (uint8_t(c) >= 0x80) return pny::encode(l, o);
        return false;
    });
}

inline const std::unordered_set<std::string_view>& pslRules() {
    static const std::unordered_set<std::string_view> set = [] {
        std::unordered_set<std::string_view> s;
        s.reserve(16384);
        for (const char* c : kPsl)
            for (const char* e; *c; c = e + 1) {
                for (e = c; *e != '\n'; ++e) {}
                s.emplace(c, std::size_t(e - c));
            }
        return s;
    }();
    return set;
}

inline std::string registrableDomain(const std::string& in) {
    std::string h;
    for (char c : in) h += char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    if (!h.empty() && h[0] == '[') { std::size_t e = h.find(']'); return e == std::string::npos ? h : h.substr(0, e + 1); }
    std::size_t colon = h.find(':');
    if (colon != std::string::npos) {
        if (h.find(':', colon + 1) != std::string::npos) return h;
        h.resize(colon);
    }
    if (!h.empty() && h.back() == '.') h.pop_back();
    bool ip = !h.empty();
    int dots = 0;
    for (char c : h) { ip &= (c >= '0' && c <= '9') || c == '.'; dots += c == '.'; }
    if (ip && dots == 3) return h;
    bool wide = false;
    for (char c : h) wide |= uint8_t(c) >= 0x80;
    const std::string a = wide ? punycodeEncodeHost(h) : h;
    std::vector<std::size_t> pos{0};
    for (std::size_t i = 0; i < a.size(); ++i) if (a[i] == '.') pos.push_back(i + 1);
    const std::size_t n = pos.size();
    for (std::size_t i = 0; i < n; ++i) if ((i + 1 < n ? pos[i + 1] - 1 : a.size()) == pos[i]) return h;
    const auto& R = pslRules();
    std::string k;
    auto has = [&](const char* pre, std::size_t i) {
        k = pre; k.append(a, pos[i], std::string::npos);
        return R.count(k) > 0;
    };
    std::size_t ps = n - 1;
    bool hit = false;
    for (std::size_t i = 0; i < n && !hit; ++i)
        if (has("!", i)) { ps = i + 1; hit = true; }
    for (std::size_t i = 0; i < n && !hit; ++i)
        if (has("", i)) { ps = i; hit = true; }
        else if (i + 1 < n && has("*.", i + 1)) { ps = i; hit = true; }
    if (ps == 0 || ps >= n) return h;
    std::size_t lab = n - ps + 1, p = h.size();
    for (std::size_t c = 0; c < lab; ++c)
        if ((p = h.rfind('.', p - 1)) == std::string::npos) return h;
    return h.substr(p + 1);
}

}
