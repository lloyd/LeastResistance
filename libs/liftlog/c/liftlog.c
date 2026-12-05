/* liftlog: the client for a workout-logging site. See liftlog.md. */
#include "liftlog.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DAY 100000
#define MAX_GRAMS 1000000
#define MAX_REPS 1000
#define MAX_WAIT 10000
#define STATE_MAX 15

typedef struct {
    int64_t id;
    char handle[LIFTLOG_SLUG_MAX + 1];
    char password[LIFTLOG_WORD_MAX + 1];
    char name[LIFTLOG_WORD_MAX + 1];
    bool hidden;
} athlete_t;

typedef struct {
    int64_t id, athlete, day;
    char title[LIFTLOG_WORD_MAX + 1];
    char key[LIFTLOG_WORD_MAX + 1];
} workout_t;

typedef struct {
    int64_t id;
    char name[LIFTLOG_SLUG_MAX + 1];
    int64_t owner;
    bool open;
} club_t;

typedef struct {
    int64_t club, athlete;
    char role[STATE_MAX + 1];
    int64_t since;
} member_t;

typedef struct {
    int64_t workout;
    char tag[LIFTLOG_SLUG_MAX + 1];
} tag_t;

typedef struct {
    int64_t a, b;
} pair_t;

typedef struct {
    int64_t exercise, grams, reps;
} line_t;

typedef struct {
    int64_t id, athlete, day;
    char title[LIFTLOG_WORD_MAX + 1];
    char key[LIFTLOG_WORD_MAX + 1];
    char state[STATE_MAX + 1];
    int64_t workout;
    line_t lines[LIFTLOG_SETS_MAX];
    int64_t nlines;
} upload_t;

typedef struct {
    char token[LIFTLOG_TOKEN_MAX + 1];
    int64_t athlete, uses;
} session_t;

typedef struct {
    char op[STATE_MAX + 1];
    int64_t n;
    char kind[STATE_MAX + 1];
} fault_t;

#define VEC(T)       \
    struct {         \
        T *v;        \
        size_t n, cap; \
    }

struct liftlog_client {
    VEC(athlete_t) athletes;
    VEC(liftlog_exercise) exercises;
    VEC(workout_t) workouts;
    VEC(liftlog_set) sets;
    VEC(liftlog_record) records;
    VEC(club_t) clubs;
    VEC(liftlog_comment) comments;
    VEC(upload_t) uploads;
    VEC(tag_t) tags;
    VEC(member_t) members;
    VEC(pair_t) invites;
    VEC(pair_t) follows;
    VEC(session_t) sessions;
    VEC(fault_t) faults;
    VEC(fault_t) tally;
    int64_t today, most, per, ttl, next_id, logins, clock, window, used;
    long long calls;
    bool save;
};

static void *grow(void *p, size_t *cap, size_t want, size_t size) {
    if (want <= *cap) return p;
    size_t n = *cap ? *cap : 8;
    while (n < want) n *= 2;
    void *q = realloc(p, n * size);
    if (!q) {
        fputs("liftlog: out of memory\n", stderr);
        exit(70);
    }
    *cap = n;
    return q;
}

#define PUSH(vec) ((vec).v = grow((vec).v, &(vec).cap, (vec).n + 1, sizeof *(vec).v), &(vec).v[(vec).n++])
#define REMOVE(vec, i) (memmove(&(vec).v[i], &(vec).v[(i) + 1], ((vec).n - (i) - 1) * sizeof *(vec).v), (vec).n--)

static void copy(char *dst, size_t size, const char *src) {
    size_t n = strlen(src);
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

#define COPY(dst, src) copy(dst, sizeof(dst), src)

/* Checks. */

static bool valid_slug(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > LIFTLOG_SLUG_MAX) return false;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_')) return false;
    return true;
}

static bool valid_word(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > LIFTLOG_WORD_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' ||
                  ch == ':' || ch == '-';
        if (!ok) return false;
    }
    return true;
}

static bool valid_text(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > LIFTLOG_TEXT_MAX || s[0] == ' ' || s[n - 1] == ' ') return false;
    for (size_t i = 0; i < n; i++)
        if (s[i] < ' ' || s[i] > '~') return false;
    return true;
}

static bool in_range(int64_t v, int64_t lo, int64_t hi) { return v >= lo && v <= hi; }

static bool valid_day(int64_t d) { return in_range(d, 0, MAX_DAY); }

static bool valid_load(int64_t grams, int64_t reps) { return in_range(grams, 0, MAX_GRAMS) && in_range(reps, 1, MAX_REPS); }

static bool valid_kind(const char *k) {
    return k && (strcmp(k, "workout") == 0 || strcmp(k, "record") == 0 || strcmp(k, "club") == 0);
}

static bool eq(const char *a, const char *b) { return a && b && strcmp(a, b) == 0; }

/* The offset a cursor stands for, after checking it and the page size. */
static int cursor_offset(const char *cursor, int64_t limit, int64_t *off) {
    if (!in_range(limit, 1, LIFTLOG_PAGE_MAX) || !cursor) return LIFTLOG_INVALID;
    *off = 0;
    if (!cursor[0]) return LIFTLOG_OK;
    size_t n = strlen(cursor);
    if (cursor[0] != 'c' || n < 2 || n > 10 || cursor[1] == '0') return LIFTLOG_INVALID;
    for (size_t i = 1; i < n; i++) {
        if (cursor[i] < '0' || cursor[i] > '9') return LIFTLOG_INVALID;
        *off = *off * 10 + (cursor[i] - '0');
    }
    return LIFTLOG_OK;
}

/* The slice [*from, *from + *count) of a list of total items that a page at
   off holds, and the next cursor. */
static void page_bounds(size_t total, int64_t off, int64_t limit, int64_t *from, int64_t *count, char *next) {
    int64_t end = off + limit;
    *from = off;
    *count = (int64_t)total > off ? ((int64_t)total < end ? (int64_t)total : end) - off : 0;
    if (end < (int64_t)total) snprintf(next, LIFTLOG_CURSOR_MAX + 1, "c%" PRId64, end);
    else next[0] = 0;
}

/* qsort may not be handed the null base of an empty table. */
static void sort_rows(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *)) {
    if (n > 1) qsort(base, n, size, cmp);
}

static int cmp_i64(const void *a, const void *b) {
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return (x > y) - (x < y);
}

/* Sorts and dedups a batch of ids into out, which holds n. */
static int id_list(const int64_t *ids, int64_t n, int64_t most, int64_t *out, int64_t *m) {
    if (n < 1 || n > most || !ids) return LIFTLOG_INVALID;
    memcpy(out, ids, (size_t)n * sizeof *out);
    sort_rows(out, (size_t)n, sizeof *out, cmp_i64);
    *m = 0;
    for (int64_t i = 0; i < n; i++)
        if (*m == 0 || out[*m - 1] != out[i]) out[(*m)++] = out[i];
    return LIFTLOG_OK;
}

/* Lookups. Tables are kept in ascending id order. */

#define FIND(vec, key)                                \
    do {                                              \
        for (size_t i_ = 0; i_ < (vec).n; i_++)       \
            if ((vec).v[i_].id == (key)) return &(vec).v[i_]; \
        return NULL;                                  \
    } while (0)

static athlete_t *find_athlete(liftlog_client *c, int64_t id) { FIND(c->athletes, id); }
static liftlog_exercise *find_exercise(liftlog_client *c, int64_t id) { FIND(c->exercises, id); }
static workout_t *find_workout(liftlog_client *c, int64_t id) { FIND(c->workouts, id); }
static liftlog_set *find_set(liftlog_client *c, int64_t id) { FIND(c->sets, id); }
static liftlog_record *find_record(liftlog_client *c, int64_t id) { FIND(c->records, id); }
static club_t *find_club(liftlog_client *c, int64_t id) { FIND(c->clubs, id); }
static liftlog_comment *find_comment(liftlog_client *c, int64_t id) { FIND(c->comments, id); }
static upload_t *find_upload(liftlog_client *c, int64_t id) { FIND(c->uploads, id); }

static size_t index_of(const void *base, const void *p, size_t size) { return (size_t)((const char *)p - (const char *)base) / size; }

static athlete_t *athlete_with_handle(liftlog_client *c, const char *handle) {
    for (size_t i = 0; i < c->athletes.n; i++)
        if (strcmp(c->athletes.v[i].handle, handle) == 0) return &c->athletes.v[i];
    return NULL;
}

static club_t *club_with_name(liftlog_client *c, const char *name) {
    for (size_t i = 0; i < c->clubs.n; i++)
        if (strcmp(c->clubs.v[i].name, name) == 0) return &c->clubs.v[i];
    return NULL;
}

static long find_pair(const pair_t *v, size_t n, int64_t a, int64_t b) {
    for (size_t i = 0; i < n; i++)
        if (v[i].a == a && v[i].b == b) return (long)i;
    return -1;
}

static bool has_follow(liftlog_client *c, int64_t a, int64_t b) { return find_pair(c->follows.v, c->follows.n, a, b) >= 0; }

static member_t *find_member(liftlog_client *c, int64_t club, int64_t athlete) {
    for (size_t i = 0; i < c->members.n; i++)
        if (c->members.v[i].club == club && c->members.v[i].athlete == athlete) return &c->members.v[i];
    return NULL;
}

static const char *role_for(liftlog_client *c, int64_t club, int64_t athlete) {
    member_t *m = find_member(c, club, athlete);
    return m ? m->role : "";
}

static bool is_admin(liftlog_client *c, int64_t club, int64_t athlete) {
    const char *r = role_for(c, club, athlete);
    return strcmp(r, "owner") == 0 || strcmp(r, "admin") == 0;
}

static long find_tag(liftlog_client *c, int64_t w, const char *tag) {
    for (size_t i = 0; i < c->tags.n; i++)
        if (c->tags.v[i].workout == w && strcmp(c->tags.v[i].tag, tag) == 0) return (long)i;
    return -1;
}

static bool can_see(liftlog_client *c, int64_t me, int64_t athlete) {
    if (athlete == me) return true;
    athlete_t *a = find_athlete(c, athlete);
    return !a || !a->hidden || has_follow(c, athlete, me);
}

/* Sorting of the pair tables. */

static int cmp_pair(const void *x, const void *y) {
    const pair_t *a = x, *b = y;
    if (a->a != b->a) return (a->a > b->a) - (a->a < b->a);
    return (a->b > b->b) - (a->b < b->b);
}

static int cmp_member(const void *x, const void *y) {
    const member_t *a = x, *b = y;
    if (a->club != b->club) return (a->club > b->club) - (a->club < b->club);
    return (a->athlete > b->athlete) - (a->athlete < b->athlete);
}

static int cmp_tag(const void *x, const void *y) {
    const tag_t *a = x, *b = y;
    if (a->workout != b->workout) return (a->workout > b->workout) - (a->workout < b->workout);
    return strcmp(a->tag, b->tag);
}

#define SORT_BY_ID(vec, T)                                                     \
    static int cmp_id_##T(const void *x, const void *y) {                      \
        int64_t a = ((const T *)x)->id, b = ((const T *)y)->id;                \
        return (a > b) - (a < b);                                              \
    }

SORT_BY_ID(v, athlete_t)
SORT_BY_ID(v, liftlog_exercise)
SORT_BY_ID(v, workout_t)
SORT_BY_ID(v, liftlog_set)
SORT_BY_ID(v, liftlog_record)
SORT_BY_ID(v, club_t)
SORT_BY_ID(v, liftlog_comment)
SORT_BY_ID(v, upload_t)

static void sort_pairs(liftlog_client *c) {
    sort_rows(c->tags.v, c->tags.n, sizeof *c->tags.v, cmp_tag);
    sort_rows(c->members.v, c->members.n, sizeof *c->members.v, cmp_member);
    sort_rows(c->invites.v, c->invites.n, sizeof *c->invites.v, cmp_pair);
    sort_rows(c->follows.v, c->follows.n, sizeof *c->follows.v, cmp_pair);
}

/* Saving. */

static void save(liftlog_client *c) {
    if (!c->save) return;
    FILE *f = fopen("liftlog_state.txt", "w");
    if (!f) return;
    for (size_t i = 0; i < c->athletes.n; i++) {
        const athlete_t *a = &c->athletes.v[i];
        fprintf(f, "athlete %" PRId64 " %s %s %s %d\n", a->id, a->handle, a->password, a->name, a->hidden ? 1 : 0);
    }
    for (size_t i = 0; i < c->exercises.n; i++) {
        const liftlog_exercise *e = &c->exercises.v[i];
        fprintf(f, "exercise %" PRId64 " %s %s\n", e->id, e->name, e->group);
    }
    for (size_t i = 0; i < c->workouts.n; i++) {
        const workout_t *w = &c->workouts.v[i];
        fprintf(f, "workout %" PRId64 " %" PRId64 " %" PRId64 " %s %s\n", w->id, w->athlete, w->day, w->title, w->key[0] ? w->key : "-");
    }
    for (size_t i = 0; i < c->sets.n; i++) {
        const liftlog_set *s = &c->sets.v[i];
        fprintf(f, "set %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", s->id, s->workout, s->exercise, s->grams, s->reps);
    }
    for (size_t i = 0; i < c->tags.n; i++) fprintf(f, "tag %" PRId64 " %s\n", c->tags.v[i].workout, c->tags.v[i].tag);
    for (size_t i = 0; i < c->records.n; i++) {
        const liftlog_record *r = &c->records.v[i];
        fprintf(f, "record %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", r->id, r->athlete,
                r->exercise, r->grams, r->reps, r->day, r->workout);
    }
    for (size_t i = 0; i < c->clubs.n; i++) {
        const club_t *k = &c->clubs.v[i];
        fprintf(f, "club %" PRId64 " %s %" PRId64 " %d\n", k->id, k->name, k->owner, k->open ? 1 : 0);
    }
    for (size_t i = 0; i < c->members.n; i++) {
        const member_t *m = &c->members.v[i];
        fprintf(f, "member %" PRId64 " %" PRId64 " %s %" PRId64 "\n", m->club, m->athlete, m->role, m->since);
    }
    for (size_t i = 0; i < c->invites.n; i++) fprintf(f, "invite %" PRId64 " %" PRId64 "\n", c->invites.v[i].a, c->invites.v[i].b);
    for (size_t i = 0; i < c->follows.n; i++) fprintf(f, "follow %" PRId64 " %" PRId64 "\n", c->follows.v[i].a, c->follows.v[i].b);
    for (size_t i = 0; i < c->comments.n; i++) {
        const liftlog_comment *k = &c->comments.v[i];
        fprintf(f, "comment %" PRId64 " %" PRId64 " %s %" PRId64 " %" PRId64 " %s\n", k->id, k->author, k->kind, k->target, k->day, k->text);
    }
    for (size_t i = 0; i < c->uploads.n; i++) {
        const upload_t *u = &c->uploads.v[i];
        fprintf(f, "upload %" PRId64 " %" PRId64 " %" PRId64 " %s %s %s %" PRId64 "\n", u->id, u->athlete, u->day, u->title,
                u->key[0] ? u->key : "-", u->state, u->workout);
        for (int64_t j = 0; j < u->nlines; j++)
            fprintf(f, "line %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", u->id, u->lines[j].exercise, u->lines[j].grams,
                    u->lines[j].reps);
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static int done(liftlog_client *c, int status) {
    save(c);
    return status;
}

/* Loading. */

static int64_t atoi64(const char *s) {
    const char *p = s[0] == '-' ? s + 1 : s;
    if (!*p) return 0;
    for (const char *q = p; *q; q++)
        if (*q < '0' || *q > '9') return 0;
    return (int64_t)strtoll(s, NULL, 10);
}

static void parse_line(liftlog_client *c, char *line, int64_t *ids) {
    char *f[16];
    int nf = 0;
    char *rest6 = NULL;
    f[nf++] = line;
    for (char *p = line; *p && nf < 16; p++) {
        if (*p == ' ') {
            *p = 0;
            if (nf == 6) rest6 = p + 1;
            f[nf++] = p + 1;
        }
    }
    int64_t n[16] = {0};
    for (int i = 1; i < nf; i++) n[i - 1] = atoi64(f[i]);
    const char *op = f[0];
    if (strcmp(op, "athlete") == 0 && nf >= 6) {
        athlete_t *a = PUSH(c->athletes);
        a->id = n[0];
        COPY(a->handle, f[2]);
        COPY(a->password, f[3]);
        COPY(a->name, f[4]);
        a->hidden = n[4] != 0;
    } else if (strcmp(op, "exercise") == 0 && nf >= 4) {
        liftlog_exercise *e = PUSH(c->exercises);
        e->id = n[0];
        COPY(e->name, f[2]);
        COPY(e->group, f[3]);
    } else if (strcmp(op, "workout") == 0 && nf >= 6) {
        workout_t *w = PUSH(c->workouts);
        w->id = n[0];
        w->athlete = n[1];
        w->day = n[2];
        COPY(w->title, f[4]);
        COPY(w->key, strcmp(f[5], "-") == 0 ? "" : f[5]);
    } else if (strcmp(op, "set") == 0 && nf >= 6) {
        *PUSH(c->sets) = (liftlog_set){n[0], n[1], n[2], n[3], n[4]};
    } else if (strcmp(op, "tag") == 0 && nf >= 3) {
        if (find_tag(c, n[0], f[2]) < 0) {
            tag_t *t = PUSH(c->tags);
            t->workout = n[0];
            COPY(t->tag, f[2]);
        }
    } else if (strcmp(op, "record") == 0 && nf >= 8) {
        *PUSH(c->records) = (liftlog_record){n[0], n[1], n[2], n[3], n[4], n[5], n[6]};
    } else if (strcmp(op, "club") == 0 && nf >= 5) {
        club_t *k = PUSH(c->clubs);
        k->id = n[0];
        COPY(k->name, f[2]);
        k->owner = n[2];
        k->open = n[3] != 0;
    } else if (strcmp(op, "member") == 0 && nf >= 5) {
        member_t *m = find_member(c, n[0], n[1]);
        if (!m) m = PUSH(c->members);
        m->club = n[0];
        m->athlete = n[1];
        COPY(m->role, f[3]);
        m->since = n[3];
    } else if (strcmp(op, "invite") == 0 && nf >= 3) {
        if (find_pair(c->invites.v, c->invites.n, n[0], n[1]) < 0) *PUSH(c->invites) = (pair_t){n[0], n[1]};
    } else if (strcmp(op, "follow") == 0 && nf >= 3) {
        if (find_pair(c->follows.v, c->follows.n, n[0], n[1]) < 0) *PUSH(c->follows) = (pair_t){n[0], n[1]};
    } else if (strcmp(op, "comment") == 0 && nf >= 7 && rest6) {
        liftlog_comment *k = PUSH(c->comments);
        k->id = n[0];
        k->author = n[1];
        COPY(k->kind, f[3]);
        k->target = n[3];
        k->day = n[4];
        for (char *p = rest6; p < f[nf - 1]; p++)
            if (!*p) *p = ' ';
        COPY(k->text, rest6);
    } else if (strcmp(op, "upload") == 0 && nf >= 8) {
        upload_t *u = PUSH(c->uploads);
        memset(u, 0, sizeof *u);
        u->id = n[0];
        u->athlete = n[1];
        u->day = n[2];
        COPY(u->title, f[4]);
        COPY(u->key, strcmp(f[5], "-") == 0 ? "" : f[5]);
        COPY(u->state, f[6]);
        u->workout = n[6];
    } else if (strcmp(op, "line") == 0 && nf >= 5) {
        upload_t *u = find_upload(c, n[0]);
        if (u && u->nlines < LIFTLOG_SETS_MAX) u->lines[u->nlines++] = (line_t){n[1], n[2], n[3]};
    } else if (strcmp(op, "today") == 0 && nf >= 2) {
        c->today = n[0];
    } else if (strcmp(op, "limit") == 0 && nf >= 3 && n[0] > 0 && n[1] > 0) {
        c->most = n[0];
        c->per = n[1];
    } else if (strcmp(op, "ttl") == 0 && nf >= 2) {
        c->ttl = n[0];
    } else if (strcmp(op, "fault") == 0 && nf >= 4) {
        fault_t *ft = PUSH(c->faults);
        COPY(ft->op, f[1]);
        ft->n = n[1];
        COPY(ft->kind, f[3]);
    } else if (strcmp(op, "ids") == 0 && nf >= 2) {
        *ids = n[0];
    }
}

liftlog_client *liftlog_connect(void) {
    liftlog_client *c = calloc(1, sizeof *c);
    if (!c) {
        fputs("liftlog: out of memory\n", stderr);
        exit(70);
    }
    c->save = true;
    c->window = -1;
    int64_t ids = 0;
    FILE *f = fopen("liftlog_fixture.txt", "r");
    if (f) {
        char *text = NULL;
        size_t len = 0, cap = 0;
        char buf[4096];
        size_t got;
        while ((got = fread(buf, 1, sizeof buf, f)) > 0) {
            text = grow(text, &cap, len + got + 1, 1);
            memcpy(text + len, buf, got);
            len += got;
        }
        fclose(f);
        if (text) {
            text[len] = 0;
            char *line = text;
            while (line) {
                char *nl = strchr(line, '\n');
                if (nl) *nl = 0;
                parse_line(c, line, &ids);
                line = nl ? nl + 1 : NULL;
            }
            free(text);
        }
    }
    sort_rows(c->athletes.v, c->athletes.n, sizeof *c->athletes.v, cmp_id_athlete_t);
    sort_rows(c->exercises.v, c->exercises.n, sizeof *c->exercises.v, cmp_id_liftlog_exercise);
    sort_rows(c->workouts.v, c->workouts.n, sizeof *c->workouts.v, cmp_id_workout_t);
    sort_rows(c->sets.v, c->sets.n, sizeof *c->sets.v, cmp_id_liftlog_set);
    sort_rows(c->records.v, c->records.n, sizeof *c->records.v, cmp_id_liftlog_record);
    sort_rows(c->clubs.v, c->clubs.n, sizeof *c->clubs.v, cmp_id_club_t);
    sort_rows(c->comments.v, c->comments.n, sizeof *c->comments.v, cmp_id_liftlog_comment);
    sort_rows(c->uploads.v, c->uploads.n, sizeof *c->uploads.v, cmp_id_upload_t);
    sort_pairs(c);
    int64_t top = 0;
#define TOP(vec) \
    if ((vec).n && (vec).v[(vec).n - 1].id > top) top = (vec).v[(vec).n - 1].id
    TOP(c->athletes);
    TOP(c->exercises);
    TOP(c->workouts);
    TOP(c->sets);
    TOP(c->records);
    TOP(c->clubs);
    TOP(c->comments);
    TOP(c->uploads);
#undef TOP
    c->next_id = ids > top + 1 ? ids : top + 1;
    return c;
}

void liftlog_disconnect(liftlog_client *c) {
    if (!c) return;
    free(c->athletes.v);
    free(c->exercises.v);
    free(c->workouts.v);
    free(c->sets.v);
    free(c->records.v);
    free(c->clubs.v);
    free(c->comments.v);
    free(c->uploads.v);
    free(c->tags.v);
    free(c->members.v);
    free(c->invites.v);
    free(c->follows.v);
    free(c->sessions.v);
    free(c->faults.v);
    free(c->tally.v);
    free(c);
}

/* Calls. */

static int64_t floor_div(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/* Counts the call, ticks the clock, checks the session and, for a metered
   function, the rate limit; the athlete id goes to *me. */
static int begin(liftlog_client *c, const char *token, bool metered, int64_t *me) {
    c->calls++;
    c->clock++;
    session_t *s = NULL;
    for (size_t i = 0; token && i < c->sessions.n; i++)
        if (strcmp(c->sessions.v[i].token, token) == 0) s = &c->sessions.v[i];
    if (!s) return LIFTLOG_UNAUTHORIZED;
    if (c->ttl > 0 && s->uses >= c->ttl) {
        REMOVE(c->sessions, index_of(c->sessions.v, s, sizeof *s));
        return LIFTLOG_EXPIRED;
    }
    s->uses++;
    *me = s->athlete;
    if (!metered || c->most == 0) return LIFTLOG_OK;
    int64_t w = floor_div(c->clock - 1, c->per);
    if (w != c->window) {
        c->window = w;
        c->used = 0;
    }
    if (c->used >= c->most) return LIFTLOG_RATE_LIMITED;
    c->used++;
    return LIFTLOG_OK;
}

#define BEGIN(token, metered)                        \
    int64_t me = 0;                                  \
    do {                                             \
        int st_ = begin(c, token, metered, &me);     \
        if (st_) return done(c, st_);                \
    } while (0)

#define CHECK(cond, kind)                \
    do {                                 \
        if (!(cond)) return done(c, kind); \
    } while (0)

#define TRY(expr)                     \
    do {                              \
        int st_ = (expr);             \
        if (st_) return done(c, st_); \
    } while (0)

static const char *fault(liftlog_client *c, const char *op) {
    fault_t *t = NULL;
    for (size_t i = 0; i < c->tally.n; i++)
        if (strcmp(c->tally.v[i].op, op) == 0) t = &c->tally.v[i];
    if (!t) {
        t = PUSH(c->tally);
        memset(t, 0, sizeof *t);
        COPY(t->op, op);
    }
    t->n++;
    const char *kind = "";
    /* A later fixture line for the same call overrides an earlier one. */
    for (size_t i = 0; i < c->faults.n; i++)
        if (strcmp(c->faults.v[i].op, op) == 0 && c->faults.v[i].n == t->n) kind = c->faults.v[i].kind;
    return kind;
}

static int64_t new_id(liftlog_client *c) { return c->next_id++; }

static int64_t set_count(liftlog_client *c, int64_t w) {
    int64_t n = 0;
    for (size_t i = 0; i < c->sets.n; i++)
        if (c->sets.v[i].workout == w) n++;
    return n;
}

static void athlete_view(const athlete_t *a, liftlog_athlete *out) {
    out->id = a->id;
    COPY(out->handle, a->handle);
    COPY(out->name, a->name);
    out->hidden = a->hidden;
}

static void workout_view(liftlog_client *c, const workout_t *w, liftlog_workout *out) {
    out->id = w->id;
    out->athlete = w->athlete;
    out->day = w->day;
    COPY(out->title, w->title);
    COPY(out->key, w->key);
    out->sets = set_count(c, w->id);
}

static void club_view(liftlog_client *c, const club_t *k, liftlog_club *out) {
    out->id = k->id;
    COPY(out->name, k->name);
    out->owner = k->owner;
    out->open = k->open;
    out->members = 0;
    for (size_t i = 0; i < c->members.n; i++)
        if (c->members.v[i].club == k->id) out->members++;
}

static void upload_view(const upload_t *u, liftlog_upload *out) {
    out->id = u->id;
    out->day = u->day;
    COPY(out->title, u->title);
    COPY(out->key, u->key);
    COPY(out->state, u->state);
    out->workout = u->workout;
    out->lines = u->nlines;
}

/* Raises the athlete's record for the exercise if the set beats it. */
static void bump(liftlog_client *c, int64_t athlete, int64_t exercise, int64_t grams, int64_t reps, int64_t day, int64_t workout) {
    for (size_t i = 0; i < c->records.n; i++) {
        liftlog_record *r = &c->records.v[i];
        if (r->athlete == athlete && r->exercise == exercise) {
            if (grams > r->grams || (grams == r->grams && reps > r->reps)) {
                r->grams = grams;
                r->reps = reps;
                r->day = day;
                r->workout = workout;
            }
            return;
        }
    }
    int64_t id = new_id(c);
    *PUSH(c->records) = (liftlog_record){id, athlete, exercise, grams, reps, day, workout};
}

static int64_t add_set(liftlog_client *c, int64_t w, int64_t exercise, int64_t grams, int64_t reps) {
    int64_t id = new_id(c);
    *PUSH(c->sets) = (liftlog_set){id, w, exercise, grams, reps};
    const workout_t *row = find_workout(c, w);
    bump(c, row->athlete, exercise, grams, reps, row->day, w);
    return id;
}

static int64_t make_workout(liftlog_client *c, int64_t athlete, int64_t day, const char *title, const char *key) {
    workout_t *w = PUSH(c->workouts);
    memset(w, 0, sizeof *w);
    w->id = new_id(c);
    w->athlete = athlete;
    w->day = day;
    COPY(w->title, title);
    COPY(w->key, key);
    return w->id;
}

/* The athlete whose visibility guards a comment target (0 for a club) goes
   to *owner. */
static int target_owner(liftlog_client *c, const char *kind, int64_t target, int64_t *owner) {
    *owner = 0;
    if (strcmp(kind, "workout") == 0) {
        workout_t *w = find_workout(c, target);
        if (!w) return LIFTLOG_NOT_FOUND;
        *owner = w->athlete;
    } else if (strcmp(kind, "record") == 0) {
        liftlog_record *r = find_record(c, target);
        if (!r) return LIFTLOG_NOT_FOUND;
        *owner = r->athlete;
    } else if (!find_club(c, target)) {
        return LIFTLOG_NOT_FOUND;
    }
    return LIFTLOG_OK;
}

static int see_target(liftlog_client *c, int64_t me, const char *kind, int64_t target) {
    int64_t owner = 0;
    int st = target_owner(c, kind, target, &owner);
    if (st) return st;
    return owner && !can_see(c, me, owner) ? LIFTLOG_DENIED : LIFTLOG_OK;
}

/* Sessions and the site. */

int liftlog_@@ll_register(liftlog_client *c, «const char *handle, const char *password, const char *name», int64_t *id) {
    c->calls++;
    c->clock++;
    CHECK(valid_slug(handle) && valid_word(password) && valid_word(name), LIFTLOG_INVALID);
    CHECK(!athlete_with_handle(c, handle), LIFTLOG_CONFLICT);
    athlete_t *a = PUSH(c->athletes);
    memset(a, 0, sizeof *a);
    a->id = new_id(c);
    COPY(a->handle, handle);
    COPY(a->password, password);
    COPY(a->name, name);
    *id = a->id;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_login(liftlog_client *c, «const char *handle, const char *password», char *token) {
    c->calls++;
    c->clock++;
    CHECK(valid_slug(handle) && valid_word(password), LIFTLOG_INVALID);
    athlete_t *a = athlete_with_handle(c, handle);
    CHECK(a && strcmp(a->password, password) == 0, LIFTLOG_DENIED);
    session_t *s = PUSH(c->sessions);
    memset(s, 0, sizeof *s);
    snprintf(s->token, sizeof s->token, "tok%" PRId64, ++c->logins);
    s->athlete = a->id;
    snprintf(token, LIFTLOG_TOKEN_MAX + 1, "%s", s->token);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_logout(liftlog_client *c, «const char *token») {
    BEGIN(token, false);
    for (size_t i = 0; i < c->sessions.n; i++) {
        if (strcmp(c->sessions.v[i].token, token) == 0) {
            REMOVE(c->sessions, i);
            break;
        }
    }
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_whoami(liftlog_client *c, «const char *token», int64_t *athlete) {
    BEGIN(token, true);
    *athlete = me;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_today(liftlog_client *c, «const char *token», int64_t *day) {
    BEGIN(token, true);
    *day = c->today;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_quota(liftlog_client *c, «const char *token», int64_t *count) {
    BEGIN(token, false);
    if (c->most == 0) *count = -1;
    else if (floor_div(c->clock - 1, c->per) != c->window) *count = c->most;
    else *count = c->most - c->used;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_retry_after(liftlog_client *c, «const char *token», int64_t *ticks) {
    BEGIN(token, false);
    *ticks = 0;
    if (c->most != 0) {
        int64_t w = floor_div(c->clock - 1, c->per);
        if (w == c->window && c->used >= c->most) *ticks = (w + 1) * c->per - c->clock;
    }
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_wait(liftlog_client *c, «const char *token, int64_t ticks») {
    BEGIN(token, false);
    CHECK(in_range(ticks, 1, MAX_WAIT), LIFTLOG_INVALID);
    c->clock += ticks - 1;
    return done(c, LIFTLOG_OK);
}

/* Athletes. */

int liftlog_@@ll_athlete_get(liftlog_client *c, «const char *token, int64_t athlete», liftlog_athlete *out) {
    BEGIN(token, true);
    athlete_t *a = find_athlete(c, athlete);
    CHECK(a, LIFTLOG_NOT_FOUND);
    athlete_view(a, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athlete_find(liftlog_client *c, «const char *token, const char *handle», liftlog_athlete *out) {
    BEGIN(token, true);
    CHECK(valid_slug(handle), LIFTLOG_INVALID);
    athlete_t *a = athlete_with_handle(c, handle);
    CHECK(a, LIFTLOG_NOT_FOUND);
    athlete_view(a, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athletes_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_athlete *out,
                                   int64_t *count) {
    BEGIN(token, true);
    int64_t want[LIFTLOG_BATCH_MAX], m = 0;
    TRY(id_list(ids, n, LIFTLOG_BATCH_MAX, want, &m));
    for (int64_t i = 0; i < m; i++) CHECK(find_athlete(c, want[i]), LIFTLOG_NOT_FOUND);
    for (int64_t i = 0; i < m; i++) athlete_view(find_athlete(c, want[i]), &out[i]);
    *count = m;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athletes_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_athlete *out,
                               int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    page_bounds(c->athletes.n, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) athlete_view(&c->athletes.v[from + i], &out[i]);
    return done(c, LIFTLOG_OK);
}

static int cmp_handle(const void *x, const void *y) {
    return strcmp((*(const athlete_t *const *)x)->handle, (*(const athlete_t *const *)y)->handle);
}

int liftlog_@@ll_athletes_search(liftlog_client *c, «const char *token, const char *prefix, const char *cursor, int64_t limit»,
                                 liftlog_athlete *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(prefix && (!prefix[0] || valid_slug(prefix)), LIFTLOG_INVALID);
    const athlete_t **rows = grow(NULL, &(size_t){0}, c->athletes.n + 1, sizeof *rows);
    size_t nrows = 0, plen = strlen(prefix);
    for (size_t i = 0; i < c->athletes.n; i++)
        if (strncmp(c->athletes.v[i].handle, prefix, plen) == 0) rows[nrows++] = &c->athletes.v[i];
    sort_rows(rows, nrows, sizeof *rows, cmp_handle);
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) athlete_view(rows[from + i], &out[i]);
    free(rows);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athlete_rename(liftlog_client *c, «const char *token, const char *name») {
    BEGIN(token, true);
    CHECK(valid_word(name), LIFTLOG_INVALID);
    COPY(find_athlete(c, me)->name, name);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athlete_set_hidden(liftlog_client *c, «const char *token, bool hidden») {
    BEGIN(token, true);
    find_athlete(c, me)->hidden = hidden;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_athlete_stats(liftlog_client *c, «const char *token, int64_t athlete», liftlog_stats *out) {
    BEGIN(token, true);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    liftlog_stats st = {0, 0, 0, 0};
    for (size_t i = 0; i < c->workouts.n; i++)
        if (c->workouts.v[i].athlete == athlete) st.workouts++;
    for (size_t i = 0; i < c->sets.n; i++) {
        const workout_t *w = find_workout(c, c->sets.v[i].workout);
        if (w && w->athlete == athlete) {
            st.sets++;
            st.volume += c->sets.v[i].grams * c->sets.v[i].reps;
        }
    }
    for (size_t i = 0; i < c->records.n; i++)
        if (c->records.v[i].athlete == athlete) st.records++;
    *out = st;
    return done(c, LIFTLOG_OK);
}

/* Exercises. */

int liftlog_@@ll_exercise_get(liftlog_client *c, «const char *token, int64_t exercise», liftlog_exercise *out) {
    BEGIN(token, true);
    liftlog_exercise *e = find_exercise(c, exercise);
    CHECK(e, LIFTLOG_NOT_FOUND);
    *out = *e;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_exercise_find(liftlog_client *c, «const char *token, const char *name», liftlog_exercise *out) {
    BEGIN(token, true);
    CHECK(valid_slug(name), LIFTLOG_INVALID);
    for (size_t i = 0; i < c->exercises.n; i++) {
        if (strcmp(c->exercises.v[i].name, name) == 0) {
            *out = c->exercises.v[i];
            return done(c, LIFTLOG_OK);
        }
    }
    return done(c, LIFTLOG_NOT_FOUND);
}

int liftlog_@@ll_exercises_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_exercise *out,
                                    int64_t *count) {
    BEGIN(token, true);
    int64_t want[LIFTLOG_BATCH_MAX], m = 0;
    TRY(id_list(ids, n, LIFTLOG_BATCH_MAX, want, &m));
    for (int64_t i = 0; i < m; i++) CHECK(find_exercise(c, want[i]), LIFTLOG_NOT_FOUND);
    for (int64_t i = 0; i < m; i++) out[i] = *find_exercise(c, want[i]);
    *count = m;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_exercises_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_exercise *out,
                                int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    page_bounds(c->exercises.n, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) out[i] = c->exercises.v[from + i];
    return done(c, LIFTLOG_OK);
}

static int cmp_exercise_name(const void *x, const void *y) {
    return strcmp((*(const liftlog_exercise *const *)x)->name, (*(const liftlog_exercise *const *)y)->name);
}

int liftlog_@@ll_exercises_in_group(liftlog_client *c, «const char *token, const char *group, const char *cursor, int64_t limit»,
                                    liftlog_exercise *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(valid_slug(group), LIFTLOG_INVALID);
    const liftlog_exercise **rows = grow(NULL, &(size_t){0}, c->exercises.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->exercises.n; i++)
        if (strcmp(c->exercises.v[i].group, group) == 0) rows[nrows++] = &c->exercises.v[i];
    sort_rows(rows, nrows, sizeof *rows, cmp_exercise_name);
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) out[i] = *rows[from + i];
    free(rows);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_exercise_create(liftlog_client *c, «const char *token, const char *name, const char *group», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_slug(name) && valid_slug(group), LIFTLOG_INVALID);
    for (size_t i = 0; i < c->exercises.n; i++) CHECK(strcmp(c->exercises.v[i].name, name) != 0, LIFTLOG_CONFLICT);
    liftlog_exercise *e = PUSH(c->exercises);
    memset(e, 0, sizeof *e);
    e->id = new_id(c);
    COPY(e->name, name);
    COPY(e->group, group);
    *id = e->id;
    return done(c, LIFTLOG_OK);
}

/* Workouts. */

int liftlog_@@ll_workout_create(liftlog_client *c, «const char *token, int64_t day, const char *title», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_day(day) && valid_word(title), LIFTLOG_INVALID);
    *id = make_workout(c, me, day, title, "");
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_get(liftlog_client *c, «const char *token, int64_t workout», liftlog_workout *out) {
    BEGIN(token, true);
    workout_t *w = find_workout(c, workout);
    CHECK(w, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, w->athlete), LIFTLOG_DENIED);
    workout_view(c, w, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_find(liftlog_client *c, «const char *token, int64_t athlete, const char *key», liftlog_workout *out) {
    BEGIN(token, true);
    CHECK(valid_word(key), LIFTLOG_INVALID);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    for (size_t i = 0; i < c->workouts.n; i++) {
        const workout_t *w = &c->workouts.v[i];
        if (w->athlete == athlete && strcmp(w->key, key) == 0) {
            workout_view(c, w, out);
            return done(c, LIFTLOG_OK);
        }
    }
    return done(c, LIFTLOG_NOT_FOUND);
}

int liftlog_@@ll_workouts_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_workout *out,
                                   int64_t *count) {
    BEGIN(token, true);
    int64_t want[LIFTLOG_BATCH_MAX], m = 0;
    TRY(id_list(ids, n, LIFTLOG_BATCH_MAX, want, &m));
    for (int64_t i = 0; i < m; i++) CHECK(find_workout(c, want[i]), LIFTLOG_NOT_FOUND);
    for (int64_t i = 0; i < m; i++) CHECK(can_see(c, me, find_workout(c, want[i])->athlete), LIFTLOG_DENIED);
    for (int64_t i = 0; i < m; i++) workout_view(c, find_workout(c, want[i]), &out[i]);
    *count = m;
    return done(c, LIFTLOG_OK);
}

static int cmp_day_id(const void *x, const void *y) {
    const workout_t *a = *(const workout_t *const *)x, *b = *(const workout_t *const *)y;
    if (a->day != b->day) return (a->day > b->day) - (a->day < b->day);
    return (a->id > b->id) - (a->id < b->id);
}

static int cmp_day_id_desc(const void *x, const void *y) { return cmp_day_id(y, x); }

/* Pages a list of workout pointers, which it frees. */
static void workout_page(liftlog_client *c, const workout_t **rows, size_t nrows, int64_t off, int64_t limit, liftlog_workout *out,
                         int64_t *count, char *next) {
    int64_t from = 0;
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) workout_view(c, rows[from + i], &out[i]);
    free(rows);
}

int liftlog_@@ll_workouts_list(liftlog_client *c,
                               «const char *token, int64_t athlete, int64_t first, int64_t last, const char *cursor, int64_t limit»,
                               liftlog_workout *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(valid_day(first) && valid_day(last) && first <= last, LIFTLOG_INVALID);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    const workout_t **rows = grow(NULL, &(size_t){0}, c->workouts.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->workouts.n; i++) {
        const workout_t *w = &c->workouts.v[i];
        if (w->athlete == athlete && w->day >= first && w->day <= last) rows[nrows++] = w;
    }
    sort_rows(rows, nrows, sizeof *rows, cmp_day_id);
    workout_page(c, rows, nrows, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_feed(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_workout *out, int64_t *count,
                      char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    const workout_t **rows = grow(NULL, &(size_t){0}, c->workouts.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->workouts.n; i++) {
        const workout_t *w = &c->workouts.v[i];
        if (has_follow(c, me, w->athlete) && can_see(c, me, w->athlete)) rows[nrows++] = w;
    }
    sort_rows(rows, nrows, sizeof *rows, cmp_day_id_desc);
    workout_page(c, rows, nrows, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

/* The workout, if it exists (else not_found) and is yours (else denied). */
static int own_workout(liftlog_client *c, int64_t me, int64_t id, workout_t **out) {
    *out = find_workout(c, id);
    if (!*out) return LIFTLOG_NOT_FOUND;
    return (*out)->athlete == me ? LIFTLOG_OK : LIFTLOG_DENIED;
}

int liftlog_@@ll_workout_rename(liftlog_client *c, «const char *token, int64_t workout, const char *title») {
    BEGIN(token, true);
    CHECK(valid_word(title), LIFTLOG_INVALID);
    workout_t *w = NULL;
    TRY(own_workout(c, me, workout, &w));
    COPY(w->title, title);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_move(liftlog_client *c, «const char *token, int64_t workout, int64_t day») {
    BEGIN(token, true);
    CHECK(valid_day(day), LIFTLOG_INVALID);
    workout_t *w = NULL;
    TRY(own_workout(c, me, workout, &w));
    w->day = day;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_delete(liftlog_client *c, «const char *token, int64_t workout») {
    BEGIN(token, true);
    workout_t *w = NULL;
    TRY(own_workout(c, me, workout, &w));
    REMOVE(c->workouts, index_of(c->workouts.v, w, sizeof *w));
    for (size_t i = c->sets.n; i-- > 0;)
        if (c->sets.v[i].workout == workout) REMOVE(c->sets, i);
    for (size_t i = c->tags.n; i-- > 0;)
        if (c->tags.v[i].workout == workout) REMOVE(c->tags, i);
    for (size_t i = c->comments.n; i-- > 0;)
        if (strcmp(c->comments.v[i].kind, "workout") == 0 && c->comments.v[i].target == workout) REMOVE(c->comments, i);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_copy(liftlog_client *c, «const char *token, int64_t workout, int64_t day», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_day(day), LIFTLOG_INVALID);
    workout_t *src = find_workout(c, workout);
    CHECK(src, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, src->athlete), LIFTLOG_DENIED);
    char title[LIFTLOG_WORD_MAX + 1];
    COPY(title, src->title);
    int64_t w = make_workout(c, me, day, title, "");
    size_t nsets = c->sets.n;
    for (size_t i = 0; i < nsets; i++) {
        liftlog_set s = c->sets.v[i];
        if (s.workout == workout) add_set(c, w, s.exercise, s.grams, s.reps);
    }
    *id = w;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_tag(liftlog_client *c, «const char *token, int64_t workout, const char *tag») {
    BEGIN(token, true);
    CHECK(valid_slug(tag), LIFTLOG_INVALID);
    workout_t *w = NULL;
    TRY(own_workout(c, me, workout, &w));
    CHECK(find_tag(c, workout, tag) < 0, LIFTLOG_CONFLICT);
    int64_t n = 0;
    for (size_t i = 0; i < c->tags.n; i++)
        if (c->tags.v[i].workout == workout) n++;
    CHECK(n < LIFTLOG_TAGS_MAX, LIFTLOG_CONFLICT);
    tag_t *t = PUSH(c->tags);
    t->workout = workout;
    COPY(t->tag, tag);
    sort_rows(c->tags.v, c->tags.n, sizeof *c->tags.v, cmp_tag);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_untag(liftlog_client *c, «const char *token, int64_t workout, const char *tag») {
    BEGIN(token, true);
    CHECK(valid_slug(tag), LIFTLOG_INVALID);
    workout_t *w = NULL;
    TRY(own_workout(c, me, workout, &w));
    long i = find_tag(c, workout, tag);
    CHECK(i >= 0, LIFTLOG_NOT_FOUND);
    REMOVE(c->tags, (size_t)i);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workout_tags(liftlog_client *c, «const char *token, int64_t workout», liftlog_slug *out, int64_t *count) {
    BEGIN(token, true);
    workout_t *w = find_workout(c, workout);
    CHECK(w, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, w->athlete), LIFTLOG_DENIED);
    *count = 0;
    for (size_t i = 0; i < c->tags.n; i++)
        if (c->tags.v[i].workout == workout) COPY(out[(*count)++], c->tags.v[i].tag);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_workouts_tagged(liftlog_client *c, «const char *token, int64_t athlete, const char *tag, const char *cursor, int64_t limit»,
                                 liftlog_workout *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(valid_slug(tag), LIFTLOG_INVALID);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    const workout_t **rows = grow(NULL, &(size_t){0}, c->workouts.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->workouts.n; i++) {
        const workout_t *w = &c->workouts.v[i];
        if (w->athlete == athlete && find_tag(c, w->id, tag) >= 0) rows[nrows++] = w;
    }
    workout_page(c, rows, nrows, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

/* Sets. */

int liftlog_@@ll_set_add(liftlog_client *c, «const char *token, int64_t workout, int64_t exercise, int64_t grams, int64_t reps»,
                         int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_load(grams, reps), LIFTLOG_INVALID);
    workout_t *w = find_workout(c, workout);
    CHECK(w && find_exercise(c, exercise), LIFTLOG_NOT_FOUND);
    CHECK(w->athlete == me, LIFTLOG_DENIED);
    CHECK(set_count(c, workout) < LIFTLOG_SETS_MAX, LIFTLOG_CONFLICT);
    *id = add_set(c, workout, exercise, grams, reps);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_set_get(liftlog_client *c, «const char *token, int64_t set», liftlog_set *out) {
    BEGIN(token, true);
    liftlog_set *s = find_set(c, set);
    CHECK(s, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, find_workout(c, s->workout)->athlete), LIFTLOG_DENIED);
    *out = *s;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_set_update(liftlog_client *c, «const char *token, int64_t set, int64_t grams, int64_t reps») {
    BEGIN(token, true);
    CHECK(valid_load(grams, reps), LIFTLOG_INVALID);
    liftlog_set *s = find_set(c, set);
    CHECK(s, LIFTLOG_NOT_FOUND);
    const workout_t *w = find_workout(c, s->workout);
    CHECK(w->athlete == me, LIFTLOG_DENIED);
    s->grams = grams;
    s->reps = reps;
    bump(c, w->athlete, s->exercise, grams, reps, w->day, w->id);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_set_delete(liftlog_client *c, «const char *token, int64_t set») {
    BEGIN(token, true);
    liftlog_set *s = find_set(c, set);
    CHECK(s, LIFTLOG_NOT_FOUND);
    CHECK(find_workout(c, s->workout)->athlete == me, LIFTLOG_DENIED);
    REMOVE(c->sets, index_of(c->sets.v, s, sizeof *s));
    return done(c, LIFTLOG_OK);
}

/* Pages the sets that pass keep, in id order. */
static void set_page(liftlog_client *c, bool (*keep)(liftlog_client *, const liftlog_set *, const int64_t *), const int64_t *arg,
                     int64_t off, int64_t limit, liftlog_set *out, int64_t *count, char *next) {
    size_t total = 0;
    for (size_t i = 0; i < c->sets.n; i++)
        if (keep(c, &c->sets.v[i], arg)) total++;
    int64_t from = 0, k = 0;
    page_bounds(total, off, limit, &from, count, next);
    for (size_t i = 0; i < c->sets.n && k < from + *count; i++) {
        if (!keep(c, &c->sets.v[i], arg)) continue;
        if (k >= from) out[k - from] = c->sets.v[i];
        k++;
    }
}

static bool set_in_workout(liftlog_client *c, const liftlog_set *s, const int64_t *arg) {
    (void)c;
    return s->workout == arg[0];
}

static bool set_of_athlete_exercise(liftlog_client *c, const liftlog_set *s, const int64_t *arg) {
    return s->exercise == arg[1] && find_workout(c, s->workout)->athlete == arg[0];
}

int liftlog_@@ll_sets_list(liftlog_client *c, «const char *token, int64_t workout, const char *cursor, int64_t limit», liftlog_set *out,
                           int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    workout_t *w = find_workout(c, workout);
    CHECK(w, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, w->athlete), LIFTLOG_DENIED);
    set_page(c, set_in_workout, &workout, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_sets_for_workouts(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_set *out,
                                   int64_t *count) {
    BEGIN(token, true);
    int64_t want[LIFTLOG_SET_BATCH_MAX], m = 0;
    TRY(id_list(ids, n, LIFTLOG_SET_BATCH_MAX, want, &m));
    for (int64_t i = 0; i < m; i++) CHECK(find_workout(c, want[i]), LIFTLOG_NOT_FOUND);
    for (int64_t i = 0; i < m; i++) CHECK(can_see(c, me, find_workout(c, want[i])->athlete), LIFTLOG_DENIED);
    *count = 0;
    for (int64_t i = 0; i < m; i++)
        for (size_t j = 0; j < c->sets.n; j++)
            if (c->sets.v[j].workout == want[i]) out[(*count)++] = c->sets.v[j];
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_sets_by_exercise(liftlog_client *c,
                                  «const char *token, int64_t athlete, int64_t exercise, const char *cursor, int64_t limit»,
                                  liftlog_set *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete) && find_exercise(c, exercise), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    int64_t arg[2] = {athlete, exercise};
    set_page(c, set_of_athlete_exercise, arg, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

/* Personal records. */

int liftlog_@@ll_record_get(liftlog_client *c, «const char *token, int64_t record», liftlog_record *out) {
    BEGIN(token, true);
    liftlog_record *r = find_record(c, record);
    CHECK(r, LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, r->athlete), LIFTLOG_DENIED);
    *out = *r;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_record_find(liftlog_client *c, «const char *token, int64_t athlete, int64_t exercise», liftlog_record *out) {
    BEGIN(token, true);
    CHECK(find_athlete(c, athlete) && find_exercise(c, exercise), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    for (size_t i = 0; i < c->records.n; i++) {
        if (c->records.v[i].athlete == athlete && c->records.v[i].exercise == exercise) {
            *out = c->records.v[i];
            return done(c, LIFTLOG_OK);
        }
    }
    return done(c, LIFTLOG_NOT_FOUND);
}

int liftlog_@@ll_records_get_many(liftlog_client *c, «const char *token, const int64_t *ids, int64_t n», liftlog_record *out,
                                  int64_t *count) {
    BEGIN(token, true);
    int64_t want[LIFTLOG_BATCH_MAX], m = 0;
    TRY(id_list(ids, n, LIFTLOG_BATCH_MAX, want, &m));
    for (int64_t i = 0; i < m; i++) CHECK(find_record(c, want[i]), LIFTLOG_NOT_FOUND);
    for (int64_t i = 0; i < m; i++) CHECK(can_see(c, me, find_record(c, want[i])->athlete), LIFTLOG_DENIED);
    for (int64_t i = 0; i < m; i++) out[i] = *find_record(c, want[i]);
    *count = m;
    return done(c, LIFTLOG_OK);
}

static int cmp_record_exercise(const void *x, const void *y) {
    int64_t a = (*(const liftlog_record *const *)x)->exercise, b = (*(const liftlog_record *const *)y)->exercise;
    return (a > b) - (a < b);
}

static void record_page(liftlog_client *c, int64_t athlete, int64_t from_day, int64_t off, int64_t limit, liftlog_record *out,
                        int64_t *count, char *next) {
    const liftlog_record **rows = grow(NULL, &(size_t){0}, c->records.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->records.n; i++)
        if (c->records.v[i].athlete == athlete && c->records.v[i].day >= from_day) rows[nrows++] = &c->records.v[i];
    sort_rows(rows, nrows, sizeof *rows, cmp_record_exercise);
    int64_t from = 0;
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) out[i] = *rows[from + i];
    free(rows);
}

int liftlog_@@ll_records_list(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit»,
                              liftlog_record *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    record_page(c, athlete, 0, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_records_since(liftlog_client *c, «const char *token, int64_t athlete, int64_t day, const char *cursor, int64_t limit»,
                               liftlog_record *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(valid_day(day), LIFTLOG_INVALID);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(can_see(c, me, athlete), LIFTLOG_DENIED);
    record_page(c, athlete, day, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

/* Clubs. */

static void add_member(liftlog_client *c, int64_t club, int64_t athlete, const char *role) {
    member_t *m = PUSH(c->members);
    memset(m, 0, sizeof *m);
    m->club = club;
    m->athlete = athlete;
    COPY(m->role, role);
    m->since = c->today;
    sort_rows(c->members.v, c->members.n, sizeof *c->members.v, cmp_member);
}

static void drop_member(liftlog_client *c, int64_t club, int64_t athlete) {
    member_t *m = find_member(c, club, athlete);
    if (m) REMOVE(c->members, index_of(c->members.v, m, sizeof *m));
}

int liftlog_@@ll_club_create(liftlog_client *c, «const char *token, const char *name, bool open», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_slug(name), LIFTLOG_INVALID);
    CHECK(!club_with_name(c, name), LIFTLOG_CONFLICT);
    club_t *k = PUSH(c->clubs);
    memset(k, 0, sizeof *k);
    k->id = new_id(c);
    COPY(k->name, name);
    k->owner = me;
    k->open = open;
    *id = k->id;
    add_member(c, k->id, me, "owner");
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_get(liftlog_client *c, «const char *token, int64_t club», liftlog_club *out) {
    BEGIN(token, true);
    club_t *k = find_club(c, club);
    CHECK(k, LIFTLOG_NOT_FOUND);
    club_view(c, k, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_find(liftlog_client *c, «const char *token, const char *name», liftlog_club *out) {
    BEGIN(token, true);
    CHECK(valid_slug(name), LIFTLOG_INVALID);
    club_t *k = club_with_name(c, name);
    CHECK(k, LIFTLOG_NOT_FOUND);
    club_view(c, k, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_clubs_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_club *out, int64_t *count,
                            char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    page_bounds(c->clubs.n, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) club_view(c, &c->clubs.v[from + i], &out[i]);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_clubs_of(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», liftlog_club *out,
                          int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    const club_t **rows = grow(NULL, &(size_t){0}, c->clubs.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->clubs.n; i++)
        if (find_member(c, c->clubs.v[i].id, athlete)) rows[nrows++] = &c->clubs.v[i];
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) club_view(c, rows[from + i], &out[i]);
    free(rows);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_join(liftlog_client *c, «const char *token, int64_t club») {
    BEGIN(token, true);
    club_t *k = find_club(c, club);
    CHECK(k, LIFTLOG_NOT_FOUND);
    bool member = find_member(c, club, me) != NULL;
    long invited = find_pair(c->invites.v, c->invites.n, club, me);
    CHECK(k->open || member || invited >= 0, LIFTLOG_DENIED);
    CHECK(!member, LIFTLOG_CONFLICT);
    if (invited >= 0) REMOVE(c->invites, (size_t)invited);
    add_member(c, club, me, "member");
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_leave(liftlog_client *c, «const char *token, int64_t club») {
    BEGIN(token, true);
    CHECK(find_club(c, club), LIFTLOG_NOT_FOUND);
    const char *r = role_for(c, club, me);
    CHECK(r[0], LIFTLOG_NOT_FOUND);
    CHECK(strcmp(r, "owner") != 0, LIFTLOG_CONFLICT);
    drop_member(c, club, me);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_members(liftlog_client *c, «const char *token, int64_t club, const char *cursor, int64_t limit»,
                              liftlog_member *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0, from = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_club(c, club), LIFTLOG_NOT_FOUND);
    size_t first = 0, total = 0;
    while (first < c->members.n && c->members.v[first].club != club) first++;
    while (first + total < c->members.n && c->members.v[first + total].club == club) total++;
    page_bounds(total, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) {
        const member_t *m = &c->members.v[first + (size_t)(from + i)];
        out[i].athlete = m->athlete;
        COPY(out[i].role, m->role);
        out[i].since = m->since;
    }
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_role(liftlog_client *c, «const char *token, int64_t club, int64_t athlete», char *role) {
    BEGIN(token, true);
    CHECK(find_club(c, club) && find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    const char *r = role_for(c, club, athlete);
    CHECK(r[0], LIFTLOG_NOT_FOUND);
    snprintf(role, LIFTLOG_SLUG_MAX + 1, "%s", r);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_set_role(liftlog_client *c, «const char *token, int64_t club, int64_t athlete, const char *role») {
    BEGIN(token, true);
    CHECK(eq(role, "admin") || eq(role, "member"), LIFTLOG_INVALID);
    club_t *k = find_club(c, club);
    CHECK(k && find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    member_t *m = find_member(c, club, athlete);
    CHECK(m, LIFTLOG_NOT_FOUND);
    CHECK(k->owner == me, LIFTLOG_DENIED);
    CHECK(athlete != k->owner, LIFTLOG_CONFLICT);
    COPY(m->role, role);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_kick(liftlog_client *c, «const char *token, int64_t club, int64_t athlete») {
    BEGIN(token, true);
    CHECK(find_club(c, club) && find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    const char *target = role_for(c, club, athlete);
    CHECK(target[0], LIFTLOG_NOT_FOUND);
    const char *mine = role_for(c, club, me);
    CHECK(strcmp(mine, "owner") == 0 || (strcmp(mine, "admin") == 0 && strcmp(target, "member") == 0), LIFTLOG_DENIED);
    CHECK(strcmp(target, "owner") != 0, LIFTLOG_CONFLICT);
    drop_member(c, club, athlete);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_invite(liftlog_client *c, «const char *token, int64_t club, int64_t athlete») {
    BEGIN(token, true);
    CHECK(find_club(c, club) && find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(is_admin(c, club, me), LIFTLOG_DENIED);
    CHECK(!find_member(c, club, athlete) && find_pair(c->invites.v, c->invites.n, club, athlete) < 0, LIFTLOG_CONFLICT);
    *PUSH(c->invites) = (pair_t){club, athlete};
    sort_rows(c->invites.v, c->invites.n, sizeof *c->invites.v, cmp_pair);
    return done(c, LIFTLOG_OK);
}

/* Pages the b of the pairs whose a is key, or the a of those whose b is key. */
static void pair_page(const pair_t *v, size_t n, int64_t key, bool by_a, int64_t off, int64_t limit, int64_t *out, int64_t *count,
                      char *next) {
    int64_t *ids = grow(NULL, &(size_t){0}, n + 1, sizeof *ids);
    size_t m = 0;
    for (size_t i = 0; i < n; i++) {
        if (by_a && v[i].a == key) ids[m++] = v[i].b;
        if (!by_a && v[i].b == key) ids[m++] = v[i].a;
    }
    sort_rows(ids, m, sizeof *ids, cmp_i64);
    int64_t from = 0;
    page_bounds(m, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) out[i] = ids[from + i];
    free(ids);
}

int liftlog_@@ll_club_invites(liftlog_client *c, «const char *token, int64_t club, const char *cursor, int64_t limit», int64_t *out,
                              int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_club(c, club), LIFTLOG_NOT_FOUND);
    CHECK(is_admin(c, club, me), LIFTLOG_DENIED);
    pair_page(c->invites.v, c->invites.n, club, true, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_rename(liftlog_client *c, «const char *token, int64_t club, const char *name») {
    BEGIN(token, true);
    CHECK(valid_slug(name), LIFTLOG_INVALID);
    club_t *k = find_club(c, club);
    CHECK(k, LIFTLOG_NOT_FOUND);
    CHECK(k->owner == me, LIFTLOG_DENIED);
    CHECK(!club_with_name(c, name), LIFTLOG_CONFLICT);
    COPY(k->name, name);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_club_transfer(liftlog_client *c, «const char *token, int64_t club, int64_t athlete») {
    BEGIN(token, true);
    club_t *k = find_club(c, club);
    CHECK(k && find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    member_t *m = find_member(c, club, athlete);
    CHECK(m, LIFTLOG_NOT_FOUND);
    CHECK(k->owner == me, LIFTLOG_DENIED);
    CHECK(athlete != me, LIFTLOG_CONFLICT);
    COPY(find_member(c, club, me)->role, "admin");
    COPY(m->role, "owner");
    k->owner = athlete;
    return done(c, LIFTLOG_OK);
}

/* Comments. */

int liftlog_@@ll_comment_post(liftlog_client *c, «const char *token, const char *kind, int64_t target, const char *text», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_kind(kind) && valid_text(text), LIFTLOG_INVALID);
    int64_t owner = 0;
    TRY(target_owner(c, kind, target, &owner));
    if (strcmp(kind, "club") == 0) CHECK(find_member(c, target, me), LIFTLOG_DENIED);
    else CHECK(can_see(c, me, owner), LIFTLOG_DENIED);
    const char *f = fault(c, "post");
    CHECK(strcmp(f, "retryable") != 0 && strcmp(f, "failed") != 0, LIFTLOG_RETRYABLE);
    liftlog_comment *k = PUSH(c->comments);
    memset(k, 0, sizeof *k);
    k->id = new_id(c);
    k->author = me;
    COPY(k->kind, kind);
    k->target = target;
    k->day = c->today;
    COPY(k->text, text);
    CHECK(strcmp(f, "lost") != 0, LIFTLOG_RETRYABLE);
    *id = k->id;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comment_get(liftlog_client *c, «const char *token, int64_t comment», liftlog_comment *out) {
    BEGIN(token, true);
    liftlog_comment *k = find_comment(c, comment);
    CHECK(k, LIFTLOG_NOT_FOUND);
    TRY(see_target(c, me, k->kind, k->target));
    *out = *k;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comment_edit(liftlog_client *c, «const char *token, int64_t comment, const char *text») {
    BEGIN(token, true);
    CHECK(valid_text(text), LIFTLOG_INVALID);
    liftlog_comment *k = find_comment(c, comment);
    CHECK(k, LIFTLOG_NOT_FOUND);
    CHECK(k->author == me, LIFTLOG_DENIED);
    COPY(k->text, text);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comment_delete(liftlog_client *c, «const char *token, int64_t comment») {
    BEGIN(token, true);
    liftlog_comment *k = find_comment(c, comment);
    CHECK(k, LIFTLOG_NOT_FOUND);
    int64_t owner = 0;
    TRY(target_owner(c, k->kind, k->target, &owner));
    bool allowed = strcmp(k->kind, "club") == 0 ? is_admin(c, k->target, me) : owner == me;
    CHECK(k->author == me || allowed, LIFTLOG_DENIED);
    REMOVE(c->comments, index_of(c->comments.v, k, sizeof *k));
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comments_list(liftlog_client *c, «const char *token, const char *kind, int64_t target, const char *cursor, int64_t limit»,
                               liftlog_comment *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(valid_kind(kind), LIFTLOG_INVALID);
    TRY(see_target(c, me, kind, target));
    size_t total = 0;
    for (size_t i = 0; i < c->comments.n; i++)
        if (c->comments.v[i].target == target && strcmp(c->comments.v[i].kind, kind) == 0) total++;
    int64_t from = 0, k = 0;
    page_bounds(total, off, limit, &from, count, next);
    for (size_t i = 0; i < c->comments.n; i++) {
        if (c->comments.v[i].target != target || strcmp(c->comments.v[i].kind, kind) != 0) continue;
        if (k >= from && k < from + *count) out[k - from] = c->comments.v[i];
        k++;
    }
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comments_by(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit»,
                             liftlog_comment *out, int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    const liftlog_comment **rows = grow(NULL, &(size_t){0}, c->comments.n + 1, sizeof *rows);
    size_t nrows = 0;
    for (size_t i = 0; i < c->comments.n; i++) {
        const liftlog_comment *k = &c->comments.v[i];
        int64_t owner = 0;
        target_owner(c, k->kind, k->target, &owner);
        if (k->author == athlete && (owner == 0 || can_see(c, me, owner))) rows[nrows++] = k;
    }
    int64_t from = 0;
    page_bounds(nrows, off, limit, &from, count, next);
    for (int64_t i = 0; i < *count; i++) out[i] = *rows[from + i];
    free(rows);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_comments_count(liftlog_client *c, «const char *token, const char *kind, int64_t target», int64_t *count) {
    BEGIN(token, true);
    CHECK(valid_kind(kind), LIFTLOG_INVALID);
    TRY(see_target(c, me, kind, target));
    *count = 0;
    for (size_t i = 0; i < c->comments.n; i++)
        if (c->comments.v[i].target == target && strcmp(c->comments.v[i].kind, kind) == 0) (*count)++;
    return done(c, LIFTLOG_OK);
}

/* Follows. */

int liftlog_@@ll_follow(liftlog_client *c, «const char *token, int64_t athlete») {
    BEGIN(token, true);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    CHECK(athlete != me && !has_follow(c, me, athlete), LIFTLOG_CONFLICT);
    *PUSH(c->follows) = (pair_t){me, athlete};
    sort_rows(c->follows.v, c->follows.n, sizeof *c->follows.v, cmp_pair);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_unfollow(liftlog_client *c, «const char *token, int64_t athlete») {
    BEGIN(token, true);
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    long i = find_pair(c->follows.v, c->follows.n, me, athlete);
    CHECK(i >= 0, LIFTLOG_NOT_FOUND);
    REMOVE(c->follows, (size_t)i);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_followers(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», int64_t *out,
                           int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    pair_page(c->follows.v, c->follows.n, athlete, false, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_following(liftlog_client *c, «const char *token, int64_t athlete, const char *cursor, int64_t limit», int64_t *out,
                           int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    CHECK(find_athlete(c, athlete), LIFTLOG_NOT_FOUND);
    pair_page(c->follows.v, c->follows.n, athlete, true, off, limit, out, count, next);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_follows(liftlog_client *c, «const char *token, int64_t follower, int64_t followee», bool *out) {
    BEGIN(token, true);
    CHECK(find_athlete(c, follower) && find_athlete(c, followee), LIFTLOG_NOT_FOUND);
    *out = has_follow(c, follower, followee);
    return done(c, LIFTLOG_OK);
}

/* Uploads. */

/* The upload, if it exists (else not_found) and is yours (else denied). */
static int own_upload(liftlog_client *c, int64_t me, int64_t id, upload_t **out) {
    *out = find_upload(c, id);
    if (!*out) return LIFTLOG_NOT_FOUND;
    return (*out)->athlete == me ? LIFTLOG_OK : LIFTLOG_DENIED;
}

int liftlog_@@ll_upload_begin(liftlog_client *c, «const char *token, int64_t day, const char *title, const char *key», int64_t *id) {
    BEGIN(token, true);
    CHECK(valid_day(day) && valid_word(title) && key && (!key[0] || valid_word(key)), LIFTLOG_INVALID);
    if (key[0]) {
        for (size_t i = 0; i < c->workouts.n; i++)
            CHECK(!(c->workouts.v[i].athlete == me && strcmp(c->workouts.v[i].key, key) == 0), LIFTLOG_CONFLICT);
        for (size_t i = 0; i < c->uploads.n; i++) {
            const upload_t *u = &c->uploads.v[i];
            CHECK(!(u->athlete == me && strcmp(u->key, key) == 0 && strcmp(u->state, "committed") != 0), LIFTLOG_CONFLICT);
        }
    }
    const char *f = fault(c, "begin");
    CHECK(strcmp(f, "retryable") != 0 && strcmp(f, "failed") != 0, LIFTLOG_RETRYABLE);
    upload_t *u = PUSH(c->uploads);
    memset(u, 0, sizeof *u);
    u->id = new_id(c);
    u->athlete = me;
    u->day = day;
    COPY(u->title, title);
    COPY(u->key, key);
    COPY(u->state, "open");
    CHECK(strcmp(f, "lost") != 0, LIFTLOG_RETRYABLE);
    *id = u->id;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_upload_add(liftlog_client *c, «const char *token, int64_t upload, int64_t exercise, int64_t grams, int64_t reps»,
                            int64_t *lines) {
    BEGIN(token, true);
    CHECK(valid_load(grams, reps), LIFTLOG_INVALID);
    upload_t *u = find_upload(c, upload);
    CHECK(u && find_exercise(c, exercise), LIFTLOG_NOT_FOUND);
    CHECK(u->athlete == me, LIFTLOG_DENIED);
    CHECK(strcmp(u->state, "open") == 0, LIFTLOG_CONFLICT);
    CHECK(u->nlines < LIFTLOG_SETS_MAX, LIFTLOG_CONFLICT);
    const char *f = fault(c, "add");
    CHECK(strcmp(f, "retryable") != 0, LIFTLOG_RETRYABLE);
    if (strcmp(f, "failed") == 0) {
        COPY(u->state, "failed");
        return done(c, LIFTLOG_FAILED);
    }
    u->lines[u->nlines++] = (line_t){exercise, grams, reps};
    CHECK(strcmp(f, "lost") != 0, LIFTLOG_RETRYABLE);
    *lines = u->nlines;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_upload_commit(liftlog_client *c, «const char *token, int64_t upload», int64_t *workout) {
    BEGIN(token, true);
    upload_t *u = NULL;
    TRY(own_upload(c, me, upload, &u));
    CHECK(strcmp(u->state, "open") == 0, LIFTLOG_CONFLICT);
    CHECK(u->nlines > 0, LIFTLOG_CONFLICT);
    const char *f = fault(c, "commit");
    CHECK(strcmp(f, "retryable") != 0, LIFTLOG_RETRYABLE);
    if (strcmp(f, "failed") == 0) {
        COPY(u->state, "failed");
        return done(c, LIFTLOG_FAILED);
    }
    upload_t up = *u;
    int64_t w = make_workout(c, me, up.day, up.title, up.key);
    for (int64_t i = 0; i < up.nlines; i++) add_set(c, w, up.lines[i].exercise, up.lines[i].grams, up.lines[i].reps);
    u = find_upload(c, upload);
    COPY(u->state, "committed");
    u->workout = w;
    u->nlines = 0;
    CHECK(strcmp(f, "lost") != 0, LIFTLOG_RETRYABLE);
    *workout = w;
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_upload_abort(liftlog_client *c, «const char *token, int64_t upload») {
    BEGIN(token, true);
    upload_t *u = NULL;
    TRY(own_upload(c, me, upload, &u));
    CHECK(strcmp(u->state, "committed") != 0, LIFTLOG_CONFLICT);
    REMOVE(c->uploads, index_of(c->uploads.v, u, sizeof *u));
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_upload_get(liftlog_client *c, «const char *token, int64_t upload», liftlog_upload *out) {
    BEGIN(token, true);
    upload_t *u = NULL;
    TRY(own_upload(c, me, upload, &u));
    upload_view(u, out);
    return done(c, LIFTLOG_OK);
}

int liftlog_@@ll_uploads_list(liftlog_client *c, «const char *token, const char *cursor, int64_t limit», liftlog_upload *out,
                              int64_t *count, char *next) {
    BEGIN(token, true);
    int64_t off = 0;
    TRY(cursor_offset(cursor, limit, &off));
    size_t total = 0;
    for (size_t i = 0; i < c->uploads.n; i++)
        if (c->uploads.v[i].athlete == me) total++;
    int64_t from = 0, k = 0;
    page_bounds(total, off, limit, &from, count, next);
    for (size_t i = 0; i < c->uploads.n; i++) {
        if (c->uploads.v[i].athlete != me) continue;
        if (k >= from && k < from + *count) upload_view(&c->uploads.v[i], &out[k - from]);
        k++;
    }
    return done(c, LIFTLOG_OK);
}
