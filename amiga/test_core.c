#include "sr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char reply[256];
static char fixture[9000];

static void check(int ok, int line) {
    if (!ok) {
        printf("Failure at %d: %s (%s)\n", line, reply, sr_status());
        exit(10);
    }
}
#define CHECK(ok) check(!!(ok), __LINE__)
#define CMD(cmd,rc) CHECK(sr_command(cmd, reply, sizeof(reply)) == (rc))

static void scan(int size, int rc) {
    FILE *f = fopen("sr input", "wb");
    CHECK(f);
    CHECK(fwrite(fixture, 1, size, f) == (size_t)size);
    CHECK(fclose(f) == 0);
    CMD("scan \"sr input\"", 0);
    while (sr_busy()) sr_step();
    CHECK(sr_code() == rc);
}

static void boundaries(void) {
    static const char url[] = "https://example.org/plan";
    int i, start;
    CMD("FIND", 0);
    for (i = 0; i <= (int)strlen(url); ++i) {
        start = 4096-i;
        memset(fixture, ' ', start);
        strcpy(fixture+start, url);
        scan(start+strlen(url), 0);
        CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
        CHECK(strcmp(sr_row(0), url) == 0);
    }

    CMD("find Paper", 0);
    for (i = 0; i <= 5; ++i) {
        start = 4096-i;
        memset(fixture, ' ', start);
        strcpy(fixture+start, "pAPerPaper");
        scan(start+10, 0);
        CHECK(sr_count() == 2 && sr_offset(0) == (unsigned long)start);
        CHECK(sr_offset(1) == (unsigned long)start+5 && strcmp(sr_row(1), "Paper") == 0);
    }
}

static void long_urls(void) {
    char url[280];
    int i, start, cut;
    CMD("FIND", 0);
    strcpy(url, "https://example.org/");
    memset(url+20, 'a', 107);
    strcpy(url+127, ".pdf");
    for (cut = 126; cut <= 131; ++cut) {
        start = 4096-cut;
        memset(fixture, ' ', start);
        strcpy(fixture+start, url);
        scan(start+131, 0);
        CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
        CHECK(!strcmp(sr_row(0), url));
    }

    start = 4096-128;
    memset(fixture, ' ', start);
    memset(url+8, 'a', 63);
    url[71] = '.';
    memset(url+72, 'b', 54);
    strcpy(url+126, ".org");
    strcpy(fixture+start, url);
    scan(start+130, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
    CHECK(!strcmp(sr_row(0), url));

    for (i = 8; i < 200; i += 64) {
        memset(url+i, 'a', 63);
        url[i+63] = '.';
    }
    memset(url+200, 'z', 62);
    memcpy(fixture+start, url, 262);
    scan(start+261, 0);
    CHECK(sr_count() == 1);
    scan(start+262, 0);
    CHECK(sr_count() == 0);

    start = 3800;
    strcpy(fixture+start, "https://example.org/");
    memset(fixture+start+20, 'a', 107);
    memset(fixture+start+127, '.', 4600);
    scan(start+4727, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
    strcpy(fixture+start+4727, "pdf");
    scan(start+4730, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
}

static void replies(void) {
    int extra;
    for (extra = 0; extra <= 1; ++extra) {
        FILE *f = fopen("sr input", "wb");
        int left = 65530 + extra - 20;
        CHECK(f);
        memset(fixture, ' ', 1234);
        CHECK(fwrite(fixture, 1, 1234, f) == 1234);
        CHECK(fwrite("https://garden.test/", 1, 20, f) == 20);
        memset(fixture, 'p', sizeof fixture);
        while (left) {
            int chunk = left > 8000 ? 8000 : left;
            CHECK(fwrite(fixture, 1, chunk, f) == (size_t)chunk);
            left -= chunk;
        }
        CHECK(!fclose(f));
        CMD("FIND", 0);
        CMD("SCAN sr input", 0);
        while (sr_busy()) sr_step();
        CHECK(!sr_code() && sr_count() == 1 && sr_length(0) == 65530+extra);
        CMD("FILTER z", 0);
        CHECK(!sr_count());
        CMD("FILTER :", 0);
        CHECK(sr_count() == 1 && sr_mark(0) == 5);
        CMD("FILTER /PPP", 0);
        CHECK(sr_count() == 1 && sr_mark(0) == 19);
        CMD("FILTER", 0);
        CHECK(sr_window_command("GET 1", reply, sizeof reply) == (extra ? 10 : 0));
        if (extra) CHECK(strstr(reply, "PART"));
        else CHECK(strlen(sr_answer(reply)) == 65535);
        CMD("GET 1", 0);
        CHECK(strlen(sr_answer(reply)) == 65535U+extra);
        CMD("INFO 1", 0);
        CHECK(!strcmp(reply, extra ? "1234\t65531" : "1234\t65530"));
        CMD("PART 1 0 16384", 0);
        CHECK(strlen(sr_answer(reply)) == 16384);
        CHECK(!memcmp(sr_answer(reply), sr_row(0), 16384));
        CMD("part 1   65529 16", 0);
        CHECK(!strcmp(reply, extra ? "pp" : "p"));
        CMD("PART 1 65531 1", 10);
        CMD("PART 1", 10);
        CMD("PART 0 0 4", 10);
        CMD("PART 1 -1 4", 10);
        CMD("PART 1 1 0", 10);
        CMD("PART 1 1 16385", 10);
        CMD("PART 1 1 42 extra", 10);
        CMD("PART 1 0 999999999999999999", 10);
        CMD("INFO 1 1", 10);
        CHECK(sr_count() == 1 && sr_offset(0) == 1234);
    }
}

static void restart(void) {
    CMD("MODE ASCII", 0);
    CMD("CASE OFF", 0);
    CMD("FILTER", 0);
    CMD("FIND Lawn", 0);
    memset(fixture, ' ', sizeof fixture);
    memcpy(fixture+4095, "Lawn", 4);
    scan(sizeof fixture, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 4095);
    CMD("SCAN sr input", 0);
    sr_step();
    CHECK(sr_busy() && !sr_count());
    CMD("CANCEL", 0);
    CHECK(!sr_busy() && sr_code() == 5);
    memcpy(fixture, "laWNlaWN", 8);
    scan(8, 0);
    CHECK(sr_count() == 2 && sr_offset(0) == 0 && sr_offset(1) == 4);
}

static void commands(void) {
    char small[3], word[140];
    FILE *f;
    CMD("FIND", 0);
    CMD("status", 0);
    CMD("sTaTuS extra", 10);
    CMD("SCAN", 10);
    CMD("SCAN missing", 10);
    CMD("MODE unknown", 10);
    CMD("CASE TrUe", 10);
    CMD("FIND \"unfinished", 10);
    CMD("CANCEL", 5);
    CMD("XYZ", 10);
    CMD("FIND one\ntwo", 10);
    CHECK(!sr_busy());
    CMD("SCAN sr input", 0);
    CHECK(!strcmp(sr_path(), "sr input"));
    sr_step();
    CHECK(sr_busy());
    CMD("STATUS", 0);
    CHECK(!strncmp(reply, "RUNNING ", 8));
    CMD("FIND changed", 10);
    CMD("CASE ON", 10);
    CMD("MODE PETSCII", 10);
    CMD("SCAN missing", 10);
    CMD("EXPORT output", 10);
    CMD("FILTER hello", 0);
    CMD("FILTER", 0);
    CMD("CANCEL", 0);
    CHECK(!sr_busy() && sr_code() == 5 && !strncmp(reply, "CANCELLED ", 10));
    sr_step();
    CHECK(!sr_command("STATUS", small, sizeof(small)) && !strcmp(small, "CA"));
    CHECK(!sr_command("STATUS", NULL, 0));

    strcpy(fixture, "https://example.org/a. ftp://local/a ftp://not_a.host/c http://127.0.0.1:42/x "
           "http://999.1.1.1 wss://localhost zzz://example.net https://example.net/b");
    scan(strlen(fixture), 0);
    CHECK(sr_count() == 4 && !strcmp(sr_row(0), "https://example.org/a"));
    CHECK(!strcmp(sr_row(1), "http://127.0.0.1:42/x") && !strcmp(sr_row(2), "wss://localhost"));
    CMD("FILTER example", 0);
    CHECK(sr_count() == 2 && !strcmp(sr_filter(), "example"));
    CMD("filter EXAMPLE.ORG", 0);
    CHECK(sr_count() == 1);
    CMD("GET 1", 0);
    CHECK(!strcmp(reply, "0\thttps://example.org/a"));
    CMD("GET 0", 10);
    CMD("GET 1x", 10);
    CMD("GET 2", 10);
    CMD("GET -1", 10);
    CMD("GET", 10);
    CHECK(!sr_row(-1)[0] && !sr_row(1)[0] && !sr_offset(1));
    CMD("EXPORT \"sr out\"", 0);
    CMD("FILTER", 0);
    CMD("EXPORT sr out", 10);
    CMD("EXPORT sr input", 10);
    f = fopen("sr out", "rb");
    CHECK(f && fgets(word, sizeof(word), f));
    CHECK(!strcmp(word, "0\thttps://example.org/a\n") && fgetc(f) == EOF);
    fclose(f);
    CHECK(remove("sr out") == 0);
    CHECK(sr_count() == 4);

    memset(word, 'A', sizeof(word));
    memcpy(word, "FIND ", 5);
    word[5+SR_TEXT] = 0;
    CMD(word, 0);
    CHECK(strlen(sr_find()) == SR_TEXT);
    word[5+SR_TEXT] = 'A';
    word[6+SR_TEXT] = 0;
    CMD(word, 10);
    CHECK(strlen(sr_find()) == SR_TEXT);
    memset(fixture, 0, sizeof(fixture));
    memset(fixture+4095, 'a', 128);
    scan(4223, 0);
    CHECK(sr_count() == 2 && sr_offset(0) == 4095 && sr_offset(1) == 4096);
    scan(0, 0);
    CHECK(!sr_count());
    CMD("FIND b", 0);
    memset(fixture, 'B', 1700);
    scan(1700, 0);
    CHECK(sr_count() == 1700 && sr_position() == 1700);
    CHECK(!strcmp(sr_status(), "DONE 1700/1700 rows 1700 bytes"));
    CMD("GET 1700", 0);
    CHECK(!strcmp(reply, "1699\tB"));
    CMD("GET 1701", 10);
    CMD("GET 123456789012345", 10);
    CMD("FILTER z", 0);
    CHECK(!sr_count());
    CMD("FILTER", 0);
    CHECK(sr_count() == 1700 && sr_offset(1699) == 1699);
    CHECK(sr_used() > 0 && sr_budget() >= sr_used());

    CMD("FIND", 0);
    memset(fixture, ' ', 3900);
    strcpy(fixture+3900, "http://example.org/");
    memset(fixture+3919, 'u', 4500);
    strcpy(fixture+8419, " ftp://other.org/");
    scan(8436, 0);
    CHECK(sr_count() == 2 && sr_length(0) == 4519 && sr_offset(1) == 8420);
    CMD("GET 1", 0);
    CHECK(!strncmp(sr_answer(reply), "3900\thttp://example.org/", 24));
    CHECK(strlen(sr_answer(reply)) == 4524);
}

static void patterns(void) {
    int i, order;
    CMD("MODE ASCII", 0);
    CMD("CASE OFF", 0);
    CMD("FILTER", 0);
    CMD("REGEX (rose|leaf)-[0-9]{2,4}", 0);
    memset(fixture, ' ', sizeof fixture);
    strcpy(fixture+4091, "Rose-1234 leaf-12 rose-3");
    scan(4115, 0);
    CHECK(sr_regex() && sr_count() == 2 && sr_offset(0) == 4091);
    CHECK(!strcmp(sr_row(0), "Rose-1234") && !strcmp(sr_row(1), "leaf-12"));
    CMD("REGEX [b-a]", 10);
    CMD("REGEX ((a|b)", 10);
    CMD("REGEX a*", 10);
    CMD("REGEX a||c", 10);
    CMD("REGEX \\1+", 10);
    CMD("REGEX ^$", 10);
    CMD("REGEX a{3,2}", 10);
    CMD("REGEX a{0}", 10);
    CMD("REGEX [0-9]{99999}", 10);
    CMD("REGEX ((a{200}){3})", 10);
    CHECK(sr_count() == 2 && !strcmp(sr_find(), "(rose|leaf)-[0-9]{2,4}"));
    CMD("CASE ON", 0);
    scan(4115, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 4101);
    CMD("CASE OFF", 0);
    CMD("REGEX ^(a|ba)+\\d{2,}$", 0);
    strcpy(fixture, "aba123\n xba42\nAba87\nab1\nba45");
    scan(strlen(fixture), 0);
    CHECK(sr_count() == 3 && !strcmp(sr_row(2), "ba45"));
    CMD("REGEX a|a.*b", 0);
    strcpy(fixture, "aaaan\naaab");
    scan(strlen(fixture), 0);
    CHECK(sr_count() == 5 && !strcmp(sr_row(4), "aaab"));
    CMD("REGEX h[ae]llo[a-z]*", 0);
    memset(fixture, 'm', sizeof fixture);
    memcpy(fixture+100, "Hello", 5);
    memcpy(fixture+sizeof fixture-5, "Petal", 5);
    scan(sizeof fixture, 0);
    CHECK(sr_count() == 1 && sr_length(0) == 8900 && sr_mark(0) == -1);
    CMD("FILTER petAL", 0);
    CHECK(sr_count() == 1 && sr_mark(0) == 8895 && sr_mark(1) == -1);
    CHECK(sr_length(0) == 8900 && sr_offset(0) == 100);
    CMD("FILTER mmm", 0);
    CHECK(sr_mark(0) == 5);
    CMD("FILTER", 0);
    CHECK(sr_mark(0) == -1);
    CMD("REGEX A.B", 0);
    for (order = 0; order < 2; ++order) {
        CMD(order ? "MODE UTF16BE" : "MODE UTF16LE", 0);
        memset(fixture, 0, sizeof fixture);
        for (i = 0; i < 3; ++i) fixture[4094+order+2*i] = "A8b"[i];
        scan(4100, 0);
        CHECK(sr_count() == 1 && sr_offset(0) == 4094 && !strcmp(sr_row(0), "A8b"));
        scan(4099, 10);
    }
    CMD("MODE ASCII", 0);
    CMD("FIND", 0);
    CHECK(!sr_regex());
}

static void encodings(void) {
    static const char url[] = "https://example.org/caf\351";
    int lo, i, start = 4090;
    CMD("CASE ON", 0);
    CHECK(sr_case());
    CMD("FIND abc", 0);
    strcpy(fixture, "ABC abc");
    scan(7, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 4);
    CMD("MODE SHIFTED", 0);
    scan(7, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 0);
    CMD("MODE PETSCII", 0);
    CHECK(!strcmp(sr_mode(), "PETSCII"));
    CMD("FIND \243", 0);
    strcpy(fixture, "ABC\\");
    scan(4, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 3);
    CMD("MODE ASCII", 0);
    CMD("FIND Caf\351", 0);
    strcpy(fixture, "xCaf\351");
    scan(5, 0);
    CHECK(sr_count() == 1 && sr_offset(0) == 1);
    CMD("CASE OFF", 0);
    CMD("FIND \" a \"", 0);
    strcpy(fixture, " a A ");
    scan(5, 0);
    CHECK(sr_count() == 2 && sr_offset(1) == 2);

    for (lo = 0; lo <= 1; ++lo) {
        CMD(lo ? "MODE UTF16BE" : "MODE UTF16LE", 0);
        memset(fixture, 0, sizeof(fixture));
        for (i = 0; url[i]; ++i) fixture[start+2*i+lo] = url[i];
        fixture[1-lo] = 3;
        fixture[lo] = 'h';
        CMD("FIND", 0);
        scan(start+2*i, 0);
        CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
        CHECK(!strcmp(sr_row(0), url));
        CMD("FIND https", 0);
        scan(start+2*i, 0);
        CHECK(sr_count() == 1 && sr_offset(0) == (unsigned long)start);
        CMD("FIND h", 0);
        scan(start+2*i+1, 10);
        CHECK(sr_count() == 1 && !strncmp(sr_status(), "ERROR ", 6));
        memset(fixture, 0, sizeof(fixture));
        for (i = 0; i <= 128; ++i) fixture[4*i+lo] = 'H';
        scan(4*i, 0);
        CHECK(sr_count() == 129 && sr_position() == 4*129);
    }
}

#ifndef __VBCC__
static void marker(const char *name, const char *text) {
    FILE *f = fopen(name, "wbx");
    CHECK(f && fputs(text, f) >= 0);
    CHECK(fclose(f) == 0);
}

static void expect_file(const char *name, const char *text) {
    char buf[128];
    FILE *f = fopen(name, "rb");
    CHECK(f && fread(buf, 1, sizeof(buf), f) == strlen(text));
    CHECK(!memcmp(buf, text, strlen(text)) && feof(f) && !ferror(f));
    CHECK(fclose(f) == 0);
}

static void file_cases(void) {
    const char *owner = "/* sr-fixture-217 */\n";
    const char *local = "sr-local-842\n";
    marker("owner marker.txt", owner);
    marker("local marker.txt", local);
    CMD("MODE ASCII", 0);
    CMD("CASE ON", 0);
    CMD("FIND sr-fixture-217", 0);
    CMD("SCAN \"owner marker.txt\"", 0);
    while (sr_busy()) sr_step();
    CHECK(sr_code() == 0 && sr_count() == 1);
    CMD("GET 1", 0);
    CHECK(!strcmp(reply, "3\tsr-fixture-217"));
    CMD("EXPORT owner.tsv", 0);
    CMD("SCAN missing marker.txt", 10);
    CHECK(!strcmp(sr_path(), "owner marker.txt"));
    CMD("GET 1", 0);
    CHECK(!strcmp(reply, "3\tsr-fixture-217"));

    CMD("FILTER fixture", 0);
    CMD("FIND sr-local-842", 0);
    CMD("SCAN local marker.txt", 0);
    while (sr_busy()) sr_step();
    CMD("STATUS", 0);
    CHECK(!strcmp(reply, "DONE 0/1 rows 13 bytes"));
    CMD("EXPORT empty.tsv", 0);
    expect_file("empty.tsv", "");
    CMD("FILTER", 0);
    CMD("GET 1", 0);
    CHECK(!strcmp(reply, "0\tsr-local-842"));
    CMD("EXPORT owner.tsv", 10);
    CMD("EXPORT local marker.txt", 10);
    CMD("EXPORT \"local report.tsv\"", 0);
    expect_file("owner.tsv", "3\tsr-fixture-217\n");
    expect_file("local report.tsv", "0\tsr-local-842\n");
    expect_file("owner marker.txt", owner);
    expect_file("local marker.txt", local);
}
#endif

static void views(void) {
    unsigned long at;
    int i;
    CMD("FIND", 0);
    CMD("FILTER", 0);
    CMD("MODE ASCII", 0);
    CMD("ARCHIVE AUTO", 0);
    CMD("PAUSE", 5);
    CMD("DEMO", 0);
    CHECK(sr_busy() && sr_file_size() == 474);
    sr_step();
    at = sr_position();
    CMD("PAUSE", 0);
    CHECK(sr_paused() && !strncmp(reply, "PAUSED ", 7));
    for (i = 0; i < 10; ++i) sr_step();
    CHECK(sr_busy() && sr_position() == at);
    CMD("CLEAR", 10);
    CMD("DEMO", 10);
    CMD("ORDER VALUE", 10);
    CMD("RESUME", 0);
    while (sr_busy()) sr_step();
    CHECK(!sr_paused() && !sr_code() && sr_count() == 8);
    CMD("UNIQUE ON", 0);
    CHECK(sr_count() == 6 && sr_copies(0) == 2 && sr_copies(2) == 2);
    CMD("ORDER VALUE", 0);
    CMD("COUNT 1", 0);
    CHECK(!strcmp(reply, "2"));
    CMD("FILTER park", 0);
    CHECK(sr_count() == 3 && sr_total() == 8 && sr_copies(1) == 2);
    CMD("SCOPE FILE", 0);
    CHECK(!sr_count());
    CMD("FILTER EXam", 0);
    CHECK(sr_count() == 6 && sr_mark(0) < 0);
    CMD("FILTER", 0);
    CMD("SCOPE VALUE", 0);
    CMD("ORDER INPUT", 0);
    CMD("UNIQUE OFF", 0);
    CHECK(sr_count() == 8 && sr_copies(0) == 1 && sr_copies(8) == 0);
    for (i = 1; i < sr_count(); ++i) CHECK(sr_offset(i-1) < sr_offset(i));
    CMD("ORDER BAD", 10);
    CMD("UNIQUE YES", 10);
    CMD("SCOPE MEMBER", 10);
    CMD("COUNT 0", 10);
    CMD("COUNT 9", 10);
    CMD("FIND Leaf", 0);
    CMD("DEMO", 0);
    CMD("PAUSE", 0);
    CMD("CANCEL", 0);
    CHECK(!sr_busy() && !sr_paused() && sr_code() == 5);
    CMD("DEMO", 0);
    while (sr_busy()) sr_step();
    CHECK(sr_count() == 3 && !strcmp(sr_row(1), "Leaf"));
    CMD("CLEAR", 0);
    CHECK(!sr_count() && !sr_total() && !sr_used() && !*sr_path());
    CHECK(!strcmp(sr_status(), "IDLE 0/0 rows 0 bytes"));
}

int main(int argc, char **argv) {
#ifndef __VBCC__
    if (argc > 2 && !strcmp(argv[1], "--batch")) {
        int i, result = 0;
        for (i = 2; i < argc; ++i) {
            int rc = sr_command(argv[i], reply, sizeof reply);
            if (!rc && sr_busy()) {
                while (sr_busy()) sr_step();
                puts(sr_status());
                rc = sr_code();
            } else puts(sr_answer(reply));
            sr_replied();
            if (rc > result) result = rc;
            if (rc >= 10) break;
        }
        sr_release();
        CHECK(!sr_used());
        return result;
    }
    if (argc == 2 && !strcmp(argv[1], "--file-cases")) {
        file_cases();
        sr_release();
        puts("Marker file commands passed");
        return 0;
    }
#endif
    if (argc > 1) {
        int i, literal;
        CMD(argv[1], 0);
        literal = *sr_find() != 0;
        CMD("SCAN bench.txt", 0);
        while (sr_busy()) sr_step();
        puts(sr_status());
        CHECK(sr_count() == 64 && sr_code() == 0);
        for (i = 0; i < 64; ++i) {
            CHECK(sr_offset(i) == 65536UL*i + 65505 + (literal ? 20 : 0));
            CHECK(!strcmp(sr_row(i), literal ? "Paper" : "https://example.org/Paper.pdf"));
        }
        sr_release();
        return 0;
    }
    if (fopen("sr input", "rb") || fopen("sr out", "rb")) return 10;
    views();
    boundaries();
    long_urls();
    replies();
    commands();
    patterns();
    encodings();
    restart();
    CMD("SCAN sr input", 0);
    CHECK(sr_busy());
    sr_release();
    CHECK(!sr_busy() && sr_count() == 0 && sr_code() == 5);
    sr_release();
    CMD("MODE ASCII", 0);
    CMD("FIND tea", 0);
    CMD("FILTER", 0);
    memcpy(fixture, "tea", 3);
    scan(3, 0);
    CHECK(sr_count() == 1 && !strcmp(sr_row(0), "tea"));
    sr_release();
    CHECK(remove("sr input") == 0);
    puts("Amiga document core passed");
    return 0;
}
