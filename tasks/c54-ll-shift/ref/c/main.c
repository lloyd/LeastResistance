#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define FIELD 64
#define MAX_ARGS 64
#define MAX_DAY 100000

static liftlog_client *c;
static char token[LIFTLOG_TOKEN_MAX + 1];
static int64_t me;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* Appends every page of the list to *items; returns the first failure. */
static int workouts(int64_t first, int64_t last, const char *tag, liftlog_workout **items, int64_t *n) {
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_workout *grown = realloc(*items, (size_t)(*n + PAGE) * sizeof **items);
        if (!grown) exit(1);
        *items = grown;
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st = tag ? liftlog_@@ll_workouts_tagged(c, «token, me, tag, cursor, PAGE», *items + *n, &got, next)
                     : liftlog_@@ll_workouts_list(c, «token, me, first, last, cursor, PAGE», *items + *n, &got, next);
        if (st != LIFTLOG_OK) return st;
        *n += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    return LIFTLOG_OK;
}

static int shift_order;

static int by_order(const void *x, const void *y) {
    const liftlog_workout *a = x, *b = y;
    int cmp = a->day != b->day ? (a->day < b->day ? -1 : 1) : a->id != b->id ? (a->id < b->id ? -1 : 1) : 0;
    return cmp * shift_order;
}

static void shift(int64_t first, int64_t last, int64_t n) {
    liftlog_workout *todo = NULL, *at = NULL;
    int64_t nt = 0, na = 0;
    int st = workouts(first, last, NULL, &todo, &nt);
    if (st == LIFTLOG_INVALID) {
        printf("shift %" PRId64 " %" PRId64 " %" PRId64 ": bad range\n", first, last, n);
        free(todo);
        return;
    }
    check(st);
    /* Where each workout that could clash is now: those being moved and
       those already on a day they could move to. */
    int64_t lo = first + n < 0 ? 0 : first + n, hi = last + n > MAX_DAY ? MAX_DAY : last + n;
    if (lo <= hi) check(workouts(lo, hi, NULL, &at, &na));
    liftlog_workout *grown = realloc(at, (size_t)(na + nt + 1) * sizeof *at);
    if (!grown) exit(1);
    at = grown;
    for (int64_t i = 0; i < nt; i++) {
        bool seen = false;
        for (int64_t j = 0; j < na && !seen; j++) seen = at[j].id == todo[i].id;
        if (!seen) at[na++] = todo[i];
    }
    shift_order = n > 0 ? -1 : 1;
    if (nt > 1) qsort(todo, (size_t)nt, sizeof *todo, by_order);
    int64_t moved = 0;
    for (int64_t i = 0; i < nt; i++) {
        const liftlog_workout *w = &todo[i];
        int64_t to = w->day + n;
        if (to < 0 || to > MAX_DAY) {
            printf("kept %" PRId64 ": bad day\n", w->id);
            continue;
        }
        int64_t clash = 0;
        for (int64_t j = 0; j < na; j++)
            if (at[j].id != w->id && at[j].day == to && strcmp(at[j].title, w->title) == 0 && (!clash || at[j].id < clash))
                clash = at[j].id;
        if (clash) {
            printf("kept %" PRId64 ": clash with %" PRId64 "\n", w->id, clash);
            continue;
        }
        check(liftlog_@@ll_workout_move(c, «token, w->id, to»));
        for (int64_t j = 0; j < na; j++)
            if (at[j].id == w->id) at[j].day = to;
        moved++;
        printf("moved %" PRId64 " %" PRId64 " to %" PRId64 "\n", w->id, w->day, to);
    }
    printf("shift %" PRId64 " %" PRId64 " %" PRId64 ": %" PRId64 " moved, %" PRId64 " kept\n", first, last, n, moved, nt - moved);
    free(todo);
    free(at);
}

static int by_text(const void *x, const void *y) { return strcmp((const char *)x, (const char *)y); }

static bool has(char list[][FIELD], int n, const char *tag) {
    for (int i = 0; i < n; i++)
        if (strcmp(list[i], tag) == 0) return true;
    return false;
}

static void set_tags(const char *key, char tags[][FIELD], int ntags) {
    liftlog_workout w;
    int st = liftlog_@@ll_workout_find(c, «token, me, key», &w);
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        printf("%s: no such workout\n", key);
        return;
    }
    check(st);
    char want[MAX_ARGS][FIELD];
    int nwant = 0;
    for (int i = 0; i < ntags; i++)
        if (!has(want, nwant, tags[i])) snprintf(want[nwant++], FIELD, "%s", tags[i]);
    if (nwant > LIFTLOG_TAGS_MAX) {
        printf("%s: too many tags\n", key);
        return;
    }
    qsort(want, (size_t)nwant, FIELD, by_text);
    liftlog_slug current[LIFTLOG_TAGS_MAX];
    int64_t ncur = 0;
    check(liftlog_@@ll_workout_tags(c, «token, w.id», current, &ncur));
    char have[LIFTLOG_TAGS_MAX][FIELD];
    for (int64_t i = 0; i < ncur; i++) snprintf(have[i], FIELD, "%s", current[i]);
    printf("%s:", key);
    bool changed = false;
    /* Removing first keeps the workout under its limit of 8 tags. */
    for (int64_t i = 0; i < ncur; i++) {
        if (has(want, nwant, have[i])) continue;
        check(liftlog_@@ll_workout_untag(c, «token, w.id, have[i]»));
        printf(" -%s", have[i]);
        changed = true;
    }
    for (int i = 0; i < nwant; i++) {
        if (has(have, (int)ncur, want[i])) continue;
        check(liftlog_@@ll_workout_tag(c, «token, w.id, want[i]»));
        printf(" +%s", want[i]);
        changed = true;
    }
    printf("%s\n", changed ? "" : " unchanged");
}

static void retag(const char *old, const char *tag) {
    /* Read them all first: untagging shrinks the list under its cursors. */
    liftlog_workout *tagged = NULL;
    int64_t n = 0;
    check(workouts(0, 0, old, &tagged, &n));
    for (int64_t i = 0; i < n; i++) {
        check(liftlog_@@ll_workout_untag(c, «token, tagged[i].id, old»));
        int st = liftlog_@@ll_workout_tag(c, «token, tagged[i].id, tag»);
        if (st != LIFTLOG_CONFLICT) check(st);
    }
    printf("retag %s %s: %" PRId64 " workouts\n", old, tag, n);
    free(tagged);
}

int main(void) {
    static char line[8192];
    static char args[MAX_ARGS][FIELD];
    char handle[FIELD] = "", password[FIELD] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    check(liftlog_@@ll_whoami(c, «token», &me));
    while (fgets(line, sizeof line, stdin)) {
        char cmd[FIELD] = "";
        int nargs = 0, used = 0, step = 0;
        if (sscanf(line, "%63s%n", cmd, &used) != 1) continue;
        for (const char *p = line + used; nargs < MAX_ARGS && sscanf(p, "%63s%n", args[nargs], &step) == 1; p += step) nargs++;
        if (strcmp(cmd, "shift") == 0 && nargs == 3)
            shift(strtoll(args[0], NULL, 10), strtoll(args[1], NULL, 10), strtoll(args[2], NULL, 10));
        else if (strcmp(cmd, "tags") == 0 && nargs >= 1)
            set_tags(args[0], args + 1, nargs - 1);
        else if (strcmp(cmd, "retag") == 0 && nargs == 2)
            retag(args[0], args[1]);
    }
    liftlog_disconnect(c);
    return 0;
}
