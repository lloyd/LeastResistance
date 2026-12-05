#include <stdio.h>
#include <stdlib.h>

#define MAXN 100001
#define MAXM 100000

static int eu[MAXM], ev[MAXM], ord[MAXM], chosen[MAXM], parent[MAXN], size[MAXN];
static long long ew[MAXM];

static int cmp(const void *a, const void *b) {
    int i = *(const int *)a, j = *(const int *)b;
    if (ew[i] != ew[j]) return ew[i] < ew[j] ? -1 : 1;
    return (i > j) - (i < j);
}

static int find(int x) {
    int r = x;
    while (parent[r] != r) r = parent[r];
    while (parent[x] != r) {
        int next = parent[x];
        parent[x] = r;
        x = next;
    }
    return r;
}

int main(void) {
    int n, m, k = 0;
    if (scanf("%d %d", &n, &m) != 2) return 1;
    for (int i = 0; i < m; i++) {
        if (scanf("%d %d %lld", &eu[i], &ev[i], &ew[i]) != 3) return 1;
        ord[i] = i;
    }
    qsort(ord, (size_t)m, sizeof ord[0], cmp);
    for (int v = 1; v <= n; v++) {
        parent[v] = v;
        size[v] = 1;
    }
    long long total = 0;
    for (int j = 0; j < m; j++) {
        int i = ord[j], a = find(eu[i]), b = find(ev[i]);
        if (a == b) continue;
        if (size[a] < size[b] || (size[a] == size[b] && a > b)) {
            int t = a;
            a = b;
            b = t;
        }
        parent[b] = a;
        size[a] += size[b];
        total += ew[i];
        chosen[k++] = i + 1;
    }
    printf("weight %lld\ncomponents %d\nedges", total, n - k);
    for (int i = 0; i < k; i++) printf(" %d", chosen[i]);
    printf("\nparent");
    for (int v = 1; v <= n; v++) printf(" %d", parent[v]);
    putchar('\n');
    return 0;
}
