#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define PAGE 100

static const char *const TYPES[] = {"asset", "liability", "equity", "income", "expense"};

static ledger_client *client;
static char codes[LEDGER_CURRENCIES_MAX][LEDGER_TEXT_MAX + 1];
static int64_t scales[LEDGER_CURRENCIES_MAX];
static size_t ncodes;

static void must(int st) {
    if (st != LEDGER_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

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

/* The index of a currency in the scale cache, asking the library the first time. */
static size_t currency_index(const char *code) {
    for (size_t i = 0; i < ncodes; i++)
        if (strcmp(codes[i], code) == 0) return i;
    if (ncodes == LEDGER_CURRENCIES_MAX) exit(1);
    snprintf(codes[ncodes], sizeof codes[ncodes], "%s", code);
    must(ledger_@@lg_currency_scale(client, «code», &scales[ncodes]));
    return ncodes++;
}

/* Every child of parent, in a heap array the caller frees; how many goes to *count. */
static ledger_name *children(const char *parent, int64_t *count) {
    ledger_name *all = NULL;
    int64_t n = 0;
    for (;;) {
        ledger_name *grown = realloc(all, (size_t)(n + PAGE) * sizeof *all);
        if (!grown) {
            free(all);
            exit(1);
        }
        all = grown;
        int64_t got = 0;
        must(ledger_@@lg_children(client, «parent, n ? all[n - 1].name : "", PAGE», all + n, &got));
        n += got;
        if (got < PAGE) break;
    }
    *count = n;
    return all;
}

static int64_t show(const char *name, int depth, size_t cur, int64_t as_of) {
    int64_t total = 0;
    bool closed = false;
    must(ledger_@@lg_rollup(client, «name, as_of», &total));
    must(ledger_@@lg_account_closed(client, «name», &closed));
    char amount[32];
    money(amount, sizeof amount, total, scales[cur]);
    printf("%*s%s %s %s%s\n", 2 * depth, "", name, amount, codes[cur], closed ? " closed" : "");
    int64_t n = 0;
    ledger_name *kids = children(name, &n);
    for (int64_t i = 0; i < n; i++) show(kids[i].name, depth + 1, cur, as_of);
    free(kids);
    return total;
}

/* Prints the tree under name; the status of finding its root comes back. */
static int tree(const char *name, int64_t as_of, size_t *cur, int64_t *total) {
    char code[LEDGER_TEXT_MAX + 1];
    int st = ledger_@@lg_account_currency(client, «name», code);
    if (st != LEDGER_OK) return st;
    *cur = currency_index(code);
    *total = show(name, 0, *cur, as_of);
    return LEDGER_OK;
}

int main(void) {
    client = ledger_connect();
    int64_t last = 0;
    must(ledger_@@lg_last_seq(client, &last));
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        char first[64] = "", root[256] = "";
        int nf = sscanf(line, "%63s %255s", first, root);
        if (nf < 1) continue;
        int64_t as_of = -1;
        if (strcmp(first, "last") == 0) {
            as_of = last;
        } else {
            char *end = NULL;
            long long v = strtoll(first, &end, 10);
            if (*end == 0 && end != first && v >= 0 && v <= last) as_of = (int64_t)v;
        }
        if (as_of < 0) {
            printf("as of %s: invalid\n", first);
            continue;
        }
        printf("as of %" PRId64 "\n", as_of);
        size_t cur = 0;
        int64_t total = 0;
        if (nf == 2) {
            int st = tree(root, as_of, &cur, &total);
            if (st == LEDGER_INVALID) printf("%s: invalid\n", root);
            else if (st == LEDGER_NOT_FOUND) printf("%s: not found\n", root);
            else must(st);
            continue;
        }
        int64_t totals[5][LEDGER_CURRENCIES_MAX];
        bool seen[5][LEDGER_CURRENCIES_MAX];
        memset(totals, 0, sizeof totals);
        memset(seen, 0, sizeof seen);
        int64_t n = 0;
        ledger_name *tops = children("", &n);
        for (int64_t i = 0; i < n; i++) {
            char kind[LEDGER_TEXT_MAX + 1];
            must(ledger_@@lg_account_type(client, «tops[i].name», kind));
            must(tree(tops[i].name, as_of, &cur, &total));
            for (int t = 0; t < 5; t++) {
                if (strcmp(kind, TYPES[t]) == 0) {
                    totals[t][cur] += total;
                    seen[t][cur] = true;
                }
            }
        }
        free(tops);
        for (int t = 0; t < 5; t++) {
            bool done[LEDGER_CURRENCIES_MAX] = {false};
            for (;;) {
                int best = -1;
                for (size_t k = 0; k < ncodes; k++)
                    if (seen[t][k] && !done[k] && (best < 0 || strcmp(codes[k], codes[best]) < 0)) best = (int)k;
                if (best < 0) break;
                done[best] = true;
                char amount[32];
                money(amount, sizeof amount, totals[t][best], scales[best]);
                printf("total %s %s %s\n", TYPES[t], codes[best], amount);
            }
        }
    }
    ledger_disconnect(client);
    return 0;
}
