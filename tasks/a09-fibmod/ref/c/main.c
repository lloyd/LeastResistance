#include <stdio.h>

typedef unsigned long long u64;

static void fib(u64 n, u64 p, u64 *f0, u64 *f1) {
    if (n == 0) {
        *f0 = 0;
        *f1 = 1;
        return;
    }
    u64 a, b;
    fib(n >> 1, p, &a, &b);
    u64 c = a * ((2 * b + p - a) % p) % p, e = (a * a + b * b) % p;
    *f0 = n & 1 ? e : c;
    *f1 = n & 1 ? (c + e) % p : e;
}

int main(void) {
    int q;
    u64 n, p, a, b;
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%llu %llu", &n, &p) == 2) {
        fib(n, p, &a, &b);
        printf("%llu\n", a);
    }
    return 0;
}
