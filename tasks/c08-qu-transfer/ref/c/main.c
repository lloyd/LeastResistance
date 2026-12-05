#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quant.h"

#define PAGE 100
#define MAX_STEPS 64

static const char *kind(int st) {
    static const char *names[] = {"ok",       "invalid", "not_found",    "conflict", "denied", "busy",
                                  "mismatch", "inexact", "insufficient", "overflow", "full"};
    if (st < 1 || st > QUANT_FULL) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
    return names[st];
}

typedef struct {
    bool withdrew;
    char reg[64];
    quant_qty q;
} step;

/* Runs one batch; on failure rolls it back, sets *move and returns the failing status. */
static int apply(quant_client *c, char *line, int *move) {
    static step done[MAX_STEPS];
    int ndone = 0, st = QUANT_OK;
    *move = 0;
    for (char *mv = line; mv && st == QUANT_OK;) {
        char *next = strstr(mv, "; ");
        if (next) {
            *next = 0;
            next += 2;
        }
        char src[64], dst[64], unit[64];
        long long amount = 0;
        if (sscanf(mv, "%63s %63s %lld %63s", src, dst, &amount, unit) != 4) exit(1);
        quant_qty q = {amount, ""}, r;
        snprintf(q.unit, sizeof q.unit, "%s", unit);
        (*move)++;
        st = quant_@@qu_withdraw(c, «src, q», &r);
        if (st == QUANT_OK) {
            done[ndone] = (step){true, "", q};
            snprintf(done[ndone++].reg, sizeof done[0].reg, "%s", src);
            st = quant_@@qu_deposit(c, «dst, q», &r);
        }
        if (st == QUANT_OK) {
            done[ndone] = (step){false, "", q};
            snprintf(done[ndone++].reg, sizeof done[0].reg, "%s", dst);
        }
        mv = next;
    }
    for (int i = ndone - 1; i >= 0 && st != QUANT_OK; i--) {
        quant_qty r;
        int undo = done[i].withdrew ? quant_@@qu_deposit(c, «done[i].reg, done[i].q», &r)
                                    : quant_@@qu_withdraw(c, «done[i].reg, done[i].q», &r);
        if (undo != QUANT_OK) exit(1);
    }
    return st;
}

int main(void) {
    static char line[8192];
    quant_client *c = quant_connect();
    int n = 0;
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        int move = 0, st = apply(c, line, &move);
        n++;
        if (st == QUANT_OK) printf("batch %d ok\n", n);
        else printf("batch %d failed at move %d: %s\n", n, move, kind(st));
    }
    quant_name page[PAGE];
    char after[QUANT_NAME_MAX + 1] = "";
    int64_t got = 0;
    do {
        if (quant_@@qu_registers(c, «"", after, PAGE», page, &got) != QUANT_OK) return 1;
        for (int64_t i = 0; i < got; i++) {
            quant_qty q;
            if (quant_@@qu_load(c, «page[i].name», &q) != QUANT_OK) return 1;
            printf("%s = %" PRId64 " %s\n", page[i].name, q.amount, q.unit);
        }
        if (got > 0) snprintf(after, sizeof after, "%s", page[got - 1].name);
    } while (got == PAGE);
    quant_disconnect(c);
    return 0;
}
