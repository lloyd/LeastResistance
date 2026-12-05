#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *bits;

static void positions(const char *w, uint64_t m, int k, uint64_t *ps) {
    uint64_t h1 = 0xCBF29CE484222325ULL;
    for (; *w; w++) h1 = (h1 ^ (unsigned char)*w) * 0x100000001B3ULL;
    uint64_t z = h1 + 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    uint64_t h2 = (z ^ (z >> 31)) | 1;
    for (int i = 0; i < k; i++) ps[i] = (h1 + (uint64_t)i * h2) % m;
}

int main(void) {
    uint64_t m, ps[20];
    int k, q;
    long ones = 0;
    char op[8], w[32];
    if (scanf("%lu %d %d", &m, &k, &q) != 3) return 1;
    bits = calloc((m + 7) / 8, 1);
    if (!bits) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "count")) {
            printf("%ld\n", ones);
        } else if (!strcmp(op, "dump")) {
            for (uint64_t i = 0; i < (m + 7) / 8; i++) printf("%02x", bits[i]);
            putchar('\n');
        } else {
            if (scanf("%31s", w) != 1) return 1;
            positions(w, m, k, ps);
            int fresh = 0, hit = 1;
            for (int i = 0; i < k; i++) {
                unsigned char bit = (unsigned char)(1u << (ps[i] & 7));
                if (!(bits[ps[i] >> 3] & bit)) {
                    hit = 0;
                    if (!strcmp(op, "add")) {
                        bits[ps[i] >> 3] |= bit;
                        fresh++;
                    }
                }
            }
            if (!strcmp(op, "add")) {
                ones += fresh;
                printf("%d\n", fresh);
            } else {
                puts(hit ? "maybe" : "no");
            }
        }
    }
    return 0;
}
