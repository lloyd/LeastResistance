/* quant: exact integer quantities, a unit registry, registers and series. See quant.md. */
#include "quant.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIMIT ((int64_t)1000000000)
#define FACTOR_MAX ((int64_t)10000)
#define MAX_READINGS 10000
#define DEFAULT_CAPACITY 100

/* Every record below starts with its name, so one sorted-array helper serves all. */
typedef struct {
    char name[QUANT_NAME_MAX + 1];
    char dim[QUANT_NAME_MAX + 1];
    int64_t num, den;
} unit_t;

typedef struct {
    char name[QUANT_NAME_MAX + 1];
    char base[QUANT_NAME_MAX + 1];
} dim_t;

typedef struct {
    char name[QUANT_NAME_MAX + 1];
    quant_qty q;
    bool sealed;
} reg_t;

typedef struct {
    char name[QUANT_NAME_MAX + 1];
    int64_t n;
} jam_t;

typedef struct {
    char name[QUANT_NAME_MAX + 1];
    quant_qty *r;
    size_t len, cap;
} series_t;

typedef struct {
    void *items;
    size_t len, cap, size;
} vec;

struct quant_client {
    vec units, dims, regs, jams, series;
    int64_t capacity;
    long long calls;
    bool save;
};

static const dim_t BUILTIN_DIMS[] = {{"length", "m"}, {"mass", "g"}, {"time", "s"}, {"liquid", "ml"}};
static const unit_t BUILTIN_UNITS[] = {
    {"m", "length", 1, 1},     {"km", "length", 1000, 1},  {"cm", "length", 1, 100},
    {"mm", "length", 1, 1000}, {"in", "length", 127, 5000}, {"ft", "length", 381, 1250},
    {"yd", "length", 1143, 1250}, {"g", "mass", 1, 1},     {"kg", "mass", 1000, 1},
    {"mg", "mass", 1, 1000},   {"s", "time", 1, 1},         {"ms", "time", 1, 1000},
    {"min", "time", 60, 1},    {"h", "time", 3600, 1},      {"ml", "liquid", 1, 1},
    {"cl", "liquid", 10, 1},   {"l", "liquid", 1000, 1},
};
#define N_BUILTIN_DIMS (sizeof BUILTIN_DIMS / sizeof BUILTIN_DIMS[0])
#define N_BUILTIN_UNITS (sizeof BUILTIN_UNITS / sizeof BUILTIN_UNITS[0])

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("quant: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static void copy_name(char *dst, const char *src) { snprintf(dst, QUANT_NAME_MAX + 1, "%s", src); }

static void *at(const vec *v, size_t i) { return (char *)v->items + i * v->size; }

/* Index of name in the sorted vec, or where it would go; *hit says which. */
static size_t lower_bound(const vec *v, const char *name, bool *hit) {
    size_t lo = 0, hi = v->len;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (strcmp((const char *)at(v, mid), name) < 0) lo = mid + 1;
        else hi = mid;
    }
    *hit = lo < v->len && strcmp((const char *)at(v, lo), name) == 0;
    return lo;
}

static void *find(const vec *v, const char *name) {
    bool hit = false;
    size_t i = lower_bound(v, name, &hit);
    return hit ? at(v, i) : NULL;
}

/* The record for name, inserted zeroed with its name if it was missing. */
static void *upsert(vec *v, const char *name) {
    bool hit = false;
    size_t i = lower_bound(v, name, &hit);
    if (hit) return at(v, i);
    if (v->len == v->cap) {
        v->cap = v->cap ? 2 * v->cap : 16;
        v->items = xrealloc(v->items, v->cap * v->size);
    }
    memmove(at(v, i + 1), at(v, i), (v->len - i) * v->size);
    v->len++;
    memset(at(v, i), 0, v->size);
    copy_name((char *)at(v, i), name);
    return at(v, i);
}

static void erase(vec *v, const char *name) {
    bool hit = false;
    size_t i = lower_bound(v, name, &hit);
    if (!hit) return;
    memmove(at(v, i), at(v, i + 1), (v->len - i - 1) * v->size);
    v->len--;
}

static bool is_lower(char ch) { return ch >= 'a' && ch <= 'z'; }
static bool is_alpha(char ch) { return is_lower(ch) || (ch >= 'A' && ch <= 'Z'); }
static bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }

static bool valid_unit(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 8 || !is_alpha(s[0])) return false;
    for (size_t i = 0; i < n; i++)
        if (!is_alpha(s[i]) && !is_digit(s[i]) && s[i] != '_') return false;
    return true;
}

static bool valid_dim(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 12) return false;
    for (size_t i = 0; i < n; i++)
        if (!is_lower(s[i])) return false;
    return true;
}

static bool valid_name(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > 16 || !is_lower(s[0])) return false;
    for (size_t i = 0; i < n; i++)
        if (!is_lower(s[i]) && !is_digit(s[i]) && s[i] != '_') return false;
    return true;
}

static bool valid_qty(const quant_qty *q) {
    return memchr(q->unit, 0, sizeof q->unit) && valid_unit(q->unit) && q->amount >= -LIMIT && q->amount <= LIMIT;
}

static bool valid_mode(const char *m) {
    return m && (strcmp(m, "floor") == 0 || strcmp(m, "ceil") == 0 || strcmp(m, "nearest") == 0 ||
                 strcmp(m, "exact") == 0);
}

static int64_t gcd(int64_t a, int64_t b) {
    while (b) {
        int64_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

/* n / d rounded by mode into *out, for d > 0. */
static int div_round(int64_t n, int64_t d, const char *mode, int64_t *out) {
    int64_t q = n / d, r = n % d;
    if (r < 0) {
        q--;
        r += d;
    }
    if (r != 0) {
        if (strcmp(mode, "exact") == 0) return QUANT_INEXACT;
        if (strcmp(mode, "ceil") == 0 || (strcmp(mode, "nearest") == 0 && (2 * r > d || (2 * r == d && q % 2 != 0))))
            q++;
    }
    *out = q;
    return QUANT_OK;
}

static int bounded(int64_t v) { return v >= -LIMIT && v <= LIMIT ? QUANT_OK : QUANT_OVERFLOW; }

static bool builtin_unit(const char *name) {
    for (size_t i = 0; i < N_BUILTIN_UNITS; i++)
        if (strcmp(BUILTIN_UNITS[i].name, name) == 0) return true;
    return false;
}

static bool builtin_dim(const char *name) {
    for (size_t i = 0; i < N_BUILTIN_DIMS; i++)
        if (strcmp(BUILTIN_DIMS[i].name, name) == 0) return true;
    return false;
}

static bool is_base(const quant_client *c, const char *unit) {
    for (size_t i = 0; i < c->dims.len; i++)
        if (strcmp(((const dim_t *)at(&c->dims, i))->base, unit) == 0) return true;
    return false;
}

static void save(const quant_client *c) {
    if (!c->save) return;
    FILE *f = fopen("quant_state.txt", "w");
    if (!f) return;
    fprintf(f, "capacity %lld\n", (long long)c->capacity);
    for (size_t i = 0; i < c->dims.len; i++) {
        const dim_t *d = at(&c->dims, i);
        if (!builtin_dim(d->name)) fprintf(f, "dimension %s %s\n", d->name, d->base);
    }
    for (size_t i = 0; i < c->units.len; i++) {
        const unit_t *u = at(&c->units, i);
        if (!builtin_unit(u->name) && !is_base(c, u->name))
            fprintf(f, "unit %s %s %lld %lld\n", u->name, u->dim, (long long)u->num, (long long)u->den);
    }
    for (size_t i = 0; i < c->regs.len; i++) {
        const reg_t *r = at(&c->regs, i);
        fprintf(f, "register %s %lld %s%s\n", r->name, (long long)r->q.amount, r->q.unit, r->sealed ? " sealed" : "");
    }
    for (size_t i = 0; i < c->jams.len; i++) {
        const jam_t *j = at(&c->jams, i);
        if (j->n > 0) fprintf(f, "jam %s %lld\n", j->name, (long long)j->n);
    }
    for (size_t i = 0; i < c->series.len; i++) {
        const series_t *s = at(&c->series, i);
        fprintf(f, "series %s\n", s->name);
        for (size_t k = 0; k < s->len; k++) fprintf(f, "reading %lld %s\n", (long long)s->r[k].amount, s->r[k].unit);
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static void push_reading(series_t *s, quant_qty q) {
    if (s->len == s->cap) {
        s->cap = s->cap ? 2 * s->cap : 16;
        s->r = xrealloc(s->r, s->cap * sizeof *s->r);
    }
    s->r[s->len++] = q;
}

static void set_unit(quant_client *c, const char *name, const char *dim, int64_t num, int64_t den) {
    unit_t *u = upsert(&c->units, name);
    copy_name(u->dim, dim);
    u->num = num;
    u->den = den;
}

static void set_dim(quant_client *c, const char *name, const char *base) {
    dim_t *d = upsert(&c->dims, name);
    copy_name(d->base, base);
}

quant_client *quant_connect(void) {
    quant_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->units.size = sizeof(unit_t);
    c->dims.size = sizeof(dim_t);
    c->regs.size = sizeof(reg_t);
    c->jams.size = sizeof(jam_t);
    c->series.size = sizeof(series_t);
    c->capacity = DEFAULT_CAPACITY;
    c->save = true;
    for (size_t i = 0; i < N_BUILTIN_DIMS; i++) set_dim(c, BUILTIN_DIMS[i].name, BUILTIN_DIMS[i].base);
    for (size_t i = 0; i < N_BUILTIN_UNITS; i++)
        set_unit(c, BUILTIN_UNITS[i].name, BUILTIN_UNITS[i].dim, BUILTIN_UNITS[i].num, BUILTIN_UNITS[i].den);
    FILE *f = fopen("quant_fixture.txt", "r");
    if (!f) return c;
    char line[256], op[16], a[64], b[64], d[64], e[64];
    series_t *cur = NULL;
    while (fgets(line, sizeof line, f)) {
        a[0] = b[0] = d[0] = e[0] = 0;
        int n = sscanf(line, "%15s %63s %63s %63s %63s", op, a, b, d, e);
        if (n < 2) continue;
        if (strcmp(op, "capacity") == 0) {
            c->capacity = strtoll(a, NULL, 10);
        } else if (strcmp(op, "dimension") == 0 && n >= 3) {
            set_dim(c, a, b);
            set_unit(c, b, a, 1, 1);
        } else if (strcmp(op, "unit") == 0 && n >= 5) {
            set_unit(c, a, b, strtoll(d, NULL, 10), strtoll(e, NULL, 10));
        } else if (strcmp(op, "register") == 0 && n >= 4) {
            reg_t *r = upsert(&c->regs, a);
            r->q.amount = strtoll(b, NULL, 10);
            copy_name(r->q.unit, d);
            r->sealed = n >= 5 && strcmp(e, "sealed") == 0;
        } else if (strcmp(op, "jam") == 0 && n >= 3) {
            ((jam_t *)upsert(&c->jams, a))->n = strtoll(b, NULL, 10);
        } else if (strcmp(op, "series") == 0) {
            cur = upsert(&c->series, a);
        } else if (strcmp(op, "reading") == 0 && n >= 3 && cur) {
            quant_qty q = {strtoll(a, NULL, 10), ""};
            copy_name(q.unit, b);
            push_reading(cur, q);
        }
    }
    fclose(f);
    return c;
}

void quant_disconnect(quant_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->series.len; i++) free(((series_t *)at(&c->series, i))->r);
    free(c->units.items);
    free(c->dims.items);
    free(c->regs.items);
    free(c->jams.items);
    free(c->series.items);
    free(c);
}

static int done(quant_client *c, int status) {
    save(c);
    return status;
}

static int unit_of(const quant_client *c, const char *name, const unit_t **out) {
    *out = find(&c->units, name);
    return *out ? QUANT_OK : QUANT_NOT_FOUND;
}

static int writable(quant_client *c, const char *name) {
    const reg_t *r = find(&c->regs, name);
    if (r && r->sealed) return QUANT_DENIED;
    jam_t *j = find(&c->jams, name);
    if (j && j->n > 0) {
        j->n--;
        return QUANT_BUSY;
    }
    return QUANT_OK;
}

/* q's amount in unit, rounded by mode; both units exist. The caller checks overflow. */
static int amount_in(const quant_client *c, const quant_qty *q, const char *unit, const char *mode, int64_t *out) {
    const unit_t *from = find(&c->units, q->unit), *to = find(&c->units, unit);
    if (strcmp(from->dim, to->dim) != 0) return QUANT_MISMATCH;
    return div_round(q->amount * from->num * to->den, from->den * to->num, mode, out);
}

static int dim_of(const quant_client *c, const char *dimension, const dim_t **out) {
    if (!valid_dim(dimension)) return QUANT_INVALID;
    *out = find(&c->dims, dimension);
    return *out ? QUANT_OK : QUANT_NOT_FOUND;
}

int quant_@@qu_dimensions(quant_client *c, quant_name *out, int64_t *count) {
    c->calls++;
    for (size_t i = 0; i < c->dims.len; i++) copy_name(out[i].name, ((const dim_t *)at(&c->dims, i))->name);
    *count = (int64_t)c->dims.len;
    return done(c, QUANT_OK);
}

int quant_@@qu_units(quant_client *c, «const char *dimension», quant_name *out, int64_t *count) {
    c->calls++;
    const dim_t *d = NULL;
    int st = dim_of(c, dimension, &d);
    if (st) return done(c, st);
    int64_t n = 0;
    for (size_t i = 0; i < c->units.len; i++) {
        const unit_t *u = at(&c->units, i);
        if (strcmp(u->dim, dimension) == 0) copy_name(out[n++].name, u->name);
    }
    *count = n;
    return done(c, QUANT_OK);
}

int quant_@@qu_dimension_of(quant_client *c, «const char *unit», char *dimension) {
    c->calls++;
    if (!valid_unit(unit)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, unit, &u);
    if (st) return done(c, st);
    copy_name(dimension, u->dim);
    return done(c, QUANT_OK);
}

int quant_@@qu_factor(quant_client *c, «const char *unit», int64_t *num, int64_t *den) {
    c->calls++;
    if (!valid_unit(unit)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, unit, &u);
    if (st) return done(c, st);
    *num = u->num;
    *den = u->den;
    return done(c, QUANT_OK);
}

int quant_@@qu_base_unit(quant_client *c, «const char *dimension», char *unit) {
    c->calls++;
    const dim_t *d = NULL;
    int st = dim_of(c, dimension, &d);
    if (st) return done(c, st);
    copy_name(unit, d->base);
    return done(c, QUANT_OK);
}

int quant_@@qu_define_unit(quant_client *c, «const char *name, const char *base, int64_t num, int64_t den») {
    c->calls++;
    if (!valid_unit(name) || !valid_unit(base)) return done(c, QUANT_INVALID);
    if (num < 1 || num > FACTOR_MAX || den < 1 || den > FACTOR_MAX) return done(c, QUANT_INVALID);
    const unit_t *b = NULL;
    int st = unit_of(c, base, &b);
    if (st) return done(c, st);
    if (find(&c->units, name)) return done(c, QUANT_CONFLICT);
    int64_t n = b->num * num, m = b->den * den, g = gcd(n, m);
    n /= g;
    m /= g;
    if (n > FACTOR_MAX || m > FACTOR_MAX) return done(c, QUANT_OVERFLOW);
    if (c->units.len >= QUANT_UNITS_MAX) return done(c, QUANT_FULL);
    char dim[QUANT_NAME_MAX + 1];
    copy_name(dim, b->dim);
    set_unit(c, name, dim, n, m);
    return done(c, QUANT_OK);
}

int quant_@@qu_define_dimension(quant_client *c, «const char *dimension, const char *unit») {
    c->calls++;
    if (!valid_dim(dimension) || !valid_unit(unit)) return done(c, QUANT_INVALID);
    if (find(&c->dims, dimension) || find(&c->units, unit)) return done(c, QUANT_CONFLICT);
    if (c->dims.len >= QUANT_DIMENSIONS_MAX || c->units.len >= QUANT_UNITS_MAX) return done(c, QUANT_FULL);
    set_dim(c, dimension, unit);
    set_unit(c, unit, dimension, 1, 1);
    return done(c, QUANT_OK);
}

int quant_@@qu_remove_unit(quant_client *c, «const char *name») {
    c->calls++;
    if (!valid_unit(name)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, name, &u);
    if (st) return done(c, st);
    if (builtin_unit(name) || is_base(c, name)) return done(c, QUANT_DENIED);
    for (size_t i = 0; i < c->regs.len; i++)
        if (strcmp(((const reg_t *)at(&c->regs, i))->q.unit, name) == 0) return done(c, QUANT_CONFLICT);
    for (size_t i = 0; i < c->series.len; i++) {
        const series_t *s = at(&c->series, i);
        for (size_t k = 0; k < s->len; k++)
            if (strcmp(s->r[k].unit, name) == 0) return done(c, QUANT_CONFLICT);
    }
    erase(&c->units, name);
    return done(c, QUANT_OK);
}

int quant_@@qu_make(quant_client *c, «int64_t amount, const char *unit», quant_qty *out) {
    c->calls++;
    if (!valid_unit(unit) || amount < -LIMIT || amount > LIMIT) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, unit, &u);
    if (st) return done(c, st);
    out->amount = amount;
    copy_name(out->unit, unit);
    return done(c, QUANT_OK);
}

int quant_@@qu_parse(quant_client *c, «const char *text», quant_qty *out) {
    c->calls++;
    if (!text) return done(c, QUANT_INVALID);
    const char *p = text;
    bool neg = *p == '-';
    if (neg) p++;
    size_t nd = 0;
    while (is_digit(p[nd])) nd++;
    if (nd < 1 || nd > 10 || (p[0] == '0' && nd > 1) || p[nd] != ' ' || !valid_unit(p + nd + 1))
        return done(c, QUANT_INVALID);
    int64_t v = 0;
    for (size_t i = 0; i < nd; i++) v = v * 10 + (p[i] - '0');
    if (v > LIMIT) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, p + nd + 1, &u);
    if (st) return done(c, st);
    out->amount = neg ? -v : v;
    copy_name(out->unit, u->name);
    return done(c, QUANT_OK);
}

int quant_@@qu_format(quant_client *c, «quant_qty q», char *text) {
    c->calls++;
    if (!valid_qty(&q)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, q.unit, &u);
    if (st) return done(c, st);
    snprintf(text, QUANT_TEXT_MAX + 1, "%lld %s", (long long)q.amount, q.unit);
    return done(c, QUANT_OK);
}

int quant_@@qu_convert(quant_client *c, «quant_qty q, const char *unit, const char *mode», quant_qty *out) {
    c->calls++;
    if (!valid_qty(&q) || !valid_unit(unit) || !valid_mode(mode)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, q.unit, &u);
    if (!st) st = unit_of(c, unit, &u);
    if (st) return done(c, st);
    int64_t v = 0;
    st = amount_in(c, &q, unit, mode, &v);
    if (!st) st = bounded(v);
    if (st) return done(c, st);
    out->amount = v;
    copy_name(out->unit, unit);
    return done(c, QUANT_OK);
}

static int combine(quant_client *c, const quant_qty *a, const quant_qty *b, int64_t sign, quant_qty *out) {
    if (!valid_qty(a) || !valid_qty(b)) return QUANT_INVALID;
    const unit_t *u = NULL;
    int st = unit_of(c, a->unit, &u);
    if (!st) st = unit_of(c, b->unit, &u);
    if (st) return st;
    int64_t v = 0;
    st = amount_in(c, b, a->unit, "exact", &v);
    if (st) return st;
    v = a->amount + sign * v;
    st = bounded(v);
    if (st) return st;
    out->amount = v;
    copy_name(out->unit, a->unit);
    return QUANT_OK;
}

int quant_@@qu_add(quant_client *c, «quant_qty a, quant_qty b», quant_qty *out) {
    c->calls++;
    return done(c, combine(c, &a, &b, 1, out));
}

int quant_@@qu_sub(quant_client *c, «quant_qty a, quant_qty b», quant_qty *out) {
    c->calls++;
    return done(c, combine(c, &a, &b, -1, out));
}

int quant_@@qu_scale(quant_client *c, «quant_qty q, int64_t num, int64_t den, const char *mode», quant_qty *out) {
    c->calls++;
    if (!valid_qty(&q) || num < -FACTOR_MAX || num > FACTOR_MAX || den < 1 || den > FACTOR_MAX || !valid_mode(mode))
        return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, q.unit, &u);
    if (st) return done(c, st);
    int64_t v = 0;
    st = div_round(q.amount * num, den, mode, &v);
    if (!st) st = bounded(v);
    if (st) return done(c, st);
    out->amount = v;
    copy_name(out->unit, q.unit);
    return done(c, QUANT_OK);
}

int quant_@@qu_compare(quant_client *c, «quant_qty a, quant_qty b», int64_t *order) {
    c->calls++;
    if (!valid_qty(&a) || !valid_qty(&b)) return done(c, QUANT_INVALID);
    const unit_t *ua = NULL, *ub = NULL;
    int st = unit_of(c, a.unit, &ua);
    if (!st) st = unit_of(c, b.unit, &ub);
    if (st) return done(c, st);
    if (strcmp(ua->dim, ub->dim) != 0) return done(c, QUANT_MISMATCH);
    int64_t x = a.amount * ua->num * ub->den, y = b.amount * ub->num * ua->den;
    *order = (x > y) - (x < y);
    return done(c, QUANT_OK);
}

int quant_@@qu_store(quant_client *c, «const char *name, quant_qty q») {
    c->calls++;
    if (!valid_name(name) || !valid_qty(&q)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, q.unit, &u);
    if (!st) st = writable(c, name);
    if (st) return done(c, st);
    if (!find(&c->regs, name) && (int64_t)c->regs.len >= c->capacity) return done(c, QUANT_FULL);
    reg_t *r = upsert(&c->regs, name);
    r->q.amount = q.amount;
    copy_name(r->q.unit, q.unit);
    return done(c, QUANT_OK);
}

int quant_@@qu_load(quant_client *c, «const char *name», quant_qty *out) {
    c->calls++;
    if (!valid_name(name)) return done(c, QUANT_INVALID);
    const reg_t *r = find(&c->regs, name);
    if (!r) return done(c, QUANT_NOT_FOUND);
    *out = r->q;
    return done(c, QUANT_OK);
}

int quant_@@qu_clear(quant_client *c, «const char *name») {
    c->calls++;
    if (!valid_name(name)) return done(c, QUANT_INVALID);
    if (!find(&c->regs, name)) return done(c, QUANT_NOT_FOUND);
    int st = writable(c, name);
    if (st) return done(c, st);
    erase(&c->regs, name);
    return done(c, QUANT_OK);
}

int quant_@@qu_exists(quant_client *c, «const char *name», bool *found) {
    c->calls++;
    if (!valid_name(name)) return done(c, QUANT_INVALID);
    *found = find(&c->regs, name) != NULL;
    return done(c, QUANT_OK);
}

int quant_@@qu_registers(quant_client *c, «const char *prefix, const char *after, int64_t limit», quant_name *out,
                         int64_t *count) {
    c->calls++;
    if (!prefix || !after || limit < 1 || limit > 100) return done(c, QUANT_INVALID);
    size_t plen = strlen(prefix);
    int64_t n = 0;
    for (size_t i = 0; i < c->regs.len && n < limit; i++) {
        const char *r = ((const reg_t *)at(&c->regs, i))->name;
        if (strncmp(r, prefix, plen) == 0 && strcmp(r, after) > 0) copy_name(out[n++].name, r);
    }
    *count = n;
    return done(c, QUANT_OK);
}

static int shift(quant_client *c, const char *name, const quant_qty *q, int64_t sign, quant_qty *out) {
    if (!valid_name(name) || !valid_qty(q)) return QUANT_INVALID;
    reg_t *r = find(&c->regs, name);
    if (!r) return QUANT_NOT_FOUND;
    const unit_t *u = NULL;
    int st = unit_of(c, q->unit, &u);
    if (!st) st = writable(c, name);
    if (st) return st;
    int64_t v = 0;
    st = amount_in(c, q, r->q.unit, "exact", &v);
    if (st) return st;
    v = r->q.amount + sign * v;
    if (sign < 0 && v < 0) return QUANT_INSUFFICIENT;
    st = bounded(v);
    if (st) return st;
    r->q.amount = v;
    *out = r->q;
    return QUANT_OK;
}

int quant_@@qu_deposit(quant_client *c, «const char *name, quant_qty q», quant_qty *out) {
    c->calls++;
    return done(c, shift(c, name, &q, 1, out));
}

int quant_@@qu_withdraw(quant_client *c, «const char *name, quant_qty q», quant_qty *out) {
    c->calls++;
    return done(c, shift(c, name, &q, -1, out));
}

int quant_@@qu_rebase(quant_client *c, «const char *name, const char *unit, const char *mode», quant_qty *out) {
    c->calls++;
    if (!valid_name(name) || !valid_unit(unit) || !valid_mode(mode)) return done(c, QUANT_INVALID);
    reg_t *r = find(&c->regs, name);
    if (!r) return done(c, QUANT_NOT_FOUND);
    const unit_t *u = NULL;
    int st = unit_of(c, unit, &u);
    if (!st) st = writable(c, name);
    if (st) return done(c, st);
    int64_t v = 0;
    st = amount_in(c, &r->q, unit, mode, &v);
    if (!st) st = bounded(v);
    if (st) return done(c, st);
    r->q.amount = v;
    copy_name(r->q.unit, unit);
    *out = r->q;
    return done(c, QUANT_OK);
}

static int set_sealed(quant_client *c, const char *name, bool sealed) {
    if (!valid_name(name)) return QUANT_INVALID;
    reg_t *r = find(&c->regs, name);
    if (!r) return QUANT_NOT_FOUND;
    if (r->sealed == sealed) return QUANT_CONFLICT;
    r->sealed = sealed;
    return QUANT_OK;
}

int quant_@@qu_seal(quant_client *c, «const char *name») {
    c->calls++;
    return done(c, set_sealed(c, name, true));
}

int quant_@@qu_unseal(quant_client *c, «const char *name») {
    c->calls++;
    return done(c, set_sealed(c, name, false));
}

int quant_@@qu_record(quant_client *c, «const char *series, quant_qty q», int64_t *index) {
    c->calls++;
    if (!valid_name(series) || !valid_qty(&q)) return done(c, QUANT_INVALID);
    const unit_t *u = NULL;
    int st = unit_of(c, q.unit, &u);
    if (st) return done(c, st);
    const series_t *s = find(&c->series, series);
    if (s && s->len > 0) {
        const unit_t *first = find(&c->units, s->r[0].unit);
        if (strcmp(first->dim, u->dim) != 0) return done(c, QUANT_MISMATCH);
    }
    if (s && s->len >= MAX_READINGS) return done(c, QUANT_FULL);
    series_t *w = upsert(&c->series, series);
    quant_qty copy = {q.amount, ""};
    copy_name(copy.unit, q.unit);
    push_reading(w, copy);
    *index = (int64_t)w->len - 1;
    return done(c, QUANT_OK);
}

static int series_of(quant_client *c, const char *series, series_t **out) {
    if (!valid_name(series)) return QUANT_INVALID;
    *out = find(&c->series, series);
    return *out ? QUANT_OK : QUANT_NOT_FOUND;
}

int quant_@@qu_readings(quant_client *c, «const char *series, int64_t start, int64_t limit», quant_qty *out,
                        int64_t *count) {
    c->calls++;
    if (!valid_name(series) || limit < 1 || limit > 100) return done(c, QUANT_INVALID);
    series_t *s = NULL;
    int st = series_of(c, series, &s);
    if (st) return done(c, st);
    if (start < 0 || start > (int64_t)s->len) return done(c, QUANT_INVALID);
    int64_t n = 0;
    for (; n < limit && (size_t)(start + n) < s->len; n++) out[n] = s->r[start + n];
    *count = n;
    return done(c, QUANT_OK);
}

int quant_@@qu_series_length(quant_client *c, «const char *series», int64_t *count) {
    c->calls++;
    series_t *s = NULL;
    int st = series_of(c, series, &s);
    if (st) return done(c, st);
    *count = (int64_t)s->len;
    return done(c, QUANT_OK);
}

int quant_@@qu_truncate(quant_client *c, «const char *series, int64_t length») {
    c->calls++;
    series_t *s = NULL;
    int st = series_of(c, series, &s);
    if (st) return done(c, st);
    if (length < 0 || length > (int64_t)s->len) return done(c, QUANT_INVALID);
    s->len = (size_t)length;
    return done(c, QUANT_OK);
}
