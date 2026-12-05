#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

#define TRIES 3
#define MAX_HANDLERS 4096

/* A handler's context is the id of the subscription it belongs to; slots never move. */
static int64_t ids[MAX_HANDLERS];
static size_t nids;

static int64_t *new_id(int64_t id) {
    if (nids == MAX_HANDLERS) {
        fputs("too many handlers\n", stderr);
        exit(1);
    }
    ids[nids] = id;
    return &ids[nids++];
}

static bool handle(const pulse_event *ev, void *ctx) {
    bool ok = ev->value >= 0;
    printf("got %" PRId64 " %" PRId64 " %" PRId64 " %s\n", *(int64_t *)ctx, ev->id, ev->value, ok ? "ok" : "fail");
    return ok;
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
    pulse_client *c = pulse_connect();
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char op[32], a[3][64];
        int n = sscanf(line, "%31s %63s %63s %63s", op, a[0], a[1], a[2]);
        if (n < 1) continue;
        long long x = n >= 2 ? strtoll(a[0], NULL, 10) : 0;
        long long y = n >= 3 ? strtoll(a[1], NULL, 10) : 0;
        long long z = n >= 4 ? strtoll(a[2], NULL, 10) : 0;
        int st = PULSE_OK, k = 0;
        int64_t r = 0;
        if (strcmp(op, "watch") == 0) {
            int64_t *id = new_id(0);
            st = pulse_@@pu_subscribe(c, «a[0], handle, id», id);
            if (st == PULSE_OK) printf("watching %s as %" PRId64 "\n", a[0], *id);
        } else if (strcmp(op, "attach") == 0) {
            int64_t *id = new_id(x);
            st = pulse_@@pu_attach(c, «x, handle, id», &r);
            if (st == PULSE_OK) printf("attached %lld handled %" PRId64 "\n", x, r);
        } else if (strcmp(op, "detach") == 0) {
            st = pulse_@@pu_detach(c, «x»);
            if (st == PULSE_OK) printf("detached %lld\n", x);
        } else if (strcmp(op, "status") == 0) {
            char target[PULSE_NAME_MAX + 1];
            bool attached = false;
            st = pulse_@@pu_target(c, «x», target);
            if (st == PULSE_OK) st = pulse_@@pu_attached(c, «x», &attached);
            if (st == PULSE_OK) printf("%lld on %s %s\n", x, target, attached ? "attached" : "detached");
        } else if (strcmp(op, "publish") == 0) {
            do {
                st = pulse_@@pu_publish(c, «a[0], y», &r);
            } while (st == PULSE_RETRYABLE && ++k < TRIES);
            if (st == PULSE_OK) printf("published %" PRId64 " tries %d\n", r, k + 1);
        } else if (strcmp(op, "at") == 0) {
            st = pulse_@@pu_schedule(c, «a[0], y, z»);
            if (st == PULSE_OK) puts("scheduled");
        } else if (strcmp(op, "cancel") == 0) {
            st = pulse_@@pu_cancel_scheduled(c, «a[0], y», &r);
            if (st == PULSE_OK) printf("cancelled %" PRId64 "\n", r);
        } else if (strcmp(op, "run") == 0) {
            st = pulse_@@pu_advance(c, «x», &r);
            if (st == PULSE_OK) printf("emitted %" PRId64 "\n", r);
        } else if (strcmp(op, "next") == 0) {
            st = pulse_@@pu_next_due(c, &r);
            if (st == PULSE_OK) printf("next %" PRId64 "\n", r);
            if (st == PULSE_NOT_FOUND) {
                puts("next none");
                st = PULSE_OK;
            }
        } else if (strcmp(op, "now") == 0) {
            st = pulse_@@pu_now(c, &r);
            if (st == PULSE_OK) printf("now %" PRId64 "\n", r);
        } else if (strcmp(op, "redrive") == 0) {
            do {
                st = pulse_@@pu_redrive(c, «x», &r);
            } while (st == PULSE_RETRYABLE && ++k < TRIES);
            if (st == PULSE_OK) printf("redriven %lld moved %" PRId64 " tries %d\n", x, r, k + 1);
        } else if (strcmp(op, "nack") == 0) {
            st = pulse_@@pu_nack(c, «x, y»);
            if (st == PULSE_OK) puts("nacked");
        } else if (strcmp(op, "ack") == 0) {
            st = pulse_@@pu_ack(c, «x, INT64_MAX», &r);
            if (st == PULSE_OK) printf("acked %" PRId64 "\n", r);
        }
        if (st == PULSE_RETRYABLE) printf("gave up after %d tries\n", TRIES);
        else if (st != PULSE_OK) printf("error %s\n", kind_name(st));
    }
    pulse_disconnect(c);
    return 0;
}
