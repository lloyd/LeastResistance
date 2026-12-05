#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cronicle.h"

#define ATTEMPTS 3
#define MAX_STEPS 256

typedef struct {
    char w[6][64];
    int n;
} step_words;

/* A finished step: the start a moved booking had, or -1 for a new booking. */
typedef struct {
    int64_t id, old;
} done_step;

static void fail(int st) {
    fprintf(stderr, "unexpected status %d\n", st);
    exit(1);
}

static const char *reason(int st) {
    switch (st) {
    case CRONICLE_INVALID: return "invalid";
    case CRONICLE_NOT_FOUND: return "missing";
    case CRONICLE_BLOCKED: return "blocked";
    case CRONICLE_CONFLICT: return "taken";
    case CRONICLE_REFUSED: return "refused";
    default: fail(st);
    }
    return NULL;
}

static int move_retrying(cronicle_client *c, int64_t id, int64_t start, long tries) {
    int st;
    long k = 1;
    while ((st = cronicle_@@cr_move(c, «id, start»)) == CRONICLE_REFUSED && k < tries) k++;
    return st;
}

static int step(cronicle_client *c, const step_words *s, done_step *log, int *n_log, char *word) {
    cronicle_date d;
    int64_t t, start;
    int st = cronicle_@@cr_parse_date(c, «s->w[2]», &d);
    if (!st) st = cronicle_@@cr_parse_time(c, «s->w[3]», &t);
    if (!st) st = cronicle_@@cr_stamp(c, «d, t», &start);
    if (st) return st;
    if (strcmp(s->w[0], "book") == 0) {
        int64_t id, stop = start + strtoll(s->w[4], NULL, 10);
        for (int k = 0; k < ATTEMPTS; k++) {
            st = cronicle_@@cr_book(c, «s->w[1], start, stop, s->w[5]», &id);
            if (st != CRONICLE_REFUSED) break;
        }
        if (st) return st;
        log[(*n_log)++] = (done_step){id, -1};
        sprintf(word, "#%" PRId64, id);
        return 0;
    }
    int64_t id = strtoll(s->w[1], NULL, 10);
    cronicle_booking bk;
    st = cronicle_@@cr_booking(c, «id», &bk);
    if (!st) st = move_retrying(c, id, start, ATTEMPTS);
    if (st) return st;
    log[(*n_log)++] = (done_step){id, bk.start};
    sprintf(word, "~%" PRId64, id);
    return 0;
}

static void batch(cronicle_client *c, int n, const step_words *steps, int n_steps) {
    static done_step log[MAX_STEPS];
    int n_log = 0;
    char line[MAX_STEPS * 24 + 64];
    int used = snprintf(line, sizeof line, "batch %d ok:", n);
    for (int k = 0; k < n_steps; k++) {
        char word[32];
        int st = step(c, &steps[k], log, &n_log, word);
        if (!st) {
            used += snprintf(line + used, sizeof line - (size_t)used, " %s", word);
            continue;
        }
        const char *why = reason(st);
        for (int i = n_log - 1; i >= 0; i--) {
            st = log[i].old < 0 ? cronicle_@@cr_cancel(c, «log[i].id») : move_retrying(c, log[i].id, log[i].old, LONG_MAX);
            if (st) fail(st);
        }
        printf("batch %d failed at step %d: %s\n", n, k + 1, why);
        return;
    }
    puts(line);
}

int main(void) {
    static step_words steps[MAX_STEPS];
    cronicle_client *c = cronicle_connect();
    char line[512];
    int n = 0, n_steps = -1;
    while (fgets(line, sizeof line, stdin)) {
        step_words s;
        s.n = sscanf(line, "%63s %63s %63s %63s %63s %63s", s.w[0], s.w[1], s.w[2], s.w[3], s.w[4], s.w[5]);
        if (s.n == 1 && strcmp(s.w[0], "batch") == 0) {
            n_steps = 0;
        } else if (s.n == 1 && strcmp(s.w[0], "end") == 0 && n_steps >= 0) {
            batch(c, ++n, steps, n_steps);
            n_steps = -1;
        } else if (n_steps >= 0 && n_steps < MAX_STEPS && s.n > 0) {
            steps[n_steps++] = s;
        }
    }
    cronicle_disconnect(c);
    return 0;
}
