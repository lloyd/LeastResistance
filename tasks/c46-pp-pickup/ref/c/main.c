#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define WORD 128
#define MAX_ITEMS 256

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "denied", "bad_address",
                                    "unavailable", "expired", "insufficient", "retryable", "illegal"};

typedef struct {
    char f[7][WORD];
} item;

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static int buy(parcelpost_client *c, const char *p, const char *carrier, const char *service, char *label) {
    char q[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_get_quote(c, «p, carrier, service», q);
    for (int failures = 0; st == PARCELPOST_OK;) {
        st = parcelpost_@@pp_buy_label(c, «q», label);
        if (st == PARCELPOST_RETRYABLE && ++failures < 3) st = PARCELPOST_OK;
        else if (st == PARCELPOST_EXPIRED) st = parcelpost_@@pp_get_quote(c, «p, carrier, service», q);
        else return st;
    }
    return st;
}

static void shipment(parcelpost_client *c, int n, const char *account, const char *origin, int64_t day, item *items,
                     int nitems) {
    static char parcels[MAX_ITEMS][PARCELPOST_TEXT_MAX], labels[MAX_ITEMS][PARCELPOST_TEXT_MAX];
    int np = 0, nl = 0;
    for (int k = 0; k < nitems; k++) {
        char(*f)[WORD] = items[k].f;
        int st = parcelpost_@@pp_create_parcel(c, «account, strtoll(f[1], NULL, 10), strtoll(f[2], NULL, 10), strtoll(f[3], NULL, 10), strtoll(f[4], NULL, 10)», parcels[np]);
        if (st == PARCELPOST_OK) {
            np++;
            st = parcelpost_@@pp_set_route(c, «parcels[np - 1], origin, f[0]»);
        }
        if (st == PARCELPOST_OK) st = buy(c, parcels[np - 1], f[5], f[6], labels[nl]);
        if (st == PARCELPOST_OK) {
            nl++;
            continue;
        }
        printf("shipment %d failed at parcel %d: %s\n", n, k + 1, KINDS[st]);
        bool stuck[MAX_ITEMS] = {false};
        for (int i = 0; i < nl; i++) {
            int64_t refunded = 0;
            int vs = PARCELPOST_RETRYABLE;
            for (int attempt = 0; attempt < 3 && vs == PARCELPOST_RETRYABLE; attempt++)
                vs = parcelpost_@@pp_void_label(c, «labels[i]», &refunded);
            if (vs == PARCELPOST_RETRYABLE) {
                printf("  stuck %s\n", labels[i]);
                stuck[i] = true;
            } else {
                must(vs);
            }
        }
        for (int i = 0; i < np; i++)
            if (!stuck[i]) must(parcelpost_@@pp_cancel_parcel(c, «parcels[i]»));
        return;
    }
    char pickup[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_create_pickup(c, «account, origin, day», pickup);
    if (st != PARCELPOST_OK) {
        printf("shipment %d not picked up: %s\n", n, KINDS[st]);
    } else {
        for (int i = 0; i < np; i++) must(parcelpost_@@pp_pickup_add(c, «pickup, parcels[i]»));
        int64_t accepted = 0;
        st = PARCELPOST_RETRYABLE;
        for (int attempt = 0; attempt < 3 && st == PARCELPOST_RETRYABLE; attempt++)
            st = parcelpost_@@pp_complete_pickup(c, «pickup», &accepted);
        if (st == PARCELPOST_RETRYABLE) {
            must(parcelpost_@@pp_cancel_pickup(c, «pickup»));
            printf("shipment %d not picked up: retryable\n", n);
        } else {
            must(st);
            printf("shipment %d picked up %s %" PRId64 "\n", n, pickup, accepted);
        }
    }
    for (int i = 0; i < np; i++) {
        char tracking[PARCELPOST_TEXT_MAX];
        int64_t price = 0;
        must(parcelpost_@@pp_label_tracking(c, «labels[i]», tracking));
        must(parcelpost_@@pp_label_price(c, «labels[i]», &price));
        printf("  %s %s %" PRId64 "\n", parcels[i], tracking, price);
    }
}

int main(void) {
    static char line[4096];
    static item items[MAX_ITEMS];
    parcelpost_client *c = parcelpost_connect();
    int n = 0;
    while (fgets(line, sizeof line, stdin)) {
        char head[4][WORD];
        if (sscanf(line, "%127s %127s %127s %127s", head[0], head[1], head[2], head[3]) != 4) continue;
        int nitems = 0;
        while (fgets(line, sizeof line, stdin)) {
            item *it = &items[nitems];
            int got = sscanf(line, "%127s %127s %127s %127s %127s %127s %127s", it->f[0], it->f[1], it->f[2], it->f[3],
                             it->f[4], it->f[5], it->f[6]);
            if (got < 1) continue;
            if (strcmp(it->f[0], "end") == 0) break;
            if (nitems < MAX_ITEMS) nitems++;
        }
        shipment(c, ++n, head[1], head[2], strtoll(head[3], NULL, 10), items, nitems);
    }
    parcelpost_disconnect(c);
    return 0;
}
