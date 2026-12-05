#include <stdio.h>

#define MAXN 200002
#define MAXM 200000

static int eu[MAXM], ev[MAXM], succ[MAXM], pred[MAXM];
static int so[MAXN + 1], po[MAXN + 1], deg[MAXN], order[MAXN], pos[MAXN], walk[MAXN], heap[MAXN], hn;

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
        so[eu[i] + 1]++;
        po[ev[i] + 1]++;
        deg[ev[i]]++;
    }
    for (int v = 1; v <= n; v++) {
        so[v + 1] += so[v];
        po[v + 1] += po[v];
    }
    for (int i = 0; i < m; i++) {
        succ[so[eu[i]]++] = ev[i];
        pred[po[ev[i]]++] = eu[i];
    }
    for (int v = n; v >= 1; v--) {
        so[v] = so[v - 1];
        po[v] = po[v - 1];
    }
    so[0] = po[0] = 0;
    int cnt = 0;
    for (int v = 1; v <= n; v++)
        if (!deg[v]) push(v);
    while (hn) {
        int u = pop();
        order[cnt++] = u;
        for (int e = so[u]; e < so[u + 1]; e++)
            if (--deg[succ[e]] == 0) push(succ[e]);
    }
    if (cnt == n) {
        printf("order");
        for (int i = 0; i < n; i++) printf(" %d", order[i]);
        putchar('\n');
        return 0;
    }
    int x = 1, len = 0;
    while (!deg[x]) x++;
    for (int v = 1; v <= n; v++) pos[v] = -1;
    while (pos[x] < 0) {
        pos[x] = len;
        walk[len++] = x;
        int best = 0;
        for (int e = po[x]; e < po[x + 1]; e++)
            if (deg[pred[e]] && (!best || pred[e] < best)) best = pred[e];
        x = best;
    }
    int start = pos[x], k = start;
    for (int i = start; i < len; i++)
        if (walk[i] < walk[k]) k = i;
    printf("cycle");
    for (int i = 0; i < len - start; i++) printf(" %d", walk[start + ((k - start) - i + (len - start)) % (len - start)]);
    putchar('\n');
    return 0;
}
