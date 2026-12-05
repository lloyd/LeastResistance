#include <stdio.h>
#include <stdlib.h>

static char s[200001];
static int sa[200000], rnk[200000], tmp[200000], lcp[200000];
static long long key[200000];

static int by_key(const void *a, const void *b) {
    long long x = key[*(const int *)a], y = key[*(const int *)b];
    return (x > y) - (x < y);
}

int main(void) {
    int n;
    if (scanf("%d %200000s", &n, s) != 2) return 1;
    for (int i = 0; i < n; i++) {
        sa[i] = i;
        rnk[i] = (unsigned char)s[i];
    }
    for (int k = 1;; k *= 2) {
        /* Byte values reach 122, so the multiplier must exceed both n and 123. */
        for (int i = 0; i < n; i++) key[i] = (long long)rnk[i] * (n + 128) + (i + k < n ? rnk[i + k] + 1 : 0);
        qsort(sa, n, sizeof sa[0], by_key);
        tmp[sa[0]] = 0;
        for (int i = 1; i < n; i++) tmp[sa[i]] = tmp[sa[i - 1]] + (key[sa[i]] != key[sa[i - 1]]);
        for (int i = 0; i < n; i++) rnk[i] = tmp[i];
        if (rnk[sa[n - 1]] == n - 1) break;
    }
    long long distinct = (long long)n * (n + 1) / 2;
    for (int i = 0, h = 0; i < n; i++) {
        if (rnk[i] == 0) {
            h = 0;
            continue;
        }
        int j = sa[rnk[i] - 1];
        while (i + h < n && j + h < n && s[i + h] == s[j + h]) h++;
        lcp[rnk[i]] = h;
        distinct -= h;
        if (h > 0) h--;
    }
    printf("%lld\n", distinct);
    for (int i = 0; i < n; i++) printf("%d%c", sa[i], i + 1 < n ? ' ' : '\n');
    for (int i = 0; i < n; i++) printf("%d%c", lcp[i], i + 1 < n ? ' ' : '\n');
    return 0;
}
