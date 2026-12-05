#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quant.h"

typedef struct {
    char unit[QUANT_NAME_MAX + 1];
    char dim[QUANT_NAME_MAX + 1];
} dim_entry;

typedef struct {
    char unit[QUANT_NAME_MAX + 1];
    int64_t num, den;
} factor_entry;

typedef struct {
    char dim[QUANT_NAME_MAX + 1];
    quant_name units[QUANT_UNITS_MAX];
    int64_t count;
} ranked_entry;

static dim_entry dims[QUANT_UNITS_MAX];
static size_t ndims;
static factor_entry factors[QUANT_UNITS_MAX];
static size_t nfactors;
static ranked_entry ranked[QUANT_DIMENSIONS_MAX];
static size_t nranked;

static void need(int st) {
    if (st != QUANT_OK) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static const factor_entry *factor_of(const char *unit) {
    for (size_t i = 0; i < nfactors; i++)
        if (strcmp(factors[i].unit, unit) == 0) return &factors[i];
    return NULL;
}

static int bigger_first(const void *pa, const void *pb) {
    const char *a = ((const quant_name *)pa)->name, *b = ((const quant_name *)pb)->name;
    const factor_entry *fa = factor_of(a), *fb = factor_of(b);
    int64_t x = fa->num * fb->den, y = fb->num * fa->den;
    if (x != y) return x > y ? -1 : 1;
    return strcmp(a, b);
}

static const char *dimension_of(quant_client *c, const char *unit) {
    for (size_t i = 0; i < ndims; i++)
        if (strcmp(dims[i].unit, unit) == 0) return dims[i].dim;
    dim_entry *e = &dims[ndims++];
    snprintf(e->unit, sizeof e->unit, "%s", unit);
    need(quant_@@qu_dimension_of(c, «unit», e->dim));
    return e->dim;
}

static const ranked_entry *units_of(quant_client *c, const char *dim) {
    for (size_t i = 0; i < nranked; i++)
        if (strcmp(ranked[i].dim, dim) == 0) return &ranked[i];
    ranked_entry *e = &ranked[nranked++];
    snprintf(e->dim, sizeof e->dim, "%s", dim);
    need(quant_@@qu_units(c, «dim», e->units, &e->count));
    for (int64_t i = 0; i < e->count; i++) {
        if (factor_of(e->units[i].name)) continue;
        factor_entry *f = &factors[nfactors++];
        snprintf(f->unit, sizeof f->unit, "%s", e->units[i].name);
        need(quant_@@qu_factor(c, «f->unit», &f->num, &f->den));
    }
    qsort(e->units, (size_t)e->count, sizeof e->units[0], bigger_first);
    return e;
}

int main(void) {
    static char line[4096];
    quant_client *c = quant_connect();
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        quant_qty q;
        int st = quant_@@qu_parse(c, «line», &q);
        if (st == QUANT_INVALID) {
            puts("invalid");
            continue;
        }
        if (st == QUANT_NOT_FOUND) {
            puts("unknown");
            continue;
        }
        need(st);
        const ranked_entry *e = units_of(c, dimension_of(c, q.unit));
        for (int64_t i = 0; i < e->count; i++) {
            quant_qty r;
            st = quant_@@qu_convert(c, «q, e->units[i].name, "exact"», &r);
            if (st == QUANT_INEXACT) continue;
            need(st);
            printf("%" PRId64 " %s\n", r.amount, r.unit);
            break;
        }
    }
    quant_disconnect(c);
    return 0;
}
