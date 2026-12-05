#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"

#define PAGE 20
#define MAX_WORDS 64

/* Prints the line for a status that ends a whole command. */
static void report(int st) {
    if (st == CRONICLE_INVALID) {
        puts("invalid");
    } else if (st == CRONICLE_NOT_FOUND) {
        puts("missing");
    } else {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* Lines for the dates are held back because a later failure replaces them all. */
static int series(cronicle_client *c, char **f, int n) {
    static cronicle_date dates[CRONICLE_LIST_MAX];
    static char lines[CRONICLE_LIST_MAX][CRONICLE_TEXT_MAX + 16];
    char rule[512] = "";
    size_t used = 0;
    for (int i = 7; i < n && used < sizeof rule; i++) {
        int w = snprintf(rule + used, sizeof rule - used, i > 7 ? " %s" : "%s", f[i]);
        if (w < 0) break;
        used += (size_t)w;
    }
    const char *res = f[1], *who = f[6];
    int64_t count = strtoll(f[3], NULL, 10), length = strtoll(f[5], NULL, 10);
    cronicle_date first;
    int64_t minute, got = 0;
    int st = cronicle_@@cr_parse_date(c, «f[2]», &first);
    if (!st) st = cronicle_@@cr_parse_time(c, «f[4]», &minute);
    if (!st) st = cronicle_@@cr_occurrences(c, «rule, first, count», dates, &got);
    if (st) return st;
    int64_t booked = 0;
    for (int64_t i = 0; i < got; i++) {
        int64_t s, id;
        char date[CRONICLE_TEXT_MAX];
        st = cronicle_@@cr_stamp(c, «dates[i], minute», &s);
        if (st) return st;
        int bst = cronicle_@@cr_book(c, «res, s, s + length, who», &id);
        if (bst && bst != CRONICLE_BLOCKED && bst != CRONICLE_CONFLICT) return bst;
        st = cronicle_@@cr_format_date(c, «dates[i]», date);
        if (st) return st;
        if (!bst) {
            snprintf(lines[i], sizeof lines[i], "%s #%" PRId64, date, id);
            booked++;
        } else {
            snprintf(lines[i], sizeof lines[i], "%s %s", date, bst == CRONICLE_BLOCKED ? "closed" : "taken");
        }
    }
    for (int64_t i = 0; i < got; i++) puts(lines[i]);
    printf("booked %" PRId64 " of %" PRId64 "\n", booked, got);
    return 0;
}

static int clear(cronicle_client *c, const char *res, const char *who, const char *a, const char *b) {
    cronicle_booking rows[PAGE];
    cronicle_date from, to;
    int64_t at, till, got, n = 0;
    int st = cronicle_@@cr_parse_date(c, «a», &from);
    if (!st) st = cronicle_@@cr_parse_date(c, «b», &to);
    if (!st) st = cronicle_@@cr_stamp(c, «from, 0», &at);
    if (!st) st = cronicle_@@cr_stamp(c, «to, 999», &till);
    if (st) return st;
    till++;
    for (;;) {
        st = cronicle_@@cr_bookings(c, «res, at, till, PAGE», rows, &got);
        if (st) return st;
        for (int64_t i = 0; i < got; i++) {
            if (strcmp(rows[i].who, who) != 0) continue;
            st = cronicle_@@cr_cancel(c, «rows[i].id»);
            if (st) return st;
            n++;
        }
        if (got < PAGE) break;
        at = rows[got - 1].start + 1;
    }
    printf("cleared %" PRId64 "\n", n);
    return 0;
}

int main(void) {
    cronicle_client *c = cronicle_connect();
    char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        char *f[MAX_WORDS];
        int n = 0;
        for (char *w = strtok(line, " \t\r\n"); w && n < MAX_WORDS; w = strtok(NULL, " \t\r\n")) f[n++] = w;
        int st = 0;
        if (n >= 8 && strcmp(f[0], "series") == 0) {
            st = series(c, f, n);
        } else if (n == 5 && strcmp(f[0], "clear") == 0) {
            st = clear(c, f[1], f[2], f[3], f[4]);
        }
        if (st) report(st);
    }
    cronicle_disconnect(c);
    return 0;
}
