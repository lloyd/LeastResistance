#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quant.h"

#define PAGE 100
#define ATTEMPTS 3

static const char *kind(int st) {
    static const char *names[] = {"ok",       "invalid", "not_found",    "conflict", "denied", "busy",
                                  "mismatch", "inexact", "insufficient", "overflow", "full"};
    if (st < 1 || st > QUANT_FULL) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
    return names[st];
}

static void archive(quant_client *c, const char *series, const char *unit, const char *reg) {
    quant_qty q, v;
    int64_t index = 0;
    int st = quant_@@qu_load(c, «reg», &q);
    if (!st) st = quant_@@qu_convert(c, «q, unit, "nearest"», &v);
    if (!st) st = quant_@@qu_record(c, «series, v», &index);
    if (st) {
        printf("%s: %s\n", reg, kind(st));
        return;
    }
    for (int attempt = 1; attempt <= ATTEMPTS; attempt++) {
        st = quant_@@qu_clear(c, «reg»);
        if (st != QUANT_BUSY) break;
    }
    if (st == QUANT_OK) {
        printf("%s: archived as %s[%" PRId64 "] = %" PRId64 " %s\n", reg, series, index, v.amount, v.unit);
        return;
    }
    if (quant_@@qu_truncate(c, «series, index») != QUANT_OK) exit(1);
    printf("%s: %s\n", reg, kind(st));
}

/* Every register name with the prefix; *count gets how many. The caller frees the result. */
static quant_name *matching(quant_client *c, const char *prefix, int64_t *count) {
    quant_name *names = NULL;
    int64_t n = 0, got = 0;
    char after[QUANT_NAME_MAX + 1] = "";
    do {
        quant_name *grown = realloc(names, (size_t)(n + PAGE) * sizeof *names);
        if (!grown) exit(1);
        names = grown;
        if (quant_@@qu_registers(c, «prefix, after, PAGE», names + n, &got) != QUANT_OK) exit(1);
        n += got;
        if (got > 0) snprintf(after, sizeof after, "%s", names[n - 1].name);
    } while (got == PAGE);
    *count = n;
    return names;
}

int main(void) {
    static char line[4096];
    char series[64] = "", unit[64] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "archive %63s %63s", series, unit) != 2) return 1;
    quant_client *c = quant_connect();
    char dim[QUANT_NAME_MAX + 1];
    int st = quant_@@qu_dimension_of(c, «unit», dim);
    if (st) {
        printf("%s: %s\n", unit, kind(st));
        quant_disconnect(c);
        return 0;
    }
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '*') {
            line[len - 1] = 0;
            int64_t n = 0;
            quant_name *names = matching(c, line, &n);
            if (n == 0) printf("%s*: none\n", line);
            for (int64_t i = 0; i < n; i++) archive(c, series, unit, names[i].name);
            free(names);
        } else {
            archive(c, series, unit, line);
        }
    }
    int64_t n = 0;
    st = quant_@@qu_series_length(c, «series», &n);
    if (st != QUANT_OK && st != QUANT_NOT_FOUND) return 1;
    printf("%s: %" PRId64 " readings\n", series, st == QUANT_OK ? n : 0);
    quant_disconnect(c);
    return 0;
}
