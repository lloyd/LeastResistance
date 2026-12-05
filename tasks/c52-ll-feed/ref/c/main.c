#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define SET_BATCH 20

typedef struct {
    int64_t athlete, workouts, sets, volume;
    liftlog_set top;
    bool has_top;
    char handle[LIFTLOG_SLUG_MAX + 1];
} stats;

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

static void print_kg(int64_t grams) { printf("%" PRId64 ".%03" PRId64, grams / 1000, grams % 1000); }

static int by_volume(const void *x, const void *y) {
    const stats *a = x, *b = y;
    if (a->volume != b->volume) return a->volume > b->volume ? -1 : 1;
    return strcmp(a->handle, b->handle);
}

static bool better(const liftlog_set *s, const liftlog_set *t) {
    if (s->grams != t->grams) return s->grams > t->grams;
    if (s->reps != t->reps) return s->reps > t->reps;
    return s->id < t->id;
}

static stats *find(stats *all, int64_t n, int64_t athlete) {
    for (int64_t i = 0; i < n; i++)
        if (all[i].athlete == athlete) return &all[i];
    return NULL;
}

static void digest(liftlog_client *c, const char *token, int64_t day) {
    liftlog_workout *workouts = NULL;
    int64_t nw = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    for (;;) {
        liftlog_workout page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        check(liftlog_@@ll_feed(c, «token, cursor, PAGE», page, &got, next));
        workouts = grow(workouts, (size_t)(nw + got), sizeof *workouts);
        for (int64_t i = 0; i < got; i++)
            if (page[i].day >= day) workouts[nw++] = page[i];
        /* The feed runs latest first, so nothing after this page is recent enough. */
        if (!next[0] || page[got - 1].day < day) break;
        snprintf(cursor, sizeof cursor, "%s", next);
    }

    stats *all = NULL;
    int64_t na = 0;
    for (int64_t i = 0; i < nw; i++) {
        stats *st = find(all, na, workouts[i].athlete);
        if (!st) {
            all = grow(all, (size_t)(na + 1), sizeof *all);
            st = &all[na++];
            memset(st, 0, sizeof *st);
            st->athlete = workouts[i].athlete;
        }
        st->workouts++;
    }

    int64_t *exercises = NULL, ne = 0;
    liftlog_set *sets = grow(NULL, (size_t)SET_BATCH * LIFTLOG_SETS_MAX, sizeof *sets);
    int64_t ids[SET_BATCH], nids = 0;
    for (int64_t i = 0; i <= nw; i++) {
        if (i < nw && workouts[i].sets > 0) ids[nids++] = workouts[i].id;
        if (nids < SET_BATCH && !(i == nw && nids > 0)) continue;
        int64_t got = 0;
        check(liftlog_@@ll_sets_for_workouts(c, «token, ids, nids», sets, &got));
        nids = 0;
        for (int64_t j = 0; j < got; j++) {
            const liftlog_set *s = &sets[j];
            int64_t owner = 0;
            for (int64_t k = 0; k < nw; k++)
                if (workouts[k].id == s->workout) owner = workouts[k].athlete;
            stats *st = find(all, na, owner);
            st->sets++;
            st->volume += s->grams * s->reps;
            if (!st->has_top || better(s, &st->top)) {
                st->top = *s;
                st->has_top = true;
            }
            bool seen = false;
            for (int64_t k = 0; k < ne && !seen; k++) seen = exercises[k] == s->exercise;
            if (!seen) {
                exercises = grow(exercises, (size_t)(ne + 1), sizeof *exercises);
                exercises[ne++] = s->exercise;
            }
        }
    }
    free(sets);

    for (int64_t i = 0; i < na; i += PAGE) {
        int64_t want[PAGE], n = 0, got = 0;
        liftlog_athlete found[PAGE];
        for (int64_t j = i; j < na && n < PAGE; j++) want[n++] = all[j].athlete;
        check(liftlog_@@ll_athletes_get_many(c, «token, want, n», found, &got));
        for (int64_t k = 0; k < got; k++) snprintf(find(all, na, found[k].id)->handle, LIFTLOG_SLUG_MAX + 1, "%s", found[k].handle);
    }
    liftlog_exercise *names = grow(NULL, (size_t)ne, sizeof *names);
    int64_t nn = 0;
    for (int64_t i = 0; i < ne; i += PAGE) {
        int64_t n = ne - i < PAGE ? ne - i : PAGE, got = 0;
        check(liftlog_@@ll_exercises_get_many(c, «token, exercises + i, n», names + nn, &got));
        nn += got;
    }

    if (na > 1) qsort(all, (size_t)na, sizeof *all, by_volume);
    printf("digest %" PRId64 ": %" PRId64 " workouts from %" PRId64 " athletes\n", day, nw, na);
    for (int64_t i = 0; i < na; i++) {
        const stats *st = &all[i];
        printf("%s %" PRId64 " workouts, %" PRId64 " sets, ", st->handle, st->workouts, st->sets);
        print_kg(st->volume);
        printf(" kg");
        if (st->has_top) {
            const char *name = "";
            for (int64_t k = 0; k < nn; k++)
                if (names[k].id == st->top.exercise) name = names[k].name;
            printf(", best %s ", name);
            print_kg(st->top.grams);
            printf(" x %" PRId64, st->top.reps);
        }
        printf("\n");
    }
    free(workouts);
    free(all);
    free(exercises);
    free(names);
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
    while (fgets(line, sizeof line, stdin)) {
        long long day = 0;
        if (sscanf(line, "digest %lld", &day) == 1) digest(c, token, day);
    }
    liftlog_disconnect(c);
    return 0;
}
