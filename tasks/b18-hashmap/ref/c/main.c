#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EMPTY, TOMB, LIVE };

typedef struct {
    int state;
    long long key, val;
} Slot;

static Slot *t;

static uint64_t mix64(uint64_t z) {
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static size_t home(long long k, size_t m) { return (size_t)(mix64((uint64_t)k) & (m - 1)); }

static void place(Slot *n, size_t m, long long k, long long v) {
    size_t i = home(k, m);
    for (size_t j = 1; n[i].state != EMPTY; j++) i = (i + j) & (m - 1);
    n[i] = (Slot){LIVE, k, v};
}

int main(void) {
    size_t m = 8, live = 0, tomb = 0;
    t = calloc(m, sizeof *t);
    int q;
    char op[8];
    long long k, v;
    if (!t || scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "dump")) {
            printf("size %zu live %zu tomb %zu:", m, live, tomb);
            for (size_t i = 0; i < m; i++) {
                if (t[i].state == LIVE) printf(" %lld=%lld", t[i].key, t[i].val);
                else printf(" %c", t[i].state == EMPTY ? '.' : '#');
            }
            putchar('\n');
            continue;
        }
        if (scanf("%lld", &k) != 1) return 1;
        size_t i = home(k, m), first = SIZE_MAX;
        for (size_t j = 1; t[i].state != EMPTY && !(t[i].state == LIVE && t[i].key == k); i = (i + j++) & (m - 1)) {
            if (t[i].state == TOMB && first == SIZE_MAX) first = i;
        }
        int found = t[i].state == LIVE;
        if (!strcmp(op, "get")) {
            if (found) printf("%lld\n", t[i].val);
            else puts("missing");
        } else if (!strcmp(op, "del")) {
            if (found) {
                t[i].state = TOMB;
                live--;
                tomb++;
            }
            puts(found ? "deleted" : "missing");
        } else {
            if (scanf("%lld", &v) != 1) return 1;
            if (found) {
                t[i].val = v;
                puts("updated");
                continue;
            }
            if (4 * (live + tomb + 1) > 3 * m) {
                size_t size = 8;
                while (size < 2 * (live + 1)) size *= 2;
                Slot *n = calloc(size, sizeof *n);
                if (!n) return 1;
                for (size_t x = 0; x < m; x++)
                    if (t[x].state == LIVE) place(n, size, t[x].key, t[x].val);
                place(n, size, k, v);
                free(t);
                t = n;
                m = size;
                tomb = 0;
            } else {
                if (first != SIZE_MAX) {
                    i = first;
                    tomb--;
                }
                t[i] = (Slot){LIVE, k, v};
            }
            live++;
            puts("inserted");
        }
    }
    return 0;
}
