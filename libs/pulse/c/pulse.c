/* pulse: event streams on a virtual clock. See pulse.md. */
#include "pulse.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LIM ((int64_t)1000000000000)

typedef struct {
    pulse_event *v;
    size_t len, cap;
} evlist;

typedef struct {
    pulse_name name, kind;
    pulse_name parents[2];
    int nparents;
    int64_t a, b, emitted;
    /* Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value. */
    int64_t c, d;
    int64_t jam;
} stream_t;

typedef struct {
    int64_t tick;
    pulse_name source;
    int64_t value;
} entry_t;

typedef struct {
    int64_t id;
    pulse_name stream;
    pulse_callback cb;
    void *ctx;
    evlist pending, dead, backlog;
    int64_t stall;
} sub_t;

struct pulse_client {
    int64_t clock, next_event, next_sub;
    stream_t streams[PULSE_MAX_STREAMS];
    size_t nstreams;
    sub_t subs[PULSE_MAX_SUBS];
    size_t nsubs;
    entry_t *sched;
    size_t nsched, capsched;
    long long calls;
    int64_t emits;
    bool save, busy;
};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("pulse: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static void ev_insert(evlist *l, pulse_event ev) {
    if (l->len == l->cap) {
        l->cap = l->cap ? 2 * l->cap : 16;
        l->v = xrealloc(l->v, l->cap * sizeof *l->v);
    }
    size_t i = l->len;
    while (i > 0 && l->v[i - 1].id > ev.id) {
        l->v[i] = l->v[i - 1];
        i--;
    }
    l->v[i] = ev;
    l->len++;
}

static void ev_free(evlist *l) {
    free(l->v);
    memset(l, 0, sizeof *l);
}

static bool valid_name(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > PULSE_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    }
    return true;
}

static int64_t clamp(int64_t v) { return v < -LIM ? -LIM : v > LIM ? LIM : v; }

static stream_t *find_stream(pulse_client *c, const char *name) {
    for (size_t i = 0; i < c->nstreams; i++)
        if (strcmp(c->streams[i].name, name) == 0) return &c->streams[i];
    return NULL;
}

/* Streams stay sorted by name so the dump and every walk are in name order. */
static stream_t *add_stream(pulse_client *c, const char *name, const char *kind) {
    size_t i = c->nstreams;
    while (i > 0 && strcmp(c->streams[i - 1].name, name) > 0) {
        c->streams[i] = c->streams[i - 1];
        i--;
    }
    c->nstreams++;
    stream_t *s = &c->streams[i];
    memset(s, 0, sizeof *s);
    snprintf(s->name, sizeof s->name, "%s", name);
    snprintf(s->kind, sizeof s->kind, "%s", kind);
    return s;
}

static sub_t *find_sub(pulse_client *c, int64_t id) {
    for (size_t i = 0; i < c->nsubs; i++)
        if (c->subs[i].id == id) return &c->subs[i];
    return NULL;
}

/* Subscriptions stay sorted by id. */
static sub_t *add_sub(pulse_client *c, int64_t id, const char *stream) {
    size_t i = c->nsubs;
    while (i > 0 && c->subs[i - 1].id > id) {
        c->subs[i] = c->subs[i - 1];
        i--;
    }
    c->nsubs++;
    sub_t *s = &c->subs[i];
    memset(s, 0, sizeof *s);
    s->id = id;
    snprintf(s->stream, sizeof s->stream, "%s", stream);
    return s;
}

static bool entry_after(const entry_t *e, int64_t tick, const char *source) {
    return e->tick > tick || (e->tick == tick && strcmp(e->source, source) > 0);
}

/* Inserts after every entry that fires no later, which keeps scheduling order among equals. */
static void add_entry(pulse_client *c, int64_t tick, const char *source, int64_t value) {
    if (c->nsched == c->capsched) {
        c->capsched = c->capsched ? 2 * c->capsched : 16;
        c->sched = xrealloc(c->sched, c->capsched * sizeof *c->sched);
    }
    size_t i = c->nsched;
    while (i > 0 && entry_after(&c->sched[i - 1], tick, source)) {
        c->sched[i] = c->sched[i - 1];
        i--;
    }
    c->sched[i].tick = tick;
    snprintf(c->sched[i].source, sizeof c->sched[i].source, "%s", source);
    c->sched[i].value = value;
    c->nsched++;
}

static void remove_entries(pulse_client *c, const char *source, bool any_tick, int64_t tick, int64_t *removed) {
    size_t k = 0;
    for (size_t i = 0; i < c->nsched; i++) {
        const entry_t *e = &c->sched[i];
        if (strcmp(e->source, source) == 0 && (any_tick || e->tick == tick)) continue;
        c->sched[k++] = *e;
    }
    if (removed) *removed = (int64_t)(c->nsched - k);
    c->nsched = k;
}

static void dump_list(FILE *f, const char *k, const sub_t *s, const evlist *l) {
    for (size_t i = 0; i < l->len; i++)
        fprintf(f, "%s %lld %lld %lld %lld\n", k, (long long)s->id, (long long)l->v[i].id, (long long)l->v[i].tick,
                (long long)l->v[i].value);
}

static void save(pulse_client *c) {
    if (!c->save || c->busy) return;
    FILE *f = fopen("pulse_state.txt", "w");
    if (!f) return;
    fprintf(f, "clock %lld\nnext_event %lld\nnext_sub %lld\n", (long long)c->clock, (long long)c->next_event,
            (long long)c->next_sub);
    for (size_t i = 0; i < c->nstreams; i++) {
        const stream_t *s = &c->streams[i];
        fprintf(f, "stream %s %s %lld", s->name, s->kind, (long long)s->emitted);
        if (strcmp(s->kind, "map") == 0 || strcmp(s->kind, "filter") == 0)
            fprintf(f, " %s %lld %lld", s->parents[0], (long long)s->a, (long long)s->b);
        else if (strcmp(s->kind, "window") == 0 || strcmp(s->kind, "debounce") == 0)
            fprintf(f, " %s %lld %lld %lld", s->parents[0], (long long)s->a, (long long)s->c, (long long)s->d);
        else if (strcmp(s->kind, "merge") == 0)
            fprintf(f, " %s %s", s->parents[0], s->parents[1]);
        fputc('\n', f);
    }
    for (size_t i = 0; i < c->nstreams; i++)
        if (c->streams[i].jam > 0) fprintf(f, "jam %s %lld\n", c->streams[i].name, (long long)c->streams[i].jam);
    for (size_t i = 0; i < c->nsched; i++)
        fprintf(f, "at %lld %s %lld\n", (long long)c->sched[i].tick, c->sched[i].source, (long long)c->sched[i].value);
    for (size_t i = 0; i < c->nsubs; i++) {
        const sub_t *s = &c->subs[i];
        fprintf(f, "sub %lld %s\n", (long long)s->id, s->stream);
        if (s->stall > 0) fprintf(f, "stall %lld %lld\n", (long long)s->id, (long long)s->stall);
        dump_list(f, "pending", s, &s->pending);
        dump_list(f, "dead", s, &s->dead);
        dump_list(f, "backlog", s, &s->backlog);
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static void sort_list(evlist *l) {
    for (size_t i = 1; i < l->len; i++) {
        pulse_event ev = l->v[i];
        size_t j = i;
        while (j > 0 && l->v[j - 1].id > ev.id) {
            l->v[j] = l->v[j - 1];
            j--;
        }
        l->v[j] = ev;
    }
}

static void push_list(evlist *l, pulse_event ev) {
    if (l->len == l->cap) {
        l->cap = l->cap ? 2 * l->cap : 16;
        l->v = xrealloc(l->v, l->cap * sizeof *l->v);
    }
    l->v[l->len++] = ev;
}

pulse_client *pulse_connect(void) {
    pulse_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->next_event = 1;
    c->next_sub = 1;
    c->save = true;
    FILE *f = fopen("pulse_fixture.txt", "r");
    if (!f) return c;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char w[8][64];
        int n = sscanf(line, "%63s %63s %63s %63s %63s %63s %63s %63s", w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
        if (n < 2) continue;
        long long v[8] = {0};
        for (int i = 1; i < n; i++) v[i] = strtoll(w[i], NULL, 10);
        if (strcmp(w[0], "clock") == 0) {
            c->clock = v[1];
        } else if (strcmp(w[0], "next_event") == 0) {
            c->next_event = v[1];
        } else if (strcmp(w[0], "next_sub") == 0) {
            c->next_sub = v[1];
        } else if (strcmp(w[0], "stream") == 0 && n >= 4 && c->nstreams < PULSE_MAX_STREAMS) {
            stream_t *s = add_stream(c, w[1], w[2]);
            s->emitted = v[3];
            if (strcmp(w[2], "merge") == 0 && n >= 6) {
                snprintf(s->parents[0], sizeof s->parents[0], "%s", w[4]);
                snprintf(s->parents[1], sizeof s->parents[1], "%s", w[5]);
                s->nparents = 2;
            } else if (strcmp(w[2], "source") != 0 && n >= 7) {
                snprintf(s->parents[0], sizeof s->parents[0], "%s", w[4]);
                s->nparents = 1;
                s->a = v[5];
                if (strcmp(w[2], "map") == 0 || strcmp(w[2], "filter") == 0) {
                    s->b = v[6];
                } else if (n >= 8) {
                    s->c = v[6];
                    s->d = v[7];
                }
            }
        } else if (strcmp(w[0], "at") == 0 && n >= 4) {
            add_entry(c, v[1], w[2], v[3]);
        } else if (strcmp(w[0], "jam") == 0 && n >= 3) {
            stream_t *s = find_stream(c, w[1]);
            if (s) s->jam = v[2];
        } else if (strcmp(w[0], "sub") == 0 && n >= 3 && c->nsubs < PULSE_MAX_SUBS) {
            add_sub(c, v[1], w[2]);
        } else if (strcmp(w[0], "stall") == 0 && n >= 3) {
            sub_t *s = find_sub(c, v[1]);
            if (s) s->stall = v[2];
        } else if (n >= 5 && (strcmp(w[0], "pending") == 0 || strcmp(w[0], "dead") == 0 || strcmp(w[0], "backlog") == 0)) {
            sub_t *s = find_sub(c, v[1]);
            if (!s) continue;
            pulse_event ev = {v[2], v[3], v[4]};
            push_list(w[0][0] == 'p' ? &s->pending : w[0][0] == 'd' ? &s->dead : &s->backlog, ev);
        }
    }
    fclose(f);
    for (size_t i = 0; i < c->nsubs; i++) {
        sort_list(&c->subs[i].pending);
        sort_list(&c->subs[i].dead);
        sort_list(&c->subs[i].backlog);
    }
    return c;
}

void pulse_disconnect(pulse_client *c) {
    if (!c) return;
    for (size_t i = 0; i < c->nsubs; i++) {
        ev_free(&c->subs[i].pending);
        ev_free(&c->subs[i].dead);
        ev_free(&c->subs[i].backlog);
    }
    free(c->sched);
    free(c);
}

static int done(pulse_client *c, int status) {
    save(c);
    return status;
}

/* Counts a call and refuses one made from inside a callback. */
static int enter(pulse_client *c) {
    c->calls++;
    return c->busy ? PULSE_CONFLICT : PULSE_OK;
}

static int open_stream(pulse_client *c, const char *name, stream_t **out) {
    if (!valid_name(name)) return PULSE_INVALID;
    *out = find_stream(c, name);
    return *out ? PULSE_OK : PULSE_NOT_FOUND;
}

static int open_source(pulse_client *c, const char *name, stream_t **out) {
    int st = open_stream(c, name, out);
    if (st) return st;
    return strcmp((*out)->kind, "source") == 0 ? PULSE_OK : PULSE_INVALID;
}

static int open_sub(pulse_client *c, int64_t id, sub_t **out) {
    *out = find_sub(c, id);
    return *out ? PULSE_OK : PULSE_NOT_FOUND;
}

static bool is_parent(const stream_t *s, const char *name) {
    for (int i = 0; i < s->nparents; i++)
        if (strcmp(s->parents[i], name) == 0) return true;
    return false;
}

static bool call_back(pulse_client *c, sub_t *s, pulse_event ev) {
    c->busy = true;
    bool ok = s->cb(&ev, s->ctx);
    c->busy = false;
    ev_insert(ok ? &s->pending : &s->dead, ev);
    return ok;
}

static void feed(pulse_client *c, size_t idx, int64_t v);

static void emit(pulse_client *c, size_t idx, int64_t value) {
    pulse_event ev = {c->next_event++, c->clock, value};
    c->streams[idx].emitted++;
    c->emits++;
    const char *name = c->streams[idx].name;
    for (size_t i = 0; i < c->nsubs; i++) {
        sub_t *s = &c->subs[i];
        if (strcmp(s->stream, name) != 0) continue;
        if (!s->cb) push_list(&s->backlog, ev);
        else call_back(c, s, ev);
    }
    for (size_t i = 0; i < c->nstreams; i++)
        if (is_parent(&c->streams[i], c->streams[idx].name)) feed(c, i, value);
}

static void feed(pulse_client *c, size_t idx, int64_t v) {
    stream_t *s = &c->streams[idx];
    if (strcmp(s->kind, "map") == 0) {
        emit(c, idx, clamp(v * s->a + s->b));
    } else if (strcmp(s->kind, "filter") == 0) {
        if (((v % s->a) + s->a) % s->a == s->b) emit(c, idx, v);
    } else if (strcmp(s->kind, "window") == 0) {
        s->c++;
        s->d += v;
        if (s->c == s->a) {
            int64_t total = clamp(s->d);
            s->c = 0;
            s->d = 0;
            emit(c, idx, total);
        }
    } else if (strcmp(s->kind, "debounce") == 0) {
        s->c = c->clock + s->a;
        s->d = v;
    } else {
        emit(c, idx, v);
    }
}

static bool due(const pulse_client *c, int64_t *t) {
    bool found = false;
    for (size_t i = 0; i < c->nstreams; i++) {
        const stream_t *s = &c->streams[i];
        if (strcmp(s->kind, "debounce") == 0 && s->c > 0 && (!found || s->c < *t)) {
            *t = s->c;
            found = true;
        }
    }
    if (c->nsched > 0 && (!found || c->sched[0].tick < *t)) {
        *t = c->sched[0].tick;
        found = true;
    }
    return found;
}

static int64_t run_to(pulse_client *c, int64_t target) {
    c->emits = 0;
    int64_t t = 0;
    while (due(c, &t) && t <= target) {
        c->clock = t;
        for (size_t i = 0; i < c->nstreams; i++) {
            stream_t *s = &c->streams[i];
            if (strcmp(s->kind, "debounce") == 0 && s->c == t) {
                int64_t v = s->d;
                s->c = 0;
                s->d = 0;
                emit(c, i, v);
            }
        }
        while (c->nsched > 0 && c->sched[0].tick == t) {
            entry_t e = c->sched[0];
            memmove(c->sched, c->sched + 1, (c->nsched - 1) * sizeof *c->sched);
            c->nsched--;
            stream_t *s = find_stream(c, e.source);
            if (s) emit(c, (size_t)(s - c->streams), e.value);
        }
    }
    c->clock = target;
    return c->emits;
}

int pulse_@@pu_now(pulse_client *c, int64_t *tick) {
    int st = enter(c);
    if (st) return done(c, st);
    *tick = c->clock;
    return done(c, PULSE_OK);
}

int pulse_@@pu_advance(pulse_client *c, «int64_t ticks», int64_t *emitted) {
    int st = enter(c);
    if (st) return done(c, st);
    if (ticks < 0 || ticks > LIM - c->clock) return done(c, PULSE_INVALID);
    *emitted = run_to(c, c->clock + ticks);
    return done(c, PULSE_OK);
}

int pulse_@@pu_advance_to(pulse_client *c, «int64_t tick», int64_t *emitted) {
    int st = enter(c);
    if (st) return done(c, st);
    if (tick < c->clock || tick > LIM) return done(c, PULSE_INVALID);
    *emitted = run_to(c, tick);
    return done(c, PULSE_OK);
}

int pulse_@@pu_next_due(pulse_client *c, int64_t *tick) {
    int st = enter(c);
    if (st) return done(c, st);
    int64_t t = 0;
    if (!due(c, &t)) return done(c, PULSE_NOT_FOUND);
    *tick = t;
    return done(c, PULSE_OK);
}

int pulse_@@pu_open_source(pulse_client *c, «const char *name») {
    int st = enter(c);
    if (st) return done(c, st);
    if (!valid_name(name)) return done(c, PULSE_INVALID);
    if (find_stream(c, name)) return done(c, PULSE_CONFLICT);
    if (c->nstreams >= PULSE_MAX_STREAMS) return done(c, PULSE_CONFLICT);
    add_stream(c, name, "source");
    return done(c, PULSE_OK);
}

int pulse_@@pu_publish(pulse_client *c, «const char *source, int64_t value», int64_t *event) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_source(c, source, &s);
    if (st) return done(c, st);
    if (value < -LIM || value > LIM) return done(c, PULSE_INVALID);
    if (s->jam > 0) {
        s->jam--;
        return done(c, PULSE_RETRYABLE);
    }
    *event = c->next_event;
    emit(c, (size_t)(s - c->streams), value);
    return done(c, PULSE_OK);
}

int pulse_@@pu_schedule(pulse_client *c, «const char *source, int64_t tick, int64_t value») {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_source(c, source, &s);
    if (st) return done(c, st);
    if (tick <= c->clock || tick > LIM) return done(c, PULSE_INVALID);
    if (value < -LIM || value > LIM) return done(c, PULSE_INVALID);
    add_entry(c, tick, source, value);
    return done(c, PULSE_OK);
}

int pulse_@@pu_scheduled(pulse_client *c, «const char *source, int64_t start, int64_t limit», pulse_due *out,
                         int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_source(c, source, &s);
    if (st) return done(c, st);
    if (start < 0) return done(c, PULSE_INVALID);
    if (limit < 1 || limit > 100) return done(c, PULSE_INVALID);
    int64_t seen = 0, n = 0;
    for (size_t i = 0; i < c->nsched; i++) {
        if (strcmp(c->sched[i].source, source) != 0) continue;
        if (++seen > start && n < limit) {
            out[n].tick = c->sched[i].tick;
            out[n].value = c->sched[i].value;
            n++;
        }
    }
    *count = n;
    return done(c, PULSE_OK);
}

int pulse_@@pu_cancel_scheduled(pulse_client *c, «const char *source, int64_t tick», int64_t *removed) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_source(c, source, &s);
    if (st) return done(c, st);
    remove_entries(c, source, false, tick, removed);
    return done(c, PULSE_OK);
}

/* The shared checks of the stream creators; own is the creator's own
   invalid check, which runs after the name is known to be free. */
static int derive(pulse_client *c, const char *name, const char *left, const char *right, const char *kind, bool own,
                  int64_t a, int64_t b) {
    int st = enter(c);
    if (st) return st;
    if (!valid_name(name) || !valid_name(left) || (right && !valid_name(right))) return PULSE_INVALID;
    if (!find_stream(c, left) || (right && !find_stream(c, right))) return PULSE_NOT_FOUND;
    if (find_stream(c, name)) return PULSE_CONFLICT;
    if (!own) return PULSE_INVALID;
    if (c->nstreams >= PULSE_MAX_STREAMS) return PULSE_CONFLICT;
    stream_t *s = add_stream(c, name, kind);
    snprintf(s->parents[0], sizeof s->parents[0], "%s", left);
    s->nparents = 1;
    if (right) {
        snprintf(s->parents[1], sizeof s->parents[1], "%s", right);
        s->nparents = 2;
    }
    s->a = a;
    s->b = b;
    return PULSE_OK;
}

int pulse_@@pu_map(pulse_client *c, «const char *name, const char *parent, int64_t factor, int64_t offset») {
    bool own = factor >= -1000 && factor <= 1000 && offset >= -LIM && offset <= LIM;
    return done(c, derive(c, name, parent, NULL, "map", own, factor, offset));
}

int pulse_@@pu_filter(pulse_client *c, «const char *name, const char *parent, int64_t modulus, int64_t remainder») {
    bool own = modulus >= 1 && modulus <= 1000 && remainder >= 0 && remainder < modulus;
    return done(c, derive(c, name, parent, NULL, "filter", own, modulus, remainder));
}

int pulse_@@pu_window(pulse_client *c, «const char *name, const char *parent, int64_t size») {
    return done(c, derive(c, name, parent, NULL, "window", size >= 1 && size <= 100, size, 0));
}

int pulse_@@pu_debounce(pulse_client *c, «const char *name, const char *parent, int64_t quiet») {
    return done(c, derive(c, name, parent, NULL, "debounce", quiet >= 1 && quiet <= 1000, quiet, 0));
}

int pulse_@@pu_merge(pulse_client *c, «const char *name, const char *left, const char *right») {
    bool own = !(left && right && strcmp(left, right) == 0);
    return done(c, derive(c, name, left, right ? right : "", "merge", own, 0, 0));
}

int pulse_@@pu_streams(pulse_client *c, pulse_name *out, int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    for (size_t i = 0; i < c->nstreams; i++) snprintf(out[i], sizeof out[i], "%s", c->streams[i].name);
    *count = (int64_t)c->nstreams;
    return done(c, PULSE_OK);
}

int pulse_@@pu_kind(pulse_client *c, «const char *stream», char *kind) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    snprintf(kind, PULSE_NAME_MAX + 1, "%s", s->kind);
    return done(c, PULSE_OK);
}

int pulse_@@pu_parents(pulse_client *c, «const char *stream», pulse_name *out, int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    for (int i = 0; i < s->nparents; i++) snprintf(out[i], sizeof out[i], "%s", s->parents[i]);
    *count = s->nparents;
    return done(c, PULSE_OK);
}

int pulse_@@pu_children(pulse_client *c, «const char *stream», pulse_name *out, int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    int64_t n = 0;
    for (size_t i = 0; i < c->nstreams; i++)
        if (is_parent(&c->streams[i], stream)) snprintf(out[n++], sizeof out[0], "%s", c->streams[i].name);
    *count = n;
    return done(c, PULSE_OK);
}

int pulse_@@pu_emitted(pulse_client *c, «const char *stream», int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    *count = s->emitted;
    return done(c, PULSE_OK);
}

int pulse_@@pu_drop_stream(pulse_client *c, «const char *stream») {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    for (size_t i = 0; i < c->nstreams; i++)
        if (is_parent(&c->streams[i], stream)) return done(c, PULSE_CONFLICT);
    for (size_t i = 0; i < c->nsubs; i++)
        if (strcmp(c->subs[i].stream, stream) == 0) return done(c, PULSE_CONFLICT);
    pulse_name gone;
    snprintf(gone, sizeof gone, "%s", stream);
    size_t idx = (size_t)(s - c->streams);
    memmove(c->streams + idx, c->streams + idx + 1, (c->nstreams - idx - 1) * sizeof *c->streams);
    c->nstreams--;
    remove_entries(c, gone, true, 0, NULL);
    return done(c, PULSE_OK);
}

int pulse_@@pu_subscribe(pulse_client *c, «const char *stream, pulse_callback callback, void *ctx», int64_t *sub) {
    int st = enter(c);
    if (st) return done(c, st);
    stream_t *s = NULL;
    st = open_stream(c, stream, &s);
    if (st) return done(c, st);
    if (c->nsubs >= PULSE_MAX_SUBS) return done(c, PULSE_CONFLICT);
    sub_t *n = add_sub(c, c->next_sub, stream);
    n->cb = callback;
    n->ctx = ctx;
    *sub = c->next_sub++;
    return done(c, PULSE_OK);
}

int pulse_@@pu_unsubscribe(pulse_client *c, «int64_t sub») {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    if (s->pending.len || s->dead.len || s->backlog.len) return done(c, PULSE_CONFLICT);
    ev_free(&s->pending);
    ev_free(&s->dead);
    ev_free(&s->backlog);
    size_t idx = (size_t)(s - c->subs);
    memmove(c->subs + idx, c->subs + idx + 1, (c->nsubs - idx - 1) * sizeof *c->subs);
    c->nsubs--;
    return done(c, PULSE_OK);
}

/* Hands every event of a list, taken from the subscription, to its callback. */
static int64_t drain(pulse_client *c, sub_t *s, evlist *from) {
    evlist l = *from;
    memset(from, 0, sizeof *from);
    int64_t n = 0;
    for (size_t i = 0; i < l.len; i++)
        if (call_back(c, s, l.v[i])) n++;
    ev_free(&l);
    return n;
}

int pulse_@@pu_attach(pulse_client *c, «int64_t sub, pulse_callback callback, void *ctx», int64_t *handled) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    if (s->cb) return done(c, PULSE_CONFLICT);
    s->cb = callback;
    s->ctx = ctx;
    *handled = drain(c, s, &s->backlog);
    return done(c, PULSE_OK);
}

int pulse_@@pu_detach(pulse_client *c, «int64_t sub») {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    if (!s->cb) return done(c, PULSE_CONFLICT);
    s->cb = NULL;
    s->ctx = NULL;
    return done(c, PULSE_OK);
}

int pulse_@@pu_subscriptions(pulse_client *c, int64_t *out, int64_t *count) {
    int st = enter(c);
    if (st) return done(c, st);
    for (size_t i = 0; i < c->nsubs; i++) out[i] = c->subs[i].id;
    *count = (int64_t)c->nsubs;
    return done(c, PULSE_OK);
}

int pulse_@@pu_target(pulse_client *c, «int64_t sub», char *stream) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    snprintf(stream, PULSE_NAME_MAX + 1, "%s", s->stream);
    return done(c, PULSE_OK);
}

int pulse_@@pu_attached(pulse_client *c, «int64_t sub», bool *attached) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    *attached = s->cb != NULL;
    return done(c, PULSE_OK);
}

static int read_list(pulse_client *c, int64_t sub, int which, int64_t after, int64_t limit, pulse_event *out,
                     int64_t *count) {
    int st = enter(c);
    if (st) return st;
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return st;
    if (limit < 1 || limit > 100) return PULSE_INVALID;
    const evlist *l = which == 0 ? &s->pending : which == 1 ? &s->dead : &s->backlog;
    int64_t n = 0;
    for (size_t i = 0; i < l->len && n < limit; i++)
        if (l->v[i].id > after) out[n++] = l->v[i];
    *count = n;
    return PULSE_OK;
}

int pulse_@@pu_pending(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out, int64_t *count) {
    return done(c, read_list(c, sub, 0, after, limit, out, count));
}

int pulse_@@pu_ack(pulse_client *c, «int64_t sub, int64_t through», int64_t *removed) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    size_t k = 0;
    for (size_t i = 0; i < s->pending.len; i++)
        if (s->pending.v[i].id > through) s->pending.v[k++] = s->pending.v[i];
    *removed = (int64_t)(s->pending.len - k);
    s->pending.len = k;
    return done(c, PULSE_OK);
}

int pulse_@@pu_nack(pulse_client *c, «int64_t sub, int64_t event») {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    for (size_t i = 0; i < s->pending.len; i++) {
        if (s->pending.v[i].id != event) continue;
        pulse_event ev = s->pending.v[i];
        memmove(s->pending.v + i, s->pending.v + i + 1, (s->pending.len - i - 1) * sizeof ev);
        s->pending.len--;
        ev_insert(&s->dead, ev);
        return done(c, PULSE_OK);
    }
    return done(c, PULSE_NOT_FOUND);
}

int pulse_@@pu_dead_letters(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out,
                            int64_t *count) {
    return done(c, read_list(c, sub, 1, after, limit, out, count));
}

int pulse_@@pu_redrive(pulse_client *c, «int64_t sub», int64_t *moved) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    if (!s->cb) return done(c, PULSE_CONFLICT);
    if (s->stall > 0) {
        s->stall--;
        return done(c, PULSE_RETRYABLE);
    }
    *moved = drain(c, s, &s->dead);
    return done(c, PULSE_OK);
}

int pulse_@@pu_purge(pulse_client *c, «int64_t sub», int64_t *discarded) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    *discarded = (int64_t)s->dead.len;
    s->dead.len = 0;
    return done(c, PULSE_OK);
}

int pulse_@@pu_backlog(pulse_client *c, «int64_t sub, int64_t after, int64_t limit», pulse_event *out, int64_t *count) {
    return done(c, read_list(c, sub, 2, after, limit, out, count));
}

int pulse_@@pu_skip_backlog(pulse_client *c, «int64_t sub», int64_t *discarded) {
    int st = enter(c);
    if (st) return done(c, st);
    sub_t *s = NULL;
    st = open_sub(c, sub, &s);
    if (st) return done(c, st);
    *discarded = (int64_t)s->backlog.len;
    s->backlog.len = 0;
    return done(c, PULSE_OK);
}
