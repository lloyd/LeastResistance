#include <stdio.h>

#define MAXN 25001
#define MAXE 160000

static int to[MAXE], nxt[MAXE], head[MAXN], it[MAXN], level[MAXN], queue[MAXN], path[MAXN], eu[MAXE / 2], ev[MAXE / 2];
static long long cap[MAXE];
static int n, s, t, ne;

static void add(int a, int b, long long c) {
    to[ne] = b;
    cap[ne] = c;
    nxt[ne] = head[a];
    head[a] = ne++;
}

static int levels(void) {
    for (int v = 1; v <= n; v++) level[v] = -1;
    level[s] = 0;
    int qh = 0, qt = 0;
    queue[qt++] = s;
    while (qh < qt) {
        int u = queue[qh++];
        for (int e = head[u]; e != -1; e = nxt[e])
            if (cap[e] && level[to[e]] < 0) {
                level[to[e]] = level[u] + 1;
                queue[qt++] = to[e];
            }
    }
    return level[t] >= 0;
}

int main(void) {
    int m;
    if (scanf("%d %d %d %d", &n, &m, &s, &t) != 4) return 1;
    for (int v = 1; v <= n; v++) head[v] = -1;
    for (int i = 0; i < m; i++) {
        long long c;
        if (scanf("%d %d %lld", &eu[i], &ev[i], &c) != 3) return 1;
        add(eu[i], ev[i], c);
        add(ev[i], eu[i], 0);
    }
    long long flow = 0;
    while (levels()) {
        for (int v = 1; v <= n; v++) it[v] = head[v];
        for (;;) {
            int len = 0, u = s;
            while (u != t) {
                int e = it[u];
                while (e != -1 && !(cap[e] && level[to[e]] == level[u] + 1)) e = nxt[e];
                it[u] = e;
                if (e != -1) {
                    path[len++] = e;
                    u = to[e];
                } else if (len) {
                    // A dead end can never reach the sink in this phase.
                    level[u] = -1;
                    u = to[path[--len] ^ 1];
                } else {
                    break;
                }
            }
            if (u != t) break;
            long long f = cap[path[0]];
            for (int i = 1; i < len; i++)
                if (cap[path[i]] < f) f = cap[path[i]];
            for (int i = 0; i < len; i++) {
                cap[path[i]] -= f;
                cap[path[i] ^ 1] += f;
            }
            flow += f;
        }
    }
    printf("flow %lld\nside", flow);
    for (int v = 1; v <= n; v++)
        if (level[v] >= 0) printf(" %d", v);
    printf("\ncut");
    for (int i = 0; i < m; i++)
        if (level[eu[i]] >= 0 && level[ev[i]] < 0) printf(" %d", i + 1);
    putchar('\n');
    return 0;
}
