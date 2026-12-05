#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define CACHE 256

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

static ledger_client *client;
static char cached_account[CACHE][64], cached_code[CACHE][LEDGER_TEXT_MAX + 1];
static int ncached;
static char codes[LEDGER_CURRENCIES_MAX][LEDGER_TEXT_MAX + 1];
static int64_t scales[LEDGER_CURRENCIES_MAX];
static int ncodes;
static char trading[LEDGER_CURRENCIES_MAX][LEDGER_TEXT_MAX + 1];
static int ntrading;

/* Minor units into *out; false if the amount has more decimals than the scale. */
static bool parse_amount(const char *text, int64_t scale, int64_t *out) {
    const char *dot = strchr(text, '.');
    const char *frac = dot ? dot + 1 : "";
    int64_t nfrac = (int64_t)strlen(frac);
    if (nfrac > scale) return false;
    int64_t v = strtoll(text, NULL, 10);
    for (int64_t i = 0; i < scale; i++) v = v * 10 + (i < nfrac ? frac[i] - '0' : 0);
    *out = v;
    return true;
}

static void money(int64_t v, int64_t scale, char *buf, size_t size) {
    if (scale == 0) {
        snprintf(buf, size, "%" PRId64, v);
        return;
    }
    int64_t unit = 1;
    for (int64_t i = 0; i < scale; i++) unit *= 10;
    int64_t a = v < 0 ? -v : v;
    snprintf(buf, size, "%s%" PRId64 ".%0*" PRId64, v < 0 ? "-" : "", a / unit, (int)scale, a % unit);
}

static int64_t scale_for(const char *code) {
    for (int i = 0; i < ncodes; i++)
        if (strcmp(codes[i], code) == 0) return scales[i];
    exit(1);
}

/* The account's currency into *code, asking the library only for what is not cached; also caches its scale. */
static int code_of(const char *account, const char **code) {
    *code = NULL;
    for (int i = 0; i < ncached && !*code; i++)
        if (strcmp(cached_account[i], account) == 0) *code = cached_code[i];
    if (!*code) {
        if (ncached == CACHE) exit(1);
        int st = ledger_@@lg_account_currency(client, «account», cached_code[ncached]);
        if (st != LEDGER_OK) return st;
        snprintf(cached_account[ncached], sizeof cached_account[ncached], "%s", account);
        *code = cached_code[ncached++];
    }
    for (int i = 0; i < ncodes; i++)
        if (strcmp(codes[i], *code) == 0) return LEDGER_OK;
    if (ncodes == LEDGER_CURRENCIES_MAX) exit(1);
    int st = ledger_@@lg_currency_scale(client, «*code», &scales[ncodes]);
    if (st != LEDGER_OK) return st;
    snprintf(codes[ncodes++], sizeof codes[0], "%s", *code);
    return LEDGER_OK;
}

static int trading_account(const char *code, char *name, size_t size) {
    snprintf(name, size, "fx_%s", code);
    for (char *p = name; *p; p++) *p = (char)tolower((unsigned char)*p);
    for (int i = 0; i < ntrading; i++)
        if (strcmp(trading[i], name) == 0) return LEDGER_OK;
    bool exists = false;
    int st = ledger_@@lg_account_exists(client, «name», &exists);
    if (st != LEDGER_OK) return st;
    if (!exists) {
        st = ledger_@@lg_open_account(client, «name, "equity", code»);
        if (st != LEDGER_OK) return st;
    }
    if (ntrading == LEDGER_CURRENCIES_MAX) exit(1);
    snprintf(trading[ntrading++], sizeof trading[0], "%s", name);
    return LEDGER_OK;
}

/* Handles one transfer; the text after "KEY: " goes to why. Returns 0 posted, 1 failed, 2 skipped. */
static int transfer(const char *key, const char *day, const char *src, const char *dst, const char *text, char *why,
                    size_t size) {
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(client, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(why, size, "exists %" PRId64, seq);
        return 2;
    }
    const char *a = NULL, *b = NULL;
    if (st == LEDGER_NOT_FOUND) st = code_of(src, &a);
    if (st == LEDGER_OK) st = code_of(dst, &b);
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    int64_t amount = 0;
    if (!parse_amount(text, scale_for(a), &amount) || amount == 0) {
        snprintf(why, size, "bad amount");
        return 1;
    }
    int64_t got = amount;
    char fa[LEDGER_TEXT_MAX + 1] = "", fb[LEDGER_TEXT_MAX + 1] = "";
    bool cross = strcmp(a, b) != 0;
    if (cross) {
        st = ledger_@@lg_convert(client, «a, b, amount», &got);
        if (st == LEDGER_OK && got == 0) {
            snprintf(why, size, "too small");
            return 1;
        }
        if (st == LEDGER_OK) st = trading_account(a, fa, sizeof fa);
        if (st == LEDGER_OK) st = trading_account(b, fb, sizeof fb);
        if (st != LEDGER_OK) {
            snprintf(why, size, "%s", KINDS[st]);
            return 1;
        }
    }
    int64_t draft = 0;
    st = ledger_@@lg_new_draft(client, «"transfer"», &draft);
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    st = ledger_@@lg_draft_add(client, «draft, src, -amount»);
    if (cross && st == LEDGER_OK) st = ledger_@@lg_draft_add(client, «draft, fa, amount»);
    if (cross && st == LEDGER_OK) st = ledger_@@lg_draft_add(client, «draft, fb, -got»);
    if (st == LEDGER_OK) st = ledger_@@lg_draft_add(client, «draft, dst, got»);
    if (st == LEDGER_OK) {
        char digits[16] = "";
        size_t k = 0;
        for (const char *p = day; *p && k + 1 < sizeof digits; p++)
            if (*p != '-') digits[k++] = *p;
        st = ledger_@@lg_post(client, «draft, key, strtoll(digits, NULL, 10)», &seq);
    }
    if (st != LEDGER_OK) {
        if (ledger_@@lg_draft_discard(client, «draft») != LEDGER_OK) exit(1);
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    char ma[32], mb[32];
    money(amount, scale_for(a), ma, sizeof ma);
    money(got, scale_for(b), mb, sizeof mb);
    snprintf(why, size, "posted %" PRId64 " %s %s -> %s %s", seq, ma, a, mb, b);
    return 0;
}

int main(void) {
    client = ledger_connect();
    static char line[512];
    int counts[3] = {0, 0, 0};
    while (fgets(line, sizeof line, stdin)) {
        char key[64], day[64], src[64], dst[64], text[64];
        if (sscanf(line, "%63s %63s %63s %63s %63s", key, day, src, dst, text) < 5) continue;
        char why[160];
        counts[transfer(key, day, src, dst, text, why, sizeof why)]++;
        printf("%s: %s\n", key, why);
    }
    printf("posted %d failed %d skipped %d\n", counts[0], counts[1], counts[2]);
    ledger_disconnect(client);
    return 0;
}
