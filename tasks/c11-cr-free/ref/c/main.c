#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"

static void check(int st) {
    if (st != CRONICLE_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static cronicle_span windows[CRONICLE_LIST_MAX];

static void answer(cronicle_client *c, const char *res, const char *text, int64_t length) {
    cronicle_date date;
    int st = cronicle_@@cr_parse_date(c, «text», &date);
    if (st == CRONICLE_INVALID) {
        puts("bad date");
        return;
    }
    check(st);
    int64_t n = 0;
    st = cronicle_@@cr_free_windows(c, «res, date», windows, &n);
    if (st == CRONICLE_NOT_FOUND || st == CRONICLE_INVALID) {
        puts("no such resource");
        return;
    }
    if (st == CRONICLE_BLOCKED) {
        char name[CRONICLE_TEXT_MAX];
        st = cronicle_@@cr_holiday(c, «date», name);
        if (st == CRONICLE_NOT_FOUND) {
            puts("closed: rest");
            return;
        }
        check(st);
        printf("closed: %s\n", name);
        return;
    }
    check(st);
    int printed = 0;
    for (int64_t i = 0; i < n; i++) {
        if (windows[i].stop - windows[i].start < length) continue;
        int64_t base = windows[i].start - windows[i].start % 1000;
        char a[CRONICLE_TEXT_MAX], b[CRONICLE_TEXT_MAX];
        check(cronicle_@@cr_format_time(c, «windows[i].start - base», a));
        check(cronicle_@@cr_format_time(c, «windows[i].stop - base», b));
        printf("%s%s-%s", printed++ ? " " : "free: ", a, b);
    }
    if (printed) {
        putchar('\n');
        return;
    }
    cronicle_date next;
    int64_t start, found;
    check(cronicle_@@cr_add_days(c, «date, 1», &next));
    check(cronicle_@@cr_stamp(c, «next, 0», &start));
    st = cronicle_@@cr_first_fit(c, «res, start, length», &found);
    if (st == CRONICLE_NOT_FOUND) {
        puts("full; next: none");
        return;
    }
    check(st);
    char stamp[CRONICLE_TEXT_MAX];
    check(cronicle_@@cr_format_stamp(c, «found», stamp));
    printf("full; next: %s\n", stamp);
}

int main(void) {
    cronicle_client *c = cronicle_connect();
    char line[256];
    while (fgets(line, sizeof line, stdin)) {
        char res[64], text[64], extra[8];
        long long length;
        if (sscanf(line, "%63s %63s %lld %7s", res, text, &length, extra) == 3) answer(c, res, text, (int64_t)length);
    }
    cronicle_disconnect(c);
    return 0;
}
