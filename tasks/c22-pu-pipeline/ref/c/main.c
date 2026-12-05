#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

/* What one watching subscription's callback needs: its id, and the last event it got. */
typedef struct {
    int64_t id;
    int64_t last;
    bool got;
} watch_t;

static bool watcher(const pulse_event *ev, void *ctx) {
    watch_t *w = ctx;
    printf("got %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", w->id, ev->id, ev->tick, ev->value);
    w->last = ev->id;
    w->got = true;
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
    case PULSE_RETRYABLE:
        return "retryable";
    default:
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

int main(void) {
    pulse_client *c = pulse_connect();
    /* Each callback keeps a pointer to its slot, so slots never move. */
    static watch_t watches[PULSE_MAX_SUBS];
    size_t nwatches = 0;
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char op[32], a[4][64];
        int n = sscanf(line, "%31s %63s %63s %63s %63s", op, a[0], a[1], a[2], a[3]);
        if (n < 1) continue;
        long long x = n >= 4 ? strtoll(a[2], NULL, 10) : 0, y = n >= 5 ? strtoll(a[3], NULL, 10) : 0;
        int st = PULSE_OK;
        if (strcmp(op, "source") == 0) {
            st = pulse_@@pu_open_source(c, «a[0]»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "map") == 0) {
            st = pulse_@@pu_map(c, «a[0], a[1], x, y»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "filter") == 0) {
            st = pulse_@@pu_filter(c, «a[0], a[1], x, y»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "window") == 0) {
            st = pulse_@@pu_window(c, «a[0], a[1], x»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "debounce") == 0) {
            st = pulse_@@pu_debounce(c, «a[0], a[1], x»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "merge") == 0) {
            st = pulse_@@pu_merge(c, «a[0], a[1], a[2]»);
            if (st == PULSE_OK) puts("ok");
        } else if (strcmp(op, "watch") == 0) {
            watch_t *w = &watches[nwatches];
            memset(w, 0, sizeof *w);
            st = pulse_@@pu_subscribe(c, «a[0], watcher, w», &w->id);
            if (st == PULSE_OK) {
                nwatches++;
                printf("watching %s as %" PRId64 "\n", a[0], w->id);
            }
        } else if (strcmp(op, "publish") == 0) {
            int64_t id = 0;
            st = pulse_@@pu_publish(c, «a[0], strtoll(a[1], NULL, 10)», &id);
            if (st == PULSE_OK) printf("published %" PRId64 "\n", id);
        } else if (strcmp(op, "run") == 0) {
            int64_t emitted = 0;
            st = pulse_@@pu_advance(c, «strtoll(a[0], NULL, 10)», &emitted);
            if (st == PULSE_OK) printf("emitted %" PRId64 "\n", emitted);
        }
        if (st != PULSE_OK) printf("error %s\n", kind_name(st));
    }
    for (size_t i = 0; i < nwatches; i++) {
        int64_t acked = 0;
        if (watches[i].got && pulse_@@pu_ack(c, «watches[i].id, watches[i].last», &acked) != PULSE_OK) return 1;
        printf("%" PRId64 " acked %" PRId64 "\n", watches[i].id, acked);
        if (pulse_@@pu_unsubscribe(c, «watches[i].id») != PULSE_OK) return 1;
        printf("%" PRId64 " closed\n", watches[i].id);
    }
    pulse_disconnect(c);
    return 0;
}
