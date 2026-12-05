#include <stdio.h>

static long long a[100000];
static int n;

static int bound(long long x, int le) {
    int lo = 0, hi = n;
    while (lo < hi) {
        int m = (lo + hi) / 2;
        if (a[m] < x || (le && a[m] == x)) lo = m + 1;
        else hi = m;
    }
    return lo;
}

int main(void) {
    int q;
    long long x;
    if (scanf("%d", &n) != 1) return 1;
    for (int i = 0; i < n; i++)
        if (scanf("%lld", &a[i]) != 1) return 1;
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%lld", &x) == 1) printf("%d %d\n", bound(x, 0), bound(x, 1));
    return 0;
}
