#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    size_t n = 0;
    long long q = 0;
    if (scanf("%zu %lld", &n, &q) != 2) return 1;
    long long *arrive = malloc(n * sizeof *arrive);
    long long *rem = malloc(n * sizeof *rem);
    /* A ring of n slots: no job is ever queued twice. */
    size_t *ring = malloc(n * sizeof *ring);
    if (!arrive || !rem || !ring) return 1;
    for (size_t i = 0; i < n; i++)
        if (scanf("%lld %lld", &arrive[i], &rem[i]) != 2) return 1;

    static char obuf[1 << 16];
    setvbuf(stdout, obuf, _IOFBF, sizeof obuf);
    size_t head = 0, tail = 0, size = 0, nxt = 0, done = 0;
    long long t = 0;
    while (done < n) {
        for (; nxt < n && arrive[nxt] <= t; nxt++, size++) {
            ring[tail] = nxt;
            tail = tail + 1 == n ? 0 : tail + 1;
        }
        if (size == 0) {
            t = arrive[nxt];
            continue;
        }
        size_t j = ring[head];
        head = head + 1 == n ? 0 : head + 1;
        size--;
        long long r = rem[j] < q ? rem[j] : q;
        t += r;
        rem[j] -= r;
        for (; nxt < n && arrive[nxt] <= t; nxt++, size++) {
            ring[tail] = nxt;
            tail = tail + 1 == n ? 0 : tail + 1;
        }
        if (rem[j] > 0) {
            ring[tail] = j;
            tail = tail + 1 == n ? 0 : tail + 1;
            size++;
        } else {
            done++;
            printf("%zu %lld\n", j + 1, t);
        }
    }
    free(arrive);
    free(rem);
    free(ring);
    return 0;
}
