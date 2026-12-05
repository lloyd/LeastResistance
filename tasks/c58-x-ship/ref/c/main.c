#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"
#include "parcelpost.h"

#define TRIES 3
#define POSTAGE "postage"
#define FIELD 64
#define RESULT 128

static const char *const LG_KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};
static const char *const PP_KINDS[] = {"ok",          "invalid", "not_found",    "conflict",  "denied", "bad_address",
                                       "unavailable", "expired", "insufficient", "retryable", "illegal"};

static parcelpost_client *post;
static ledger_client *books;
static char account[FIELD];
static int64_t date, shipped, cost;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

/* Buys a label for the parcel; returns the status that ends trying. */
static int buy(const char *parcel, const char *carrier, const char *service, char *label) {
    char quote[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
    int failed = 0;
    while (st == PARCELPOST_OK) {
        st = parcelpost_@@pp_buy_label(post, «quote», label);
        if (st == PARCELPOST_RETRYABLE && ++failed < TRIES) {
            st = PARCELPOST_OK;
        } else if (st == PARCELPOST_EXPIRED) {
            st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
        } else {
            return st;
        }
    }
    return st;
}

/* Posts the draft. Returns a ledger status; *seq is 0 when no post committed. */
static int charge(int64_t draft, const char *key, int64_t *seq) {
    for (int n = 0; n < TRIES; n++) {
        int st = ledger_@@lg_post(books, «draft, key, date», seq);
        if (st != LEDGER_RETRYABLE) return st;
    }
    /* A retryable failure may hide a commit, and only the key can tell. */
    int st = ledger_@@lg_entry_by_key(books, «key», seq);
    if (st == LEDGER_NOT_FOUND) {
        *seq = 0;
        return LEDGER_OK;
    }
    return st;
}

static void void_label(const char *label) {
    int64_t refund = 0;
    int st;
    while ((st = parcelpost_@@pp_void_label(post, «label», &refund)) == PARCELPOST_RETRYABLE) {
    }
    check(st);
}

static void order(const char *oid, const char *src, const char *dst, const int64_t *dims, const char *carrier,
                  const char *service, char *result) {
    char key[FIELD + 8];
    snprintf(key, sizeof key, "ship:%s", oid);
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(books, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(result, RESULT, "booked %" PRId64, seq);
        return;
    }
    if (st != LEDGER_NOT_FOUND) {
        snprintf(result, RESULT, "%s", LG_KINDS[st]);
        return;
    }
    char parcel[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
    st = parcelpost_@@pp_create_parcel(post, «account, dims[0], dims[1], dims[2], dims[3]», parcel);
    if (st != PARCELPOST_OK) {
        snprintf(result, RESULT, "%s", PP_KINDS[st]);
        return;
    }
    st = parcelpost_@@pp_set_route(post, «parcel, src, dst»);
    if (st == PARCELPOST_OK) st = buy(parcel, carrier, service, label);
    if (st != PARCELPOST_OK) {
        check(parcelpost_@@pp_cancel_parcel(post, «parcel»));
        snprintf(result, RESULT, "%s", PP_KINDS[st]);
        return;
    }
    int64_t price = 0, draft = 0;
    check(parcelpost_@@pp_label_price(post, «label», &price));
    check(ledger_@@lg_new_draft(books, «"ship"», &draft));
    char expense[FIELD + 16];
    snprintf(expense, sizeof expense, "shipping:%s", carrier);
    st = ledger_@@lg_draft_add(books, «draft, expense, price»);
    if (st == LEDGER_OK) st = ledger_@@lg_draft_add(books, «draft, POSTAGE, -price»);
    seq = 0;
    if (st == LEDGER_OK) st = charge(draft, key, &seq);
    if (st != LEDGER_OK || seq == 0) {
        check(ledger_@@lg_draft_discard(books, «draft»));
        void_label(label);
        check(parcelpost_@@pp_cancel_parcel(post, «parcel»));
        snprintf(result, RESULT, "voided %s", st != LEDGER_OK ? LG_KINDS[st] : "retryable");
        return;
    }
    shipped++;
    cost += price;
    snprintf(result, RESULT, "shipped %s %s %" PRId64 " as %" PRId64, parcel, label, price, seq);
}

int main(void) {
    post = parcelpost_connect();
    books = ledger_connect();
    static char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        char word[FIELD], oid[FIELD], src[FIELD], dst[FIELD], carrier[FIELD], service[FIELD];
        long long a = 0, n[4];
        if (sscanf(line, "%63s", word) != 1) continue;
        if (strcmp(word, "account") == 0) {
            sscanf(line, "%*s %63s", account);
        } else if (strcmp(word, "date") == 0) {
            if (sscanf(line, "%*s %lld", &a) == 1) date = a;
        } else if (sscanf(line, "%*s %63s %63s %63s %lld %lld %lld %lld %63s %63s", oid, src, dst, &n[0], &n[1], &n[2],
                          &n[3], carrier, service) == 9) {
            int64_t dims[4] = {n[0], n[1], n[2], n[3]};
            char result[RESULT];
            order(oid, src, dst, dims, carrier, service, result);
            printf("%s: %s\n", oid, result);
        }
    }
    int64_t balance = 0;
    int st = parcelpost_@@pp_balance(post, «account», &balance);
    printf("shipped %" PRId64 " cost %" PRId64 " balance ", shipped, cost);
    if (st == PARCELPOST_OK)
        printf("%" PRId64 "\n", balance);
    else
        printf("%s\n", PP_KINDS[st]);
    parcelpost_disconnect(post);
    ledger_disconnect(books);
    return 0;
}
