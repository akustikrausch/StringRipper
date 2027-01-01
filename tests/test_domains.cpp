#include "../src/domain_tools.hpp"
#include <cstdio>
#include <random>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static std::string low(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

int main() {
    using ur::registrableDomain;
    struct V { const char* in; const char* out; };
    static const V psl[] = {
        {"COM", "com"},
        {"example.COM", "example.com"},
        {"WwW.example.COM", "example.com"},
        {".com", ".com"},
        {".example", ".example"},
        {".example.com", ".example.com"},
        {".example.example", ".example.example"},
        {"example", "example"},
        {"example.example", "example.example"},
        {"b.example.example", "example.example"},
        {"a.b.example.example", "example.example"},
        {"biz", "biz"},
        {"domain.biz", "domain.biz"},
        {"b.domain.biz", "domain.biz"},
        {"a.b.domain.biz", "domain.biz"},
        {"com", "com"},
        {"example.com", "example.com"},
        {"b.example.com", "example.com"},
        {"a.b.example.com", "example.com"},
        {"uk.com", "uk.com"},
        {"example.uk.com", "example.uk.com"},
        {"b.example.uk.com", "example.uk.com"},
        {"a.b.example.uk.com", "example.uk.com"},
        {"test.ac", "test.ac"},
        {"mm", "mm"},
        {"c.mm", "c.mm"},
        {"b.c.mm", "b.c.mm"},
        {"a.b.c.mm", "b.c.mm"},
        {"jp", "jp"},
        {"test.jp", "test.jp"},
        {"www.test.jp", "test.jp"},
        {"ac.jp", "ac.jp"},
        {"test.ac.jp", "test.ac.jp"},
        {"www.test.ac.jp", "test.ac.jp"},
        {"kyoto.jp", "kyoto.jp"},
        {"test.kyoto.jp", "test.kyoto.jp"},
        {"ide.kyoto.jp", "ide.kyoto.jp"},
        {"b.ide.kyoto.jp", "b.ide.kyoto.jp"},
        {"a.b.ide.kyoto.jp", "b.ide.kyoto.jp"},
        {"c.kobe.jp", "c.kobe.jp"},
        {"b.c.kobe.jp", "b.c.kobe.jp"},
        {"a.b.c.kobe.jp", "b.c.kobe.jp"},
        {"city.kobe.jp", "city.kobe.jp"},
        {"www.city.kobe.jp", "city.kobe.jp"},
        {"ck", "ck"},
        {"test.ck", "test.ck"},
        {"b.test.ck", "b.test.ck"},
        {"a.b.test.ck", "b.test.ck"},
        {"www.ck", "www.ck"},
        {"www.www.ck", "www.ck"},
        {"us", "us"},
        {"test.us", "test.us"},
        {"www.test.us", "test.us"},
        {"ak.us", "ak.us"},
        {"test.ak.us", "test.ak.us"},
        {"www.test.ak.us", "test.ak.us"},
        {"k12.ak.us", "k12.ak.us"},
        {"test.k12.ak.us", "test.k12.ak.us"},
        {"www.test.k12.ak.us", "test.k12.ak.us"},
        {"\xe9\xa3\x9f\xe7\x8b\xae.com.cn", "\xe9\xa3\x9f\xe7\x8b\xae.com.cn"},
        {"\xe9\xa3\x9f\xe7\x8b\xae.\xe5\x85\xac\xe5\x8f\xb8.cn", "\xe9\xa3\x9f\xe7\x8b\xae.\xe5\x85\xac\xe5\x8f\xb8.cn"},
        {"www.\xe9\xa3\x9f\xe7\x8b\xae.\xe5\x85\xac\xe5\x8f\xb8.cn", "\xe9\xa3\x9f\xe7\x8b\xae.\xe5\x85\xac\xe5\x8f\xb8.cn"},
        {"shishi.\xe5\x85\xac\xe5\x8f\xb8.cn", "shishi.\xe5\x85\xac\xe5\x8f\xb8.cn"},
        {"\xe5\x85\xac\xe5\x8f\xb8.cn", "\xe5\x85\xac\xe5\x8f\xb8.cn"},
        {"\xe9\xa3\x9f\xe7\x8b\xae.\xe4\xb8\xad\xe5\x9b\xbd", "\xe9\xa3\x9f\xe7\x8b\xae.\xe4\xb8\xad\xe5\x9b\xbd"},
        {"www.\xe9\xa3\x9f\xe7\x8b\xae.\xe4\xb8\xad\xe5\x9b\xbd", "\xe9\xa3\x9f\xe7\x8b\xae.\xe4\xb8\xad\xe5\x9b\xbd"},
        {"shishi.\xe4\xb8\xad\xe5\x9b\xbd", "shishi.\xe4\xb8\xad\xe5\x9b\xbd"},
        {"\xe4\xb8\xad\xe5\x9b\xbd", "\xe4\xb8\xad\xe5\x9b\xbd"},
        {"xn--85x722f.com.cn", "xn--85x722f.com.cn"},
        {"xn--85x722f.xn--55qx5d.cn", "xn--85x722f.xn--55qx5d.cn"},
        {"www.xn--85x722f.xn--55qx5d.cn", "xn--85x722f.xn--55qx5d.cn"},
        {"shishi.xn--55qx5d.cn", "shishi.xn--55qx5d.cn"},
        {"xn--55qx5d.cn", "xn--55qx5d.cn"},
        {"xn--85x722f.xn--fiqs8s", "xn--85x722f.xn--fiqs8s"},
        {"www.xn--85x722f.xn--fiqs8s", "xn--85x722f.xn--fiqs8s"},
        {"shishi.xn--fiqs8s", "shishi.xn--fiqs8s"},
        {"xn--fiqs8s", "xn--fiqs8s"},
    };
    for (const auto& v : psl)
        if (registrableDomain(v.in) != v.out) { std::printf("FAIL psl %s -> %s\n", v.in, registrableDomain(v.in).c_str()); ++failures; }
    CHECK(registrableDomain("cdn1.example.com") == "example.com");
    CHECK(registrableDomain("a.b.example.co.uk") == "example.co.uk");
    CHECK(registrableDomain("alice.github.io") == "alice.github.io");
    CHECK(registrableDomain("x.alice.github.io") == "alice.github.io");
    CHECK(registrableDomain("github.io") == "github.io");
    CHECK(registrableDomain("192.168.1.10") == "192.168.1.10");
    CHECK(registrableDomain("192.168.1.10:443") == "192.168.1.10");
    CHECK(registrableDomain("[::1]") == "[::1]");
    CHECK(registrableDomain("[::1]:8080") == "[::1]");
    CHECK(registrableDomain("fe80::1") == "fe80::1");
    CHECK(registrableDomain("api.Example.com:8080") == "example.com");
    CHECK(registrableDomain("www.example.com.") == "example.com");
    CHECK(registrableDomain("localhost") == "localhost");
    CHECK(registrableDomain("") == "");
    CHECK(registrableDomain("a..example.com") == "a..example.com");
    CHECK(registrableDomain("www.m\xc3\xbcnchen.de") == "m\xc3\xbcnchen.de");
    CHECK(registrableDomain("www.xn--mnchen-3ya.de") == "xn--mnchen-3ya.de");
    CHECK(ur::punycodeDecodeHost("xn--mnchen-3ya.de") == "m\xc3\xbcnchen.de");
    CHECK(ur::punycodeEncodeHost("www.M\xc3\xbcnchen.de") == "www.xn--mnchen-3ya.de");
    static const V rfc[] = {
        {"xn--egbpdaj6bu4bxfgehfvwxn", "\xd9\x84\xd9\x8a\xd9\x87\xd9\x85\xd8\xa7\xd8\xa8\xd8\xaa\xd9\x83\xd9\x84\xd9\x85\xd9\x88\xd8\xb4\xd8\xb9\xd8\xb1\xd8\xa8\xd9\x8a\xd8\x9f"},
        {"xn--ihqwcrb4cv8a8dqg056pqjye", "\xe4\xbb\x96\xe4\xbb\xac\xe4\xb8\xba\xe4\xbb\x80\xe4\xb9\x88\xe4\xb8\x8d\xe8\xaf\xb4\xe4\xb8\xad\xe6\x96\x87"},
        {"xn--ihqwctvzc91f659drss3x8bo0yb", "\xe4\xbb\x96\xe5\x80\x91\xe7\x88\xb2\xe4\xbb\x80\xe9\xba\xbd\xe4\xb8\x8d\xe8\xaa\xaa\xe4\xb8\xad\xe6\x96\x87"},
        {"xn--4dbcagdahymbxekheh6e0a7fei0b", "\xd7\x9c\xd7\x9e\xd7\x94\xd7\x94\xd7\x9d\xd7\xa4\xd7\xa9\xd7\x95\xd7\x98\xd7\x9c\xd7\x90\xd7\x9e\xd7\x93\xd7\x91\xd7\xa8\xd7\x99\xd7\x9d\xd7\xa2\xd7\x91\xd7\xa8\xd7\x99\xd7\xaa"},
        {"xn--n8jok5ay5dzabd5bym9f0cm5685rrjetr6pdxa", "\xe3\x81\xaa\xe3\x81\x9c\xe3\x81\xbf\xe3\x82\x93\xe3\x81\xaa\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x82\x92\xe8\xa9\xb1\xe3\x81\x97\xe3\x81\xa6\xe3\x81\x8f\xe3\x82\x8c\xe3\x81\xaa\xe3\x81\x84\xe3\x81\xae\xe3\x81\x8b"},
        {"xn--b1abfaaepdrnnbgefbadotcwatmq2g4l", "\xd0\xbf\xd0\xbe\xd1\x87\xd0\xb5\xd0\xbc\xd1\x83\xd0\xb6\xd0\xb5\xd0\xbe\xd0\xbd\xd0\xb8\xd0\xbd\xd0\xb5\xd0\xb3\xd0\xbe\xd0\xb2\xd0\xbe\xd1\x80\xd1\x8f\xd1\x82\xd0\xbf\xd0\xbe\xd1\x80\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8"},
        {"xn--3B-ww4c5e180e575a65lsy2b", "3\xe5\xb9\xb4" "B\xe7\xb5\x84\xe9\x87\x91\xe5\x85\xab\xe5\x85\x88\xe7\x94\x9f"},
    };
    for (const auto& v : rfc) {
        CHECK(ur::punycodeDecodeHost(v.in) == v.out);
        CHECK(ur::punycodeEncodeHost(v.out) == low(v.in));
        CHECK(ur::punycodeDecodeHost(std::string("a.") + v.in + ".com") == std::string("a.") + v.out + ".com");
    }
    for (const char* g : {"xn--", "xn--a", "xn--abc-", "xn--99999999999", "xn--zzzzzzzzzzzzzzzz9", "xn--\xc3\xbc-x", "xn--a-.com", "xn--d-.de", "xn--\x01"}) {
        std::string s = std::string(g) + ".de";
        CHECK(ur::punycodeDecodeHost(s) == s);
    }
    CHECK(ur::punycodeEncodeHost("bad\xff\xfe.de") == "bad\xff\xfe.de");
    CHECK(ur::punycodeEncodeHost("plain.example") == "plain.example");
    std::mt19937 rng(7);
    const char al[] = "abcxn-.9:[]\xc3\xbc\xff";
    for (int i = 0; i < 200000; ++i) {
        std::string s(rng() % 24, 0);
        for (auto& c : s) c = al[rng() % (sizeof al - 1)];
        if (i & 1) s = "xn--" + s;
        auto d = ur::punycodeDecodeHost(s);
        ur::punycodeEncodeHost(d);
        registrableDomain(s); registrableDomain(d);
    }
    std::printf("%s\n", failures ? "domains: FAILED" : "domains: ok");
    return failures ? 1 : 0;
}
