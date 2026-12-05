#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define CACHE 1024
#define PAGE 100
#define NET 256

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};
static const char RETAINED[] = "equity:retained";

typedef struct {
    char name[LEDGER_TEXT_MAX + 1];
    char type[16];
    char code[LEDGER_TEXT_MAX + 1];
} known;

typedef struct {
    char account[LEDGER_TEXT_MAX + 1];
    int64_t sum;
} net_line;

static ledger_client *client;
static char code[LEDGER_TEXT_MAX + 1];
static int64_t scale;
static known cache[CACHE];
static int ncache;

static void money(int64_t v, char *buf, size_t size) {
    if (scale == 0) {
        snprintf(buf, size, "%" PRId64, v);
        return;
    }
    int64_t unit = 1;
    for (int64_t i = 0; i < scale; i++) unit *= 10;
    int64_t a = v < 0 ? -v : v;
    snprintf(buf, size, "%s%" PRId64 ".%0*" PRId64, v < 0 ? "-" : "", a / unit, (int)scale, a % unit);
}

static int64_t last_day(int64_t period) {
    int64_t y = period / 100, m = period % 100;
    if (m == 2) return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0) ? 29 : 28;
    return m == 4 || m == 6 || m == 9 || m == 11 ? 30 : 31;
}

/* Whether the account's lines go into the closing entry, into *yes; the currency is asked only for income and
   expense accounts. */
static int counts(const char *account, bool *yes) {
    known *k = NULL;
    for (int i = 0; i < ncache && !k; i++)
        if (strcmp(cache[i].name, account) == 0) k = &cache[i];
    if (!k) {
        if (ncache == CACHE) exit(1);
        k = &cache[ncache];
        memset(k, 0, sizeof *k);
        int st = ledger_@@lg_account_type(client, «account», k->type);
        if (st != LEDGER_OK) return st;
        snprintf(k->name, sizeof k->name, "%s", account);
        ncache++;
    }
    *yes = false;
    if (strcmp(k->type, "income") != 0 && strcmp(k->type, "expense") != 0) return LEDGER_OK;
    if (!k->code[0]) {
        int st = ledger_@@lg_account_currency(client, «account», k->code);
        if (st != LEDGER_OK) return st;
    }
    *yes = strcmp(k->code, code) == 0;
    return LEDGER_OK;
}

static int by_name(const void *a, const void *b) {
    return strcmp(((const net_line *)a)->account, ((const net_line *)b)->account);
}

/* The nonzero sums by account, sorted by name, into net; how many into *n. */
static int sums(int64_t period, net_line *net, int *n) {
    *n = 0;
    int64_t page[PAGE], count = 0, after = 0;
    do {
        int st = ledger_@@lg_entries_dated(client, «period * 100 + 1, period * 100 + 31, after, PAGE», page, &count);
        if (st != LEDGER_OK) return st;
        for (int64_t i = 0; i < count; i++) {
            ledger_line lines[LEDGER_LINES_MAX];
            int64_t nl = 0;
            st = ledger_@@lg_entry_lines(client, «page[i]», lines, &nl);
            if (st != LEDGER_OK) return st;
            for (int64_t j = 0; j < nl; j++) {
                bool yes = false;
                st = counts(lines[j].account, &yes);
                if (st != LEDGER_OK) return st;
                if (!yes) continue;
                int at = 0;
                while (at < *n && strcmp(net[at].account, lines[j].account) != 0) at++;
                if (at == *n) {
                    if (*n == NET) exit(1);
                    snprintf(net[at].account, sizeof net[at].account, "%s", lines[j].account);
                    net[at].sum = 0;
                    (*n)++;
                }
                net[at].sum += lines[j].amount;
            }
        }
        if (count > 0) after = page[count - 1];
    } while (count == PAGE);
    int kept = 0;
    for (int i = 0; i < *n; i++)
        if (net[i].sum != 0) net[kept++] = net[i];
    *n = kept;
    qsort(net, (size_t)kept, sizeof *net, by_name);
    return LEDGER_OK;
}

static int post(int64_t period, const char *key, char *msg, size_t size) {
    static net_line net[NET];
    int n = 0;
    int st = sums(period, net, &n);
    if (st != LEDGER_OK) return st;
    if (n == 0) {
        snprintf(msg, size, "no entry");
        return LEDGER_OK;
    }
    int64_t total = 0;
    for (int i = 0; i < n; i++) total += net[i].sum;
    int64_t draft = 0, seq = 0;
    st = ledger_@@lg_new_draft(client, «"closing"», &draft);
    if (st != LEDGER_OK) return st;
    for (int i = 0; i < n && st == LEDGER_OK; i++) st = ledger_@@lg_draft_add(client, «draft, net[i].account, -net[i].sum»);
    if (st == LEDGER_OK && total != 0) st = ledger_@@lg_draft_add(client, «draft, RETAINED, total»);
    if (st == LEDGER_OK) st = ledger_@@lg_post(client, «draft, key, period * 100 + last_day(period)», &seq);
    if (st != LEDGER_OK) {
        if (ledger_@@lg_draft_discard(client, «draft») != LEDGER_OK) exit(1);
        return st;
    }
    char profit[32];
    money(-total, profit, sizeof profit);
    snprintf(msg, size, "entry %" PRId64 " profit %s %s", seq, profit, code);
    return LEDGER_OK;
}

static int close_one(int64_t period, char *msg, size_t size) {
    bool closed = false;
    int st = ledger_@@lg_period_closed(client, «period», &closed);
    if (st != LEDGER_OK) return st;
    if (closed) {
        snprintf(msg, size, "already closed");
        return LEDGER_OK;
    }
    char key[32];
    snprintf(key, sizeof key, "close:%" PRId64, period);
    int64_t seq = 0;
    st = ledger_@@lg_entry_by_key(client, «key», &seq);
    if (st == LEDGER_OK) snprintf(msg, size, "entry %" PRId64 " exists", seq);
    else if (st == LEDGER_NOT_FOUND) st = post(period, key, msg, size);
    if (st != LEDGER_OK) return st;
    return ledger_@@lg_close_period(client, «period»);
}

int main(void) {
    client = ledger_connect();
    int st = ledger_@@lg_account_currency(client, «RETAINED», code);
    if (st == LEDGER_OK) st = ledger_@@lg_currency_scale(client, «code», &scale);
    if (st != LEDGER_OK) {
        printf("%s: %s\n", RETAINED, KINDS[st]);
        ledger_disconnect(client);
        return 0;
    }
    char text[64];
    while (scanf("%63s", text) == 1) {
        char msg[128];
        st = close_one(strtoll(text, NULL, 10), msg, sizeof msg);
        printf("%s: %s\n", text, st == LEDGER_OK ? msg : KINDS[st]);
    }
    ledger_disconnect(client);
    return 0;
}
