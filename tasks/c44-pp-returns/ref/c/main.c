#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "parcelpost.h"

#define WORD 128

static void must(int st) {
    if (st != PARCELPOST_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void refund(parcelpost_client *c, const char *p) {
    char label[PARCELPOST_TEXT_MAX];
    int64_t amount = 0;
    must(parcelpost_@@pp_parcel_label(c, «p», label));
    int st = parcelpost_@@pp_void_label(c, «label», &amount);
    if (st == PARCELPOST_CONFLICT) {
        puts("in use");
        return;
    }
    must(st);
    printf("%" PRId64 "\n", amount);
}

static void ship_return(parcelpost_client *c, const char *p) {
    char r[PARCELPOST_TEXT_MAX], old[PARCELPOST_TEXT_MAX], q[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_create_return(c, «p», r);
    if (st == PARCELPOST_CONFLICT) {
        puts("not returnable");
        return;
    }
    must(st);
    parcelpost_pair offer;
    must(parcelpost_@@pp_parcel_label(c, «p», old));
    must(parcelpost_@@pp_label_carrier(c, «old», &offer));
    st = parcelpost_@@pp_get_quote(c, «r, offer.first, offer.second», q);
    if (st == PARCELPOST_OK) st = parcelpost_@@pp_buy_label(c, «q», label);
    if (st != PARCELPOST_OK) {
        const char *why = st == PARCELPOST_UNAVAILABLE    ? "carrier down"
                          : st == PARCELPOST_NOT_FOUND    ? "no service"
                          : st == PARCELPOST_INSUFFICIENT ? "insufficient funds"
                                                          : NULL;
        if (!why) must(st);
        must(parcelpost_@@pp_cancel_parcel(c, «r»));
        printf("failed %s\n", why);
        return;
    }
    char tracking[PARCELPOST_TEXT_MAX];
    int64_t price = 0;
    must(parcelpost_@@pp_label_tracking(c, «label», tracking));
    must(parcelpost_@@pp_label_price(c, «label», &price));
    printf("%s %s %" PRId64 "\n", r, tracking, price);
}

static void statement(parcelpost_client *c, const char *account) {
    int64_t n = 0, balance = 0, got = 0;
    int st = parcelpost_@@pp_ledger_size(c, «account», &n);
    if (st == PARCELPOST_INVALID) {
        printf("statement %s invalid\n", account);
        return;
    }
    if (st == PARCELPOST_NOT_FOUND) {
        printf("statement %s unknown\n", account);
        return;
    }
    must(st);
    parcelpost_entry entries[5];
    int64_t from = n > 5 ? n - 5 : 0;
    if (n > 0) must(parcelpost_@@pp_ledger(c, «account, from, 5», entries, &got));
    must(parcelpost_@@pp_balance(c, «account», &balance));
    printf("statement %s %" PRId64 "\n", account, balance);
    for (int64_t i = 0; i < got; i++) printf("  %" PRId64 " %s\n", entries[i].amount, entries[i].memo);
}

int main(void) {
    static char line[4096];
    parcelpost_client *c = parcelpost_connect();
    while (fgets(line, sizeof line, stdin)) {
        char cmd[WORD], arg[WORD];
        if (sscanf(line, "%127s %127s", cmd, arg) != 2) continue;
        if (strcmp(cmd, "statement") == 0) {
            statement(c, arg);
            continue;
        }
        char p[PARCELPOST_TEXT_MAX];
        int st = parcelpost_@@pp_find_tracking(c, «arg», p);
        printf("%s %s ", cmd, arg);
        if (st == PARCELPOST_INVALID) {
            puts("invalid");
        } else if (st == PARCELPOST_NOT_FOUND) {
            puts("unknown");
        } else {
            must(st);
            if (strcmp(cmd, "refund") == 0) refund(c, p);
            else ship_return(c, p);
        }
    }
    parcelpost_disconnect(c);
    return 0;
}
