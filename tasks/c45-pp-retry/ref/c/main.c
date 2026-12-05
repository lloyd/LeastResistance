#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* Prints the result for one parcel, after "P ". */
static void buy(parcelpost_client *c, const char *p, const char *service, char **carriers, int n) {
    for (int i = 0; i < n; i++) {
        char q[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
        int st = parcelpost_@@pp_get_quote(c, «p, carriers[i], service», q);
        if (st == PARCELPOST_UNAVAILABLE || st == PARCELPOST_NOT_FOUND || st == PARCELPOST_INVALID) continue;
        if (st == PARCELPOST_CONFLICT) {
            puts("not ready");
            return;
        }
        must(st);
        for (int failures = 0; failures < 3;) {
            st = parcelpost_@@pp_buy_label(c, «q», label);
            if (st == PARCELPOST_RETRYABLE) {
                failures++;
            } else if (st == PARCELPOST_EXPIRED) {
                must(parcelpost_@@pp_get_quote(c, «p, carriers[i], service», q));
            } else if (st == PARCELPOST_INSUFFICIENT) {
                puts("insufficient funds");
                return;
            } else {
                must(st);
                char tracking[PARCELPOST_TEXT_MAX];
                int64_t price = 0;
                must(parcelpost_@@pp_label_tracking(c, «label», tracking));
                must(parcelpost_@@pp_label_price(c, «label», &price));
                printf("%s %" PRId64 "\n", tracking, price);
                return;
            }
        }
    }
    puts("failed");
}

int main(void) {
    static char line[8192];
    parcelpost_client *c = parcelpost_connect();
    while (fgets(line, sizeof line, stdin)) {
        char *f[256];
        int n = 0;
        for (char *w = strtok(line, " \t\r\n"); w && n < 256; w = strtok(NULL, " \t\r\n")) f[n++] = w;
        if (n < 2) continue;
        printf("%s ", f[0]);
        buy(c, f[0], f[1], f + 2, n - 2);
    }
    parcelpost_disconnect(c);
    return 0;
}
