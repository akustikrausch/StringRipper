#include "watch.hpp"
#include <algorithm>
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static bool has(const std::vector<uint32_t>& v, uint32_t x) { return std::find(v.begin(), v.end(), x) != v.end(); }

int main() {
    using ur::ProcEntry;
    /* names */
    CHECK(ur::procNameMatch("setup*.exe", "setup_2_1.exe"));
    CHECK(ur::procNameMatch("setup*", "Setup_2_1.EXE"));
    CHECK(ur::procNameMatch("srtest", "srtest.exe"));
    CHECK(ur::procNameMatch("srtest.exe", "SRTEST.EXE"));
    CHECK(ur::procNameMatch(" \"app.exe\" ", "app.exe"));
    CHECK(ur::procNameMatch("a?p", "app.exe"));
    CHECK(!ur::procNameMatch("srtest", "srtest2.exe"));
    CHECK(!ur::procNameMatch("", "app.exe"));
    CHECK(!ur::procNameMatch("setup*.exe", "installer.exe"));

    /* tree */
    std::vector<ProcEntry> all = {
        {1, 0, 10, "root.exe"}, {2, 1, 20, "worker.exe"}, {3, 2, 30, "helper.exe"},
        {4, 1, 25, "other.exe"}, {5, 9, 5, "stranger.exe"},
        {6, 3, 15, "old.exe"},     /* names 3 as parent, but is older: pid 3 was reused */
        {7, 7, 40, "self.exe"},    /* own parent: no loop */
    };
    auto t = ur::descendants(1, all);
    CHECK(t.size() == 4 && t[0] == 1 && has(t, 2) && has(t, 3) && has(t, 4));
    CHECK(!has(t, 5) && !has(t, 6));
    CHECK(ur::descendants(7, all).size() == 1);
    CHECK(ur::descendants(42, all).empty());
    std::vector<ProcEntry> cyc = {{1, 2, 0, "a"}, {2, 1, 0, "b"}};
    CHECK(ur::descendants(1, cyc).size() == 2);
    std::vector<ProcEntry> unknownTimes = {{1, 0, 0, "a"}, {2, 1, 0, "b"}};
    CHECK(ur::descendants(1, unknownTimes).size() == 2);

    /* catch on start */
    ur::Watch w; w.pattern = "setup*.exe";
    w.arm({{10, 0, 0, "setup_old.exe"}, {11, 0, 0, "explorer.exe"}});
    CHECK(w.tick({{10, 0, 0, "setup_old.exe"}, {11, 0, 0, "explorer.exe"}}).empty());
    CHECK(!w.done());
    auto f = w.tick({{10, 0, 0, "setup_old.exe"}, {12, 0, 0, "setup_2.exe"}, {13, 0, 0, "notepad.exe"}});
    CHECK(f.size() == 1 && f[0] == 12 && w.live.count(12));
    CHECK(w.tick({{12, 0, 0, "setup_2.exe"}}).empty());
    CHECK(!w.done());
    f = w.tick({{12, 0, 0, "setup_2.exe"}, {14, 0, 0, "Setup_3.exe"}});
    CHECK(f.size() == 1 && f[0] == 14);
    w.tick({{14, 0, 0, "Setup_3.exe"}});
    CHECK(!w.done() && w.live.size() == 1);
    w.tick({});
    CHECK(w.done());
    /* a pid reused by a new matching process counts again */
    ur::Watch r; r.pattern = "a.exe";
    r.arm({{5, 0, 0, "a.exe"}});
    r.tick({});
    CHECK(r.tick({{5, 0, 0, "a.exe"}}).size() == 1);

    /* merge keeps every distinct hit once */
    std::vector<ur::Group> a = {{"x.org", {{"https://x.org/1", ur::Enc::Ascii, "p (pid 1) heap", "x.org", 16, true}}}};
    std::vector<ur::Group> b = {{"x.org", {{"https://x.org/1", ur::Enc::Ascii, "p (pid 1) heap", "x.org", 16, true},
                                           {"https://x.org/2", ur::Enc::Ascii, "p (pid 1) heap", "x.org", 32, true}}},
                                {"y.org", {{"https://y.org/", ur::Enc::Utf16, "p (pid 1) env", "y.org", 8, true}}}};
    auto m = ur::mergeGroups(a, b);
    CHECK(m.size() == 2 && m[0].name == "y.org" && m[1].items.size() == 2);
    CHECK(ur::countFindings(ur::mergeGroups({}, b)) == 3);

    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
