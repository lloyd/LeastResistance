#include <stdint.h>
#include <stdio.h>

static int64_t a[150][151];
static int piv[151];

static int64_t power(int64_t b, int64_t e, int64_t p) {
    int64_t r = 1;
    for (; e; e >>= 1, b = b * b % p)
        if (e & 1) r = r * b % p;
    return r;
}

int main(void) {
    int64_t p;
    int n, m, rank = 0;
    if (scanf("%lld %d %d", (long long *)&p, &n, &m) != 3) return 1;
    for (int i = 0; i < n; i++)
        for (int j = 0; j <= m; j++) {
            long long v;
            if (scanf("%lld", &v) != 1) return 1;
            a[i][j] = (v % p + p) % p;
        }
    for (int c = 0; c <= m; c++) {
        int k = rank;
        while (k < n && a[k][c] == 0) k++;
        if (k == n) continue;
        for (int j = 0; j <= m; j++) {
            int64_t t = a[k][j];
            a[k][j] = a[rank][j];
            a[rank][j] = t;
        }
        int64_t inv = power(a[rank][c], p - 2, p);
        for (int j = 0; j <= m; j++) a[rank][j] = a[rank][j] * inv % p;
        for (int i = 0; i < n; i++) {
            int64_t f = a[i][c];
            if (i == rank || f == 0) continue;
            for (int j = 0; j <= m; j++) a[i][j] = ((a[i][j] - f * a[rank][j]) % p + p) % p;
        }
        piv[rank++] = c;
    }
    if (rank > 0 && piv[rank - 1] == m) {
        printf("rank %d\nnone\n", rank - 1);
        return 0;
    }
    printf("rank %d\n%s\n", rank, rank == m ? "unique" : "many");
    int64_t x[150] = {0};
    for (int i = 0; i < rank; i++) x[piv[i]] = a[i][m];
    for (int j = 0; j < m; j++) printf(j ? " %lld" : "%lld", (long long)x[j]);
    putchar('\n');
    for (int f = 0, r = 0; f < m; f++) {
        if (r < rank && piv[r] == f) {
            r++;
            continue;
        }
        for (int j = 0; j < m; j++) x[j] = j == f;
        for (int i = 0; i < rank; i++) x[piv[i]] = (p - a[i][f]) % p;
        for (int j = 0; j < m; j++) printf(j ? " %lld" : "%lld", (long long)x[j]);
        putchar('\n');
    }
    return 0;
}
