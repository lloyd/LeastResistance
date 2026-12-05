#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

#define MAX_LINES 4096

typedef struct {
    int64_t sub, floor;
    int64_t handled, rejected, total, top;
    bool any;
} tally_t;

static bool handle(const pulse_event *ev, void *ctx) {
    tally_t *t = ctx;
    if (ev->value < t->floor) {
        t->rejected++;
        return false;
    }
    t->handled++;
    t->total += ev->value;
    t->top = ev->id;
    t->any = true;
    return true;
}

static void fail(void) {
    fputs("unexpected failure\n", stderr);
    exit(1);
}

int main(void) {
    /* Handlers keep pointers into this array for the whole run, so it never moves. */
    static tally_t tallies[MAX_LINES];
    size_t ntallies = 0;
    pulse_client *c = pulse_connect();
    static char line[4096];
    long long until = 0;
    bool have_until = false;
    while (!have_until && fgets(line, sizeof line, stdin)) {
        long long sub = 0, floor = 0;
        if (sscanf(line, "until %lld", &until) == 1) {
            have_until = true;
        } else if (sscanf(line, "%lld %lld", &sub, &floor) == 2) {
            if (ntallies == MAX_LINES) fail();
            tally_t *t = &tallies[ntallies];
            memset(t, 0, sizeof *t);
            t->sub = sub;
            t->floor = floor;
            int64_t got = 0;
            int st = pulse_@@pu_attach(c, «t->sub, handle, t», &got);
            if (st == PULSE_OK) {
                ntallies++;
                printf("%" PRId64 " attached %" PRId64 "\n", t->sub, got);
            } else if (st == PULSE_NOT_FOUND) {
                printf("%" PRId64 " missing\n", t->sub);
            } else if (st == PULSE_CONFLICT) {
                printf("%" PRId64 " busy\n", t->sub);
            } else {
                fail();
            }
        }
    }
    if (!have_until) fail();
    int64_t emitted = 0;
    int st = pulse_@@pu_advance_to(c, «until», &emitted);
    if (st == PULSE_OK) printf("clock %lld emitted %" PRId64 "\n", until, emitted);
    else if (st == PULSE_INVALID) printf("cannot advance to %lld\n", until);
    else fail();
    for (size_t k = 0; k < ntallies; k++) {
        tally_t *t = &tallies[k];
        int64_t acked = 0;
        if (t->any && pulse_@@pu_ack(c, «t->sub, t->top», &acked) != PULSE_OK) fail();
        printf("%" PRId64 " handled %" PRId64 " rejected %" PRId64 " sum %" PRId64 " acked %" PRId64 "\n", t->sub,
               t->handled, t->rejected, t->total, acked);
        if (pulse_@@pu_detach(c, «t->sub») != PULSE_OK) fail();
    }
    pulse_disconnect(c);
    return 0;
}
