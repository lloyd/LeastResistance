#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Open-addressed index from key to node; at most q nodes ever exist. */
static int64_t *keys, *vals;
static int *prv, *nxt, *slot;
static size_t mask;

static size_t find(int64_t k) {
    size_t h = (size_t)(((uint64_t)k * 0x9E3779B97F4A7C15ULL) >> 20) & mask;
    while (slot[h] != 0 && keys[slot[h]] != k) h = (h + 1) & mask;
    return h;
}

/* Removal with backward shift keeps every probe chain unbroken without tombstones. */
static void erase(int64_t k) {
    size_t h = find(k), j = h;
    for (;;) {
        slot[h] = 0;
        for (;;) {
            j = (j + 1) & mask;
            if (slot[j] == 0) return;
            size_t home = (size_t)(((uint64_t)keys[slot[j]] * 0x9E3779B97F4A7C15ULL) >> 20) & mask;
            if (((j - home) & mask) >= ((j - h) & mask)) break;
        }
        slot[h] = slot[j];
        h = j;
    }
}

static void unlink(int i) {
    nxt[prv[i]] = nxt[i];
    prv[nxt[i]] = prv[i];
}

static void to_front(int i) {
    prv[i] = 0;
    nxt[i] = nxt[0];
    prv[nxt[0]] = i;
    nxt[0] = i;
}

int main(void) {
    long long cap;
    int q, n = 0, size = 0;
    if (scanf("%lld %d", &cap, &q) != 2) return 1;
    keys = calloc((size_t)q + 1, sizeof *keys);
    vals = calloc((size_t)q + 1, sizeof *vals);
    prv = calloc((size_t)q + 1, sizeof *prv);
    nxt = calloc((size_t)q + 1, sizeof *nxt);
    for (mask = 1; mask < 2 * (size_t)q + 2; mask *= 2) {}
    slot = calloc(mask--, sizeof *slot);
    if (!keys || !vals || !prv || !nxt || !slot) return 1;
    char op[8];
    long long k = 0, v = 0;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (strcmp(op, "dump") != 0 && scanf("%lld", &k) != 1) return 1;
        if ((!strcmp(op, "put") || !strcmp(op, "add")) && scanf("%lld", &v) != 1) return 1;
        if (!strcmp(op, "dump")) {
            printf("cache:");
            for (int i = nxt[0]; i != 0; i = nxt[i]) printf(" %lld=%lld", (long long)keys[i], (long long)vals[i]);
            putchar('\n');
            continue;
        }
        if (!strcmp(op, "put")) {
            size_t h = find(k);
            int i = slot[h];
            if (i == 0) {
                i = slot[h] = ++n;
                keys[i] = k;
                size++;
            } else {
                unlink(i);
            }
            vals[i] = v;
            to_front(i);
        } else if (!strcmp(op, "cap")) {
            cap = k;
        } else {
            int i = slot[find(k)];
            if (i == 0) {
                puts("miss");
            } else if (!strcmp(op, "del")) {
                unlink(i);
                erase(k);
                size--;
                puts("deleted");
            } else {
                if (!strcmp(op, "add")) vals[i] += v;
                if (strcmp(op, "peek") != 0) {
                    unlink(i);
                    to_front(i);
                }
                printf("%lld\n", (long long)vals[i]);
            }
            continue;
        }
        while (size > cap) {
            int i = prv[0];
            unlink(i);
            erase(keys[i]);
            size--;
            printf("evict %lld %lld\n", (long long)keys[i], (long long)vals[i]);
        }
    }
    return 0;
}
