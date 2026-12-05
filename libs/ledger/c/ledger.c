/* ledger: double-entry books in integer minor units. See ledger.md. */
#include "ledger.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AMOUNT_MAX ((int64_t)1000000000)
#define RATE_MAX ((int64_t)1000000)
#define SCALE_MAX 4
#define KIND_MAX 9
#define FAULT_MAX 7

typedef struct {
    char code[LEDGER_CODE_MAX + 1];
    int64_t scale;
} currency_t;

typedef struct {
    char base[LEDGER_CODE_MAX + 1], quote[LEDGER_CODE_MAX + 1];
    int64_t num, den;
} rate_t;

typedef struct {
    char name[LEDGER_NAME_MAX + 1];
    char kind[KIND_MAX + 1];
    char currency[LEDGER_CODE_MAX + 1];
    bool closed;
} account_t;

typedef struct {
    int64_t seq, date, reverses;
    char key[LEDGER_KEY_MAX + 1];
    char memo[LEDGER_MEMO_MAX + 1];
    ledger_line lines[LEDGER_LINES_MAX];
    size_t nlines;
} entry_t;

typedef struct {
    int64_t id;
    char memo[LEDGER_MEMO_MAX + 1];
    ledger_line lines[LEDGER_LINES_MAX];
    size_t nlines;
} draft_t;

typedef struct {
    int64_t n;
    char kind[FAULT_MAX + 1];
} fault_t;

/* Every list is kept sorted by its key, so the dump and every listing walk it in order. */
struct ledger_client {
    currency_t currencies[LEDGER_CURRENCIES_MAX];
    size_t ncurrencies;
    rate_t *rates;
    size_t nrates, caprates;
    account_t *accounts;
    size_t naccounts, capaccounts;
    int64_t *periods;
    size_t nperiods, capperiods;
    entry_t *entries;
    size_t nentries, capentries;
    draft_t drafts[LEDGER_DRAFTS_MAX];
    size_t ndrafts;
    fault_t *faults;
    size_t nfaults, capfaults;
    int64_t attempts, next;
    long long calls;
    bool save;
};

static void *grow(void *p, size_t *cap, size_t n, size_t size) {
    if (n < *cap) return p;
    *cap = *cap ? 2 * *cap : 16;
    void *q = realloc(p, *cap * size);
    if (!q) {
        fputs("ledger: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static const char *text_or_empty(const char *s) { return s ? s : ""; }

static void copy(char *dst, size_t size, const char *src) { snprintf(dst, size, "%s", src); }

static bool is_lower(char ch) { return ch >= 'a' && ch <= 'z'; }
static bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }
static bool is_punct(char ch) { return ch == '_' || ch == '.' || ch == ':' || ch == '-'; }

static bool valid_code(const char *s) {
    if (!s || strlen(s) != 3) return false;
    for (int i = 0; i < 3; i++)
        if (s[i] < 'A' || s[i] > 'Z') return false;
    return true;
}

static bool valid_account(const char *s) {
    if (!s) return false;
    size_t n = strlen(s), seg = 0, segs = 1;
    if (n < 1 || n > LEDGER_NAME_MAX) return false;
    for (size_t i = 0; i <= n; i++) {
        char ch = s[i];
        if (ch == ':' || ch == 0) {
            if (seg == 0) return false;
            if (ch == ':' && ++segs > 4) return false;
            seg = 0;
            continue;
        }
        if (seg == 0 ? !is_lower(ch) : !(is_lower(ch) || is_digit(ch) || ch == '_')) return false;
        if (++seg > 16) return false;
    }
    return true;
}

static bool valid_key(const char *s) {
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 1 || n > LEDGER_KEY_MAX || !(is_lower(s[0]) || is_digit(s[0]))) return false;
    for (size_t i = 0; i < n; i++)
        if (!(is_lower(s[i]) || is_digit(s[i]) || is_punct(s[i]))) return false;
    return true;
}

static bool valid_memo(const char *s) {
    if (!s) return false;
    size_t n = strlen(s);
    if (n < 1 || n > LEDGER_MEMO_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if (!(is_lower(s[i]) || is_digit(s[i]) || is_punct(s[i]))) return false;
    return true;
}

static bool valid_date(int64_t d) {
    int64_t y = d / 10000, m = d / 100 % 100, day = d % 100;
    return y >= 1900 && y <= 2999 && m >= 1 && m <= 12 && day >= 1 && day <= 31;
}

static bool valid_period(int64_t p) {
    int64_t y = p / 100, m = p % 100;
    return y >= 1900 && y <= 2999 && m >= 1 && m <= 12;
}

static bool valid_kind(const char *s) {
    static const char *const kinds[] = {"asset", "liability", "equity", "income", "expense"};
    for (size_t i = 0; s && i < 5; i++)
        if (strcmp(s, kinds[i]) == 0) return true;
    return false;
}

static bool valid_limit(int64_t limit) { return limit >= 1 && limit <= LEDGER_PAGE_MAX; }
static bool valid_amount(int64_t a) { return a >= -AMOUNT_MAX && a <= AMOUNT_MAX; }
static bool valid_post_key(const char *key) { return key && (key[0] == 0 || valid_key(key)); }

static bool starts_with(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

/* Whether name is below account: it starts with the account's name and a colon. */
static bool below(const char *name, const char *account) {
    size_t n = strlen(account);
    return strncmp(name, account, n) == 0 && name[n] == ':';
}

static size_t depth_of(const char *name) {
    size_t d = 0;
    for (; *name; name++) d += *name == ':';
    return d;
}

static currency_t *find_currency(ledger_client *c, const char *code) {
    for (size_t i = 0; i < c->ncurrencies; i++)
        if (strcmp(c->currencies[i].code, code) == 0) return &c->currencies[i];
    return NULL;
}

static rate_t *find_rate(ledger_client *c, const char *base, const char *quote) {
    for (size_t i = 0; i < c->nrates; i++)
        if (strcmp(c->rates[i].base, base) == 0 && strcmp(c->rates[i].quote, quote) == 0) return &c->rates[i];
    return NULL;
}

static account_t *find_account(ledger_client *c, const char *name) {
    for (size_t i = 0; i < c->naccounts; i++)
        if (strcmp(c->accounts[i].name, name) == 0) return &c->accounts[i];
    return NULL;
}

static draft_t *find_draft(ledger_client *c, int64_t id) {
    for (size_t i = 0; i < c->ndrafts; i++)
        if (c->drafts[i].id == id) return &c->drafts[i];
    return NULL;
}

static entry_t *find_entry(ledger_client *c, int64_t seq) {
    if (seq < 1 || (uint64_t)seq > c->nentries) return NULL;
    return &c->entries[seq - 1];
}

static bool period_closed(const ledger_client *c, int64_t p) {
    for (size_t i = 0; i < c->nperiods; i++)
        if (c->periods[i] == p) return true;
    return false;
}

static int64_t by_key(const ledger_client *c, const char *key) {
    if (key[0] == 0) return 0;
    for (size_t i = 0; i < c->nentries; i++)
        if (strcmp(c->entries[i].key, key) == 0) return c->entries[i].seq;
    return 0;
}

static int64_t find_reversal(const ledger_client *c, int64_t seq) {
    for (size_t i = 0; i < c->nentries; i++)
        if (c->entries[i].reverses == seq) return c->entries[i].seq;
    return 0;
}

static int64_t sum(const ledger_client *c, int64_t as_of, const char *account, bool rollup) {
    int64_t total = 0;
    for (int64_t i = 0; i < as_of; i++) {
        const entry_t *e = &c->entries[i];
        for (size_t j = 0; j < e->nlines; j++) {
            const char *a = e->lines[j].account;
            if (strcmp(a, account) == 0 || (rollup && below(a, account))) total += e->lines[j].amount;
        }
    }
    return total;
}

static void add_currency(ledger_client *c, const char *code, int64_t scale) {
    size_t i = 0;
    while (i < c->ncurrencies && strcmp(c->currencies[i].code, code) < 0) i++;
    memmove(&c->currencies[i + 1], &c->currencies[i], (c->ncurrencies - i) * sizeof *c->currencies);
    copy(c->currencies[i].code, sizeof c->currencies[i].code, code);
    c->currencies[i].scale = scale;
    c->ncurrencies++;
}

static void store_rate_rec(ledger_client *c, const char *base, const char *quote, int64_t num, int64_t den) {
    rate_t *r = find_rate(c, base, quote);
    if (!r) {
        c->rates = grow(c->rates, &c->caprates, c->nrates, sizeof *c->rates);
        size_t i = 0;
        while (i < c->nrates && (strcmp(c->rates[i].base, base) < 0 ||
                                 (strcmp(c->rates[i].base, base) == 0 && strcmp(c->rates[i].quote, quote) < 0)))
            i++;
        memmove(&c->rates[i + 1], &c->rates[i], (c->nrates - i) * sizeof *c->rates);
        c->nrates++;
        r = &c->rates[i];
        copy(r->base, sizeof r->base, base);
        copy(r->quote, sizeof r->quote, quote);
    }
    r->num = num;
    r->den = den;
}

static void insert_account_rec(ledger_client *c, const char *name, const char *kind, const char *currency, bool closed) {
    c->accounts = grow(c->accounts, &c->capaccounts, c->naccounts, sizeof *c->accounts);
    size_t i = 0;
    while (i < c->naccounts && strcmp(c->accounts[i].name, name) < 0) i++;
    memmove(&c->accounts[i + 1], &c->accounts[i], (c->naccounts - i) * sizeof *c->accounts);
    c->naccounts++;
    account_t *a = &c->accounts[i];
    copy(a->name, sizeof a->name, name);
    copy(a->kind, sizeof a->kind, kind);
    copy(a->currency, sizeof a->currency, currency);
    a->closed = closed;
}

static void add_period(ledger_client *c, int64_t p) {
    c->periods = grow(c->periods, &c->capperiods, c->nperiods, sizeof *c->periods);
    size_t i = 0;
    while (i < c->nperiods && c->periods[i] < p) i++;
    memmove(&c->periods[i + 1], &c->periods[i], (c->nperiods - i) * sizeof *c->periods);
    c->periods[i] = p;
    c->nperiods++;
}

static void drop_period(ledger_client *c, int64_t p) {
    for (size_t i = 0; i < c->nperiods; i++) {
        if (c->periods[i] == p) {
            memmove(&c->periods[i], &c->periods[i + 1], (c->nperiods - i - 1) * sizeof *c->periods);
            c->nperiods--;
            return;
        }
    }
}

static entry_t *add_entry(ledger_client *c) {
    c->entries = grow(c->entries, &c->capentries, c->nentries, sizeof *c->entries);
    entry_t *e = &c->entries[c->nentries++];
    memset(e, 0, sizeof *e);
    return e;
}

static draft_t *add_draft(ledger_client *c, int64_t id, const char *memo) {
    size_t i = 0;
    while (i < c->ndrafts && c->drafts[i].id < id) i++;
    memmove(&c->drafts[i + 1], &c->drafts[i], (c->ndrafts - i) * sizeof *c->drafts);
    c->ndrafts++;
    draft_t *d = &c->drafts[i];
    memset(d, 0, sizeof *d);
    d->id = id;
    copy(d->memo, sizeof d->memo, memo);
    return d;
}

static void free_draft_rec(ledger_client *c, int64_t id) {
    for (size_t i = 0; i < c->ndrafts; i++) {
        if (c->drafts[i].id == id) {
            memmove(&c->drafts[i], &c->drafts[i + 1], (c->ndrafts - i - 1) * sizeof *c->drafts);
            c->ndrafts--;
            return;
        }
    }
}

static void add_fault(ledger_client *c, int64_t n, const char *kind) {
    c->faults = grow(c->faults, &c->capfaults, c->nfaults, sizeof *c->faults);
    size_t i = 0;
    while (i < c->nfaults && c->faults[i].n < n) i++;
    if (i < c->nfaults && c->faults[i].n == n) {
        copy(c->faults[i].kind, sizeof c->faults[i].kind, kind);
        return;
    }
    memmove(&c->faults[i + 1], &c->faults[i], (c->nfaults - i) * sizeof *c->faults);
    c->faults[i].n = n;
    copy(c->faults[i].kind, sizeof c->faults[i].kind, kind);
    c->nfaults++;
}

static const char *fault_at(const ledger_client *c, int64_t n) {
    for (size_t i = 0; i < c->nfaults; i++)
        if (c->faults[i].n == n) return c->faults[i].kind;
    return "";
}

static void dump_lines(FILE *f, const ledger_line *lines, size_t n) {
    for (size_t i = 0; i < n; i++) fprintf(f, "line %s %lld\n", lines[i].account, (long long)lines[i].amount);
}

static void save(ledger_client *c) {
    if (!c->save) return;
    FILE *f = fopen("ledger_state.txt", "w");
    if (!f) return;
    for (size_t i = 0; i < c->ncurrencies; i++)
        fprintf(f, "currency %s %lld\n", c->currencies[i].code, (long long)c->currencies[i].scale);
    for (size_t i = 0; i < c->nrates; i++) {
        const rate_t *r = &c->rates[i];
        fprintf(f, "rate %s %s %lld %lld\n", r->base, r->quote, (long long)r->num, (long long)r->den);
    }
    for (size_t i = 0; i < c->naccounts; i++) {
        const account_t *a = &c->accounts[i];
        fprintf(f, "account %s %s %s %s\n", a->name, a->kind, a->currency, a->closed ? "closed" : "open");
    }
    for (size_t i = 0; i < c->nperiods; i++) fprintf(f, "period %lld\n", (long long)c->periods[i]);
    for (size_t i = 0; i < c->nentries; i++) {
        const entry_t *e = &c->entries[i];
        fprintf(f, "entry %lld %lld %s %s %lld\n", (long long)e->seq, (long long)e->date, e->key[0] ? e->key : "-", e->memo,
                (long long)e->reverses);
        dump_lines(f, e->lines, e->nlines);
    }
    for (size_t i = 0; i < c->ndrafts; i++) {
        fprintf(f, "draft %lld %s\n", (long long)c->drafts[i].id, c->drafts[i].memo);
        dump_lines(f, c->drafts[i].lines, c->drafts[i].nlines);
    }
    for (size_t i = 0; i < c->nfaults; i++) fprintf(f, "fault %lld %s\n", (long long)c->faults[i].n, c->faults[i].kind);
    fprintf(f, "attempts %lld\ncalls %lld\n", (long long)c->attempts, c->calls);
    fclose(f);
}

static int done(ledger_client *c, int status) {
    save(c);
    return status;
}

ledger_client *ledger_connect(void) {
    ledger_client *c = calloc(1, sizeof *c);
    if (!c) exit(70);
    c->save = true;
    c->next = 1;
    FILE *f = fopen("ledger_fixture.txt", "r");
    if (!f) return c;
    char line[512], op[16], a[64], b[64], d[64], e[64], g[64];
    /* Lines attach to the entry or draft most recently read. */
    ledger_line *lines = NULL;
    size_t *nlines = NULL;
    while (fgets(line, sizeof line, f)) {
        a[0] = b[0] = d[0] = e[0] = g[0] = 0;
        if (sscanf(line, "%15s %63s %63s %63s %63s %63s", op, a, b, d, e, g) < 1) continue;
        if (strcmp(op, "currency") == 0 && c->ncurrencies < LEDGER_CURRENCIES_MAX) {
            add_currency(c, a, strtoll(b, NULL, 10));
        } else if (strcmp(op, "rate") == 0) {
            store_rate_rec(c, a, b, strtoll(d, NULL, 10), strtoll(e, NULL, 10));
        } else if (strcmp(op, "account") == 0) {
            insert_account_rec(c, a, b, d, strcmp(e, "closed") == 0);
        } else if (strcmp(op, "period") == 0) {
            add_period(c, strtoll(a, NULL, 10));
        } else if (strcmp(op, "entry") == 0) {
            entry_t *en = add_entry(c);
            en->seq = strtoll(a, NULL, 10);
            en->date = strtoll(b, NULL, 10);
            copy(en->key, sizeof en->key, strcmp(d, "-") == 0 ? "" : d);
            copy(en->memo, sizeof en->memo, e);
            en->reverses = strtoll(g, NULL, 10);
            lines = NULL;
            nlines = &en->nlines;
        } else if (strcmp(op, "draft") == 0 && c->ndrafts < LEDGER_DRAFTS_MAX) {
            draft_t *dr = add_draft(c, strtoll(a, NULL, 10), b);
            lines = dr->lines;
            nlines = &dr->nlines;
        } else if (strcmp(op, "line") == 0 && nlines && *nlines < LEDGER_LINES_MAX) {
            /* Entries may move as the array grows, so an entry's lines are found afresh. */
            ledger_line *dst = lines ? lines : c->entries[c->nentries - 1].lines;
            copy(dst[*nlines].account, sizeof dst[*nlines].account, a);
            dst[*nlines].amount = strtoll(b, NULL, 10);
            ++*nlines;
        } else if (strcmp(op, "fault") == 0) {
            add_fault(c, strtoll(a, NULL, 10), b);
        } else if (strcmp(op, "attempts") == 0) {
            c->attempts = strtoll(a, NULL, 10);
        }
    }
    fclose(f);
    for (size_t i = 0; i < c->ndrafts; i++)
        if (c->drafts[i].id + 1 > c->next) c->next = c->drafts[i].id + 1;
    return c;
}

void ledger_disconnect(ledger_client *c) {
    if (!c) return;
    free(c->rates);
    free(c->accounts);
    free(c->periods);
    free(c->entries);
    free(c->faults);
    free(c);
}

/* The step every write shares: count the attempt, apply any scripted fault,
   then append the entry. A lost reply still commits, so a retry with the same
   key finds the entry. */
static int commit(ledger_client *c, int64_t date, const char *key, const char *memo, int64_t reverses,
                  const ledger_line *lines, size_t n, bool negate, int64_t draft, int64_t *seq) {
    c->attempts++;
    const char *fault = fault_at(c, c->attempts);
    if (strcmp(fault, "fail") == 0) return LEDGER_RETRYABLE;
    ledger_line copied[LEDGER_LINES_MAX];
    memcpy(copied, lines, n * sizeof *lines);
    char memo_copy[LEDGER_MEMO_MAX + 1];
    copy(memo_copy, sizeof memo_copy, memo);
    entry_t *e = add_entry(c);
    e->seq = (int64_t)c->nentries;
    e->date = date;
    e->reverses = reverses;
    copy(e->key, sizeof e->key, key);
    copy(e->memo, sizeof e->memo, memo_copy);
    for (size_t i = 0; i < n; i++) {
        e->lines[i] = copied[i];
        if (negate) e->lines[i].amount = -copied[i].amount;
    }
    e->nlines = n;
    int64_t made = e->seq;
    if (draft) free_draft_rec(c, draft);
    if (strcmp(fault, "lost") == 0) return LEDGER_RETRYABLE;
    *seq = made;
    return LEDGER_OK;
}

static int any_closed(ledger_client *c, const ledger_line *lines, size_t n) {
    for (size_t i = 0; i < n; i++) {
        account_t *a = find_account(c, lines[i].account);
        if (a && a->closed) return LEDGER_CLOSED;
    }
    return LEDGER_OK;
}

int ledger_@@lg_add_currency(ledger_client *c, «const char *code, int64_t scale») {
    c->calls++;
    if (!valid_code(code) || scale < 0 || scale > SCALE_MAX) return done(c, LEDGER_INVALID);
    if (find_currency(c, code) || c->ncurrencies >= LEDGER_CURRENCIES_MAX) return done(c, LEDGER_CONFLICT);
    add_currency(c, code, scale);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_currency_scale(ledger_client *c, «const char *code», int64_t *scale) {
    c->calls++;
    if (!valid_code(code)) return done(c, LEDGER_INVALID);
    currency_t *cur = find_currency(c, code);
    if (!cur) return done(c, LEDGER_NOT_FOUND);
    *scale = cur->scale;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_currencies(ledger_client *c, ledger_name *out, int64_t *count) {
    c->calls++;
    for (size_t i = 0; i < c->ncurrencies; i++) copy(out[i].name, sizeof out[i].name, c->currencies[i].code);
    *count = (int64_t)c->ncurrencies;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_drop_currency(ledger_client *c, «const char *code») {
    c->calls++;
    if (!valid_code(code)) return done(c, LEDGER_INVALID);
    currency_t *cur = find_currency(c, code);
    if (!cur) return done(c, LEDGER_NOT_FOUND);
    for (size_t i = 0; i < c->naccounts; i++)
        if (strcmp(c->accounts[i].currency, code) == 0) return done(c, LEDGER_CONFLICT);
    for (size_t i = 0; i < c->nrates; i++)
        if (strcmp(c->rates[i].base, code) == 0 || strcmp(c->rates[i].quote, code) == 0) return done(c, LEDGER_CONFLICT);
    size_t i = (size_t)(cur - c->currencies);
    memmove(&c->currencies[i], &c->currencies[i + 1], (c->ncurrencies - i - 1) * sizeof *c->currencies);
    c->ncurrencies--;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_set_rate(ledger_client *c, «const char *base, const char *quote, int64_t num, int64_t den») {
    c->calls++;
    if (!valid_code(base) || !valid_code(quote) || strcmp(base, quote) == 0) return done(c, LEDGER_INVALID);
    if (num < 1 || num > RATE_MAX || den < 1 || den > RATE_MAX) return done(c, LEDGER_INVALID);
    if (!find_currency(c, base) || !find_currency(c, quote)) return done(c, LEDGER_NOT_FOUND);
    store_rate_rec(c, base, quote, num, den);
    return done(c, LEDGER_OK);
}

/* Code checks, then both currencies, then the rate itself. */
static int find_rate_rec(ledger_client *c, const char *base, const char *quote, rate_t **out) {
    if (!valid_code(base) || !valid_code(quote)) return LEDGER_INVALID;
    if (!find_currency(c, base) || !find_currency(c, quote)) return LEDGER_NOT_FOUND;
    *out = find_rate(c, base, quote);
    return *out ? LEDGER_OK : LEDGER_NOT_FOUND;
}

int ledger_@@lg_rate(ledger_client *c, «const char *base, const char *quote», int64_t *num, int64_t *den) {
    c->calls++;
    rate_t *r = NULL;
    int st = find_rate_rec(c, base, quote, &r);
    if (st) return done(c, st);
    *num = r->num;
    *den = r->den;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_drop_rate(ledger_client *c, «const char *base, const char *quote») {
    c->calls++;
    rate_t *r = NULL;
    int st = find_rate_rec(c, base, quote, &r);
    if (st) return done(c, st);
    size_t i = (size_t)(r - c->rates);
    memmove(&c->rates[i], &c->rates[i + 1], (c->nrates - i - 1) * sizeof *c->rates);
    c->nrates--;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_convert(ledger_client *c, «const char *base, const char *quote, int64_t amount», int64_t *result) {
    c->calls++;
    if (!valid_code(base) || !valid_code(quote) || !valid_amount(amount)) return done(c, LEDGER_INVALID);
    if (!find_currency(c, base) || !find_currency(c, quote)) return done(c, LEDGER_NOT_FOUND);
    if (strcmp(base, quote) == 0) {
        *result = amount;
        return done(c, LEDGER_OK);
    }
    rate_t *r = find_rate(c, base, quote);
    if (!r) return done(c, LEDGER_NOT_FOUND);
    int64_t p = (amount < 0 ? -amount : amount) * r->num;
    int64_t q = p / r->den, rem = p % r->den;
    if (2 * rem > r->den || (2 * rem == r->den && q % 2 == 1)) q++;
    *result = amount < 0 ? -q : q;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_open_account(ledger_client *c, «const char *name, const char *kind, const char *currency») {
    c->calls++;
    if (!valid_account(name) || !valid_kind(kind) || !valid_code(currency)) return done(c, LEDGER_INVALID);
    if (!find_currency(c, currency)) return done(c, LEDGER_NOT_FOUND);
    char parent[LEDGER_NAME_MAX + 1];
    copy(parent, sizeof parent, name);
    char *colon = strrchr(parent, ':');
    account_t *p = NULL;
    if (colon) {
        *colon = 0;
        p = find_account(c, parent);
        if (!p) return done(c, LEDGER_NOT_FOUND);
    }
    if (find_account(c, name)) return done(c, LEDGER_CONFLICT);
    if (p) {
        if (strcmp(p->kind, kind) != 0 || strcmp(p->currency, currency) != 0) return done(c, LEDGER_CONFLICT);
        if (p->closed) return done(c, LEDGER_CLOSED);
    }
    insert_account_rec(c, name, kind, currency, false);
    return done(c, LEDGER_OK);
}

/* Name check, then existence, as every single-account function begins. */
static int open_account(ledger_client *c, const char *name, account_t **out) {
    if (!valid_account(name)) return LEDGER_INVALID;
    *out = find_account(c, name);
    return *out ? LEDGER_OK : LEDGER_NOT_FOUND;
}

int ledger_@@lg_account_type(ledger_client *c, «const char *name», char *out) {
    c->calls++;
    account_t *a = NULL;
    int st = open_account(c, name, &a);
    if (st) return done(c, st);
    copy(out, LEDGER_TEXT_MAX + 1, a->kind);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_account_currency(ledger_client *c, «const char *name», char *out) {
    c->calls++;
    account_t *a = NULL;
    int st = open_account(c, name, &a);
    if (st) return done(c, st);
    copy(out, LEDGER_TEXT_MAX + 1, a->currency);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_account_exists(ledger_client *c, «const char *name», bool *exists) {
    c->calls++;
    if (!valid_account(name)) return done(c, LEDGER_INVALID);
    *exists = find_account(c, name) != NULL;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_account_closed(ledger_client *c, «const char *name», bool *closed) {
    c->calls++;
    account_t *a = NULL;
    int st = open_account(c, name, &a);
    if (st) return done(c, st);
    *closed = a->closed;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_close_account(ledger_client *c, «const char *name») {
    c->calls++;
    account_t *a = NULL;
    int st = open_account(c, name, &a);
    if (st) return done(c, st);
    if (a->closed) return done(c, LEDGER_CONFLICT);
    if (sum(c, (int64_t)c->nentries, name, false) != 0) return done(c, LEDGER_CONFLICT);
    for (size_t i = 0; i < c->naccounts; i++)
        if (below(c->accounts[i].name, name) && !c->accounts[i].closed) return done(c, LEDGER_CONFLICT);
    a->closed = true;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_reopen_account(ledger_client *c, «const char *name») {
    c->calls++;
    account_t *a = NULL;
    int st = open_account(c, name, &a);
    if (st) return done(c, st);
    if (!a->closed) return done(c, LEDGER_CONFLICT);
    char parent[LEDGER_NAME_MAX + 1];
    copy(parent, sizeof parent, name);
    char *colon = strrchr(parent, ':');
    if (colon) {
        *colon = 0;
        account_t *p = find_account(c, parent);
        if (p && p->closed) return done(c, LEDGER_CLOSED);
    }
    a->closed = false;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_children(ledger_client *c, «const char *parent, const char *after, int64_t limit», ledger_name *out,
                         int64_t *count) {
    c->calls++;
    parent = text_or_empty(parent);
    after = text_or_empty(after);
    bool top = parent[0] == 0;
    if ((!top && !valid_account(parent)) || !valid_limit(limit)) return done(c, LEDGER_INVALID);
    if (!top && !find_account(c, parent)) return done(c, LEDGER_NOT_FOUND);
    size_t depth = top ? 0 : depth_of(parent) + 1;
    int64_t n = 0;
    for (size_t i = 0; i < c->naccounts && n < limit; i++) {
        const char *name = c->accounts[i].name;
        if ((top || below(name, parent)) && depth_of(name) == depth && strcmp(name, after) > 0)
            copy(out[n++].name, sizeof out->name, name);
    }
    *count = n;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_accounts(ledger_client *c, «const char *after, int64_t limit», ledger_name *out, int64_t *count) {
    c->calls++;
    after = text_or_empty(after);
    if (!valid_limit(limit)) return done(c, LEDGER_INVALID);
    int64_t n = 0;
    for (size_t i = 0; i < c->naccounts && n < limit; i++)
        if (strcmp(c->accounts[i].name, after) > 0) copy(out[n++].name, sizeof out->name, c->accounts[i].name);
    *count = n;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_new_draft(ledger_client *c, «const char *memo», int64_t *draft) {
    c->calls++;
    if (!valid_memo(memo)) return done(c, LEDGER_INVALID);
    if (c->ndrafts >= LEDGER_DRAFTS_MAX) return done(c, LEDGER_CONFLICT);
    add_draft(c, c->next, memo);
    *draft = c->next++;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_draft_add(ledger_client *c, «int64_t draft, const char *account, int64_t amount») {
    c->calls++;
    if (!valid_account(account) || !valid_amount(amount) || amount == 0) return done(c, LEDGER_INVALID);
    draft_t *d = find_draft(c, draft);
    account_t *a = find_account(c, account);
    if (!d || !a) return done(c, LEDGER_NOT_FOUND);
    if (a->closed) return done(c, LEDGER_CLOSED);
    for (size_t i = 0; i < d->nlines; i++)
        if (strcmp(d->lines[i].account, account) == 0) return done(c, LEDGER_CONFLICT);
    if (d->nlines >= LEDGER_LINES_MAX) return done(c, LEDGER_CONFLICT);
    copy(d->lines[d->nlines].account, sizeof d->lines->account, account);
    d->lines[d->nlines++].amount = amount;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_draft_remove(ledger_client *c, «int64_t draft, const char *account») {
    c->calls++;
    if (!valid_account(account)) return done(c, LEDGER_INVALID);
    draft_t *d = find_draft(c, draft);
    if (!d) return done(c, LEDGER_NOT_FOUND);
    for (size_t i = 0; i < d->nlines; i++) {
        if (strcmp(d->lines[i].account, account) == 0) {
            memmove(&d->lines[i], &d->lines[i + 1], (d->nlines - i - 1) * sizeof *d->lines);
            d->nlines--;
            return done(c, LEDGER_OK);
        }
    }
    return done(c, LEDGER_NOT_FOUND);
}

int ledger_@@lg_draft_lines(ledger_client *c, «int64_t draft», ledger_line *out, int64_t *count) {
    c->calls++;
    draft_t *d = find_draft(c, draft);
    if (!d) return done(c, LEDGER_NOT_FOUND);
    memcpy(out, d->lines, d->nlines * sizeof *d->lines);
    *count = (int64_t)d->nlines;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_draft_imbalance(ledger_client *c, «int64_t draft, const char *currency», int64_t *sum_out) {
    c->calls++;
    if (!valid_code(currency)) return done(c, LEDGER_INVALID);
    draft_t *d = find_draft(c, draft);
    if (!d || !find_currency(c, currency)) return done(c, LEDGER_NOT_FOUND);
    int64_t total = 0;
    for (size_t i = 0; i < d->nlines; i++) {
        account_t *a = find_account(c, d->lines[i].account);
        if (a && strcmp(a->currency, currency) == 0) total += d->lines[i].amount;
    }
    *sum_out = total;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_draft_discard(ledger_client *c, «int64_t draft») {
    c->calls++;
    if (!find_draft(c, draft)) return done(c, LEDGER_NOT_FOUND);
    free_draft_rec(c, draft);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_drafts(ledger_client *c, int64_t *out, int64_t *count) {
    c->calls++;
    for (size_t i = 0; i < c->ndrafts; i++) out[i] = c->drafts[i].id;
    *count = (int64_t)c->ndrafts;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_post(ledger_client *c, «int64_t draft, const char *key, int64_t date», int64_t *seq) {
    c->calls++;
    if (!valid_post_key(key) || !valid_date(date)) return done(c, LEDGER_INVALID);
    int64_t seen = by_key(c, key);
    if (seen) {
        *seq = seen;
        return done(c, LEDGER_OK);
    }
    draft_t *d = find_draft(c, draft);
    if (!d) return done(c, LEDGER_NOT_FOUND);
    if (period_closed(c, date / 100)) return done(c, LEDGER_CLOSED);
    if (d->nlines < 2) return done(c, LEDGER_INVALID);
    int st = any_closed(c, d->lines, d->nlines);
    if (st) return done(c, st);
    for (size_t i = 0; i < d->nlines; i++) {
        const char *cur = find_account(c, d->lines[i].account)->currency;
        int64_t total = 0;
        for (size_t j = 0; j < d->nlines; j++)
            if (strcmp(find_account(c, d->lines[j].account)->currency, cur) == 0) total += d->lines[j].amount;
        if (total != 0) return done(c, LEDGER_UNBALANCED);
    }
    return done(c, commit(c, date, key, d->memo, 0, d->lines, d->nlines, false, draft, seq));
}

int ledger_@@lg_reverse(ledger_client *c, «int64_t seq, const char *key, int64_t date», int64_t *reversal) {
    c->calls++;
    if (!valid_post_key(key) || !valid_date(date)) return done(c, LEDGER_INVALID);
    int64_t seen = by_key(c, key);
    if (seen) {
        *reversal = seen;
        return done(c, LEDGER_OK);
    }
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    if (date < e->date) return done(c, LEDGER_INVALID);
    if (period_closed(c, date / 100)) return done(c, LEDGER_CLOSED);
    if (find_reversal(c, seq)) return done(c, LEDGER_CONFLICT);
    int st = any_closed(c, e->lines, e->nlines);
    if (st) return done(c, st);
    return done(c, commit(c, date, key, e->memo, seq, e->lines, e->nlines, true, 0, reversal));
}

int ledger_@@lg_entry_by_key(ledger_client *c, «const char *key», int64_t *seq) {
    c->calls++;
    if (!valid_key(key)) return done(c, LEDGER_INVALID);
    int64_t s = by_key(c, key);
    if (!s) return done(c, LEDGER_NOT_FOUND);
    *seq = s;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_date(ledger_client *c, «int64_t seq», int64_t *date) {
    c->calls++;
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    *date = e->date;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_memo(ledger_client *c, «int64_t seq», char *out) {
    c->calls++;
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    copy(out, LEDGER_TEXT_MAX + 1, e->memo);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_key(ledger_client *c, «int64_t seq», char *out) {
    c->calls++;
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    copy(out, LEDGER_TEXT_MAX + 1, e->key);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_lines(ledger_client *c, «int64_t seq», ledger_line *out, int64_t *count) {
    c->calls++;
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    memcpy(out, e->lines, e->nlines * sizeof *e->lines);
    *count = (int64_t)e->nlines;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_reverses(ledger_client *c, «int64_t seq», int64_t *original) {
    c->calls++;
    entry_t *e = find_entry(c, seq);
    if (!e) return done(c, LEDGER_NOT_FOUND);
    *original = e->reverses;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entry_reversed_by(ledger_client *c, «int64_t seq», int64_t *reversal) {
    c->calls++;
    if (!find_entry(c, seq)) return done(c, LEDGER_NOT_FOUND);
    *reversal = find_reversal(c, seq);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_last_seq(ledger_client *c, int64_t *seq) {
    c->calls++;
    *seq = (int64_t)c->nentries;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_entries_dated(ledger_client *c, «int64_t first, int64_t last, int64_t after, int64_t limit», int64_t *out,
                              int64_t *count) {
    c->calls++;
    if (!valid_date(first) || !valid_date(last) || first > last || !valid_limit(limit)) return done(c, LEDGER_INVALID);
    int64_t n = 0;
    for (size_t i = 0; i < c->nentries && n < limit; i++) {
        const entry_t *e = &c->entries[i];
        if (e->seq > after && e->date >= first && e->date <= last) out[n++] = e->seq;
    }
    *count = n;
    return done(c, LEDGER_OK);
}

static int cmp_keyed(const void *a, const void *b) {
    return strcmp(((const ledger_keyed *)a)->key, ((const ledger_keyed *)b)->key);
}

int ledger_@@lg_keys(ledger_client *c, «const char *prefix, const char *after, int64_t limit», ledger_keyed *out,
                     int64_t *count) {
    c->calls++;
    prefix = text_or_empty(prefix);
    after = text_or_empty(after);
    if (!valid_limit(limit)) return done(c, LEDGER_INVALID);
    ledger_keyed *all = malloc((c->nentries + 1) * sizeof *all);
    if (!all) exit(70);
    size_t n = 0;
    for (size_t i = 0; i < c->nentries; i++) {
        const entry_t *e = &c->entries[i];
        if (e->key[0] && starts_with(e->key, prefix) && strcmp(e->key, after) > 0) {
            copy(all[n].key, sizeof all[n].key, e->key);
            all[n++].seq = e->seq;
        }
    }
    qsort(all, n, sizeof *all, cmp_keyed);
    if ((int64_t)n > limit) n = (size_t)limit;
    memcpy(out, all, n * sizeof *all);
    *count = (int64_t)n;
    free(all);
    return done(c, LEDGER_OK);
}

static int balance(ledger_client *c, const char *account, int64_t as_of, bool rollup, int64_t *out) {
    if (!valid_account(account) || as_of < 0 || (uint64_t)as_of > c->nentries) return done(c, LEDGER_INVALID);
    if (!find_account(c, account)) return done(c, LEDGER_NOT_FOUND);
    *out = sum(c, as_of, account, rollup);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_balance(ledger_client *c, «const char *account, int64_t as_of», int64_t *balance_out) {
    c->calls++;
    return balance(c, account, as_of, false, balance_out);
}

int ledger_@@lg_rollup(ledger_client *c, «const char *account, int64_t as_of», int64_t *balance_out) {
    c->calls++;
    return balance(c, account, as_of, true, balance_out);
}

int ledger_@@lg_register(ledger_client *c, «const char *account, int64_t after, int64_t limit», ledger_hit *out,
                         int64_t *count) {
    c->calls++;
    if (!valid_account(account) || !valid_limit(limit)) return done(c, LEDGER_INVALID);
    if (!find_account(c, account)) return done(c, LEDGER_NOT_FOUND);
    int64_t n = 0;
    for (size_t i = 0; i < c->nentries && n < limit; i++) {
        const entry_t *e = &c->entries[i];
        if (e->seq <= after) continue;
        for (size_t j = 0; j < e->nlines && n < limit; j++) {
            if (strcmp(e->lines[j].account, account) == 0) {
                out[n].seq = e->seq;
                out[n++].amount = e->lines[j].amount;
            }
        }
    }
    *count = n;
    return done(c, LEDGER_OK);
}

int ledger_@@lg_close_period(ledger_client *c, «int64_t period») {
    c->calls++;
    if (!valid_period(period)) return done(c, LEDGER_INVALID);
    if (period_closed(c, period)) return done(c, LEDGER_CONFLICT);
    add_period(c, period);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_reopen_period(ledger_client *c, «int64_t period») {
    c->calls++;
    if (!valid_period(period)) return done(c, LEDGER_INVALID);
    if (!period_closed(c, period)) return done(c, LEDGER_CONFLICT);
    drop_period(c, period);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_period_closed(ledger_client *c, «int64_t period», bool *closed) {
    c->calls++;
    if (!valid_period(period)) return done(c, LEDGER_INVALID);
    *closed = period_closed(c, period);
    return done(c, LEDGER_OK);
}

int ledger_@@lg_closed_periods(ledger_client *c, «int64_t after, int64_t limit», int64_t *out, int64_t *count) {
    c->calls++;
    if (!valid_limit(limit)) return done(c, LEDGER_INVALID);
    int64_t n = 0;
    for (size_t i = 0; i < c->nperiods && n < limit; i++)
        if (c->periods[i] > after) out[n++] = c->periods[i];
    *count = n;
    return done(c, LEDGER_OK);
}
