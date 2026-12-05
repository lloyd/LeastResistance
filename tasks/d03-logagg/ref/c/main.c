#define _POSIX_C_SOURCE 200809L

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TOP_ERRORS 3
#define MAX_PCT 5
#define MAX_PAIRS 64

static const char *const LEVELS[] = {"DEBUG", "INFO", "WARN", "ERROR"};
enum { LEVEL_WARN = 2, LEVEL_ERROR = 3 };

static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(1);
    }
    return p;
}

static char *xstrndup(const char *s, size_t n) {
    char *p = xrealloc(NULL, n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *xstrdup(const char *s) { return xstrndup(s, strlen(s)); }

/* Output lines are collected and written at the end. */
static char **out_lines;
static size_t nout, capout;

static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *line = xrealloc(NULL, (size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(line, (size_t)n + 1, fmt, ap);
    va_end(ap);
    if (nout == capout) {
        capout = capout ? capout * 2 : 256;
        out_lines = xrealloc(out_lines, capout * sizeof *out_lines);
    }
    out_lines[nout++] = line;
}

static bool all_digits(const char *s, size_t max_len) {
    size_t n = strlen(s);
    if (n == 0 || n > max_len) return false;
    for (size_t i = 0; i < n; i++)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

static bool is_number(const char *s) { return all_digits(s, 9); }

static bool is_service(const char *s) {
    if (*s < 'a' || *s > 'z') return false;
    for (s++; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-')) return false;
    return true;
}

static bool is_request(const char *s) {
    if (!*s) return false;
    for (; *s; s++) {
        char c = *s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) return false;
    }
    return true;
}

static int level_index(const char *s) {
    for (int i = 0; i < 4; i++)
        if (strcmp(LEVELS[i], s) == 0) return i;
    return -1;
}

struct record {
    long long ts;
    int level;
    char *service;
    long long latency;
    char *message;
    char *request; /* NULL when the record has none */
};

static void free_record(struct record *r) {
    free(r->service);
    free(r->message);
    free(r->request);
}

struct pair {
    char key[16];
    char *value;
};

static const char *pair_value(struct pair *pairs, int n, const char *key) {
    for (int i = 0; i < n; i++)
        if (strcmp(pairs[i].key, key) == 0) return pairs[i].value;
    return NULL;
}

/* Splits a logfmt line into pairs; returns the count, or -1 for a bad line.
 * Values are heap strings the caller frees, also on failure. */
static int parse_pairs(const char *line, struct pair *pairs) {
    int n = 0;
    size_t len = strlen(line), i = 0;
    while (i < len) {
        const char *eq = strchr(line + i, '=');
        size_t klen = eq ? (size_t)(eq - line) - i : 0;
        if (!eq || klen == 0 || klen >= sizeof pairs[0].key || n == MAX_PAIRS) return -n - 1;
        for (size_t k = i; k < i + klen; k++)
            if (line[k] < 'a' || line[k] > 'z') return -n - 1;
        memcpy(pairs[n].key, line + i, klen);
        pairs[n].key[klen] = '\0';
        if (pair_value(pairs, n, pairs[n].key)) return -n - 1;
        i += klen + 1;
        char *value = xrealloc(NULL, len - i + 1);
        size_t vlen = 0;
        if (line[i] == '"') {
            for (i++;; i++) {
                if (i >= len || (line[i] == '\\' && line[i + 1] != '"' && line[i + 1] != '\\')) {
                    free(value);
                    return -n - 1;
                }
                if (line[i] == '"') break;
                if (line[i] == '\\') i++;
                value[vlen++] = line[i];
            }
            i++;
        } else {
            while (i < len && line[i] != ' ' && line[i] != '"' && line[i] != '=') value[vlen++] = line[i++];
            if (vlen == 0) {
                free(value);
                return -n - 1;
            }
        }
        value[vlen] = '\0';
        pairs[n++].value = value;
        if (i < len) {
            if (line[i] != ' ') return -n - 1;
            while (line[i] == ' ') i++;
        }
    }
    return n;
}

/* Fills *r and returns true for a valid record line. */
static bool parse_record(const char *line, struct record *r) {
    struct pair pairs[MAX_PAIRS];
    int n = parse_pairs(line, pairs);
    int owned = n < 0 ? -n - 1 : n;
    bool ok = n >= 0;
    const char *ts = ok ? pair_value(pairs, n, "ts") : NULL;
    const char *level = ok ? pair_value(pairs, n, "level") : NULL;
    const char *svc = ok ? pair_value(pairs, n, "svc") : NULL;
    const char *lat = ok ? pair_value(pairs, n, "lat") : NULL;
    const char *msg = ok ? pair_value(pairs, n, "msg") : NULL;
    const char *req = ok ? pair_value(pairs, n, "req") : NULL;
    ok = ok && ts && level && svc && lat && all_digits(ts, 15) && level_index(level) >= 0 && is_service(svc) &&
         is_number(lat) && (!req || is_request(req));
    if (ok) {
        r->ts = strtoll(ts, NULL, 10);
        r->level = level_index(level);
        r->service = xstrdup(svc);
        r->latency = strtoll(lat, NULL, 10);
        r->message = xstrdup(msg ? msg : "");
        r->request = req ? xstrdup(req) : NULL;
    }
    for (int i = 0; i < owned; i++) free(pairs[i].value);
    return ok;
}

/* qsort may not be passed the NULL of an array that was never grown. */
static void sort(void *base, size_t n, size_t size, int (*compare)(const void *, const void *)) {
    if (n > 1) qsort(base, n, size, compare);
}

static int compare_ll(const void *a, const void *b) {
    long long x = *(const long long *)a, y = *(const long long *)b;
    return (x > y) - (x < y);
}

/* Nearest rank: the smallest value with at least p% of values at or below it. */
static long long percentile(const long long *sorted, long long n, long long p) {
    long long rank = (p * n + 99) / 100;
    return sorted[(rank < 1 ? 1 : rank) - 1];
}

struct service {
    char *name;
    long long errors, warnings, suppressed, total, first, last;
    long long *latencies;
    long long count, cap;
    long long hist[4];
};

struct slo {
    char *service;
    long long target, pct;
};

struct alias {
    char *from, *to;
};

struct settings {
    long long slow, gap, quiet, burst_count, burst_span;
    long long pct[MAX_PCT];
    int npct;
    int min_level;
    char **muted;
    int nmuted;
    struct slo *slos;
    int nslos;
    struct alias *aliases;
    int naliases;
};

/* Per-service state that outlives the statistics: recent error times and the last alert. */
struct tracker {
    char *name;
    long long *recent;
    long long nrecent, caprecent;
    bool alerted;
    long long last_alert;
};

struct trace {
    char *request;
    long long count, first, last;
    char **services;
    int nservices;
    bool failed;
};

struct counted {
    char *message;
    long long count;
};

static struct settings cfg = {1000, 10, 0, 3, 60, {50, 90, 99}, 3, 0, NULL, 0, NULL, 0, NULL, 0};
static struct service *services;
static int nservices;
static struct tracker *trackers;
static int ntrackers;
static struct trace *traces;
static int ntraces;
static struct counted *errors;
static int nerrors;
static long long level_counts[4];
static long long records, bad, skipped, duplicates;
static bool has_last_ts;
static long long last_ts;
/* The latest record line, held back until no continuation line can follow it. */
static struct record pending;
static bool has_pending, seen_record;
static long long window, current, late;
static bool has_current;

static int find_name(char **names, int n, const char *name) {
    for (int i = 0; i < n; i++)
        if (strcmp(names[i], name) == 0) return i;
    return -1;
}

static struct service *service_stats(const char *name) {
    for (int i = 0; i < nservices; i++)
        if (strcmp(services[i].name, name) == 0) return &services[i];
    services = xrealloc(services, sizeof *services * (size_t)(nservices + 1));
    struct service *s = &services[nservices++];
    memset(s, 0, sizeof *s);
    s->name = xstrdup(name);
    return s;
}

static struct tracker *tracker(const char *name) {
    for (int i = 0; i < ntrackers; i++)
        if (strcmp(trackers[i].name, name) == 0) return &trackers[i];
    trackers = xrealloc(trackers, sizeof *trackers * (size_t)(ntrackers + 1));
    struct tracker *t = &trackers[ntrackers++];
    memset(t, 0, sizeof *t);
    t->name = xstrdup(name);
    return t;
}

static void add_stats(struct service *s, const struct record *r) {
    if (s->count == 0 || r->ts < s->first) s->first = r->ts;
    if (s->count == 0 || r->ts > s->last) s->last = r->ts;
    if (s->count == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 16;
        s->latencies = xrealloc(s->latencies, sizeof *s->latencies * (size_t)s->cap);
    }
    s->latencies[s->count++] = r->latency;
    s->total += r->latency;
    s->hist[(r->latency >= 10) + (r->latency >= 100) + (r->latency >= 1000)]++;
    if (r->level == LEVEL_ERROR) s->errors++;
    if (r->level == LEVEL_WARN) s->warnings++;
}

static void add_trace(const struct record *r) {
    struct trace *t = NULL;
    for (int i = 0; i < ntraces && !t; i++)
        if (strcmp(traces[i].request, r->request) == 0) t = &traces[i];
    if (!t) {
        traces = xrealloc(traces, sizeof *traces * (size_t)(ntraces + 1));
        t = &traces[ntraces++];
        memset(t, 0, sizeof *t);
        t->request = xstrdup(r->request);
    }
    if (t->count == 0 || r->ts < t->first) t->first = r->ts;
    if (t->count == 0 || r->ts > t->last) t->last = r->ts;
    t->count++;
    if (find_name(t->services, t->nservices, r->service) < 0) {
        t->services = xrealloc(t->services, sizeof *t->services * (size_t)(t->nservices + 1));
        t->services[t->nservices++] = xstrdup(r->service);
    }
    t->failed = t->failed || r->level == LEVEL_ERROR;
}

static void count_error(const char *message) {
    for (int i = 0; i < nerrors; i++) {
        if (strcmp(errors[i].message, message) == 0) {
            errors[i].count++;
            return;
        }
    }
    errors = xrealloc(errors, sizeof *errors * (size_t)(nerrors + 1));
    errors[nerrors++] = (struct counted){xstrdup(message), 1};
}

/* Parses count number arguments into out; false unless there are exactly count. */
static bool numbers(char **args, int nargs, int count, long long *out) {
    if (nargs != count) return false;
    for (int i = 0; i < count; i++) {
        if (!is_number(args[i])) return false;
        out[i] = strtoll(args[i], NULL, 10);
    }
    return true;
}

/* Applies a directive; false unless it is a known one with valid arguments. */
static bool apply(const char *name, char **args, int n) {
    long long v[MAX_PCT];
    if (strcmp(name, "slow") == 0 || strcmp(name, "gap") == 0 || strcmp(name, "quiet") == 0) {
        if (!numbers(args, n, 1, v)) return false;
        *(name[0] == 's' ? &cfg.slow : name[0] == 'g' ? &cfg.gap : &cfg.quiet) = v[0];
    } else if (strcmp(name, "pct") == 0) {
        if (n < 1 || n > MAX_PCT || !numbers(args, n, n, v)) return false;
        for (int i = 0; i < n; i++)
            if (v[i] < 1 || v[i] > 100 || (i > 0 && v[i - 1] >= v[i])) return false;
        memcpy(cfg.pct, v, sizeof *v * (size_t)n);
        cfg.npct = n;
    } else if (strcmp(name, "burst") == 0) {
        if (!numbers(args, n, 2, v) || v[0] < 1 || v[1] < 1) return false;
        cfg.burst_count = v[0];
        cfg.burst_span = v[1];
    } else if (strcmp(name, "minlevel") == 0) {
        if (n != 1 || level_index(args[0]) < 0) return false;
        cfg.min_level = level_index(args[0]);
    } else if (strcmp(name, "alias") == 0) {
        if (n != 2 || !is_service(args[0]) || !is_service(args[1])) return false;
        for (int i = 0; i < cfg.naliases; i++) {
            if (strcmp(cfg.aliases[i].from, args[0]) == 0) {
                free(cfg.aliases[i].to);
                cfg.aliases[i].to = xstrdup(args[1]);
                return true;
            }
        }
        cfg.aliases = xrealloc(cfg.aliases, sizeof *cfg.aliases * (size_t)(cfg.naliases + 1));
        cfg.aliases[cfg.naliases++] = (struct alias){xstrdup(args[0]), xstrdup(args[1])};
    } else if (strcmp(name, "mute") == 0 || strcmp(name, "unmute") == 0) {
        if (n != 1 || !is_service(args[0])) return false;
        int at = find_name(cfg.muted, cfg.nmuted, args[0]);
        if (name[0] == 'm' && at < 0) {
            cfg.muted = xrealloc(cfg.muted, sizeof *cfg.muted * (size_t)(cfg.nmuted + 1));
            cfg.muted[cfg.nmuted++] = xstrdup(args[0]);
        } else if (name[0] == 'u' && at >= 0) {
            free(cfg.muted[at]);
            cfg.muted[at] = cfg.muted[--cfg.nmuted];
        }
    } else if (strcmp(name, "slo") == 0) {
        if (n != 3 || !is_service(args[0]) || !numbers(args + 1, 2, 2, v) || v[1] < 1 || v[1] > 100) return false;
        for (int i = 0; i < cfg.nslos; i++) {
            if (strcmp(cfg.slos[i].service, args[0]) == 0) {
                cfg.slos[i].target = v[0];
                cfg.slos[i].pct = v[1];
                return true;
            }
        }
        cfg.slos = xrealloc(cfg.slos, sizeof *cfg.slos * (size_t)(cfg.nslos + 1));
        cfg.slos[cfg.nslos++] = (struct slo){xstrdup(args[0]), v[0], v[1]};
    } else {
        return false;
    }
    return true;
}

static void bad_line(int number) {
    bad++;
    emit("bad %d", number);
}

static void directive(char *line, int number) {
    char *words[64];
    int n = 0;
    for (char *p = line + 1;; p++) {
        char *space = strchr(p, ' ');
        if (n == 64) {
            bad_line(number);
            return;
        }
        words[n++] = p;
        if (!space) break;
        *space = '\0';
        p = space;
    }
    if (strcmp(words[0], "window") == 0) {
        long long v;
        if (!numbers(words + 1, n - 1, 1, &v) || v < 1 || window > 0 || seen_record) bad_line(number);
        else window = v;
    } else if (n == 1 && strcmp(words[0], "checkpoint") == 0) emit("checkpoint %d n=%lld bad=%lld", number, records, bad);
    else if (!apply(words[0], words + 1, n - 1)) bad_line(number);
}

/* True when this error completes a burst. */
static bool burst(struct tracker *t, const struct record *r) {
    long long drop = 0;
    while (drop < t->nrecent && t->recent[drop] <= r->ts - cfg.burst_span) drop++;
    if (drop > 0) {
        memmove(t->recent, t->recent + drop, sizeof *t->recent * (size_t)(t->nrecent - drop));
        t->nrecent -= drop;
    }
    if (t->nrecent == t->caprecent) {
        t->caprecent = t->caprecent ? t->caprecent * 2 : 8;
        t->recent = xrealloc(t->recent, sizeof *t->recent * (size_t)t->caprecent);
    }
    t->recent[t->nrecent++] = r->ts;
    return t->nrecent == cfg.burst_count;
}

static void close_window(void);

/* Takes ownership of the record's strings. */
static void process(struct record *r) {
    for (int i = 0; i < cfg.naliases; i++) {
        if (strcmp(cfg.aliases[i].from, r->service) == 0) {
            free(r->service);
            r->service = xstrdup(cfg.aliases[i].to);
            break;
        }
    }
    if (r->level < cfg.min_level) {
        skipped++;
        free_record(r);
        return;
    }
    if (window > 0) {
        long long index = r->ts / window;
        if (has_current && index < current) {
            late++;
            emit("late %lld %s", r->ts, r->service);
            free_record(r);
            return;
        }
        if (has_current && index > current) close_window();
        current = index;
        has_current = true;
    }
    if (cfg.quiet > 0 && has_last_ts && r->ts - last_ts >= cfg.quiet) emit("quiet %lld %lld", last_ts, r->ts);
    has_last_ts = true;
    last_ts = r->ts;
    records++;
    struct service *s = service_stats(r->service);
    add_stats(s, r);
    level_counts[r->level]++;
    if (r->request) add_trace(r);
    if (r->latency >= cfg.slow) emit("slow %lld %s %lld", r->ts, r->service, r->latency);
    if (r->level == LEVEL_ERROR) {
        count_error(r->message);
        struct tracker *t = tracker(r->service);
        if (burst(t, r)) emit("burst %lld %s", r->ts, r->service);
        if (find_name(cfg.muted, cfg.nmuted, r->service) >= 0) {
            /* muted: no alert and no suppression */
        } else if (t->alerted && r->ts < t->last_alert + cfg.gap) {
            s->suppressed++;
        } else {
            t->alerted = true;
            t->last_alert = r->ts;
            if (r->message[0]) emit("alert %lld %s: %s", r->ts, r->service, r->message);
            else emit("alert %lld %s", r->ts, r->service);
        }
    }
    free_record(r);
}

static void append_continuation(const char *line) {
    size_t start = strspn(line, " \t"), end = strlen(line);
    while (end > start && (line[end - 1] == ' ' || line[end - 1] == '\t')) end--;
    size_t old = strlen(pending.message), sep = old ? 3 : 0;
    pending.message = xrealloc(pending.message, old + sep + end - start + 1);
    memcpy(pending.message + old, " | ", sep);
    memcpy(pending.message + old + sep, line + start, end - start);
    pending.message[old + sep + end - start] = '\0';
}

static void complete_pending(void) {
    if (has_pending) {
        has_pending = false;
        process(&pending);
    }
}

static char *previous;

static void feed(char *line, int number) {
    if (strspn(line, " \t") == strlen(line)) return;
    if (previous && strcmp(previous, line) == 0) {
        duplicates++;
        return;
    }
    free(previous);
    previous = xstrdup(line);
    if ((line[0] == ' ' || line[0] == '\t') && has_pending) {
        append_continuation(line);
        return;
    }
    complete_pending();
    if (line[0] == '#') {
        directive(line, number);
    } else if (parse_record(line, &pending)) {
        has_pending = true;
        seen_record = true;
    } else {
        bad_line(number);
    }
}

static int compare_names(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static int compare_services(const void *a, const void *b) {
    return strcmp(((const struct service *)a)->name, ((const struct service *)b)->name);
}

static void report_services(void) {
    sort(services, (size_t)nservices, sizeof *services, compare_services);
    for (int i = 0; i < nservices; i++) {
        struct service *s = &services[i];
        sort(s->latencies, (size_t)s->count, sizeof *s->latencies, compare_ll);
        char pcts[256] = "";
        size_t used = 0;
        for (int j = 0; j < cfg.npct; j++)
            used += (size_t)snprintf(pcts + used, sizeof pcts - used, " p%lld=%lld", cfg.pct[j],
                                     percentile(s->latencies, s->count, cfg.pct[j]));
        long long h = (s->total * 200 + s->count) / (2 * s->count);
        emit("%s n=%lld err=%lld warn=%lld%s max=%lld mean=%lld.%02lld supp=%lld hist=%lld/%lld/%lld/%lld span=%lld-%lld",
             s->name, s->count, s->errors, s->warnings, pcts, s->latencies[s->count - 1], h / 100, h % 100,
             s->suppressed, s->hist[0], s->hist[1], s->hist[2], s->hist[3], s->first, s->last);
    }
    char **names = xrealloc(NULL, sizeof *names * (size_t)cfg.nslos);
    for (int i = 0; i < cfg.nslos; i++) names[i] = cfg.slos[i].service;
    sort(names, (size_t)cfg.nslos, sizeof *names, compare_names);
    for (int i = 0; i < cfg.nslos; i++) {
        struct slo *slo = NULL;
        for (int j = 0; j < cfg.nslos; j++)
            if (cfg.slos[j].service == names[i]) slo = &cfg.slos[j];
        for (int j = 0; j < nservices && slo; j++) {
            if (strcmp(services[j].name, slo->service) != 0) continue;
            long long actual = percentile(services[j].latencies, services[j].count, slo->pct);
            emit("slo %s p%lld=%lld target=%lld %s", slo->service, slo->pct, actual, slo->target,
                 actual <= slo->target ? "ok" : "breach");
        }
    }
    free(names);
}

static void close_window(void) {
    emit("window %lld %lld", current * window, (current + 1) * window);
    report_services();
    for (int i = 0; i < nservices; i++) {
        free(services[i].name);
        free(services[i].latencies);
    }
    nservices = 0;
}

static int compare_errors(const void *a, const void *b) {
    const struct counted *x = a, *y = b;
    if (x->count != y->count) return x->count < y->count ? 1 : -1;
    return strcmp(x->message, y->message);
}

static int compare_traces(const void *a, const void *b) {
    return strcmp(((const struct trace *)a)->request, ((const struct trace *)b)->request);
}

static void report_tail(void) {
    emit("levels DEBUG=%lld INFO=%lld WARN=%lld ERROR=%lld", level_counts[0], level_counts[1], level_counts[2],
         level_counts[3]);
    sort(errors, (size_t)nerrors, sizeof *errors, compare_errors);
    for (int i = 0; i < nerrors && i < TOP_ERRORS; i++) {
        const char *m = errors[i].message;
        char *quoted = xrealloc(NULL, strlen(m) * 2 + 1);
        size_t q = 0;
        for (; *m; m++) {
            if (*m == '\\' || *m == '"') quoted[q++] = '\\';
            quoted[q++] = *m;
        }
        quoted[q] = '\0';
        emit("top %lld \"%s\"", errors[i].count, quoted);
        free(quoted);
    }
    sort(traces, (size_t)ntraces, sizeof *traces, compare_traces);
    for (int i = 0; i < ntraces; i++) {
        struct trace *t = &traces[i];
        if (t->count < 2) continue;
        sort(t->services, (size_t)t->nservices, sizeof *t->services, compare_names);
        size_t len = 1;
        for (int j = 0; j < t->nservices; j++) len += strlen(t->services[j]) + 1;
        char *joined = xrealloc(NULL, len);
        size_t at = 0;
        for (int j = 0; j < t->nservices; j++) {
            if (j) joined[at++] = ',';
            size_t n = strlen(t->services[j]);
            memcpy(joined + at, t->services[j], n);
            at += n;
        }
        joined[at] = '\0';
        emit("trace %s n=%lld span=%lld svc=%s status=%s", t->request, t->count, t->last - t->first, joined,
             t->failed ? "failed" : "ok");
        free(joined);
    }
}

static void finish(void) {
    complete_pending();
    if (window == 0) report_services();
    else if (has_current) close_window();
    report_tail();
    if (window > 0) emit("total n=%lld bad=%lld skipped=%lld dup=%lld late=%lld", records, bad, skipped, duplicates, late);
    else emit("total n=%lld bad=%lld skipped=%lld dup=%lld", records, bad, skipped, duplicates);
}

int main(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int number = 0;
    while ((len = getline(&line, &cap, stdin)) >= 0) {
        number++;
        if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
        feed(line, number);
    }
    free(line);
    finish();
    for (size_t i = 0; i < nout; i++) {
        fputs(out_lines[i], stdout);
        fputc('\n', stdout);
    }
    return 0;
}
