#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pulse.h"

#define PAGE 100

static void check(int st) {
    if (st != PULSE_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

typedef struct {
    char *s;
    size_t len, cap;
} text_t;

static void append(text_t *t, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) exit(1);
    if (t->len + (size_t)n + 1 > t->cap) {
        t->cap = 2 * (t->len + (size_t)n + 1);
        char *grown = realloc(t->s, t->cap);
        if (!grown) exit(1);
        t->s = grown;
    }
    va_start(ap, fmt);
    vsnprintf(t->s + t->len, t->cap - t->len, fmt, ap);
    va_end(ap);
    t->len += (size_t)n;
}

typedef int (*list_fn)(pulse_client *, int64_t, int64_t, int64_t, pulse_event *, int64_t *);

static int read_pending(pulse_client *c, int64_t sub, int64_t after, int64_t limit, pulse_event *out, int64_t *n) {
    return pulse_@@pu_pending(c, «sub, after, limit», out, n);
}

static int read_dead(pulse_client *c, int64_t sub, int64_t after, int64_t limit, pulse_event *out, int64_t *n) {
    return pulse_@@pu_dead_letters(c, «sub, after, limit», out, n);
}

static int read_backlog(pulse_client *c, int64_t sub, int64_t after, int64_t limit, pulse_event *out, int64_t *n) {
    return pulse_@@pu_backlog(c, «sub, after, limit», out, n);
}

static int64_t count_events(pulse_client *c, list_fn read, int64_t sub) {
    pulse_event page[PAGE];
    int64_t after = 0, total = 0;
    for (;;) {
        int64_t n = 0;
        check(read(c, sub, after, PAGE, page, &n));
        total += n;
        if (n < PAGE) return total;
        after = page[n - 1].id;
    }
}

/* The text printed for one queried name, kept so a name is read only once. */
typedef struct {
    char *name;
    text_t text;
} report_t;

static report_t *reports;
static size_t nreports;
static int64_t sub_ids[PULSE_MAX_SUBS];
static pulse_name sub_targets[PULSE_MAX_SUBS];
static int64_t nsubs;

static void describe(pulse_client *c, const char *name, text_t *t) {
    char kind[PULSE_NAME_MAX + 1];
    int st = pulse_@@pu_kind(c, «name», kind);
    if (st == PULSE_NOT_FOUND) {
        append(t, "%s missing\n", name);
        return;
    }
    if (st == PULSE_INVALID) {
        append(t, "%s invalid\n", name);
        return;
    }
    check(st);
    append(t, "%s %s", name, kind);
    bool source = strcmp(kind, "source") == 0;
    if (!source) {
        pulse_name parents[2];
        int64_t n = 0;
        check(pulse_@@pu_parents(c, «name», parents, &n));
        append(t, " from");
        for (int64_t i = 0; i < n; i++) append(t, " %s", parents[i]);
    }
    int64_t emitted = 0;
    check(pulse_@@pu_emitted(c, «name», &emitted));
    append(t, " emitted %" PRId64 "\n", emitted);
    if (source) {
        pulse_due page[PAGE];
        int64_t start = 0;
        for (;;) {
            int64_t n = 0;
            check(pulse_@@pu_scheduled(c, «name, start, PAGE», page, &n));
            start += n;
            if (n < PAGE) break;
        }
        append(t, "  scheduled %" PRId64 "\n", start);
    }
    for (int64_t i = 0; i < nsubs; i++) {
        if (strcmp(sub_targets[i], name) != 0) continue;
        int64_t sub = sub_ids[i];
        int64_t p = count_events(c, read_pending, sub);
        int64_t d = count_events(c, read_dead, sub);
        int64_t b = count_events(c, read_backlog, sub);
        append(t, "  sub %" PRId64 " pending %" PRId64 " dead %" PRId64 " backlog %" PRId64 "\n", sub, p, d, b);
    }
}

static const char *report(pulse_client *c, const char *name) {
    for (size_t i = 0; i < nreports; i++)
        if (strcmp(reports[i].name, name) == 0) return reports[i].text.s;
    report_t *grown = realloc(reports, (nreports + 1) * sizeof *reports);
    if (!grown) exit(1);
    reports = grown;
    report_t *r = &reports[nreports++];
    size_t len = strlen(name) + 1;
    r->name = malloc(len);
    if (!r->name) exit(1);
    memcpy(r->name, name, len);
    memset(&r->text, 0, sizeof r->text);
    append(&r->text, "%s", "");
    describe(c, name, &r->text);
    return r->text.s;
}

int main(void) {
    pulse_client *c = pulse_connect();
    check(pulse_@@pu_subscriptions(c, sub_ids, &nsubs));
    for (int64_t i = 0; i < nsubs; i++) check(pulse_@@pu_target(c, «sub_ids[i]», sub_targets[i]));

    static pulse_name names[PULSE_MAX_STREAMS];
    int64_t nnames = -1;
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        char q[4096];
        if (sscanf(line, "%4095s", q) != 1) continue;
        if (strcmp(q, "*") == 0) {
            if (nnames < 0) check(pulse_@@pu_streams(c, names, &nnames));
            for (int64_t i = 0; i < nnames; i++) fputs(report(c, names[i]), stdout);
        } else {
            fputs(report(c, q), stdout);
        }
    }
    for (size_t i = 0; i < nreports; i++) {
        free(reports[i].name);
        free(reports[i].text.s);
    }
    free(reports);
    pulse_disconnect(c);
    return 0;
}
