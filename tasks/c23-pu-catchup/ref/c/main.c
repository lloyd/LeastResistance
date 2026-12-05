#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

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

int main(void) {
    char **lines = NULL;
    size_t n = 0;
    static char buf[4096];
    while (fgets(buf, sizeof buf, stdin)) {
        if (strspn(buf, " \t\r\n") == strlen(buf)) continue;
        char **grown = realloc(lines, (n + 1) * sizeof *lines);
        if (!grown) return 1;
        lines = grown;
        size_t len = strlen(buf) + 1;
        lines[n] = malloc(len);
        if (!lines[n]) return 1;
        memcpy(lines[n++], buf, len);
    }
    if (n == 0) return 1;
    pulse_client *c = pulse_connect();
    /* Handlers keep pointers into this array for the whole run, so it is sized once. */
    tally_t *tallies = calloc(n, sizeof *tallies);
    size_t *attached = calloc(n, sizeof *attached);
    if (!tallies || !attached) return 1;
    size_t nattached = 0;

    for (size_t i = 0; i + 1 < n; i++) {
        tally_t *t = &tallies[i];
        long long sub = 0, floor = 0;
        if (sscanf(lines[i], "%lld %lld", &sub, &floor) != 2) return 1;
        t->sub = sub;
        t->floor = floor;
        int64_t got = 0;
        int st = pulse_@@pu_attach(c, «t->sub, handle, t», &got);
        if (st == PULSE_OK) {
            attached[nattached++] = i;
            printf("%" PRId64 " attached %" PRId64 "\n", t->sub, got);
        } else if (st == PULSE_NOT_FOUND) {
            printf("%" PRId64 " missing\n", t->sub);
        } else if (st == PULSE_CONFLICT) {
            printf("%" PRId64 " busy\n", t->sub);
        } else {
            return 1;
        }
    }
    long long until = 0;
    if (sscanf(lines[n - 1], "until %lld", &until) != 1) return 1;
    int64_t emitted = 0;
    int st = pulse_@@pu_advance_to(c, «until», &emitted);
    if (st == PULSE_OK) printf("clock %lld emitted %" PRId64 "\n", until, emitted);
    else if (st == PULSE_INVALID) printf("cannot advance to %lld\n", until);
    else return 1;
    for (size_t k = 0; k < nattached; k++) {
        tally_t *t = &tallies[attached[k]];
        int64_t acked = 0;
        if (t->any && pulse_@@pu_ack(c, «t->sub, t->top», &acked) != PULSE_OK) return 1;
        printf("%" PRId64 " handled %" PRId64 " rejected %" PRId64 " sum %" PRId64 " acked %" PRId64 "\n", t->sub,
               t->handled, t->rejected, t->total, acked);
        if (pulse_@@pu_detach(c, «t->sub») != PULSE_OK) return 1;
    }
    for (size_t i = 0; i < n; i++) free(lines[i]);
    free(lines);
    free(tallies);
    free(attached);
    pulse_disconnect(c);
    return 0;
}
