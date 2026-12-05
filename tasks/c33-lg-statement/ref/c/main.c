#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define PAGE 100

/* Formats minor units in major units with scale digits after the point. */
static void money(char *buf, size_t size, int64_t v, int64_t scale) {
    if (scale == 0) {
        snprintf(buf, size, "%" PRId64, v);
        return;
    }
    int64_t unit = 1;
    for (int64_t i = 0; i < scale; i++) unit *= 10;
    int64_t a = v < 0 ? -v : v;
    snprintf(buf, size, "%s%" PRId64 ".%0*" PRId64, v < 0 ? "-" : "", a / unit, (int)scale, a % unit);
}

typedef struct {
    char code[LEDGER_TEXT_MAX + 1];
    int64_t scale;
} scale_t;

int main(void) {
    ledger_client *c = ledger_connect();
    scale_t scales[LEDGER_CURRENCIES_MAX];
    size_t nscales = 0;
    /* Dates by sequence number; 0 means not looked up yet. */
    int64_t *dates = NULL;
    size_t ndates = 0;
    char name[256];

    while (scanf("%255s", name) == 1) {
        char code[LEDGER_TEXT_MAX + 1];
        int st = ledger_@@lg_account_currency(c, «name», code);
        if (st == LEDGER_INVALID) {
            printf("%s: invalid\n", name);
            continue;
        }
        if (st == LEDGER_NOT_FOUND) {
            printf("%s: not found\n", name);
            continue;
        }
        if (st != LEDGER_OK) return 1;
        int64_t scale = -1;
        for (size_t i = 0; i < nscales; i++)
            if (strcmp(scales[i].code, code) == 0) scale = scales[i].scale;
        if (scale < 0) {
            if (ledger_@@lg_currency_scale(c, «code», &scale) != LEDGER_OK || nscales == LEDGER_CURRENCIES_MAX) return 1;
            snprintf(scales[nscales].code, sizeof scales[nscales].code, "%s", code);
            scales[nscales++].scale = scale;
        }
        printf("%s %s\n", name, code);
        int64_t after = 0, total = 0, n = 0;
        for (;;) {
            ledger_hit page[PAGE];
            int64_t got = 0;
            if (ledger_@@lg_register(c, «name, after, PAGE», page, &got) != LEDGER_OK) return 1;
            for (int64_t i = 0; i < got; i++) {
                int64_t seq = page[i].seq;
                if ((size_t)seq >= ndates) {
                    size_t grown = (size_t)seq * 2 + 1;
                    int64_t *d = realloc(dates, grown * sizeof *d);
                    if (!d) {
                        free(dates);
                        return 1;
                    }
                    memset(d + ndates, 0, (grown - ndates) * sizeof *d);
                    dates = d;
                    ndates = grown;
                }
                if (dates[seq] == 0 && ledger_@@lg_entry_date(c, «seq», &dates[seq]) != LEDGER_OK) return 1;
                int64_t d = dates[seq];
                total += page[i].amount;
                n++;
                char amount[32], running[32];
                money(amount, sizeof amount, page[i].amount, scale);
                money(running, sizeof running, total, scale);
                printf("%" PRId64 " %04" PRId64 "-%02" PRId64 "-%02" PRId64 " %s %s\n", seq, d / 10000, d / 100 % 100, d % 100,
                       amount, running);
            }
            if (got < PAGE) break;
            after = page[got - 1].seq;
        }
        char balance[32];
        money(balance, sizeof balance, total, scale);
        printf("lines %" PRId64 " balance %s\n", n, balance);
    }
    free(dates);
    ledger_disconnect(c);
    return 0;
}
