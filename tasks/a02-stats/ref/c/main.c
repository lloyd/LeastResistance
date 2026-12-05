#include <stdio.h>
#include <stdlib.h>

int main(void) {
    long long n, x, s = 0, mn = 0, mx = 0;
    if (scanf("%lld", &n) != 1) return 1;
    for (long long i = 0; i < n; i++) {
        if (scanf("%lld", &x) != 1) return 1;
        s += x;
        if (i == 0 || x < mn) mn = x;
        if (i == 0 || x > mx) mx = x;
    }
    long long r = (200 * llabs(s) + n) / (2 * n);
    printf("sum %lld\nmin %lld\nmax %lld\nmean %s%lld.%02lld\n", s, mn, mx, s < 0 && r > 0 ? "-" : "",
           r / 100, r % 100);
    return 0;
}
