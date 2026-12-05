#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define CAP 64

typedef struct {
    char carrier[PARCELPOST_TEXT_MAX], service[PARCELPOST_TEXT_MAX];
} offer;

typedef struct {
    int64_t price;
    const offer *o;
} quote;

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static int cmp_quote(const void *a, const void *b) {
    const quote *x = a, *y = b;
    if (x->price != y->price) return x->price < y->price ? -1 : 1;
    int d = strcmp(x->o->carrier, y->o->carrier);
    return d ? d : strcmp(x->o->service, y->o->service);
}

int main(void) {
    parcelpost_client *c = parcelpost_connect();
    parcelpost_text carriers[CAP], services[CAP];
    int64_t ncarriers = 0, noffers = 0;
    offer *offers = NULL;
    must(parcelpost_@@pp_list_carriers(c, carriers, CAP, &ncarriers));
    for (int64_t i = 0; i < ncarriers; i++) {
        bool up = false;
        must(parcelpost_@@pp_carrier_up(c, «carriers[i].text», &up));
        if (!up) continue;
        int64_t n = 0;
        must(parcelpost_@@pp_list_services(c, «carriers[i].text», services, CAP, &n));
        offers = realloc(offers, (size_t)(noffers + n + 1) * sizeof *offers);
        if (!offers) return 1;
        for (int64_t j = 0; j < n; j++, noffers++) {
            snprintf(offers[noffers].carrier, PARCELPOST_TEXT_MAX, "%s", carriers[i].text);
            snprintf(offers[noffers].service, PARCELPOST_TEXT_MAX, "%s", services[j].text);
        }
    }
    quote *quotes = malloc((size_t)(noffers + 1) * sizeof *quotes);
    if (!quotes) return 1;

    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char p[4096], status[PARCELPOST_TEXT_MAX];
        if (sscanf(line, "%4095s", p) != 1) continue;
        int st = parcelpost_@@pp_parcel_status(c, «p», status);
        if (st == PARCELPOST_INVALID) {
            printf("%s invalid\n", p);
            continue;
        }
        if (st == PARCELPOST_NOT_FOUND) {
            printf("%s unknown\n", p);
            continue;
        }
        must(st);
        if (strcmp(status, "created") != 0) {
            printf("%s %s\n", p, status);
            continue;
        }
        int64_t n = 0;
        bool routed = true;
        for (int64_t i = 0; i < noffers && routed; i++) {
            char q[PARCELPOST_TEXT_MAX];
            st = parcelpost_@@pp_get_quote(c, «p, offers[i].carrier, offers[i].service», q);
            if (st == PARCELPOST_NOT_FOUND) continue;
            if (st == PARCELPOST_CONFLICT) {
                routed = false;
                break;
            }
            must(st);
            quotes[n].o = &offers[i];
            must(parcelpost_@@pp_quote_price(c, «q», &quotes[n].price));
            n++;
        }
        if (!routed) {
            printf("%s no route\n", p);
            continue;
        }
        qsort(quotes, (size_t)n, sizeof *quotes, cmp_quote);
        printf("%s %" PRId64 " quotes\n", p, n);
        for (int64_t i = 0; i < n; i++)
            printf("  %s %s %" PRId64 "\n", quotes[i].o->carrier, quotes[i].o->service, quotes[i].price);
    }
    free(quotes);
    free(offers);
    parcelpost_disconnect(c);
    return 0;
}
