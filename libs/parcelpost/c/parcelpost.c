/* parcelpost: a shipping service with a tracking state machine. See parcelpost.md. */
#include "parcelpost.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT PARCELPOST_TEXT_MAX
#define MAX_AMOUNT 1000000000
#define GROW(arr, len, cap)                                         \
    do {                                                            \
        if ((len) == (cap)) {                                       \
            (cap) = (cap) ? 2 * (cap) : 8;                          \
            (arr) = xrealloc((arr), (cap) * sizeof *(arr));         \
        }                                                           \
    } while (0)

static const char *const STATUSES[] = {"created", "labeled", "in_transit", "out_for_delivery",
                                       "delivered", "held", "lost", "cancelled"};
static const char *const SCANS[][3] = {
    {"accept", "labeled", "in_transit"},
    {"arrive", "in_transit", "in_transit"},
    {"depart", "in_transit", "in_transit"},
    {"out", "in_transit", "out_for_delivery"},
    {"miss", "out_for_delivery", "in_transit"},
    {"deliver", "out_for_delivery", "delivered"},
    {"lose", "in_transit", "lost"},
};

typedef struct {
    char cc[TEXT];
    int64_t digits, zone;
} country_t;

typedef struct {
    char name[TEXT];
    bool up;
} carrier_t;

typedef struct {
    char carrier[TEXT], service[TEXT];
    int64_t zone, base, per_kg;
} rate_t;

typedef struct {
    char op[TEXT], account[TEXT];
    int64_t n;
} try_t;

typedef struct {
    char name[TEXT];
    int64_t balance;
    bool closed;
    parcelpost_entry *ledger;
    size_t len, cap;
} account_t;

typedef struct {
    int64_t id;
    char account[TEXT], country[TEXT], postal[TEXT], city[TEXT];
} address_t;

typedef struct {
    int64_t id;
    char account[TEXT], status[TEXT];
    int64_t weight, length, width, height, from, to, origin;
    char prev[TEXT], reason[TEXT];
    parcelpost_pair *events;
    size_t len, cap;
} parcel_t;

typedef struct {
    int64_t id, parcel;
    char carrier[TEXT], service[TEXT];
    int64_t price;
    bool active;
} label_t;

typedef struct {
    int64_t id;
    char account[TEXT];
    int64_t address, day;
    char status[TEXT];
    int64_t *members;
    size_t len, cap;
} pickup_t;

typedef struct {
    int64_t parcel;
    char carrier[TEXT], service[TEXT];
    int64_t price, made, weight;
} quote_t;

struct parcelpost_client {
    bool save;
    int64_t calls, ttl, seq;
    country_t *countries;
    size_t ncountries, ccountries;
    carrier_t *carriers;
    size_t ncarriers, ccarriers;
    rate_t *rates;
    size_t nrates, crates;
    try_t *fails;
    size_t nfails, cfails;
    try_t *tries;
    size_t ntries, ctries;
    account_t *accounts;
    size_t naccounts, caccounts;
    address_t *addresses;
    size_t naddresses, caddresses;
    parcel_t *parcels;
    size_t nparcels, cparcels;
    label_t *labels;
    size_t nlabels, clabels;
    pickup_t *pickups;
    size_t npickups, cpickups;
    quote_t *quotes;
    size_t nquotes, cquotes;
};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("parcelpost: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static void put(char *out, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(out, TEXT, fmt, ap);
    va_end(ap);
}

/* Argument checks */

static bool is_name(const char *s, size_t max, bool extra) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > max) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        bool ok = (ch >= 'a' && ch <= 'z') || (extra && ((ch >= '0' && ch <= '9') || ch == '_'));
        if (!ok) return false;
    }
    return true;
}

static bool is_account(const char *s) {
    return is_name(s, 16, true);
}

static bool is_carrier(const char *s) {
    return is_name(s, 16, false);
}

static bool all_digits(const char *s) {
    for (; *s; s++)
        if (*s < '0' || *s > '9') return false;
    return true;
}

static bool parse_id(const char *s, char letter, int64_t *n) {
    size_t len = s ? strlen(s) : 0;
    if (len < 2 || len > 10 || s[0] != letter || s[1] == '0' || !all_digits(s + 1)) return false;
    *n = strtoll(s + 1, NULL, 10);
    return true;
}

static bool in_range(int64_t v, int64_t lo, int64_t hi) {
    return v >= lo && v <= hi;
}

static bool is_status_filter(const char *s) {
    if (!s) return false;
    if (!*s) return true;
    for (size_t i = 0; i < sizeof STATUSES / sizeof *STATUSES; i++)
        if (strcmp(s, STATUSES[i]) == 0) return true;
    return false;
}

static bool is_size(int64_t weight, int64_t length, int64_t width, int64_t height) {
    return in_range(weight, 1, 70000) && in_range(length, 1, 200) && in_range(width, 1, 200) && in_range(height, 1, 200);
}

/* Lookups */

static account_t *account_of(parcelpost_client *c, const char *name) {
    for (size_t i = 0; i < c->naccounts; i++)
        if (strcmp(c->accounts[i].name, name) == 0) return &c->accounts[i];
    return NULL;
}

static country_t *country_of(parcelpost_client *c, const char *cc) {
    for (size_t i = 0; i < c->ncountries; i++)
        if (strcmp(c->countries[i].cc, cc) == 0) return &c->countries[i];
    return NULL;
}

static carrier_t *carrier_of(parcelpost_client *c, const char *name) {
    for (size_t i = 0; i < c->ncarriers; i++)
        if (strcmp(c->carriers[i].name, name) == 0) return &c->carriers[i];
    return NULL;
}

static rate_t *rate_of(parcelpost_client *c, const char *carrier, const char *service, int64_t zone) {
    for (size_t i = 0; i < c->nrates; i++) {
        rate_t *r = &c->rates[i];
        if (strcmp(r->carrier, carrier) == 0 && strcmp(r->service, service) == 0 && r->zone == zone) return r;
    }
    return NULL;
}

static address_t *address_of(parcelpost_client *c, int64_t id) {
    for (size_t i = 0; i < c->naddresses; i++)
        if (c->addresses[i].id == id) return &c->addresses[i];
    return NULL;
}

static parcel_t *parcel_of(parcelpost_client *c, int64_t id) {
    for (size_t i = 0; i < c->nparcels; i++)
        if (c->parcels[i].id == id) return &c->parcels[i];
    return NULL;
}

static label_t *label_of(parcelpost_client *c, int64_t id) {
    for (size_t i = 0; i < c->nlabels; i++)
        if (c->labels[i].id == id) return &c->labels[i];
    return NULL;
}

static pickup_t *pickup_of(parcelpost_client *c, int64_t id) {
    for (size_t i = 0; i < c->npickups; i++)
        if (c->pickups[i].id == id) return &c->pickups[i];
    return NULL;
}

/* A malformed identifier fails before a missing record, as the API orders its checks. */
static int parcel_arg(parcelpost_client *c, const char *s, parcel_t **out) {
    int64_t n = 0;
    if (!parse_id(s, 'P', &n)) return PARCELPOST_INVALID;
    *out = parcel_of(c, n);
    return *out ? PARCELPOST_OK : PARCELPOST_NOT_FOUND;
}

static int label_arg(parcelpost_client *c, const char *s, label_t **out) {
    int64_t n = 0;
    if (!parse_id(s, 'L', &n)) return PARCELPOST_INVALID;
    *out = label_of(c, n);
    return *out ? PARCELPOST_OK : PARCELPOST_NOT_FOUND;
}

static int pickup_arg(parcelpost_client *c, const char *s, pickup_t **out) {
    int64_t n = 0;
    if (!parse_id(s, 'K', &n)) return PARCELPOST_INVALID;
    *out = pickup_of(c, n);
    return *out ? PARCELPOST_OK : PARCELPOST_NOT_FOUND;
}

static int64_t billable(const parcel_t *p) {
    int64_t volume = (p->length * p->width * p->height + 4) / 5;
    return p->weight > volume ? p->weight : volume;
}

static bool expired(parcelpost_client *c, const quote_t *q) {
    return c->calls - q->made > c->ttl || billable(parcel_of(c, q->parcel)) != q->weight;
}

static int quote_arg(parcelpost_client *c, const char *s, quote_t **out) {
    int64_t n = 0;
    if (!parse_id(s, 'Q', &n)) return PARCELPOST_INVALID;
    if (n > (int64_t)c->nquotes) return PARCELPOST_NOT_FOUND;
    *out = &c->quotes[n - 1];
    return expired(c, *out) ? PARCELPOST_EXPIRED : PARCELPOST_OK;
}

static int64_t zone_of(parcelpost_client *c, int64_t address) {
    return country_of(c, address_of(c, address)->country)->zone;
}

static int validate(parcelpost_client *c, const char *country, const char *postal, const char *city, int64_t *zone) {
    country_t *k = country ? country_of(c, country) : NULL;
    if (!k) return PARCELPOST_BAD_ADDRESS;
    if (!postal || (int64_t)strlen(postal) != k->digits || !all_digits(postal)) return PARCELPOST_BAD_ADDRESS;
    if (!is_name(city, 20, false)) return PARCELPOST_BAD_ADDRESS;
    *zone = k->zone;
    return PARCELPOST_OK;
}

static int64_t open_pickup_of(parcelpost_client *c, int64_t parcel) {
    for (size_t i = 0; i < c->npickups; i++) {
        pickup_t *k = &c->pickups[i];
        if (strcmp(k->status, "open") != 0) continue;
        for (size_t j = 0; j < k->len; j++)
            if (k->members[j] == parcel) return k->id;
    }
    return 0;
}

static int64_t live_label_of(parcelpost_client *c, int64_t parcel) {
    for (size_t i = 0; i < c->nlabels; i++)
        if (c->labels[i].parcel == parcel && c->labels[i].active) return c->labels[i].id;
    return 0;
}

/* Inserting keeps every name-keyed table sorted, which is the order of the dump. */

static int cmp_try(const try_t *a, const char *op, const char *account) {
    int d = strcmp(a->op, op);
    return d ? d : strcmp(a->account, account);
}

static void attempt_count(parcelpost_client *c, const char *op, const char *account, int64_t n) {
    size_t i = 0;
    while (i < c->ntries && cmp_try(&c->tries[i], op, account) < 0) i++;
    if (i < c->ntries && cmp_try(&c->tries[i], op, account) == 0) {
        c->tries[i].n = n;
        return;
    }
    GROW(c->tries, c->ntries, c->ctries);
    memmove(&c->tries[i + 1], &c->tries[i], (c->ntries - i) * sizeof *c->tries);
    c->ntries++;
    snprintf(c->tries[i].op, TEXT, "%s", op);
    snprintf(c->tries[i].account, TEXT, "%s", account);
    c->tries[i].n = n;
}

static void add_fail(parcelpost_client *c, const char *op, const char *account, int64_t n) {
    size_t i = 0;
    for (; i < c->nfails; i++) {
        int d = cmp_try(&c->fails[i], op, account);
        if (d == 0 && c->fails[i].n == n) return;
        if (d > 0 || (d == 0 && c->fails[i].n > n)) break;
    }
    GROW(c->fails, c->nfails, c->cfails);
    memmove(&c->fails[i + 1], &c->fails[i], (c->nfails - i) * sizeof *c->fails);
    c->nfails++;
    snprintf(c->fails[i].op, TEXT, "%s", op);
    snprintf(c->fails[i].account, TEXT, "%s", account);
    c->fails[i].n = n;
}

static bool failing(parcelpost_client *c, const char *op, const char *account, int64_t n) {
    for (size_t i = 0; i < c->nfails; i++)
        if (cmp_try(&c->fails[i], op, account) == 0 && c->fails[i].n == n) return true;
    return false;
}

static int attempt(parcelpost_client *c, const char *op, const char *account) {
    int64_t n = 1;
    for (size_t i = 0; i < c->ntries; i++)
        if (cmp_try(&c->tries[i], op, account) == 0) n = c->tries[i].n + 1;
    attempt_count(c, op, account, n);
    return failing(c, op, account, n) ? PARCELPOST_RETRYABLE : PARCELPOST_OK;
}

static account_t *add_account(parcelpost_client *c, const char *name) {
    size_t i = 0;
    while (i < c->naccounts && strcmp(c->accounts[i].name, name) < 0) i++;
    GROW(c->accounts, c->naccounts, c->caccounts);
    memmove(&c->accounts[i + 1], &c->accounts[i], (c->naccounts - i) * sizeof *c->accounts);
    c->naccounts++;
    account_t *a = &c->accounts[i];
    memset(a, 0, sizeof *a);
    snprintf(a->name, TEXT, "%s", name);
    return a;
}

static void add_entry(account_t *a, int64_t amount, const char *memo) {
    GROW(a->ledger, a->len, a->cap);
    a->ledger[a->len].amount = amount;
    snprintf(a->ledger[a->len].memo, TEXT, "%s", memo);
    a->len++;
}

static void add_country(parcelpost_client *c, const char *cc, int64_t digits, int64_t zone) {
    size_t i = 0;
    while (i < c->ncountries && strcmp(c->countries[i].cc, cc) < 0) i++;
    if (i == c->ncountries || strcmp(c->countries[i].cc, cc) != 0) {
        GROW(c->countries, c->ncountries, c->ccountries);
        memmove(&c->countries[i + 1], &c->countries[i], (c->ncountries - i) * sizeof *c->countries);
        c->ncountries++;
        snprintf(c->countries[i].cc, TEXT, "%s", cc);
    }
    c->countries[i].digits = digits;
    c->countries[i].zone = zone;
}

static void add_carrier(parcelpost_client *c, const char *name, bool up) {
    size_t i = 0;
    while (i < c->ncarriers && strcmp(c->carriers[i].name, name) < 0) i++;
    if (i == c->ncarriers || strcmp(c->carriers[i].name, name) != 0) {
        GROW(c->carriers, c->ncarriers, c->ccarriers);
        memmove(&c->carriers[i + 1], &c->carriers[i], (c->ncarriers - i) * sizeof *c->carriers);
        c->ncarriers++;
        snprintf(c->carriers[i].name, TEXT, "%s", name);
    }
    c->carriers[i].up = up;
}

static int cmp_rate(const rate_t *r, const char *carrier, const char *service, int64_t zone) {
    int d = strcmp(r->carrier, carrier);
    if (!d) d = strcmp(r->service, service);
    if (!d) d = (r->zone > zone) - (r->zone < zone);
    return d;
}

static void add_rate(parcelpost_client *c, const char *carrier, const char *service, int64_t zone, int64_t base,
                     int64_t per_kg) {
    size_t i = 0;
    while (i < c->nrates && cmp_rate(&c->rates[i], carrier, service, zone) < 0) i++;
    if (i == c->nrates || cmp_rate(&c->rates[i], carrier, service, zone) != 0) {
        GROW(c->rates, c->nrates, c->crates);
        memmove(&c->rates[i + 1], &c->rates[i], (c->nrates - i) * sizeof *c->rates);
        c->nrates++;
        snprintf(c->rates[i].carrier, TEXT, "%s", carrier);
        snprintf(c->rates[i].service, TEXT, "%s", service);
        c->rates[i].zone = zone;
    }
    c->rates[i].base = base;
    c->rates[i].per_kg = per_kg;
}

/* Records keyed by number are appended in increasing id order, which is the order of the dump. */

static address_t *add_address_rec(parcelpost_client *c, int64_t id) {
    GROW(c->addresses, c->naddresses, c->caddresses);
    address_t *a = &c->addresses[c->naddresses++];
    memset(a, 0, sizeof *a);
    a->id = id;
    return a;
}

static parcel_t *add_parcel_rec(parcelpost_client *c, int64_t id) {
    GROW(c->parcels, c->nparcels, c->cparcels);
    parcel_t *p = &c->parcels[c->nparcels++];
    memset(p, 0, sizeof *p);
    p->id = id;
    put(p->prev, "-");
    put(p->reason, "-");
    return p;
}

static void add_event(parcel_t *p, const char *code, const char *place) {
    GROW(p->events, p->len, p->cap);
    put(p->events[p->len].first, "%s", code);
    put(p->events[p->len].second, "%s", place);
    p->len++;
}

static label_t *add_label_rec(parcelpost_client *c, int64_t id) {
    GROW(c->labels, c->nlabels, c->clabels);
    label_t *l = &c->labels[c->nlabels++];
    memset(l, 0, sizeof *l);
    l->id = id;
    return l;
}

static pickup_t *add_pickup_rec(parcelpost_client *c, int64_t id) {
    GROW(c->pickups, c->npickups, c->cpickups);
    pickup_t *k = &c->pickups[c->npickups++];
    memset(k, 0, sizeof *k);
    k->id = id;
    return k;
}

static void add_member(pickup_t *k, int64_t parcel) {
    GROW(k->members, k->len, k->cap);
    k->members[k->len++] = parcel;
}

static int cmp_address(const void *a, const void *b) {
    int64_t x = ((const address_t *)a)->id, y = ((const address_t *)b)->id;
    return (x > y) - (x < y);
}

static int cmp_parcel(const void *a, const void *b) {
    int64_t x = ((const parcel_t *)a)->id, y = ((const parcel_t *)b)->id;
    return (x > y) - (x < y);
}

static int cmp_label(const void *a, const void *b) {
    int64_t x = ((const label_t *)a)->id, y = ((const label_t *)b)->id;
    return (x > y) - (x < y);
}

static int cmp_pickup(const void *a, const void *b) {
    int64_t x = ((const pickup_t *)a)->id, y = ((const pickup_t *)b)->id;
    return (x > y) - (x < y);
}

static int64_t new_id(parcelpost_client *c) {
    return ++c->seq;
}

static void ref(char *out, char letter, int64_t n) {
    if (n) put(out, "%c%lld", letter, (long long)n);
    else put(out, "-");
}

static int64_t num(const char *s) {
    return s[0] && strcmp(s, "-") != 0 ? strtoll(s + 1, NULL, 10) : 0;
}

static void save(parcelpost_client *c) {
    if (!c->save) return;
    FILE *f = fopen("parcelpost_state.txt", "w");
    if (!f) return;
    fprintf(f, "ttl %lld\nseq %lld\n", (long long)c->ttl, (long long)c->seq);
    for (size_t i = 0; i < c->ncountries; i++)
        fprintf(f, "country %s %lld %lld\n", c->countries[i].cc, (long long)c->countries[i].digits,
                (long long)c->countries[i].zone);
    for (size_t i = 0; i < c->ncarriers; i++)
        fprintf(f, "carrier %s %s\n", c->carriers[i].name, c->carriers[i].up ? "up" : "down");
    for (size_t i = 0; i < c->nrates; i++) {
        const rate_t *r = &c->rates[i];
        fprintf(f, "rate %s %s %lld %lld %lld\n", r->carrier, r->service, (long long)r->zone, (long long)r->base,
                (long long)r->per_kg);
    }
    for (size_t i = 0; i < c->nfails; i++)
        fprintf(f, "fail %s %s %lld\n", c->fails[i].op, c->fails[i].account, (long long)c->fails[i].n);
    for (size_t i = 0; i < c->ntries; i++)
        fprintf(f, "tries %s %s %lld\n", c->tries[i].op, c->tries[i].account, (long long)c->tries[i].n);
    for (size_t i = 0; i < c->naccounts; i++) {
        const account_t *a = &c->accounts[i];
        fprintf(f, "account %s %lld %s\n", a->name, (long long)a->balance, a->closed ? "closed" : "open");
        for (size_t j = 0; j < a->len; j++) fprintf(f, "ledger %lld %s\n", (long long)a->ledger[j].amount, a->ledger[j].memo);
    }
    for (size_t i = 0; i < c->naddresses; i++) {
        const address_t *a = &c->addresses[i];
        fprintf(f, "address A%lld %s %s %s %s\n", (long long)a->id, a->account, a->country, a->postal, a->city);
    }
    for (size_t i = 0; i < c->nparcels; i++) {
        const parcel_t *p = &c->parcels[i];
        char from[TEXT], to[TEXT], origin[TEXT];
        ref(from, 'A', p->from);
        ref(to, 'A', p->to);
        ref(origin, 'P', p->origin);
        fprintf(f, "parcel P%lld %s %s %lld %lld %lld %lld %s %s %s %s %s\n", (long long)p->id, p->account, p->status,
                (long long)p->weight, (long long)p->length, (long long)p->width, (long long)p->height, from, to, origin,
                p->prev, p->reason);
        for (size_t j = 0; j < p->len; j++) fprintf(f, "event %s %s\n", p->events[j].first, p->events[j].second);
    }
    for (size_t i = 0; i < c->nlabels; i++) {
        const label_t *l = &c->labels[i];
        fprintf(f, "label L%lld P%lld %s %s %lld %s\n", (long long)l->id, (long long)l->parcel, l->carrier, l->service,
                (long long)l->price, l->active ? "active" : "void");
    }
    for (size_t i = 0; i < c->npickups; i++) {
        const pickup_t *k = &c->pickups[i];
        fprintf(f, "pickup K%lld %s A%lld %lld %s\n", (long long)k->id, k->account, (long long)k->address,
                (long long)k->day, k->status);
        for (size_t j = 0; j < k->len; j++) fprintf(f, "member P%lld\n", (long long)k->members[j]);
    }
    fprintf(f, "calls %lld\n", (long long)c->calls);
    fclose(f);
}

static int done(parcelpost_client *c, int status) {
    save(c);
    return status;
}

#define FIELDS 16

parcelpost_client *parcelpost_connect(void) {
    parcelpost_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->save = true;
    c->ttl = 5;
    FILE *f = fopen("parcelpost_fixture.txt", "r");
    if (!f) return c;
    char line[1024];
    char *fl[FIELDS];
    account_t *acct = NULL;
    int64_t parcel = 0, pickup = 0;
    while (fgets(line, sizeof line, f)) {
        int n = 0;
        for (char *t = strtok(line, " \t\r\n"); t && n < FIELDS; t = strtok(NULL, " \t\r\n")) fl[n++] = t;
        if (n == 0) continue;
        const char *op = fl[0];
        if (strcmp(op, "ttl") == 0 && n >= 2) {
            c->ttl = strtoll(fl[1], NULL, 10);
        } else if (strcmp(op, "seq") == 0 && n >= 2) {
            c->seq = strtoll(fl[1], NULL, 10);
        } else if (strcmp(op, "country") == 0 && n >= 4) {
            add_country(c, fl[1], strtoll(fl[2], NULL, 10), strtoll(fl[3], NULL, 10));
        } else if (strcmp(op, "carrier") == 0 && n >= 3) {
            add_carrier(c, fl[1], strcmp(fl[2], "up") == 0);
        } else if (strcmp(op, "rate") == 0 && n >= 6) {
            add_rate(c, fl[1], fl[2], strtoll(fl[3], NULL, 10), strtoll(fl[4], NULL, 10), strtoll(fl[5], NULL, 10));
        } else if (strcmp(op, "fail") == 0 && n >= 4) {
            add_fail(c, fl[1], fl[2], strtoll(fl[3], NULL, 10));
        } else if (strcmp(op, "tries") == 0 && n >= 4) {
            attempt_count(c, fl[1], fl[2], strtoll(fl[3], NULL, 10));
        } else if (strcmp(op, "account") == 0 && n >= 4) {
            acct = account_of(c, fl[1]);
            if (!acct) acct = add_account(c, fl[1]);
            acct->balance = strtoll(fl[2], NULL, 10);
            acct->closed = strcmp(fl[3], "closed") == 0;
            acct->len = 0;
        } else if (strcmp(op, "ledger") == 0 && n >= 3 && acct) {
            add_entry(acct, strtoll(fl[1], NULL, 10), fl[2]);
        } else if (strcmp(op, "address") == 0 && n >= 6) {
            address_t *a = add_address_rec(c, num(fl[1]));
            put(a->account, "%s", fl[2]);
            put(a->country, "%s", fl[3]);
            put(a->postal, "%s", fl[4]);
            put(a->city, "%s", fl[5]);
        } else if (strcmp(op, "parcel") == 0 && n >= 13) {
            parcel_t *p = add_parcel_rec(c, num(fl[1]));
            parcel = p->id;
            put(p->account, "%s", fl[2]);
            put(p->status, "%s", fl[3]);
            p->weight = strtoll(fl[4], NULL, 10);
            p->length = strtoll(fl[5], NULL, 10);
            p->width = strtoll(fl[6], NULL, 10);
            p->height = strtoll(fl[7], NULL, 10);
            p->from = num(fl[8]);
            p->to = num(fl[9]);
            p->origin = num(fl[10]);
            put(p->prev, "%s", fl[11]);
            put(p->reason, "%s", fl[12]);
        } else if (strcmp(op, "event") == 0 && n >= 3 && parcel) {
            add_event(parcel_of(c, parcel), fl[1], fl[2]);
        } else if (strcmp(op, "label") == 0 && n >= 7) {
            label_t *l = add_label_rec(c, num(fl[1]));
            l->parcel = num(fl[2]);
            put(l->carrier, "%s", fl[3]);
            put(l->service, "%s", fl[4]);
            l->price = strtoll(fl[5], NULL, 10);
            l->active = strcmp(fl[6], "active") == 0;
        } else if (strcmp(op, "pickup") == 0 && n >= 6) {
            pickup_t *k = add_pickup_rec(c, num(fl[1]));
            pickup = k->id;
            put(k->account, "%s", fl[2]);
            k->address = num(fl[3]);
            k->day = strtoll(fl[4], NULL, 10);
            put(k->status, "%s", fl[5]);
        } else if (strcmp(op, "member") == 0 && n >= 2 && pickup) {
            add_member(pickup_of(c, pickup), num(fl[1]));
        }
    }
    fclose(f);
    if (c->naddresses) qsort(c->addresses, c->naddresses, sizeof *c->addresses, cmp_address);
    if (c->nparcels) qsort(c->parcels, c->nparcels, sizeof *c->parcels, cmp_parcel);
    if (c->nlabels) qsort(c->labels, c->nlabels, sizeof *c->labels, cmp_label);
    if (c->npickups) qsort(c->pickups, c->npickups, sizeof *c->pickups, cmp_pickup);
    return c;
}

void parcelpost_disconnect(parcelpost_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->naccounts; i++) free(c->accounts[i].ledger);
    for (size_t i = 0; i < c->nparcels; i++) free(c->parcels[i].events);
    for (size_t i = 0; i < c->npickups; i++) free(c->pickups[i].members);
    free(c->countries);
    free(c->carriers);
    free(c->rates);
    free(c->fails);
    free(c->tries);
    free(c->accounts);
    free(c->addresses);
    free(c->parcels);
    free(c->labels);
    free(c->pickups);
    free(c->quotes);
    free(c);
}

/* Accounts */

int parcelpost_@@pp_open_account(parcelpost_client *c, «const char *account») {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    if (account_of(c, account)) return done(c, PARCELPOST_CONFLICT);
    add_account(c, account);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_close_account(parcelpost_client *c, «const char *account») {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed || a->balance != 0) return done(c, PARCELPOST_CONFLICT);
    a->closed = true;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_balance(parcelpost_client *c, «const char *account», int64_t *balance) {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    *balance = a->balance;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_account_status(parcelpost_client *c, «const char *account», char *status) {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    put(status, "%s", a->closed ? "closed" : "open");
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_deposit(parcelpost_client *c, «const char *account, int64_t amount», int64_t *balance) {
    c->calls++;
    if (!is_account(account) || !in_range(amount, 1, MAX_AMOUNT)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed) return done(c, PARCELPOST_DENIED);
    a->balance += amount;
    add_entry(a, amount, "deposit");
    *balance = a->balance;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_withdraw(parcelpost_client *c, «const char *account, int64_t amount», int64_t *balance) {
    c->calls++;
    if (!is_account(account) || !in_range(amount, 1, MAX_AMOUNT)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed) return done(c, PARCELPOST_DENIED);
    if (a->balance < amount) return done(c, PARCELPOST_INSUFFICIENT);
    a->balance -= amount;
    add_entry(a, -amount, "withdraw");
    *balance = a->balance;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_accounts(parcelpost_client *c, «const char *after, int64_t limit», parcelpost_text *out, int64_t *count) {
    c->calls++;
    if (!after || !in_range(limit, 1, 50)) return done(c, PARCELPOST_INVALID);
    int64_t k = 0;
    for (size_t i = 0; i < c->naccounts && k < limit; i++)
        if (strcmp(c->accounts[i].name, after) > 0) put(out[k++].text, "%s", c->accounts[i].name);
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_ledger(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_entry *out,
                         int64_t *count) {
    c->calls++;
    if (!is_account(account) || offset < 0 || !in_range(limit, 1, 50)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    int64_t k = 0;
    for (; k < limit && offset < (int64_t)a->len - k; k++) out[k] = a->ledger[offset + k];
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_ledger_size(parcelpost_client *c, «const char *account», int64_t *count) {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    *count = (int64_t)a->len;
    return done(c, PARCELPOST_OK);
}

/* Addresses */

int parcelpost_@@pp_add_address(parcelpost_client *c, «const char *account, const char *country, const char *postal, const char *city»,
                              char *address) {
    c->calls++;
    if (!is_account(account)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed) return done(c, PARCELPOST_DENIED);
    int64_t zone = 0;
    int st = validate(c, country, postal, city, &zone);
    if (st) return done(c, st);
    address_t *r = add_address_rec(c, new_id(c));
    put(r->account, "%s", account);
    put(r->country, "%s", country);
    put(r->postal, "%s", postal);
    put(r->city, "%s", city);
    put(address, "A%lld", (long long)r->id);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_check_address(parcelpost_client *c, «const char *country, const char *postal, const char *city», int64_t *zone) {
    c->calls++;
    return done(c, validate(c, country, postal, city, zone));
}

int parcelpost_@@pp_address_zone(parcelpost_client *c, «const char *address», int64_t *zone) {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(address, 'A', &n)) return done(c, PARCELPOST_INVALID);
    if (!address_of(c, n)) return done(c, PARCELPOST_NOT_FOUND);
    *zone = zone_of(c, n);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_address_owner(parcelpost_client *c, «const char *address», char *account) {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(address, 'A', &n)) return done(c, PARCELPOST_INVALID);
    address_t *a = address_of(c, n);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    put(account, "%s", a->account);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_addresses(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_text *out,
                                 int64_t *count) {
    c->calls++;
    if (!is_account(account) || offset < 0 || !in_range(limit, 1, 50)) return done(c, PARCELPOST_INVALID);
    if (!account_of(c, account)) return done(c, PARCELPOST_NOT_FOUND);
    int64_t seen = 0, k = 0;
    for (size_t i = 0; i < c->naddresses && k < limit; i++) {
        if (strcmp(c->addresses[i].account, account) != 0) continue;
        if (seen++ >= offset) put(out[k++].text, "A%lld", (long long)c->addresses[i].id);
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_remove_address(parcelpost_client *c, «const char *address») {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(address, 'A', &n)) return done(c, PARCELPOST_INVALID);
    address_t *a = address_of(c, n);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    for (size_t i = 0; i < c->nparcels; i++) {
        const parcel_t *p = &c->parcels[i];
        if (strcmp(p->status, "cancelled") != 0 && (p->from == n || p->to == n)) return done(c, PARCELPOST_CONFLICT);
    }
    for (size_t i = 0; i < c->npickups; i++)
        if (strcmp(c->pickups[i].status, "open") == 0 && c->pickups[i].address == n) return done(c, PARCELPOST_CONFLICT);
    size_t i = (size_t)(a - c->addresses);
    memmove(a, a + 1, (c->naddresses - i - 1) * sizeof *a);
    c->naddresses--;
    return done(c, PARCELPOST_OK);
}

/* Parcels */

int parcelpost_@@pp_create_parcel(parcelpost_client *c, «const char *account, int64_t weight, int64_t length, int64_t width, int64_t height»,
                                char *parcel) {
    c->calls++;
    if (!is_account(account) || !is_size(weight, length, width, height)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    if (!a) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed) return done(c, PARCELPOST_DENIED);
    parcel_t *p = add_parcel_rec(c, new_id(c));
    put(p->account, "%s", account);
    put(p->status, "created");
    p->weight = weight;
    p->length = length;
    p->width = width;
    p->height = height;
    add_event(p, "create", "-");
    put(parcel, "P%lld", (long long)p->id);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_set_route(parcelpost_client *c, «const char *parcel, const char *from, const char *to») {
    c->calls++;
    int64_t n = 0, a = 0, b = 0;
    if (!parse_id(parcel, 'P', &n) || !parse_id(from, 'A', &a) || !parse_id(to, 'A', &b)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    address_t *src = address_of(c, a), *dst = address_of(c, b);
    if (!p || !src || !dst) return done(c, PARCELPOST_NOT_FOUND);
    if (strcmp(p->status, "created") != 0) return done(c, PARCELPOST_CONFLICT);
    if (strcmp(src->account, p->account) != 0 || strcmp(dst->account, p->account) != 0) return done(c, PARCELPOST_DENIED);
    if (a == b) return done(c, PARCELPOST_BAD_ADDRESS);
    p->from = a;
    p->to = b;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_status(parcelpost_client *c, «const char *parcel», char *status) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    put(status, "%s", p->status);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_owner(parcelpost_client *c, «const char *parcel», char *account) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    put(account, "%s", p->account);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_route(parcelpost_client *c, «const char *parcel», parcelpost_pair *route) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    if (!p->from) return done(c, PARCELPOST_CONFLICT);
    put(route->first, "A%lld", (long long)p->from);
    put(route->second, "A%lld", (long long)p->to);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_weight(parcelpost_client *c, «const char *parcel», int64_t *weight) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    *weight = p->weight;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_billable_weight(parcelpost_client *c, «const char *parcel», int64_t *weight) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    *weight = billable(p);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_resize_parcel(parcelpost_client *c, «const char *parcel, int64_t weight, int64_t length, int64_t width, int64_t height») {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(parcel, 'P', &n) || !is_size(weight, length, width, height)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    if (!p) return done(c, PARCELPOST_NOT_FOUND);
    if (strcmp(p->status, "created") != 0) return done(c, PARCELPOST_CONFLICT);
    p->weight = weight;
    p->length = length;
    p->width = width;
    p->height = height;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_cancel_parcel(parcelpost_client *c, «const char *parcel») {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    if (strcmp(p->status, "created") != 0) return done(c, PARCELPOST_CONFLICT);
    put(p->status, "cancelled");
    add_event(p, "cancel", "-");
    return done(c, PARCELPOST_OK);
}

static bool listed(const parcel_t *p, const char *account, const char *status) {
    return strcmp(p->account, account) == 0 && (!*status || strcmp(p->status, status) == 0);
}

int parcelpost_@@pp_list_parcels(parcelpost_client *c, «const char *account, const char *status, int64_t offset, int64_t limit»,
                               parcelpost_text *out, int64_t *count) {
    c->calls++;
    if (!is_account(account) || !is_status_filter(status) || offset < 0 || !in_range(limit, 1, 50))
        return done(c, PARCELPOST_INVALID);
    if (!account_of(c, account)) return done(c, PARCELPOST_NOT_FOUND);
    int64_t seen = 0, k = 0;
    for (size_t i = 0; i < c->nparcels && k < limit; i++) {
        if (!listed(&c->parcels[i], account, status)) continue;
        if (seen++ >= offset) put(out[k++].text, "P%lld", (long long)c->parcels[i].id);
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_count_parcels(parcelpost_client *c, «const char *account, const char *status», int64_t *count) {
    c->calls++;
    if (!is_account(account) || !is_status_filter(status)) return done(c, PARCELPOST_INVALID);
    if (!account_of(c, account)) return done(c, PARCELPOST_NOT_FOUND);
    int64_t k = 0;
    for (size_t i = 0; i < c->nparcels; i++)
        if (listed(&c->parcels[i], account, status)) k++;
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_label(parcelpost_client *c, «const char *parcel», char *label) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    int64_t l = live_label_of(c, p->id);
    if (!l) return done(c, PARCELPOST_NOT_FOUND);
    put(label, "L%lld", (long long)l);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_parcel_pickup(parcelpost_client *c, «const char *parcel», char *pickup) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    int64_t k = open_pickup_of(c, p->id);
    if (!k) return done(c, PARCELPOST_NOT_FOUND);
    put(pickup, "K%lld", (long long)k);
    return done(c, PARCELPOST_OK);
}

/* Carriers and quotes */

int parcelpost_@@pp_list_carriers(parcelpost_client *c, parcelpost_text *out, int64_t cap, int64_t *count) {
    c->calls++;
    for (size_t i = 0; i < c->ncarriers; i++)
        if ((int64_t)i < cap) put(out[i].text, "%s", c->carriers[i].name);
    *count = (int64_t)c->ncarriers;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_carrier_up(parcelpost_client *c, «const char *carrier», bool *up) {
    c->calls++;
    if (!is_carrier(carrier)) return done(c, PARCELPOST_INVALID);
    carrier_t *k = carrier_of(c, carrier);
    if (!k) return done(c, PARCELPOST_NOT_FOUND);
    *up = k->up;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_services(parcelpost_client *c, «const char *carrier», parcelpost_text *out, int64_t cap, int64_t *count) {
    c->calls++;
    if (!is_carrier(carrier)) return done(c, PARCELPOST_INVALID);
    if (!carrier_of(c, carrier)) return done(c, PARCELPOST_NOT_FOUND);
    int64_t k = 0;
    const char *last = NULL;
    for (size_t i = 0; i < c->nrates; i++) {
        const rate_t *r = &c->rates[i];
        if (strcmp(r->carrier, carrier) != 0 || (last && strcmp(last, r->service) == 0)) continue;
        if (k < cap) put(out[k].text, "%s", r->service);
        k++;
        last = r->service;
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_get_quote(parcelpost_client *c, «const char *parcel, const char *carrier, const char *service», char *quote) {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(parcel, 'P', &n) || !is_carrier(carrier) || !is_carrier(service)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    carrier_t *k = carrier_of(c, carrier);
    if (!p || !k) return done(c, PARCELPOST_NOT_FOUND);
    if (strcmp(p->status, "created") != 0 || !p->from) return done(c, PARCELPOST_CONFLICT);
    if (!k->up) return done(c, PARCELPOST_UNAVAILABLE);
    int64_t za = zone_of(c, p->from), zb = zone_of(c, p->to);
    int64_t zone = 1 + (za > zb ? za - zb : zb - za);
    rate_t *r = rate_of(c, carrier, service, zone);
    if (!r) return done(c, PARCELPOST_NOT_FOUND);
    int64_t weight = billable(p);
    GROW(c->quotes, c->nquotes, c->cquotes);
    quote_t *q = &c->quotes[c->nquotes++];
    q->parcel = n;
    put(q->carrier, "%s", carrier);
    put(q->service, "%s", service);
    q->price = r->base + r->per_kg * ((weight + 999) / 1000);
    q->made = c->calls;
    q->weight = weight;
    put(quote, "Q%lld", (long long)c->nquotes);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_quote_price(parcelpost_client *c, «const char *quote», int64_t *price) {
    c->calls++;
    quote_t *q = NULL;
    int st = quote_arg(c, quote, &q);
    if (st) return done(c, st);
    *price = q->price;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_quote_left(parcelpost_client *c, «const char *quote», int64_t *left) {
    c->calls++;
    quote_t *q = NULL;
    int st = quote_arg(c, quote, &q);
    if (st) return done(c, st);
    *left = c->ttl - (c->calls - q->made);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_quote_parcel(parcelpost_client *c, «const char *quote», char *parcel) {
    c->calls++;
    quote_t *q = NULL;
    int st = quote_arg(c, quote, &q);
    if (st) return done(c, st);
    put(parcel, "P%lld", (long long)q->parcel);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_quote_service(parcelpost_client *c, «const char *quote», parcelpost_pair *offer) {
    c->calls++;
    quote_t *q = NULL;
    int st = quote_arg(c, quote, &q);
    if (st) return done(c, st);
    put(offer->first, "%s", q->carrier);
    put(offer->second, "%s", q->service);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_quotes(parcelpost_client *c, «const char *parcel», parcelpost_text *out, int64_t cap, int64_t *count) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    int64_t k = 0;
    for (size_t i = 0; i < c->nquotes; i++) {
        if (c->quotes[i].parcel != p->id || expired(c, &c->quotes[i])) continue;
        if (k < cap) put(out[k].text, "Q%lld", (long long)(i + 1));
        k++;
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

/* Labels */

int parcelpost_@@pp_buy_label(parcelpost_client *c, «const char *quote», char *label) {
    c->calls++;
    quote_t *q = NULL;
    int st = quote_arg(c, quote, &q);
    if (st) return done(c, st);
    parcel_t *p = parcel_of(c, q->parcel);
    if (strcmp(p->status, "created") != 0) return done(c, PARCELPOST_CONFLICT);
    if (!carrier_of(c, q->carrier)->up) return done(c, PARCELPOST_UNAVAILABLE);
    account_t *a = account_of(c, p->account);
    if (a->balance < q->price) return done(c, PARCELPOST_INSUFFICIENT);
    st = attempt(c, "label", p->account);
    if (st) return done(c, st);
    label_t *l = add_label_rec(c, new_id(c));
    l->parcel = q->parcel;
    put(l->carrier, "%s", q->carrier);
    put(l->service, "%s", q->service);
    l->price = q->price;
    l->active = true;
    char memo[TEXT];
    put(memo, "L%lld", (long long)l->id);
    a->balance -= q->price;
    add_entry(a, -q->price, memo);
    put(p->status, "labeled");
    add_event(p, "label", "-");
    put(label, "%s", memo);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_label_price(parcelpost_client *c, «const char *label», int64_t *price) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    *price = l->price;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_label_tracking(parcelpost_client *c, «const char *label», char *tracking) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    char upper[TEXT];
    size_t i = 0;
    for (; l->carrier[i]; i++) upper[i] = (char)(l->carrier[i] - 'a' + 'A');
    upper[i] = '\0';
    put(tracking, "%s%06lld", upper, (long long)l->id);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_label_parcel(parcelpost_client *c, «const char *label», char *parcel) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    put(parcel, "P%lld", (long long)l->parcel);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_label_status(parcelpost_client *c, «const char *label», char *status) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    put(status, "%s", l->active ? "active" : "void");
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_label_carrier(parcelpost_client *c, «const char *label», parcelpost_pair *offer) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    put(offer->first, "%s", l->carrier);
    put(offer->second, "%s", l->service);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_void_label(parcelpost_client *c, «const char *label», int64_t *refunded) {
    c->calls++;
    label_t *l = NULL;
    int st = label_arg(c, label, &l);
    if (st) return done(c, st);
    parcel_t *p = parcel_of(c, l->parcel);
    if (!l->active || strcmp(p->status, "labeled") != 0 || open_pickup_of(c, l->parcel)) return done(c, PARCELPOST_CONFLICT);
    st = attempt(c, "void", p->account);
    if (st) return done(c, st);
    account_t *a = account_of(c, p->account);
    char memo[TEXT];
    put(memo, "L%lld", (long long)l->id);
    a->balance += l->price;
    add_entry(a, l->price, memo);
    l->active = false;
    put(p->status, "created");
    add_event(p, "void", "-");
    *refunded = l->price;
    return done(c, PARCELPOST_OK);
}

static bool is_tracking(const char *s, size_t *letters) {
    size_t n = s ? strlen(s) : 0, i = 0;
    while (i < n && s[i] >= 'A' && s[i] <= 'Z') i++;
    *letters = i;
    return i >= 1 && i <= 16 && n - i >= 6 && n - i <= 9 && all_digits(s + i);
}

int parcelpost_@@pp_find_tracking(parcelpost_client *c, «const char *tracking», char *parcel) {
    c->calls++;
    size_t letters = 0;
    if (!is_tracking(tracking, &letters)) return done(c, PARCELPOST_INVALID);
    const char *digits = tracking + letters;
    int64_t n = strtoll(digits, NULL, 10);
    char carrier[TEXT], padded[TEXT];
    for (size_t i = 0; i < letters; i++) carrier[i] = (char)(tracking[i] - 'A' + 'a');
    carrier[letters] = '\0';
    put(padded, "%06lld", (long long)n);
    label_t *l = label_of(c, n);
    if (!l || !l->active || strcmp(l->carrier, carrier) != 0 || strcmp(padded, digits) != 0)
        return done(c, PARCELPOST_NOT_FOUND);
    put(parcel, "P%lld", (long long)l->parcel);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_labels(parcelpost_client *c, «const char *parcel», parcelpost_text *out, int64_t cap, int64_t *count) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    int64_t k = 0;
    for (size_t i = 0; i < c->nlabels; i++) {
        if (c->labels[i].parcel != p->id) continue;
        if (k < cap) put(out[k].text, "L%lld", (long long)c->labels[i].id);
        k++;
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

/* Pickups */

int parcelpost_@@pp_create_pickup(parcelpost_client *c, «const char *account, const char *address, int64_t day», char *pickup) {
    c->calls++;
    int64_t n = 0;
    if (!is_account(account) || !parse_id(address, 'A', &n) || !in_range(day, 1, 366)) return done(c, PARCELPOST_INVALID);
    account_t *a = account_of(c, account);
    address_t *addr = address_of(c, n);
    if (!a || !addr) return done(c, PARCELPOST_NOT_FOUND);
    if (a->closed || strcmp(addr->account, account) != 0) return done(c, PARCELPOST_DENIED);
    for (size_t i = 0; i < c->npickups; i++) {
        const pickup_t *k = &c->pickups[i];
        if (strcmp(k->status, "open") == 0 && k->address == n && k->day == day) return done(c, PARCELPOST_CONFLICT);
    }
    pickup_t *k = add_pickup_rec(c, new_id(c));
    put(k->account, "%s", account);
    k->address = n;
    k->day = day;
    put(k->status, "open");
    put(pickup, "K%lld", (long long)k->id);
    return done(c, PARCELPOST_OK);
}

static int pickup_parcel_args(parcelpost_client *c, const char *pickup, const char *parcel, pickup_t **k, parcel_t **p) {
    int64_t kn = 0, pn = 0;
    if (!parse_id(pickup, 'K', &kn) || !parse_id(parcel, 'P', &pn)) return PARCELPOST_INVALID;
    *k = pickup_of(c, kn);
    *p = parcel_of(c, pn);
    return *k && *p ? PARCELPOST_OK : PARCELPOST_NOT_FOUND;
}

int parcelpost_@@pp_pickup_add(parcelpost_client *c, «const char *pickup, const char *parcel») {
    c->calls++;
    pickup_t *k = NULL;
    parcel_t *p = NULL;
    int st = pickup_parcel_args(c, pickup, parcel, &k, &p);
    if (st) return done(c, st);
    if (strcmp(k->status, "open") != 0) return done(c, PARCELPOST_CONFLICT);
    if (strcmp(p->account, k->account) != 0) return done(c, PARCELPOST_DENIED);
    if (strcmp(p->status, "labeled") != 0 || open_pickup_of(c, p->id) || p->from != k->address)
        return done(c, PARCELPOST_CONFLICT);
    add_member(k, p->id);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_pickup_remove(parcelpost_client *c, «const char *pickup, const char *parcel») {
    c->calls++;
    pickup_t *k = NULL;
    parcel_t *p = NULL;
    int st = pickup_parcel_args(c, pickup, parcel, &k, &p);
    if (st) return done(c, st);
    if (strcmp(k->status, "open") != 0) return done(c, PARCELPOST_CONFLICT);
    size_t i = 0;
    while (i < k->len && k->members[i] != p->id) i++;
    if (i == k->len) return done(c, PARCELPOST_CONFLICT);
    memmove(&k->members[i], &k->members[i + 1], (k->len - i - 1) * sizeof *k->members);
    k->len--;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_pickup_parcels(parcelpost_client *c, «const char *pickup», parcelpost_text *out, int64_t cap, int64_t *count) {
    c->calls++;
    pickup_t *k = NULL;
    int st = pickup_arg(c, pickup, &k);
    if (st) return done(c, st);
    for (size_t i = 0; i < k->len; i++)
        if ((int64_t)i < cap) put(out[i].text, "P%lld", (long long)k->members[i]);
    *count = (int64_t)k->len;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_pickup_status(parcelpost_client *c, «const char *pickup», char *status) {
    c->calls++;
    pickup_t *k = NULL;
    int st = pickup_arg(c, pickup, &k);
    if (st) return done(c, st);
    put(status, "%s", k->status);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_cancel_pickup(parcelpost_client *c, «const char *pickup») {
    c->calls++;
    pickup_t *k = NULL;
    int st = pickup_arg(c, pickup, &k);
    if (st) return done(c, st);
    if (strcmp(k->status, "open") != 0) return done(c, PARCELPOST_CONFLICT);
    put(k->status, "cancelled");
    k->len = 0;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_complete_pickup(parcelpost_client *c, «const char *pickup», int64_t *accepted) {
    c->calls++;
    pickup_t *k = NULL;
    int st = pickup_arg(c, pickup, &k);
    if (st) return done(c, st);
    if (strcmp(k->status, "open") != 0 || k->len == 0) return done(c, PARCELPOST_CONFLICT);
    st = attempt(c, "pickup", k->account);
    if (st) return done(c, st);
    int64_t n = 0;
    for (size_t i = 0; i < k->len; i++) {
        parcel_t *p = parcel_of(c, k->members[i]);
        if (strcmp(p->status, "labeled") != 0) continue;
        put(p->status, "in_transit");
        add_event(p, "accept", "pickup");
        n++;
    }
    put(k->status, "done");
    *accepted = n;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_list_pickups(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_text *out,
                               int64_t *count) {
    c->calls++;
    if (!is_account(account) || offset < 0 || !in_range(limit, 1, 50)) return done(c, PARCELPOST_INVALID);
    if (!account_of(c, account)) return done(c, PARCELPOST_NOT_FOUND);
    int64_t seen = 0, k = 0;
    for (size_t i = 0; i < c->npickups && k < limit; i++) {
        if (strcmp(c->pickups[i].account, account) != 0) continue;
        if (seen++ >= offset) put(out[k++].text, "K%lld", (long long)c->pickups[i].id);
    }
    *count = k;
    return done(c, PARCELPOST_OK);
}

/* Tracking */

static const char *scan_to(const char *event, const char *status) {
    for (size_t i = 0; i < sizeof SCANS / sizeof *SCANS; i++)
        if (strcmp(SCANS[i][0], event) == 0 && strcmp(SCANS[i][1], status) == 0) return SCANS[i][2];
    return NULL;
}

static bool is_code(const char *event) {
    if (!event) return false;
    for (size_t i = 0; i < sizeof SCANS / sizeof *SCANS; i++)
        if (strcmp(SCANS[i][0], event) == 0) return true;
    return false;
}

int parcelpost_@@pp_scan(parcelpost_client *c, «const char *parcel, const char *event, const char *place», char *status) {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(parcel, 'P', &n) || !is_code(event) || !is_account(place)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    if (!p) return done(c, PARCELPOST_NOT_FOUND);
    const char *to = scan_to(event, p->status);
    if (!to) return done(c, PARCELPOST_ILLEGAL);
    put(p->status, "%s", to);
    add_event(p, event, place);
    put(status, "%s", to);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_history(parcelpost_client *c, «const char *parcel, int64_t after, int64_t limit», parcelpost_pair *out,
                          int64_t *count) {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(parcel, 'P', &n) || after < 0 || !in_range(limit, 1, 20)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    if (!p) return done(c, PARCELPOST_NOT_FOUND);
    int64_t k = 0;
    for (; k < limit && after < (int64_t)p->len - k; k++) out[k] = p->events[after + k];
    *count = k;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_event_count(parcelpost_client *c, «const char *parcel», int64_t *count) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    *count = (int64_t)p->len;
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_hold(parcelpost_client *c, «const char *parcel, const char *reason») {
    c->calls++;
    int64_t n = 0;
    if (!parse_id(parcel, 'P', &n) || !is_account(reason)) return done(c, PARCELPOST_INVALID);
    parcel_t *p = parcel_of(c, n);
    if (!p) return done(c, PARCELPOST_NOT_FOUND);
    if (strcmp(p->status, "in_transit") != 0 && strcmp(p->status, "out_for_delivery") != 0)
        return done(c, PARCELPOST_ILLEGAL);
    put(p->prev, "%s", p->status);
    put(p->reason, "%s", reason);
    put(p->status, "held");
    add_event(p, "hold", reason);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_release(parcelpost_client *c, «const char *parcel», char *status) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    if (strcmp(p->status, "held") != 0) return done(c, PARCELPOST_ILLEGAL);
    put(p->status, "%s", p->prev);
    put(p->prev, "-");
    put(p->reason, "-");
    add_event(p, "release", "-");
    put(status, "%s", p->status);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_hold_reason(parcelpost_client *c, «const char *parcel», char *reason) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    if (strcmp(p->status, "held") != 0) return done(c, PARCELPOST_CONFLICT);
    put(reason, "%s", p->reason);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_create_return(parcelpost_client *c, «const char *parcel», char *parcel_out) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    if (strcmp(p->status, "delivered") != 0) return done(c, PARCELPOST_CONFLICT);
    int64_t n = p->id;
    for (size_t i = 0; i < c->nparcels; i++)
        if (c->parcels[i].origin == n && strcmp(c->parcels[i].status, "cancelled") != 0) return done(c, PARCELPOST_CONFLICT);
    parcel_t copy = *p;
    parcel_t *r = add_parcel_rec(c, new_id(c));
    put(r->account, "%s", copy.account);
    put(r->status, "created");
    r->weight = copy.weight;
    r->length = copy.length;
    r->width = copy.width;
    r->height = copy.height;
    r->from = copy.to;
    r->to = copy.from;
    r->origin = n;
    add_event(r, "create", "-");
    put(parcel_out, "P%lld", (long long)r->id);
    add_event(parcel_of(c, n), "return", parcel_out);
    return done(c, PARCELPOST_OK);
}

int parcelpost_@@pp_return_of(parcelpost_client *c, «const char *parcel», char *parcel_out) {
    c->calls++;
    parcel_t *p = NULL;
    int st = parcel_arg(c, parcel, &p);
    if (st) return done(c, st);
    int64_t found = 0;
    for (size_t i = 0; i < c->nparcels; i++)
        if (c->parcels[i].origin == p->id) found = c->parcels[i].id;
    if (!found) return done(c, PARCELPOST_NOT_FOUND);
    put(parcel_out, "P%lld", (long long)found);
    return done(c, PARCELPOST_OK);
}
