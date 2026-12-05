#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define PAGE 20

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

int main(void) {
    static char line[4096];
    parcelpost_client *c = parcelpost_connect();
    while (fgets(line, sizeof line, stdin)) {
        char t[4096];
        if (sscanf(line, "%4095s", t) != 1) continue;
        char p[PARCELPOST_TEXT_MAX], status[PARCELPOST_TEXT_MAX];
        int st = parcelpost_@@pp_find_tracking(c, «t», p);
        if (st == PARCELPOST_INVALID) {
            printf("%s invalid\n", t);
            continue;
        }
        if (st == PARCELPOST_NOT_FOUND) {
            printf("%s unknown\n", t);
            continue;
        }
        must(st);
        must(parcelpost_@@pp_parcel_status(c, «p», status));
        printf("%s %s %s", t, p, status);
        if (strcmp(status, "held") == 0) {
            char reason[PARCELPOST_TEXT_MAX];
            must(parcelpost_@@pp_hold_reason(c, «p», reason));
            printf(" %s", reason);
        }
        printf("\n");
        int64_t n = 0;
        for (;;) {
            parcelpost_pair page[PAGE];
            int64_t got = 0;
            must(parcelpost_@@pp_history(c, «p, n, PAGE», page, &got));
            for (int64_t i = 0; i < got; i++) printf("  %" PRId64 " %s %s\n", n + i + 1, page[i].first, page[i].second);
            n += got;
            if (got < PAGE) break;
        }
    }
    parcelpost_disconnect(c);
    return 0;
}
