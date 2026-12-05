#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GOLDEN 0x9E3779B97F4A7C15ULL

static long long *cnt;

static uint64_t mix64(uint64_t z) {
    z += GOLDEN;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

int main(void) {
    int d, q;
    uint64_t w, seed, seeds[10], x;
    char mode[16], op[8];
    if (scanf("%d %" SCNu64 " %" SCNu64 " %15s %d", &d, &w, &seed, mode, &q) != 5) return 1;
    for (int j = 0; j < d; j++) seeds[j] = mix64(seed + (uint64_t)j * GOLDEN);
    cnt = calloc((size_t)d * w, sizeof *cnt);
    if (!cnt) return 1;
    int plain = !strcmp(mode, "plain");
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "dump")) {
            for (int j = 0; j < d; j++)
                for (uint64_t c = 0; c < w; c++) printf("%lld%c", cnt[j * w + c], c + 1 < w ? ' ' : '\n');
            continue;
        }
        if (scanf("%" SCNu64, &x) != 1) return 1;
        long long *cell[10], est = 0, c = 0;
        for (int j = 0; j < d; j++) {
            cell[j] = &cnt[j * w + mix64(x ^ seeds[j]) % w];
            if (j == 0 || *cell[j] < est) est = *cell[j];
        }
        if (!strcmp(op, "est")) {
            printf("%lld\n", est);
            continue;
        }
        if (scanf("%lld", &c) != 1) return 1;
        for (int j = 0; j < d; j++) {
            if (plain) *cell[j] += c;
            else if (*cell[j] < est + c) *cell[j] = est + c;
        }
    }
    return 0;
}
