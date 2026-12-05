#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"
#include "liftlog.h"

#define TAG "booked"
#define POOL "pool"
#define TRIES 3
#define BATCH 20
#define PAGE 50
#define FIELD 64
#define RESULT 64

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

static liftlog_client *site;
static ledger_client *books;
static char handle[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static int64_t date, posted, found, total;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void relogin(void) { check(liftlog_@@ll_login(site, «handle, password», token)); }

/* Rides out a liftlog failure that only means "try again": the rate limit or
   an expired token. Returns whether the caller should repeat its call. */
static bool again(int st) {
    if (st == LIFTLOG_EXPIRED) {
        relogin();
        return true;
    }
    if (st == LIFTLOG_RATE_LIMITED) {
        int64_t ticks = 0;
        while ((st = liftlog_@@ll_retry_after(site, «token», &ticks)) == LIFTLOG_EXPIRED) relogin();
        check(st);
        if (ticks > 0) {
            while ((st = liftlog_@@ll_wait(site, «token, ticks»)) == LIFTLOG_EXPIRED) relogin();
            check(st);
        }
        return true;
    }
    return false;
}

typedef struct {
    liftlog_workout *items;
    int64_t n;
} workouts_t;

/* Reads every page of the athlete's workouts on the days, or of those with
   the tag when tag is not NULL. Returns the status of the failing call. */
static int read_all(int64_t me, int64_t first, int64_t last, const char *tag, workouts_t *all) {
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    all->items = NULL;
    all->n = 0;
    do {
        liftlog_workout *grown = realloc(all->items, (size_t)(all->n + PAGE) * sizeof *grown);
        if (!grown) exit(1);
        all->items = grown;
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        if (tag) {
            while (again(st = liftlog_@@ll_workouts_tagged(site, «token, me, tag, cursor, PAGE», all->items + all->n, &got, next))) {
            }
        } else {
            while (again(st = liftlog_@@ll_workouts_list(site, «token, me, first, last, cursor, PAGE», all->items + all->n, &got,
                                                         next))) {
            }
        }
        if (st != LIFTLOG_OK) return st;
        all->n += got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    return LIFTLOG_OK;
}

static void tag_booked(int64_t workout) {
    int st;
    while (again(st = liftlog_@@ll_workout_tag(site, «token, workout, TAG»))) {
    }
    check(st);
}

/* Posts the draft. Returns a ledger status; *seq is 0 when no post committed. */
static int post(int64_t draft, const char *key, int64_t *seq, int *tries) {
    for (*tries = 1; *tries <= TRIES; ++*tries) {
        int st = ledger_@@lg_post(books, «draft, key, date», seq);
        if (st != LEDGER_RETRYABLE) return st;
    }
    *tries = TRIES;
    /* A retryable failure may hide a commit, and only the key can tell. */
    int st = ledger_@@lg_entry_by_key(books, «key», seq);
    if (st == LEDGER_NOT_FOUND) {
        *seq = 0;
        return LEDGER_OK;
    }
    return st;
}

static void post_load(const char *account, const liftlog_workout *w, int64_t load, char *result) {
    char key[2 * FIELD + 8], memo[32];
    snprintf(key, sizeof key, "train:%s:%s", handle, w->key);
    snprintf(memo, sizeof memo, "w%" PRId64, w->id);
    int64_t draft = 0, seq = 0;
    int tries = 0;
    check(ledger_@@lg_new_draft(books, «memo», &draft));
    int st = ledger_@@lg_draft_add(books, «draft, account, load»);
    if (st == LEDGER_OK) st = ledger_@@lg_draft_add(books, «draft, POOL, -load»);
    if (st == LEDGER_OK) st = post(draft, key, &seq, &tries);
    if (st != LEDGER_OK || seq == 0) {
        check(ledger_@@lg_draft_discard(books, «draft»));
        snprintf(result, RESULT, "%s", st != LEDGER_OK ? KINDS[st] : "gave up");
        return;
    }
    tag_booked(w->id);
    posted++;
    total += load;
    snprintf(result, RESULT, "posted %" PRId64 " tries %d", seq, tries);
}

static void athlete(int64_t first, int64_t last) {
    int st = liftlog_@@ll_login(site, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        printf("%s: login denied\n", handle);
        return;
    }
    check(st);
    char account[FIELD + 8];
    snprintf(account, sizeof account, "load:%s", handle);
    bool exists = false;
    st = ledger_@@lg_account_exists(books, «account», &exists);
    if (st == LEDGER_OK && !exists) {
        st = ledger_@@lg_open_account(books, «account, "expense", "KGR"»);
        if (st == LEDGER_OK) printf("%s: opened %s\n", handle, account);
    }
    if (st != LEDGER_OK) {
        printf("%s: %s\n", handle, KINDS[st]);
        return;
    }
    int64_t me = 0;
    while (again(st = liftlog_@@ll_whoami(site, «token», &me))) {
    }
    check(st);
    workouts_t listed;
    st = read_all(me, first, last, NULL, &listed);
    if (st == LIFTLOG_INVALID) {
        free(listed.items);
        printf("%s: invalid\n", handle);
        return;
    }
    check(st);
    int64_t n = 0;
    for (int64_t i = 0; i < listed.n; i++)
        if (listed.items[i].key[0]) listed.items[n++] = listed.items[i];
    if (n == 0) {
        free(listed.items);
        return;
    }
    workouts_t booked;
    check(read_all(me, 0, 0, TAG, &booked));
    char (*result)[RESULT] = calloc((size_t)n, sizeof *result);
    int64_t *volume = calloc((size_t)n, sizeof *volume);
    bool *todo = calloc((size_t)n, sizeof *todo);
    int64_t *ids = calloc((size_t)n, sizeof *ids);
    if (!result || !volume || !todo || !ids) exit(1);
    int64_t nids = 0;
    for (int64_t i = 0; i < n; i++) {
        const liftlog_workout *w = &listed.items[i];
        bool is_booked = false;
        for (int64_t j = 0; j < booked.n && !is_booked; j++) is_booked = booked.items[j].id == w->id;
        if (is_booked) {
            snprintf(result[i], RESULT, "booked");
            continue;
        }
        char key[2 * FIELD + 8];
        snprintf(key, sizeof key, "train:%s:%s", handle, w->key);
        int64_t seq = 0;
        st = ledger_@@lg_entry_by_key(books, «key», &seq);
        if (st == LEDGER_INVALID) {
            snprintf(result[i], RESULT, "invalid");
        } else if (st == LEDGER_NOT_FOUND) {
            todo[i] = true;
            if (w->sets > 0) ids[nids++] = w->id;
        } else {
            check(st);
            tag_booked(w->id);
            snprintf(result[i], RESULT, "found %" PRId64, seq);
            found++;
        }
    }
    static liftlog_set sets[BATCH * LIFTLOG_SETS_MAX];
    for (int64_t i = 0; i < nids; i += BATCH) {
        int64_t size = nids - i < BATCH ? nids - i : BATCH, got = 0;
        const int64_t *chunk = ids + i;
        while (again(st = liftlog_@@ll_sets_for_workouts(site, «token, chunk, size», sets, &got))) {
        }
        check(st);
        for (int64_t k = 0; k < got; k++)
            for (int64_t j = 0; j < n; j++)
                if (listed.items[j].id == sets[k].workout) volume[j] += sets[k].grams * sets[k].reps;
    }
    for (int64_t i = 0; i < n; i++) {
        if (!todo[i]) continue;
        int64_t load = volume[i] / 1000;
        if (load > 0)
            post_load(account, &listed.items[i], load, result[i]);
        else
            snprintf(result[i], RESULT, "no load");
    }
    for (int64_t i = 0; i < n; i++) printf("%s %s: %s\n", handle, listed.items[i].key, result[i]);
    free(result);
    free(volume);
    free(todo);
    free(ids);
    free(booked.items);
    free(listed.items);
}

int main(void) {
    site = liftlog_connect();
    books = ledger_connect();
    static char line[512];
    while (fgets(line, sizeof line, stdin)) {
        char word[FIELD];
        long long a = 0, b = 0;
        if (sscanf(line, "%63s", word) != 1) continue;
        if (strcmp(word, "date") == 0) {
            if (sscanf(line, "%*s %lld", &a) == 1) date = a;
        } else if (sscanf(line, "%*s %63s %63s %lld %lld", handle, password, &a, &b) == 4) {
            athlete(a, b);
        }
    }
    printf("posted %" PRId64 " found %" PRId64 " load %" PRId64 "\n", posted, found, total);
    liftlog_disconnect(site);
    ledger_disconnect(books);
    return 0;
}
