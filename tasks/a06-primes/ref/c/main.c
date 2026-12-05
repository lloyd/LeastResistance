#include <stdio.h>

#define N 2000100

static char comp[N];
static int cnt[N], primes[N / 10];

int main(void) {
    int np = 0, q, n;
    for (int i = 2; i < N; i++) {
        if (!comp[i]) {
            primes[np++] = i;
            for (long long j = (long long)i * i; j < N; j += i) comp[j] = 1;
        }
        cnt[i] = np;
    }
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%d", &n) == 1) printf("%d %d\n", cnt[n], primes[cnt[n]] - primes[cnt[n] - 1]);
    return 0;
}
