static unsigned long used, budget, leave;
static int stored, shown;
static int scope, order, unique, *copies;

static unsigned long available(void) {
#ifdef SR_TEST_RAM
    return SR_TEST_RAM > used ? SR_TEST_RAM - used : 0;
#elif defined(SR_AMIGADOS)
    return AvailMem(MEMF_PUBLIC);
#else
    return 67108864UL - used;
#endif
}

static void allowance(void) {
    unsigned long room = available();
    leave = room >> 2;
    if (leave < 32768) leave = room > 49152 ? 32768 : room - room/3;
    budget = room - leave;
    if (budget > 0x3fffffffUL) budget = 0x3fffffffUL;
}

static void *take(unsigned long n) {
    unsigned long *p, cost;
    if (n > budget || used > budget) return NULL;
    cost = ((n+sizeof(*p)+3) & ~3UL) + 12;
    if (cost > budget-used || available() < leave+cost) return NULL;
#ifdef __amigaos4__
    p = AllocVecTags(cost-12, TAG_END);
#elif defined(SR_AMIGADOS)
    p = AllocVec(cost-12, MEMF_PUBLIC);
#else
    p = malloc(cost-12);
#endif
    if (!p) return NULL;
    used += cost;
    *p = cost;
    return p+1;
}

static void give(void *data) {
    unsigned long *p;
    if (!data) return;
    p = (unsigned long *)data-1;
    used -= *p;
#ifdef SR_AMIGADOS
    FreeVec(p);
#else
    free(p);
#endif
}

struct Buffer {
    Byte *data;
    int size, space;
};

static void drop(struct Buffer *v) {
    give(v->data);
    v->data = NULL;
    v->size = v->space = 0;
}

static int grow(struct Buffer *v, int n) {
    int want;
    Byte *buf;
    if (n <= v->space) return 1;
    want = v->space ? v->space + v->space/2 : 512;
    if (want < n) want = n;
    buf = take(want);
    if (!buf && want > n) buf = take(want = n);
    if (!buf) return 0;
    if (v->size) memcpy(buf, v->data, v->size);
    give(v->data);
    v->data = buf;
    v->space = want;
    return 1;
}

struct Origin {
    int number;
    char name[];
};

struct Row {
    unsigned long offset;
    struct Origin *origin;
    int length;
    char text[];
};

struct Pool {
    struct Pool *next;
    char data[];
};

struct Page {
    struct Row *all[128], *visible[128];
};

static struct Page **rows;
static struct Origin *source;
static struct Pool *pools;
static char *free_at, *long_reply;
static int slots, pages, free_bytes;

static void clear_rows(void) {
    give(copies);
    copies = NULL;
    order = unique = 0;
    while (pools) {
        struct Pool *p = pools;
        pools = p->next;
        give(p);
    }
    while (pages) give(rows[--pages]);
    give(rows);
    source = NULL;
    rows = NULL;
    free_at = NULL;
    slots = free_bytes = stored = shown = 0;
}

static void *pool(int n) {
    char *start;
    n = (n+sizeof(void *)-1) & ~(sizeof(void *)-1);
    if (n > free_bytes) {
        int size = n > 2048 ? n : 2048;
        struct Pool *p = take(sizeof(*p)+size);
        if (!p && size > n) p = take(sizeof(*p)+(size = n));
        if (!p) return NULL;
        p->next = pools;
        pools = p;
        if (n >= 2048) return p->data;
        free_at = p->data;
        free_bytes = size;
    }
    start = free_at;
    free_at += n;
    free_bytes -= n;
    return start;
}

static int new_page(void) {
    if (slots == pages) {
        int cap = slots ? 2*slots : 8;
        struct Page **next = take(sizeof(*rows)*cap);
        if (!next) return 0;
        if (pages) memcpy(next, rows, sizeof(*rows)*pages);
        give(rows);
        rows = next;
        slots = cap;
    }
    rows[pages] = take(sizeof(struct Page));
    if (!rows[pages]) return 0;
    ++pages;
    return 1;
}

static struct Row *visible(int i) {
    return i >= 0 && i < shown ? rows[i>>7]->visible[i&127] : NULL;
}

static struct Row *raw(int i) {
    return rows[i>>7]->all[i&127];
}

unsigned long sr_used(void) { return used; }
unsigned long sr_budget(void) { return budget; }

const char *sr_answer(const char *fallback) { return long_reply ? long_reply : fallback; }

void sr_replied(void) {
    give(long_reply);
    long_reply = NULL;
}

const char *sr_row(int i) {
    struct Row *r = visible(i);
    return r ? r->text : "";
}

int sr_length(int i) {
    struct Row *r = visible(i);
    return r ? r->length : 0;
}

unsigned long sr_offset(int i) {
    struct Row *r = visible(i);
    return r ? r->offset : 0;
}

const char *sr_member(int i) {
    struct Row *r = visible(i);
    return r && r->origin ? r->origin->name : "";
}

int sr_number(int i) {
    struct Row *r = visible(i);
    return r && r->origin ? r->origin->number : 0;
}

int sr_scope(void) { return scope; }
int sr_order(void) { return order; }
int sr_unique(void) { return unique; }

int sr_copies(int index) {
    return visible(index) ? copies ? copies[index] : 1 : 0;
}

const char *sr_origin(int index) {
    return sr_number(index) ? sr_member(index) : sr_path();
}

static int read_number(const char **at, int max) {
    const char *s = *at;
    int n = 0;
    while (*s == ' ') ++s;
    if (*s < '0' || *s > '9') return -1;
    while (*s >= '0' && *s <= '9') {
        if (n > max/10) return -1;
        n = n*10 + (*s++-'0');
        if (n > max) return -1;
    }
    *at = s;
    return n;
}
