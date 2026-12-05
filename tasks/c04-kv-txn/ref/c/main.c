#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"

#define MAX_OPS 4096
#define MAX_MARKS 64

/* Failures that are the program's, not the library's, numbered past every library status. */
enum { MISMATCH = 100, ABORTED = 101 };

typedef struct {
    char op[16], a[64], b[64], c[64];
} op_t;

typedef struct {
    kvtape_client *client;
    char tapes[MAX_MARKS][64];
    int64_t at[MAX_MARKS];
    int nmarks;
    int64_t written;
} group_t;

static const char *kind_name(int st) {
    switch (st) {
    case KVTAPE_INVALID: return "invalid";
    case KVTAPE_NOT_FOUND: return "not_found";
    case KVTAPE_CONFLICT: return "conflict";
    case MISMATCH: return "mismatch";
    case ABORTED: return "aborted";
    default: return "unknown";
    }
}

static int mark(group_t *g, const char *tape) {
    for (int i = 0; i < g->nmarks; i++)
        if (strcmp(g->tapes[i], tape) == 0) return KVTAPE_OK;
    if (g->nmarks == MAX_MARKS) return KVTAPE_INVALID;
    int64_t at = 0;
    int st = kvtape_@@mark(g->client, «tape», &at);
    if (st != KVTAPE_OK) return st;
    snprintf(g->tapes[g->nmarks], sizeof g->tapes[0], "%s", tape);
    g->at[g->nmarks++] = at;
    return KVTAPE_OK;
}

static int64_t parse_int(const char *s) {
    return (int64_t)strtoll(s, NULL, 10);
}

static int apply(group_t *g, const op_t *o) {
    kvtape_client *c = g->client;
    const char *tape = o->a, *key = o->b;
    int64_t value = 0, off = 0;
    int st = KVTAPE_OK;
    if (strcmp(o->op, "set") == 0 || strcmp(o->op, "del") == 0 || strcmp(o->op, "add") == 0) {
        st = mark(g, tape);
        if (st == KVTAPE_OK && o->op[0] == 's') {
            value = parse_int(o->c);
            st = kvtape_@@put(c, «tape, key, value», &off);
        } else if (st == KVTAPE_OK && o->op[0] == 'd') {
            st = kvtape_@@remove(c, «tape, key», &off);
        } else if (st == KVTAPE_OK) {
            st = kvtape_@@get(c, «tape, key», &value);
            value += parse_int(o->c);
            if (st == KVTAPE_OK) st = kvtape_@@put(c, «tape, key, value», &off);
        }
        if (st == KVTAPE_OK) g->written++;
        return st;
    }
    if (strcmp(o->op, "move") == 0) {
        const char *src = o->a, *dst = o->b, *mkey = o->c;
        st = mark(g, src);
        if (st == KVTAPE_OK) st = mark(g, dst);
        if (st == KVTAPE_OK) st = kvtape_@@get(c, «src, mkey», &value);
        if (st == KVTAPE_OK) st = kvtape_@@put(c, «dst, mkey, value», &off);
        if (st != KVTAPE_OK) return st;
        g->written++;
        st = kvtape_@@remove(c, «src, mkey», &off);
        if (st == KVTAPE_OK) g->written++;
        return st;
    }
    if (strcmp(o->op, "expect") == 0) {
        st = kvtape_@@get(c, «tape, key», &value);
        if (st == KVTAPE_OK && value != parse_int(o->c)) st = MISMATCH;
        return st;
    }
    return strcmp(o->op, "abort") == 0 ? ABORTED : KVTAPE_OK;
}

static void run_group(kvtape_client *c, const char *label, const op_t *ops, int nops) {
    group_t g = {.client = c};
    for (int n = 0; n < nops; n++) {
        int st = apply(&g, &ops[n]);
        if (st == KVTAPE_OK) continue;
        for (int i = 0; i < g.nmarks; i++) {
            const char *tape = g.tapes[i];
            int64_t at = g.at[i];
            if (kvtape_@@rewind(c, «tape, at») != KVTAPE_OK) exit(1);
        }
        printf("%s failed %d %s undone %" PRId64 "\n", label, n + 1, kind_name(st), g.written);
        return;
    }
    printf("%s ok %" PRId64 "\n", label, g.written);
}

static void top(kvtape_client *c, const char *cmd, const char *tape) {
    int64_t a = 0, b = 0;
    int st;
    if (strcmp(cmd, "check") == 0) {
        st = kvtape_@@records(c, «tape», &a);
        if (st == KVTAPE_OK) st = kvtape_@@size(c, «tape», &b);
        if (st == KVTAPE_OK) printf("%s records %" PRId64 " live %" PRId64 "\n", tape, a, b);
    } else {
        st = kvtape_@@compact(c, «tape», &a);
        if (st == KVTAPE_OK) printf("%s dropped %" PRId64 "\n", tape, a);
    }
    if (st == KVTAPE_NOT_FOUND) printf("%s missing\n", tape);
    else if (st == KVTAPE_INVALID) printf("%s invalid\n", tape);
}

int main(void) {
    static char line[4096];
    static op_t ops[MAX_OPS];
    char label[64] = "";
    int nops = 0;
    bool in_group = false;
    kvtape_client *c = kvtape_connect();
    while (fgets(line, sizeof line, stdin)) {
        op_t o = {0};
        if (sscanf(line, "%15s %63s %63s %63s", o.op, o.a, o.b, o.c) < 1) continue;
        if (in_group && strcmp(o.op, "end") == 0) {
            run_group(c, label, ops, nops);
            in_group = false;
        } else if (in_group) {
            if (nops < MAX_OPS) ops[nops++] = o;
        } else if (strcmp(o.op, "begin") == 0) {
            snprintf(label, sizeof label, "%s", o.a);
            nops = 0;
            in_group = true;
        } else {
            top(c, o.op, o.a);
        }
    }
    kvtape_disconnect(c);
    return 0;
}
