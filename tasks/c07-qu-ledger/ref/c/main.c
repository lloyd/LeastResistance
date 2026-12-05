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

static void put_reg(const char *reg, const quant_qty *q) { printf("%s = %" PRId64 " %s\n", reg, q->amount, q->unit); }

static int total(quant_client *c, const char *unit) {
    quant_qty acc, q, v;
    int st = quant_@@qu_make(c, «0, unit», &acc);
    if (st) return st;
    int64_t n = 0, got = 0;
    quant_name page[PAGE];
    char after[QUANT_NAME_MAX + 1] = "";
    do {
        st = quant_@@qu_registers(c, «"", after, PAGE», page, &got);
        if (st) return st;
        for (int64_t i = 0; i < got; i++) {
            st = quant_@@qu_load(c, «page[i].name», &q);
            if (st) return st;
            st = quant_@@qu_convert(c, «q, unit, "nearest"», &v);
            if (st == QUANT_MISMATCH) continue;
            if (!st) st = quant_@@qu_add(c, «acc, v», &acc);
            if (st) return st;
            n++;
        }
        if (got > 0) snprintf(after, sizeof after, "%s", page[got - 1].name);
    } while (got == PAGE);
    printf("total %" PRId64 " %s over %" PRId64 " registers\n", acc.amount, acc.unit, n);
    return QUANT_OK;
}

static int dims(quant_client *c) {
    quant_name ds[QUANT_DIMENSIONS_MAX];
    static quant_name units[QUANT_UNITS_MAX];
    char base[QUANT_NAME_MAX + 1];
    int64_t nd = 0, nu = 0;
    int st = quant_@@qu_dimensions(c, ds, &nd);
    for (int64_t i = 0; i < nd && !st; i++) {
        st = quant_@@qu_base_unit(c, «ds[i].name», base);
        if (!st) st = quant_@@qu_units(c, «ds[i].name», units, &nu);
        if (!st) printf("%s %s %" PRId64 "\n", ds[i].name, base, nu);
    }
    return st;
}

/* Runs one command, printing its lines; returns the status of the call that failed, if any. */
static int run(quant_client *c, char f[][64]) {
    const char *cmd = f[0], *a = f[1];
    quant_qty q, r;
    int st;
    if (strcmp(cmd, "set") == 0 || strcmp(cmd, "add") == 0 || strcmp(cmd, "sub") == 0) {
        char text[160];
        snprintf(text, sizeof text, "%s %s", f[2], f[3]);
        st = quant_@@qu_parse(c, «text», &q);
        if (st) return st;
        if (strcmp(cmd, "set") == 0) {
            st = quant_@@qu_store(c, «a, q»);
            r = q;
        } else if (strcmp(cmd, "sub") == 0) {
            st = quant_@@qu_withdraw(c, «a, q», &r);
        } else {
            st = quant_@@qu_deposit(c, «a, q», &r);
            if (st == QUANT_NOT_FOUND) {
                st = quant_@@qu_store(c, «a, q»);
                r = q;
            }
        }
        if (!st) put_reg(a, &r);
        return st;
    }
    if (strcmp(cmd, "in") == 0) {
        st = quant_@@qu_rebase(c, «a, f[2], f[3]», &r);
        if (!st) put_reg(a, &r);
        return st;
    }
    if (strcmp(cmd, "scale") == 0) {
        st = quant_@@qu_load(c, «a», &q);
        if (!st) st = quant_@@qu_scale(c, «q, strtoll(f[2], NULL, 10), strtoll(f[3], NULL, 10), f[4]», &r);
        if (!st) st = quant_@@qu_store(c, «a, r»);
        if (!st) put_reg(a, &r);
        return st;
    }
    if (strcmp(cmd, "drop") == 0 || strcmp(cmd, "seal") == 0 || strcmp(cmd, "unseal") == 0) {
        if (cmd[0] == 'd') st = quant_@@qu_clear(c, «a»);
        else if (cmd[0] == 's') st = quant_@@qu_seal(c, «a»);
        else st = quant_@@qu_unseal(c, «a»);
        if (!st) printf("%s %s\n", a, cmd[0] == 'd' ? "dropped" : cmd[0] == 's' ? "sealed" : "unsealed");
        return st;
    }
    if (strcmp(cmd, "unit") == 0) {
        int64_t num = 0, den = 0;
        char dim[QUANT_NAME_MAX + 1], base[QUANT_NAME_MAX + 1];
        st = quant_@@qu_define_unit(c, «a, f[4], strtoll(f[2], NULL, 10), strtoll(f[3], NULL, 10)»);
        if (!st) st = quant_@@qu_factor(c, «a», &num, &den);
        if (!st) st = quant_@@qu_dimension_of(c, «a», dim);
        if (!st) st = quant_@@qu_base_unit(c, «dim», base);
        if (!st) printf("%s = %" PRId64 "/%" PRId64 " %s\n", a, num, den, base);
        return st;
    }
    if (strcmp(cmd, "dim") == 0) {
        st = quant_@@qu_define_dimension(c, «a, f[2]»);
        if (!st) printf("%s base %s\n", a, f[2]);
        return st;
    }
    if (strcmp(cmd, "forget") == 0) {
        st = quant_@@qu_remove_unit(c, «a»);
        if (!st) printf("%s forgotten\n", a);
        return st;
    }
    if (strcmp(cmd, "total") == 0) return total(c, a);
    return dims(c);
}

int main(void) {
    static char line[4096];
    quant_client *c = quant_connect();
    while (fgets(line, sizeof line, stdin)) {
        char f[6][64] = {{0}};
        int n = 0;
        line[strcspn(line, "\n")] = 0;
        for (char *w = strtok(line, " "); w && n < 6; w = strtok(NULL, " ")) snprintf(f[n++], sizeof f[0], "%s", w);
        int st = run(c, f);
        if (st) puts(kind(st));
    }
    quant_disconnect(c);
    return 0;
}
