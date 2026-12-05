#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char text[1000003], mode[8];
static int sym[95], kid[190][2], live[95], codelen[190];
static long long weight[190];
static char code[190][96];

static int take_min(int *n) {
    /* live stays in id order, so the first minimum found has the smallest id. */
    int best = 0;
    for (int i = 1; i < *n; i++)
        if (weight[live[i]] < weight[live[best]]) best = i;
    int id = live[best];
    memmove(live + best, live + best + 1, (size_t)(*n - best - 1) * sizeof live[0]);
    --*n;
    return id;
}

int main(void) {
    int m = 0;
    if (!fgets(mode, sizeof mode, stdin)) return 1;
    if (mode[0] == 'e') {
        if (!fgets(text, sizeof text, stdin)) return 1;
        text[strcspn(text, "\n")] = 0;
        long long count[128] = {0};
        for (const char *p = text; *p; p++) count[(unsigned char)*p]++;
        for (int b = 32; b < 127; b++)
            if (count[b]) sym[m] = b, weight[m++] = count[b];
    } else {
        if (scanf("%d", &m) != 1) return 1;
        for (int i = 0; i < m; i++)
            if (scanf("%d %lld", &sym[i], &weight[i]) != 2) return 1;
    }
    int n = m, next = m;
    for (int i = 0; i < m; i++) live[i] = i;
    while (n > 1) {
        int x = take_min(&n), y = take_min(&n);
        kid[next][0] = x, kid[next][1] = y;
        weight[next] = weight[x] + weight[y];
        live[n++] = next++;
    }
    int root = next - 1;
    if (m == 1) code[0][0] = '0', codelen[0] = 1;
    for (int node = root; node >= m; node--)
        for (int b = 0; b < 2; b++) {
            int c = kid[node][b];
            memcpy(code[c], code[node], (size_t)codelen[node]);
            code[c][codelen[node]] = (char)('0' + b);
            codelen[c] = codelen[node] + 1;
        }

    if (mode[0] == 'e') {
        int index[128] = {0};
        printf("%d\n", m);
        for (int i = 0; i < m; i++) {
            printf("%d %lld %s\n", sym[i], weight[i], code[i]);
            index[sym[i]] = i;
        }
        long long total = 0;
        for (const char *p = text; *p; p++) total += codelen[index[(unsigned char)*p]];
        printf("%lld\n", total);
        int acc = 0, nb = 0;
        for (const char *p = text; *p; p++)
            for (const char *c = code[index[(unsigned char)*p]]; *c; c++) {
                acc = acc << 1 | (*c - '0');
                if (++nb == 8) printf("%02x", acc), acc = nb = 0;
            }
        if (nb) printf("%02x", acc << (8 - nb));
        putchar('\n');
    } else {
        long long nbits;
        if (scanf("%lld %1000002s", &nbits, text) != 2) return 1;
        int node = root;
        for (long long i = 0; i < nbits; i++) {
            char h[2] = {text[i / 4], 0};
            int bit = (int)(strtol(h, NULL, 16) >> (3 - i % 4)) & 1;
            if (m > 1) node = kid[node][bit];
            if (node < m) putchar(sym[node]), node = root;
        }
        putchar('\n');
    }
    return 0;
}
