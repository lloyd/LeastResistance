#include <stdio.h>
#include <string.h>

/* Every node but the root holds a key, so live nodes never exceed q + 2. */
#define MAXN 120003

typedef struct {
    int n, leaf;
    long long key[19];
    int c[20];
} Node;

static Node pool[MAXN];
static int freed[MAXN], nfreed, used, t, root;

static int node(int leaf) {
    int x = nfreed ? freed[--nfreed] : used++;
    pool[x].n = 0;
    pool[x].leaf = leaf;
    return x;
}

static int below(const Node *x, long long k) {
    int i = 0;
    while (i < x->n && x->key[i] < k) i++;
    return i;
}

static int find(long long k) {
    for (int x = root;;) {
        int i = below(&pool[x], k);
        if (i < pool[x].n && pool[x].key[i] == k) return 1;
        if (pool[x].leaf) return 0;
        x = pool[x].c[i];
    }
}

static void split(Node *x, int j) {
    int ri = node(pool[x->c[j]].leaf);
    Node *c = &pool[x->c[j]], *r = &pool[ri];
    r->n = t - 1;
    memcpy(r->key, c->key + t, sizeof(long long) * (t - 1));
    memcpy(r->c, c->c + t, sizeof(int) * t);
    memmove(x->key + j + 1, x->key + j, sizeof(long long) * (x->n - j));
    memmove(x->c + j + 2, x->c + j + 1, sizeof(int) * (x->n - j));
    x->key[j] = c->key[t - 1];
    x->c[j + 1] = ri;
    x->n++;
    c->n = t - 1;
}

static void insert(long long k) {
    if (pool[root].n == 2 * t - 1) {
        int r = node(0);
        pool[r].c[0] = root;
        root = r;
        split(&pool[r], 0);
    }
    Node *x = &pool[root];
    while (!x->leaf) {
        int j = below(x, k);
        if (pool[x->c[j]].n == 2 * t - 1) {
            split(x, j);
            if (k > x->key[j]) j++;
        }
        x = &pool[x->c[j]];
    }
    int j = below(x, k);
    memmove(x->key + j + 1, x->key + j, sizeof(long long) * (x->n - j));
    x->key[j] = k;
    x->n++;
}

static Node *merge(Node *x, int j) {
    Node *a = &pool[x->c[j]], *b = &pool[x->c[j + 1]];
    freed[nfreed++] = x->c[j + 1];
    a->key[a->n] = x->key[j];
    memcpy(a->key + a->n + 1, b->key, sizeof(long long) * b->n);
    memcpy(a->c + a->n + 1, b->c, sizeof(int) * (b->n + 1));
    a->n += b->n + 1;
    memmove(x->key + j, x->key + j + 1, sizeof(long long) * (x->n - j - 1));
    memmove(x->c + j + 1, x->c + j + 2, sizeof(int) * (x->n - j - 1));
    x->n--;
    return a;
}

static void delete(long long k) {
    Node *x = &pool[root];
    for (;;) {
        int j = below(x, k);
        if (j < x->n && x->key[j] == k) {
            if (x->leaf) {
                memmove(x->key + j, x->key + j + 1, sizeof(long long) * (x->n - j - 1));
                x->n--;
                break;
            }
            Node *y = &pool[x->c[j]], *z = &pool[x->c[j + 1]];
            if (y->n >= t) {
                Node *w = y;
                while (!w->leaf) w = &pool[w->c[w->n]];
                k = x->key[j] = w->key[w->n - 1];
                x = y;
            } else if (z->n >= t) {
                Node *w = z;
                while (!w->leaf) w = &pool[w->c[0]];
                k = x->key[j] = w->key[0];
                x = z;
            } else {
                x = merge(x, j);
            }
            continue;
        }
        Node *c = &pool[x->c[j]];
        if (c->n == t - 1) {
            Node *l = j > 0 ? &pool[x->c[j - 1]] : NULL, *r = j < x->n ? &pool[x->c[j + 1]] : NULL;
            if (l && l->n >= t) {
                memmove(c->key + 1, c->key, sizeof(long long) * c->n);
                memmove(c->c + 1, c->c, sizeof(int) * (c->n + 1));
                c->key[0] = x->key[j - 1];
                c->c[0] = l->c[l->n];
                x->key[j - 1] = l->key[--l->n];
                c->n++;
            } else if (r && r->n >= t) {
                c->key[c->n] = x->key[j];
                c->c[++c->n] = r->c[0];
                x->key[j] = r->key[0];
                memmove(r->key, r->key + 1, sizeof(long long) * (r->n - 1));
                memmove(r->c, r->c + 1, sizeof(int) * r->n);
                r->n--;
            } else {
                c = merge(x, r ? j : j - 1);
            }
        }
        x = c;
    }
    if (pool[root].n == 0 && !pool[root].leaf) {
        freed[nfreed++] = root;
        root = pool[root].c[0];
    }
}

static void dump(int x, int *first) {
    printf("%s[", *first ? "" : " ");
    *first = 0;
    for (int i = 0; i < pool[x].n; i++) printf(i ? " %lld" : "%lld", pool[x].key[i]);
    putchar(']');
    if (!pool[x].leaf)
        for (int i = 0; i <= pool[x].n; i++) dump(pool[x].c[i], first);
}

int main(void) {
    int q;
    char op[8];
    long long k;
    if (scanf("%d %d", &t, &q) != 2) return 1;
    root = node(1);
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "dump")) {
            int first = 1;
            dump(root, &first);
            putchar('\n');
            continue;
        }
        if (scanf("%lld", &k) != 1) return 1;
        if (!strcmp(op, "find")) puts(find(k) ? "yes" : "no");
        else if (!strcmp(op, "insert") && !find(k)) insert(k);
        else if (!strcmp(op, "delete") && find(k)) delete(k);
    }
    return 0;
}
