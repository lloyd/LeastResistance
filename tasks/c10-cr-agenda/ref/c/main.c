#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"

#define PAGE 20

static void check(int st) {
    if (st != CRONICLE_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void agenda(cronicle_client *c, const char *res, const char *a, const char *b) {
    cronicle_date first, last;
    int st = cronicle_@@cr_parse_date(c, «a», &first);
    if (st == CRONICLE_OK) st = cronicle_@@cr_parse_date(c, «b», &last);
    if (st == CRONICLE_INVALID) {
        puts("bad date");
        return;
    }
    check(st);
    int64_t since, till;
    check(cronicle_@@cr_stamp(c, «first, 0», &since));
    check(cronicle_@@cr_stamp(c, «last, 999», &till));
    till++;
    if (till < since) {
        puts("bad range");
        return;
    }
    cronicle_booking *rows = NULL;
    int64_t n = 0, at = since;
    for (;;) {
        cronicle_booking *grown = realloc(rows, (size_t)(n + PAGE) * sizeof *rows);
        if (!grown) exit(1);
        rows = grown;
        int64_t got = 0;
        st = cronicle_@@cr_bookings(c, «res, at, till, PAGE», rows + n, &got);
        if (st == CRONICLE_NOT_FOUND || st == CRONICLE_INVALID) {
            free(rows);
            puts("no such resource");
            return;
        }
        check(st);
        n += got;
        if (got < PAGE) break;
        at = rows[n - 1].start + 1;
    }
    for (int64_t i = 0; i < n; i++) {
        const cronicle_booking *bk = &rows[i];
        cronicle_date day;
        check(cronicle_@@cr_stamp_date(c, «bk->start», &day));
        int64_t base = bk->start - bk->start % 1000, wd = 0;
        char weekday[8], start[CRONICLE_TEXT_MAX], stop[CRONICLE_TEXT_MAX], date[CRONICLE_TEXT_MAX];
        st = cronicle_@@cr_weekday(c, «day», &wd);
        if (st == CRONICLE_OUTSIDE) {
            snprintf(weekday, sizeof weekday, "fold");
        } else {
            check(st);
            snprintf(weekday, sizeof weekday, "w%d", (int)wd);
        }
        check(cronicle_@@cr_format_time(c, «bk->start - base», start));
        check(cronicle_@@cr_format_time(c, «bk->stop - base», stop));
        check(cronicle_@@cr_format_date(c, «day», date));
        printf("%s %s %s-%s %s #%" PRId64 "\n", date, weekday, start, stop, bk->who, bk->id);
    }
    printf("total %" PRId64 "\n", n);
    free(rows);
}

int main(void) {
    cronicle_client *c = cronicle_connect();
    char line[256];
    while (fgets(line, sizeof line, stdin)) {
        char res[64], a[64], b[64], extra[8];
        if (sscanf(line, "%63s %63s %63s %7s", res, a, b, extra) == 3) agenda(c, res, a, b);
    }
    cronicle_disconnect(c);
    return 0;
}
