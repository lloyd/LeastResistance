#include <stdio.h>
#include <string.h>

#define MAXN 80001

typedef struct {
    long long lo, hi, max;
    int h, l, r;
} Node;

/* Index 0 is the empty subtree, so its height of 0 needs no special case. */
static Node t[MAXN];
static int used = 1;

static int cmp(int n, long long lo, long long hi) {
    if (lo != t[n].lo) return lo < t[n].lo ? -1 : 1;
    return hi < t[n].hi ? -1 : hi > t[n].hi;
}

static long long maxll(long long a, long long b) { return a > b ? a : b; }

static void fix(int n) {
    int l = t[n].l, r = t[n].r;
    t[n].h = 1 + (t[l].h > t[r].h ? t[l].h : t[r].h);
    t[n].max = t[n].hi;
    if (l) t[n].max = maxll(t[n].max, t[l].max);
    if (r) t[n].max = maxll(t[n].max, t[r].max);
}

static int rot_right(int n) {
    int x = t[n].l;
    t[n].l = t[x].r;
    t[x].r = n;
    fix(n);
    fix(x);
    return x;
}

static int rot_left(int n) {
    int x = t[n].r;
    t[n].r = t[x].l;
    t[x].l = n;
    fix(n);
    fix(x);
    return x;
}

static int balance(int n) {
    fix(n);
    int l = t[n].l, r = t[n].r, b = t[l].h - t[r].h;
    if (b > 1) {
        if (t[t[l].l].h < t[t[l].r].h) t[n].l = rot_left(l);
        return rot_right(n);
    }
    if (b < -1) {
        if (t[t[r].r].h < t[t[r].l].h) t[n].r = rot_right(r);
        return rot_left(n);
    }
    return n;
}

static int insert(int n, long long lo, long long hi) {
    if (!n) {
        t[used] = (Node){lo, hi, hi, 1, 0, 0};
        return used++;
    }
    if (cmp(n, lo, hi) < 0)
        t[n].l = insert(t[n].l, lo, hi);
    else
        t[n].r = insert(t[n].r, lo, hi);
    return balance(n);
}

static int remove_key(int n, long long lo, long long hi) {
    int c = cmp(n, lo, hi);
    if (c < 0) {
        t[n].l = remove_key(t[n].l, lo, hi);
    } else if (c > 0) {
        t[n].r = remove_key(t[n].r, lo, hi);
    } else if (!t[n].l) {
        return t[n].r;
    } else if (!t[n].r) {
        return t[n].l;
    } else {
        int s = t[n].r;
        while (t[s].l) s = t[s].l;
        t[n].lo = t[s].lo;
        t[n].hi = t[s].hi;
        t[n].r = remove_key(t[n].r, t[s].lo, t[s].hi);
    }
    return balance(n);
}

static int contains(int n, long long lo, long long hi) {
    while (n && cmp(n, lo, hi)) n = cmp(n, lo, hi) < 0 ? t[n].l : t[n].r;
    return n != 0;
}

static int found;

static void query(int n, long long a, long long b) {
    if (!n || t[n].max < a) return;
    query(t[n].l, a, b);
    if (t[n].lo > b) return;
    if (t[n].hi >= a) printf(found++ ? " %lld,%lld" : "%lld,%lld", t[n].lo, t[n].hi);
    query(t[n].r, a, b);
}

static void pre(int n) {
    if (!n) return;
    printf(" %lld,%lld,%lld", t[n].lo, t[n].hi, t[n].max);
    pre(t[n].l);
    pre(t[n].r);
}

int main(void) {
    int q, root = 0, size = 0;
    char op[8];
    long long x, y;
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "insert") || !strcmp(op, "delete")) {
            if (scanf("%lld %lld", &x, &y) != 2) return 1;
            int has = contains(root, x, y);
            if (op[0] == 'i') {
                if (!has) root = insert(root, x, y), size++;
                puts(has ? "exists" : "added");
            } else {
                if (has) root = remove_key(root, x, y), size--;
                puts(has ? "deleted" : "missing");
            }
        } else if (!strcmp(op, "stab") || !strcmp(op, "overlap")) {
            if (scanf("%lld", &x) != 1) return 1;
            y = x;
            if (op[0] == 'o' && scanf("%lld", &y) != 1) return 1;
            found = 0;
            query(root, x, y);
            puts(found ? "" : "none");
        } else if (!strcmp(op, "size")) {
            printf("%d\n", size);
        } else {
            fputs("tree:", stdout);
            pre(root);
            putchar('\n');
        }
    }
    return 0;
}
