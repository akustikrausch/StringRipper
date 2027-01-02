enum { AUTO, RAW, ZIP, LHA, ADF, DMS };
enum { BAD = -1, NEXT = -2, DONE = -3, UNSUPPORTED = -4, NOMEM = -5, LARGE = -6 };
enum { STORE, DEFLATE, LH4, LH5, LH6, LH7, SKIP };
#define PACK_MAX (32UL*1024*1024)
#define FILE_MAX (8UL*1024*1024)

struct Archive {
    unsigned long size, pos, next, end, data, span, progress, packed, plain, done, total, check, crc;
    unsigned long table[256];
    int type, method, count, number, active, saved, space;
    struct Pool *pool;
    char *start;
    char name[256];
    Byte buf[1046];
};

static struct Archive *arc;
static const char *formats[] = { "AUTO", "RAW", "ZIP", "LHA", "ADF", "DMS" };
static int format;

static int family(const char *name) {
    const char *ext;
    if (format) return format;
    ext = strrchr(name, '.');
    if (!ext) return RAW;
    if (equal(ext, ".zip")) return ZIP;
    if (equal(ext, ".lha") || equal(ext, ".lzh")) return LHA;
    if (equal(ext, ".adf")) return ADF;
    if (equal(ext, ".dms")) return DMS;
    return RAW;
}

static unsigned word(const Byte *p) {
    return p[0] | p[1]<<8;
}

static unsigned long dword(const Byte *p) {
    return word(p) | ((unsigned long)word(p+2)<<16);
}

static int read_all(Byte *p, int n) {
    while (n > 0) {
#ifdef SR_AMIGADOS
        int k = Read(input, p, n);
#else
        int k = fread(p, 1, n, input);
#endif
        if (k <= 0) return 0;
        p += k;
        n -= k;
    }
    return 1;
}

static int fetch(unsigned long pos, Byte *p, int n) {
    if (pos > arc->size || n < 0 || (unsigned long)n > arc->size-pos) return 0;
#ifdef SR_AMIGADOS
    if (Seek(input, pos, OFFSET_BEGINNING) < 0) return 0;
#else
    if (fseek(input, pos, SEEK_SET)) return 0;
#endif
    return read_all(p, n);
}

static unsigned long checksum(unsigned long c, const Byte *data, int n) {
    while (n--) c = arc->table[(c ^ *data++) & 255] ^ (c >> 8);
    return c;
}

static int directory(void) {
    Byte *buf = arc->buf;
    unsigned long left = arc->size, at;
    while (left >= 22 && arc->size-left <= 65535) {
        int n = left < sizeof(arc->buf) ? left : sizeof(arc->buf), i;
        if (!fetch(left-n, buf, n)) return BAD;
        for (i = n-22; i >= 0; --i) {
            Byte *e = buf+i;
            if (e[0] != 'P' || dword(e) != 0x06054b50UL) continue;
            at = left-n+i;
            if (word(e+20) != arc->size-at-22) continue;
            if (dword(e+4) || word(e+8) != word(e+10)) return UNSUPPORTED;
            arc->count = word(e+10);
            arc->next = dword(e+16);
            arc->end = at;
            if (arc->count > 1024) return LARGE;
            if (arc->next > at || dword(e+12) != at-arc->next) return BAD;
            return 0;
        }
        left -= n-21;
    }
    return BAD;
}

static int clean_name(char *dest, const Byte *name, int n, int dir) {
    int i;
    if (n > 255) return 0;
    for (i = 0; i < n; ++i) {
        int c = name[i];
        if (c < 32 || (c >= 127 && c < 160)) return 0;
        dest[i] = c == '\\' || (dir && c == 255) ? '/' : c;
    }
    dest[n] = 0;
    return 1;
}

static int zip_name(char *dest, const Byte *s, int n, int utf8, int dos) {
    static const unsigned short cp437[] = {
        0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7,
        0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4, 0x00c5,
        0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9,
        0x00ff, 0x00d6, 0x00dc, 0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192,
        0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1, 0x00d1, 0x00aa, 0x00ba,
        0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb,
        0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
        0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
        0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
        0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
        0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b,
        0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
        0x03b1, 0x00df, 0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4,
        0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229,
        0x2261, 0x00b1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248,
        0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2, 0x25a0, 0x00a0
    };
    static const char digits[] = "0123456789ABCDEF";
    int i, out = 0;
    for (i = 0; i < n; ++i) {
        unsigned long c = s[i];
        if (utf8 && c >= 128) {
            int k = c < 0xc2 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : c < 0xf5 ? 3 : 0;
            unsigned long min = k == 1 ? 128 : k == 2 ? 2048 : 65536;
            if (!k || i+k >= n) return 0;
            c &= 63>>k;
            while (k--) {
                int next = s[++i];
                if ((next&0xc0) != 0x80) return 0;
                c = (c<<6) | (next&63);
            }
            if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return 0;
        } else if (dos && c >= 128) c = cp437[c-128];
        if (c < 32 || (c >= 127 && c < 160) || out >= 255) return 0;
        if (c <= 255) dest[out++] = c == '\\' ? '/' : c;
        else {
            int k = c <= 65535 ? 4 : 8;
            if (out+2+k > 255) return 0;
            dest[out++] = '\\';
            dest[out++] = k == 4 ? 'u' : 'U';
            while (k) dest[out++] = digits[(c>>(4*--k))&15];
        }
    }
    dest[out] = 0;
    return out;
}

static int zip_entry(void) {
    struct Archive *a = arc;
    Byte *h = a->buf, *local = h+46;
    unsigned n, flags, method, kind;
    unsigned long pos, start, skip, last;
    if (a->number == a->count) return a->next == a->end ? DONE : BAD;
    if (!fetch(a->next, h, 46) || dword(h) != 0x02014b50UL) return BAD;
    ++a->number;
    n = word(h+28);
    flags = word(h+8);
    method = word(h+10);
    skip = 46UL+n+word(h+30)+word(h+32);
    if (!n || n > 255 || a->next+skip > a->end) return BAD;
    if ((flags & ~0x080e) || word(h+34) || (method != 0 && method != 8)) return UNSUPPORTED;
    if (!fetch(a->next+46, local+30, n)) return BAD;
    if (!zip_name(a->name, local+30, n, flags&0x800, h[5] == 0)) return UNSUPPORTED;
    a->next += skip;
    pos = dword(h+42);
    if (!fetch(pos, local, 30) || dword(local) != 0x04034b50UL ||
        word(local+6) != flags || word(local+8) != method || word(local+26) != n) return BAD;
    if (!fetch(pos+30, local+286, n) || memcmp(local+30, local+286, n)) return BAD;
    start = pos+30+n+word(local+28);
    a->packed = dword(h+20);
    a->plain = dword(h+24);
    a->check = dword(h+16);
    if (start > a->pos || a->packed > a->pos-start) return BAD;
    last = start+a->packed;
    if (flags & 8) {
        if (last+12 > a->pos || !fetch(last, local, 12)) return BAD;
        if (dword(local) == 0x08074b50UL && memcmp(local, h+16, 12)) {
            if (last+16 > a->pos || !fetch(last+4, local, 12)) return BAD;
        }
        if (memcmp(local, h+16, 12)) return BAD;
    } else if (memcmp(local+14, h+16, 12)) return BAD;
    kind = h[5] == 3 ? h[41] & 0xf0 : 0;
    if (kind && kind != 0x40 && kind != 0x80) return UNSUPPORTED;
    if (a->name[strlen(a->name)-1] == '/' || kind == 0x40 || (h[38]&16))
        return a->plain ? BAD : NEXT;
    a->method = method ? DEFLATE : STORE;
    a->crc = 0xffffffffUL;
    a->data = start;
    return 0;
}

static int lha_entry(void) {
    struct Archive *a = arc;
    Byte *h = a->buf;
    unsigned long at = a->next, left = a->size-at, check = 0, sum = 0;
    int i, level, n, base, extra, size, path_len = 0, header_crc = -1;
    char dir[256];
    if (!left) return a->number ? DONE : BAD;
    if (left < 22) {
        if (!a->number || !fetch(at, h, left)) return BAD;
        for (i = 0; i < (int)left; ++i) if (h[i]) return BAD;
        return DONE;
    }
    if (++a->number > 1024) return LARGE;
    if (!fetch(at, h, 22)) return BAD;
    level = h[20];
    if (level > 2 || h[2] != '-' || h[6] != '-') return UNSUPPORTED;
    if (!memcmp(h+2, "-lh0-", 5) || !memcmp(h+2, "-lz4-", 5)) a->method = STORE;
    else if (!memcmp(h+2, "-lhd-", 5)) a->method = SKIP;
    else if (h[3] == 'l' && h[4] == 'h' && h[5] >= '4' && h[5] <= '7')
        a->method = LH4+h[5]-'4';
    else return UNSUPPORTED;
    a->packed = dword(h+7);
    a->plain = dword(h+11);
    a->name[0] = 0;
    if (level == 2) {
        size = word(h);
        base = 26;
        if (size < base || (unsigned long)size > left || !fetch(at+22, h+22, 4)) return BAD;
        a->check = word(h+21);
    } else {
        base = size = h[0]+2;
        n = h[21];
        if (base < 24+n+3*level || !fetch(at+22, h+22, base-22)) return BAD;
        for (i = 2; i < base; ++i) sum += h[i];
        if ((sum & 255) != h[1]) return BAD;
        if (!clean_name(a->name, h+22, n, 0)) return UNSUPPORTED;
        a->check = word(h+22+n);
    }
    extra = level ? word(h+base-2) : 0;
    if (level) check = checksum(0, h, base);
    at += base;
    while (extra) {
        if (extra < 3 || extra > (int)sizeof(a->buf) || at-a->next > 65535) return BAD;
        if (level == 1) {
            if ((unsigned)extra > a->packed) return BAD;
            a->packed -= extra;
        } else if (at+extra > a->next+size) return BAD;
        if (!fetch(at, h, extra)) return BAD;
        if (!*h) {
            if (extra < 5 || header_crc != -1) return BAD;
            header_crc = word(h+1);
            h[1] = h[2] = 0;
        } else if (*h == 1) {
            if (!clean_name(a->name, h+1, extra-3, 0)) return UNSUPPORTED;
        } else if (*h == 2) {
            if (!clean_name(dir, h+1, extra-3, 1)) return UNSUPPORTED;
            path_len = extra-3;
        } else if (*h == 0x42 || (*h == 0x50 && extra == 5 && (h[2]&0xf0) == 0xa0))
            return UNSUPPORTED;
        check = checksum(check, h, extra);
        at += extra;
        extra = word(h+extra-2);
    }
    if (level == 2) {
        if (at < a->next+size) {
            if (at+1 != a->next+size || !fetch(at++, h, 1) || *h) return BAD;
            check = checksum(check, h, 1);
        }
    }
    if (header_crc >= 0 && header_crc != (int)check) return BAD;
    if (at > a->size || a->packed > a->size-at) return BAD;
    a->data = at;
    a->next = at+a->packed;
    if (a->method == SKIP) return a->plain || a->packed ? BAD : NEXT;
    n = strlen(a->name);
    if (!n || n+path_len > 255) return UNSUPPORTED;
    if (path_len) {
        memmove(a->name+path_len, a->name, n+1);
        memcpy(a->name, dir, path_len);
    }
    a->crc = 0;
    return 0;
}

#include "inflate.h"
#include "disk.h"

static void discard_member(void) {
    source = NULL;
    if (!arc->saved) { clear_rows(); return; }
    while (pools != arc->pool) {
        struct Pool *p = pools;
        pools = p->next;
        give(p);
    }
    free_at = arc->start;
    free_bytes = arc->space;
    stored = arc->saved;
    while (pages > (stored+127)/128) give(rows[--pages]);
}

static void close_archive(void) {
    if (disk) {
        int i;
        for (i = 0; i < 80; ++i) give(disk->saved[i]);
        give(disk->deep);
        give(disk->cache);
        give(disk);
        disk = NULL;
    }
    give(dc);
    dc = NULL;
    give(arc);
    arc = NULL;
}

static int open_archive(int type) {
    long len;
    int i, j, rc;
    if (type == RAW) return 0;
#ifdef SR_AMIGADOS
    if (Seek(input, 0, OFFSET_END) < 0) return BAD;
    len = Seek(input, 0, OFFSET_BEGINNING);
#else
    if (fseek(input, 0, SEEK_END)) return BAD;
    len = ftell(input);
#endif
    if (len <= 0) return BAD;
    if ((unsigned long)len > PACK_MAX) return LARGE;
    arc = take(sizeof(*arc));
    if (!arc) return NOMEM;
    memset(arc, 0, sizeof(*arc));
    arc->size = len;
    arc->type = type;
    for (i = 0; i < 256; ++i) {
        unsigned long c = i;
        for (j = 0; j < 8; ++j)
            c = (c>>1) ^ ((c&1) ? (type == ZIP ? 0xedb88320UL : 0xa001UL) : 0);
        arc->table[i] = c;
    }
    if (type == ADF || type == DMS) return start_disk();
    if (type == ZIP) {
        rc = directory();
        if (rc) return rc;
        arc->pos = arc->next;
    }
    return 0;
}

static int entry(void) {
    struct Archive *a = arc;
    int rc = disk ? disk_entry() : a->type == ZIP ? zip_entry() : lha_entry();
    if (rc) return rc;
    if (a->plain > FILE_MAX || a->plain > PACK_MAX-a->total) return LARGE;
    if (a->method == STORE && a->packed != a->plain) return BAD;
    if (!disk && !fetch(a->data, NULL, 0)) return BAD;
    if (a->method != STORE && (rc = decoder()) != 0) return rc;
    a->span = a->packed;
    a->done = 0;
    a->active = 1;
    a->saved = stored;
    a->pool = pools;
    a->start = free_at;
    a->space = free_bytes;
    return 0;
}

static int archive_chunk(Byte *out) {
    struct Archive *a = arc;
    int n;
    if (disk) return disk_chunk(out);
    if (a->method == STORE) {
        n = a->packed > CHUNK ? CHUNK : a->packed;
        if (n && !read_all(out, n)) return BAD;
        a->done += n;
        a->packed -= n;
    } else {
        n = decode(out, 1024);
        if (n < 0) return n;
    }
    if (n) {
        a->crc = checksum(a->crc, out, n);
        return n;
    }
    if (a->done != a->plain ||
        (a->crc ^ (a->type == ZIP ? 0xffffffffUL : 0)) != a->check) return BAD;
    return 0;
}

static const char *archive_error(int reason) {
    if (reason == LARGE) return "ARCHIVE LIMIT";
    if (reason == UNSUPPORTED) return "UNSUPPORTED";
    if (reason == NOMEM) return "MEMORY";
    return "BAD ARCHIVE";
}
