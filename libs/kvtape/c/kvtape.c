/* kvtape: named append-only key-value tapes. See kvtape.md. */
#include "kvtape.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAME_MAX_LEN 16
#define LIMIT ((int64_t)1 << 53)

typedef struct {
    char key[KVTAPE_KEY_MAX + 1];
    int64_t value;
    bool del;
} record;

typedef struct {
    char name[NAME_MAX_LEN + 1];
    record *recs;
    size_t len, cap;
} tape_t;

struct kvtape_client {
    tape_t *tapes;
    size_t ntapes, cap;
    long long calls;
    bool save;
};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("kvtape: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static bool valid_name(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > NAME_MAX_LEN) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    }
    return true;
}

static bool valid_key(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > KVTAPE_KEY_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || strchr("_.:-", ch))) return false;
    }
    return true;
}

static tape_t *find_tape(kvtape_client *c, const char *name) {
    for (size_t i = 0; i < c->ntapes; i++)
        if (strcmp(c->tapes[i].name, name) == 0) return &c->tapes[i];
    return NULL;
}

static tape_t *add_tape(kvtape_client *c, const char *name) {
    if (c->ntapes == c->cap) {
        c->cap = c->cap ? 2 * c->cap : 8;
        c->tapes = xrealloc(c->tapes, c->cap * sizeof *c->tapes);
    }
    tape_t *t = &c->tapes[c->ntapes++];
    memset(t, 0, sizeof *t);
    snprintf(t->name, sizeof t->name, "%s", name);
    return t;
}

static void push(tape_t *t, const char *key, int64_t value, bool del) {
    if (t->len == t->cap) {
        t->cap = t->cap ? 2 * t->cap : 16;
        t->recs = xrealloc(t->recs, t->cap * sizeof *t->recs);
    }
    record *r = &t->recs[t->len++];
    snprintf(r->key, sizeof r->key, "%s", key);
    r->value = value;
    r->del = del;
}

/* Index of the latest record for key if that record is a put, else -1. */
static long latest_put(const tape_t *t, const char *key) {
    for (size_t i = t->len; i-- > 0;)
        if (strcmp(t->recs[i].key, key) == 0) return t->recs[i].del ? -1 : (long)i;
    return -1;
}

static int cmp_names(const void *a, const void *b) {
    return strcmp(((const tape_t *)a)->name, ((const tape_t *)b)->name);
}

static void save(kvtape_client *c) {
    if (!c->save) return;
    if (c->ntapes) qsort(c->tapes, c->ntapes, sizeof *c->tapes, cmp_names);
    FILE *f = fopen("kvtape_state.txt", "w");
    if (!f) return;
    for (size_t i = 0; i < c->ntapes; i++) {
        fprintf(f, "tape %s\n", c->tapes[i].name);
        for (size_t j = 0; j < c->tapes[i].len; j++) {
            const record *r = &c->tapes[i].recs[j];
            if (r->del) fprintf(f, "del %s\n", r->key);
            else fprintf(f, "put %s %lld\n", r->key, (long long)r->value);
        }
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

kvtape_client *kvtape_connect(void) {
    kvtape_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->save = true;
    FILE *f = fopen("kvtape_fixture.txt", "r");
    if (!f) return c;
    char line[256], op[16], a[64];
    long long v = 0;
    tape_t *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        int n = sscanf(line, "%15s %63s %lld", op, a, &v);
        if (n < 2) continue;
        if (strcmp(op, "tape") == 0) {
            cur = find_tape(c, a);
            if (!cur) cur = add_tape(c, a);
        } else if (cur && strcmp(op, "put") == 0 && n == 3) {
            push(cur, a, (int64_t)v, false);
        } else if (cur && strcmp(op, "del") == 0) {
            push(cur, a, 0, true);
        }
    }
    fclose(f);
    return c;
}

void kvtape_disconnect(kvtape_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->ntapes; i++) free(c->tapes[i].recs);
    free(c->tapes);
    free(c);
}

static int done(kvtape_client *c, int status) {
    save(c);
    return status;
}

/* Name check, then existence, as every tape function begins. */
static int open_tape(kvtape_client *c, const char *name, tape_t **out) {
    if (!valid_name(name)) return KVTAPE_INVALID;
    *out = find_tape(c, name);
    return *out ? KVTAPE_OK : KVTAPE_NOT_FOUND;
}

int kvtape_@@create(kvtape_client *c, «const char *tape») {
    c->calls++;
    if (!valid_name(tape)) return done(c, KVTAPE_INVALID);
    if (find_tape(c, tape)) return done(c, KVTAPE_CONFLICT);
    add_tape(c, tape);
    return done(c, KVTAPE_OK);
}

int kvtape_@@open(kvtape_client *c, «const char *tape») {
    c->calls++;
    tape_t *t = NULL;
    return done(c, open_tape(c, tape, &t));
}

int kvtape_@@put(kvtape_client *c, «const char *tape, const char *key, int64_t value», int64_t *offset) {
    c->calls++;
    if (!valid_key(key)) return done(c, KVTAPE_INVALID);
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    if (value <= -LIMIT || value >= LIMIT) return done(c, KVTAPE_INVALID);
    push(t, key, value, false);
    *offset = (int64_t)t->len - 1;
    return done(c, KVTAPE_OK);
}

int kvtape_@@get(kvtape_client *c, «const char *tape, const char *key», int64_t *value) {
    c->calls++;
    if (!valid_key(key)) return done(c, KVTAPE_INVALID);
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    long i = latest_put(t, key);
    if (i < 0) return done(c, KVTAPE_NOT_FOUND);
    *value = t->recs[i].value;
    return done(c, KVTAPE_OK);
}

int kvtape_@@remove(kvtape_client *c, «const char *tape, const char *key», int64_t *offset) {
    c->calls++;
    if (!valid_key(key)) return done(c, KVTAPE_INVALID);
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    if (latest_put(t, key) < 0) return done(c, KVTAPE_NOT_FOUND);
    push(t, key, 0, true);
    *offset = (int64_t)t->len - 1;
    return done(c, KVTAPE_OK);
}

int kvtape_@@contains(kvtape_client *c, «const char *tape, const char *key», bool *found) {
    c->calls++;
    if (!valid_key(key)) return done(c, KVTAPE_INVALID);
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    *found = latest_put(t, key) >= 0;
    return done(c, KVTAPE_OK);
}

/* The live puts of a tape: the latest record of each key, if a put, in log order. */
static size_t live_indices(const tape_t *t, size_t *idx) {
    size_t n = 0;
    for (size_t i = 0; i < t->len; i++) {
        if (t->recs[i].del) continue;
        bool latest = true;
        for (size_t j = i + 1; j < t->len && latest; j++)
            if (strcmp(t->recs[j].key, t->recs[i].key) == 0) latest = false;
        if (latest) idx[n++] = i;
    }
    return n;
}

int kvtape_@@size(kvtape_client *c, «const char *tape», int64_t *count) {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    size_t *idx = xrealloc(NULL, t->len * sizeof *idx);
    *count = (int64_t)live_indices(t, idx);
    free(idx);
    return done(c, KVTAPE_OK);
}

int kvtape_@@records(kvtape_client *c, «const char *tape», int64_t *count) {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    *count = (int64_t)t->len;
    return done(c, KVTAPE_OK);
}

static const tape_t *sort_tape;

static int cmp_idx_key(const void *a, const void *b) {
    return strcmp(sort_tape->recs[*(const size_t *)a].key, sort_tape->recs[*(const size_t *)b].key);
}

int kvtape_@@scan(kvtape_client *c, «const char *tape, const char *prefix, const char *after, int64_t limit»,
                  kvtape_entry *out, int64_t *count) {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    if (limit < 1 || limit > 100) return done(c, KVTAPE_INVALID);
    size_t *idx = xrealloc(NULL, t->len * sizeof *idx);
    size_t n = live_indices(t, idx), m = 0, plen = strlen(prefix);
    for (size_t i = 0; i < n; i++) {
        const char *k = t->recs[idx[i]].key;
        if (strncmp(k, prefix, plen) == 0 && strcmp(k, after) > 0) idx[m++] = idx[i];
    }
    sort_tape = t;
    if (m) qsort(idx, m, sizeof *idx, cmp_idx_key);
    int64_t k = 0;
    for (; k < limit && (size_t)k < m; k++) {
        snprintf(out[k].key, sizeof out[k].key, "%s", t->recs[idx[k]].key);
        out[k].value = t->recs[idx[k]].value;
    }
    *count = k;
    free(idx);
    return done(c, KVTAPE_OK);
}

int kvtape_@@compact(kvtape_client *c, «const char *tape», int64_t *dropped) {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    size_t *idx = xrealloc(NULL, t->len * sizeof *idx);
    size_t n = live_indices(t, idx);
    for (size_t i = 0; i < n; i++) t->recs[i] = t->recs[idx[i]];
    *dropped = (int64_t)(t->len - n);
    t->len = n;
    free(idx);
    return done(c, KVTAPE_OK);
}

int kvtape_@@mark(kvtape_client *c, «const char *tape», int64_t *offset) {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    *offset = (int64_t)t->len;
    return done(c, KVTAPE_OK);
}

int kvtape_@@rewind(kvtape_client *c, «const char *tape, int64_t offset») {
    c->calls++;
    tape_t *t = NULL;
    int st = open_tape(c, tape, &t);
    if (st) return done(c, st);
    if (offset < 0 || (uint64_t)offset > t->len) return done(c, KVTAPE_INVALID);
    t->len = (size_t)offset;
    return done(c, KVTAPE_OK);
}
