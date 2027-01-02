struct Drawer {
    unsigned long block, next;
    int slot, prefix;
};

struct Disk {
    struct Drawer dir[33];
    Byte claimed[440];
    int depth, fast, blocks, header, index, entries, sequence;
    unsigned long link;
    int ready, first, last, track, step;
    unsigned long tracks[80];
    Byte *cache, *saved[80];
    struct Deep *deep;
    int pos, reset, mode, rle, left, seen, offset, tables;
    int crc, check, out, state, repeat, value, sum;
};

static struct Disk *disk;

static unsigned be16(const Byte *p) {
    return p[0]<<8 | p[1];
}

static unsigned long field32(const Byte *data, int n) {
    const Byte *p = data+4*n;
    return ((unsigned long)be16(p)<<16) | be16(p+2);
}

#include "tracks.h"

static int track(int number, int record) {
    struct Disk *d = disk;
    Byte h[20], buf[512];
    unsigned long pos = record ? arc->next : d->tracks[number];
    unsigned long check = 0;
    int n, i, left;
    if (!fetch(pos, h, sizeof h) || be16(h) != 0x5452 ||
        checksum(0, h, 18) != be16(h+18)) return BAD;
    n = be16(h+2);
    left = be16(h+6);
    if (!left || left > 32768 || pos+20+left > arc->size) return BAD;
    if (record) {
        if (n == 80 || n == 65535) {
            arc->next += 20+left;
            while (left) {
                int chunk = left > 512 ? 512 : left;
                if (!read_all(buf, chunk)) return BAD;
                check = checksum(check, buf, chunk);
                left -= chunk;
            }
            return check == be16(h+16) ? 0 : BAD;
        }
        if (n >= 80 || (d->last >= 0 && n != d->last+1)) return UNSUPPORTED;
        if (d->first == -1) d->first = n;
        d->last = n;
        d->tracks[n] = pos;
        arc->next += 20+left;
    } else if (n != number) return BAD;
    if (be16(h+10) != (unsigned)d->step) return UNSUPPORTED;
    if (h[13] >= 2) return record ? prepare_track(h) : BAD;
    if (!h[13] && left != d->step) return BAD;
    if (!(h[12]&1)) d->reset = 1;
    d->out = d->sum = d->state = 0;
    d->rle = h[13];
    while (left) {
        int chunk = left > 512 ? 512 : left;
        if (!read_all(buf, chunk)) return BAD;
        left -= chunk;
        check = checksum(check, buf, chunk);
        for (i = 0; i < chunk; ++i) if (!expand_byte(buf[i])) return BAD;
    }
    if (d->state || check != be16(h+16) || d->out != d->step ||
        (d->sum&65535) != be16(h+14)) return BAD;
    d->track = n;
    return 0;
}

static int sector(unsigned long n, Byte *data, int claim, int verify) {
    struct Disk *d = disk;
    if (n >= (unsigned)d->blocks) return BAD;
    if (claim) {
        int mask = 1<<(n&7);
        if (n < 2 || (d->claimed[n>>3]&mask)) return BAD;
        d->claimed[n>>3] |= mask;
    }
    if (d->cache) {
        int per = d->step>>9, t = n/per;
        if (t < d->first || t > d->last) return BAD;
        if (!d->tracks[t]) {
            Byte *saved = d->saved[t];
            int i = saved ? saved[n%per] : 0;
            if (i) memcpy(data, saved+per+((i-1)<<9), 512);
            else memset(data, 0, 512);
        } else {
            if (d->track != t && track(t, 0)) return BAD;
            memcpy(data, d->cache+((n%per)<<9), 512);
        }
    } else if (!fetch(n<<9, data, 512)) return BAD;
    if (verify) {
        int i;
        unsigned long sum = 0;
        for (i = 0; i < 128; ++i) sum += field32(data, i);
        if (sum & 0xffffffffUL) return BAD;
    }
    return 0;
}

static int start_disk(void) {
    Byte *h = arc->buf;
    if (arc->type == ADF && arc->size != 901120 && arc->size != 1802240) return BAD;
    disk = take(sizeof(*disk));
    if (!disk) return NOMEM;
    memset(disk, 0, sizeof(*disk));
    disk->blocks = arc->size>>9;
    if (arc->type == DMS) {
        if (arc->size > 4194304) return LARGE;
        if (!fetch(0, h, 56) || memcmp(h, "DMS!", 4) ||
            checksum(0, h+4, 50) != be16(h+54)) return BAD;
        if (h[11]&2) return UNSUPPORTED;
        disk->step = h[11]&16 ? 22528 : 11264;
        disk->cache = take(disk->step);
        if (!disk->cache) return NOMEM;
        disk->blocks = (disk->step>>9)*80;
        disk->first = disk->last = disk->track = -1;
        arc->next = 56;
    }
    return 0;
}

static int disk_root(void) {
    Byte *h = arc->buf;
    int root = disk->blocks/2;
    if (disk->left) {
        int rc = compressed_track();
        if (rc) return rc;
        disk->track = disk->last;
        rc = keep_track();
        return rc ? rc : NEXT;
    }
    if (disk->cache && arc->next < arc->size) {
        int rc = track(0, 1);
        arc->progress = arc->next-arc->packed;
        return rc ? rc : NEXT;
    }
    give(dc);
    dc = NULL;
    give(disk->deep);
    disk->deep = NULL;
    if (disk->first < 0) return BAD;
    if (disk->first) disk->fast = -1;
    else {
        if (sector(0, h, 0, 0)) return BAD;
        if (memcmp(h, "DOS", 3) || h[3] > 5) return UNSUPPORTED;
        disk->fast = h[3]&1;
    }
    if (sector(root, h, 1, 1) || field32(h, 0) != 2 || field32(h, 3) != 72 ||
        field32(h, 127) != 1) return BAD;
    disk->dir[0].block = root;
    disk->dir[0].slot = 6;
    disk->ready = 1;
    return NEXT;
}

static int file_list(const Byte *h) {
    unsigned long count = field32(h, 2);
    if (count > 72 || (!count && arc->plain)) return BAD;
    disk->index = 0;
    disk->entries = count;
    return 0;
}

static int disk_entry(void) {
    struct Disk *d = disk;
    struct Drawer *dir = d->dir+d->depth;
    Byte *h = arc->buf;
    unsigned long node, type;
    int n, i;
    if (!d->ready) return disk_root();
    if (!dir->next) {
        if (sector(dir->block, h, 0, 1)) return BAD;
        while (dir->slot < 78 && !dir->next) dir->next = field32(h, dir->slot++);
        if (!dir->next) {
            if (!d->depth) return DONE;
            --d->depth;
            return NEXT;
        }
    }
    if (++arc->number > 1024) return LARGE;
    node = dir->next;
    if (sector(node, h, 1, 1) || field32(h, 0) != 2 || field32(h, 1) != node ||
        field32(h, 125) != dir->block) return BAD;
    dir->next = field32(h, 124);
    n = h[432];
    if (!n || n > 30) return BAD;
    if (n+dir->prefix > 255) return LARGE;
    for (i = 0; i < n; ++i) {
        int c = h[433+i];
        if (c < 32 || (c >= 127 && c < 160) || c == '/' || c == ':') return BAD;
        arc->name[dir->prefix+i] = c;
    }
    n += dir->prefix;
    arc->name[n] = 0;
    type = field32(h, 127);
    if (type == 2) {
        if (d->depth >= 32 || n >= 255) return LARGE;
        arc->name[n++] = '/';
        dir = d->dir+(++d->depth);
        dir->block = node;
        dir->prefix = n;
        dir->next = 0;
        dir->slot = 6;
        return NEXT;
    }
    if (type != 0xfffffffdUL) return UNSUPPORTED;
    d->header = node;
    d->link = field32(h, 4);
    d->sequence = 0;
    arc->plain = field32(h, 81);
    if (arc->plain > ((unsigned long)d->blocks<<9)) return BAD;
    arc->data = arc->total;
    arc->method = STORE;
    arc->packed = arc->plain;
    return file_list(h);
}

static int disk_chunk(Byte *out) {
    Byte *h = arc->buf, *data = h+512;
    struct Disk *d = disk;
    unsigned long n, sector_no;
    if (d->index == d->entries) {
        unsigned long ext = field32(h, 126);
        if (!ext)
            return arc->done == arc->plain && (d->fast || !d->link) ? 0 : BAD;
        if (arc->done == arc->plain || sector(ext, h, 1, 1) ||
            field32(h, 0) != 16 || field32(h, 125) != (unsigned)d->header ||
            field32(h, 127) != 0xfffffffdUL || file_list(h)) return BAD;
    }
    if (arc->done >= arc->plain) return BAD;
    sector_no = field32(h, 77-d->index++);
    if (sector(sector_no, data, 1, d->fast == 0)) return BAD;
    if (d->fast < 0) {
        if (field32(data, 0) != 8 || sector(sector_no, data, 0, 1)) return UNSUPPORTED;
        d->fast = 0;
    }
    n = d->fast ? 512 : 488;
    if (n > arc->packed) n = arc->packed;
    if (!d->fast) {
        if (sector_no != d->link || field32(data, 0) != 8 ||
            field32(data, 1) != (unsigned)d->header ||
            field32(data, 2) != (unsigned)++d->sequence || field32(data, 3) != n) return BAD;
        d->link = field32(data, 4);
    }
    memcpy(out, data+(d->fast ? 0 : 24), n);
    arc->done += n;
    arc->packed -= n;
    return n;
}
