#include <stdio.h>
#include <string.h>

#define ALL ((1u << 26) - 1)
#define MAXN 1024

typedef struct { int s, e; } Frag;

static char pat[128], str[512];
static int pos, nn, out[MAXN], eps[MAXN][2], neps[MAXN], seen[MAXN], stamp;
static unsigned mask[MAXN];

static int node(unsigned m, int o) {
    mask[nn] = m;
    out[nn] = o;
    neps[nn] = 0;
    return nn++;
}

static void link(int a, int b) { eps[a][neps[a]++] = b; }

static Frag alt(void);

static Frag atom(void) {
    char c = pat[pos++];
    unsigned m = 0;
    if (c == '(') {
        Frag f = alt();
        pos++;
        return f;
    }
    if (c == '.') {
        m = ALL;
    } else if (c == '[') {
        int neg = pat[pos] == '^';
        pos += neg;
        while (pat[pos] != ']') {
            char lo = pat[pos], hi = lo;
            if (pat[pos + 1] == '-') {
                hi = pat[pos + 2];
                pos += 2;
            }
            pos++;
            for (char k = lo; k <= hi; k++) m |= 1u << (k - 'a');
        }
        pos++;
        if (neg) m = ALL & ~m;
    } else {
        m = 1u << (c - 'a');
    }
    int e = node(0, -1);
    return (Frag){node(m, e), e};
}

static Frag piece(void) {
    Frag f = atom();
    char q = pat[pos];
    if (q == '*') {
        int s = node(0, -1), e = node(0, -1);
        link(s, f.s);
        link(s, e);
        link(f.e, f.s);
        link(f.e, e);
        f = (Frag){s, e};
    } else if (q == '+') {
        int e = node(0, -1);
        link(f.e, f.s);
        link(f.e, e);
        f.e = e;
    } else if (q == '?') {
        int s = node(0, -1);
        link(s, f.s);
        link(s, f.e);
        f.s = s;
    } else {
        return f;
    }
    pos++;
    return f;
}

static Frag seq(void) {
    Frag f = {node(0, -1), 0};
    f.e = f.s;
    while (pat[pos] && pat[pos] != '|' && pat[pos] != ')') {
        Frag g = piece();
        link(f.e, g.s);
        f.e = g.e;
    }
    return f;
}

static Frag alt(void) {
    Frag f = seq();
    while (pat[pos] == '|') {
        pos++;
        Frag g = seq();
        int s = node(0, -1), e = node(0, -1);
        link(s, f.s);
        link(s, g.s);
        link(f.e, e);
        link(g.e, e);
        f = (Frag){s, e};
    }
    return f;
}

/* Replaces the n states in set with their epsilon closure; returns its size. */
static int closure(int *set, int n) {
    int stack[MAXN], top = 0, len = 0;
    stamp++;
    for (int i = 0; i < n; i++) {
        if (seen[set[i]] != stamp) {
            seen[set[i]] = stamp;
            stack[top++] = set[i];
        }
    }
    while (top > 0) {
        int u = stack[--top];
        set[len++] = u;
        for (int k = 0; k < neps[u]; k++) {
            if (seen[eps[u][k]] != stamp) {
                seen[eps[u][k]] = stamp;
                stack[top++] = eps[u][k];
            }
        }
    }
    return len;
}

static void read_line(char *buf, int size) {
    if (!fgets(buf, size, stdin)) buf[0] = '\0';
    buf[strcspn(buf, "\n")] = '\0';
}

int main(void) {
    int q = 0, cur[MAXN], next[MAXN];
    if (scanf("%d ", &q) != 1) return 1;
    while (q-- > 0) {
        read_line(pat, sizeof pat);
        read_line(str, sizeof str);
        pos = nn = 0;
        Frag f = alt();
        int len = (int)strlen(str), found = 0;
        for (int i = 0; i <= len && !found; i++) {
            cur[0] = f.s;
            int n = closure(cur, 1), best = seen[f.e] == stamp ? i : -1;
            for (int j = i; j < len && n > 0; j++) {
                unsigned bit = 1u << (str[j] - 'a');
                int m = 0;
                for (int k = 0; k < n; k++) {
                    if (mask[cur[k]] & bit) next[m++] = out[cur[k]];
                }
                n = closure(next, m);
                memcpy(cur, next, sizeof(int) * (size_t)n);
                if (seen[f.e] == stamp) best = j + 1;
            }
            if (best >= 0) {
                printf("%d %d\n", i, best);
                found = 1;
            }
        }
        if (!found) puts("none");
    }
    return 0;
}
