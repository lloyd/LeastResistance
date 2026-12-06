#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"
#include "kvtape.h"
#include "quant.h"

#define PAGE 100
#define BOOKINGS 20
#define TRIES 3
#define AHEAD 100000
#define WORD 64
#define KEY 128
#define TEXT 256
#define MAX_RESOURCES 64

static const char *const QU_KINDS[] = {"ok",      "invalid", "not_found",    "conflict", "denied", "busy",
                                       "mismatch", "inexact", "insufficient", "overflow", "full"};
static const char *const CR_KINDS[] = {"ok", "invalid", "not_found", "conflict", "blocked", "outside", "refused"};
static const char *const KV_KINDS[] = {"ok", "invalid", "not_found", "conflict"};

static quant_client *meters;
static cronicle_client *calendar;
static kvtape_client *tapes;
static char tape[WORD];
static int64_t now;
static int checked, due_count, booked, adopted, serviced, retired;

/* A resource's bookings from now on, read once per run; failed is the
   cronicle status of a read that failed. */
typedef struct {
    char name[WORD];
    cronicle_booking *list;
    int64_t n, cap;
    int failed;
} held_t;

static held_t held[MAX_RESOURCES];
static int nheld;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void push_booking(held_t *h, const cronicle_booking *b) {
    if (h->n == h->cap) {
        h->cap = 2 * h->cap + BOOKINGS;
        cronicle_booking *grown = realloc(h->list, (size_t)h->cap * sizeof *grown);
        if (!grown) exit(1);
        h->list = grown;
    }
    h->list[h->n++] = *b;
}

static held_t *bookings(const char *resource) {
    for (int i = 0; i < nheld; i++)
        if (strcmp(held[i].name, resource) == 0) return &held[i];
    if (nheld == MAX_RESOURCES) exit(1);
    held_t *h = &held[nheld++];
    snprintf(h->name, sizeof h->name, "%s", resource);
    int64_t since = now, till = now + AHEAD;
    cronicle_booking page[BOOKINGS];
    for (;;) {
        int64_t got = 0;
        int st = cronicle_@@cr_bookings(calendar, «resource, since, till, BOOKINGS», page, &got);
        if (st != CRONICLE_OK) {
            h->failed = st;
            h->n = 0;
            return h;
        }
        for (int64_t i = 0; i < got; i++) push_booking(h, &page[i]);
        if (got < BOOKINGS) return h;
        since = page[got - 1].start + 1;
    }
}

/* Reads a live key into *value; returns a kvtape status, KVTAPE_NOT_FOUND
   when the key is not live. */
static int key_of(const char *prefix, const char *name, int64_t *value) {
    char key[KEY];
    snprintf(key, sizeof key, "%s:%s", prefix, name);
    return kvtape_@@get(tapes, «tape, key», value);
}

static void put_key(const char *prefix, const char *name, int64_t value) {
    char key[KEY];
    int64_t offset = 0;
    snprintf(key, sizeof key, "%s:%s", prefix, name);
    check(kvtape_@@put(tapes, «tape, key, value», &offset));
}

/* Removes a key; returns the kvtape status. */
static int remove_key(const char *prefix, const char *name) {
    char key[KEY];
    int64_t offset = 0;
    snprintf(key, sizeof key, "%s:%s", prefix, name);
    return kvtape_@@remove(tapes, «tape, key», &offset);
}

/* Adds one reading to *total; returns false when the reading is odd, or
   leaves a failing quant status in *st. */
static bool add_reading(quant_qty *total, quant_qty reading, int *st) {
    quant_qty sum = *total, finer = *total;
    *st = quant_@@qu_add(meters, «*total, reading», &sum);
    if (*st == QUANT_OVERFLOW) {
        *st = QUANT_OK;
        return false;
    }
    if (*st == QUANT_INEXACT) {
        const char *unit = reading.unit;
        *st = quant_@@qu_convert(meters, «*total, unit, "exact"», &finer);
        if (*st == QUANT_OK) *st = quant_@@qu_add(meters, «finer, reading», &sum);
        if (*st == QUANT_INEXACT || *st == QUANT_OVERFLOW) {
            *st = QUANT_OK;
            return false;
        }
    }
    if (*st != QUANT_OK) return false;
    *total = sum;
    return true;
}

/* Sums the readings from start on into *total and counts the odd ones;
   returns a quant status. */
static int usage(const char *series, int64_t start, quant_qty *total, int *odd) {
    static quant_qty page[PAGE];
    *odd = 0;
    for (;;) {
        int64_t got = 0;
        int st = quant_@@qu_readings(meters, «series, start, PAGE», page, &got);
        if (st == QUANT_NOT_FOUND) return QUANT_OK;
        if (st != QUANT_OK) return st;
        for (int64_t i = 0; i < got; i++) {
            if (!add_reading(total, page[i], &st)) {
                if (st != QUANT_OK) return st;
                ++*odd;
            }
        }
        if (got < PAGE) return QUANT_OK;
        start += got;
    }
}

/* Stores or clears a register, retrying busy; returns the last status. */
static int write_register(const char *name, const quant_qty *q) {
    int st = QUANT_OK;
    for (int i = 0; i < TRIES; i++) {
        if (q) {
            st = quant_@@qu_store(meters, «name, *q»);
        } else {
            st = quant_@@qu_clear(meters, «name»);
            if (st == QUANT_NOT_FOUND) st = QUANT_OK;
        }
        if (st != QUANT_BUSY) break;
    }
    return st;
}

static int64_t mark_serviced(const char *name, const char *series) {
    int64_t length = 0;
    int st = quant_@@qu_series_length(meters, «series», &length);
    if (st == QUANT_NOT_FOUND)
        length = 0;
    else
        check(st);
    put_key("from", name, length);
    check(remove_key("job", name));
    return length;
}

static void book(const char *name, const char *resource, int64_t length, char *status, size_t cap) {
    held_t *h = bookings(resource);
    if (h->failed) {
        snprintf(status, cap, "unbooked %s", CR_KINDS[h->failed]);
        return;
    }
    for (int64_t i = 0; i < h->n; i++) {
        if (strcmp(h->list[i].who, name) == 0) {
            put_key("job", name, h->list[i].id);
            adopted++;
            snprintf(status, cap, "adopted %" PRId64, h->list[i].id);
            return;
        }
    }
    int64_t start = 0, id = 0;
    int st = cronicle_@@cr_first_fit(calendar, «resource, now, length», &start);
    if (st == CRONICLE_NOT_FOUND) {
        snprintf(status, cap, "unbooked full");
        return;
    }
    if (st != CRONICLE_OK) {
        snprintf(status, cap, "unbooked %s", CR_KINDS[st]);
        return;
    }
    const int64_t stop = start + length;
    for (int attempt = 1;; attempt++) {
        st = cronicle_@@cr_book(calendar, «resource, start, stop, name», &id);
        if (st == CRONICLE_OK) break;
        if (st != CRONICLE_REFUSED || attempt == TRIES) {
            snprintf(status, cap, "unbooked %s", CR_KINDS[st]);
            return;
        }
    }
    cronicle_booking made = {.id = id, .start = start, .stop = stop};
    snprintf(made.resource, sizeof made.resource, "%s", resource);
    snprintf(made.who, sizeof made.who, "%s", name);
    push_booking(h, &made);
    put_key("job", name, id);
    booked++;
    snprintf(status, cap, "booked %" PRId64, id);
}

/* Handles a machine line; the text after "NAME: " goes to text. */
static void machine(const char *name, const char *series, const char *resource, int64_t amount, const char *unit,
                    int64_t length, char *text, size_t cap) {
    quant_qty interval = {.amount = 0};
    int st = quant_@@qu_make(meters, «amount, unit», &interval);
    if (st != QUANT_OK) {
        snprintf(text, cap, "%s", QU_KINDS[st]);
        return;
    }
    int64_t start = 0, job = 0;
    st = key_of("from", name, &start);
    if (st == KVTAPE_NOT_FOUND) start = 0;
    if (st == KVTAPE_OK || st == KVTAPE_NOT_FOUND) st = key_of("job", name, &job);
    bool has_job = st == KVTAPE_OK;
    if (st != KVTAPE_OK && st != KVTAPE_NOT_FOUND) {
        snprintf(text, cap, "%s", KV_KINDS[st]);
        return;
    }
    if (has_job) {
        cronicle_booking b = {.id = 0};
        st = cronicle_@@cr_booking(calendar, «job», &b);
        if (st == CRONICLE_NOT_FOUND) {
            check(remove_key("job", name));
            has_job = false;
        } else {
            check(st);
            if (b.stop <= now) {
                start = mark_serviced(name, series);
                printf("%s: serviced %" PRId64 "\n", name, job);
                serviced++;
                has_job = false;
            }
        }
    }
    quant_qty total = {.amount = 0};
    snprintf(total.unit, sizeof total.unit, "%s", interval.unit);
    int odd = 0;
    st = usage(series, start, &total, &odd);
    if (st != QUANT_OK) {
        snprintf(text, cap, "%s", QU_KINDS[st]);
        return;
    }
    int64_t order = 0;
    check(quant_@@qu_compare(meters, «total, interval», &order));
    char reg[KEY];
    snprintf(reg, sizeof reg, "use_%s", name);
    const int unsaved = write_register(reg, &total);
    char status[TEXT];
    if (has_job) {
        snprintf(status, sizeof status, "waiting %" PRId64, job);
    } else if (order < 0) {
        snprintf(status, sizeof status, "ok");
    } else {
        due_count++;
        book(name, resource, length, status, sizeof status);
    }
    checked++;
    int n = snprintf(text, cap, "%s %" PRId64 " %s of %" PRId64 " %s", status, total.amount, total.unit,
                     interval.amount, interval.unit);
    if (odd > 0 && n >= 0 && (size_t)n < cap) n += snprintf(text + n, cap - (size_t)n, " odd %d", odd);
    if (unsaved != QUANT_OK && n >= 0 && (size_t)n < cap)
        snprintf(text + n, cap - (size_t)n, " unsaved %s", QU_KINDS[unsaved]);
}

static void retire(const char *name, char *text, size_t cap) {
    int64_t job = 0;
    int st = key_of("job", name, &job);
    if (st != KVTAPE_OK && st != KVTAPE_NOT_FOUND) {
        snprintf(text, cap, "%s", KV_KINDS[st]);
        return;
    }
    int n = snprintf(text, cap, "retired");
    if (st == KVTAPE_OK) {
        int cst = cronicle_@@cr_cancel(calendar, «job»);
        if (cst == CRONICLE_OK)
            n += snprintf(text + n, cap - (size_t)n, " cancelled %" PRId64, job);
        else if (cst != CRONICLE_NOT_FOUND)
            check(cst);
        for (int i = 0; i < nheld; i++) {
            int64_t kept = 0;
            for (int64_t k = 0; k < held[i].n; k++)
                if (held[i].list[k].id != job) held[i].list[kept++] = held[i].list[k];
            held[i].n = kept;
        }
        check(remove_key("job", name));
    }
    st = remove_key("from", name);
    if (st != KVTAPE_NOT_FOUND) check(st);
    char reg[KEY];
    snprintf(reg, sizeof reg, "use_%s", name);
    const int unsaved = write_register(reg, NULL);
    if (unsaved != QUANT_OK) snprintf(text + n, cap - (size_t)n, " unsaved %s", QU_KINDS[unsaved]);
    retired++;
}

static void run(void) {
    static char line[1024];
    char word[WORD], today[WORD];
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%*s %63s", tape) != 1) return;
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%*s %63s", today) != 1) return;
    int st = kvtape_@@open(tapes, «tape»);
    if (st == KVTAPE_NOT_FOUND) st = kvtape_@@create(tapes, «tape»);
    if (st != KVTAPE_OK) {
        printf("tape: %s\n", KV_KINDS[st]);
        return;
    }
    cronicle_date date;
    int64_t day = 0;
    st = cronicle_@@cr_parse_date(calendar, «today», &date);
    if (st == CRONICLE_OK) st = cronicle_@@cr_day_number(calendar, «date», &day);
    if (st != CRONICLE_OK) {
        printf("today: %s\n", CR_KINDS[st]);
        return;
    }
    now = day * 1000;
    while (fgets(line, sizeof line, stdin)) {
        char name[WORD], series[WORD], resource[WORD], unit[WORD], text[2 * TEXT];
        long long amount = 0, length = 0;
        if (sscanf(line, "%63s", word) != 1) continue;
        if (strcmp(word, "machine") == 0 && sscanf(line, "%*s %63s %63s %63s %lld %63s %lld", name, series, resource,
                                                   &amount, unit, &length) == 6) {
            machine(name, series, resource, amount, unit, length, text, sizeof text);
        } else if (strcmp(word, "decommission") == 0 && sscanf(line, "%*s %63s", name) == 1) {
            retire(name, text, sizeof text);
        } else {
            continue;
        }
        printf("%s: %s\n", name, text);
    }
    int64_t records = 0, size = 0, dropped = 0;
    check(kvtape_@@records(tapes, «tape», &records));
    check(kvtape_@@size(tapes, «tape», &size));
    if (records > 2 * size) {
        check(kvtape_@@compact(tapes, «tape», &dropped));
        printf("compacted %" PRId64 "\n", dropped);
    }
    printf("checked %d due %d booked %d adopted %d serviced %d retired %d\n", checked, due_count, booked, adopted,
           serviced, retired);
}

int main(void) {
    meters = quant_connect();
    calendar = cronicle_connect();
    tapes = kvtape_connect();
    run();
    for (int i = 0; i < nheld; i++) free(held[i].list);
    quant_disconnect(meters);
    cronicle_disconnect(calendar);
    kvtape_disconnect(tapes);
    return 0;
}
