#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define MAX_WORKOUTS 512
#define MAX_SETS 64
#define FIELD 64

typedef struct {
    char name[FIELD];
    long long grams, reps;
} set_t;

typedef struct {
    char key[FIELD], title[FIELD];
    long long day;
    set_t sets[MAX_SETS];
    int nsets;
} workout_t;

typedef struct {
    char name[FIELD];
    int64_t id;
} exercise_t;

static liftlog_client *c;
static char handle[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static exercise_t exercises[MAX_WORKOUTS];
static int nexercises;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void relogin(void) { check(liftlog_@@ll_login(c, «handle, password», token)); }

/* Rides out a failure that only means "try again": the rate limit, an
   expired token, or retryable trouble, which on this site never takes
   effect. Returns whether the caller should repeat its call. */
static bool again(int st) {
    if (st == LIFTLOG_EXPIRED) {
        relogin();
        return true;
    }
    if (st == LIFTLOG_RATE_LIMITED) {
        int64_t ticks = 0;
        while ((st = liftlog_@@ll_retry_after(c, «token», &ticks)) == LIFTLOG_EXPIRED) relogin();
        check(st);
        if (ticks > 0) {
            while ((st = liftlog_@@ll_wait(c, «token, ticks»)) == LIFTLOG_EXPIRED) relogin();
            check(st);
        }
        return true;
    }
    return st == LIFTLOG_RETRYABLE;
}

/* The exercise's id, or 0 if no exercise has the name. */
static int64_t exercise_id(const char *name) {
    for (int i = 0; i < nexercises; i++)
        if (strcmp(exercises[i].name, name) == 0) return exercises[i].id;
    liftlog_exercise e;
    int st;
    while (again(st = liftlog_@@ll_exercise_find(c, «token, name», &e))) {
    }
    if (st != LIFTLOG_NOT_FOUND && st != LIFTLOG_INVALID) check(st);
    exercise_t *x = &exercises[nexercises++];
    snprintf(x->name, sizeof x->name, "%s", name);
    x->id = st == LIFTLOG_OK ? e.id : 0;
    return x->id;
}

/* Imports one workout, prints its line and returns whether it was imported. */
static bool import(int64_t me, const workout_t *w) {
    liftlog_workout found;
    int st;
    while (again(st = liftlog_@@ll_workout_find(c, «token, me, w->key», &found))) {
    }
    if (st == LIFTLOG_OK) {
        printf("%s: exists as %" PRId64 "\n", w->key, found.id);
        return false;
    }
    if (st == LIFTLOG_INVALID) {
        printf("%s: invalid\n", w->key);
        return false;
    }
    if (st != LIFTLOG_NOT_FOUND) check(st);
    if (w->nsets == 0) {
        printf("%s: empty\n", w->key);
        return false;
    }
    int64_t ids[MAX_SETS];
    for (int i = 0; i < w->nsets; i++) {
        ids[i] = exercise_id(w->sets[i].name);
        if (ids[i] == 0) {
            printf("%s: unknown exercise %s\n", w->key, w->sets[i].name);
            return false;
        }
    }
    int64_t upload = 0;
    while (again(st = liftlog_@@ll_upload_begin(c, «token, (int64_t)w->day, w->title, w->key», &upload))) {
    }
    if (st == LIFTLOG_INVALID) {
        printf("%s: invalid\n", w->key);
        return false;
    }
    check(st);
    for (int i = 0; i < w->nsets; i++) {
        int64_t lines = 0;
        const set_t *s = &w->sets[i];
        while (again(st = liftlog_@@ll_upload_add(c, «token, upload, ids[i], (int64_t)s->grams, (int64_t)s->reps», &lines))) {
        }
        if (st == LIFTLOG_INVALID) {
            while (again(st = liftlog_@@ll_upload_abort(c, «token, upload»))) {
            }
            check(st);
            printf("%s: invalid\n", w->key);
            return false;
        }
        check(st);
    }
    int64_t id = 0;
    while (again(st = liftlog_@@ll_upload_commit(c, «token, upload», &id))) {
    }
    check(st);
    printf("%s: imported as %" PRId64 "\n", w->key, id);
    return true;
}

int main(void) {
    static char line[4096];
    static workout_t workouts[MAX_WORKOUTS];
    int n = 0;
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    while (fgets(line, sizeof line, stdin)) {
        workout_t *w = &workouts[n];
        if (n < MAX_WORKOUTS && sscanf(line, "workout %63s %lld %63s", w->key, &w->day, w->title) == 3) {
            w->nsets = 0;
            n++;
        } else if (n > 0 && workouts[n - 1].nsets < MAX_SETS) {
            set_t *s = &workouts[n - 1].sets[workouts[n - 1].nsets];
            if (sscanf(line, "set %63s %lld %lld", s->name, &s->grams, &s->reps) == 3) workouts[n - 1].nsets++;
        }
    }
    c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    int64_t me = 0;
    while (again(st = liftlog_@@ll_whoami(c, «token», &me))) {
    }
    check(st);
    int imported = 0;
    for (int i = 0; i < n; i++)
        if (import(me, &workouts[i])) imported++;
    printf("imported %d\n", imported);
    liftlog_disconnect(c);
    return 0;
}
