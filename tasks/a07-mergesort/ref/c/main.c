#include <stdio.h>
#include <string.h>

static long long x[100000], y[100000];

int main(void) {
    int n;
    long long inv = 0, *a = x, *b = y;
    if (scanf("%d", &n) != 1) return 1;
    for (int i = 0; i < n; i++)
        if (scanf("%lld", &a[i]) != 1) return 1;
    for (int w = 1; w < n; w *= 2) {
        for (int lo = 0; lo < n; lo += 2 * w) {
            int mid = lo + w < n ? lo + w : n, hi = lo + 2 * w < n ? lo + 2 * w : n;
            int i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                if (a[j] < a[i]) {
                    inv += mid - i;
                    b[k++] = a[j++];
                } else {
                    b[k++] = a[i++];
                }
            }
            memcpy(b + k, a + i, sizeof *a * (size_t)(mid - i));
            memcpy(b + k + mid - i, a + j, sizeof *a * (size_t)(hi - j));
        }
        long long *t = a;
        a = b;
        b = t;
    }
    printf("%lld\n", inv);
    for (int i = 0; i < n; i++) printf(i ? " %lld" : "%lld", a[i]);
    putchar('\n');
    return 0;
}
