#include <stdio.h>
#include <string.h>

#define MAXN 50000

static long long sm[4 * MAXN], mn[4 * MAXN], tv[4 * MAXN], a[MAXN];
static char ts[4 * MAXN];

static long long min2(long long x, long long y) { return x < y ? x : y; }

static void build(size_t k, int lo, int hi) {
    if (lo == hi) {
        sm[k] = mn[k] = a[lo];
        return;
    }
    int mid = (lo + hi) / 2;
    build(2 * k, lo, mid);
    build(2 * k + 1, mid + 1, hi);
    sm[k] = sm[2 * k] + sm[2 * k + 1];
    mn[k] = min2(mn[2 * k], mn[2 * k + 1]);
}

static void apply(size_t k, int len, int set, long long v) {
    if (set) {
        sm[k] = v * len;
        mn[k] = tv[k] = v;
        ts[k] = 1;
    } else {
        sm[k] += v * len;
        mn[k] += v;
        tv[k] += v;
    }
}

static void push(size_t k, int lo, int mid, int hi) {
    if (ts[k] || tv[k]) {
        apply(2 * k, mid - lo + 1, ts[k], tv[k]);
        apply(2 * k + 1, hi - mid, ts[k], tv[k]);
        ts[k] = 0;
        tv[k] = 0;
    }
}

static void update(size_t k, int lo, int hi, int l, int r, int set, long long v) {
    if (r < lo || hi < l) return;
    if (l <= lo && hi <= r) {
        apply(k, hi - lo + 1, set, v);
        return;
    }
    int mid = (lo + hi) / 2;
    push(k, lo, mid, hi);
    update(2 * k, lo, mid, l, r, set, v);
    update(2 * k + 1, mid + 1, hi, l, r, set, v);
    sm[k] = sm[2 * k] + sm[2 * k + 1];
    mn[k] = min2(mn[2 * k], mn[2 * k + 1]);
}

static void query(size_t k, int lo, int hi, int l, int r, long long *s, long long *m) {
    if (r < lo || hi < l) return;
    if (l <= lo && hi <= r) {
        *s += sm[k];
        *m = min2(*m, mn[k]);
        return;
    }
    int mid = (lo + hi) / 2;
    push(k, lo, mid, hi);
    query(2 * k, lo, mid, l, r, s, m);
    query(2 * k + 1, mid + 1, hi, l, r, s, m);
}

int main(void) {
    int n, q, l, r;
    char op[4];
    long long v;
    if (scanf("%d %d", &n, &q) != 2) return 1;
    for (int i = 0; i < n; i++)
        if (scanf("%lld", &a[i]) != 1) return 1;
    build(1, 0, n - 1);
    while (q-- > 0 && scanf("%3s %d %d", op, &l, &r) == 3) {
        if (!strcmp(op, "add") || !strcmp(op, "set")) {
            if (scanf("%lld", &v) != 1) return 1;
            update(1, 0, n - 1, l, r, op[0] == 's', v);
        } else {
            long long s = 0, m = (long long)1 << 62;
            query(1, 0, n - 1, l, r, &s, &m);
            printf("%lld\n", op[0] == 's' ? s : m);
        }
    }
    return 0;
}
