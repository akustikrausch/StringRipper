/* jwt reader: header and claims out of text, read only, signature never checked */
#pragma once

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ur {

struct Jwt {
    std::string raw, header, payload;
    std::string alg, typ, iss, sub, aud, jti;
    int64_t iat = 0, nbf = 0, exp = 0;
    bool hasIat = false, hasNbf = false, hasExp = false;
};

inline std::string base64UrlDecode(const std::string& s, bool* ok = nullptr) {
    std::string out;
    std::size_t n = s.size();
    while (n && s[n - 1] == '=') --n;
    bool good = (n & 3) != 1 && s.size() - n < 3;
    uint32_t acc = 0; int bits = 0;
    for (std::size_t i = 0; i < n && good; ++i) {
        char c = s[i];
        int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 :
                c == '-' || c == '+' ? 62 : c == '_' || c == '/' ? 63 : -1;
        if (v < 0) { good = false; break; }
        acc = acc << 6 | uint32_t(v); bits += 6;
        if (bits >= 8) { bits -= 8; out += char(acc >> bits & 255); }
    }
    if (ok) *ok = good;
    return good ? out : std::string();
}

/*--- json ---*/
struct Json {
    char t = 0;
    std::string s;
    double n = 0;
    std::vector<Json> a;
    std::vector<std::pair<std::string, Json>> o;
};

struct JsonReader {
    const std::string& s;
    std::size_t p = 0;
    int depth = 0;

    void ws() { while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) ++p; }
    bool lit(const char* w) {
        std::size_t i = 0;
        for (; w[i]; ++i) if (p + i >= s.size() || s[p + i] != w[i]) return false;
        p += i; return true;
    }
    static void put8(std::string& o, uint32_t c) {
        if (c < 0x80) o += char(c);
        else if (c < 0x800) { o += char(0xC0 | c >> 6); o += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += char(0xE0 | c >> 12); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
        else { o += char(0xF0 | c >> 18); o += char(0x80 | (c >> 12 & 63)); o += char(0x80 | (c >> 6 & 63)); o += char(0x80 | (c & 63)); }
    }
    bool hex4(uint32_t& v) {
        if (p + 4 > s.size()) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s[p++];
            int d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1;
            if (d < 0) return false;
            v = v << 4 | uint32_t(d);
        }
        return true;
    }
    bool str(std::string& o) {
        if (p >= s.size() || s[p] != '"') return false;
        for (++p; p < s.size();) {
            char c = s[p++];
            if (c == '"') return true;
            if (uint8_t(c) < 0x20) return false;
            if (c != '\\') { o += c; continue; }
            if (p >= s.size()) return false;
            switch (c = s[p++]) {
                case '"': case '\\': case '/': o += c; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    uint32_t u, l;
                    if (!hex4(u)) return false;
                    if (u >= 0xD800 && u < 0xDC00 && p + 1 < s.size() && s[p] == '\\' && s[p + 1] == 'u') {
                        std::size_t q = p; p += 2;
                        if (!hex4(l)) return false;
                        if (l >= 0xDC00 && l < 0xE000) u = 0x10000 + ((u - 0xD800) << 10) + (l - 0xDC00);
                        else p = q;
                    }
                    put8(o, u >= 0xD800 && u < 0xE000 ? 0xFFFD : u);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }
    bool num(double& v) {
        std::size_t b = p;
        auto dig = [&] { std::size_t q = p; while (p < s.size() && s[p] >= '0' && s[p] <= '9') ++p; return p > q; };
        if (p < s.size() && s[p] == '-') ++p;
        if (p < s.size() && s[p] == '0') ++p;
        else if (!dig()) return false;
        if (p < s.size() && s[p] == '.') { ++p; if (!dig()) return false; }
        if (p < s.size() && (s[p] | 32) == 'e') {
            ++p;
            if (p < s.size() && (s[p] == '+' || s[p] == '-')) ++p;
            if (!dig()) return false;
        }
        v = 0;
        std::from_chars(s.data() + b, s.data() + p, v);
        return true;
    }
    bool val(Json& j) {
        ws();
        if (p >= s.size() || depth > 64) return false;
        char c = s[p];
        if (c == '{') {
            j.t = 'o'; ++p; ++depth; ws();
            if (p < s.size() && s[p] == '}') { ++p; --depth; return true; }
            for (;;) {
                ws();
                std::pair<std::string, Json> kv;
                if (!str(kv.first)) return false;
                ws();
                if (p >= s.size() || s[p++] != ':' || !val(kv.second)) return false;
                j.o.push_back(std::move(kv));
                ws();
                if (p >= s.size()) return false;
                if (s[p] == ',') { ++p; continue; }
                if (s[p++] != '}') return false;
                --depth; return true;
            }
        }
        if (c == '[') {
            j.t = 'a'; ++p; ++depth; ws();
            if (p < s.size() && s[p] == ']') { ++p; --depth; return true; }
            for (;;) {
                j.a.emplace_back();
                if (!val(j.a.back())) return false;
                ws();
                if (p >= s.size()) return false;
                if (s[p] == ',') { ++p; continue; }
                if (s[p++] != ']') return false;
                --depth; return true;
            }
        }
        if (c == '"') { j.t = 's'; return str(j.s); }
        if (lit("true")) { j.t = 't'; return true; }
        if (lit("false")) { j.t = 'f'; return true; }
        if (lit("null")) { j.t = 'z'; return true; }
        j.t = 'n';
        return num(j.n);
    }
    bool doc(Json& j) { if (!val(j)) return false; ws(); return p == s.size(); }
};

inline std::string prettyJson(const std::string& json) {
    Json j;
    JsonReader r{json};
    if (!r.doc(j)) return json;
    std::string o;
    int ind = 0;
    auto nl = [&] { o += '\n'; o.append(std::size_t(ind) * 2, ' '); };
    for (std::size_t i = 0; i < json.size(); ++i) {
        char c = json[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') continue;
        if (c == '"') {
            std::size_t e = i + 1;
            while (json[e] != '"') e += json[e] == '\\' ? 2 : 1;
            o.append(json, i, e - i + 1); i = e;
        } else if (c == '{' || c == '[') {
            std::size_t k = i + 1;
            while (json[k] == ' ' || json[k] == '\t' || json[k] == '\n' || json[k] == '\r') ++k;
            if (json[k] == (c == '{' ? '}' : ']')) { o += c; o += json[k]; i = k; continue; }
            o += c; ++ind; nl();
        } else if (c == '}' || c == ']') { --ind; nl(); o += c; }
        else if (c == ',') { o += c; nl(); }
        else if (c == ':') o += ": ";
        else o += c;
    }
    return o;
}

inline std::optional<Jwt> findJwt(const std::string& text) {
    auto b64 = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; };
    auto part = [&](std::size_t& p) {
        std::size_t b = p;
        while (p < text.size() && b64(text[p])) ++p;
        for (int k = 0; k < 2 && p < text.size() && text[p] == '='; ++k) ++p;
        return text.substr(b, p - b);
    };
    auto obj = [](const std::string& b, std::string& js, Json& j) {
        bool ok;
        js = base64UrlDecode(b, &ok);
        JsonReader r{js};
        return ok && r.doc(j) && j.t == 'o';
    };
    for (std::size_t at = text.find("eyJ"); at != std::string::npos; at = text.find("eyJ", at + 1)) {
        if (at && b64(text[at - 1])) continue;
        std::size_t p = at;
        Jwt t;
        Json h, c;
        std::string hp = part(p);
        if (p >= text.size() || text[p++] != '.' || text.compare(p, 3, "eyJ")) continue;
        std::string pp = part(p);
        if (p >= text.size() || text[p++] != '.') continue;
        part(p);
        if (!obj(hp, t.header, h) || !obj(pp, t.payload, c)) continue;
        t.raw = text.substr(at, p - at);
        for (auto& [k, v] : h.o)
            if (v.t == 's') { if (k == "alg") t.alg = v.s; else if (k == "typ") t.typ = v.s; }
        /* +-1e15 s is far past any date and keeps now - exp from overflowing */
        auto i64 = [](double d) { return d != d ? int64_t(0) : d >= 1e15 ? int64_t(1e15) : d <= -1e15 ? int64_t(-1e15) : int64_t(d); };
        for (auto& [k, v] : c.o) {
            if (v.t == 's') {
                if (k == "iss") t.iss = v.s; else if (k == "sub") t.sub = v.s;
                else if (k == "aud") t.aud = v.s; else if (k == "jti") t.jti = v.s;
            } else if (v.t == 'a' && k == "aud") {
                t.aud.clear();
                for (auto& e : v.a) if (e.t == 's') { if (!t.aud.empty()) t.aud += ", "; t.aud += e.s; }
            } else if (v.t == 'n') {
                if (k == "iat") { t.iat = i64(v.n); t.hasIat = true; }
                else if (k == "nbf") { t.nbf = i64(v.n); t.hasNbf = true; }
                else if (k == "exp") { t.exp = i64(v.n); t.hasExp = true; }
            }
        }
        return t;
    }
    return std::nullopt;
}

}
