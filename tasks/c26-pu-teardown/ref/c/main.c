#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

#define TRIES 3

static void check(int st) {
    if (st != PULSE_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static bool handle(const pulse_event *ev, void *ctx) {
    if (ev->value >= 0) return true;
    ++*(int64_t *)ctx;
    return false;
}

static int64_t sub_ids[PULSE_MAX_SUBS];
static pulse_name sub_targets[PULSE_MAX_SUBS];
static int64_t nsubs;

/* Every stream of a teardown, children before parents; a store holds at most PULSE_MAX_STREAMS. */
static pulse_name order[PULSE_MAX_STREAMS];
static size_t norder;

static bool seen(const char *name) {
    for (size_t i = 0; i < norder; i++)
        if (strcmp(order[i], name) == 0) return true;
    return false;
}

/* Visits a stream: children not yet visited first, then the stream itself.
   A stream is marked by being in order, which it joins only after its
   children, so in-progress streams are tracked separately. */
static pulse_name active[PULSE_MAX_STREAMS];
static size_t nactive;

static bool in_progress(const char *name) {
    for (size_t i = 0; i < nactive; i++)
        if (strcmp(active[i], name) == 0) return true;
    return false;
}

static void visit(pulse_client *c, const char *name, pulse_name *kids, int64_t nkids) {
    snprintf(active[nactive++], sizeof active[0], "%s", name);
    for (int64_t i = 0; i < nkids; i++) {
        if (seen(kids[i]) || in_progress(kids[i])) continue;
        pulse_name *grand = malloc(PULSE_MAX_STREAMS * sizeof *grand);
        if (!grand) exit(1);
        int64_t n = 0;
        check(pulse_@@pu_children(c, «kids[i]», grand, &n));
        visit(c, kids[i], grand, n);
        free(grand);
    }
    nactive--;
    snprintf(order[norder++], sizeof order[0], "%s", name);
}

static void clean(pulse_client *c, int64_t sub) {
    int64_t skipped = 0, failed = 0, moved = 0, purged = 0, acked = 0;
    check(pulse_@@pu_skip_backlog(c, «sub», &skipped));
    int64_t delivered = 0;
    check(pulse_@@pu_attach(c, «sub, handle, &failed», &delivered));
    int st = PULSE_RETRYABLE;
    for (int k = 0; k < TRIES && st == PULSE_RETRYABLE; k++) st = pulse_@@pu_redrive(c, «sub», &moved);
    if (st != PULSE_OK && st != PULSE_RETRYABLE) check(st);
    if (st == PULSE_RETRYABLE || failed > 0) check(pulse_@@pu_purge(c, «sub», &purged));
    check(pulse_@@pu_ack(c, «sub, INT64_MAX», &acked));
    check(pulse_@@pu_unsubscribe(c, «sub»));
    printf("  sub %" PRId64 " skipped %" PRId64, sub, skipped);
    if (st == PULSE_OK) printf(" redriven %" PRId64, moved);
    else printf(" stalled");
    printf(" purged %" PRId64 " acked %" PRId64 "\n", purged, acked);
}

int main(void) {
    pulse_client *c = pulse_connect();
    check(pulse_@@pu_subscriptions(c, sub_ids, &nsubs));
    for (int64_t i = 0; i < nsubs; i++) check(pulse_@@pu_target(c, «sub_ids[i]», sub_targets[i]));
    static pulse_name kids[PULSE_MAX_STREAMS];
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char name[4096];
        if (sscanf(line, "%4095s", name) != 1) continue;
        int64_t nkids = 0;
        int st = pulse_@@pu_children(c, «name», kids, &nkids);
        if (st == PULSE_NOT_FOUND) {
            printf("%s missing\n", name);
            continue;
        }
        if (st == PULSE_INVALID) {
            printf("%s invalid\n", name);
            continue;
        }
        check(st);
        printf("teardown %s\n", name);
        norder = 0;
        visit(c, name, kids, nkids);
        for (size_t i = 0; i < norder; i++) {
            for (int64_t k = 0; k < nsubs; k++)
                if (strcmp(sub_targets[k], order[i]) == 0) clean(c, sub_ids[k]);
            check(pulse_@@pu_drop_stream(c, «order[i]»));
            printf("  dropped %s\n", order[i]);
        }
    }
    pulse_disconnect(c);
    return 0;
}
