#include "sr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#if defined(__VBCC__) || defined(__amigaos4__)
#define SR_AMIGADOS
#include <proto/dos.h>
#ifdef __amigaos4__
#include <dos/dostags.h>
#define DeleteFile(name) Delete(name)
#endif
#endif

#ifdef SR_AMIGADOS
#include <exec/memory.h>
#include <proto/exec.h>
#endif
#ifdef SR_WARPOS
#include <proto/utility.h>
struct UtilityBase *UtilityBase;
extern ULONG sr_input(void);
static struct Hook pull = {{0}, sr_input, NULL, NULL};
#endif

#define CHUNK 4096
#define MAX_HOST 253
#define URL_PREFIX (8 + MAX_HOST)
typedef unsigned char Byte;

#include "results.h"

#ifdef SR_FAST68K
#define WINDOW 65536
#define PREFIX ((URL_PREFIX+4) & ~3)
static Byte small[CHUNK + URL_PREFIX + 1];
static Byte *block = small, *window, *cursor, *window_end;

static void unbuffer(void) {
    give(window);
    window = cursor = window_end = NULL;
    block = small;
}
#else
static Byte block[CHUNK + URL_PREFIX + 1];
#endif
static int regex_mode, packed_scan, paused, example;
#ifdef SR_CLASSIC
static const char sample[] =
    "Spring | Leaf-15  2026-03-19  https://garden.test/spring\n"
    "Summer | Rose-42  2026-06-21  https://garden.test/summer\n"
    "Autumn | Leaf-23  2026-09-22  https://park.test/trails/map.pdf\n"
    "Winter | Snow-08  2026-12-21  https://garden.test/winter\n"
    "Notes  | Rose-42  12:45       https://park.test/trails/map.pdf\n"
    "Read   | Leaf-15  14:30       https://garden.test/spring\n"
    "Plan   | Rose-71  17:00       https://park.test/trails/west\n"
    "See    | Fern-89  19:45       https://park.test/trails/east\n";
#endif
static char current[256];
static int sensitive, encoding, decoding, carry, length, code;
#ifdef SR_WARPOS
static Byte *ahead;
static int capacity;
#endif
static struct {
    struct Buffer value;
    int host;
    unsigned long offset;
} pending;
static int width = 1, odd;
static unsigned long bytes;
static char path[SR_PATH+1], find[SR_TEXT+1], filter[SR_TEXT+1];
static const char *state = "IDLE";
static const char *modes[] = {"ASCII", "PETSCII", "SHIFTED", "UTF16LE", "UTF16BE"};
#ifdef SR_AMIGADOS
static BPTR input;
#else
static FILE *input;
#endif

unsigned long sr_file_size(void) {
    unsigned long size = 0;
#ifdef SR_CLASSIC
    if (example) return sizeof sample - 1;
#endif
    if (!input) return 0;
#ifdef __amigaos4__
    struct ExamineData *info = ExamineObjectTags(EX_FileHandleInput, input, TAG_DONE);
    if (info) {
        if (info->FileSize > 0 && info->FileSize <= ULONG_MAX) size = info->FileSize;
        FreeDosObject(DOS_EXAMINEDATA, info);
    }
#elif defined(SR_AMIGADOS)
    struct FileInfoBlock *info = AllocDosObject(DOS_FIB, NULL);
    if (info) {
        if (ExamineFH(input, info) && info->fib_Size > 0) size = info->fib_Size;
        FreeDosObject(DOS_FIB, info);
    }
#endif
    return size;
}

int sr_busy(void) { return input != 0 || example; }
int sr_paused(void) { return paused; }
int sr_count(void) { return shown; }
int sr_code(void) { return code; }
int sr_regex(void) { return regex_mode; }
int sr_case(void) { return sensitive; }
const char *sr_find(void) { return find; }
const char *sr_path(void) { return path; }
const char *sr_filter(void) { return filter; }
const char *sr_mode(void) { return modes[encoding]; }
const char *sr_status(void) {
    static char status[96];
    sprintf(status, "%s %d/%d rows %lu bytes", state, shown, sr_total(), sr_position());
    return status;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c+32 : c; }

static int equal(const char *a, const char *b) {
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return *a == *b;
}

#ifdef SR_CLASSIC
#include "archive.h"
#endif

int sr_total(void) {
#ifdef SR_CLASSIC
    if (arc && arc->active) return arc->saved;
#endif
    return stored;
}

unsigned long sr_position(void) {
#ifdef SR_CLASSIC
    if (arc) return arc->total + (arc->active ? bytes : 0);
#endif
    return bytes;
}

const char *sr_format(void) {
#ifdef SR_CLASSIC
    return formats[format];
#else
    return "RAW";
#endif
}

int sr_packed(void) { return packed_scan; }
const char *sr_current(void) { return current; }

unsigned long sr_progress(void) {
#ifdef SR_CLASSIC
    if (arc && disk) return disk->ready ? 0 : arc->progress;
    if (arc) return arc->active ? arc->data+arc->span-arc->packed : arc->progress;
#endif
    return bytes;
}

#ifdef SR_PPC_ASM
#ifdef __GNUC__
#define sr_ppc_seek _sr_ppc_seek
#endif
extern const Byte *sr_ppc_seek(const Byte *p, const Byte *end, int key, int mask);
#define seek_byte sr_ppc_seek
#elif defined(SR_ASM)
extern const Byte *seek_byte(__reg("a0") const Byte *p, __reg("a1") const Byte *end,
                             __reg("d0") int key, __reg("d1") int mask);
#else
static const Byte *seek_byte(const Byte *p, const Byte *end, int key, int mask) {
    while (p < end && (*p | mask) != key) ++p;
    return p;
}
#endif

static int matches(const Byte *a, const char *b) {
    while (*b) if (lower(*a++) != lower((Byte)*b++)) return 0;
    return 1;
}

static int filter_len, filter_key, filter_mask;

static int position(const char *text, int len) {
    const Byte *start = (const Byte *)text, *p = start, *end;
    if (len < filter_len) return -1;
    end = start+(len-filter_len)+1;
    for (;;) {
        p = seek_byte(p, end, filter_key, filter_mask);
        if (p == end) return -1;
        if (matches(p+1, filter+1)) return p-start;
        ++p;
    }
}

int sr_mark(int i) {
    struct Row *row = visible(i);
    return !scope && filter_len && row ? position(row->text, row->length) : -1;
}

static void show(int i) {
    struct Row *row = raw(i);
    if (filter_len) {
        if (scope) {
            const char *s = row->origin ? row->origin->name : path;
            if (position(s, strlen(s)) < 0) return;
        } else if (position(row->text, row->length) < 0) return;
    }
    rows[shown>>7]->visible[shown&127] = row;
    ++shown;
}

#ifdef SR_CLASSIC
static int compare(const struct Row *a, const struct Row *b, int by) {
    int diff;
    if (by == 1) {
        diff = strcmp(a->text, b->text);
        if (diff) return diff;
    }
    if (a->origin != b->origin) {
        if (by == 2) {
            diff = strcmp(a->origin->name, b->origin->name);
            if (diff) return diff;
        }
        if (by != 3 || a->offset == b->offset)
            return a->origin->number-b->origin->number;
    }
    return a->offset == b->offset ? 0 : a->offset < b->offset ? -1 : 1;
}

#define AT(i) (rows[(i)>>7]->visible[(i)&127])

static void sift(int i, int end, int by, int counts) {
    struct Row *parent = AT(i);
    int j, count = counts ? copies[i] : 0;
    while ((j = i*2+1) < end) {
        struct Row *child = AT(j);
        if (j+1 < end && compare(child, AT(j+1), by) < 0) {
            ++j;
            child = AT(j);
        }
        if (compare(parent, child, by) >= 0) break;
        AT(i) = child;
        if (counts) copies[i] = copies[j];
        i = j;
    }
    AT(i) = parent;
    if (counts) copies[i] = count;
}

static void merge(int lo, int hi, int by, struct Row **tmp) {
    int i, j, k, mid = lo+(hi-lo)/2;
    if (hi-lo <= 1) return;
    merge(lo, mid, by, tmp);
    merge(mid, hi, by, tmp);
    if (compare(AT(mid-1), AT(mid), by) <= 0) return;
    for (i = lo; i < mid; ++i) tmp[i-lo] = AT(i);
    i = 0;
    j = mid;
    k = lo;
    while (i < mid-lo) {
        struct Row *left = tmp[i], *next;
        if (j < hi && compare(left, AT(j), by) > 0) {
            next = AT(j);
            ++j;
        } else {
            next = left;
            ++i;
        }
        AT(k) = next;
        ++k;
    }
}

static void arrange(int by, int counts) {
    int i;
    for (i = 1; i < shown && compare(AT(i-1), AT(i), by) <= 0; ++i) {}
    if (i >= shown) return;
    if (!counts && shown >= 64) {
        struct Row **tmp = take((shown/2)*sizeof(*tmp));
        if (tmp) {
            merge(0, shown, by, tmp);
            give(tmp);
            return;
        }
    }
    for (i = shown/2; i > 0; --i) sift(i-1, shown, by, counts);
    for (i = shown-1; i > 0; --i) {
        struct Row *row = AT(0);
        AT(0) = AT(i);
        AT(i) = row;
        if (counts) {
            int n = copies[0];
            copies[0] = copies[i];
            copies[i] = n;
        }
        sift(0, i, by, counts);
    }
}

/* Use the tail of the count array for a short-lived lookup table. */
static int group_values(void) {
    int i, n = 0, size = 64, limit, *table;
    while (size <= stored/3 && size < 32768) size *= 2;
    limit = stored-size;
    table = copies+limit;
    if (limit > size/2) limit = size/2;
    memset(table, 0, size*sizeof(*table));
    for (i = 0; i < shown; ++i) {
        struct Row *r = AT(i);
        const Byte *s = (const Byte *)r->text;
        unsigned h = r->length;
        int j, probe;
        while (*s) h = h*33 + *s++;
        j = (h ^ (h>>16)) & (size-1);
        for (probe = 0; table[j]; ++probe) {
            int k = table[j]-1;
            if (r->length == AT(k)->length && !strcmp(AT(k)->text, r->text)) {
                ++copies[k];
                break;
            }
            if (probe == 24) return 0;
            j = (j+1) & (size-1);
        }
        if (!table[j]) {
            if (n == limit) return 0;
            AT(n) = r;
            copies[n] = 1;
            table[j] = ++n;
        }
    }
    shown = n;
    return 1;
}
#undef AT
#endif

static void collect(void) {
    int i, n = sr_total();
    shown = 0;
    for (i = 0; i < n; ++i) show(i);
}

static void rebuild(void) {
    collect();
#ifdef SR_CLASSIC
    if (unique && shown) {
        int i, dst = 0;
        if (shown >= 128) {
            if (group_values()) {
                if (order) arrange(order, 1);
                return;
            }
            collect();
        }
        arrange(1, 0);
        copies[0] = 1;
        for (i = 1; i < shown; ++i) {
            struct Row *r = visible(i);
            if (!strcmp(visible(dst)->text, r->text)) ++copies[dst];
            else {
                ++dst;
                rows[dst>>7]->visible[dst&127] = r;
                copies[dst] = 1;
            }
        }
        if (dst+1 == shown && !order) collect();
        else {
            shown = dst+1;
            if (order != 1) arrange(order, 1);
        }
    } else if (order) arrange(order, 0);
#endif
}

#ifdef SR_CLASSIC
static void rx_clear(void);
#endif

static void finish(const char *result, int rc) {
#ifdef SR_AMIGADOS
    if (input) Close(input);
#ifdef SR_FAST68K
    unbuffer();
#endif
#ifdef SR_WARPOS
    if (ahead) FreeVec(ahead);
    ahead = NULL;
#endif
#else
    if (input) fclose(input);
#endif
#ifdef SR_CLASSIC
    bytes = sr_position();
    if (arc && arc->active) discard_member();
    close_archive();
    rx_clear();
#endif
    drop(&pending.value);
    input = 0;
    example = paused = 0;
    state = result;
    code = rc;
}

static int limit(unsigned long offset) {
#ifdef SR_CLASSIC
    if (arc && arc->active && stored > arc->saved) offset = raw(arc->saved)->offset;
#endif
    finish("LIMIT", 5);
    bytes = offset;
    return 0;
}

static int hit(const Byte *s, int n, unsigned long offset) {
    struct Row *row;
    if ((stored>>7) == pages && !new_page()) return limit(offset);
#ifdef SR_CLASSIC
    if (arc && !source) {
        source = pool(sizeof(*source)+strlen(current)+1);
        if (!source) return limit(offset);
        source->number = arc->number;
        strcpy(source->name, current);
    }
#endif
    row = pool(sizeof(*row) + n + 1);
    if (!row) return limit(offset);
    row->offset = offset;
    row->origin = source;
    row->length = n;
    memcpy(row->text, s, n);
    row->text[n] = 0;
    rows[stored>>7]->all[stored&127] = row;
    if (!packed_scan) show(stored);
    ++stored;
    return 1;
}

#ifdef SR_CLASSIC
#include "pattern.h"
#endif

#ifdef SR_ASM
static Byte jump[256];
static int pair, fold, anchor;
extern const Byte *seek_text(__reg("a0") const Byte *p, __reg("a1") const Byte *end,
                             __reg("a2") const Byte *skip, __reg("d0") int key,
                             __reg("d1") int mask, __reg("d2") int last);

static void prepare_text(void) {
    int i;
    anchor = 0;
    if (regex_mode) return;
    i = length-1;
    while (i >= 3 && lower((Byte)find[i]) == lower((Byte)find[i-1])) --i;
    if (i < 3) return;
    anchor = i;
    pair = fold = 0;
    memset(jump, anchor+1, sizeof jump);
    for (i = 0; i <= anchor; ++i) {
        int c = (Byte)find[i], k = lower(c);
        int both = !sensitive && k >= 'a' && k <= 'z';
        if (i < 2) {
            pair = (pair << 8) | (both ? k : c);
            fold = (fold << 8) | (both ? 32 : 0);
        }
        jump[c] = i == anchor ? -jump[c] : anchor-i;
        if (both) jump[c^32] = jump[c];
    }
}
#endif

static const Byte *literal(const Byte *p, const Byte *end) {
    int key = (Byte)find[0], mask = 0;
    const Byte *limit;
    if (end - p < length) return p;
    limit = end - length + 1;
#ifdef SR_ASM
    if (anchor) {
        while (p < limit && (p = seek_text(p, limit, jump, pair, fold, anchor)) < limit) {
            if ((sensitive ? !memcmp(p+2, find+2, length-2) : matches(p+2, find+2)) &&
                !hit(p, length, bytes + (p - block) * width)) break;
            ++p;
        }
        return p;
    }
#endif
    if (!sensitive && lower(key) >= 'a' && lower(key) <= 'z') {
        key = lower(key);
        mask = 32;
    }
    while ((p = seek_byte(p, limit, key, mask)) < limit) {
        if ((length == 1 || (sensitive ? !memcmp(p+1, find+1, length-1)
                                       : matches(p+1, find+1))) &&
            !hit(p, length, bytes + (p - block) * width)) break;
        ++p;
    }
    return p;
}

static const Byte *scheme(const Byte *first, const Byte *colon) {
    static const char *names[] = {"https", "http", "ftps", "rtsp", "rtmp", "ftp", "wss", "mms", "udp", "ws"};
    static const Byte sizes[] = {5,4,4,4,4,3,3,3,3,2};
    int i;
    for (i = 0; i < 10; ++i) {
        int n = sizes[i];
        if (colon - first >= n && matches(colon - n, names[i])) return colon - n;
    }
    return NULL;
}

static int host(const Byte *p, const Byte *end) {
    const Byte *start = p, *label = p;
    int dots = 0, number = 0, numeric = 1, ipv4 = 1;
    while (p < end && *p != '/' && *p != '?' && *p != '#' && *p != ':') {
        if (p - start == MAX_HOST) return 0;
        if (*p == '.') {
            if (label == p || p[-1] == '-') return 0;
            label = p+1;
            ++dots;
            number = 0;
        } else {
            if (p - label >= 63) return 0;
            if (*p >= '0' && *p <= '9') {
                if (p - label > 2 || (number = number*10 + *p - '0') > 255) ipv4 = 0;
            } else {
                if (*p < 160 && !(lower(*p) >= 'a' && lower(*p) <= 'z') &&
                    !(*p == '-' && p > label)) return 0;
                numeric = 0;
            }
        }
        ++p;
    }
    if (!dots) return p-label == 9 && matches(label, "localhost");
    if (label == p || p[-1] == '-') return 0;
    if (numeric) return dots == 3 && ipv4;
    if (p-label < 2) return 0;
    while (label < p) {
        if (*label < 160 && (lower(*label) < 'a' || lower(*label) > 'z')) return 0;
        ++label;
    }
    return 1;
}

static int url_byte(int c) {
    return c > 32 && (c < 127 || c > 160) && c != '"' && c != '\'' && c != '<' && c != '>';
}

static const char trailing[] = ".,;:!?)]}";

static int url_hit(const Byte *begin, int authority, int n, unsigned long offset) {
    if (!host(begin+authority, begin+n)) return 1;
    return hit(begin, n, offset);
}

static int extend_url(const Byte *p, int n) {
    struct Buffer *v = &pending.value;
    if (!n) return 1;
    if (!grow(v, v->size+n)) return limit(pending.offset);
    memcpy(v->data+v->size, p, n);
    v->size += n;
    return 1;
}

static const Byte *urls(const Byte *p, const Byte *end, int final) {
    struct Buffer *v = &pending.value;
    if (v->size) {
        const Byte *q = p;
        while (q < end && url_byte(*q)) ++q;
        if (!extend_url(p, q-p)) return end;
        p = q;
        if (p == end && !final) return end;
        while (v->size > pending.host && strchr(trailing, v->data[v->size-1])) --v->size;
        if (!url_hit(v->data, pending.host, v->size, pending.offset)) return end;
        drop(v);
    }
    while (p < end) {
        const Byte *colon = seek_byte(p, end, ':', 0);
        const Byte *begin, *q, *stop;
        if (end - colon < 3) {
            if (final) return end;
            return colon-p > 5 ? colon-5 : p;
        }
        if (colon[1] != '/' || colon[2] != '/' || !(begin = scheme(p, colon))) {
            p = colon + 1;
            continue;
        }
        q = colon + 3;
        while (q < end && url_byte(*q)) ++q;
        if (q == end && !final && end - begin <= URL_PREFIX) return begin;
        stop = q;
        while (stop > colon + 3 && strchr(trailing, stop[-1])) --stop;
        if (q == end && !final) {
            pending.host = colon + 3 - begin;
            pending.offset = bytes + (begin - block) * width;
            extend_url(begin, q-begin);
            return end;
        }
        if (!url_hit(begin, colon+3-begin, stop-begin, bytes + (begin - block) * width))
            return end;
        p = q;
    }
    return end;
}

static void petscii(Byte *p, int n) {
    while (n--) {
        int c = *p;
        if (c >= 192) c -= c < 224 ? 96 : 64;
        if (c == 92) c = 163;
        else if (decoding == 2 && c >= 65 && c <= 90) c += 32;
        else if (decoding == 2 && c >= 97 && c <= 122) c -= 32;
        else if (c >= 128 && c < 160) c = 0;
        else if (c == 160) c = ' ';
        else if (c >= 96) c = '.';
        *p++ = (Byte)c;
    }
}

static void utf16(Byte *p, int n) {
    int lo = decoding == 4;
    const Byte *s = p;
    while (n--) {
        *p++ = s[1-lo] ? 0 : s[lo];
        s += 2;
    }
}

#ifdef SR_FAST68K
static int next_block(void) {
    int n, keep = carry + odd;
    if (!window) return Read(input, block+keep, CHUNK);
    if (cursor == window_end) {
        if (used > budget/2 || available() < leave+WINDOW) {
            if (keep) memcpy(small, block, keep);
            unbuffer();
            return Read(input, block+keep, CHUNK);
        }
        cursor = window+PREFIX;
        if (keep) memmove(cursor-keep, block, keep);
        block = cursor-keep;
        n = Read(input, cursor, WINDOW);
        if (n <= 0) return n;
        window_end = cursor+n;
    }
    n = window_end-cursor;
    if (n > CHUNK) n = CHUNK;
    cursor += n;
    return n;
}
#endif

#ifdef __amigaos4__
static int read_at, read_end;

static int next_block(Byte *dest) {
    static Byte buffer[65536] __attribute__((aligned(32)));
    int n;
    if (read_at == read_end) {
        n = Read(input, buffer, sizeof buffer);
        if (n <= 0) return n;
        read_at = 0;
        read_end = n;
    }
    n = read_end - read_at;
    if (n > CHUNK) n = CHUNK;
    memcpy(dest, buffer+read_at, n);
    read_at += n;
    return n;
}
#endif

#ifdef SR_WARPOS
static void consume(const Byte *data, int count) {
#else
void sr_step(void) {
#endif
    const Byte *end, *next;
    int n, final;
    Byte tail = 0;
    if (!sr_busy() || paused) return;
#ifdef SR_CLASSIC
    if (rx.waiting) {
        if (rx_pump() && rx.last) goto done;
        return;
    }
    if (example) {
        n = example == 1 ? sizeof sample-1 : 0;
        if (n) memcpy(block, sample, n);
        example = 2;
        goto consume_data;
    }
    if (arc) {
        if (!arc->active) {
            n = entry();
            if (n == NEXT) return;
            if (n == DONE) {
                bytes = arc->total;
                *current = 0;
                finish("DONE", 0);
                return;
            }
            if (n < 0) { finish(archive_error(n), 10); return; }
            strcpy(current, arc->name);
            bytes = carry = odd = 0;
            source = NULL;
            decoding = encoding;
            width = decoding >= 3 ? 2 : 1;
            if (regex_mode) rx_reset();
        }
        n = archive_chunk(block+carry+odd);
        if (n == NEXT) return;
        if (n < 0) { bytes = arc->done; finish(archive_error(n), 10); return; }
        if (!encoding && arc->done == (unsigned)n && n >= 2) {
            if (block[0] == 255 && block[1] == 254) decoding = 3;
            if (block[0] == 254 && block[1] == 255) decoding = 4;
            if (decoding) width = 2;
        }
        goto consume_data;
    }
#endif
#ifdef SR_WARPOS
    n = count;
    if (n > 0) memcpy(block+carry+odd, data, n);
#elif defined(SR_FAST68K)
    n = next_block();
#elif defined(__amigaos4__)
    n = next_block(block+carry+odd);
#elif defined(SR_AMIGADOS)
    n = Read(input, block+carry+odd, CHUNK);
#else
    n = (int)fread(block+carry+odd, 1, CHUNK, input);
    if (ferror(input)) n = -1;
#endif
#ifdef SR_CLASSIC
consume_data:
#endif
    if (n < 0 || bytes > ULONG_MAX - (unsigned)(n + odd + carry*width)) {
        finish("ERROR", 10);
        return;
    }
    final = n == 0;
    if (width == 2) {
        n += odd;
        odd = n & 1;
        if (odd) tail = block[carry+n-1];
        n >>= 1;
        utf16(block+carry, n);
    } else if (decoding) petscii(block+carry, n);
    end = block+carry+n;
#ifdef SR_CLASSIC
    if (regex_mode) {
        bytes += n*width;
        if (rx_feed(block, n, final) && final) goto done;
#ifdef SR_FAST68K
        if (window) block = cursor-odd;
#endif
        if (sr_busy() && odd) block[0] = tail;
        return;
    }
#endif
    next = length ? literal(block, end) : urls(block, end, final);
    if (!sr_busy()) return;
    bytes += (n + carry)*width;
    if (final) {
#ifdef SR_CLASSIC
done:
#endif
        if (odd) { ++bytes; finish("ERROR", 10); }
#ifdef SR_CLASSIC
        else if (arc) {
            int i;
            arc->active = 0;
            arc->total += arc->plain;
            arc->progress = arc->data+arc->span;
            give(dc);
            dc = NULL;
            for (i = arc->saved; i < stored; ++i) show(i);
            *current = 0;
        }
#endif
        else finish("DONE", 0);
        return;
    }
    carry = end - next;
    bytes -= carry*width;
#ifdef SR_FAST68K
    if (window) block = cursor-carry-odd;
#endif
    if (carry && block != next) memmove(block, next, carry);
    if (odd) block[carry] = tail;
}

#ifdef SR_WARPOS
unsigned long sr_poll(unsigned long mask) {
    static Byte small[65536];
    Byte *buffer = ahead ? ahead : small;
    struct {
        APTR exec, dos;
        ULONG mask, signals;
        BPTR file;
        APTR data;
        LONG size, error;
    } io;
    typedef char check_io[sizeof io == 32 && SIGBREAKF_CTRL_C == 4096 ? 1 : -1];
    int i, got;
    if (!input) return 0;
    io.error = 0;
    io.mask = mask | SIGBREAKF_CTRL_C;
    if (UtilityBase) {
        io.exec = SysBase;
        io.dos = DOSBase;
        io.file = input;
        io.data = buffer;
        io.size = ahead ? capacity : sizeof small;
        io.signals = 0;
        got = (LONG)CallHookPkt(&pull, NULL, &io);
    } else {
        io.signals = SetSignal(0, io.mask);
        got = io.signals & SIGBREAKF_CTRL_C ? 0 : Read(input, buffer, sizeof small);
    }
    if (io.signals & SIGBREAKF_CTRL_C) return io.signals;
    if (got <= 0) consume(buffer, io.error ? -1 : got);
    for (i = 0; i < got && input; i += CHUNK)
        consume(buffer+i, got-i < CHUNK ? got-i : CHUNK);
    if (io.error && input) consume(buffer, -1);
    if (input && UtilityBase && !capacity && got == (int)sizeof small) {
        capacity = mask ? 262144 : 1048576;
#ifndef SR_SMALL_BUFFER
        ahead = AllocVec(capacity, MEMF_PUBLIC);
#endif
    }
    return io.signals;
}
#endif

void sr_release(void) {
    if (sr_busy()) finish("CANCELLED", 5);
    sr_replied();
    clear_rows();
    budget = 0;
}

static int scan(const char *name) {
    if (!name) {
        example = 1;
        name = "<Example>";
    } else {
#ifdef SR_AMIGADOS
        input = Open((STRPTR)name, MODE_OLDFILE);
#else
        input = fopen(name, "rb");
#endif
        if (!input) return 0;
    }
#ifdef SR_WARPOS
    capacity = 0;
#elif defined(__amigaos4__)
    read_at = read_end = 0;
#endif
    strcpy(path, name);
    clear_rows();
    allowance();
    carry = code = odd = 0;
    decoding = encoding;
    width = encoding >= 3 ? 2 : 1;
    *current = 0;
    packed_scan = 0;
    bytes = 0;
#ifdef SR_CLASSIC
    {
        int type = example ? RAW : family(name), rc;
        packed_scan = type != RAW;
        rc = open_archive(type);
        if (rc < 0) { finish(archive_error(rc), 10); return -2; }
    }
    if (regex_mode) {
        if (compile(find, 1)) { finish("MEMORY", 10); return -2; }
        rx_reset();
    }
#endif
#ifdef SR_FAST68K
    if (!arc && budget >= 32UL*WINDOW && sr_file_size() > CHUNK)
        window = take(WINDOW+PREFIX);
#endif
#ifdef SR_ASM
    prepare_text();
#endif
    state = "RUNNING";
    return 1;
}

static Byte *decimal(Byte *p, unsigned long value) {
    Byte rev[3*sizeof(value)];
    int n = 0;
    do {
        unsigned long next = value/10;
        rev[n++] = '0'+value-next*10;
        value = next;
    } while (value);
    do *p++ = rev[--n]; while (n);
    *p++ = '\t';
    return p;
}

static int write_rows(FILE *out) {
    int i, ok = 1;
    Byte *p = block;
    /* Only idle scans can export. Reuse the read buffer. */
    for (i = 0; i < shown; ++i) {
        struct Row *row = visible(i);
        struct Origin *origin = row->origin;
        int n = row->length;
        if (block+CHUNK-p < (origin ? 320 : 32)) {
            if (fwrite(block, 1, p-block, out) != (size_t)(p-block)) { ok = 0; break; }
            p = block;
        }
        if (origin) {
            int k = strlen(origin->name);
            p = decimal(p, origin->number);
            memcpy(p, origin->name, k);
            p += k;
            *p++ = '\t';
        }
        p = decimal(p, row->offset);
        if (n >= block+CHUNK-p) {
            if (fwrite(block, 1, p-block, out) != (size_t)(p-block) ||
                fwrite(row->text, 1, n, out) != (size_t)n) { ok = 0; break; }
            p = block;
        } else {
            memcpy(p, row->text, n);
            p += n;
        }
        *p++ = '\n';
    }
    if (ok && p > block && fwrite(block, 1, p-block, out) != (size_t)(p-block)) ok = 0;
    if (fflush(out) || ferror(out)) ok = 0;
    if (fclose(out)) ok = 0;
    return ok;
}

enum { TSV, TXT, CSV, JSON, PRESET };

#ifdef SR_CLASSIC
static int load_preset(const char *name) {
    char buf[SR_TEXT+64], *p, *part[6];
    int i, n, f, e, c, r;
    FILE *in = fopen(name, "rb");
    if (!in) return 0;
    n = fread(buf, 1, sizeof buf, in);
    i = ferror(in);
    if (fclose(in) || i || !n || n >= (int)sizeof buf) return 0;
    p = buf;
    for (i = 0; i < 6; ++i) {
        part[i] = p;
        while (p < buf+n && (Byte)*p >= 32) ++p;
        if (p == buf+n || *p != '\n') return 0;
        *p++ = 0;
    }
    if (p != buf+n || strcmp(part[0], "StringRipper 1") || strlen(part[5]) > SR_TEXT)
        return 0;
    for (f = AUTO; f <= DMS && strcmp(part[1], formats[f]); ++f) {}
    for (e = 0; e < 5 && strcmp(part[2], modes[e]); ++e) {}
    if (f > DMS || e == 5) return 0;
    c = !strcmp(part[3], "CASE");
    r = !strcmp(part[4], "REGEX");
    if ((!c && strcmp(part[3], "FOLD")) || (!r && strcmp(part[4], "FIND"))) return 0;
    if (r) {
        int old = sensitive, bad;
        sensitive = c;
        bad = !*part[5] || compile(part[5], 0) != NULL;
        sensitive = old;
        if (bad) return 0;
    }
    format = f;
    encoding = e;
    sensitive = c;
    regex_mode = r;
    strcpy(find, part[5]);
    length = strlen(find);
    return 1;
}

static void quoted(FILE *out, const char *s, int csv) {
    const char *p = s;
    fputc('"', out);
    if (csv) {
        while (*p == ' ' || *p == '\t') ++p;
        if (*p && strchr("=+-@", *p)) fputc('\'', out);
    }
    for (p = s; *p; ++p) {
        int c = (Byte)*p;
        if (c == '"' || (!csv && (c == '\\' || c < 32 || c >= 127))) {
            if (p > s) fwrite(s, 1, p-s, out);
            if (c == '"' || c == '\\') {
                fputc(csv ? '"' : '\\', out);
                fputc(c, out);
            } else fprintf(out, "\\u%04x", c);
            s = p+1;
        }
    }
    if (p > s) fwrite(s, 1, p-s, out);
    fputc('"', out);
}

static int report(FILE *out, int kind) {
    int i, ok, csv = kind == CSV;
    if (kind == PRESET) {
        fprintf(out, "StringRipper 1\n%s\n%s\n%s\n%s\n%s\n", sr_format(), sr_mode(),
                sensitive ? "CASE" : "FOLD", regex_mode ? "REGEX" : "FIND", find);
    } else {
        if (csv) fputs("file,member,name,offset,length,count,value\r\n", out);
        if (kind == JSON) fputc('[', out);
        for (i = 0; i < shown && !ferror(out); ++i) {
            if (kind == TXT) {
                fputs(sr_row(i), out);
                fputc('\n', out);
                continue;
            }
            if (!csv) fputs(i ? ",\n{\"file\":" : "\n{\"file\":", out);
            quoted(out, path, csv);
            fprintf(out, csv ? ",%d," : ",\"member\":%d,\"name\":", sr_number(i));
            quoted(out, sr_member(i), csv);
            fprintf(out, csv ? ",%lu,%d,%d," :
                    ",\"offset\":%lu,\"length\":%d,\"count\":%d,\"value\":",
                    sr_offset(i), sr_length(i), sr_copies(i));
            quoted(out, sr_row(i), csv);
            fputs(csv ? "\r\n" : "}", out);
        }
        if (kind == JSON) fputs("\n]\n", out);
    }
    ok = !fflush(out) && !ferror(out);
    return !fclose(out) && ok;
}
#endif

static int write_file(FILE *out, int kind) {
#ifdef SR_CLASSIC
    if (kind != TSV) return report(out, kind);
#else
    (void)kind;
#endif
    return write_rows(out);
}

static int save(const char *name, int kind) {
    FILE *out;
#ifdef SR_AMIGADOS
    char dir[SR_PATH+24], temp[SR_PATH+32];
    int ok = 0, attempt;
    const char *leaf = name + strlen(name);
    BPTR lock;
    while (leaf > name && leaf[-1] != '/' && leaf[-1] != ':') --leaf;
    if (!*leaf) return 0;
    lock = Lock((STRPTR)name, SHARED_LOCK);
    if (lock) { UnLock(lock); return 0; }
    if (IoErr() != ERROR_OBJECT_NOT_FOUND) return 0;
    memcpy(dir, name, leaf-name);
    for (attempt = 0; attempt < 8; ++attempt) {
        sprintf(dir+(leaf-name), "SRout-%lx-%d", (unsigned long)rows, attempt);
        lock = CreateDir((STRPTR)dir);
        if (lock) break;
        if (IoErr() != ERROR_OBJECT_EXISTS) return 0;
    }
    if (!lock) return 0;
    UnLock(lock);
    sprintf(temp, "%s/rows", dir);
    out = fopen(temp, "wb");
    if (out && write_file(out, kind)) ok = Rename((STRPTR)temp, (STRPTR)name);
    if (!ok) DeleteFile((STRPTR)temp);
    DeleteFile((STRPTR)dir);
    return ok;
#else
    out = fopen(name, "wbx");
    if (!out) return 0;
    if (write_file(out, kind)) return 1;
    remove(name);
    return 0;
#endif
}

static int result(int rc, const char *text, char *reply, int capacity) {
    if (reply && capacity > 0) {
        size_t n = strlen(text);
        if (n >= (size_t)capacity) n = capacity-1;
        memcpy(reply, text, n);
        reply[n] = 0;
    }
    return rc;
}

#define REPLY(rc,text) return result(rc, text, reply, capacity)

static int row_request(const char *cmd, const char *arg, char *reply, int capacity, int window) {
    int i, n;
    char prefix[32], *line;
    const char *s, *p = arg;
    int part = equal(cmd, "PART"), count, size;
    i = read_number(&p, shown)-1;
    if (i < 0 || (!part && *p)) REPLY(10, "Invalid row");
    count = sr_length(i);
    if (equal(cmd, "INFO")) {
        sprintf(prefix, "%lu\t%d", sr_offset(i), count);
        REPLY(0, prefix);
    }
    if (part) {
        int from = read_number(&p, count-1);
        int want = read_number(&p, 16384);
        if (from < 0 || want < 1 || *p) REPLY(10, "Invalid range");
        prefix[0] = 0;
        s = sr_row(i)+from;
        count -= from;
        if (count > want) count = want;
    } else if (equal(cmd, "MEMBER")) {
        if (!sr_number(i)) REPLY(0, "");
        sprintf(prefix, "%d\t", sr_number(i));
        s = sr_member(i);
        count = strlen(s);
    } else {
        sprintf(prefix, "%lu\t", sr_offset(i));
        s = sr_row(i);
    }
    n = strlen(prefix);
    if (window && count+n > 65535) REPLY(10, "GET too long. Use INFO and PART");
    size = n + count + 1;
    line = reply;
    if (!reply || size > capacity) {
        line = long_reply = take(size);
        if (!line) REPLY(10, "Not enough memory for reply");
    }
    memcpy(line, prefix, n);
    memcpy(line+n, s, count);
    line[n+count] = 0;
    if (long_reply && reply && capacity) *reply = 0;
    return 0;
}

static int idle_request(const char *cmd, const char *arg, int n, char *reply, int capacity) {
    int i;
#ifdef SR_CLASSIC
    if (equal(cmd, "SCOPE")) {
        int last = scope;
        if (equal(arg, "VALUE")) scope = 0;
        else if (equal(arg, "FILE")) scope = 1;
        else REPLY(10, "Expected VALUE or FILE");
        if (filter_len && scope != last) rebuild();
        REPLY(0, sr_status());
    }
    if (equal(cmd, "ORDER")) {
        int last = order;
        if (equal(arg, "INPUT")) order = 0;
        else if (equal(arg, "VALUE")) order = 1;
        else if (equal(arg, "FILE")) order = 2;
        else if (equal(arg, "OFFSET")) order = 3;
        else REPLY(10, "Expected INPUT, VALUE, FILE or OFFSET");
        if (order != last) {
            if (unique || order) arrange(order, unique);
            else collect();
        }
        REPLY(0, sr_status());
    }
    if (equal(cmd, "UNIQUE")) {
        int last = unique;
        if (equal(arg, "ON")) {
            if (!copies && stored && !(copies = take(sizeof(*copies)*stored)))
                REPLY(10, "Not enough memory to count copies");
            unique = 1;
        } else if (equal(arg, "OFF")) {
            give(copies);
            copies = NULL;
            unique = 0;
        } else REPLY(10, "Expected ON or OFF");
        if (unique != last) rebuild();
        REPLY(0, sr_status());
    }
    if (equal(cmd, "COUNT")) {
        char line[16];
        const char *p = arg;
        i = read_number(&p, shown)-1;
        if (i < 0 || *p) REPLY(10, "Invalid row");
        sprintf(line, "%d", sr_copies(i));
        REPLY(0, line);
    }
    if (equal(cmd, "CLEAR") && !n) {
        sr_release();
        packed_scan = code = 0;
        bytes = 0;
        *path = *current = 0;
        state = "IDLE";
        REPLY(0, sr_status());
    }
    if (equal(cmd, "DEMO") && !n) {
        int ok = scan(NULL);
        REPLY(ok < 0 ? 10 : 0, sr_status());
    }
#endif
    if (equal(cmd, "SCAN")) {
        int ready = n ? scan(arg) : 0;
        if (ready < 0) REPLY(10, sr_status());
        if (!ready) REPLY(10, "Cannot open input");
        REPLY(0, sr_status());
    }
#ifdef SR_CLASSIC
    if (equal(cmd, "LOADPRESET")) {
        if (!n || !load_preset(arg)) REPLY(10, "Cannot load preset");
        REPLY(0, "Preset loaded");
    }
    if (equal(cmd, "EXPORTTXT") || equal(cmd, "EXPORTCSV") ||
        equal(cmd, "EXPORTJSON") || equal(cmd, "SAVEPRESET")) {
        int kind = equal(cmd, "EXPORTTXT") ? TXT : equal(cmd, "EXPORTCSV") ? CSV :
                   equal(cmd, "EXPORTJSON") ? JSON : PRESET;
        if (!n || !save(arg, kind)) REPLY(10, "Cannot create new file");
        REPLY(0, "Saved");
    }
#endif
    if (equal(cmd, "EXPORT")) {
        if (!n || !save(arg, TSV)) REPLY(10, "Cannot create new file");
        REPLY(0, "Saved");
    }
#ifdef SR_CLASSIC
    if (equal(cmd, "ARCHIVE")) {
        for (i = AUTO; i <= DMS; ++i) {
            if (equal(arg, formats[i])) { format = i; REPLY(0, formats[i]); }
        }
        REPLY(10, "Expected AUTO, RAW, ZIP, LHA, ADF or DMS");
    }
    if (equal(cmd, "REGEX")) {
        const char *why;
        if (!n || n > SR_TEXT) REPLY(10, "Expected regex of 1-127 bytes");
        why = compile(arg, 0);
        if (why) REPLY(10, why);
        strcpy(find, arg);
        length = n;
        regex_mode = 1;
        REPLY(0, "Regex");
    }
#endif
    if (equal(cmd, "FIND")) {
        if (n > SR_TEXT) REPLY(10, "Find text too long");
        strcpy(find, arg);
        length = n;
        regex_mode = 0;
        REPLY(0, n ? "Literal" : "URLs");
    }
    if (equal(cmd, "MODE")) {
        for (i = 0; i < (int)(sizeof(modes)/sizeof(modes[0])); ++i) {
            if (equal(arg, modes[i])) { encoding = i; REPLY(0, modes[i]); }
        }
        REPLY(10, "Expected ASCII, PETSCII, SHIFTED, UTF16LE or UTF16BE");
    }
    if (equal(cmd, "CASE")) {
        if (!equal(arg, "ON") && !equal(arg, "OFF")) REPLY(10, "Expected ON or OFF");
        sensitive = equal(arg, "ON");
        REPLY(0, sensitive ? "ON" : "OFF");
    }
    REPLY(10, "Unknown command or invalid arguments");
}

static int request(const char *command, char *reply, int capacity, int window) {
    char cmd[16], arg[SR_PATH+1];
    const char *start;
    int i, n;
    sr_replied();
    if (!command) REPLY(10, "Missing command");
    while (*command == ' ') ++command;
    start = command;
    while (*command && *command != ' ' && *command != '\t') ++command;
    if (command-start >= (int)sizeof(cmd)) REPLY(10, "Unknown command");
    memcpy(cmd, start, command-start);
    cmd[command-start] = 0;
    while (*command == ' ' || *command == '\t') ++command;
    n = strlen(command);
    while (n && command[n-1] == ' ') --n;
    if (*command == '"') {
        if (n < 2 || command[n-1] != '"') REPLY(10, "Unclosed quote");
        ++command;
        n -= 2;
    }
    if (n > SR_PATH) REPLY(10, "Argument too long");
    for (i = 0; i < n; ++i) if ((Byte)command[i] < 32) REPLY(10, "Invalid character");
    memcpy(arg, command, n);
    arg[n] = 0;

    if (equal(cmd, "STATUS") && !n) REPLY(0, sr_status());
    if (equal(cmd, "CANCEL") && !n) {
        if (!sr_busy()) REPLY(5, "Idle");
        finish("CANCELLED", 5);
        REPLY(0, sr_status());
    }
#ifdef SR_CLASSIC
    if (!n && (equal(cmd, "PAUSE") || equal(cmd, "RESUME"))) {
        if (!sr_busy()) REPLY(5, "Idle");
        paused = equal(cmd, "PAUSE");
        state = paused ? "PAUSED" : "RUNNING";
        REPLY(0, sr_status());
    }
#endif
    if (equal(cmd, "MEMORY") && !n) {
        char line[80];
        sprintf(line, "%lu/%lu bytes", used, budget);
        REPLY(0, line);
    }
    if (equal(cmd, "CURRENT") && !n) REPLY(0, current);
    if (equal(cmd, "GET") || equal(cmd, "MEMBER") || equal(cmd, "INFO") || equal(cmd, "PART"))
        return row_request(cmd, arg, reply, capacity, window);
    if (equal(cmd, "FILTER")) {
        if (n > SR_TEXT) REPLY(10, "Filter too long");
        strcpy(filter, arg);
        filter_len = n;
        filter_key = lower((Byte)filter[0]);
        filter_mask = filter_key >= 'a' && filter_key <= 'z' ? 32 : 0;
        rebuild();
        REPLY(0, sr_status());
    }
    if (sr_busy()) REPLY(10, "Busy");
    return idle_request(cmd, arg, n, reply, capacity);
}

int sr_command(const char *command, char *reply, int capacity) {
    return request(command, reply, capacity, 0);
}

int sr_window_command(const char *command, char *reply, int capacity) {
    return request(command, reply, capacity, 1);
}
