#include <stdio.h>

#define MAXN 200002
#define MAXM 200000
#define MOD 1000000007LL
#define INF 0x3f3f3f3f3f3f3f3fLL

typedef struct {
    long long d;
    int v;
} Item;

static int eu[MAXM], ev[MAXM], ew[MAXM], to[MAXM], wt[MAXM], start[MAXN + 1], pred[MAXN], path[MAXN];
static long long dist[MAXN], ways[MAXN];
static Item heap[MAXM + 1];
static int hn;

static void push(Item x) {
    int i = hn++;
    while (i > 0 && heap[(i - 1) / 2].d > x.d) {
        heap[i] = heap[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    heap[i] = x;
}

static Item pop(void) {
    Item top = heap[0], x = heap[--hn];
    int i = 0;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= hn) break;
        if (c + 1 < hn && heap[c + 1].d < heap[c].d) c++;
        if (heap[c].d >= x.d) break;
        heap[i] = heap[c];
        i = c;
    }
    heap[i] = x;
    return top;
}

int main(void) {
    int n, m, s, q;
    if (scanf("%d %d %d", &n, &m, &s) != 3) return 1;
    for (int i = 0; i < m; i++) {
        if (scanf("%d %d %d", &eu[i], &ev[i], &ew[i]) != 3) return 1;
        start[eu[i] + 1]++;
    }
    for (int v = 1; v <= n; v++) start[v + 1] += start[v];
    for (int i = 0; i < m; i++) {
        int e = start[eu[i]]++;
        to[e] = ev[i];
        wt[e] = ew[i];
    }
    for (int v = n; v >= 1; v--) start[v] = start[v - 1];
    start[0] = 0;
    for (int v = 1; v <= n; v++) dist[v] = INF;
    dist[s] = 0;
    ways[s] = 1;
    push((Item){0, s});
    while (hn) {
        Item it = pop();
        int u = it.v;
        if (it.d > dist[u]) continue;
        for (int e = start[u]; e < start[u + 1]; e++) {
            int v = to[e];
            long long nd = it.d + wt[e];
            if (nd < dist[v]) {
                dist[v] = nd;
                ways[v] = ways[u];
                push((Item){nd, v});
            } else if (nd == dist[v]) {
                ways[v] = (ways[v] + ways[u]) % MOD;
            }
        }
    }
    for (int u = n; u >= 1; u--)
        for (int e = start[u]; e < start[u + 1]; e++)
            if (dist[u] + wt[e] == dist[to[e]]) pred[to[e]] = u;
    if (scanf("%d", &q) != 1) return 1;
    while (q--) {
        int x;
        if (scanf("%d", &x) != 1) return 1;
        if (dist[x] == INF) {
            puts("unreachable");
            continue;
        }
        int len = 0;
        for (int y = x; y != s; y = pred[y]) path[len++] = y;
        printf("%lld %lld %d", dist[x], ways[x], s);
        while (len) printf(" %d", path[--len]);
        putchar('\n');
    }
    return 0;
}
