struct Tree {
    unsigned short freq[17], value[510], quick[256];
    int single;
};

struct Decoder {
    struct Tree literal, distance, meta;
    Byte lengths[510];
    unsigned long bits;
    unsigned have, read, last, error;
    int block, final, tokens, copy, back, mask, dict;
    /* LH7 needs full-width indices for its 64 KiB history. */
    Byte window[];
};

static struct Decoder *dc;

static void refill(int n) {
    while (dc->have < (unsigned)n && !dc->error) {
        unsigned long c;
        if (dc->read == dc->last) {
            unsigned len = arc->packed > 1024 ? 1024 : arc->packed;
            if (!len || !read_all(arc->buf, len)) {
                dc->error = 1;
                return;
            }
            if (arc->type == DMS) arc->crc = checksum(arc->crc, arc->buf, len);
            arc->packed -= len;
            dc->read = 0;
            dc->last = len;
        }
        c = arc->buf[dc->read++];
        if (arc->type == ZIP) dc->bits |= c << dc->have;
        else dc->bits = (dc->bits<<8) | c;
        dc->have += 8;
    }
}

static unsigned get_bits(int n) {
    unsigned v;
    if (dc->have < (unsigned)n) {
        refill(n);
        if (dc->error) return 0;
    }
    dc->have -= n;
    if (arc->type == ZIP) {
        v = dc->bits;
        dc->bits >>= n;
    } else v = dc->bits >> dc->have;
    return v & ((1U<<n)-1);
}

static int tree(struct Tree *t, int n, int allow) {
    unsigned short at[17];
    int i, depth, count = 0, code = 0;
    t->single = -1;
    memset(t->freq, 0, sizeof(t->freq));
    memset(t->quick, 0, sizeof(t->quick));
    for (i = 0; i < n; ++i) {
        depth = dc->lengths[i];
        if (depth > 16) return 0;
        ++t->freq[depth];
    }
    for (i = 1; i <= 16; ++i) {
        at[i] = count;
        count += t->freq[i];
        code = (code<<1)+t->freq[i];
        if (code > 1<<i) return 0;
    }
    if (code != 65536 && !(allow && (count == 0 || (count == 1 && t->freq[1])))) return 0;
    for (i = 0; i < n; ++i) {
        depth = dc->lengths[i];
        if (depth) t->value[at[depth]++] = i;
    }
    for (depth = 1, code = i = 0; depth <= 8; ++depth, code <<= 1) {
        int k;
        for (k = 0; k < t->freq[depth]; ++k, ++code) {
            int v = (t->value[i++]<<4) | depth, j;
            if (arc->type == ZIP) {
                unsigned r = 0;
                for (j = 0; j < depth; ++j) r = (r<<1) | ((code>>j)&1);
                for (j = r; j < 256; j += 1<<depth) t->quick[j] = v;
            } else {
                int start = code<<(8-depth), last = start+(1<<(8-depth));
                for (j = start; j < last; ++j) t->quick[j] = v;
            }
        }
    }
    return 1;
}

static int symbol(struct Tree *t) {
    int i, code = 0, index = 0;
    if (t->single >= 0) return t->single;
    if (dc->have < 8 && (dc->read < dc->last || arc->packed)) refill(8);
    if (dc->have >= 8) {
        int zip = arc->type == ZIP;
        unsigned v = zip ? dc->bits : dc->bits >> (dc->have-8);
        int hit = t->quick[v&255];
        if (hit) {
            dc->have -= hit&15;
            if (zip) dc->bits >>= hit&15;
            return hit>>4;
        }
    }
    for (i = 1; i <= 16; ++i) {
        code = (code<<1) | get_bits(1);
        if (code < t->freq[i]) return t->value[index+code];
        index += t->freq[i];
        code -= t->freq[i];
    }
    dc->error = 1;
    return 0;
}

static int zip_tables(int type) {
    static const Byte order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    Byte *p = dc->lengths;
    int i = 0, n, d, k, v, run;
    if (type == 1) {
        memset(p, 8, 144);
        memset(p+144, 9, 112);
        memset(p+256, 7, 24);
        memset(p+280, 8, 8);
        if (!tree(&dc->literal, 288, 0)) return 0;
        memset(p, 5, 32);
        return tree(&dc->distance, 32, 0);
    }
    n = 257 + get_bits(5);
    d = 1 + get_bits(5);
    k = 4 + get_bits(4);
    if (n > 286) return 0;
    memset(p, 0, 19);
    for (i = 0; i < k; ++i) p[order[i]] = get_bits(3);
    if (!tree(&dc->meta, 19, 0)) return 0;
    for (i = 0; i < n+d;) {
        v = symbol(&dc->meta);
        if (v == 16) {
            if (!i) return 0;
            v = p[i-1];
            run = 3+get_bits(2);
        } else if (v == 17 || v == 18) {
            run = v == 17 ? 3+get_bits(3) : 11+get_bits(7);
            v = 0;
        } else run = 1;
        if (dc->error || run > n+d-i) return 0;
        memset(p+i, v, run);
        i += run;
    }
    if (!p[256] || !tree(&dc->literal, n, 1)) return 0;
    memmove(p, p+n, d);
    return tree(&dc->distance, d, 1);
}

static int zip_pair(int op) {
    int d, more, len;
    if (op > 285) return 0;
    if (op <= 264) len = op-254;
    else if (op == 285) len = 258;
    else {
        more = 1+((op-265)>>2);
        len = 3+((4+((op-265)&3))<<more)+get_bits(more);
    }
    d = symbol(&dc->distance);
    if (d >= 30) return 0;
    if (d < 4) dc->back = d+1;
    else {
        more = (d>>1)-1;
        dc->back = 1+((2+(d&1))<<more)+get_bits(more);
    }
    dc->copy = len;
    return !dc->error && (unsigned)dc->back <= arc->done;
}

static int pt_table(struct Tree *t, int size, int width, int pre) {
    int n = get_bits(width), i = 0;
    if (!n) {
        t->single = get_bits(width);
        return t->single < size;
    }
    if (n > size) return 0;
    while (i < n) {
        int len = get_bits(3);
        if (len == 7) while (get_bits(1)) if (++len > 16) return 0;
        dc->lengths[i++] = len;
        if (pre && i == 3) {
            int zero = get_bits(2);
            if (i+zero > n) return 0;
            while (zero--) dc->lengths[i++] = 0;
        }
    }
    return !dc->error && tree(t, n, 0);
}

static int lh_tables(void) {
    int n, i, v;
    dc->tokens = get_bits(16);
    if (!dc->tokens || !pt_table(&dc->meta, 19, 5, 1)) return 0;
    n = get_bits(9);
    if (!n) {
        dc->literal.single = get_bits(9);
        if (dc->literal.single >= 510) return 0;
    } else {
        if (n > 510) return 0;
        for (i = 0; i < n;) {
            v = symbol(&dc->meta);
            if (dc->error) return 0;
            if (v > 2) dc->lengths[i++] = v-2;
            else {
                int zero = v == 0 ? 1 : v == 1 ? 3+get_bits(4) : 20+get_bits(9);
                if (i+zero > n) return 0;
                memset(dc->lengths+i, 0, zero);
                i += zero;
            }
        }
        if (!tree(&dc->literal, n, 0)) return 0;
    }
    return pt_table(&dc->distance, dc->dict+1, dc->dict > 13 ? 5 : 4, 0);
}

static int decoder(void) {
    int bits = arc->method == DEFLATE ? 15 : arc->method == LH7 ? 16 :
               arc->method == LH6 ? 15 : arc->method == LH5 ? 13 : 12;
    int window = 256;
    while (window < (1<<bits) && (unsigned)window < arc->plain) window <<= 1;
    dc = take(sizeof(*dc)+window);
    if (!dc) return NOMEM;
    dc->bits = dc->have = dc->read = dc->last = dc->error = 0;
    dc->block = dc->final = dc->tokens = dc->copy = 0;
    dc->mask = window-1;
    dc->dict = bits;
    return 0;
}

static int decode(Byte *out, int len) {
    int used = 0, blocks = 16, zip = arc->type == ZIP;
    while (used < len) {
        int c;
        if (dc->error) return BAD;
        if (dc->copy) {
            c = (unsigned)dc->back > arc->done ? 32 :
                    dc->window[(arc->done-dc->back)&dc->mask];
            --dc->copy;
        } else if (zip) {
            if (!dc->block) {
                int type;
                if (dc->final) break;
                if (!blocks--) return used ? used : NEXT;
                dc->final = get_bits(1);
                type = get_bits(2);
                if (type == 3 || dc->error) return BAD;
                if (type == 0) {
                    get_bits(dc->have & 7);
                    dc->tokens = get_bits(16);
                    if ((dc->tokens ^ get_bits(16)) != 65535) return BAD;
                    dc->block = dc->tokens != 0;
                } else {
                    if (!zip_tables(type)) return BAD;
                    dc->block = 2;
                }
                continue;
            }
            if (dc->block == 1) {
                c = get_bits(8);
                if (!--dc->tokens) dc->block = 0;
            } else {
                c = symbol(&dc->literal);
                if (c == 256) { dc->block = 0; continue; }
                if (c > 256) {
                    if (!zip_pair(c)) return BAD;
                    continue;
                }
            }
        } else {
            if (arc->done == arc->plain) break;
            if (!dc->tokens) {
                if (!blocks--) return used ? used : NEXT;
                if (!lh_tables()) return BAD;
            }
            --dc->tokens;
            c = symbol(&dc->literal);
            if (c >= 256) {
                int pos = symbol(&dc->distance);
                dc->copy = c-253;
                dc->back = pos ? 1+(1<<(pos-1))+get_bits(pos-1) : 1;
                continue;
            }
        }
        if (dc->error || arc->done >= arc->plain) return BAD;
        dc->window[arc->done++ & dc->mask] = out[used++] = (Byte)c;
    }
    if (used) return used;
    if (dc->error || dc->copy || dc->tokens || arc->packed ||
        dc->read != dc->last || dc->have >= 8) return BAD;
    return 0;
}
