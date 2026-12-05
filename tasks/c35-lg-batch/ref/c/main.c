#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define LINES 64
#define CACHE 256

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

typedef struct {
    char key[64], day[16], memo[64];
    char account[LINES][64], amount[LINES][32];
    int n;
} txn;

static ledger_client *client;
static char cached_account[CACHE][64], cached_code[CACHE][LEDGER_TEXT_MAX + 1];
static int ncached;
static char codes[LEDGER_CURRENCIES_MAX][LEDGER_TEXT_MAX + 1];
static int64_t scales[LEDGER_CURRENCIES_MAX];
static int ncodes;

/* Minor units into *out; false if the amount has more decimals than the scale. */
static bool parse_amount(const char *text, int64_t scale, int64_t *out) {
    bool neg = *text == '-';
    if (neg) text++;
    const char *dot = strchr(text, '.');
    const char *frac = dot ? dot + 1 : "";
    if ((int64_t)strlen(frac) > scale) return false;
    int64_t v = strtoll(text, NULL, 10);
    for (int64_t i = 0; i < scale; i++) v = v * 10 + (i < (int64_t)strlen(frac) ? frac[i] - '0' : 0);
    *out = neg ? -v : v;
    return true;
}

/* The account's scale into *scale, asking the library only for what is not cached. */
static int scale_of(const char *account, int64_t *scale) {
    const char *code = NULL;
    for (int i = 0; i < ncached && !code; i++)
        if (strcmp(cached_account[i], account) == 0) code = cached_code[i];
    if (!code) {
        if (ncached == CACHE) exit(1);
        int st = ledger_@@lg_account_currency(client, «account», cached_code[ncached]);
        if (st != LEDGER_OK) return st;
        snprintf(cached_account[ncached], sizeof cached_account[ncached], "%s", account);
        code = cached_code[ncached++];
    }
    for (int i = 0; i < ncodes; i++) {
        if (strcmp(codes[i], code) == 0) {
            *scale = scales[i];
            return LEDGER_OK;
        }
    }
    if (ncodes == LEDGER_CURRENCIES_MAX) exit(1);
    int st = ledger_@@lg_currency_scale(client, «code», &scales[ncodes]);
    if (st != LEDGER_OK) return st;
    snprintf(codes[ncodes], sizeof codes[ncodes], "%s", code);
    *scale = scales[ncodes++];
    return LEDGER_OK;
}

/* Posts one transaction; the line to print after "KEY: " goes to why. Returns 0 posted, 1 failed, 2 skipped. */
static int handle(const txn *t, char *why, size_t size) {
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(client, «t->key», &seq);
    if (st == LEDGER_OK) {
        snprintf(why, size, "exists %" PRId64, seq);
        return 2;
    }
    if (st != LEDGER_NOT_FOUND) {
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    int64_t amounts[LINES];
    for (int i = 0; i < t->n; i++) {
        int64_t scale = 0;
        st = scale_of(t->account[i], &scale);
        if (st != LEDGER_OK) {
            snprintf(why, size, "%s", KINDS[st]);
            return 1;
        }
        if (!parse_amount(t->amount[i], scale, &amounts[i])) {
            snprintf(why, size, "bad amount");
            return 1;
        }
    }
    int64_t draft = 0;
    st = ledger_@@lg_new_draft(client, «t->memo», &draft);
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    for (int i = 0; i < t->n && st == LEDGER_OK; i++) st = ledger_@@lg_draft_add(client, «draft, t->account[i], amounts[i]»);
    if (st == LEDGER_OK) {
        char digits[16] = "";
        size_t k = 0;
        for (const char *p = t->day; *p && k + 1 < sizeof digits; p++)
            if (*p != '-') digits[k++] = *p;
        st = ledger_@@lg_post(client, «draft, t->key, strtoll(digits, NULL, 10)», &seq);
    }
    if (st != LEDGER_OK) {
        if (ledger_@@lg_draft_discard(client, «draft») != LEDGER_OK) exit(1);
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    snprintf(why, size, "posted %" PRId64, seq);
    return 0;
}

int main(void) {
    client = ledger_connect();
    static char line[512];
    txn t;
    memset(&t, 0, sizeof t);
    int counts[3] = {0, 0, 0};
    while (fgets(line, sizeof line, stdin)) {
        char a[64] = "", b[64] = "", c[64] = "", d[64] = "";
        int nf = sscanf(line, "%63s %63s %63s %63s", a, b, c, d);
        if (nf < 1) continue;
        if (strcmp(a, "txn") == 0) {
            memset(&t, 0, sizeof t);
            snprintf(t.key, sizeof t.key, "%s", b);
            snprintf(t.day, sizeof t.day, "%s", c);
            snprintf(t.memo, sizeof t.memo, "%s", d);
        } else if (strcmp(a, "end") == 0) {
            char why[64];
            counts[handle(&t, why, sizeof why)]++;
            printf("%s: %s\n", t.key, why);
        } else if (t.n < LINES) {
            snprintf(t.account[t.n], sizeof t.account[t.n], "%s", a);
            snprintf(t.amount[t.n], sizeof t.amount[t.n], "%s", b);
            t.n++;
        }
    }
    printf("posted %d failed %d skipped %d\n", counts[0], counts[1], counts[2]);
    ledger_disconnect(client);
    return 0;
}
