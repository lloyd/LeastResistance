#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define MAX_WORKOUTS 512
#define MAX_SETS 64
#define FIELD 64
#define PAGE 50
#define ATTEMPTS 3

/* An attempt that failed for good: the upload must be aborted. */
#define BROKEN (-1)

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
static exercise_t exercises[MAX_WORKOUTS * 4];
static int nexercises;

static void check(int st) {
    if (st != LIFTLOG_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void relogin(void) { check(liftlog_@@ll_login(c, «handle, password», token)); }

/* Rides out a failure that only means "try again": the rate limit or an
   expired token. Returns whether the caller should repeat its call. */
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
    return false;
}

static void abort_upload(int64_t upload) {
    int st;
    while (again(st = liftlog_@@ll_upload_abort(c, «token, upload»))) {
    }
    check(st);
}

static liftlog_upload get_upload(int64_t upload) {
    liftlog_upload u;
    int st;
    while (again(st = liftlog_@@ll_upload_get(c, «token, upload», &u))) {
    }
    check(st);
    return u;
}

/* Reads every upload of yours before acting on any, since an abort shifts
   the pages after it. With abort_stale, aborts each one not committed;
   returns the open upload holding key, or 0. */
static int64_t find_or_abort(const char *key, bool abort_stale) {
    liftlog_upload *all = NULL;
    int64_t n = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_upload *grown = realloc(all, (size_t)(n + PAGE) * sizeof *all);
        if (!grown) exit(1);
        all = grown;
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_uploads_list(c, «token, cursor, PAGE», all + n, &got, next))) {
        }
        check(st);
        n += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    int64_t found = 0;
    for (int64_t i = 0; i < n; i++) {
        if (abort_stale && strcmp(all[i].state, "committed") != 0) {
            abort_upload(all[i].id);
            printf("aborted %" PRId64 "\n", all[i].id);
        } else if (key && strcmp(all[i].key, key) == 0 && strcmp(all[i].state, "open") == 0) {
            found = all[i].id;
        }
    }
    free(all);
    return found;
}

/* Begins the upload, or returns a failure status. */
static int begin(const workout_t *w, int64_t *upload) {
    bool lost = false;
    for (;;) {
        int st;
        while (again(st = liftlog_@@ll_upload_begin(c, «token, (int64_t)w->day, w->title, w->key», upload))) {
        }
        if (st == LIFTLOG_RETRYABLE) {
            lost = true;
        } else if (st == LIFTLOG_CONFLICT && lost) {
            /* Only an earlier attempt whose answer was lost holds the key now. */
            *upload = find_or_abort(w->key, false);
            return *upload ? LIFTLOG_OK : st;
        } else {
            return st;
        }
    }
}

static int add(int64_t upload, int64_t have, int64_t exercise, const set_t *s) {
    for (;;) {
        int64_t lines = 0;
        int st;
        while (again(st = liftlog_@@ll_upload_add(c, «token, upload, exercise, (int64_t)s->grams, (int64_t)s->reps», &lines))) {
        }
        if (st == LIFTLOG_FAILED) return BROKEN;
        if (st != LIFTLOG_RETRYABLE) return st;
        if (get_upload(upload).lines == have + 1) return LIFTLOG_OK;
    }
}

static int commit(int64_t upload, int64_t *workout) {
    bool retried = false;
    for (;;) {
        int st;
        while (again(st = liftlog_@@ll_upload_commit(c, «token, upload», workout))) {
        }
        if (st == LIFTLOG_FAILED) return BROKEN;
        if (st == LIFTLOG_RETRYABLE) {
            retried = true;
        } else if (st == LIFTLOG_CONFLICT && retried) {
            *workout = get_upload(upload).workout;
            return LIFTLOG_OK;
        } else {
            return st;
        }
    }
}

/* One upload of the workout, aborted if it goes wrong. */
static int attempt(const workout_t *w, const int64_t *ids, int64_t *workout) {
    int64_t upload = 0;
    int st = begin(w, &upload);
    if (st != LIFTLOG_OK) return st;
    for (int i = 0; i < w->nsets && st == LIFTLOG_OK; i++) st = add(upload, i, ids[i], &w->sets[i]);
    if (st == LIFTLOG_OK) st = commit(upload, workout);
    if (st == BROKEN || st == LIFTLOG_INVALID) abort_upload(upload);
    return st;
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
    for (int i = 0; i < ATTEMPTS; i++) {
        int64_t workout = 0;
        st = attempt(w, ids, &workout);
        if (st == LIFTLOG_OK) {
            printf("%s: imported as %" PRId64 "\n", w->key, workout);
            return true;
        }
        if (st == LIFTLOG_INVALID) {
            printf("%s: invalid\n", w->key);
            return false;
        }
        if (st != BROKEN) check(st);
    }
    printf("%s: failed\n", w->key);
    return false;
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
    find_or_abort(NULL, true);
    int imported = 0;
    for (int i = 0; i < n; i++)
        if (import(me, &workouts[i])) imported++;
    printf("imported %d\n", imported);
    liftlog_disconnect(c);
    return 0;
}
