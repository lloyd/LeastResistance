#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"
#include "liftlog.h"

#define TAPE "lift"
#define SCAN 100
#define PAGE 50
#define SET_BATCH 20
#define EX_BATCH 50
#define LAST_DAY 100000
#define KEY_LEN (KVTAPE_KEY_MAX + 1)
#define MAX_LINE 200
#define MAX_TOKENS (MAX_LINE + 2)
#define WORD_LEN 256

static void die(const char *what, int st) {
    fprintf(stderr, "%s failed with status %d\n", what, st);
    exit(1);
}

static void *grow(void *p, size_t n, size_t width) {
    void *q = realloc(p, (n ? n : 1) * width);
    if (!q) die("realloc", 0);
    return q;
}

static const char *kind_name(int st) {
    static const char *names[] = {"ok",           "invalid", "not_found",    "conflict",  "denied",
                                  "unauthorized", "expired", "rate_limited", "retryable", "failed"};
    return st >= 0 && st <= LIFTLOG_FAILED ? names[st] : "unknown";
}

static int cmp_int64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

/* ---- The index: live keys kept sorted bytewise, as the tape scans them. */

typedef struct {
    char key[KEY_LEN];
    int64_t value;
} entry_t;

typedef struct {
    entry_t *items;
    size_t n, cap;
} keyset_t;

/* The position of the first key not below key. */
static size_t ks_lower(const keyset_t *ks, const char *key) {
    size_t lo = 0, hi = ks->n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (strcmp(ks->items[mid].key, key) < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

static entry_t *ks_find(const keyset_t *ks, const char *key) {
    size_t i = ks_lower(ks, key);
    return i < ks->n && strcmp(ks->items[i].key, key) == 0 ? &ks->items[i] : NULL;
}

static void ks_set(keyset_t *ks, const char *key, int64_t value) {
    size_t i = ks_lower(ks, key);
    if (i < ks->n && strcmp(ks->items[i].key, key) == 0) {
        ks->items[i].value = value;
        return;
    }
    if (ks->n == ks->cap) {
        ks->cap = ks->cap ? ks->cap * 2 : 64;
        ks->items = grow(ks->items, ks->cap, sizeof *ks->items);
    }
    memmove(ks->items + i + 1, ks->items + i, (ks->n - i) * sizeof *ks->items);
    snprintf(ks->items[i].key, KEY_LEN, "%s", key);
    ks->items[i].value = value;
    ks->n++;
}

static int64_t ks_get(const keyset_t *ks, const char *key) {
    const entry_t *e = ks_find(ks, key);
    return e ? e->value : 0;
}

static bool has_prefix(const char *s, const char *prefix) { return strncmp(s, prefix, strlen(prefix)) == 0; }

/* Removes every key with the prefix; a whole key is its own prefix here. */
static void ks_del_prefix(keyset_t *ks, const char *prefix) {
    size_t i = ks_lower(ks, prefix), j = i;
    while (j < ks->n && has_prefix(ks->items[j].key, prefix)) j++;
    memmove(ks->items + i, ks->items + j, (ks->n - j) * sizeof *ks->items);
    ks->n -= j - i;
}

static void ks_del(keyset_t *ks, const char *key) {
    size_t i = ks_lower(ks, key);
    if (i < ks->n && strcmp(ks->items[i].key, key) == 0) {
        memmove(ks->items + i, ks->items + i + 1, (ks->n - i - 1) * sizeof *ks->items);
        ks->n--;
    }
}

static keyset_t ks_copy(const keyset_t *ks) {
    keyset_t out = {grow(NULL, ks->n, sizeof *ks->items), ks->n, ks->n};
    if (ks->n) memcpy(out.items, ks->items, ks->n * sizeof *ks->items);
    return out;
}

static liftlog_client *site;
static kvtape_client *store;
static char handle[WORD_LEN], password[WORD_LEN], token[LIFTLOG_TOKEN_MAX + 1];
static keyset_t keys;

static void relogin(void) {
    int st = liftlog_@@ll_login(site, «handle, password», token);
    if (st != LIFTLOG_OK) die("login", st);
}

/* Rides out a failure that only means "try again": the rate limit or an
   expired token. Returns whether the caller should repeat its call. */
static bool again(int st) {
    if (st == LIFTLOG_EXPIRED) {
        relogin();
        return true;
    }
    if (st != LIFTLOG_RATE_LIMITED) return false;
    int64_t ticks = 0;
    while ((st = liftlog_@@ll_retry_after(site, «token», &ticks)) == LIFTLOG_EXPIRED) relogin();
    if (st != LIFTLOG_OK) die("retry_after", st);
    if (ticks > 0) {
        while ((st = liftlog_@@ll_wait(site, «token, ticks»)) == LIFTLOG_EXPIRED) relogin();
        if (st != LIFTLOG_OK) die("wait", st);
    }
    return true;
}

static void load_index(void) {
    char after[KEY_LEN] = "";
    kvtape_entry got[SCAN];
    for (;;) {
        int64_t count = 0;
        int st = kvtape_@@scan(store, «TAPE, "", after, SCAN», got, &count);
        if (st == KVTAPE_NOT_FOUND) {
            st = kvtape_@@create(store, «TAPE»);
            if (st != KVTAPE_OK) die("create", st);
            return;
        }
        if (st != KVTAPE_OK) die("scan", st);
        for (int64_t i = 0; i < count; i++) ks_set(&keys, got[i].key, got[i].value);
        if (count < SCAN) return;
        snprintf(after, sizeof after, "%s", got[count - 1].key);
    }
}

/* Makes the tape hold want, writing only what differs, in key order. Takes
   want over as the new copy. */
static int write_index(keyset_t *want) {
    size_t i = 0, j = 0;
    int writes = 0;
    while (i < keys.n || j < want->n) {
        int c = i == keys.n ? 1 : j == want->n ? -1 : strcmp(keys.items[i].key, want->items[j].key);
        int st = KVTAPE_OK;
        int64_t offset = 0;
        if (c < 0) {
            const char *k = keys.items[i++].key;
            st = kvtape_@@remove(store, «TAPE, k», &offset);
        } else if (c > 0 || keys.items[i].value != want->items[j].value) {
            const char *k = want->items[j].key;
            int64_t v = want->items[j].value;
            st = kvtape_@@put(store, «TAPE, k, v», &offset);
            i += c == 0;
            j++;
        } else {
            i++;
            j++;
            continue;
        }
        if (st != KVTAPE_OK) die("write", st);
        writes++;
    }
    free(keys.items);
    keys = *want;
    return writes;
}

/* The ids of the athlete's indexed workouts, ascending by key. */
static int64_t *workouts_of(int64_t athlete, size_t *n) {
    int64_t *out = NULL;
    *n = 0;
    for (size_t i = ks_lower(&keys, "w:"); i < keys.n && has_prefix(keys.items[i].key, "w:"); i++) {
        if (keys.items[i].value != athlete) continue;
        out = grow(out, *n + 1, sizeof *out);
        out[(*n)++] = strtoll(keys.items[i].key + 2, NULL, 10);
    }
    return out;
}

static void forget_workout(keyset_t *want, int64_t w) {
    char key[KEY_LEN];
    const char *tags[] = {"w", "d", "n"};
    for (int k = 0; k < 3; k++) {
        snprintf(key, sizeof key, "%s:%" PRId64, tags[k], w);
        ks_del(want, key);
    }
    snprintf(key, sizeof key, "l:%" PRId64 ":", w);
    ks_del_prefix(want, key);
}

static void track(const char *h) {
    char key[WORD_LEN + 8];
    snprintf(key, sizeof key, "ath:%s", h);
    if (ks_find(&keys, key)) {
        printf("track %s: already tracked\n", h);
        return;
    }
    liftlog_athlete a;
    int st;
    while (again(st = liftlog_@@ll_athlete_find(site, «token, h», &a))) {
    }
    if (st != LIFTLOG_OK) {
        printf("track %s: %s\n", h, kind_name(st));
        return;
    }
    keyset_t want = ks_copy(&keys);
    ks_set(&want, key, a.id);
    write_index(&want);
    printf("track %s: tracked as %" PRId64 "\n", h, a.id);
}

static void untrack(const char *h) {
    char key[WORD_LEN + 8];
    snprintf(key, sizeof key, "ath:%s", h);
    const entry_t *e = ks_find(&keys, key);
    if (!e) {
        printf("untrack %s: not tracked\n", h);
        return;
    }
    size_t n = 0;
    int64_t *gone = workouts_of(e->value, &n);
    keyset_t want = ks_copy(&keys);
    for (size_t i = 0; i < n; i++) forget_workout(&want, gone[i]);
    ks_del(&want, key);
    write_index(&want);
    free(gone);
    printf("untrack %s: removed %zu workouts\n", h, n);
}

/* Lists all of the athlete's workouts, or returns a failure status. */
static int list_workouts(int64_t athlete, liftlog_workout **items, size_t *n) {
    char cursor[LIFTLOG_CURSOR_MAX + 1] = "";
    *items = NULL;
    *n = 0;
    do {
        *items = grow(*items, *n + PAGE, sizeof **items);
        liftlog_workout *out = *items + *n;
        int64_t got = 0;
        char next[LIFTLOG_CURSOR_MAX + 1];
        int st;
        while (again(st = liftlog_@@ll_workouts_list(site, «token, athlete, 0, LAST_DAY, cursor, PAGE», out, &got, next))) {
        }
        if (st != LIFTLOG_OK) return st;
        *n += (size_t)got;
        snprintf(cursor, sizeof cursor, "%s", next);
    } while (cursor[0]);
    return LIFTLOG_OK;
}

static bool has_id(const int64_t *xs, size_t n, int64_t x) {
    for (size_t i = 0; i < n; i++) {
        if (xs[i] == x) return true;
    }
    return false;
}

static void add_to(keyset_t *want, int64_t w, int64_t e, char field, int64_t v, bool top) {
    char key[KEY_LEN];
    snprintf(key, sizeof key, "l:%" PRId64 ":%" PRId64 ":%c", w, e, field);
    int64_t old = ks_get(want, key);
    ks_set(want, key, top ? (v > old ? v : old) : old + v);
}

static void refresh(void) {
    keyset_t want = ks_copy(&keys);
    int64_t *read = NULL;
    size_t nread = 0;
    char key[KEY_LEN];
    for (size_t t = ks_lower(&keys, "ath:"); t < keys.n && has_prefix(keys.items[t].key, "ath:"); t++) {
        const char *h = keys.items[t].key + 4;
        int64_t athlete = keys.items[t].value;
        liftlog_workout *listed = NULL;
        size_t nlisted = 0;
        int st = list_workouts(athlete, &listed, &nlisted);
        if (st != LIFTLOG_OK) {
            printf("refresh %s: %s\n", h, kind_name(st));
            free(listed);
            continue;
        }
        size_t nindexed = 0;
        int64_t *indexed = workouts_of(athlete, &nindexed);
        int fresh = 0, changed = 0, gone = 0, kept = 0;
        for (size_t i = 0; i < nindexed; i++) {
            bool seen = false;
            for (size_t j = 0; j < nlisted && !seen; j++) seen = listed[j].id == indexed[i];
            if (!seen) {
                gone++;
                forget_workout(&want, indexed[i]);
            }
        }
        for (size_t j = 0; j < nlisted; j++) {
            const liftlog_workout *w = &listed[j];
            if (has_id(indexed, nindexed, w->id)) {
                char nkey[KEY_LEN];
                snprintf(key, sizeof key, "d:%" PRId64, w->id);
                snprintf(nkey, sizeof nkey, "n:%" PRId64, w->id);
                if (ks_get(&keys, key) == w->day && ks_get(&keys, nkey) == w->sets) {
                    kept++;
                    continue;
                }
                changed++;
            } else {
                fresh++;
            }
            forget_workout(&want, w->id);
            snprintf(key, sizeof key, "w:%" PRId64, w->id);
            ks_set(&want, key, athlete);
            snprintf(key, sizeof key, "d:%" PRId64, w->id);
            ks_set(&want, key, w->day);
            snprintf(key, sizeof key, "n:%" PRId64, w->id);
            ks_set(&want, key, w->sets);
            if (w->sets > 0) {
                read = grow(read, nread + 1, sizeof *read);
                read[nread++] = w->id;
            }
        }
        printf("refresh %s: %d new, %d changed, %d gone, %d kept\n", h, fresh, changed, gone, kept);
        free(indexed);
        free(listed);
    }
    if (nread) qsort(read, nread, sizeof *read, cmp_int64);
    liftlog_set *sets = NULL;
    size_t nsets = 0;
    liftlog_set *buf = grow(NULL, (size_t)LIFTLOG_SET_BATCH_MAX * LIFTLOG_SETS_MAX, sizeof *buf);
    for (size_t i = 0; i < nread; i += SET_BATCH) {
        const int64_t *ids = read + i;
        int64_t n = (int64_t)(nread - i < SET_BATCH ? nread - i : SET_BATCH);
        int64_t got = 0;
        int st;
        while (again(st = liftlog_@@ll_sets_for_workouts(site, «token, ids, n», buf, &got))) {
        }
        if (st != LIFTLOG_OK) die("sets_for_workouts", st);
        sets = grow(sets, nsets + (size_t)got, sizeof *sets);
        if (got) memcpy(sets + nsets, buf, (size_t)got * sizeof *buf);
        nsets += (size_t)got;
    }
    free(buf);
    int64_t *unknown = NULL;
    size_t nunknown = 0;
    for (size_t i = 0; i < nsets; i++) {
        bool known = has_id(unknown, nunknown, sets[i].exercise);
        for (size_t k = ks_lower(&keys, "ex:"); !known && k < keys.n && has_prefix(keys.items[k].key, "ex:"); k++) {
            known = keys.items[k].value == sets[i].exercise;
        }
        if (!known) {
            unknown = grow(unknown, nunknown + 1, sizeof *unknown);
            unknown[nunknown++] = sets[i].exercise;
        }
    }
    if (nunknown) qsort(unknown, nunknown, sizeof *unknown, cmp_int64);
    liftlog_exercise fetched[EX_BATCH];
    for (size_t i = 0; i < nunknown; i += EX_BATCH) {
        const int64_t *ids = unknown + i;
        int64_t n = (int64_t)(nunknown - i < EX_BATCH ? nunknown - i : EX_BATCH);
        int64_t got = 0;
        int st;
        while (again(st = liftlog_@@ll_exercises_get_many(site, «token, ids, n», fetched, &got))) {
        }
        if (st != LIFTLOG_OK) die("exercises_get_many", st);
        for (int64_t k = 0; k < got; k++) {
            snprintf(key, sizeof key, "ex:%s", fetched[k].name);
            ks_set(&want, key, fetched[k].id);
        }
    }
    for (size_t i = 0; i < nsets; i++) {
        const liftlog_set *x = &sets[i];
        add_to(&want, x->workout, x->exercise, 's', 1, false);
        add_to(&want, x->workout, x->exercise, 'r', x->reps, false);
        add_to(&want, x->workout, x->exercise, 'v', x->grams * x->reps, false);
        add_to(&want, x->workout, x->exercise, 't', x->grams, true);
    }
    printf("refresh: %d writes\n", write_index(&want));
    free(read);
    free(sets);
    free(unknown);
}

/* ---- The tables. Names point into the keys, so tables die with them. */

typedef struct {
    const char *athlete, *exercise;
    int64_t workout, day, eid, sets, reps, volume, top;
} row_t;

typedef struct {
    row_t *rows;
    size_t n;
} table_t;

static table_t workouts_table, lifts_table;

static const char *name_of(const char *prefix, int64_t id) {
    size_t skip = strlen(prefix);
    for (size_t i = ks_lower(&keys, prefix); i < keys.n && has_prefix(keys.items[i].key, prefix); i++) {
        if (keys.items[i].value == id) return keys.items[i].key + skip;
    }
    return "";
}

static int cmp_rows(const void *a, const void *b) {
    const row_t *x = a, *y = b;
    if (x->workout != y->workout) return x->workout < y->workout ? -1 : 1;
    return (x->eid > y->eid) - (x->eid < y->eid);
}

static row_t *workout_row(int64_t w) {
    if (!workouts_table.n) return NULL;
    row_t probe = {.workout = w};
    return bsearch(&probe, workouts_table.rows, workouts_table.n, sizeof(row_t), cmp_rows);
}

static void build_tables(void) {
    free(workouts_table.rows);
    free(lifts_table.rows);
    workouts_table = (table_t){NULL, 0};
    lifts_table = (table_t){NULL, 0};
    char key[KEY_LEN];
    for (size_t i = ks_lower(&keys, "w:"); i < keys.n && has_prefix(keys.items[i].key, "w:"); i++) {
        row_t r = {name_of("ath:", keys.items[i].value), "", strtoll(keys.items[i].key + 2, NULL, 10), 0, 0, 0, 0, 0, 0};
        snprintf(key, sizeof key, "d:%" PRId64, r.workout);
        r.day = ks_get(&keys, key);
        snprintf(key, sizeof key, "n:%" PRId64, r.workout);
        r.sets = ks_get(&keys, key);
        workouts_table.rows = grow(workouts_table.rows, workouts_table.n + 1, sizeof r);
        workouts_table.rows[workouts_table.n++] = r;
    }
    if (workouts_table.n) qsort(workouts_table.rows, workouts_table.n, sizeof(row_t), cmp_rows);
    for (size_t i = ks_lower(&keys, "l:"); i < keys.n && has_prefix(keys.items[i].key, "l:"); i++) {
        int64_t w = 0, e = 0;
        char field = 0;
        if (sscanf(keys.items[i].key, "l:%" SCNd64 ":%" SCNd64 ":%c", &w, &e, &field) != 3) continue;
        row_t *last = lifts_table.n ? &lifts_table.rows[lifts_table.n - 1] : NULL;
        if (!last || last->workout != w || last->eid != e) {
            const row_t *owner = workout_row(w);
            if (!owner) continue;
            row_t r = {owner->athlete, name_of("ex:", e), w, owner->day, e, 0, 0, 0, 0};
            lifts_table.rows = grow(lifts_table.rows, lifts_table.n + 1, sizeof r);
            lifts_table.rows[lifts_table.n++] = r;
            last = &lifts_table.rows[lifts_table.n - 1];
        }
        int64_t v = keys.items[i].value;
        if (field == 's') last->sets = v;
        if (field == 'r') last->reps = v;
        if (field == 'v') last->volume = v;
        if (field == 't') last->top = v;
    }
    if (lifts_table.n) qsort(lifts_table.rows, lifts_table.n, sizeof(row_t), cmp_rows);
    for (size_t i = 0; i < lifts_table.n; i++) {
        const row_t *l = &lifts_table.rows[i];
        row_t *owner = workout_row(l->workout);
        if (!owner) continue;
        owner->reps += l->reps;
        owner->volume += l->volume;
        if (l->top > owner->top) owner->top = l->top;
    }
}

/* ---- Queries. */

enum { T_INT, T_NAME, T_WORD, T_KEYWORD, T_SYMBOL, T_END };
enum { TY_NONE, TY_INT, TY_NAME };
enum { N_INT, N_NAME, N_ATTR, N_AGG, N_MINUS, N_NOT, N_BIN };
enum { C_SELECT, C_WHERE, C_ORDER };

typedef struct {
    int kind;
    char text[MAX_LINE + 1];
    int col;
} token_t;

typedef struct node {
    int op;
    char text[MAX_LINE + 1];
    int64_t n;
    int col;
    struct node *l, *r;
} node_t;

typedef struct {
    node_t *items[MAX_TOKENS];
    int nitems;
    bool lifts;
    node_t *where;
    int where_col;
    const token_t *group[MAX_TOKENS];
    int ngroup;
    node_t *order[MAX_TOKENS];
    bool desc[MAX_TOKENS];
    int norder;
    bool has_limit;
    int64_t limit;
} query_t;

typedef struct {
    int64_t n;
    const char *s;
} value_t;

/* A row the where condition kept, with its place in the table. */
typedef struct {
    const row_t *row;
    size_t pos;
} kept_t;

static const char *const keywords[] = {"select", "from", "where", "group", "by",  "order", "asc",
                                       "desc",   "limit", "and",  "or",    "not", "count", "sum",
                                       "min",    "max",  "avg",   "workouts", "lifts"};

static token_t toks[MAX_TOKENS];
static int ntoks, pos;
static node_t pool[MAX_TOKENS];
static int npool;
static bool failed;
static char problem[2 * MAX_LINE];

/* Records the first problem only; the parser unwinds by returning NULL. */
static void fail_at(int col, const char *what, const char *text) {
    if (failed) return;
    failed = true;
    snprintf(problem, sizeof problem, "error at %d: %s%s", col, what, text);
}

static bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }
static bool is_word_start(char ch) { return (ch >= 'a' && ch <= 'z') || ch == '_'; }
static bool is_word_char(char ch) { return is_word_start(ch) || is_digit(ch); }

static bool tokenize(const char *line) {
    int n = (int)strlen(line), i = 0;
    ntoks = 0;
    while (i < n) {
        char ch = line[i];
        if (ch == ' ') {
            i++;
            continue;
        }
        int j = i + 1, kind = T_SYMBOL;
        if (is_digit(ch)) {
            while (j < n && is_digit(line[j])) j++;
            if (j - i > 15) {
                fail_at(i + 1, "bad token", "");
                return false;
            }
            kind = T_INT;
        } else if (is_word_start(ch)) {
            while (j < n && is_word_char(line[j])) j++;
            kind = T_WORD;
            for (size_t k = 0; k < sizeof keywords / sizeof *keywords; k++) {
                if ((int)strlen(keywords[k]) == j - i && strncmp(keywords[k], line + i, (size_t)(j - i)) == 0) {
                    kind = T_KEYWORD;
                }
            }
        } else if (ch == '\'') {
            while (j < n && is_word_char(line[j])) j++;
            if (j >= n || line[j] != '\'' || j - i < 2 || j - i > 25) {
                fail_at(i + 1, "bad token", "");
                return false;
            }
            j++;
            kind = T_NAME;
        } else if (i + 1 < n && line[i + 1] == '=' && (ch == '!' || ch == '<' || ch == '>')) {
            j = i + 2;
        } else if (!strchr(",()*+-/%=<>", ch)) {
            fail_at(i + 1, "bad token", "");
            return false;
        }
        token_t *t = &toks[ntoks++];
        t->kind = kind;
        t->col = i + 1;
        snprintf(t->text, sizeof t->text, "%.*s", j - i, line + i);
        i = j;
    }
    toks[ntoks].kind = T_END;
    toks[ntoks].col = n + 1;
    snprintf(toks[ntoks].text, sizeof toks[ntoks].text, "end");
    ntoks++;
    return true;
}

/* Recursive descent. The grammar needs one token of lookahead, so the first
   token no rule accepts is the first one no query can continue with. */

static bool at(const char *text) {
    return (toks[pos].kind == T_KEYWORD || toks[pos].kind == T_SYMBOL) && strcmp(toks[pos].text, text) == 0;
}

static void *unexpected(void) {
    fail_at(toks[pos].col, "unexpected ", toks[pos].text);
    return NULL;
}

static bool reject(void) {
    unexpected();
    return false;
}

static bool expect(const char *text) {
    if (at(text)) {
        pos++;
        return true;
    }
    unexpected();
    return false;
}

static node_t *make(int op, const token_t *t, node_t *l, node_t *r) {
    node_t *e = &pool[npool++];
    e->op = op;
    e->col = t->col;
    snprintf(e->text, sizeof e->text, "%s", t->text);
    e->n = 0;
    e->l = l;
    e->r = r;
    return e;
}

static node_t *expr(void);

static node_t *unary(void) {
    const token_t *t = &toks[pos];
    if (at("-")) {
        pos++;
        node_t *x = unary();
        return x ? make(N_MINUS, t, x, NULL) : NULL;
    }
    if (t->kind == T_INT || t->kind == T_NAME || t->kind == T_WORD) {
        pos++;
        node_t *e = make(t->kind == T_INT ? N_INT : t->kind == T_NAME ? N_NAME : N_ATTR, t, NULL, NULL);
        if (t->kind == T_INT) e->n = strtoll(t->text, NULL, 10);
        if (t->kind == T_NAME) snprintf(e->text, sizeof e->text, "%.*s", (int)strlen(t->text) - 2, t->text + 1);
        return e;
    }
    if (at("(")) {
        pos++;
        node_t *e = expr();
        return e && expect(")") ? e : NULL;
    }
    if (at("count")) {
        pos++;
        return expect("(") && expect("*") && expect(")") ? make(N_AGG, t, NULL, NULL) : NULL;
    }
    if (at("sum") || at("min") || at("max") || at("avg")) {
        pos++;
        if (!expect("(")) return NULL;
        node_t *e = expr();
        return e && expect(")") ? make(N_AGG, t, e, NULL) : NULL;
    }
    return unexpected();
}

static node_t *term(void) {
    node_t *left = unary();
    while (left && (at("*") || at("/") || at("%"))) {
        const token_t *t = &toks[pos++];
        node_t *right = unary();
        left = right ? make(N_BIN, t, left, right) : NULL;
    }
    return left;
}

static node_t *sum(void) {
    node_t *left = term();
    while (left && (at("+") || at("-"))) {
        const token_t *t = &toks[pos++];
        node_t *right = term();
        left = right ? make(N_BIN, t, left, right) : NULL;
    }
    return left;
}

static bool at_comparison(void) { return at("=") || at("!=") || at("<") || at("<=") || at(">") || at(">="); }

static node_t *neg(void) {
    if (at("not")) {
        const token_t *t = &toks[pos++];
        node_t *x = neg();
        return x ? make(N_NOT, t, x, NULL) : NULL;
    }
    node_t *left = sum();
    if (!left || !at_comparison()) return left;
    const token_t *t = &toks[pos++];
    node_t *right = sum();
    return right ? make(N_BIN, t, left, right) : NULL;
}

static node_t *conjunction(void) {
    node_t *left = neg();
    while (left && at("and")) {
        const token_t *t = &toks[pos++];
        node_t *right = neg();
        left = right ? make(N_BIN, t, left, right) : NULL;
    }
    return left;
}

static node_t *expr(void) {
    node_t *left = conjunction();
    while (left && at("or")) {
        const token_t *t = &toks[pos++];
        node_t *right = conjunction();
        left = right ? make(N_BIN, t, left, right) : NULL;
    }
    return left;
}

static bool parse(query_t *q) {
    memset(q, 0, sizeof *q);
    pos = 0;
    npool = 0;
    if (!expect("select")) return false;
    for (;;) {
        node_t *e = expr();
        if (!e) return false;
        q->items[q->nitems++] = e;
        if (!at(",")) break;
        pos++;
    }
    if (!expect("from")) return false;
    if (!at("workouts") && !at("lifts")) return reject();
    q->lifts = at("lifts");
    pos++;
    if (at("where")) {
        q->where_col = toks[pos++].col;
        q->where = expr();
        if (!q->where) return false;
    }
    if (at("group")) {
        pos++;
        if (!expect("by")) return false;
        for (;;) {
            if (toks[pos].kind != T_WORD) return reject();
            q->group[q->ngroup++] = &toks[pos++];
            if (!at(",")) break;
            pos++;
        }
    }
    if (at("order")) {
        pos++;
        if (!expect("by")) return false;
        for (;;) {
            node_t *e = expr();
            if (!e) return false;
            q->desc[q->norder] = at("desc");
            if (at("asc") || at("desc")) pos++;
            q->order[q->norder++] = e;
            if (!at(",")) break;
            pos++;
        }
    }
    if (at("limit")) {
        pos++;
        if (toks[pos].kind != T_INT) return reject();
        q->has_limit = true;
        q->limit = strtoll(toks[pos++].text, NULL, 10);
    }
    if (toks[pos].kind != T_END) return reject();
    return true;
}

static bool has_aggregate(const node_t *e) {
    if (!e) return false;
    return e->op == N_AGG || has_aggregate(e->l) || has_aggregate(e->r);
}

static int attr_type(bool lifts, const char *name) {
    if (strcmp(name, "athlete") == 0 || (lifts && strcmp(name, "exercise") == 0)) return TY_NAME;
    const char *ints[] = {"workout", "day", "sets", "reps", "volume", "top"};
    for (int i = 0; i < 6; i++) {
        if (strcmp(name, ints[i]) == 0) return TY_INT;
    }
    return TY_NONE;
}

static const query_t *checked;
static bool aggregated;

static bool grouped(const char *name) {
    for (int i = 0; i < checked->ngroup; i++) {
        if (strcmp(checked->group[i]->text, name) == 0) return true;
    }
    return false;
}

static bool is_comparison(const char *op) {
    return strcmp(op, "=") == 0 || strcmp(op, "!=") == 0 || strcmp(op, "<") == 0 || strcmp(op, "<=") == 0 ||
           strcmp(op, ">") == 0 || strcmp(op, ">=") == 0;
}

/* The expression's type, or TY_NONE after recording its first problem. */
static int typed(const node_t *e, int clause, bool inside) {
    int a, b;
    switch (e->op) {
    case N_INT:
        return TY_INT;
    case N_NAME:
        return TY_NAME;
    case N_ATTR:
        a = attr_type(checked->lifts, e->text);
        if (a == TY_NONE) {
            fail_at(e->col, "unknown attribute ", e->text);
        } else if (aggregated && clause != C_WHERE && !inside && !grouped(e->text)) {
            fail_at(e->col, "ungrouped attribute ", e->text);
            a = TY_NONE;
        }
        return a;
    case N_AGG:
        a = e->l ? typed(e->l, clause, true) : TY_INT;
        if (a == TY_NONE) return TY_NONE;
        if (inside || clause == C_WHERE || (clause == C_ORDER && !aggregated)) {
            fail_at(e->col, "misplaced aggregate", "");
            return TY_NONE;
        }
        if (a != TY_INT) {
            fail_at(e->col, "type mismatch", "");
            return TY_NONE;
        }
        return TY_INT;
    case N_MINUS:
    case N_NOT:
        a = typed(e->l, clause, inside);
        if (a == TY_NAME) fail_at(e->col, "type mismatch", "");
        return a == TY_INT ? TY_INT : TY_NONE;
    default:
        break;
    }
    a = typed(e->l, clause, inside);
    if (a == TY_NONE) return TY_NONE;
    b = typed(e->r, clause, inside);
    if (b == TY_NONE) return TY_NONE;
    if (is_comparison(e->text) ? a != b : (a != TY_INT || b != TY_INT)) {
        fail_at(e->col, "type mismatch", "");
        return TY_NONE;
    }
    return TY_INT;
}

static bool check(const query_t *q) {
    checked = q;
    aggregated = q->ngroup > 0;
    for (int i = 0; i < q->nitems; i++) aggregated = aggregated || has_aggregate(q->items[i]);
    for (int i = 0; i < q->nitems; i++) {
        if (typed(q->items[i], C_SELECT, false) == TY_NONE) return false;
    }
    if (q->where) {
        int t = typed(q->where, C_WHERE, false);
        if (t == TY_NONE) return false;
        if (t != TY_INT) {
            fail_at(q->where_col, "type mismatch", "");
            return false;
        }
    }
    for (int i = 0; i < q->ngroup; i++) {
        if (attr_type(q->lifts, q->group[i]->text) == TY_NONE) {
            fail_at(q->group[i]->col, "unknown attribute ", q->group[i]->text);
            return false;
        }
    }
    for (int i = 0; i < q->norder; i++) {
        if (typed(q->order[i], C_ORDER, false) == TY_NONE) return false;
    }
    return true;
}

static value_t attr(const row_t *r, const char *name) {
    if (strcmp(name, "athlete") == 0) return (value_t){0, r->athlete};
    if (strcmp(name, "exercise") == 0) return (value_t){0, r->exercise};
    if (strcmp(name, "workout") == 0) return (value_t){r->workout, NULL};
    if (strcmp(name, "day") == 0) return (value_t){r->day, NULL};
    if (strcmp(name, "sets") == 0) return (value_t){r->sets, NULL};
    if (strcmp(name, "reps") == 0) return (value_t){r->reps, NULL};
    if (strcmp(name, "volume") == 0) return (value_t){r->volume, NULL};
    return (value_t){r->top, NULL};
}

static int compare(value_t a, value_t b) {
    if (a.s || b.s) {
        int c = strcmp(a.s ? a.s : "", b.s ? b.s : "");
        return (c > 0) - (c < 0);
    }
    return (a.n > b.n) - (a.n < b.n);
}

static value_t number(int64_t n) { return (value_t){n, NULL}; }

static value_t evaluate(const node_t *e, const row_t *row, const kept_t *group, size_t ngroup) {
    switch (e->op) {
    case N_INT:
        return number(e->n);
    case N_NAME:
        return (value_t){0, e->text};
    case N_ATTR:
        return attr(row, e->text);
    case N_AGG: {
        if (strcmp(e->text, "count") == 0) return number((int64_t)ngroup);
        if (ngroup == 0) return number(0);
        int64_t total = 0, lo = 0, hi = 0;
        for (size_t i = 0; i < ngroup; i++) {
            int64_t v = evaluate(e->l, group[i].row, NULL, 0).n;
            total += v;
            if (i == 0 || v < lo) lo = v;
            if (i == 0 || v > hi) hi = v;
        }
        if (strcmp(e->text, "min") == 0) return number(lo);
        if (strcmp(e->text, "max") == 0) return number(hi);
        if (strcmp(e->text, "sum") == 0) return number(total);
        int64_t n = (int64_t)ngroup, q = total / n, rem = total - q * n;
        if (2 * (rem < 0 ? -rem : rem) >= n) q += total > 0 ? 1 : -1;
        return number(q);
    }
    case N_MINUS:
        return number(-evaluate(e->l, row, group, ngroup).n);
    case N_NOT:
        return number(evaluate(e->l, row, group, ngroup).n == 0);
    default:
        break;
    }
    value_t a = evaluate(e->l, row, group, ngroup), b = evaluate(e->r, row, group, ngroup);
    const char *op = e->text;
    if (strcmp(op, "and") == 0) return number(a.n != 0 && b.n != 0);
    if (strcmp(op, "or") == 0) return number(a.n != 0 || b.n != 0);
    if (strcmp(op, "=") == 0) return number(compare(a, b) == 0);
    if (strcmp(op, "!=") == 0) return number(compare(a, b) != 0);
    if (strcmp(op, "<") == 0) return number(compare(a, b) < 0);
    if (strcmp(op, "<=") == 0) return number(compare(a, b) <= 0);
    if (strcmp(op, ">") == 0) return number(compare(a, b) > 0);
    if (strcmp(op, ">=") == 0) return number(compare(a, b) >= 0);
    if (strcmp(op, "+") == 0) return number(a.n + b.n);
    if (strcmp(op, "-") == 0) return number(a.n - b.n);
    if (strcmp(op, "*") == 0) return number(a.n * b.n);
    if (b.n == 0) return number(0);
    return number(strcmp(op, "/") == 0 ? a.n / b.n : a.n % b.n);
}

typedef struct {
    value_t *values, *keys;
    size_t pos;
} result_t;

static const query_t *sorting;

/* Groups in ascending order of their values; within one, table order. */
static int cmp_groups(const void *a, const void *b) {
    const kept_t *x = a, *y = b;
    for (int i = 0; i < sorting->ngroup; i++) {
        int c = compare(attr(x->row, sorting->group[i]->text), attr(y->row, sorting->group[i]->text));
        if (c != 0) return c;
    }
    return (x->pos > y->pos) - (x->pos < y->pos);
}

static bool same_group(const kept_t *x, const kept_t *y) {
    for (int i = 0; i < sorting->ngroup; i++) {
        if (compare(attr(x->row, sorting->group[i]->text), attr(y->row, sorting->group[i]->text)) != 0) return false;
    }
    return true;
}

/* qsort is not stable: the position before sorting breaks ties. */
static int cmp_results(const void *a, const void *b) {
    const result_t *x = a, *y = b;
    for (int i = 0; i < sorting->norder; i++) {
        int c = compare(x->keys[i], y->keys[i]);
        if (c != 0) return sorting->desc[i] ? -c : c;
    }
    return (x->pos > y->pos) - (x->pos < y->pos);
}

static void add_result(result_t **results, size_t *n, const query_t *q, const row_t *row, const kept_t *group,
                       size_t ngroup) {
    *results = grow(*results, *n + 1, sizeof **results);
    result_t *res = &(*results)[*n];
    res->values = grow(NULL, (size_t)q->nitems, sizeof(value_t));
    res->keys = grow(NULL, (size_t)q->norder, sizeof(value_t));
    res->pos = *n;
    for (int i = 0; i < q->nitems; i++) res->values[i] = evaluate(q->items[i], row, group, ngroup);
    for (int i = 0; i < q->norder; i++) res->keys[i] = evaluate(q->order[i], row, group, ngroup);
    (*n)++;
}

static void answer(const char *line) {
    static query_t q;
    failed = false;
    if (!tokenize(line) || !parse(&q) || !check(&q)) {
        printf("%s\n", problem);
        return;
    }
    const table_t *table = q.lifts ? &lifts_table : &workouts_table;
    kept_t *kept = grow(NULL, table->n, sizeof *kept);
    size_t nkept = 0;
    for (size_t i = 0; i < table->n; i++) {
        const row_t *r = &table->rows[i];
        if (!q.where || evaluate(q.where, r, NULL, 0).n != 0) kept[nkept++] = (kept_t){r, i};
    }
    sorting = &q;
    result_t *results = NULL;
    size_t nresults = 0;
    if (!aggregated) {
        for (size_t i = 0; i < nkept; i++) add_result(&results, &nresults, &q, kept[i].row, NULL, 0);
    } else if (q.ngroup == 0) {
        add_result(&results, &nresults, &q, NULL, kept, nkept);
    } else {
        if (nkept) qsort(kept, nkept, sizeof *kept, cmp_groups);
        for (size_t i = 0; i < nkept;) {
            size_t j = i + 1;
            while (j < nkept && same_group(&kept[i], &kept[j])) j++;
            add_result(&results, &nresults, &q, kept[i].row, kept + i, j - i);
            i = j;
        }
    }
    if (nresults) qsort(results, nresults, sizeof *results, cmp_results);
    size_t shown = q.has_limit && (size_t)q.limit < nresults ? (size_t)q.limit : nresults;
    printf("rows %zu\n", shown);
    for (size_t i = 0; i < shown; i++) {
        for (int k = 0; k < q.nitems; k++) {
            value_t v = results[i].values[k];
            if (k) putchar(' ');
            if (v.s) {
                fputs(v.s, stdout);
            } else {
                printf("%" PRId64, v.n);
            }
        }
        putchar('\n');
    }
    for (size_t i = 0; i < nresults; i++) {
        free(results[i].values);
        free(results[i].keys);
    }
    free(results);
    free(kept);
}

int main(void) {
    static char line[MAX_LINE + 64];
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "login %255s %255s", handle, password) != 2) return 1;
    store = kvtape_connect();
    load_index();
    site = liftlog_connect();
    int st = liftlog_@@ll_login(site, «handle, password», token);
    if (st == LIFTLOG_DENIED) {
        printf("login denied\n");
        return 0;
    }
    if (st != LIFTLOG_OK) die("login", st);
    bool stale = true;
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = '\0';
        if (!line[0]) continue;
        char cmd[WORD_LEN] = "", arg[WORD_LEN] = "";
        sscanf(line, "%255s %255s", cmd, arg);
        if (strcmp(cmd, "track") == 0) {
            track(arg);
        } else if (strcmp(cmd, "untrack") == 0) {
            untrack(arg);
        } else if (strcmp(cmd, "refresh") == 0) {
            refresh();
        } else {
            if (stale) build_tables();
            stale = false;
            answer(line);
            continue;
        }
        stale = true;
    }
    return 0;
}
