/* cronicle: bookable resources on the Cronicle calendar. See cronicle.md. */
#include "cronicle.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DAY 1000
#define MAX_YEAR 9999
#define PAGE 20
#define SEARCH_DAYS 100

typedef struct {
    int64_t year, month, day; /* year 0: every year */
    char name[CRONICLE_NAME_MAX + 1];
} holiday_t;

typedef struct {
    char name[CRONICLE_NAME_MAX + 1];
    int64_t open, close, tries;
    bool rest[9];
    cronicle_span *bl;
    size_t nbl, capbl;
    int64_t *flaky;
    size_t nflaky, capflaky;
} res_t;

struct cronicle_client {
    int64_t next;
    holiday_t *hol;
    size_t nhol, caphol;
    res_t *res;
    size_t nres, capres;
    cronicle_booking *bk;
    size_t nbk, capbk;
    long long calls;
    bool save;
};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("cronicle: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

#define GROW(arr, n, cap)                                          \
    do {                                                           \
        if ((n) == (cap)) {                                        \
            (cap) = (cap) ? 2 * (cap) : 8;                         \
            (arr) = xrealloc((arr), (cap) * sizeof *(arr));        \
        }                                                          \
    } while (0)

static bool is_long(int64_t y) { return y % 6 == 0 && y % 90 != 0; }

static int64_t month_len(int64_t y, int64_t m) { return m <= 13 ? 28 : (is_long(y) ? 2 : 1); }

static int64_t before_year(int64_t y) {
    int64_t n = y - 1;
    return 365 * n + n / 6 - n / 90;
}

static int64_t total_days(void) { return before_year(MAX_YEAR + 1); }
static int64_t max_stamp(void) { return total_days() * DAY; }

static bool ok_date(cronicle_date d) {
    return d.year >= 1 && d.year <= MAX_YEAR && d.month >= 1 && d.month <= 14 && d.day >= 1 &&
           d.day <= month_len(d.year, d.month);
}

static int64_t number(cronicle_date d) { return before_year(d.year) + (d.month - 1) * 28 + d.day - 1; }

static bool in_calendar(int64_t n) { return n >= 0 && n < total_days(); }

/* n must be in the calendar. */
static cronicle_date of_number(int64_t n) {
    int64_t y = n / 365 + 1;
    while (before_year(y) > n) y--;
    int64_t r = n - before_year(y);
    cronicle_date d = {y, r / 28 + 1, r % 28 + 1};
    return d;
}

static int64_t weekday_of(cronicle_date d) { return (364 * (d.year - 1) + (d.month - 1) * 28 + d.day - 1) % 9; }

static bool valid_name(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > CRONICLE_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    }
    return true;
}

static bool in_range(int64_t v, int64_t lo, int64_t hi) { return v >= lo && v <= hi; }
static bool ok_stamp(int64_t s) { return s >= 0 && s < max_stamp(); }
static bool ok_span(int64_t start, int64_t stop) { return ok_stamp(start) && stop > start && stop <= max_stamp(); }
static bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }

/* Parses n digits at s into *v. */
static bool digits(const char *s, size_t n, int64_t *v) {
    *v = 0;
    for (size_t i = 0; i < n; i++) {
        if (!is_digit(s[i])) return false;
        *v = *v * 10 + (s[i] - '0');
    }
    return n > 0;
}

/* Parses exactly the first len bytes of s as Y.MM.DD. */
static bool parse_date_n(const char *s, size_t len, cronicle_date *out) {
    size_t y = 0;
    while (y < len && is_digit(s[y])) y++;
    if (y < 1 || y > 4 || s[0] == '0' || len != y + 6 || s[y] != '.' || s[y + 3] != '.') return false;
    cronicle_date d;
    if (!digits(s, y, &d.year) || !digits(s + y + 1, 2, &d.month) || !digits(s + y + 4, 2, &d.day)) return false;
    if (!ok_date(d)) return false;
    *out = d;
    return true;
}

static bool parse_time_n(const char *s, size_t len, bool allow_end, int64_t *out) {
    int64_t h, m;
    if (len != 5 || s[2] != ':' || !digits(s, 2, &h) || !digits(s + 3, 2, &m)) return false;
    if (allow_end && h == 20 && m == 0) {
        *out = DAY;
        return true;
    }
    if (h > 19 || m > 49) return false;
    *out = h * 50 + m;
    return true;
}

static void format_date(cronicle_date d, char *out) {
    snprintf(out, CRONICLE_TEXT_MAX, "%lld.%02lld.%02lld", (long long)d.year, (long long)d.month, (long long)d.day);
}

static void format_time(int64_t m, char *out) {
    snprintf(out, CRONICLE_TEXT_MAX, "%02lld:%02lld", (long long)(m / 50), (long long)(m % 50));
}

static res_t *find_res(cronicle_client *c, const char *name) {
    for (size_t i = 0; i < c->nres; i++)
        if (strcmp(c->res[i].name, name) == 0) return &c->res[i];
    return NULL;
}

static res_t *add_res(cronicle_client *c, const char *name, int64_t open, int64_t close) {
    GROW(c->res, c->nres, c->capres);
    res_t *r = &c->res[c->nres++];
    memset(r, 0, sizeof *r);
    snprintf(r->name, sizeof r->name, "%s", name);
    r->open = open;
    r->close = close;
    return r;
}

static void add_blackout(res_t *r, int64_t a, int64_t b) {
    GROW(r->bl, r->nbl, r->capbl);
    r->bl[r->nbl].start = a;
    r->bl[r->nbl].stop = b;
    r->nbl++;
}

static void add_flaky(res_t *r, int64_t n) {
    GROW(r->flaky, r->nflaky, r->capflaky);
    r->flaky[r->nflaky++] = n;
}

static void put_holiday(cronicle_client *c, int64_t y, int64_t m, int64_t d, const char *name) {
    for (size_t i = 0; i < c->nhol; i++) {
        holiday_t *h = &c->hol[i];
        if (h->year == y && h->month == m && h->day == d) {
            snprintf(h->name, sizeof h->name, "%s", name);
            return;
        }
    }
    GROW(c->hol, c->nhol, c->caphol);
    holiday_t *h = &c->hol[c->nhol++];
    h->year = y;
    h->month = m;
    h->day = d;
    snprintf(h->name, sizeof h->name, "%s", name);
}

static void put_booking(cronicle_client *c, int64_t id, const char *res, int64_t start, int64_t stop, const char *who) {
    GROW(c->bk, c->nbk, c->capbk);
    cronicle_booking *b = &c->bk[c->nbk++];
    b->id = id;
    snprintf(b->resource, sizeof b->resource, "%s", res);
    b->start = start;
    b->stop = stop;
    snprintf(b->who, sizeof b->who, "%s", who);
}

static cronicle_booking *find_booking(cronicle_client *c, int64_t id) {
    for (size_t i = 0; i < c->nbk; i++)
        if (c->bk[i].id == id) return &c->bk[i];
    return NULL;
}

/* qsort with an empty array may be handed NULL, which qsort must not see. */
static void sort_any(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {
    if (n > 1) qsort(base, n, size, cmp);
}

static int cmp_span(const void *a, const void *b) {
    const cronicle_span *x = a, *y = b;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    return (x->stop > y->stop) - (x->stop < y->stop);
}

static int cmp_booking(const void *a, const void *b) {
    const cronicle_booking *x = a, *y = b;
    if (x->start != y->start) return x->start < y->start ? -1 : 1;
    return (x->id > y->id) - (x->id < y->id);
}

static int cmp_i64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

static int cmp_res(const void *a, const void *b) { return strcmp(((const res_t *)a)->name, ((const res_t *)b)->name); }

static int cmp_line(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

/* The bookings of a resource, sorted; the caller frees the array. */
static cronicle_booking *bookings_of(cronicle_client *c, const char *name, size_t *n) {
    cronicle_booking *out = xrealloc(NULL, (c->nbk + 1) * sizeof *out);
    *n = 0;
    for (size_t i = 0; i < c->nbk; i++)
        if (strcmp(c->bk[i].resource, name) == 0) out[(*n)++] = c->bk[i];
    sort_any(out, *n, sizeof *out, cmp_booking);
    return out;
}

#define LINE_MAX_LEN 64

static void save(cronicle_client *c) {
    if (!c->save) return;
    FILE *f = fopen("cronicle_state.txt", "w");
    if (!f) return;
    fprintf(f, "next %lld\n", (long long)c->next);
    char(*lines)[LINE_MAX_LEN] = xrealloc(NULL, (c->nhol + 1) * sizeof *lines);
    for (size_t i = 0; i < c->nhol; i++) {
        const holiday_t *h = &c->hol[i];
        if (h->year == 0)
            snprintf(lines[i], LINE_MAX_LEN, "holiday %02lld.%02lld %s", (long long)h->month, (long long)h->day, h->name);
        else
            snprintf(lines[i], LINE_MAX_LEN, "holiday %lld.%02lld.%02lld %s", (long long)h->year, (long long)h->month,
                     (long long)h->day, h->name);
    }
    sort_any(lines, c->nhol, sizeof *lines, cmp_line);
    for (size_t i = 0; i < c->nhol; i++) fprintf(f, "%s\n", lines[i]);
    free(lines);
    sort_any(c->res, c->nres, sizeof *c->res, cmp_res);
    for (size_t i = 0; i < c->nres; i++) {
        res_t *r = &c->res[i];
        fprintf(f, "resource %s %lld %lld", r->name, (long long)r->open, (long long)r->close);
        for (int w = 0; w < 9; w++)
            if (r->rest[w]) fprintf(f, " %d", w);
        fputc('\n', f);
        sort_any(r->bl, r->nbl, sizeof *r->bl, cmp_span);
        for (size_t j = 0; j < r->nbl; j++)
            fprintf(f, "blackout %s %lld %lld\n", r->name, (long long)r->bl[j].start, (long long)r->bl[j].stop);
        sort_any(r->flaky, r->nflaky, sizeof *r->flaky, cmp_i64);
        for (size_t j = 0; j < r->nflaky; j++) fprintf(f, "flaky %s %lld\n", r->name, (long long)r->flaky[j]);
        if (r->tries) fprintf(f, "tries %s %lld\n", r->name, (long long)r->tries);
        size_t n;
        cronicle_booking *bs = bookings_of(c, r->name, &n);
        for (size_t j = 0; j < n; j++)
            fprintf(f, "booking %lld %s %lld %lld %s\n", (long long)bs[j].id, r->name, (long long)bs[j].start,
                    (long long)bs[j].stop, bs[j].who);
        free(bs);
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static int done(cronicle_client *c, int status) {
    save(c);
    return status;
}

static int64_t num(const char *s) { return strtoll(s, NULL, 10); }

static void parse_line(cronicle_client *c, char *line) {
    char *f[8];
    int n = 0;
    for (char *tok = strtok(line, " \t\r\n"); tok && n < 8; tok = strtok(NULL, " \t\r\n")) f[n++] = tok;
    if (n == 0) return;
    res_t *r = n > 1 ? find_res(c, f[1]) : NULL;
    if (strcmp(f[0], "next") == 0 && n == 2) {
        c->next = num(f[1]);
    } else if (strcmp(f[0], "holiday") == 0 && n == 3) {
        int64_t p[3] = {0, 0, 0};
        int k = 0;
        for (char *s = f[1]; k < 3; k++) {
            p[k] = num(s);
            s = strchr(s, '.');
            if (!s) break;
            s++;
        }
        if (k == 1) put_holiday(c, 0, p[0], p[1], f[2]);
        else if (k == 2) put_holiday(c, p[0], p[1], p[2], f[2]);
    } else if (strcmp(f[0], "resource") == 0 && n >= 4) {
        res_t *nr = add_res(c, f[1], num(f[2]), num(f[3]));
        for (int i = 4; i < n; i++) {
            int64_t w = num(f[i]);
            if (w >= 0 && w < 9) nr->rest[w] = true;
        }
    } else if (strcmp(f[0], "blackout") == 0 && r && n == 4) {
        add_blackout(r, num(f[2]), num(f[3]));
    } else if (strcmp(f[0], "flaky") == 0 && r && n == 3) {
        add_flaky(r, num(f[2]));
    } else if (strcmp(f[0], "tries") == 0 && r && n == 3) {
        r->tries = num(f[2]);
    } else if (strcmp(f[0], "booking") == 0 && n == 6) {
        put_booking(c, num(f[1]), f[2], num(f[3]), num(f[4]), f[5]);
    }
}

cronicle_client *cronicle_connect(void) {
    cronicle_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->next = 1;
    c->save = true;
    FILE *f = fopen("cronicle_fixture.txt", "r");
    if (!f) return c;
    char line[512];
    while (fgets(line, sizeof line, f)) parse_line(c, line);
    fclose(f);
    return c;
}

void cronicle_disconnect(cronicle_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->nres; i++) {
        free(c->res[i].bl);
        free(c->res[i].flaky);
    }
    free(c->res);
    free(c->hol);
    free(c->bk);
    free(c);
}

static const char *holiday_of(cronicle_client *c, cronicle_date d) {
    const char *annual = NULL;
    for (size_t i = 0; i < c->nhol; i++) {
        const holiday_t *h = &c->hol[i];
        if (h->month != d.month || h->day != d.day) continue;
        if (h->year == d.year) return h->name;
        if (h->year == 0) annual = h->name;
    }
    return annual;
}

static bool closed(cronicle_client *c, const res_t *r, cronicle_date d) {
    return (d.month <= 13 && r->rest[weekday_of(d)]) || holiday_of(c, d) != NULL;
}

/* The blocked and conflict checks of a booking, ignoring booking skip. */
static int screen(cronicle_client *c, const res_t *r, int64_t start, int64_t stop, int64_t skip) {
    int64_t day = start / DAY;
    if ((stop - 1) / DAY != day || start - day * DAY < r->open || stop - day * DAY > r->close) return CRONICLE_BLOCKED;
    if (closed(c, r, of_number(day))) return CRONICLE_BLOCKED;
    for (size_t i = 0; i < r->nbl; i++)
        if (r->bl[i].start < stop && start < r->bl[i].stop) return CRONICLE_BLOCKED;
    for (size_t i = 0; i < c->nbk; i++) {
        const cronicle_booking *b = &c->bk[i];
        if (b->id != skip && strcmp(b->resource, r->name) == 0 && b->start < stop && start < b->stop)
            return CRONICLE_CONFLICT;
    }
    return CRONICLE_OK;
}

static int commit(res_t *r) {
    r->tries++;
    for (size_t i = 0; i < r->nflaky; i++)
        if (r->flaky[i] == r->tries) return CRONICLE_REFUSED;
    return CRONICLE_OK;
}

/* The free windows of r on a day into out, which holds CRONICLE_LIST_MAX spans. */
static int64_t windows(cronicle_client *c, const res_t *r, int64_t day, cronicle_span *out) {
    int64_t lo = day * DAY + r->open, hi = day * DAY + r->close;
    cronicle_span *busy = xrealloc(NULL, (c->nbk + r->nbl + 1) * sizeof *busy);
    size_t nb = 0;
    for (size_t i = 0; i < c->nbk + r->nbl; i++) {
        int64_t a, b;
        if (i < c->nbk) {
            if (strcmp(c->bk[i].resource, r->name) != 0) continue;
            a = c->bk[i].start;
            b = c->bk[i].stop;
        } else {
            a = r->bl[i - c->nbk].start;
            b = r->bl[i - c->nbk].stop;
        }
        if (a < hi && lo < b) {
            busy[nb].start = a > lo ? a : lo;
            busy[nb].stop = b < hi ? b : hi;
            nb++;
        }
    }
    sort_any(busy, nb, sizeof *busy, cmp_span);
    int64_t n = 0, at = lo;
    for (size_t i = 0; i < nb; i++) {
        if (busy[i].start > at && n < CRONICLE_LIST_MAX) {
            out[n].start = at;
            out[n].stop = busy[i].start;
            n++;
        }
        if (busy[i].stop > at) at = busy[i].stop;
    }
    if (at < hi && n < CRONICLE_LIST_MAX) {
        out[n].start = at;
        out[n].stop = hi;
        n++;
    }
    free(busy);
    return n;
}

/* Name check, then existence, as every resource function begins. */
static int open_res(cronicle_client *c, const char *name, res_t **out) {
    if (!valid_name(name)) return CRONICLE_INVALID;
    *out = find_res(c, name);
    return *out ? CRONICLE_OK : CRONICLE_NOT_FOUND;
}

/* The first day on or after day n that a rule picks, or the calendar's end. */
static int64_t first_on(char kind, int64_t arg, int64_t n) {
    if (n >= total_days()) return total_days();
    cronicle_date d = of_number(n);
    if (kind == 'e') return n;
    if (kind == 'f') return d.month == 14 ? n : before_year(d.year) + 364;
    if (kind == 'm') {
        if (d.month <= 13 && d.day <= arg) return n + arg - d.day;
        if (d.month <= 12) return before_year(d.year) + d.month * 28 + arg - 1;
        int64_t v = before_year(d.year + 1) + arg - 1;
        return v < total_days() ? v : total_days();
    }
    for (; n < total_days(); n++) {
        cronicle_date e = of_number(n);
        if (e.month <= 13 && weekday_of(e) == arg) return n;
    }
    return n;
}

int cronicle_@@cr_date(cronicle_client *c, «int64_t year, int64_t month, int64_t day», cronicle_date *out) {
    c->calls++;
    cronicle_date d = {year, month, day};
    if (!ok_date(d)) return done(c, CRONICLE_INVALID);
    *out = d;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_parse_date(cronicle_client *c, «const char *text», cronicle_date *out) {
    c->calls++;
    if (!text || !parse_date_n(text, strlen(text), out)) return done(c, CRONICLE_INVALID);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_format_date(cronicle_client *c, «cronicle_date date», char *out) {
    c->calls++;
    if (!ok_date(date)) return done(c, CRONICLE_INVALID);
    format_date(date, out);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_day_number(cronicle_client *c, «cronicle_date date», int64_t *out) {
    c->calls++;
    if (!ok_date(date)) return done(c, CRONICLE_INVALID);
    *out = number(date);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_date_of(cronicle_client *c, «int64_t day», cronicle_date *out) {
    c->calls++;
    if (!in_calendar(day)) return done(c, CRONICLE_INVALID);
    *out = of_number(day);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_weekday(cronicle_client *c, «cronicle_date date», int64_t *out) {
    c->calls++;
    if (!ok_date(date)) return done(c, CRONICLE_INVALID);
    if (date.month == 14) return done(c, CRONICLE_OUTSIDE);
    *out = weekday_of(date);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_add_days(cronicle_client *c, «cronicle_date date, int64_t days», cronicle_date *out) {
    c->calls++;
    if (!ok_date(date) || !in_range(days, -total_days(), total_days())) return done(c, CRONICLE_INVALID);
    int64_t n = number(date) + days;
    if (!in_calendar(n)) return done(c, CRONICLE_INVALID);
    *out = of_number(n);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_add_months(cronicle_client *c, «cronicle_date date, int64_t months», cronicle_date *out) {
    c->calls++;
    if (!ok_date(date) || date.month == 14 || !in_range(months, -13 * MAX_YEAR, 13 * MAX_YEAR))
        return done(c, CRONICLE_INVALID);
    int64_t m = (date.year - 1) * 13 + date.month - 1 + months;
    if (m < 0 || m >= 13 * MAX_YEAR) return done(c, CRONICLE_INVALID);
    out->year = m / 13 + 1;
    out->month = m % 13 + 1;
    out->day = date.day;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_days_between(cronicle_client *c, «cronicle_date first, cronicle_date last», int64_t *out) {
    c->calls++;
    if (!ok_date(first) || !ok_date(last)) return done(c, CRONICLE_INVALID);
    *out = number(last) - number(first);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_month_length(cronicle_client *c, «int64_t year, int64_t month», int64_t *out) {
    c->calls++;
    if (!in_range(year, 1, MAX_YEAR) || !in_range(month, 1, 14)) return done(c, CRONICLE_INVALID);
    *out = month_len(year, month);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_year_length(cronicle_client *c, «int64_t year», int64_t *out) {
    c->calls++;
    if (!in_range(year, 1, MAX_YEAR)) return done(c, CRONICLE_INVALID);
    *out = is_long(year) ? 366 : 365;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_next_weekday(cronicle_client *c, «cronicle_date date, int64_t weekday», cronicle_date *out) {
    c->calls++;
    if (!ok_date(date) || !in_range(weekday, 0, 8)) return done(c, CRONICLE_INVALID);
    int64_t n = first_on('w', weekday, number(date));
    if (!in_calendar(n)) return done(c, CRONICLE_INVALID);
    *out = of_number(n);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_parse_time(cronicle_client *c, «const char *text», int64_t *out) {
    c->calls++;
    if (!text || !parse_time_n(text, strlen(text), true, out)) return done(c, CRONICLE_INVALID);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_format_time(cronicle_client *c, «int64_t minute», char *out) {
    c->calls++;
    if (!in_range(minute, 0, DAY)) return done(c, CRONICLE_INVALID);
    format_time(minute, out);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_stamp(cronicle_client *c, «cronicle_date date, int64_t minute», int64_t *out) {
    c->calls++;
    if (!ok_date(date) || !in_range(minute, 0, DAY - 1)) return done(c, CRONICLE_INVALID);
    *out = number(date) * DAY + minute;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_stamp_date(cronicle_client *c, «int64_t stamp», cronicle_date *out) {
    c->calls++;
    if (!ok_stamp(stamp)) return done(c, CRONICLE_INVALID);
    *out = of_number(stamp / DAY);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_format_stamp(cronicle_client *c, «int64_t stamp», char *out) {
    c->calls++;
    if (!ok_stamp(stamp)) return done(c, CRONICLE_INVALID);
    char d[CRONICLE_TEXT_MAX], t[CRONICLE_TEXT_MAX];
    format_date(of_number(stamp / DAY), d);
    format_time(stamp % DAY, t);
    snprintf(out, CRONICLE_TEXT_MAX, "%.12s@%.8s", d, t);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_parse_stamp(cronicle_client *c, «const char *text», int64_t *out) {
    c->calls++;
    const char *at = text ? strchr(text, '@') : NULL;
    if (!at || strchr(at + 1, '@')) return done(c, CRONICLE_INVALID);
    cronicle_date d;
    int64_t m;
    if (!parse_date_n(text, (size_t)(at - text), &d) || !parse_time_n(at + 1, strlen(at + 1), false, &m))
        return done(c, CRONICLE_INVALID);
    *out = number(d) * DAY + m;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_occurrences(cronicle_client *c, «const char *rule, cronicle_date first, int64_t count»,
                              cronicle_date *out, int64_t *n_out) {
    c->calls++;
    if (!rule || !ok_date(first) || !in_range(count, 1, 100)) return done(c, CRONICLE_INVALID);
    const char *sp = strchr(rule, ' ');
    char kind = 0;
    int64_t arg = -1;
    if (!sp) {
        if (strcmp(rule, "fold") == 0) kind = 'f';
    } else if (!strchr(sp + 1, ' ')) {
        size_t klen = (size_t)(sp - rule), alen = strlen(sp + 1);
        int64_t v;
        bool num_ok = alen >= 1 && alen <= 4 && (alen == 1 || sp[1] != '0') && digits(sp + 1, alen, &v);
        if (num_ok) arg = v;
        if (klen == 5 && strncmp(rule, "every", 5) == 0 && in_range(arg, 1, 400)) kind = 'e';
        if (klen == 7 && strncmp(rule, "weekday", 7) == 0 && in_range(arg, 0, 8)) kind = 'w';
        if (klen == 8 && strncmp(rule, "monthday", 8) == 0 && in_range(arg, 1, 28)) kind = 'm';
    }
    if (!kind) return done(c, CRONICLE_INVALID);
    int64_t k = 0, n = first_on(kind, arg, number(first));
    while (k < count && n < total_days()) {
        out[k++] = of_number(n);
        n = kind == 'e' ? n + arg : first_on(kind, arg, n + 1);
    }
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_holiday(cronicle_client *c, «cronicle_date date», char *out) {
    c->calls++;
    if (!ok_date(date)) return done(c, CRONICLE_INVALID);
    const char *name = holiday_of(c, date);
    if (!name) return done(c, CRONICLE_NOT_FOUND);
    snprintf(out, CRONICLE_TEXT_MAX, "%s", name);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_holidays(cronicle_client *c, «int64_t year», cronicle_holiday *out, int64_t *n_out) {
    c->calls++;
    if (!in_range(year, 1, MAX_YEAR)) return done(c, CRONICLE_INVALID);
    int64_t k = 0;
    for (int64_t m = 1; m <= 14; m++) {
        for (int64_t d = 1; d <= month_len(year, m); d++) {
            cronicle_date date = {year, m, d};
            const char *name = holiday_of(c, date);
            if (name && k < CRONICLE_LIST_MAX) {
                out[k].date = date;
                snprintf(out[k].name, sizeof out[k].name, "%s", name);
                k++;
            }
        }
    }
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_add_holiday(cronicle_client *c, «cronicle_date date, const char *name») {
    c->calls++;
    if (!ok_date(date) || !valid_name(name)) return done(c, CRONICLE_INVALID);
    if (holiday_of(c, date)) return done(c, CRONICLE_CONFLICT);
    put_holiday(c, date.year, date.month, date.day, name);
    return done(c, CRONICLE_OK);
}

static bool ok_hours(int64_t opens, int64_t closes) {
    return in_range(opens, 0, DAY - 1) && closes > opens && closes <= DAY;
}

int cronicle_@@cr_add_resource(cronicle_client *c, «const char *name, int64_t opens, int64_t closes») {
    c->calls++;
    if (!valid_name(name) || !ok_hours(opens, closes)) return done(c, CRONICLE_INVALID);
    if (find_res(c, name)) return done(c, CRONICLE_CONFLICT);
    add_res(c, name, opens, closes);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_resources(cronicle_client *c, cronicle_name *out, int64_t *n_out) {
    c->calls++;
    sort_any(c->res, c->nres, sizeof *c->res, cmp_res);
    int64_t k = 0;
    for (size_t i = 0; i < c->nres && k < CRONICLE_LIST_MAX; i++, k++)
        snprintf(out[k].name, sizeof out[k].name, "%s", c->res[i].name);
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_hours(cronicle_client *c, «const char *name», int64_t *opens, int64_t *closes) {
    c->calls++;
    res_t *r = NULL;
    int st = open_res(c, name, &r);
    if (st) return done(c, st);
    *opens = r->open;
    *closes = r->close;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_set_hours(cronicle_client *c, «const char *name, int64_t opens, int64_t closes») {
    c->calls++;
    if (!valid_name(name) || !ok_hours(opens, closes)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, name);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    for (size_t i = 0; i < c->nbk; i++) {
        const cronicle_booking *b = &c->bk[i];
        int64_t day = b->start / DAY;
        if (strcmp(b->resource, name) == 0 && (b->start - day * DAY < opens || b->stop - day * DAY > closes))
            return done(c, CRONICLE_CONFLICT);
    }
    r->open = opens;
    r->close = closes;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_rest_days(cronicle_client *c, «const char *name», int64_t *out, int64_t *n_out) {
    c->calls++;
    res_t *r = NULL;
    int st = open_res(c, name, &r);
    if (st) return done(c, st);
    int64_t k = 0;
    for (int64_t w = 0; w < 9; w++)
        if (r->rest[w]) out[k++] = w;
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_set_rest(cronicle_client *c, «const char *name, int64_t weekday, bool resting») {
    c->calls++;
    if (!valid_name(name) || !in_range(weekday, 0, 8)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, name);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    r->rest[weekday] = resting;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_remove_resource(cronicle_client *c, «const char *name») {
    c->calls++;
    res_t *r = NULL;
    int st = open_res(c, name, &r);
    if (st) return done(c, st);
    for (size_t i = 0; i < c->nbk; i++)
        if (strcmp(c->bk[i].resource, name) == 0) return done(c, CRONICLE_CONFLICT);
    free(r->bl);
    free(r->flaky);
    size_t at = (size_t)(r - c->res);
    memmove(r, r + 1, (c->nres - at - 1) * sizeof *r);
    c->nres--;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_add_blackout(cronicle_client *c, «const char *resource, int64_t since, int64_t till») {
    c->calls++;
    if (!valid_name(resource) || !ok_span(since, till)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    for (size_t i = 0; i < r->nbl; i++)
        if (r->bl[i].start < till && since < r->bl[i].stop) return done(c, CRONICLE_CONFLICT);
    for (size_t i = 0; i < c->nbk; i++) {
        const cronicle_booking *b = &c->bk[i];
        if (strcmp(b->resource, resource) == 0 && b->start < till && since < b->stop) return done(c, CRONICLE_CONFLICT);
    }
    add_blackout(r, since, till);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_blackouts(cronicle_client *c, «const char *resource», cronicle_span *out, int64_t *n_out) {
    c->calls++;
    res_t *r = NULL;
    int st = open_res(c, resource, &r);
    if (st) return done(c, st);
    sort_any(r->bl, r->nbl, sizeof *r->bl, cmp_span);
    int64_t k = 0;
    for (size_t i = 0; i < r->nbl && k < CRONICLE_LIST_MAX; i++) out[k++] = r->bl[i];
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_lift_blackout(cronicle_client *c, «const char *resource, int64_t since») {
    c->calls++;
    if (!valid_name(resource) || !ok_stamp(since)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    for (size_t i = 0; i < r->nbl; i++) {
        if (r->bl[i].start == since) {
            memmove(&r->bl[i], &r->bl[i + 1], (r->nbl - i - 1) * sizeof *r->bl);
            r->nbl--;
            return done(c, CRONICLE_OK);
        }
    }
    return done(c, CRONICLE_NOT_FOUND);
}

int cronicle_@@cr_book(cronicle_client *c, «const char *resource, int64_t start, int64_t stop, const char *who»,
                       int64_t *id) {
    c->calls++;
    if (!valid_name(resource) || !ok_span(start, stop) || !valid_name(who)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    int st = screen(c, r, start, stop, 0);
    if (!st) st = commit(r);
    if (st) return done(c, st);
    *id = c->next++;
    put_booking(c, *id, resource, start, stop, who);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_cancel(cronicle_client *c, «int64_t id») {
    c->calls++;
    if (id < 1) return done(c, CRONICLE_INVALID);
    cronicle_booking *b = find_booking(c, id);
    if (!b) return done(c, CRONICLE_NOT_FOUND);
    size_t at = (size_t)(b - c->bk);
    memmove(b, b + 1, (c->nbk - at - 1) * sizeof *b);
    c->nbk--;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_booking(cronicle_client *c, «int64_t id», cronicle_booking *out) {
    c->calls++;
    if (id < 1) return done(c, CRONICLE_INVALID);
    cronicle_booking *b = find_booking(c, id);
    if (!b) return done(c, CRONICLE_NOT_FOUND);
    *out = *b;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_bookings(cronicle_client *c, «const char *resource, int64_t since, int64_t till, int64_t limit»,
                           cronicle_booking *out, int64_t *n_out) {
    c->calls++;
    if (!valid_name(resource) || !in_range(since, 0, max_stamp()) || !in_range(till, since, max_stamp()) ||
        !in_range(limit, 1, PAGE))
        return done(c, CRONICLE_INVALID);
    if (!find_res(c, resource)) return done(c, CRONICLE_NOT_FOUND);
    size_t n;
    cronicle_booking *bs = bookings_of(c, resource, &n);
    int64_t k = 0;
    for (size_t i = 0; i < n && k < limit; i++)
        if (bs[i].start >= since && bs[i].start < till) out[k++] = bs[i];
    free(bs);
    *n_out = k;
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_check(cronicle_client *c, «const char *resource, int64_t start, int64_t stop») {
    c->calls++;
    if (!valid_name(resource) || !ok_span(start, stop)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    return done(c, screen(c, r, start, stop, 0));
}

int cronicle_@@cr_free_windows(cronicle_client *c, «const char *resource, cronicle_date date», cronicle_span *out,
                               int64_t *n_out) {
    c->calls++;
    if (!valid_name(resource) || !ok_date(date)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    if (closed(c, r, date)) return done(c, CRONICLE_BLOCKED);
    *n_out = windows(c, r, number(date), out);
    return done(c, CRONICLE_OK);
}

int cronicle_@@cr_first_fit(cronicle_client *c, «const char *resource, int64_t since, int64_t length», int64_t *out) {
    c->calls++;
    if (!valid_name(resource) || !ok_stamp(since) || !in_range(length, 1, DAY)) return done(c, CRONICLE_INVALID);
    res_t *r = find_res(c, resource);
    if (!r) return done(c, CRONICLE_NOT_FOUND);
    cronicle_span *w = xrealloc(NULL, CRONICLE_LIST_MAX * sizeof *w);
    int64_t first = since / DAY;
    for (int64_t day = first; day < first + SEARCH_DAYS && day < total_days(); day++) {
        if (closed(c, r, of_number(day))) continue;
        int64_t n = windows(c, r, day, w);
        for (int64_t i = 0; i < n; i++) {
            int64_t s = w[i].start > since ? w[i].start : since;
            if (w[i].stop - s >= length) {
                free(w);
                *out = s;
                return done(c, CRONICLE_OK);
            }
        }
    }
    free(w);
    return done(c, CRONICLE_NOT_FOUND);
}

int cronicle_@@cr_move(cronicle_client *c, «int64_t id, int64_t start») {
    c->calls++;
    if (id < 1 || !ok_stamp(start)) return done(c, CRONICLE_INVALID);
    cronicle_booking *b = find_booking(c, id);
    if (!b) return done(c, CRONICLE_NOT_FOUND);
    res_t *r = find_res(c, b->resource);
    int64_t stop = start + b->stop - b->start;
    int st = r ? screen(c, r, start, stop, id) : CRONICLE_NOT_FOUND;
    if (!st) st = commit(r);
    if (st) return done(c, st);
    b->start = start;
    b->stop = stop;
    return done(c, CRONICLE_OK);
}
