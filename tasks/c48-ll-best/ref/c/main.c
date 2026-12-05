#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define SET_BATCH 20

typedef struct {
    int64_t exercise, grams, reps, n;
    char name[LIFTLOG_SLUG_MAX + 1];
} top;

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

static int by_name(const void *x, const void *y) { return strcmp(((const top *)x)->name, ((const top *)y)->name); }

static void best(liftlog_client *c, const char *token, const char *handle, int64_t first, int64_t last) {
    liftlog_athlete athlete;
    int st = liftlog_@@ll_athlete_find(c, «token, handle», &athlete);
    printf("%s %" PRId64 "-%" PRId64 ":", handle, first, last);
    if (st == LIFTLOG_NOT_FOUND || st == LIFTLOG_INVALID) {
        puts(" unknown");
        return;
    }
    check(st);
    liftlog_workout *workouts = NULL;
    int64_t nw = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        workouts = grow(workouts, (size_t)(nw + PAGE), sizeof *workouts);
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        st = liftlog_@@ll_workouts_list(c, «token, athlete.id, first, last, cursor, PAGE», workouts + nw, &got, next);
        if (st == LIFTLOG_INVALID || st == LIFTLOG_DENIED) {
            puts(st == LIFTLOG_INVALID ? " bad range" : " private");
            free(workouts);
            return;
        }
        check(st);
        nw += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);

    liftlog_set *sets = NULL;
    int64_t ns = 0;
    int64_t ids[SET_BATCH], nids = 0;
    for (int64_t i = 0; i <= nw; i++) {
        if (i < nw && workouts[i].sets > 0) ids[nids++] = workouts[i].id;
        if (nids == SET_BATCH || (i == nw && nids > 0)) {
            sets = grow(sets, (size_t)ns + (size_t)SET_BATCH * LIFTLOG_SETS_MAX, sizeof *sets);
            int64_t got = 0;
            check(liftlog_@@ll_sets_for_workouts(c, «token, ids, nids», sets + ns, &got));
            ns += got;
            nids = 0;
        }
    }

    top *tops = NULL;
    int64_t nt = 0, volume = 0;
    for (int64_t i = 0; i < ns; i++) {
        const liftlog_set *s = &sets[i];
        top *t = NULL;
        for (int64_t j = 0; j < nt && !t; j++)
            if (tops[j].exercise == s->exercise) t = &tops[j];
        if (!t) {
            tops = grow(tops, (size_t)(nt + 1), sizeof *tops);
            t = &tops[nt++];
            *t = (top){s->exercise, -1, 0, 0, ""};
        }
        if (s->grams > t->grams || (s->grams == t->grams && s->reps > t->reps)) {
            t->grams = s->grams;
            t->reps = s->reps;
        }
        t->n++;
        volume += s->grams * s->reps;
    }
    for (int64_t i = 0; i < nt; i += PAGE) {
        int64_t want[PAGE], n = 0, got = 0;
        liftlog_exercise found[PAGE];
        for (int64_t j = i; j < nt && n < PAGE; j++) want[n++] = tops[j].exercise;
        check(liftlog_@@ll_exercises_get_many(c, «token, want, n», found, &got));
        for (int64_t j = i; j < i + n; j++)
            for (int64_t k = 0; k < got; k++)
                if (found[k].id == tops[j].exercise) snprintf(tops[j].name, sizeof tops[j].name, "%s", found[k].name);
    }
    if (nt > 1) qsort(tops, (size_t)nt, sizeof *tops, by_name);
    printf(" %" PRId64 " workouts, %" PRId64 " sets, ", nw, ns);
    print_kg(volume);
    puts(" kg");
    for (int64_t i = 0; i < nt; i++) {
        printf("- %s ", tops[i].name);
        print_kg(tops[i].grams);
        printf(" x %" PRId64 ", %" PRId64 " sets\n", tops[i].reps, tops[i].n);
    }
    free(workouts);
    free(sets);
    free(tops);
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
        char who[64] = "";
        long long first = 0, last = 0;
        if (sscanf(line, "best %63s %lld %lld", who, &first, &last) == 3) best(c, token, who, first, last);
    }
    liftlog_disconnect(c);
    return 0;
}
