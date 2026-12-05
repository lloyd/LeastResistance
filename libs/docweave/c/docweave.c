/* docweave: named documents built as trees of nodes. See docweave.md. */
#include "docweave.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { K_NONE, K_ROOT, K_SECTION, K_PARA, K_LIST, K_ITEM, K_TABLE, K_ROW, K_CELL, K_SPAN, K_COUNT };
static const char *const KINDS[K_COUNT] = {"", "root", "section", "para", "list", "item", "table", "row", "cell", "span"};
static const char *const STYLES[] = {"plain", "bold", "italic", "code"};
static const char *const WRAPS[] = {"", "*", "_", "`"};
#define NSTYLES 4

typedef struct {
    int kind; /* K_NONE marks an id with no dnode */
    int64_t parent;
    char text[DOCWEAVE_TEXT_MAX + 1];
    int style;
    bool ordered;
    int64_t columns;
    int nattrs;
    docweave_attr attrs[DOCWEAVE_ATTRS_MAX]; /* by ascending key */
    int64_t *kids;
    size_t nkids, capkids;
} dnode;

/* Nodes are indexed by id, so lookups are direct. */
typedef struct {
    dnode *nodes;
    int64_t cap, next, root, count;
} doc_t;

typedef struct {
    char name[DOCWEAVE_NAME_MAX + 1];
    doc_t doc;
} entry;

struct docweave_builder {
    docweave_client *c;
    char name[DOCWEAVE_NAME_MAX + 1];
    doc_t doc;
    int64_t *stack;
    size_t depth, capstack;
    int64_t at;
    bool fresh, closed, broken;
    int64_t made, last;
};

struct docweave_client {
    entry *docs;
    size_t ndocs, capdocs;
    int64_t *snags, *stalls;
    size_t nsnags, nstalls;
    docweave_builder **builders;
    size_t nbuilders, capbuilders;
    int64_t made, tried;
    long long calls;
    bool save;
};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("docweave: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static void doc_reserve(doc_t *d, int64_t id) {
    if (id < d->cap) return;
    int64_t cap = d->cap ? d->cap : 16;
    while (cap <= id) cap *= 2;
    d->nodes = xrealloc(d->nodes, (size_t)cap * sizeof *d->nodes);
    memset(d->nodes + d->cap, 0, (size_t)(cap - d->cap) * sizeof *d->nodes);
    d->cap = cap;
}

static dnode *doc_node(const doc_t *d, int64_t id) {
    if (id <= 0 || id >= d->cap || d->nodes[id].kind == K_NONE) return NULL;
    return &d->nodes[id];
}

static void kids_insert(dnode *n, int64_t pos, int64_t id) {
    if (n->nkids == n->capkids) {
        n->capkids = n->capkids ? 2 * n->capkids : 4;
        n->kids = xrealloc(n->kids, n->capkids * sizeof *n->kids);
    }
    size_t at = pos < 0 || (size_t)pos > n->nkids ? n->nkids : (size_t)pos;
    memmove(n->kids + at + 1, n->kids + at, (n->nkids - at) * sizeof *n->kids);
    n->kids[at] = id;
    n->nkids++;
}

static long kids_index(const dnode *n, int64_t id) {
    for (size_t i = 0; i < n->nkids; i++)
        if (n->kids[i] == id) return (long)i;
    return -1;
}

static void kids_remove(dnode *n, int64_t id) {
    long i = kids_index(n, id);
    if (i < 0) return;
    memmove(n->kids + i, n->kids + i + 1, (n->nkids - (size_t)i - 1) * sizeof *n->kids);
    n->nkids--;
}

/* Places a node with this id; the caller links it to its parent. */
static dnode *doc_place(doc_t *d, int64_t id, int64_t parent, int kind) {
    doc_reserve(d, id);
    dnode *n = &d->nodes[id];
    free(n->kids);
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->parent = parent;
    d->count++;
    if (id >= d->next) d->next = id + 1;
    return n;
}

static dnode *doc_add(doc_t *d, int64_t parent, int kind, int64_t pos) {
    int64_t id = d->next++;
    doc_place(d, id, parent, kind);
    if (parent == 0) d->root = id;
    else kids_insert(&d->nodes[parent], pos, id);
    return &d->nodes[id];
}

static void doc_forget(doc_t *d, int64_t id) {
    dnode *n = &d->nodes[id];
    free(n->kids);
    memset(n, 0, sizeof *n);
    d->count--;
}

static void doc_free(doc_t *d) {
    for (int64_t i = 0; i < d->cap; i++) free(d->nodes[i].kids);
    free(d->nodes);
    memset(d, 0, sizeof *d);
}

static doc_t doc_copy(const doc_t *src) {
    doc_t d = *src;
    d.nodes = xrealloc(NULL, (size_t)(d.cap ? d.cap : 1) * sizeof *d.nodes);
    if (d.cap) memcpy(d.nodes, src->nodes, (size_t)d.cap * sizeof *d.nodes);
    for (int64_t i = 0; i < d.cap; i++) {
        dnode *n = &d.nodes[i];
        if (n->capkids) {
            n->kids = xrealloc(NULL, n->capkids * sizeof *n->kids);
            memcpy(n->kids, src->nodes[i].kids, n->nkids * sizeof *n->kids);
        } else {
            n->kids = NULL;
        }
    }
    return d;
}

typedef struct {
    int64_t id, depth;
} placed;

/* A subtree in document order; the caller frees it. */
static placed *doc_order(const doc_t *d, int64_t start, size_t *n) {
    placed *out = xrealloc(NULL, (size_t)(d->count + 1) * sizeof *out);
    placed *stack = xrealloc(NULL, (size_t)(d->count + 1) * sizeof *stack);
    size_t top = 0;
    *n = 0;
    stack[top++] = (placed){start, 0};
    while (top > 0) {
        placed p = stack[--top];
        out[(*n)++] = p;
        const dnode *nd = &d->nodes[p.id];
        for (size_t k = nd->nkids; k-- > 0;) stack[top++] = (placed){nd->kids[k], p.depth + 1};
    }
    free(stack);
    return out;
}

static int64_t columns_of_row(const doc_t *d, int64_t row) {
    return d->nodes[d->nodes[row].parent].columns;
}

static bool holds(int parent, int kind) {
    switch (parent) {
    case K_ROOT:
    case K_SECTION:
        return kind == K_SECTION || kind == K_PARA || kind == K_LIST || kind == K_TABLE;
    case K_LIST:
        return kind == K_ITEM;
    case K_TABLE:
        return kind == K_ROW;
    case K_ROW:
        return kind == K_CELL;
    case K_PARA:
    case K_ITEM:
    case K_CELL:
        return kind == K_SPAN;
    default:
        return false;
    }
}

static int kind_of(const char *s) {
    for (int k = 1; k < K_COUNT; k++)
        if (strcmp(KINDS[k], s) == 0) return k;
    return K_NONE;
}

static int style_of(const char *s) {
    for (int k = 0; k < NSTYLES; k++)
        if (strcmp(STYLES[k], s) == 0) return k;
    return -1;
}

static bool set_attr(dnode *n, const char *key, const char *value) {
    int i = 0;
    while (i < n->nattrs && strcmp(n->attrs[i].key, key) < 0) i++;
    if (i < n->nattrs && strcmp(n->attrs[i].key, key) == 0) {
        snprintf(n->attrs[i].value, sizeof n->attrs[i].value, "%s", value);
        return true;
    }
    if (n->nattrs >= DOCWEAVE_ATTRS_MAX) return false;
    memmove(n->attrs + i + 1, n->attrs + i, (size_t)(n->nattrs - i) * sizeof *n->attrs);
    snprintf(n->attrs[i].key, sizeof n->attrs[i].key, "%s", key);
    snprintf(n->attrs[i].value, sizeof n->attrs[i].value, "%s", value);
    n->nattrs++;
    return true;
}

static const char *get_attr(const dnode *n, const char *key) {
    for (int i = 0; i < n->nattrs; i++)
        if (strcmp(n->attrs[i].key, key) == 0) return n->attrs[i].value;
    return NULL;
}

typedef struct {
    char *s;
    size_t len, cap;
} sbuf;

static void sb_add(sbuf *b, const char *s) {
    size_t n = strlen(s);
    if (b->len + n + 1 > b->cap) {
        while (b->len + n + 1 > b->cap) b->cap = b->cap ? 2 * b->cap : 256;
        b->s = xrealloc(b->s, b->cap);
    }
    memcpy(b->s + b->len, s, n + 1);
    b->len += n;
}

static void inline_text(const doc_t *d, int64_t id, sbuf *b) {
    const dnode *n = &d->nodes[id];
    if (n->kind == K_SPAN) {
        sb_add(b, WRAPS[n->style]);
        sb_add(b, n->text);
        sb_add(b, WRAPS[n->style]);
        return;
    }
    for (size_t i = 0; i < n->nkids; i++) inline_text(d, n->kids[i], b);
}

/* The line of an item or a row, with its newline. */
static void line_of(const doc_t *d, int64_t id, sbuf *b) {
    const dnode *n = &d->nodes[id];
    if (n->kind == K_ITEM) {
        const dnode *list = &d->nodes[n->parent];
        char mark[32];
        if (list->ordered) snprintf(mark, sizeof mark, "%ld. ", kids_index(list, id) + 1);
        else snprintf(mark, sizeof mark, "- ");
        sb_add(b, mark);
        inline_text(d, id, b);
    } else {
        sb_add(b, "|");
        for (size_t i = 0; i < n->nkids; i++) {
            sb_add(b, " ");
            inline_text(d, n->kids[i], b);
            sb_add(b, " |");
        }
    }
    sb_add(b, "\n");
}

/* Writes the blocks of a node, an empty line before each but the first;
   depth counts the sections above it. */
static void blocks(const doc_t *d, int64_t id, int depth, sbuf *b, bool *any) {
    const dnode *n = &d->nodes[id];
    if (n->kind == K_SECTION) {
        if (*any) sb_add(b, "\n");
        *any = true;
        for (int i = 0; i <= depth; i++) sb_add(b, "#");
        sb_add(b, " ");
        sb_add(b, n->text);
        sb_add(b, "\n");
        for (size_t i = 0; i < n->nkids; i++) blocks(d, n->kids[i], depth + 1, b, any);
    } else if (n->kind == K_ROOT) {
        for (size_t i = 0; i < n->nkids; i++) blocks(d, n->kids[i], depth, b, any);
    } else if (n->nkids > 0) {
        if (*any) sb_add(b, "\n");
        *any = true;
        if (n->kind == K_PARA) {
            inline_text(d, id, b);
            sb_add(b, "\n");
        } else {
            for (size_t i = 0; i < n->nkids; i++) line_of(d, n->kids[i], b);
        }
    }
}

static void render(const doc_t *d, int64_t id, sbuf *b) {
    const dnode *n = &d->nodes[id];
    sb_add(b, "");
    switch (n->kind) {
    case K_ROOT:
    case K_SECTION:
    case K_PARA:
    case K_LIST:
    case K_TABLE: {
        int depth = 0;
        for (int64_t p = n->parent; p != 0; p = d->nodes[p].parent)
            if (d->nodes[p].kind == K_SECTION) depth++;
        bool any = false;
        blocks(d, id, depth, b, &any);
        break;
    }
    case K_ITEM:
    case K_ROW:
        line_of(d, id, b);
        break;
    default:
        inline_text(d, id, b);
        sb_add(b, "\n");
    }
}

static bool chars_ok(const char *s, size_t lo, size_t hi, const char *extra) {
    size_t n = s ? strlen(s) : 0;
    if (n < lo || n > hi) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || strchr(extra, ch))) return false;
    }
    return true;
}

static bool valid_name(const char *s) { return chars_ok(s, 1, DOCWEAVE_NAME_MAX, "_"); }
static bool valid_key(const char *s) { return chars_ok(s, 1, DOCWEAVE_KEY_MAX, "_-"); }
static bool valid_value(const char *s) { return chars_ok(s, 1, DOCWEAVE_VALUE_MAX, "_.:-"); }

static bool valid_text(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > DOCWEAVE_TEXT_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if (s[i] < ' ' || s[i] > '~') return false;
    return true;
}

static bool valid_style(const char *s) { return s && style_of(s) >= 0; }

static bool valid_index(int64_t index, size_t count) { return index >= -1 && index <= (int64_t)count; }

static entry *find_doc(docweave_client *c, const char *name) {
    for (size_t i = 0; i < c->ndocs; i++)
        if (strcmp(c->docs[i].name, name) == 0) return &c->docs[i];
    return NULL;
}

static entry *add_doc(docweave_client *c, const char *name) {
    if (c->ndocs == c->capdocs) {
        c->capdocs = c->capdocs ? 2 * c->capdocs : 8;
        c->docs = xrealloc(c->docs, c->capdocs * sizeof *c->docs);
    }
    entry *e = &c->docs[c->ndocs++];
    memset(e, 0, sizeof *e);
    snprintf(e->name, sizeof e->name, "%s", name);
    return e;
}

static void remove_doc(docweave_client *c, entry *e) {
    size_t i = (size_t)(e - c->docs);
    doc_free(&e->doc);
    memmove(c->docs + i, c->docs + i + 1, (c->ndocs - i - 1) * sizeof *c->docs);
    c->ndocs--;
}

static bool locked(const docweave_client *c, const char *name) {
    for (size_t i = 0; i < c->nbuilders; i++) {
        const docweave_builder *b = c->builders[i];
        if (!b->closed && strcmp(b->name, name) == 0) return true;
    }
    return false;
}

static bool listed(const int64_t *xs, size_t n, int64_t x) {
    for (size_t i = 0; i < n; i++)
        if (xs[i] == x) return true;
    return false;
}

static int cmp_entries(const void *a, const void *b) {
    return strcmp(((const entry *)a)->name, ((const entry *)b)->name);
}

static void save(docweave_client *c) {
    if (!c->save) return;
    if (c->ndocs) qsort(c->docs, c->ndocs, sizeof *c->docs, cmp_entries);
    FILE *f = fopen("docweave_state.txt", "w");
    if (!f) return;
    for (size_t i = 0; i < c->ndocs; i++) {
        const doc_t *d = &c->docs[i].doc;
        fprintf(f, "doc %s %lld\n", c->docs[i].name, (long long)d->next);
        size_t n = 0;
        placed *order = doc_order(d, d->root, &n);
        for (size_t j = 0; j < n; j++) {
            const dnode *nd = &d->nodes[order[j].id];
            fprintf(f, "node %lld %lld %s", (long long)order[j].id, (long long)nd->parent, KINDS[nd->kind]);
            if (nd->kind == K_SECTION) fprintf(f, " %s", nd->text);
            else if (nd->kind == K_SPAN) fprintf(f, " %s %s", STYLES[nd->style], nd->text);
            else if (nd->kind == K_LIST) fprintf(f, " %s", nd->ordered ? "ordered" : "bullet");
            else if (nd->kind == K_TABLE) fprintf(f, " %lld", (long long)nd->columns);
            fputc('\n', f);
            for (int a = 0; a < nd->nattrs; a++)
                fprintf(f, "attr %lld %s %s\n", (long long)order[j].id, nd->attrs[a].key, nd->attrs[a].value);
        }
        free(order);
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static int64_t *push_num(int64_t *xs, size_t *n, int64_t x) {
    xs = xrealloc(xs, (*n + 1) * sizeof *xs);
    xs[(*n)++] = x;
    return xs;
}

/* Cuts the first space-separated field off *s and returns it. */
static char *field(char **s) {
    char *start = *s;
    char *sp = strchr(start, ' ');
    if (sp) {
        *sp = '\0';
        *s = sp + 1;
    } else {
        *s = start + strlen(start);
    }
    return start;
}

static void parse_line(docweave_client *c, char *ln, entry **cur) {
    char *rest = ln;
    char *op = field(&rest);
    if (strcmp(op, "doc") == 0) {
        char *name = field(&rest);
        *cur = find_doc(c, name);
        if (!*cur) *cur = add_doc(c, name);
        (*cur)->doc.next = strtoll(rest, NULL, 10);
    } else if (strcmp(op, "node") == 0 && *cur) {
        doc_t *d = &(*cur)->doc;
        int64_t id = strtoll(field(&rest), NULL, 10);
        int64_t parent = strtoll(field(&rest), NULL, 10);
        int kind = kind_of(field(&rest));
        if (kind == K_NONE || id <= 0) return;
        int64_t next = d->next;
        dnode *n = doc_place(d, id, parent, kind);
        d->next = next;
        if (kind == K_SECTION) {
            snprintf(n->text, sizeof n->text, "%s", rest);
        } else if (kind == K_SPAN) {
            int st = style_of(field(&rest));
            n->style = st < 0 ? 0 : st;
            snprintf(n->text, sizeof n->text, "%s", rest);
        } else if (kind == K_LIST) {
            n->ordered = strcmp(rest, "ordered") == 0;
        } else if (kind == K_TABLE) {
            n->columns = strtoll(rest, NULL, 10);
        }
        if (parent == 0) d->root = id;
        else if (doc_node(d, parent)) kids_insert(&d->nodes[parent], -1, id);
    } else if (strcmp(op, "attr") == 0 && *cur) {
        dnode *n = doc_node(&(*cur)->doc, strtoll(field(&rest), NULL, 10));
        char *key = field(&rest);
        char *value = field(&rest);
        if (n) set_attr(n, key, value);
    } else if (strcmp(op, "snag") == 0) {
        c->snags = push_num(c->snags, &c->nsnags, strtoll(rest, NULL, 10));
    } else if (strcmp(op, "stall") == 0) {
        c->stalls = push_num(c->stalls, &c->nstalls, strtoll(rest, NULL, 10));
    }
}

docweave_client *docweave_connect(void) {
    docweave_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->save = true;
    FILE *f = fopen("docweave_fixture.txt", "r");
    if (!f) return c;
    char line[1024];
    entry *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = '\0';
        parse_line(c, line, &cur);
    }
    fclose(f);
    return c;
}

void docweave_disconnect(docweave_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->ndocs; i++) doc_free(&c->docs[i].doc);
    for (size_t i = 0; i < c->nbuilders; i++) {
        doc_free(&c->builders[i]->doc);
        free(c->builders[i]->stack);
        free(c->builders[i]);
    }
    free(c->builders);
    free(c->docs);
    free(c->snags);
    free(c->stalls);
    free(c);
}

static int done(docweave_client *c, int status) {
    save(c);
    return status;
}

/* The shared checks after the call's own argument checks: the document, its
   lock when writing, then the node. */
static int locate(docweave_client *c, const char *name, int64_t id, bool write, doc_t **d, dnode **n) {
    entry *e = find_doc(c, name);
    if (!e) return DOCWEAVE_NOT_FOUND;
    if (write && locked(c, name)) return DOCWEAVE_CONFLICT;
    *d = &e->doc;
    *n = doc_node(*d, id);
    return *n ? DOCWEAVE_OK : DOCWEAVE_NOT_FOUND;
}

static void copy_out(char *dst, size_t cap, const char *src) { snprintf(dst, cap, "%s", src); }

static docweave_builder *open_builder(docweave_client *c, const char *name, doc_t doc, int64_t base, int64_t at,
                                      bool fresh) {
    docweave_builder *b = xrealloc(NULL, sizeof *b);
    memset(b, 0, sizeof *b);
    b->c = c;
    snprintf(b->name, sizeof b->name, "%s", name);
    b->doc = doc;
    b->capstack = 8;
    b->stack = xrealloc(NULL, b->capstack * sizeof *b->stack);
    b->stack[0] = base;
    b->depth = 1;
    b->at = at;
    b->fresh = fresh;
    if (c->nbuilders == c->capbuilders) {
        c->capbuilders = c->capbuilders ? 2 * c->capbuilders : 4;
        c->builders = xrealloc(c->builders, c->capbuilders * sizeof *c->builders);
    }
    c->builders[c->nbuilders++] = b;
    return b;
}

static int start(docweave_client *c, const char *name, docweave_builder **out) {
    if (!valid_name(name)) return DOCWEAVE_INVALID;
    if (find_doc(c, name) || locked(c, name)) return DOCWEAVE_CONFLICT;
    doc_t d;
    memset(&d, 0, sizeof d);
    d.next = 1;
    doc_add(&d, 0, K_ROOT, -1);
    *out = open_builder(c, name, d, d.root, -1, true);
    return DOCWEAVE_OK;
}

static int live(const docweave_builder *b) {
    if (b->closed) return DOCWEAVE_INVALID;
    if (b->broken) return DOCWEAVE_BROKEN;
    return DOCWEAVE_OK;
}

static dnode *top_of(const docweave_builder *b) { return &b->doc.nodes[b->stack[b->depth - 1]]; }

static int fits(const docweave_builder *b, int kind) {
    const dnode *top = top_of(b);
    if (!holds(top->kind, kind)) return DOCWEAVE_NESTING;
    if (kind == K_CELL && (int64_t)top->nkids >= columns_of_row(&b->doc, b->stack[b->depth - 1]))
        return DOCWEAVE_NESTING;
    return DOCWEAVE_OK;
}

/* Creates a node in the innermost open one; its id goes to *id. */
static int make(docweave_builder *b, int kind, int64_t *id) {
    docweave_client *c = b->c;
    c->made++;
    if (listed(c->snags, c->nsnags, c->made)) {
        b->broken = true;
        return DOCWEAVE_BROKEN;
    }
    int64_t at = -1;
    if (b->depth == 1 && b->at >= 0) at = b->at++;
    dnode *n = doc_add(&b->doc, b->stack[b->depth - 1], kind, at);
    *id = (int64_t)(n - b->doc.nodes);
    b->made++;
    b->last = *id;
    return DOCWEAVE_OK;
}

static void push(docweave_builder *b, int64_t id) {
    if (b->depth == b->capstack) {
        b->capstack *= 2;
        b->stack = xrealloc(b->stack, b->capstack * sizeof *b->stack);
    }
    b->stack[b->depth++] = id;
}

/* Opens a node of this kind; arg_ok is the call's own argument check. */
static int open_node(docweave_builder *b, int kind, bool arg_ok, int64_t *id) {
    int st = live(b);
    if (st) return st;
    if (!arg_ok) return DOCWEAVE_INVALID;
    st = fits(b, kind);
    if (st) return st;
    st = make(b, kind, id);
    if (st) return st;
    push(b, *id);
    return DOCWEAVE_OK;
}

static int opener(docweave_builder *b, int kind) {
    b->c->calls++;
    int64_t id = 0;
    return done(b->c, open_node(b, kind, true, &id));
}

static int closer(docweave_builder *b, int kind) {
    b->c->calls++;
    int st = live(b);
    if (st) return done(b->c, st);
    const dnode *top = top_of(b);
    if (b->depth == 1 || top->kind != kind) return done(b->c, DOCWEAVE_NESTING);
    if (kind == K_ROW && (int64_t)top->nkids != columns_of_row(&b->doc, b->stack[b->depth - 1]))
        return done(b->c, DOCWEAVE_NESTING);
    b->depth--;
    return done(b->c, DOCWEAVE_OK);
}

static int span(docweave_builder *b, const char *text, int style) {
    int64_t id = 0;
    int st = make(b, K_SPAN, &id);
    if (st) return st;
    snprintf(b->doc.nodes[id].text, sizeof b->doc.nodes[id].text, "%s", text);
    b->doc.nodes[id].style = style;
    return DOCWEAVE_OK;
}

static int add_span(docweave_builder *b, const char *text, const char *style) {
    b->c->calls++;
    int st = live(b);
    if (st) return done(b->c, st);
    if (!valid_text(text) || !valid_style(style)) return done(b->c, DOCWEAVE_INVALID);
    st = fits(b, K_SPAN);
    if (st) return done(b->c, st);
    return done(b->c, span(b, text, style_of(style)));
}

static int whole(docweave_builder *b, int kind, const char *text) {
    b->c->calls++;
    int64_t id = 0;
    int st = open_node(b, kind, valid_text(text), &id);
    if (st) return done(b->c, st);
    st = span(b, text, 0);
    b->depth--;
    return done(b->c, st);
}

static void discard(docweave_builder *b) {
    b->closed = true;
    doc_free(&b->doc);
}

static int seal(docweave_builder *b, int64_t *made) {
    int st = live(b);
    if (st) return st;
    if (b->depth > 1) return DOCWEAVE_NESTING;
    docweave_client *c = b->c;
    c->tried++;
    if (listed(c->stalls, c->nstalls, c->tried)) return DOCWEAVE_BUSY;
    entry *e = find_doc(c, b->name);
    if (e) doc_free(&e->doc);
    else e = add_doc(c, b->name);
    e->doc = b->doc;
    memset(&b->doc, 0, sizeof b->doc);
    b->closed = true;
    *made = b->made;
    return DOCWEAVE_OK;
}

int docweave_@@dw_commit(docweave_builder *b, int64_t *made) {
    b->c->calls++;
    return done(b->c, seal(b, made));
}

int docweave_@@dw_abandon(docweave_builder *b) {
    b->c->calls++;
    if (b->closed) return done(b->c, DOCWEAVE_INVALID);
    discard(b);
    return done(b->c, DOCWEAVE_OK);
}

int docweave_@@dw_open_section(docweave_builder *b, «const char *title») {
    b->c->calls++;
    int64_t id = 0;
    int st = open_node(b, K_SECTION, valid_text(title), &id);
    if (st == DOCWEAVE_OK) snprintf(b->doc.nodes[id].text, sizeof b->doc.nodes[id].text, "%s", title);
    return done(b->c, st);
}

int docweave_@@dw_close_section(docweave_builder *b) { return closer(b, K_SECTION); }

int docweave_@@dw_open_para(docweave_builder *b) { return opener(b, K_PARA); }

int docweave_@@dw_close_para(docweave_builder *b) { return closer(b, K_PARA); }

int docweave_@@dw_open_list(docweave_builder *b, «bool ordered») {
    b->c->calls++;
    int64_t id = 0;
    int st = open_node(b, K_LIST, true, &id);
    if (st == DOCWEAVE_OK) b->doc.nodes[id].ordered = ordered;
    return done(b->c, st);
}

int docweave_@@dw_close_list(docweave_builder *b) { return closer(b, K_LIST); }

int docweave_@@dw_open_item(docweave_builder *b) { return opener(b, K_ITEM); }

int docweave_@@dw_close_item(docweave_builder *b) { return closer(b, K_ITEM); }

int docweave_@@dw_open_table(docweave_builder *b, «int64_t columns») {
    b->c->calls++;
    int64_t id = 0;
    int st = open_node(b, K_TABLE, columns >= 1 && columns <= 8, &id);
    if (st == DOCWEAVE_OK) b->doc.nodes[id].columns = columns;
    return done(b->c, st);
}

int docweave_@@dw_close_table(docweave_builder *b) { return closer(b, K_TABLE); }

int docweave_@@dw_open_row(docweave_builder *b) { return opener(b, K_ROW); }

int docweave_@@dw_close_row(docweave_builder *b) { return closer(b, K_ROW); }

int docweave_@@dw_open_cell(docweave_builder *b) { return opener(b, K_CELL); }

int docweave_@@dw_close_cell(docweave_builder *b) { return closer(b, K_CELL); }

int docweave_@@dw_plain(docweave_builder *b, «const char *text») { return add_span(b, text, "plain"); }

int docweave_@@dw_styled(docweave_builder *b, «const char *text, const char *style») { return add_span(b, text, style); }

int docweave_@@dw_para(docweave_builder *b, «const char *text») { return whole(b, K_PARA, text); }

int docweave_@@dw_item(docweave_builder *b, «const char *text») { return whole(b, K_ITEM, text); }

int docweave_@@dw_cell(docweave_builder *b, «const char *text») { return whole(b, K_CELL, text); }

int docweave_@@dw_attr(docweave_builder *b, «const char *key, const char *value») {
    b->c->calls++;
    int st = live(b);
    if (st) return done(b->c, st);
    if (!valid_key(key) || !valid_value(value)) return done(b->c, DOCWEAVE_INVALID);
    if (b->depth == 1 && !b->fresh) return done(b->c, DOCWEAVE_NESTING);
    return done(b->c, set_attr(top_of(b), key, value) ? DOCWEAVE_OK : DOCWEAVE_INVALID);
}

int docweave_@@dw_last_id(docweave_builder *b, int64_t *id) {
    b->c->calls++;
    int st = live(b);
    if (st == DOCWEAVE_OK) *id = b->last;
    return done(b->c, st);
}

int docweave_@@dw_begin(docweave_client *c, «const char *doc», docweave_builder **out) {
    c->calls++;
    return done(c, start(c, doc, out));
}

int docweave_@@dw_graft(docweave_client *c, «const char *doc, int64_t parent, int64_t index», docweave_builder **out) {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    doc_t *d = NULL;
    dnode *p = NULL;
    int st = locate(c, doc, parent, true, &d, &p);
    if (st) return done(c, st);
    if (p->kind == K_SPAN) return done(c, DOCWEAVE_NESTING);
    if (!valid_index(index, p->nkids)) return done(c, DOCWEAVE_INVALID);
    *out = open_builder(c, doc, doc_copy(d), parent, index, false);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_build(docweave_client *c, «const char *doc, docweave_plan plan, void *ctx», int64_t *made) {
    c->calls++;
    docweave_builder *b = NULL;
    int st = start(c, doc, &b);
    if (st) return done(c, st);
    st = plan(b, ctx);
    if (st == DOCWEAVE_OK) st = seal(b, made);
    if (!b->closed) discard(b);
    return done(c, st);
}

int docweave_@@dw_docs(docweave_client *c, «const char *after, int64_t limit», char names[][DOCWEAVE_NAME_MAX + 1],
                       int64_t *count) {
    c->calls++;
    if (limit < 1 || limit > 50) return done(c, DOCWEAVE_INVALID);
    if (c->ndocs) qsort(c->docs, c->ndocs, sizeof *c->docs, cmp_entries);
    int64_t n = 0;
    for (size_t i = 0; i < c->ndocs && n < limit; i++)
        if (strcmp(c->docs[i].name, after) > 0) copy_out(names[n++], DOCWEAVE_NAME_MAX + 1, c->docs[i].name);
    *count = n;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_exists(docweave_client *c, «const char *doc», bool *found) {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    *found = find_doc(c, doc) != NULL;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_drop(docweave_client *c, «const char *doc») {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, doc);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    if (locked(c, doc)) return done(c, DOCWEAVE_CONFLICT);
    remove_doc(c, e);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_copy(docweave_client *c, «const char *src, const char *dst») {
    c->calls++;
    if (!valid_name(src) || !valid_name(dst)) return done(c, DOCWEAVE_INVALID);
    if (!find_doc(c, src)) return done(c, DOCWEAVE_NOT_FOUND);
    if (locked(c, dst) || find_doc(c, dst)) return done(c, DOCWEAVE_CONFLICT);
    entry *e = add_doc(c, dst);
    e->doc = doc_copy(&find_doc(c, src)->doc);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_rename(docweave_client *c, «const char *src, const char *dst») {
    c->calls++;
    if (!valid_name(src) || !valid_name(dst)) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, src);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    if (locked(c, src) || locked(c, dst) || find_doc(c, dst)) return done(c, DOCWEAVE_CONFLICT);
    snprintf(e->name, sizeof e->name, "%s", dst);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_size(docweave_client *c, «const char *doc», int64_t *count) {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, doc);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    *count = e->doc.count;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_render(docweave_client *c, «const char *doc, int64_t node», char *out) {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = locate(c, doc, node, false, &d, &n);
    if (st) return done(c, st);
    sbuf b = {0};
    render(d, node, &b);
    copy_out(out, DOCWEAVE_RENDER_MAX, b.s);
    free(b.s);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_root(docweave_client *c, «const char *doc», int64_t *id) {
    c->calls++;
    if (!valid_name(doc)) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, doc);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    *id = e->doc.root;
    return done(c, DOCWEAVE_OK);
}

/* The read prologue: name, document, node. */
static int reading(docweave_client *c, const char *doc, int64_t id, doc_t **d, dnode **n) {
    if (!valid_name(doc)) return DOCWEAVE_INVALID;
    return locate(c, doc, id, false, d, n);
}

int docweave_@@dw_parent(docweave_client *c, «const char *doc, int64_t node», int64_t *id) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st == DOCWEAVE_OK) *id = n->parent;
    return done(c, st);
}

int docweave_@@dw_children(docweave_client *c, «const char *doc, int64_t node», int64_t *ids, int64_t *count) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st) return done(c, st);
    for (size_t i = 0; i < n->nkids && i < DOCWEAVE_IDS_MAX; i++) ids[i] = n->kids[i];
    *count = (int64_t)n->nkids;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_kind(docweave_client *c, «const char *doc, int64_t node», char *kind) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st == DOCWEAVE_OK) copy_out(kind, DOCWEAVE_WORD_MAX + 1, KINDS[n->kind]);
    return done(c, st);
}

int docweave_@@dw_text_of(docweave_client *c, «const char *doc, int64_t node», char *text) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st) return done(c, st);
    if (n->kind != K_SECTION && n->kind != K_SPAN) return done(c, DOCWEAVE_NESTING);
    copy_out(text, DOCWEAVE_TEXT_MAX + 1, n->text);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_style_of(docweave_client *c, «const char *doc, int64_t node», char *style) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st) return done(c, st);
    if (n->kind != K_SPAN) return done(c, DOCWEAVE_NESTING);
    copy_out(style, DOCWEAVE_WORD_MAX + 1, STYLES[n->style]);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_walk(docweave_client *c, «const char *doc, int64_t after, int64_t limit», docweave_step *out,
                       int64_t *count) {
    c->calls++;
    if (!valid_name(doc) || limit < 1 || limit > 50) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, doc);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    const doc_t *d = &e->doc;
    if (after != 0 && !doc_node(d, after)) return done(c, DOCWEAVE_NOT_FOUND);
    size_t n = 0, start = 0;
    placed *order = doc_order(d, d->root, &n);
    if (after != 0) {
        while (order[start].id != after) start++;
        start++;
    }
    int64_t k = 0;
    for (size_t i = start; i < n && k < limit; i++, k++) {
        out[k].id = order[i].id;
        out[k].depth = order[i].depth;
        copy_out(out[k].kind, sizeof out[k].kind, KINDS[d->nodes[order[i].id].kind]);
    }
    *count = k;
    free(order);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_find(docweave_client *c, «const char *doc, const char *key, const char *value», int64_t *ids,
                       int64_t *count) {
    c->calls++;
    if (!valid_name(doc) || !valid_key(key) || !valid_value(value)) return done(c, DOCWEAVE_INVALID);
    entry *e = find_doc(c, doc);
    if (!e) return done(c, DOCWEAVE_NOT_FOUND);
    size_t n = 0;
    placed *order = doc_order(&e->doc, e->doc.root, &n);
    int64_t k = 0;
    for (size_t i = 0; i < n; i++) {
        const char *v = get_attr(&e->doc.nodes[order[i].id], key);
        if (v && strcmp(v, value) == 0) {
            if (k < DOCWEAVE_IDS_MAX) ids[k] = order[i].id;
            k++;
        }
    }
    *count = k;
    free(order);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_get_attr(docweave_client *c, «const char *doc, int64_t node, const char *key», char *value) {
    c->calls++;
    if (!valid_name(doc) || !valid_key(key)) return done(c, DOCWEAVE_INVALID);
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = locate(c, doc, node, false, &d, &n);
    if (st) return done(c, st);
    const char *v = get_attr(n, key);
    if (!v) return done(c, DOCWEAVE_NOT_FOUND);
    copy_out(value, DOCWEAVE_VALUE_MAX + 1, v);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_attrs(docweave_client *c, «const char *doc, int64_t node», docweave_attr *out, int64_t *count) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = reading(c, doc, node, &d, &n);
    if (st) return done(c, st);
    for (int i = 0; i < n->nattrs; i++) out[i] = n->attrs[i];
    *count = n->nattrs;
    return done(c, DOCWEAVE_OK);
}

/* The edit prologue: name, the call's own argument check, document, lock, node. */
static int editing(docweave_client *c, const char *doc, bool args_ok, int64_t id, doc_t **d, dnode **n) {
    if (!valid_name(doc) || !args_ok) return DOCWEAVE_INVALID;
    return locate(c, doc, id, true, d, n);
}

int docweave_@@dw_set_attr(docweave_client *c, «const char *doc, int64_t node, const char *key, const char *value») {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, valid_key(key) && valid_value(value), node, &d, &n);
    if (st) return done(c, st);
    return done(c, set_attr(n, key, value) ? DOCWEAVE_OK : DOCWEAVE_INVALID);
}

int docweave_@@dw_del_attr(docweave_client *c, «const char *doc, int64_t node, const char *key») {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, valid_key(key), node, &d, &n);
    if (st) return done(c, st);
    for (int i = 0; i < n->nattrs; i++) {
        if (strcmp(n->attrs[i].key, key) == 0) {
            memmove(n->attrs + i, n->attrs + i + 1, (size_t)(n->nattrs - i - 1) * sizeof *n->attrs);
            n->nattrs--;
            return done(c, DOCWEAVE_OK);
        }
    }
    return done(c, DOCWEAVE_NOT_FOUND);
}

int docweave_@@dw_set_text(docweave_client *c, «const char *doc, int64_t node, const char *text») {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, valid_text(text), node, &d, &n);
    if (st) return done(c, st);
    if (n->kind == K_SECTION || n->kind == K_SPAN) {
        snprintf(n->text, sizeof n->text, "%s", text);
    } else if (n->kind == K_PARA || n->kind == K_ITEM || n->kind == K_CELL) {
        for (size_t i = 0; i < n->nkids; i++) doc_forget(d, n->kids[i]);
        n->nkids = 0;
        dnode *s = doc_add(d, node, K_SPAN, -1);
        snprintf(s->text, sizeof s->text, "%s", text);
    } else {
        return done(c, DOCWEAVE_NESTING);
    }
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_restyle(docweave_client *c, «const char *doc, int64_t node, const char *style») {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, valid_style(style), node, &d, &n);
    if (st) return done(c, st);
    if (n->kind != K_SPAN) return done(c, DOCWEAVE_NESTING);
    n->style = style_of(style);
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_insert_para(docweave_client *c, «const char *doc, int64_t parent, int64_t index, const char *text»,
                              int64_t *id) {
    c->calls++;
    doc_t *d = NULL;
    dnode *p = NULL;
    int st = editing(c, doc, valid_text(text), parent, &d, &p);
    if (st) return done(c, st);
    if (!holds(p->kind, K_PARA)) return done(c, DOCWEAVE_NESTING);
    if (!valid_index(index, p->nkids)) return done(c, DOCWEAVE_INVALID);
    int64_t para = d->next;
    doc_add(d, parent, K_PARA, index);
    dnode *s = doc_add(d, para, K_SPAN, -1);
    snprintf(s->text, sizeof s->text, "%s", text);
    *id = para;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_delete(docweave_client *c, «const char *doc, int64_t node», int64_t *removed) {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, true, node, &d, &n);
    if (st) return done(c, st);
    if (n->kind == K_ROOT || n->kind == K_CELL) return done(c, DOCWEAVE_NESTING);
    size_t count = 0;
    placed *gone = doc_order(d, node, &count);
    kids_remove(&d->nodes[n->parent], node);
    for (size_t i = 0; i < count; i++) doc_forget(d, gone[i].id);
    free(gone);
    *removed = (int64_t)count;
    return done(c, DOCWEAVE_OK);
}

int docweave_@@dw_move(docweave_client *c, «const char *doc, int64_t node, int64_t parent, int64_t index») {
    c->calls++;
    doc_t *d = NULL;
    dnode *n = NULL;
    int st = editing(c, doc, true, node, &d, &n);
    if (st) return done(c, st);
    dnode *p = doc_node(d, parent);
    if (!p) return done(c, DOCWEAVE_NOT_FOUND);
    if (n->kind == K_ROOT || n->kind == K_CELL) return done(c, DOCWEAVE_NESTING);
    for (int64_t up = parent; up != 0; up = d->nodes[up].parent)
        if (up == node) return done(c, DOCWEAVE_NESTING);
    if (!holds(p->kind, n->kind)) return done(c, DOCWEAVE_NESTING);
    if (n->kind == K_ROW && p->columns != columns_of_row(d, node)) return done(c, DOCWEAVE_NESTING);
    size_t count = p->nkids - (kids_index(p, node) >= 0 ? 1 : 0);
    if (!valid_index(index, count)) return done(c, DOCWEAVE_INVALID);
    kids_remove(&d->nodes[n->parent], node);
    kids_insert(p, index, node);
    n->parent = parent;
    return done(c, DOCWEAVE_OK);
}
