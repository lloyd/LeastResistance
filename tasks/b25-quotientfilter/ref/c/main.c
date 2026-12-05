#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXN (1 << 16)

typedef struct {
    int count;
    unsigned char occ[MAXN], cont[MAXN], shf[MAXN];
    uint64_t rem[MAXN];
} Filter;

static Filter filters[2];
static size_t n;
static int qbits, rbits;
static uint64_t fpx[MAXN], fpv[MAXN];

static size_t next(size_t i) { return (i + 1) & (n - 1); }

static int used(const Filter *f, size_t i) { return f->occ[i] | f->cont[i] | f->shf[i]; }

static size_t run_start(const Filter *f, size_t x) {
    size_t b = x;
    while (f->shf[b]) b = (b - 1) & (n - 1);
    size_t s = b;
    while (b != x) {
        do s = next(s); while (f->cont[s]);
        do b = next(b); while (!f->occ[b]);
    }
    return s;
}

static int lookup(const Filter *f, size_t x, uint64_t v) {
    if (!f->occ[x]) return 0;
    size_t p = run_start(f, x);
    do {
        if (f->rem[p] == v) return 1;
        p = next(p);
    } while (f->cont[p]);
    return 0;
}

static int insert(Filter *f, size_t x, uint64_t v) {
    if (!used(f, x)) {
        f->occ[x] = 1;
        f->rem[x] = v;
        f->count++;
        return 1;
    }
    int had = f->occ[x];
    f->occ[x] = 1;
    size_t s = run_start(f, x), p = s;
    if (had) {
        while (f->rem[p] < v && f->cont[next(p)]) p = next(p);
        if (f->rem[p] == v) return 0;
        if (f->rem[p] < v) p = next(p);
    }
    uint64_t rem = v;
    unsigned char cont = had && p != s, shf = p != x;
    for (size_t i = p;; i = next(i)) {
        int empty = !used(f, i);
        uint64_t r = f->rem[i];
        unsigned char c = f->cont[i];
        f->rem[i] = rem;
        f->cont[i] = cont;
        f->shf[i] = shf;
        if (empty) break;
        rem = r;
        cont = c;
        shf = 1;
    }
    if (had && p == s) f->cont[next(s)] = 1;
    f->count++;
    return 1;
}

static void fingerprint(uint64_t z, size_t *x, uint64_t *v) {
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    uint64_t fp = (z ^ (z >> 31)) >> (64 - qbits - rbits);
    *x = (size_t)(fp >> rbits);
    *v = fp & ((1ULL << rbits) - 1);
}

int main(void) {
    int ops;
    char op[8], name[2], arg[24];
    if (scanf("%d %d %d", &qbits, &rbits, &ops) != 3) return 1;
    n = (size_t)1 << qbits;
    while (ops-- > 0 && scanf("%7s %1s", op, name) == 2) {
        Filter *f = &filters[name[0] - 'A'];
        if (!strcmp(op, "count")) {
            printf("%d\n", f->count);
        } else if (!strcmp(op, "dump")) {
            printf("%s:", name);
            for (size_t i = 0; i < n; i++) {
                if (used(f, i)) printf(" %d%d%d:%" PRIu64, f->occ[i], f->cont[i], f->shf[i], f->rem[i]);
                else printf(" .");
            }
            putchar('\n');
        } else {
            if (scanf("%23s", arg) != 1) return 1;
            if (!strcmp(op, "merge")) {
                const Filter *src = &filters[arg[0] - 'A'];
                size_t m = 0;
                int added = 0;
                for (size_t x = 0; x < n; x++) {
                    if (!src->occ[x]) continue;
                    size_t p = run_start(src, x);
                    do {
                        fpx[m] = x;
                        fpv[m++] = src->rem[p];
                        p = next(p);
                    } while (src->cont[p]);
                }
                for (size_t i = 0; i < m; i++) added += insert(f, fpx[i], fpv[i]);
                printf("%d\n", added);
                continue;
            }
            size_t x;
            uint64_t v;
            fingerprint(strtoull(arg, NULL, 10), &x, &v);
            if (!strcmp(op, "insert")) puts(insert(f, x, v) ? "ok" : "dup");
            else puts(lookup(f, x, v) ? "yes" : "no");
        }
    }
    return 0;
}
