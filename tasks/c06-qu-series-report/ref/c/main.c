#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quant.h"

#define PAGE 100

static const char *kind(int st) {
    static const char *names[] = {"ok",       "invalid", "not_found",    "conflict", "denied", "busy",
                                  "mismatch", "inexact", "insufficient", "overflow", "full"};
    if (st < 1 || st > QUANT_FULL) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
    return names[st];
}

/* Prints the report line for one series, or the kind of the first failure. */
static void report(quant_client *c, const char *name, const char *unit, const char *mode) {
    quant_qty *readings = NULL;
    int64_t n = 0;
    int st = QUANT_OK;
    for (;;) {
        quant_qty *grown = realloc(readings, (size_t)(n + PAGE) * sizeof *readings);
        if (!grown) exit(1);
        readings = grown;
        int64_t got = 0;
        st = quant_@@qu_readings(c, «name, n, PAGE», readings + n, &got);
        if (st != QUANT_OK) goto done;
        n += got;
        if (got < PAGE) break;
    }
    if (n == 0) {
        printf("%s: n=0\n", name);
        free(readings);
        return;
    }
    quant_qty total = {0, ""}, v = {0, ""}, lo = readings[0], hi = readings[0];
    st = quant_@@qu_convert(c, «readings[0], unit, mode», &total);
    for (int64_t i = 1; i < n && st == QUANT_OK; i++) {
        int64_t order = 0;
        st = quant_@@qu_convert(c, «readings[i], unit, mode», &v);
        if (st == QUANT_OK) st = quant_@@qu_add(c, «total, v», &total);
        if (st == QUANT_OK) st = quant_@@qu_compare(c, «readings[i], lo», &order);
        if (st == QUANT_OK && order < 0) {
            lo = readings[i];
            continue;
        }
        if (st == QUANT_OK) st = quant_@@qu_compare(c, «readings[i], hi», &order);
        if (st == QUANT_OK && order > 0) hi = readings[i];
    }
    if (st == QUANT_OK) {
        printf("%s: n=%" PRId64 " sum=%" PRId64 " %s min=%" PRId64 " %s max=%" PRId64 " %s\n", name, n, total.amount,
               total.unit, lo.amount, lo.unit, hi.amount, hi.unit);
    }
done:
    if (st != QUANT_OK) printf("%s: %s\n", name, kind(st));
    free(readings);
}

int main(void) {
    static char line[4096];
    quant_client *c = quant_connect();
    while (fgets(line, sizeof line, stdin)) {
        char name[128] = "", unit[128] = "", mode[128] = "";
        if (sscanf(line, "%127s %127s %127s", name, unit, mode) != 3) continue;
        report(c, name, unit, mode);
    }
    quant_disconnect(c);
    return 0;
}
