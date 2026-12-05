#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"

#define PAGE 100

typedef struct {
    kvtape_entry *rows;
    size_t len, cap;
} rows_t;

static void check(int st) {
    if (st != KVTAPE_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* Reads every covered key of tape into r, in ascending order; returns the status of the first failed scan. */
static int read_all(kvtape_client *c, const char *tape, const char *prefix, rows_t *r) {
    char after[KVTAPE_KEY_MAX + 1] = "";
    r->len = 0;
    for (;;) {
        if (r->cap - r->len < PAGE) {
            r->cap = r->cap * 2 + PAGE;
            kvtape_entry *grown = realloc(r->rows, r->cap * sizeof *r->rows);
            if (!grown) exit(1);
            r->rows = grown;
        }
        int64_t got = 0;
        int st = kvtape_@@scan(c, «tape, prefix, after, PAGE», r->rows + r->len, &got);
        if (st != KVTAPE_OK) return st;
        r->len += (size_t)got;
        if (got < PAGE) return KVTAPE_OK;
        snprintf(after, sizeof after, "%s", r->rows[r->len - 1].key);
    }
}

static int64_t merged(const char *rule, int64_t cur, int64_t src) {
    if (strcmp(rule, "keep") == 0) return cur;
    if (strcmp(rule, "take") == 0) return src;
    if (strcmp(rule, "sum") == 0) return cur + src;
    return cur > src ? cur : src;
}

static void job(kvtape_client *c, const char *cmd, const char *src, const char *dst, const char *rule,
                const char *prefix, rows_t *from, rows_t *to) {
    int st = read_all(c, src, prefix, from);
    if (st == KVTAPE_NOT_FOUND) {
        printf("%s missing\n", src);
        return;
    }
    if (st == KVTAPE_INVALID) {
        printf("%s invalid\n", src);
        return;
    }
    check(st);
    st = read_all(c, dst, prefix, to);
    if (st == KVTAPE_NOT_FOUND) {
        check(kvtape_@@create(c, «dst»));
        printf("created %s\n", dst);
        to->len = 0;
    } else if (st == KVTAPE_INVALID) {
        printf("%s invalid\n", dst);
        return;
    } else {
        check(st);
    }

    /* Both lists are in ascending key order, so one pass pairs them up; a
       rejected key is flagged by clearing its first byte, as no key is empty. */
    int added = 0, updated = 0, same = 0, rejected = 0;
    size_t j = 0;
    int64_t off = 0;
    for (size_t i = 0; i < from->len; i++) {
        char *key = from->rows[i].key;
        int64_t value = from->rows[i].value;
        while (j < to->len && strcmp(to->rows[j].key, key) < 0) j++;
        if (j == to->len || strcmp(to->rows[j].key, key) != 0) {
            check(kvtape_@@put(c, «dst, key, value», &off));
            added++;
            continue;
        }
        int64_t cur = to->rows[j].value, next = merged(rule, cur, value);
        if (next == cur) {
            same++;
            continue;
        }
        st = kvtape_@@put(c, «dst, key, next», &off);
        if (st == KVTAPE_INVALID) {
            rejected++;
            key[0] = '\0';
            continue;
        }
        check(st);
        updated++;
    }
    int64_t dropped = 0;
    if (added + updated > 0) check(kvtape_@@compact(c, «dst», &dropped));
    printf("%s %s %s added %d updated %d unchanged %d rejected %d dropped %" PRId64, cmd, src, dst, added, updated,
           same, rejected, dropped);
    if (strcmp(cmd, "drain") == 0) {
        int64_t cleared = 0;
        for (size_t i = 0; i < from->len; i++) {
            const char *key = from->rows[i].key;
            if (key[0]) check(kvtape_@@remove(c, «src, key», &off));
        }
        if (added + updated + same > 0) check(kvtape_@@compact(c, «src», &cleared));
        printf(" cleared %" PRId64, cleared);
    }
    putchar('\n');
}

int main(void) {
    static char line[4096];
    rows_t from = {0}, to = {0};
    kvtape_client *c = kvtape_connect();
    while (fgets(line, sizeof line, stdin)) {
        char cmd[16], src[64], dst[64], rule[16], prefix[128] = "";
        if (sscanf(line, "%15s %63s %63s %15s %127s", cmd, src, dst, rule, prefix) < 4) continue;
        job(c, cmd, src, dst, rule, prefix, &from, &to);
    }
    free(from.rows);
    free(to.rows);
    kvtape_disconnect(c);
    return 0;
}
