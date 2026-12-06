#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"
#include "ledger.h"
#include "liftlog.h"

#define PAGE 50
#define BATCH 50
#define BOOKINGS 20
#define TRIES 3
#define INCOME "income:camp"
#define FIELD 64
#define RESULT 4096

static const char *const LG_KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};
static const char *const CR_KINDS[] = {"ok", "invalid", "not_found", "conflict", "blocked", "outside", "refused"};
static const char *const LL_KINDS[] = {"ok",      "invalid",      "not_found", "conflict", "denied",
                                       "unauthorized", "expired", "rate_limited", "retryable", "failed"};

/* One of an athlete's sessions: a booking's id and start. */
typedef struct {
    int64_t id, start;
} slot;

typedef struct {
    char resource[FIELD];
    int64_t sessions, fee;
    bool read;
    int failure;
    cronicle_booking *held;
    int64_t n_held;
} track;

static liftlog_client *site;
static cronicle_client *cal;
static ledger_client *books;
static char coach[FIELD], password[FIELD], token[LIFTLOG_TOKEN_MAX + 1];
static char club_name[FIELD], camp[FIELD], currency[FIELD], start_text[FIELD], lift[FIELD];
static int64_t date, days, length, threshold, exercise, first;
static track tracks[2];
static int64_t billed, booked, total;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void *grow(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) exit(1);
    return q;
}

static void relogin(void) { check(liftlog_@@ll_login(site, «coach, password», token)); }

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

/* Logs in and resolves the club, the lift and the first day, and reads the
   attendees. Returns false after printing the line for a step that failed. */
static bool setup(liftlog_athlete **attendees, int64_t *n_attendees) {
    int st = liftlog_@@ll_login(site, «coach, password», token);
    if (st != LIFTLOG_OK) {
        printf("coach: %s\n", LL_KINDS[st]);
        return false;
    }
    int64_t me = 0;
    while (again(st = liftlog_@@ll_whoami(site, «token», &me))) {
    }
    check(st);
    liftlog_club club;
    while (again(st = liftlog_@@ll_club_find(site, «token, club_name», &club))) {
    }
    if (st != LIFTLOG_OK) {
        printf("club: %s\n", LL_KINDS[st]);
        return false;
    }
    liftlog_exercise ex;
    while (again(st = liftlog_@@ll_exercise_find(site, «token, lift», &ex))) {
    }
    if (st != LIFTLOG_OK) {
        printf("lift: %s\n", LL_KINDS[st]);
        return false;
    }
    exercise = ex.id;
    cronicle_date day;
    st = cronicle_@@cr_parse_date(cal, «start_text», &day);
    if (st == CRONICLE_OK) st = cronicle_@@cr_day_number(cal, «day», &first);
    if (st != CRONICLE_OK) {
        printf("start: %s\n", CR_KINDS[st]);
        return false;
    }
    int64_t *ids = NULL, n_ids = 0;
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    do {
        liftlog_member page[PAGE];
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        while (again(st = liftlog_@@ll_club_members(site, «token, club.id, cursor, PAGE», page, &got, next))) {
        }
        check(st);
        ids = grow(ids, (size_t)(n_ids + got + 1) * sizeof *ids);
        for (int64_t i = 0; i < got; i++)
            if (page[i].athlete != me) ids[n_ids++] = page[i].athlete;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    *attendees = grow(NULL, (size_t)(n_ids + 1) * sizeof **attendees);
    *n_attendees = 0;
    for (int64_t i = 0; i < n_ids; i += BATCH) {
        int64_t n = n_ids - i < BATCH ? n_ids - i : BATCH, got = 0;
        const int64_t *chunk = ids + i;
        while (again(st = liftlog_@@ll_athletes_get_many(site, «token, chunk, n», *attendees + *n_attendees, &got))) {
        }
        check(st);
        *n_attendees += got;
    }
    free(ids);
    return true;
}

/* Reads every camp booking on the track's resource, once per run. */
static void read_held(track *t) {
    if (t->read) return;
    t->read = true;
    int64_t since = first * 1000, till = (first + days) * 1000;
    static cronicle_booking page[CRONICLE_LIST_MAX];
    for (;;) {
        int64_t got = 0;
        int st = cronicle_@@cr_bookings(cal, «t->resource, since, till, BOOKINGS», page, &got);
        if (st != CRONICLE_OK) {
            t->failure = st;
            return;
        }
        t->held = grow(t->held, (size_t)(t->n_held + got + 1) * sizeof *t->held);
        memcpy(t->held + t->n_held, page, (size_t)got * sizeof *page);
        t->n_held += got;
        if (got < BOOKINGS) return;
        since = page[got - 1].start + 1;
    }
}

/* Books the next session at or after since. Returns NULL with the session in
   *out, or the kind of the failure. */
static const char *book_one(const track *t, const char *handle, int64_t since, slot *out) {
    int64_t start = 0;
    int st = cronicle_@@cr_first_fit(cal, «t->resource, since, length», &start);
    if (st == CRONICLE_NOT_FOUND) return "full";
    if (st != CRONICLE_OK) return CR_KINDS[st];
    if (start / 1000 >= first + days) return "full";
    int64_t stop = start + length;
    for (int refused = 0;;) {
        int64_t id = 0;
        st = cronicle_@@cr_book(cal, «t->resource, start, stop, handle», &id);
        if (st == CRONICLE_OK) {
            out->id = id;
            out->start = start;
            return NULL;
        }
        if (st != CRONICLE_REFUSED || ++refused == TRIES) return CR_KINDS[st];
    }
}

/* Books sessions until the athlete holds the track's count. Returns the kind
   of the failure that stopped it, or NULL. */
static const char *book(const track *t, const char *handle, slot *mine, int64_t *n) {
    int64_t since = *n > 0 ? (mine[*n - 1].start / 1000 + 1) * 1000 : first * 1000;
    while (*n < t->sessions) {
        slot got = {0, 0};
        const char *why = book_one(t, handle, since, &got);
        if (why) return why;
        mine[(*n)++] = got;
        since = (got.start / 1000 + 1) * 1000;
    }
    return NULL;
}

static void release(const slot *mine, int64_t n) {
    for (int64_t i = 0; i < n; i++) check(cronicle_@@cr_cancel(cal, «mine[i].id»));
}

/* Posts the draft. Returns a ledger status; *seq is 0 when no post committed. */
static int post(int64_t draft, const char *key, int64_t *seq) {
    for (int n = 0; n < TRIES; n++) {
        int st = ledger_@@lg_post(books, «draft, key, date», seq);
        if (st != LEDGER_RETRYABLE) return st;
    }
    /* A retryable failure may hide a commit, and only the key can tell. */
    int st = ledger_@@lg_entry_by_key(books, «key», seq);
    if (st == LEDGER_NOT_FOUND) {
        *seq = 0;
        return LEDGER_OK;
    }
    return st;
}

/* Bills the athlete. Returns NULL with the entry's sequence number in *seq,
   or the kind of the failure. */
static const char *bill(const char *account, const char *key, int64_t amount, int64_t *seq) {
    int64_t draft = 0;
    check(ledger_@@lg_new_draft(books, «"camp"», &draft));
    *seq = 0;
    int st = ledger_@@lg_draft_add(books, «draft, account, amount»);
    if (st == LEDGER_OK) st = ledger_@@lg_draft_add(books, «draft, INCOME, -amount»);
    if (st == LEDGER_OK) st = post(draft, key, seq);
    if (st == LEDGER_OK && *seq != 0) return NULL;
    check(ledger_@@lg_draft_discard(books, «draft»));
    return st != LEDGER_OK ? LG_KINDS[st] : "retryable";
}

static void athlete(const liftlog_athlete *a, char *result) {
    char key[2 * FIELD + 8];
    snprintf(key, sizeof key, "camp:%s:%s", camp, a->handle);
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(books, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(result, RESULT, "billed %" PRId64, seq);
        return;
    }
    if (st != LEDGER_NOT_FOUND) {
        snprintf(result, RESULT, "%s", LG_KINDS[st]);
        return;
    }
    liftlog_record record;
    while (again(st = liftlog_@@ll_record_find(site, «token, a->id, exercise», &record))) {
    }
    if (st == LIFTLOG_DENIED) {
        snprintf(result, RESULT, "hidden");
        return;
    }
    if (st != LIFTLOG_NOT_FOUND) check(st);
    bool heavy = st == LIFTLOG_OK && record.grams >= threshold;
    track *t = &tracks[heavy ? 0 : 1];
    const char *level = heavy ? "heavy" : "light";
    char account[FIELD + 16];
    snprintf(account, sizeof account, "receivable:%s", a->handle);
    bool exists = false;
    st = ledger_@@lg_account_exists(books, «account», &exists);
    if (st == LEDGER_OK && !exists) st = ledger_@@lg_open_account(books, «account, "asset", currency»);
    if (st != LEDGER_OK) {
        snprintf(result, RESULT, "%s", LG_KINDS[st]);
        return;
    }
    read_held(t);
    if (t->failure) {
        snprintf(result, RESULT, "unbooked %s", CR_KINDS[t->failure]);
        return;
    }
    slot *mine = grow(NULL, (size_t)(t->n_held + t->sessions + 1) * sizeof *mine);
    int64_t n = 0;
    for (int64_t i = 0; i < t->n_held; i++) {
        if (strcmp(t->held[i].who, a->handle) == 0) {
            mine[n].id = t->held[i].id;
            mine[n].start = t->held[i].start;
            n++;
        }
    }
    int64_t before = n;
    const char *why = book(t, a->handle, mine, &n);
    if (why) {
        release(mine, n);
        snprintf(result, RESULT, "unbooked %s", why);
        free(mine);
        return;
    }
    int64_t amount = t->sessions * t->fee;
    why = bill(account, key, amount, &seq);
    if (why) {
        release(mine, n);
        snprintf(result, RESULT, "unbilled %s", why);
        free(mine);
        return;
    }
    billed++;
    booked += n - before;
    total += amount;
    int len = snprintf(result, RESULT, "%s billed %" PRId64 " sessions", level, seq);
    for (int64_t i = 0; i < n && len < RESULT; i++) len += snprintf(result + len, (size_t)(RESULT - len), " %" PRId64, mine[i].id);
    free(mine);
}

static int64_t number(const char *text) { return strtoll(text, NULL, 10); }

int main(void) {
    site = liftlog_connect();
    cal = cronicle_connect();
    books = ledger_connect();
    static char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        char word[FIELD], a[FIELD] = "", b[FIELD] = "", c[FIELD] = "";
        if (sscanf(line, "%63s %63s %63s %63s", word, a, b, c) < 1) continue;
        if (strcmp(word, "coach") == 0) {
            snprintf(coach, sizeof coach, "%s", a);
            snprintf(password, sizeof password, "%s", b);
        } else if (strcmp(word, "club") == 0) {
            snprintf(club_name, sizeof club_name, "%s", a);
        } else if (strcmp(word, "camp") == 0) {
            snprintf(camp, sizeof camp, "%s", a);
            date = number(b);
            snprintf(currency, sizeof currency, "%s", c);
        } else if (strcmp(word, "start") == 0) {
            snprintf(start_text, sizeof start_text, "%s", a);
        } else if (strcmp(word, "days") == 0) {
            days = number(a);
        } else if (strcmp(word, "length") == 0) {
            length = number(a);
        } else if (strcmp(word, "cutoff") == 0) {
            snprintf(lift, sizeof lift, "%s", a);
            threshold = number(b);
        } else if (strcmp(word, "heavy") == 0 || strcmp(word, "light") == 0) {
            track *t = &tracks[word[0] == 'h' ? 0 : 1];
            snprintf(t->resource, sizeof t->resource, "%s", a);
            t->sessions = number(b);
            t->fee = number(c);
        }
    }
    liftlog_athlete *attendees = NULL;
    int64_t n = 0;
    if (setup(&attendees, &n)) {
        static char result[RESULT];
        for (int64_t i = 0; i < n; i++) {
            athlete(&attendees[i], result);
            printf("%s: %s\n", attendees[i].handle, result);
        }
        printf("camp %s billed %" PRId64 " sessions %" PRId64 " total %" PRId64 "\n", camp, billed, booked, total);
    }
    free(attendees);
    free(tracks[0].held);
    free(tracks[1].held);
    liftlog_disconnect(site);
    cronicle_disconnect(cal);
    ledger_disconnect(books);
    return 0;
}
