#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"

/* Prints the line a failed request prints. */
static void report(int st) {
    switch (st) {
    case CRONICLE_INVALID: puts("invalid"); break;
    case CRONICLE_NOT_FOUND: puts("missing"); break;
    case CRONICLE_BLOCKED: puts("blocked"); break;
    case CRONICLE_CONFLICT: puts("taken"); break;
    default:
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static int start_of(cronicle_client *c, const char *date, const char *time, int64_t *out) {
    cronicle_date d;
    int64_t t;
    int st = cronicle_@@cr_parse_date(c, «date», &d);
    if (!st) st = cronicle_@@cr_parse_time(c, «time», &t);
    if (!st) st = cronicle_@@cr_stamp(c, «d, t», out);
    return st;
}

static int book_or_bump(cronicle_client *c, char f[][64]) {
    int64_t s, id, found, length = strtoll(f[4], NULL, 10);
    const char *res = f[1], *who = f[5];
    int st = start_of(c, f[2], f[3], &s);
    if (st) return st;
    st = cronicle_@@cr_book(c, «res, s, s + length, who», &id);
    if (!st) {
        printf("#%" PRId64 "\n", id);
        return 0;
    }
    if (st != CRONICLE_CONFLICT || strcmp(f[0], "book") == 0) return st;
    st = cronicle_@@cr_first_fit(c, «res, s, length», &found);
    if (st == CRONICLE_NOT_FOUND || (!st && found / 1000 != s / 1000)) {
        puts("taken");
        return 0;
    }
    if (!st) st = cronicle_@@cr_book(c, «res, found, found + length, who», &id);
    char t[CRONICLE_TEXT_MAX];
    if (!st) st = cronicle_@@cr_format_time(c, «found % 1000», t);
    if (!st) printf("#%" PRId64 " at %s\n", id, t);
    return st;
}

static int request(cronicle_client *c, char f[][64], int n) {
    int64_t s;
    int st;
    if ((strcmp(f[0], "book") == 0 || strcmp(f[0], "bump") == 0) && n == 6) return book_or_bump(c, f);
    if (strcmp(f[0], "cancel") == 0 && n == 2) {
        st = cronicle_@@cr_cancel(c, «strtoll(f[1], NULL, 10)»);
        if (!st) printf("cancelled #%s\n", f[1]);
        return st;
    }
    if (strcmp(f[0], "move") == 0 && n == 4) {
        st = start_of(c, f[2], f[3], &s);
        if (!st) st = cronicle_@@cr_move(c, «strtoll(f[1], NULL, 10), s»);
        if (!st) printf("moved #%s\n", f[1]);
        return st;
    }
    if ((strcmp(f[0], "shift") == 0 && n == 3) || (strcmp(f[0], "show") == 0 && n == 2)) {
        cronicle_booking bk;
        cronicle_date d, day;
        char date[CRONICLE_TEXT_MAX], start[CRONICLE_TEXT_MAX], stop[CRONICLE_TEXT_MAX];
        st = cronicle_@@cr_booking(c, «strtoll(f[1], NULL, 10)», &bk);
        if (!st) st = cronicle_@@cr_stamp_date(c, «bk.start», &d);
        if (st) return st;
        if (f[0][1] == 'h' && f[0][2] == 'i') {
            st = cronicle_@@cr_add_days(c, «d, strtoll(f[2], NULL, 10)», &day);
            if (!st) st = cronicle_@@cr_stamp(c, «day, bk.start % 1000», &s);
            if (!st) st = cronicle_@@cr_move(c, «bk.id, s»);
            if (!st) st = cronicle_@@cr_format_date(c, «day», date);
            if (!st) printf("moved #%" PRId64 " to %s\n", bk.id, date);
            return st;
        }
        int64_t base = bk.start - bk.start % 1000;
        st = cronicle_@@cr_format_date(c, «d», date);
        if (!st) st = cronicle_@@cr_format_time(c, «bk.start - base», start);
        if (!st) st = cronicle_@@cr_format_time(c, «bk.stop - base», stop);
        if (!st) printf("#%" PRId64 " %s %s %s-%s %s\n", bk.id, bk.resource, date, start, stop, bk.who);
        return st;
    }
    return 0;
}

int main(void) {
    cronicle_client *c = cronicle_connect();
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        char f[7][64];
        int n = sscanf(line, "%63s %63s %63s %63s %63s %63s %63s", f[0], f[1], f[2], f[3], f[4], f[5], f[6]);
        if (n < 1) continue;
        int st = request(c, f, n);
        if (st) report(st);
    }
    cronicle_disconnect(c);
    return 0;
}
