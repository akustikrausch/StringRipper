enum { LEAVES = 314, NODES = 627, ROOT_NODE = 626 };

struct Deep {
    unsigned short freq[NODES+1], child[NODES], parent[NODES+LEAVES];
};

static void parent(struct Deep *d, int i) {
    int c = d->child[i];
    d->parent[c] = i;
    if (c < NODES) d->parent[c+1] = i;
}

static void balance(struct Deep *d, int reset) {
    int i, j = 0, at;
    for (i = 0; i < (reset ? LEAVES : NODES); ++i) {
        if (!reset && d->child[i] < NODES) continue;
        d->freq[j] = reset ? 1 : (d->freq[i]+1)>>1;
        d->child[j++] = reset ? NODES+i : d->child[i];
    }
    for (i = 0; j < NODES; i += 2, ++j) {
        int f = d->freq[i]+d->freq[i+1];
        for (at = j; at && f < d->freq[at-1]; --at) {
            d->freq[at] = d->freq[at-1];
            d->child[at] = d->child[at-1];
        }
        d->freq[at] = f;
        d->child[at] = i;
    }
    for (i = 0; i < NODES; ++i) parent(d, i);
    d->freq[NODES] = 65535;
}

static int deep_code(struct Deep *d) {
    int i = d->child[ROOT_NODE], leaf;
    while (i < NODES) i = d->child[i+get_bits(1)];
    leaf = i;
    if (d->freq[ROOT_NODE] == 32768) balance(d, 0);
    for (;;) {
        int j, child, f;
        i = d->parent[i];
        f = ++d->freq[i];
        if (i == ROOT_NODE) break;
        if (f <= d->freq[i+1]) continue;
        for (j = i+1; f > d->freq[j+1]; ++j) {}
        d->freq[i] = d->freq[j];
        d->freq[j] = f;
        child = d->child[i];
        d->child[i] = d->child[j];
        d->child[j] = child;
        parent(d, i);
        parent(d, j);
        i = j;
    }
    return leaf-NODES;
}

static int distance_bits(int k) {
    static const Byte width[] = {7,7,8,8,8,9,9,9,9,10,10,10,11,11,11,12};
    return width[k];
}

static int distance_base(int k) {
    static const unsigned short base[] = {
        0,128,256,512,768,1024,1536,2048,2560,3072,4096,5120,6144,8192,10240,12288
    };
    return base[k];
}

static int read_distance(void) {
    int k = get_bits(4);
    return distance_base(k) + get_bits(distance_bits(k));
}

static int heavy_tree(struct Tree *t, int width, int length, int max) {
    int i, n = get_bits(width);
    if (!n) {
        t->single = get_bits(width);
        return !dc->error && t->single < max;
    }
    if (n > max) return 0;
    for (i = 0; i < n; ++i) dc->lengths[i] = get_bits(length);
    return !dc->error && tree(t, n, 0);
}

static int prepare_track(const Byte *h) {
    struct Disk *d = disk;
    int mode = h[13], flags = h[12], size = be16(h+8);
    if (mode > 6) return UNSUPPORTED;
    if (!dc) {
        dc = take(sizeof(*dc)+16384);
        if (!dc) return NOMEM;
        d->reset = 1;
    }
    if (d->reset) {
        memset(dc->window, 0, 16384);
        d->pos = 0;
        give(d->deep);
        d->deep = NULL;
    }
    dc->bits = dc->have = dc->read = dc->last = dc->error = 0;
    dc->mask = mode == 2 ? 255 : mode == 5 ? 4095 : mode == 6 ? 8191 : 16383;
    arc->packed = be16(h+6);
    arc->crc = 0;
    d->mode = mode;
    d->reset = !(flags&1);
    d->rle = mode < 5 || (flags&4);
    d->left = d->rle ? size : d->step;
    if (!d->left || d->left > 32768) return BAD;
    d->crc = be16(h+16);
    d->check = be16(h+14);
    d->sum = d->out = d->state = 0;
    if (mode == 4 && !d->deep) {
        d->deep = take(sizeof(*d->deep));
        if (!d->deep) return NOMEM;
        balance(d->deep, 1);
    }
    if (mode >= 5) {
        if (!d->seen) {
            d->offset = mode == 5 ? 4095 : 0;
            d->seen = 1;
        }
        if (flags&2) {
            if (!heavy_tree(&dc->literal, 9, 5, 510) ||
                !heavy_tree(&dc->distance, 5, 4, mode == 6 ? 15 : 14)) return BAD;
            d->tables = 1;
        }
        if (!d->tables) return BAD;
    }
    return 0;
}

static int expand_byte(int c) {
    struct Disk *d = disk;
    int count = 1;
    if (d->rle) {
        switch (d->state) {
        case 0:
            if (c == 144) { d->state = 1; return 1; }
            break;
        case 1:
            if (c) { d->repeat = c; d->state = 2; return 1; }
            c = 144;
            break;
        case 2:
            if (d->repeat == 255) { d->value = c; d->state = 3; return 1; }
            count = d->repeat;
            break;
        case 3:
            d->repeat = c<<8;
            d->state = 4;
            return 1;
        default:
            count = d->repeat|c;
            c = d->value;
        }
        d->state = 0;
    }
    if (!count || count > d->step-d->out) return 0;
    if (count == 1) d->cache[d->out] = c;
    else memset(d->cache+d->out, c, count);
    d->sum += count*c;
    d->out += count;
    return 1;
}

static int compressed_track(void) {
    struct Disk *d = disk;
    int room = 512;
    while (d->left && room > 0) {
        int n = 1, off = -1, ch = 0;
        if (d->mode <= 3) {
            if (get_bits(1)) ch = get_bits(8);
            else if (d->mode == 2) {
                n = get_bits(2)+2;
                off = get_bits(8);
            } else {
                int pair = read_distance(), k = (pair>>4)&15;
                int bits = distance_bits(k)-4;
                n = (pair>>8)+3;
                off = distance_base(k) + ((pair&15)<<bits) + get_bits(bits);
            }
        } else if (d->mode == 4) {
            ch = deep_code(d->deep);
            if (ch >= 256) { n = ch-253; off = read_distance(); }
        } else {
            ch = symbol(&dc->literal);
            if (ch >= 256) {
                int bits = symbol(&dc->distance);
                int repeat = d->mode == 6 ? 14 : 13;
                if (bits > repeat) return BAD;
                if (bits != repeat)
                    d->offset = bits ? (1<<(bits-1)) | get_bits(bits-1) : 0;
                off = d->offset;
                n = ch-253;
            }
        }
        if (dc->error || n > d->left) return BAD;
        d->left -= n;
        room -= n;
        while (n--) {
            if (off >= 0) ch = dc->window[(d->pos-1-off)&dc->mask];
            dc->window[d->pos&dc->mask] = ch;
            d->pos = (d->pos+1)&dc->mask;
            if (!expand_byte(ch)) return BAD;
        }
    }
    arc->progress = arc->next-arc->packed;
    if (d->left) return NEXT;
    if (arc->packed || arc->crc != (unsigned)d->crc || d->state ||
        d->out != d->step || (d->sum&65535) != d->check) return BAD;
    if (d->mode < 5) d->pos = (d->pos+(d->mode == 2 ? 5 : d->mode == 3 ? 66 : 60)) & dc->mask;
    return 0;
}

static int keep_track(void) {
    struct Disk *d = disk;
    Byte index[44], *copy;
    int i, k, n = 0, sectors = d->step>>9;
    for (i = 0; i < sectors; ++i) {
        Byte *s = d->cache+(i<<9);
        for (k = 0; k < 512 && !s[k]; ++k) {}
        index[i] = k < 512 ? ++n : 0;
    }
    d->tracks[d->last] = 0;
    if (!n) return 0;
    copy = d->saved[d->last] = take(sectors+(n<<9));
    if (!copy) return NOMEM;
    memcpy(copy, index, sectors);
    for (i = 0; i < sectors; ++i) if (index[i])
        memcpy(copy+sectors+((index[i]-1)<<9), d->cache+(i<<9), 512);
    return 0;
}
