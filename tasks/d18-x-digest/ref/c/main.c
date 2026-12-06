#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"
#include "kvtape.h"
#include "pulse.h"

#define PAGE 100
#define TRIES 3
#define NEXT "next"
#define WORD 64
#define LABEL 256
#define MAX_WATCHES 128
#define TEXT 96

static const char *const PU_KINDS[] = {"ok", "invalid", "not_found", "conflict", "retryable"};
static const char *const DW_KINDS[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};
static const char *const KV_KINDS[] = {"ok", "invalid", "not_found", "conflict"};

typedef struct {
    int64_t sub, floor, rejected;
    char label[LABEL];
} watch;

/* The pending events a watch has due in the current window. The window's own
   events are a suffix of them, from first on, since ticks never go down. */
typedef struct {
    watch *w;
    pulse_event *due;
    int64_t n, first;
} window;

static char tape[WORD], prefix[WORD], index_name[WORD], source[WORD];
static int64_t size, first_tick, until;
static watch watches[MAX_WATCHES];
static int nwatches;

static pulse_client *events;
static docweave_client *docs;
static kvtape_client *tapes;
static int64_t clock_now;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static int64_t window_events(const window *r) { return r->n - r->first; }

static int64_t window_sum(const window *r) {
    int64_t s = 0;
    for (int64_t i = r->first; i < r->n; i++) s += r->due[i].value;
    return s;
}

static bool handle(const pulse_event *event, void *ctx) {
    watch *w = ctx;
    if (event->value >= w->floor) return true;
    w->rejected++;
    return false;
}

static void parse(void) {
    static char line[1024];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = '\0';
        char word[WORD];
        long long a = 0, b = 0, c = 0;
        int at = 0;
        if (sscanf(line, "%63s", word) != 1) continue;
        if (strcmp(word, "tape") == 0) {
            sscanf(line, "%*s %63s", tape);
        } else if (strcmp(word, "reports") == 0) {
            sscanf(line, "%*s %63s", prefix);
        } else if (strcmp(word, "index") == 0) {
            sscanf(line, "%*s %63s", index_name);
        } else if (strcmp(word, "notify") == 0) {
            sscanf(line, "%*s %63s", source);
        } else if (strcmp(word, "window") == 0 && sscanf(line, "%*s %lld %lld %lld", &a, &b, &c) == 3) {
            size = a;
            first_tick = b;
            until = c;
        } else if (strcmp(word, "follow") == 0 && nwatches < MAX_WATCHES &&
                   sscanf(line, "%*s %lld %lld%n", &a, &b, &at) == 2 && line[at] == ' ') {
            watch *w = &watches[nwatches++];
            w->sub = a;
            w->floor = b;
            w->rejected = 0;
            snprintf(w->label, sizeof w->label, "%s", line + at + 1);
        }
    }
}

typedef int (*body_fn)(docweave_builder *b, const void *ctx);

/* Builds a document with a fresh builder (grafted onto root when graft is
   set), running body on it, and commits. Returns a docweave status; what
   the commit returned goes to *made. */
static int weave(const char *doc, bool graft, int64_t root, body_fn body, const void *ctx, int64_t *made) {
    for (int build = 1;; build++) {
        docweave_builder *b = NULL;
        if (graft)
            check(docweave_@@dw_graft(docs, «doc, root, -1», &b));
        else
            check(docweave_@@dw_begin(docs, «doc», &b));
        int st = body(b, ctx);
        if (st != DOCWEAVE_OK) {
            check(docweave_@@dw_abandon(b));
            if (st == DOCWEAVE_BROKEN && build < TRIES) continue;
            return st;
        }
        for (int attempt = 1;; attempt++) {
            st = docweave_@@dw_commit(b, made);
            if (st == DOCWEAVE_OK) return st;
            if (st != DOCWEAVE_BUSY || attempt == TRIES) {
                check(docweave_@@dw_abandon(b));
                return st;
            }
        }
    }
}

static void redrive(int64_t sub, char *text, size_t cap) {
    size_t len = strlen(text);
    for (int i = 0; i < TRIES; i++) {
        int64_t moved = 0;
        int st = pulse_@@pu_redrive(events, «sub», &moved);
        if (st == PULSE_OK) {
            snprintf(text + len, cap - len, " redrove %" PRId64, moved);
            return;
        }
        if (st != PULSE_RETRYABLE) check(st);
    }
    snprintf(text + len, cap - len, " stalled");
}

/* Attaches every watch it can; the ones that attached go to out. */
static int attach(watch **out) {
    int n = 0;
    for (int i = 0; i < nwatches; i++) {
        watch *w = &watches[i];
        const int64_t sub = w->sub;
        int64_t handled = 0;
        int st = pulse_@@pu_attach(events, «sub, handle, w», &handled);
        if (st != PULSE_OK) {
            printf("%" PRId64 ": %s\n", w->sub, PU_KINDS[st]);
            continue;
        }
        char text[128];
        snprintf(text, sizeof text, "%" PRId64 ": attached %" PRId64, w->sub, handled);
        pulse_event dead[1];
        int64_t got = 0;
        check(pulse_@@pu_dead_letters(events, «sub, 0, 1», dead, &got));
        if (got > 0) redrive(sub, text, sizeof text);
        puts(text);
        out[n++] = w;
    }
    return n;
}

/* Reads the pending events up to tick end into r, no further than needed. */
static void read_due(window *r, int64_t start, int64_t end) {
    const int64_t sub = r->w->sub;
    int64_t cap = 0, after = 0;
    r->due = NULL;
    r->n = 0;
    for (;;) {
        if (r->n + PAGE > cap) {
            cap = 2 * cap + PAGE;
            pulse_event *grown = realloc(r->due, (size_t)cap * sizeof *grown);
            if (!grown) exit(1);
            r->due = grown;
        }
        pulse_event *page = r->due + r->n;
        int64_t got = 0;
        check(pulse_@@pu_pending(events, «sub, after, PAGE», page, &got));
        int64_t keep = 0;
        while (keep < got && page[keep].tick <= end) keep++;
        r->n += keep;
        if (got < PAGE || page[got - 1].tick > end) break;
        after = page[got - 1].id;
    }
    r->first = 0;
    while (r->first < r->n && r->due[r->first].tick <= start) r->first++;
}

typedef struct {
    int64_t start, end;
    const window *report;
    int n;
} report_ctx;

static int report_body(docweave_builder *b, const void *ctx) {
    const report_ctx *x = ctx;
    char text[TEXT];
    int st;
    snprintf(text, sizeof text, "%" PRId64, x->start);
    if ((st = docweave_@@dw_attr(b, «"from", text»))) return st;
    snprintf(text, sizeof text, "%" PRId64, x->end);
    if ((st = docweave_@@dw_attr(b, «"to", text»))) return st;
    for (int i = 0; i < x->n; i++) {
        const window *r = &x->report[i];
        if (window_events(r) == 0) continue;
        const char *label = r->w->label;
        if ((st = docweave_@@dw_open_section(b, «label»))) return st;
        snprintf(text, sizeof text, "%" PRId64, r->w->sub);
        if ((st = docweave_@@dw_attr(b, «"sub", text»))) return st;
        if ((st = docweave_@@dw_open_list(b, «false»))) return st;
        for (int64_t k = r->first; k < r->n; k++) {
            const pulse_event *e = &r->due[k];
            snprintf(text, sizeof text, "#%" PRId64 " at %" PRId64 ": %" PRId64, e->id, e->tick, e->value);
            if ((st = docweave_@@dw_item(b, «text»))) return st;
        }
        if ((st = docweave_@@dw_close_list(b))) return st;
        snprintf(text, sizeof text, "total %" PRId64, window_sum(r));
        if ((st = docweave_@@dw_para(b, «text»))) return st;
        if ((st = docweave_@@dw_close_section(b))) return st;
    }
    return DOCWEAVE_OK;
}

static void put_unless_live(const char *key, int64_t value, const kvtape_entry *live, int64_t nlive) {
    for (int64_t i = 0; i < nlive; i++)
        if (strcmp(live[i].key, key) == 0 && live[i].value == value) return;
    int64_t offset = 0;
    check(kvtape_@@put(tapes, «tape, key, value», &offset));
}

static void record(int64_t end, const window *report, int n, int64_t count) {
    char pre[KVTAPE_KEY_MAX + 1], key[2 * KVTAPE_KEY_MAX];
    snprintf(pre, sizeof pre, "w:%012" PRId64 ":", end);
    static kvtape_entry live[PAGE];
    int64_t nlive = 0, offset = 0;
    check(kvtape_@@scan(tapes, «tape, pre, "", PAGE», live, &nlive));
    snprintf(key, sizeof key, "%scount", pre);
    put_unless_live(key, count, live, nlive);
    for (int i = 0; i < n; i++) {
        if (window_events(&report[i]) == 0) continue;
        snprintf(key, sizeof key, "%ssub:%" PRId64, pre, report[i].w->sub);
        put_unless_live(key, window_sum(&report[i]), live, nlive);
    }
    check(kvtape_@@put(tapes, «tape, NEXT, end», &offset));
}

/* Handles windows from start on; their number and events go to *done and *total. */
static void run_windows(watch **attached, int n, int64_t start, int64_t *done, int64_t *total) {
    window *report = calloc((size_t)n + 1, sizeof *report);
    if (!report) exit(1);
    *done = *total = 0;
    while (start + size <= until) {
        const int64_t end = start + size;
        if (clock_now < end) {
            int64_t emitted = 0;
            check(pulse_@@pu_advance_to(events, «end», &emitted));
            clock_now = end;
        }
        int64_t count = 0;
        for (int i = 0; i < n; i++) {
            report[i].w = attached[i];
            read_due(&report[i], start, end);
            count += window_events(&report[i]);
        }
        char name[2 * WORD];
        snprintf(name, sizeof name, "%s%" PRId64, prefix, end);
        bool exists = false;
        int64_t made = -1;
        int st = docweave_@@dw_exists(docs, «name», &exists);
        if (st == DOCWEAVE_OK && !exists) {
            const report_ctx ctx = {start, end, report, n};
            st = weave(name, false, 0, report_body, &ctx, &made);
        }
        if (st != DOCWEAVE_OK) {
            printf("%" PRId64 ": %s\n", end, DW_KINDS[st]);
            for (int i = 0; i < n; i++) free(report[i].due);
            break;
        }
        record(end, report, n, count);
        int64_t acked = 0;
        for (int i = 0; i < n; i++) {
            if (report[i].n > 0) {
                const int64_t sub = report[i].w->sub, through = report[i].due[report[i].n - 1].id;
                int64_t removed = 0;
                check(pulse_@@pu_ack(events, «sub, through», &removed));
                acked += removed;
            }
            free(report[i].due);
        }
        if (made < 0)
            printf("%" PRId64 ": %s kept events %" PRId64 " acked %" PRId64 "\n", end, name, count, acked);
        else
            printf("%" PRId64 ": %s made %" PRId64 " events %" PRId64 " acked %" PRId64 "\n", end, name, made, count,
                   acked);
        ++*done;
        *total += count;
        start = end;
    }
    free(report);
}

/* The END of the last window the existing index lists, or 0; its root goes to *root. */
static int64_t listed_upto(int64_t *root) {
    static int64_t kids[DOCWEAVE_IDS_MAX];
    int64_t nkids = 0;
    check(docweave_@@dw_root(docs, «index_name», root));
    check(docweave_@@dw_children(docs, «index_name, *root», kids, &nkids));
    if (nkids == 0) return 0;
    const int64_t last = kids[nkids - 1];
    char to[DOCWEAVE_VALUE_MAX + 1];
    int st = docweave_@@dw_get_attr(docs, «index_name, last, "to"», to);
    if (st == DOCWEAVE_NOT_FOUND) return 0;
    check(st);
    return strtoll(to, NULL, 10);
}

typedef struct {
    int64_t end, count;
} listed;

typedef struct {
    const listed *items;
    int64_t n;
} index_ctx;

static int index_body(docweave_builder *b, const void *ctx) {
    const index_ctx *x = ctx;
    for (int64_t i = 0; i < x->n; i++) {
        char to[32], text[TEXT];
        snprintf(to, sizeof to, "%" PRId64, x->items[i].end);
        snprintf(text, sizeof text, "%" PRId64 ": %" PRId64 " events", x->items[i].end, x->items[i].count);
        int st;
        if ((st = docweave_@@dw_open_para(b))) return st;
        if ((st = docweave_@@dw_attr(b, «"to", to»))) return st;
        if ((st = docweave_@@dw_plain(b, «text»))) return st;
        if ((st = docweave_@@dw_close_para(b))) return st;
    }
    return DOCWEAVE_OK;
}

/* The windows the tape records after upto, in order; their number goes to *n. */
static listed *recorded_after(int64_t upto, int64_t *n) {
    static kvtape_entry page[PAGE];
    listed *found = NULL;
    int64_t cap = 0, got = 0;
    char after[KVTAPE_KEY_MAX + 1] = "";
    *n = 0;
    do {
        check(kvtape_@@scan(tapes, «tape, "w:", after, PAGE», page, &got));
        for (int64_t i = 0; i < got; i++) {
            const char *key = page[i].key;
            size_t len = strlen(key);
            int64_t end = strtoll(key + 2, NULL, 10);
            if (len < 6 || strcmp(key + len - 6, ":count") != 0 || end <= upto) continue;
            if (*n == cap) {
                cap = 2 * cap + 16;
                listed *grown = realloc(found, (size_t)cap * sizeof *grown);
                if (!grown) exit(1);
                found = grown;
            }
            found[(*n)++] = (listed){end, page[i].value};
        }
        if (got > 0) snprintf(after, sizeof after, "%s", page[got - 1].key);
    } while (got == PAGE);
    return found;
}

static void update_index(void) {
    bool exists = false;
    int st = docweave_@@dw_exists(docs, «index_name», &exists);
    if (st != DOCWEAVE_OK) {
        printf("index: %s\n", DW_KINDS[st]);
        return;
    }
    int64_t root = 0, upto = 0, n = 0, made = 0;
    if (exists) upto = listed_upto(&root);
    listed *fresh = recorded_after(upto, &n);
    if (n == 0) {
        printf("index %s added 0\n", index_name);
    } else {
        const index_ctx ctx = {fresh, n};
        st = weave(index_name, exists, root, index_body, &ctx, &made);
        if (st != DOCWEAVE_OK)
            printf("index: %s\n", DW_KINDS[st]);
        else
            printf("index %s added %" PRId64 "\n", index_name, n);
    }
    free(fresh);
}

static void notify(int64_t count) {
    for (int i = 0; i < TRIES; i++) {
        int64_t id = 0;
        int st = pulse_@@pu_publish(events, «source, count», &id);
        if (st == PULSE_OK) {
            printf("notified %" PRId64 "\n", id);
            return;
        }
        if (st != PULSE_RETRYABLE) {
            printf("notify %s\n", PU_KINDS[st]);
            return;
        }
    }
    printf("notify retryable\n");
}

static void run(void) {
    int st = kvtape_@@open(tapes, «tape»);
    if (st == KVTAPE_NOT_FOUND) st = kvtape_@@create(tapes, «tape»);
    if (st != KVTAPE_OK) {
        printf("tape: %s\n", KV_KINDS[st]);
        return;
    }
    int64_t start = 0;
    st = kvtape_@@get(tapes, «tape, NEXT», &start);
    if (st == KVTAPE_NOT_FOUND)
        start = first_tick;
    else
        check(st);
    printf("start %" PRId64 "\n", start);
    check(pulse_@@pu_now(events, &clock_now));
    static watch *attached[MAX_WATCHES];
    int n = attach(attached);
    int64_t done = 0, total = 0;
    run_windows(attached, n, start, &done, &total);
    update_index();
    if (total > 0) notify(total);
    int64_t rejected = 0;
    for (int i = 0; i < n; i++) rejected += attached[i]->rejected;
    printf("reported %" PRId64 " windows %" PRId64 " events rejected %" PRId64 "\n", done, total, rejected);
}

int main(void) {
    parse();
    events = pulse_connect();
    docs = docweave_connect();
    tapes = kvtape_connect();
    run();
    pulse_disconnect(events);
    docweave_disconnect(docs);
    kvtape_disconnect(tapes);
    return 0;
}
