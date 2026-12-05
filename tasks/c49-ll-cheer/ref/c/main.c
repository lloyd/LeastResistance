#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void *grow(void *p, size_t n, size_t size) {
    void *q = realloc(p, (n ? n : 1) * size);
    if (!q) exit(1);
    return q;
}

static void kg(char *buf, size_t size, int64_t grams) {
    snprintf(buf, size, "%" PRId64 ".%03" PRId64, grams / 1000, grams % 1000);
}

/* A growable list of ids, kept for membership tests and batching. */
typedef struct {
    int64_t *v;
    size_t n;
} ids_t;

static bool has(const ids_t *s, int64_t id) {
    for (size_t i = 0; i < s->n; i++)
        if (s->v[i] == id) return true;
    return false;
}

static void add(ids_t *s, int64_t id) {
    s->v = grow(s->v, s->n + 1, sizeof *s->v);
    s->v[s->n++] = id;
}

static int cmp_i64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

/* What one other member gets: their handle, and their records or, when
   their training is hidden from you, none. */
typedef struct {
    char handle[LIFTLOG_SLUG_MAX + 1];
    bool hidden;
    liftlog_record *records;
    int64_t n;
} todo_t;

static void cheer(liftlog_client *c, const char *token, int64_t me, ids_t *cheered, const char *name, int64_t day) {
    liftlog_club club;
    int st = liftlog_@@ll_club_find(c, «token, name», &club);
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        printf("%s: no such club\n", name);
        return;
    }
    check(st);
    ids_t others = {NULL, 0};
    bool member = false;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_member page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        check(liftlog_@@ll_club_members(c, «token, club.id, cursor, PAGE», page, &got, next));
        for (int64_t i = 0; i < got; i++) {
            if (page[i].athlete == me) member = true;
            else add(&others, page[i].athlete);
        }
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    if (!member) {
        printf("%s: not a member\n", name);
        free(others.v);
        return;
    }
    todo_t *todo = grow(NULL, others.n, sizeof *todo);
    for (size_t i = 0; i < others.n; i += PAGE) {
        int64_t n = (int64_t)(others.n - i < PAGE ? others.n - i : PAGE), got = 0;
        liftlog_athlete found[PAGE];
        check(liftlog_@@ll_athletes_get_many(c, «token, others.v + i, n», found, &got));
        for (int64_t j = 0; j < n; j++)
            for (int64_t k = 0; k < got; k++)
                if (found[k].id == others.v[i + (size_t)j]) snprintf(todo[i + (size_t)j].handle, sizeof todo[0].handle, "%s", found[k].handle);
    }
    ids_t wanted = {NULL, 0};
    for (size_t i = 0; i < others.n; i++) {
        todo_t *t = &todo[i];
        t->hidden = false;
        t->records = NULL;
        t->n = 0;
        cursor[0] = 0;
        do {
            liftlog_record page[PAGE];
            int64_t got = 0;
            char next[LIFTLOG_CURSOR_MAX + 1];
            st = liftlog_@@ll_records_since(c, «token, others.v[i], day, cursor, PAGE», page, &got, next);
            if (st == LIFTLOG_DENIED) {
                t->hidden = true;
                break;
            }
            check(st);
            for (int64_t k = 0; k < got; k++) {
                if (has(cheered, page[k].id)) continue;
                t->records = grow(t->records, (size_t)t->n + 1, sizeof *t->records);
                t->records[t->n++] = page[k];
                if (!has(&wanted, page[k].exercise)) add(&wanted, page[k].exercise);
            }
            snprintf(cursor, sizeof cursor, "%s", next);
        } while (cursor[0]);
    }
    if (wanted.n > 1) qsort(wanted.v, wanted.n, sizeof *wanted.v, cmp_i64);
    liftlog_exercise *exercises = grow(NULL, wanted.n, sizeof *exercises);
    int64_t nex = 0;
    for (size_t i = 0; i < wanted.n; i += PAGE) {
        int64_t n = (int64_t)(wanted.n - i < PAGE ? wanted.n - i : PAGE), got = 0;
        check(liftlog_@@ll_exercises_get_many(c, «token, wanted.v + i, n», exercises + nex, &got));
        nex += got;
    }
    int64_t posted = 0;
    for (size_t i = 0; i < others.n; i++) {
        const todo_t *t = &todo[i];
        if (t->hidden) printf("%s private\n", t->handle);
        for (int64_t k = 0; k < t->n; k++) {
            const liftlog_record *r = &t->records[k];
            const char *exercise = "";
            for (int64_t j = 0; j < nex; j++)
                if (exercises[j].id == r->exercise) exercise = exercises[j].name;
            char load[32], text[LIFTLOG_TEXT_MAX + 1];
            int64_t id = 0;
            kg(load, sizeof load, r->grams);
            snprintf(text, sizeof text, "Nice %s: %s kg x %" PRId64, exercise, load, r->reps);
            check(liftlog_@@ll_comment_post(c, «token, "record", r->id, text», &id));
            add(cheered, r->id);
            posted++;
            printf("%s %s %s x %" PRId64 "\n", t->handle, exercise, load, r->reps);
        }
        free(t->records);
    }
    printf("%s: %" PRId64 " new\n", name, posted);
    free(todo);
    free(exercises);
    free(wanted.v);
    free(others.v);
}

int main(void) {
    static char line[4096];
    char handle[64] = "", password[64] = "", token[LIFTLOG_TOKEN_MAX + 1] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    liftlog_client *c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    int64_t me = 0;
    check(liftlog_@@ll_whoami(c, «token», &me));
    ids_t cheered = {NULL, 0};
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_comment page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        check(liftlog_@@ll_comments_by(c, «token, me, cursor, PAGE», page, &got, next));
        for (int64_t i = 0; i < got; i++)
            if (strcmp(page[i].kind, "record") == 0) add(&cheered, page[i].target);
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    while (fgets(line, sizeof line, stdin)) {
        char name[64] = "";
        long long day = 0;
        if (sscanf(line, "cheer %63s %lld", name, &day) == 2) cheer(c, token, me, &cheered, name, day);
    }
    free(cheered.v);
    liftlog_disconnect(c);
    return 0;
}
