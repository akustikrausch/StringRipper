enum { SET = 256, DOT = 384, BOL, EOL, SPLIT, JUMP, ACCEPT, MAX_OPS = 384 };

struct Op {
    short kind, next, other;
};

struct Pattern {
    struct Op op[MAX_OPS];
    Byte sets[64][32];
    int count, sets_used;
    const Byte *at;
    const char *why;
};

static int special(int c) {
    return c && strchr("dDwWsS", c) != NULL;
}

static int hex(int c) {
    if (c >= '0' && c <= '9') return c-'0';
    c = lower(c);
    return c >= 'a' && c <= 'f' ? c-'a'+10 : -1;
}

static int atom_byte(struct Pattern *p) {
    int a, b, c = *p->at++;
    if (c != '\\') return c;
    c = *p->at;
    if (!c) return -1;
    ++p->at;
    if (special(c)) return 256+c;
    if (c == 'x') {
        a = hex(p->at[0]);
        if (a < 0 || (b = hex(p->at[1])) < 0) return -1;
        p->at += 2;
        return a*16+b;
    }
    return strchr("\\.^$|?*+()[]{}-/ ", c) ? c : -1;
}

static void mark_byte(Byte *set, int c) {
    set[c>>3] |= 1U << (c&7);
    if (!sensitive && lower(c) >= 'a' && lower(c) <= 'z') {
        c ^= 32;
        set[c>>3] |= 1U << (c&7);
    }
}

static void mark_group(Byte *set, int name) {
    int i, kind = lower(name);
    for (i = 0; i < 256; ++i) {
        int ok = i >= '0' && i <= '9';
        if (kind == 's') ok = i == ' ';
        if (kind == 'w') ok |= i == '_' || (lower(i) >= 'a' && lower(i) <= 'z');
        if (ok != (kind != name)) mark_byte(set, i);
    }
}

static int char_set(struct Pattern *p, int name) {
    int neg = 0, any = 0, a, b, i;
    Byte *set;
    if (p->sets_used == 64) return -1;
    set = p->sets[p->sets_used];
    memset(set, 0, 32);
    if (name) mark_group(set, name);
    else {
        if (*p->at == '^') { neg = 1; ++p->at; }
        while (*p->at && *p->at != ']') {
            a = atom_byte(p);
            if (a < 0) return -1;
            any = 1;
            if (p->at[0] == '-' && p->at[1] && p->at[1] != ']') {
                ++p->at;
                b = atom_byte(p);
                if (b < a || b >= 256) return -1;
                for (i = a; i <= b; ++i) mark_byte(set, i);
            } else if (a >= 256) mark_group(set, a-256);
            else mark_byte(set, a);
        }
        if (!any || !*p->at) return -1;
        ++p->at;
        if (neg) for (i = 0; i < 32; ++i) set[i] ^= 255;
    }
    return SET+p->sets_used++;
}

static int emit_op(struct Pattern *p, int at, int kind, int next, int other) {
    struct Op *op = p->op+at;
    if (p->count >= MAX_OPS) {
        p->why = "Regex too complex";
        return 0;
    }
    if (at < p->count) memmove(op+1, op, (p->count-at)*sizeof(*op));
    op->kind = kind;
    op->next = next;
    op->other = other;
    ++p->count;
    return 1;
}

static int number(struct Pattern *p) {
    int n = 0;
    if (*p->at < '0' || *p->at > '9') return -1;
    while (*p->at >= '0' && *p->at <= '9') {
        n = n*10 + *p->at++ - '0';
        if (n > MAX_OPS) return -1;
    }
    return n;
}

static int repeat(struct Pattern *p, int at, int lo, int hi) {
    int n = p->count-at, i;
    if (lo < 0 || !hi || (hi >= 0 && hi < lo)) return 0;
    if (at + n*(hi < 0 ? lo : hi) >= MAX_OPS) {
        p->why = "Regex too complex";
        return 0;
    }
    for (i = 1; i < lo; ++i) {
        memcpy(p->op+p->count, p->op+at, n*sizeof(struct Op));
        p->count += n;
    }
    if (hi < 0) {
        if (!lo && !emit_op(p, at, SPLIT, 1, n+2)) return 0;
        return emit_op(p, p->count, SPLIT, -n, 1);
    }
    for (i = lo; i < hi; ++i) {
        if (!i) {
            if (!emit_op(p, at, SPLIT, 1, n+1)) return 0;
            ++at;
        } else {
            if (p->count+n+1 >= MAX_OPS) {
                p->why = "Regex too complex";
                return 0;
            }
            if (!emit_op(p, p->count, SPLIT, 1, n+1)) return 0;
            memcpy(p->op+p->count, p->op+at, n*sizeof(struct Op));
            p->count += n;
        }
    }
    return 1;
}

static int expression(struct Pattern *p, int depth) {
    int start = p->count, jump = -1, nullable = 0;
    if (depth > 8) { p->why = "Regex nesting exceeds 8"; return -1; }
    for (;;) {
        int empty = 1, before = p->count;
        while (*p->at && *p->at != ')' && *p->at != '|') {
            int at = p->count, c = *p->at++, null = 0, quant;
            if (c == '(') {
                null = expression(p, depth+1);
                if (null < 0 || *p->at != ')') return -1;
                ++p->at;
            } else {
                if (c == '[') c = char_set(p, 0);
                else if (c == '.') c = DOT;
                else if (c == '^' || c == '$') { null = 1; c = c == '^' ? BOL : EOL; }
                else if (strchr("*+?{}]", c)) return -1;
                else {
                    --p->at;
                    c = atom_byte(p);
                    if (c >= 256) c = char_set(p, c-256);
                    else if (c >= 0 && !sensitive) c = lower(c);
                }
                if (c < 0 || !emit_op(p, at, c, 1, 0)) return -1;
            }
            quant = *p->at;
            if (quant && strchr("*+?{", quant)) {
                int lo = quant == '+', hi = quant == '?' ? 1 : -1;
                if (c == BOL || c == EOL) return -1;
                ++p->at;
                if (quant == '{') {
                    lo = hi = number(p);
                    if (*p->at == ',') {
                        ++p->at;
                        if (*p->at == '}') hi = -1;
                        else if ((hi = number(p)) < 0) return -1;
                    }
                    if (*p->at != '}') return -1;
                    ++p->at;
                }
                if (!repeat(p, at, lo, hi)) return -1;
                null |= lo == 0;
            }
            empty &= null;
        }
        if (p->count == before) return -1;
        nullable |= empty;
        if (*p->at != '|') break;
        ++p->at;
        if (!emit_op(p, before, SPLIT, 1, p->count-before+2)) return -1;
        if (!emit_op(p, p->count, JUMP, 0, jump)) return -1;
        jump = p->count-1;
    }
    while (jump >= start) {
        p->op[jump].next = p->count-jump;
        jump = p->op[jump].other;
    }
    return nullable;
}

struct Thread {
    int start;
    short index;
};

static struct {
    struct Op *op;
    Byte (*sets)[32];
    struct Thread *now, *next;
    short *stack;
    unsigned short *seen, mark;
    struct Buffer line;
    int count, at, best, end, head, waiting, last, nodes;
    unsigned long base, credit;
    int key, mask, span, run;
    Byte accepts[256];
    char prefix[SR_TEXT+1];
} rx;

static void rx_clear(void) {
    give(rx.op);
    drop(&rx.line);
    memset(&rx, 0, sizeof rx);
}

static int literal_op(int k) {
    int c, key = 0;
    const Byte *set;
    if (k < SET) return k;
    if (k >= DOT) return -1;
    set = rx.sets[k-SET];
    for (c = 32; c < 256; ++c) {
        int value;
        if (c >= 127 && c < 160) continue;
        if (!(set[c>>3] & (1U<<(c&7)))) continue;
        value = sensitive ? c : lower(c);
        if (key && key != value) return -1;
        key = value;
    }
    return key;
}

static void find_prefix(void) {
    int n = 0, c;
    /* A second start inside the prefix needs its own live thread. */
    while (n < SR_TEXT && rx.op[n].next == 1) {
        c = literal_op(rx.op[n].kind);
        if (c < 32 || (c >= 127 && c < 160) || (n && c == rx.key)) break;
        if (!n) {
            rx.key = c;
            rx.mask = !sensitive && c >= 'a' && c <= 'z' ? 32 : 0;
        }
        rx.prefix[n++] = c;
    }
    rx.prefix[n] = 0;
    rx.span = n;
    if (rx.nodes == n+3 && rx.op[n].kind <= DOT &&
        rx.op[n+1].kind == SPLIT && rx.op[n+1].next == -1 && rx.op[n+1].other == 1) {
        int k = rx.op[n].kind;
        rx.run = 1;
        for (c = 32; c < 256; ++c) {
            if (c >= 127 && c < 160) continue;
            rx.accepts[c] = k == DOT || k == (sensitive ? c : lower(c)) ||
                (k >= SET && (rx.sets[k-SET][c>>3] & (1U<<(c&7))));
        }
    }
}

static const char *compile(const char *expr, int install) {
    struct Pattern *p = malloc(sizeof(*p));
    const char *error = NULL;
    int empty, n;
    if (!p) return "Not enough memory for regex";
    p->at = (const Byte *)expr;
    p->count = p->sets_used = 0;
    p->why = "Invalid regex";
    empty = expression(p, 0);
    if (empty < 0 || *p->at || !emit_op(p, p->count, ACCEPT, 0, 0)) error = p->why;
    else if (empty) error = "Regex can match empty text";
    else if (install) {
        rx.nodes = p->count;
        n = (p->count+1)&~1;
        rx.op = take(n*(sizeof(*rx.op)+2*sizeof(*rx.now)+3*sizeof(short))+32*p->sets_used);
        if (!rx.op) error = "Not enough memory for regex";
        else {
            rx.sets = (void *)(rx.op+n);
            rx.now = (void *)(rx.sets+p->sets_used);
            rx.next = rx.now+n;
            rx.stack = (void *)(rx.next+n);
            rx.seen = (void *)(rx.stack+2*n);
            memset(rx.seen, 0, n*sizeof(*rx.seen));
            memcpy(rx.op, p->op, rx.nodes*sizeof(*rx.op));
            memcpy(rx.sets, p->sets, 32*p->sets_used);
            rx.best = -1;
            rx.head = 1;
            rx.credit = 4096;
            find_prefix();
        }
    }
    free(p);
    return error;
}

static void rx_reset(void) {
    rx.best = -1;
    rx.count = rx.at = rx.line.size = 0;
    rx.base = 0;
    rx.head = 1;
    rx.credit = 4096;
}

static int advance(int c) {
    int i, live = 0, key = sensitive ? c : lower(c);
    struct Thread *swap;
    if (!++rx.mark) {
        memset(rx.seen, 0, rx.nodes*sizeof(*rx.seen));
        ++rx.mark;
    }
    for (i = 0; i <= rx.count; ++i) {
        int begin = i < rx.count ? rx.now[i].start : rx.at;
        int depth = 1;
        if (i == rx.count && rx.span && key != rx.key) break;
        if (rx.best >= 0 && begin > rx.best) break;
        rx.stack[0] = i < rx.count ? rx.now[i].index : 0;
        while (depth) {
            int k = rx.stack[--depth], kind;
            struct Op *op;
            if (rx.seen[k] == rx.mark) continue;
            rx.seen[k] = rx.mark;
            op = rx.op+k;
            kind = op->kind;
            if (kind == ACCEPT) {
                rx.best = begin;
                rx.end = rx.at;
            } else if (kind >= BOL) {
                if ((kind == BOL && !rx.head) || (kind == EOL && c)) continue;
                if (kind == SPLIT) rx.stack[depth++] = k+op->other;
                rx.stack[depth++] = k+op->next;
            } else if (c && (kind == DOT || kind == key ||
                       (kind >= SET && (rx.sets[kind-SET][c>>3] & (1U<<(c&7)))))) {
                rx.next[live].index = k+op->next;
                rx.next[live++].start = begin;
            }
        }
    }
    if (rx.best >= 0 && !live) {
        if (!hit(rx.line.data+rx.best, rx.end-rx.best, rx.base+rx.best*width)) return 0;
        rx.at = rx.end;
        rx.count = rx.head = 0;
        rx.best = -1;
    } else {
        swap = rx.now;
        rx.now = rx.next;
        rx.next = swap;
        rx.count = live;
        rx.head = !c;
        ++rx.at;
    }
    return 1;
}

static int start_match(const Byte *p, const Byte *end) {
    int n = rx.span;
    const Byte *q;
    if (n) {
        q = seek_byte(p, end, rx.key, rx.mask);
        if (q != p) return q-p;
        if (end-p < n) return 0;
        if (n > 1 && (sensitive ? memcmp(p, rx.prefix, n) : !matches(p, rx.prefix))) return 1;
        if (rx.nodes == n+1)
            return hit(p, n, rx.base+rx.at*width) ? n : -1;
    } else if (!rx.accepts[*p]) {
        q = p+1;
        while (q < end && !rx.accepts[*q]) ++q;
        return q-p;
    }
    /* A final atom+ with no further branches consumes the whole run. */
    if (rx.run) {
        while (p+n < end && rx.accepts[p[n]]) ++n;
        if (p+n < end) {
            if (n == rx.span) return n;
            return hit(p, n, rx.base+rx.at*width) ? n : -1;
        }
    }
    rx.now[0].start = rx.at;
    rx.now[0].index = rx.span+(n > rx.span);
    rx.count = 1;
    return n;
}

static int rx_pump(void) {
    struct Buffer *v = &rx.line;
    int count = 512, cut;
    while (rx.at < v->size && count) {
        int c;
        if (!rx.credit) {
            finish("COMPLEX", 10);
            return 0;
        }
        if ((rx.span || rx.run) && !rx.count && rx.best < 0) {
            int n = v->size-rx.at;
            const Byte *p = v->data+rx.at;
            if (n > count) n = count;
            if ((unsigned long)n > rx.credit) n = rx.credit;
            n = start_match(p, p+n);
            if (n < 0) return 0;
            if (n) {
                rx.credit -= n;
                count -= n;
                rx.at += n;
                rx.head = 0;
                continue;
            }
        }
        --count;
        --rx.credit;
        c = v->data[rx.at];
        if (!advance(c >= 32 && (c < 127 || c >= 160) ? c : 0)) return 0;
    }
    if (rx.at < v->size) {
        rx.waiting = 1;
        return 0;
    }
    rx.waiting = 0;
    cut = rx.count ? rx.now[0].start : rx.at;
    if (rx.best >= 0 && cut > rx.best) cut = rx.best;
    if (cut && (cut >= 4096 || cut == rx.at)) {
        int i;
        v->size -= cut;
        if (v->size) memmove(v->data, v->data+cut, v->size);
        rx.at -= cut;
        rx.base += cut*width;
        for (i = 0; i < rx.count; ++i) rx.now[i].start -= cut;
        if (rx.best >= 0) { rx.best -= cut; rx.end -= cut; }
    }
    if (!v->size && v->space > 16384) drop(v);
    return 1;
}

static int rx_feed(const Byte *buf, int n, int final) {
    struct Buffer *v = &rx.line;
    rx.last = final;
    if (!grow(v, v->size+n+final)) return limit(rx.base);
    if (n) memcpy(v->data+v->size, buf, n);
    v->size += n;
    if (final) v->data[v->size++] = 0;
    if (rx.credit < 8388608UL) rx.credit += 64UL*n;
    return rx_pump();
}
