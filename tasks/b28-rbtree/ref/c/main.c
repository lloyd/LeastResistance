#include <stdio.h>
#include <string.h>

#define MAXN 120001

/* Index 0 is the black nil sentinel; deletion fixup reads and writes its parent. */
static long long key[MAXN];
static int ch[MAXN][2], par[MAXN], sz[MAXN], n, root;
static char red[MAXN];

static void rotate(int x, int d) {
    int y = ch[x][!d], m = ch[y][d], p = par[x];
    ch[x][!d] = m;
    if (m) par[m] = x;
    par[y] = p;
    if (!p) root = y;
    else ch[p][ch[p][1] == x] = y;
    ch[y][d] = x;
    par[x] = y;
    sz[y] = sz[x];
    sz[x] = sz[ch[x][0]] + sz[ch[x][1]] + 1;
}

static int find(long long k) {
    int x = root;
    while (x && key[x] != k) x = ch[x][k > key[x]];
    return x;
}

static void transplant(int u, int v) {
    int p = par[u];
    if (!p) root = v;
    else ch[p][ch[p][1] == u] = v;
    par[v] = p;
}

static void insert(long long k) {
    if (find(k)) return;
    int z = ++n, p = 0;
    for (int x = root; x; x = ch[x][k > key[x]]) {
        sz[x]++;
        p = x;
    }
    key[z] = k;
    red[z] = 1;
    sz[z] = 1;
    par[z] = p;
    if (!p) root = z;
    else ch[p][k > key[p]] = z;
    while (red[par[z]]) {
        int q = par[z], g = par[q], d = ch[g][1] == q, y = ch[g][!d];
        if (red[y]) {
            red[q] = red[y] = 0;
            red[g] = 1;
            z = g;
        } else {
            if (z == ch[q][!d]) {
                z = q;
                rotate(z, d);
            }
            red[par[z]] = 0;
            red[par[par[z]]] = 1;
            rotate(par[par[z]], !d);
        }
    }
    red[root] = 0;
}

static void delete(long long k) {
    int z = find(k), y = z, x;
    if (!z) return;
    if (ch[z][0] && ch[z][1])
        for (y = ch[z][1]; ch[y][0];) y = ch[y][0];
    for (int a = par[y]; a; a = par[a]) sz[a]--;
    int black = !red[y];
    if (!ch[z][0] || !ch[z][1]) {
        x = ch[z][!ch[z][0]];
        transplant(z, x);
    } else {
        x = ch[y][1];
        if (par[y] == z) {
            par[x] = y;
        } else {
            transplant(y, x);
            ch[y][1] = ch[z][1];
            par[ch[y][1]] = y;
        }
        transplant(z, y);
        ch[y][0] = ch[z][0];
        par[ch[y][0]] = y;
        red[y] = red[z];
        sz[y] = sz[z];
    }
    if (!black) return;
    while (x != root && !red[x]) {
        int p = par[x], d = ch[p][0] != x, w = ch[p][!d];
        if (red[w]) {
            red[w] = 0;
            red[p] = 1;
            rotate(p, d);
            w = ch[p][!d];
        }
        if (!red[ch[w][0]] && !red[ch[w][1]]) {
            red[w] = 1;
            x = p;
        } else {
            if (!red[ch[w][!d]]) {
                red[ch[w][d]] = 0;
                red[w] = 1;
                rotate(w, !d);
                w = ch[p][!d];
            }
            red[w] = red[p];
            red[p] = 0;
            red[ch[w][!d]] = 0;
            rotate(p, d);
            x = root;
        }
    }
    red[x] = 0;
}

static int stack[MAXN];

int main(void) {
    int q;
    char op[8];
    long long v = 0;
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (strcmp(op, "dump") != 0 && scanf("%lld", &v) != 1) return 1;
        if (!strcmp(op, "insert")) {
            insert(v);
        } else if (!strcmp(op, "delete")) {
            delete(v);
        } else if (!strcmp(op, "rank")) {
            long long r = 0;
            for (int x = root; x;) {
                if (key[x] < v) {
                    r += sz[ch[x][0]] + 1;
                    x = ch[x][1];
                } else {
                    x = ch[x][0];
                }
            }
            printf("%lld\n", r);
        } else if (!strcmp(op, "select")) {
            if (v > sz[root]) {
                puts("none");
                continue;
            }
            int x = root;
            while (v != sz[ch[x][0]] + 1) {
                if (v <= sz[ch[x][0]]) {
                    x = ch[x][0];
                } else {
                    v -= sz[ch[x][0]] + 1;
                    x = ch[x][1];
                }
            }
            printf("%lld\n", key[x]);
        } else {
            int top = 0;
            fputs("tree:", stdout);
            if (root) stack[top++] = root;
            while (top) {
                int x = stack[--top];
                printf(" %lld%c", key[x], red[x] ? 'R' : 'B');
                if (ch[x][1]) stack[top++] = ch[x][1];
                if (ch[x][0]) stack[top++] = ch[x][0];
            }
            putchar('\n');
        }
    }
    return 0;
}
