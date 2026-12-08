#include "../src/token_tools.hpp"
#include <cstdio>
#include <random>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    const std::string sig = "ZmFrZS1zaWduYXR1cmUtYnl0ZXMtMDEyMzQ1Njc4OWFi";
    const std::string hs = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9.eyJpc3MiOiJodHRwczovL2F1dGguZXhhbXBsZS5jb20iLCJzdWIiOiJ1c2VyLTQyIiwiYXVkIjoiYXBpIiwianRpIjoiYWJjIiwiaWF0IjoxNzAwMDAwMDAwLCJuYmYiOjE3MDAwMDAwMDAsImV4cCI6MTcwMDAwMzYwMH0." + sig;
    {
        auto t = ur::findJwt(hs);
        CHECK(t && t->raw == hs && t->alg == "HS256" && t->typ == "JWT");
        CHECK(t && t->iss == "https://auth.example.com" && t->sub == "user-42" && t->aud == "api" && t->jti == "abc");
        CHECK(t && t->hasIat && t->iat == 1700000000 && t->hasNbf && t->nbf == 1700000000 && t->hasExp && t->exp == 1700003600);
        CHECK(t && t->header == "{\"alg\":\"HS256\",\"typ\":\"JWT\"}");
    }
    {
        auto t = ur::findJwt("eyJhbGciOiJSUzI1NiJ9.eyJzdWIiOiJ4IiwiZXhwIjoxNzAwMDAwMDAwLjAsImlhdCI6MTY5OTk5OTk5OS45fQ." + sig);
        CHECK(t && t->alg == "RS256" && t->exp == 1700000000 && t->iat == 1699999999 && !t->hasNbf && t->nbf == 0);
        CHECK(t && t->exp < 1765000000);
    }
    {   /* absurd times are clamped so now - exp cannot overflow */
        auto t = ur::findJwt("eyJhbGciOiJIUzI1NiJ9.eyJleHAiOi0xZTE5LCJpYXQiOjFlMzAwfQ." + sig);
        CHECK(t && t->hasExp && t->exp == -1000000000000000LL && t->iat == 1000000000000000LL);
    }
    {
        auto t = ur::findJwt("eyJhbGciOiJFUzI1NiIsImtpZCI6ImsxIn0.eyJhdWQiOlsiYSIsImIiLDMsImMiXSwic3ViIjoicyJ9." + sig);
        CHECK(t && t->aud == "a, b, c" && t->sub == "s" && !t->hasExp && t->typ.empty());
    }
    {
        const std::string none = "eyJhbGciOiJub25lIn0.eyJzdWIiOiJhbm9uIn0.";
        auto t = ur::findJwt(none);
        CHECK(t && t->alg == "none" && t->sub == "anon" && t->raw == none);
        t = ur::findJwt("x " + none + " y");
        CHECK(t && t->raw == none);
    }
    {
        auto t = ur::findJwt("https://app.example.com/cb?access_token=" + hs + "&x=1");
        CHECK(t && t->raw == hs);
        t = ur::findJwt("Authorization: Bearer " + hs + "\r\n");
        CHECK(t && t->raw == hs && t->sub == "user-42");
        t = ur::findJwt("#id_token=" + hs);
        CHECK(t && t->raw == hs);
        CHECK(!ur::findJwt("x" + hs));
        t = ur::findJwt("eyJ.eyJ. eyJx.eyJy.z " + hs);
        CHECK(t && t->raw == hs);
    }
    {
        const std::string pad = "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCIsIngiOiJ5In0=.eyJzdWIiOiJwYWQiLCJuIjoxfQ==." + sig;
        auto t = ur::findJwt(pad);
        CHECK(t && t->raw == pad && t->sub == "pad" && t->alg == "HS256");
    }
    {
        auto t = ur::findJwt("eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJNXHUwMGZjbGxlciBcInFcIiBcXCBcdWQ4M2RcdWRlMDAiLCJpc3MiOiJcdTRlMmQifQ." + sig);
        CHECK(t && t->sub == "M\xc3\xbcller \"q\" \\ \xf0\x9f\x98\x80" && t->iss == "\xe4\xb8\xad");
    }
    CHECK(!ur::findJwt("eyJx.eyJy.z"));
    CHECK(!ur::findJwt("eyJhb.eyJhb.c2ln"));
    CHECK(!ur::findJwt("eyJhIjoxfXg.eyJzdWIiOiJzIn0." + sig));
    CHECK(!ur::findJwt("eyJhbGciOiJIUzI1NiJ9.WzEsMl0." + sig));
    CHECK(!ur::findJwt("eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJzIn0"));
    CHECK(!ur::findJwt(""));
    {
        bool ok;
        CHECK(ur::base64UrlDecode("aGk", &ok) == "hi" && ok);
        CHECK(ur::base64UrlDecode("aGk=", &ok) == "hi" && ok);
        CHECK(ur::base64UrlDecode("-_-_", &ok) == ur::base64UrlDecode("+/+/") && ok);
        CHECK(ur::base64UrlDecode("aGk*", &ok).empty() && !ok);
        CHECK(ur::base64UrlDecode("a", &ok).empty() && !ok);
        CHECK(ur::base64UrlDecode("", &ok).empty() && ok);
    }
    CHECK(ur::prettyJson("{\"a\":1,\"b\":[true,null,\"x\\\"y\"],\"c\":{},\"d\":[ ],\"e\":{\"f\":\"g, h:{\"}}") ==
          "{\n  \"a\": 1,\n  \"b\": [\n    true,\n    null,\n    \"x\\\"y\"\n  ],\n  \"c\": {},\n  \"d\": [],\n  \"e\": {\n    \"f\": \"g, h:{\"\n  }\n}");
    CHECK(ur::prettyJson("{\"a\":") == "{\"a\":");
    CHECK(ur::prettyJson("nope") == "nope");
    CHECK(ur::prettyJson(" 42 ") == "42");
    CHECK(ur::prettyJson(std::string(100000, '[')) == std::string(100000, '['));
    std::mt19937 rng(9);
    const char al[] = "{}[]\":,\\u0aeE.-+ 1tfn";
    for (int i = 0; i < 200000; ++i) {
        std::string s(rng() % 40, 0);
        for (auto& c : s) c = al[rng() % (sizeof al - 1)];
        ur::prettyJson(s);
        std::string tok = hs;
        for (int k = rng() % 4; k-- > 0;) tok[rng() % tok.size()] = "eyJ.=-_A0\"{"[rng() % 11];
        ur::findJwt(tok.substr(0, rng() % (tok.size() + 1)));
    }
    std::printf("%s\n", failures ? "tokens: FAILED" : "tokens: ok");
    return failures ? 1 : 0;
}
