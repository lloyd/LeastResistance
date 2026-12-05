#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "liftlog.h"

#define PAGE 50
#define FIELD 64

typedef struct {
    liftlog_comment *items;
    int64_t n;
} chat;

typedef struct {
    int64_t id;
    char handle[LIFTLOG_SLUG_MAX + 1];
} known;

static liftlog_client *c;
static char handle[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static int64_t me;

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

static chat comments(int64_t workout) {
    chat t = {NULL, 0};
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        t.items = grow(t.items, (size_t)(t.n + PAGE), sizeof *t.items);
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_comments_list(c, «token, "workout", workout, cursor, PAGE», t.items + t.n, &got, next))) {
        }
        check(st);
        t.n += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    return t;
}

/* Posts a reply exactly once and returns its id. */
static int64_t reply(int64_t workout, const char *text) {
    for (;;) {
        int64_t id = 0;
        int st;
        while (again(st = liftlog_@@ll_comment_post(c, «token, "workout", workout, text», &id))) {
        }
        if (st != LIFTLOG_RETRYABLE) {
            check(st);
            return id;
        }
        /* A lost answer still left the reply behind. */
        chat t = comments(workout);
        for (int64_t i = 0; i < t.n && !id; i++)
            if (t.items[i].author == me && strcmp(t.items[i].text, text) == 0) id = t.items[i].id;
        free(t.items);
        if (id) return id;
    }
}

static const char *handle_of(const known *all, int64_t n, int64_t athlete) {
    for (int64_t i = 0; i < n; i++)
        if (all[i].id == athlete) return all[i].handle;
    return "";
}

static void thank(int64_t first, int64_t last) {
    liftlog_workout *workouts = NULL;
    int64_t nw = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        workouts = grow(workouts, (size_t)(nw + PAGE), sizeof *workouts);
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_workouts_list(c, «token, me, first, last, cursor, PAGE», workouts + nw, &got, next))) {
        }
        if (st == LIFTLOG_INVALID) {
            printf("thank %" PRId64 " %" PRId64 ": bad range\n", first, last);
            free(workouts);
            return;
        }
        check(st);
        nw += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);

    chat *threads = grow(NULL, (size_t)nw, sizeof *threads);
    known *authors = NULL;
    int64_t na = 0;
    for (int64_t i = 0; i < nw; i++) {
        threads[i] = comments(workouts[i].id);
        for (int64_t j = 0; j < threads[i].n; j++) {
            int64_t a = threads[i].items[j].author;
            bool seen = a == me;
            for (int64_t k = 0; k < na && !seen; k++) seen = authors[k].id == a;
            if (seen) continue;
            authors = grow(authors, (size_t)(na + 1), sizeof *authors);
            authors[na++] = (known){a, ""};
        }
    }
    for (int64_t i = 0; i < na; i += PAGE) {
        int64_t want[PAGE], k = 0, got = 0;
        liftlog_athlete found[PAGE];
        for (int64_t j = i; j < na && k < PAGE; j++) want[k++] = authors[j].id;
        int st;
        while (again(st = liftlog_@@ll_athletes_get_many(c, «token, want, k», found, &got))) {
        }
        check(st);
        for (int64_t g = 0; g < got; g++)
            for (int64_t j = i; j < i + k; j++)
                if (authors[j].id == found[g].id) snprintf(authors[j].handle, sizeof authors[j].handle, "%s", found[g].handle);
    }

    int64_t replied = 0, removed = 0;
    for (int64_t i = 0; i < nw; i++) {
        const chat *t = &threads[i];
        /* texts[j] is the reply comment j needs, or empty for one of yours. */
        char(*texts)[LIFTLOG_TEXT_MAX + 1] = grow(NULL, (size_t)t->n, sizeof *texts);
        bool *answered = grow(NULL, (size_t)t->n, sizeof *answered);
        for (int64_t j = 0; j < t->n; j++) {
            answered[j] = false;
            texts[j][0] = '\0';
            if (t->items[j].author != me)
                snprintf(texts[j], sizeof texts[j], "thanks @%s re #%" PRId64, handle_of(authors, na, t->items[j].author), t->items[j].id);
        }
        for (int64_t j = 0; j < t->n; j++) {
            const liftlog_comment *k = &t->items[j];
            if (k->author != me || strncmp(k->text, "thanks @", 8) != 0) continue;
            int64_t target = -1;
            for (int64_t x = 0; x < t->n && target < 0; x++)
                if (texts[x][0] && strcmp(texts[x], k->text) == 0) target = x;
            if (target >= 0 && !answered[target]) {
                answered[target] = true;
                continue;
            }
            int st;
            while (again(st = liftlog_@@ll_comment_delete(c, «token, k->id»))) {
            }
            check(st);
            removed++;
            printf("removed %" PRId64 "\n", k->id);
        }
        for (int64_t j = 0; j < t->n; j++) {
            if (!texts[j][0] || answered[j]) continue;
            int64_t id = reply(workouts[i].id, texts[j]);
            replied++;
            printf("reply %" PRId64 " to %" PRId64 "\n", id, t->items[j].id);
        }
        free(texts);
        free(answered);
    }
    printf("thank %" PRId64 " %" PRId64 ": %" PRId64 " replied, %" PRId64 " removed\n", first, last, replied, removed);
    for (int64_t i = 0; i < nw; i++) free(threads[i].items);
    free(threads);
    free(workouts);
    free(authors);
}

int main(void) {
    static char line[4096];
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %63s %63s", handle, password) != 2) return 1;
    c = liftlog_connect();
    int st = liftlog_@@ll_login(c, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        puts("login denied");
        liftlog_disconnect(c);
        return 0;
    }
    check(st);
    while (again(st = liftlog_@@ll_whoami(c, «token», &me))) {
    }
    check(st);
    while (fgets(line, sizeof line, stdin)) {
        long long first = 0, last = 0;
        if (sscanf(line, "thank %lld %lld", &first, &last) == 2) thank(first, last);
    }
    liftlog_disconnect(c);
    return 0;
}
