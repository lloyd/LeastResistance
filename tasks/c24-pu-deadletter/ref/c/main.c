#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

#define PAGE 100
#define MAX_FLAKY 4096

typedef struct {
    int64_t value, times;
} flaky_t;

/* Attempts per event id, as an open table: ids are positive, 0 marks a free slot. */
typedef struct {
    int64_t *ids, *counts;
    size_t cap, len;
} tries_t;

typedef struct {
    flaky_t flaky[MAX_FLAKY];
    size_t nflaky;
    tries_t tries;
    int64_t handled, failed, top;
    bool any;
} state_t;

static void fail(void) {
    fputs("unexpected failure\n", stderr);
    exit(1);
}

static void tries_grow(tries_t *t);

static int64_t *tries_slot(tries_t *t, int64_t id) {
    if (2 * (t->len + 1) > t->cap) tries_grow(t);
    size_t i = (size_t)id * 2654435761u % t->cap;
    while (t->ids[i] != 0 && t->ids[i] != id) i = (i + 1) % t->cap;
    if (t->ids[i] == 0) {
        t->ids[i] = id;
        t->len++;
    }
    return &t->counts[i];
}

static void tries_grow(tries_t *t) {
    tries_t old = *t;
    t->cap = old.cap ? 2 * old.cap : 64;
    t->len = 0;
    t->ids = calloc(t->cap, sizeof *t->ids);
    t->counts = calloc(t->cap, sizeof *t->counts);
    if (!t->ids || !t->counts) fail();
    for (size_t i = 0; i < old.cap; i++) {
        if (old.ids[i] == 0) continue;
        size_t j = (size_t)old.ids[i] * 2654435761u % t->cap;
        while (t->ids[j] != 0) j = (j + 1) % t->cap;
        t->ids[j] = old.ids[i];
        t->counts[j] = old.counts[i];
        t->len++;
    }
    free(old.ids);
    free(old.counts);
}

static bool handle(const pulse_event *ev, void *ctx) {
    state_t *s = ctx;
    int64_t n = ++*tries_slot(&s->tries, ev->id);
    for (size_t i = 0; i < s->nflaky; i++) {
        if (s->flaky[i].value == ev->value && n <= s->flaky[i].times) {
            s->failed++;
            return false;
        }
    }
    s->handled++;
    if (!s->any || ev->id > s->top) s->top = ev->id;
    s->any = true;
    return true;
}

static const char *kind_name(int st) {
    switch (st) {
    case PULSE_INVALID:
        return "invalid";
    case PULSE_NOT_FOUND:
        return "not_found";
    case PULSE_CONFLICT:
        return "conflict";
    default:
        return "retryable";
    }
}

int main(void) {
    static state_t s;
    char stream[256] = "";
    long long ticks = 0, rounds = 0;
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        long long v = 0, t = 0;
        if (sscanf(line, "watch %255s", stream) == 1) continue;
        if (sscanf(line, "flaky %lld %lld", &v, &t) == 2) {
            if (s.nflaky == MAX_FLAKY) fail();
            s.flaky[s.nflaky].value = v;
            s.flaky[s.nflaky++].times = t;
        } else if (sscanf(line, "run %lld", &v) == 1) {
            ticks = v;
        } else if (sscanf(line, "rounds %lld", &v) == 1) {
            rounds = v;
        }
    }
    pulse_client *c = pulse_connect();
    int64_t sub = 0;
    int st = pulse_@@pu_subscribe(c, «stream, handle, &s», &sub);
    if (st != PULSE_OK) {
        printf("error %s\n", kind_name(st));
        pulse_disconnect(c);
        return 0;
    }
    printf("watching %s as %" PRId64 "\n", stream, sub);
    int64_t emitted = 0;
    if (pulse_@@pu_advance(c, «ticks», &emitted) != PULSE_OK) fail();
    printf("run emitted %" PRId64 " handled %" PRId64 " failed %" PRId64 "\n", emitted, s.handled, s.failed);
    int64_t left = s.failed;
    for (long long k = 1; k <= rounds && left > 0; k++) {
        int64_t moved = 0;
        if (pulse_@@pu_redrive(c, «sub», &moved) != PULSE_OK) fail();
        left -= moved;
        printf("round %lld moved %" PRId64 " left %" PRId64 "\n", k, moved, left);
    }
    if (left > 0) {
        pulse_event page[PAGE];
        int64_t after = 0;
        for (;;) {
            int64_t n = 0;
            if (pulse_@@pu_dead_letters(c, «sub, after, PAGE», page, &n) != PULSE_OK) fail();
            for (int64_t i = 0; i < n; i++)
                printf("dead %" PRId64 " %" PRId64 " %" PRId64 "\n", page[i].id, page[i].tick, page[i].value);
            if (n < PAGE) break;
            after = page[n - 1].id;
        }
        int64_t purged = 0;
        if (pulse_@@pu_purge(c, «sub», &purged) != PULSE_OK) fail();
        printf("purged %" PRId64 "\n", purged);
    }
    int64_t acked = 0;
    if (s.any && pulse_@@pu_ack(c, «sub, s.top», &acked) != PULSE_OK) fail();
    printf("acked %" PRId64 "\n", acked);
    if (pulse_@@pu_unsubscribe(c, «sub») != PULSE_OK) fail();
    printf("closed %" PRId64 "\n", sub);
    free(s.tries.ids);
    free(s.tries.counts);
    pulse_disconnect(c);
    return 0;
}
