#include <stdio.h>

#define MAXN 100002
#define MAXM 150000

static int eu[MAXM], ev[MAXM], adj[MAXM], start[MAXN + 1], it[MAXN];
static int idx[MAXN], low[MAXN], comp[MAXN], onstk[MAXN], stk[MAXN], cs[MAXN];
static int mstart[MAXN + 1], members[MAXN], stamp[MAXN], deg[MAXN], key[MAXN];
static int cadj[MAXM], cstart[MAXN + 1], heap[MAXN], hn;

static void push(int v) {
    int i = hn++;
    while (i > 0 && heap[(i - 1) / 2] > v) {
        heap[i] = heap[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    heap[i] = v;
}

static int pop(void) {
    int top = heap[0], v = heap[--hn], i = 0;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= hn) break;
        if (c + 1 < hn && heap[c + 1] < heap[c]) c++;
        if (heap[c] >= v) break;
        heap[i] = heap[c];
        i = c;
    }
    heap[i] = v;
    return top;
}

int main(void) {
    int n, m;
    if (scanf("%d %d", &n, &m) != 2) return 1;
    for (int i = 0; i < m; i++) {
        if (scanf("%d %d", &eu[i], &ev[i]) != 2) return 1;
        start[eu[i] + 1]++;
    }
    for (int v = 1; v <= n; v++) start[v + 1] += start[v];
    for (int v = 0; v <= n; v++) it[v] = start[v];
    for (int i = 0; i < m; i++) adj[it[eu[i]]++] = ev[i];
    for (int v = 1; v <= n; v++) it[v] = start[v];
    // Iterative Tarjan: a long path would overflow the call stack.
    int counter = 0, sp = 0, k = 0;
    for (int root = 1; root <= n; root++) {
        if (idx[root]) continue;
        int top = 0;
        cs[top++] = root;
        idx[root] = low[root] = ++counter;
        stk[sp++] = root;
        onstk[root] = 1;
        while (top) {
            int v = cs[top - 1];
            if (it[v] < start[v + 1]) {
                int w = adj[it[v]++];
                if (!idx[w]) {
                    idx[w] = low[w] = ++counter;
                    stk[sp++] = w;
                    onstk[w] = 1;
                    cs[top++] = w;
                } else if (onstk[w] && idx[w] < low[v]) {
                    low[v] = idx[w];
                }
                continue;
            }
            top--;
            if (top && low[v] < low[cs[top - 1]]) low[cs[top - 1]] = low[v];
            if (low[v] == idx[v]) {
                k++;
                int w;
                do {
                    w = stk[--sp];
                    onstk[w] = 0;
                    comp[w] = k;
                } while (w != v);
            }
        }
    }
    for (int v = 1; v <= n; v++) mstart[comp[v] + 1]++;
    for (int c = 1; c <= k; c++) mstart[c + 1] += mstart[c];
    for (int c = 0; c <= k; c++) it[c] = mstart[c];
    for (int v = 1; v <= n; v++) members[it[comp[v]]++] = v;
    int e = 0;
    for (int a = 1; a <= k; a++) {
        key[a] = members[mstart[a]];
        cstart[a] = e;
        for (int j = mstart[a]; j < mstart[a + 1]; j++) {
            int u = members[j];
            for (int x = start[u]; x < start[u + 1]; x++) {
                int b = comp[adj[x]];
                if (b != a && stamp[b] != a) {
                    stamp[b] = a;
                    cadj[e++] = b;
                    deg[b]++;
                }
            }
        }
    }
    cstart[k + 1] = e;
    printf("%d %d\n", k, e);
    for (int a = 1; a <= k; a++)
        if (!deg[a]) push(key[a]);
    while (hn) {
        int a = comp[pop()];
        for (int j = mstart[a]; j < mstart[a + 1]; j++) printf(j > mstart[a] ? " %d" : "%d", members[j]);
        putchar('\n');
        for (int x = cstart[a]; x < cstart[a + 1]; x++)
            if (--deg[cadj[x]] == 0) push(key[cadj[x]]);
    }
    return 0;
}
