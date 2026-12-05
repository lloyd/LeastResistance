#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Every insert creates at most one node per letter, so the input's letter bound caps the pool. */
#define MAXN 500002

static int kids[MAXN][26], cnt[MAXN], used = 1, nodes = 1;
static char word[MAXN];

static int find(const char *p) {
    int n = 0;
    for (; *p && n >= 0; p++) n = kids[n][*p - 'a'] ? kids[n][*p - 'a'] : -1;
    return n;
}

static void drop(int n) {
    nodes--;
    for (int i = 0; i < 26; i++)
        if (kids[n][i]) drop(kids[n][i]);
}

static void remove_words(const char *p, int k) {
    int n = 0;
    for (; *p; p++) {
        cnt[n] -= k;
        int *c = &kids[n][*p - 'a'];
        if (cnt[*c] == k) {
            drop(*c);
            *c = 0;
            return;
        }
        n = *c;
    }
    cnt[n] -= k;
    word[n] = 0;
}

static void ser(int n) {
    for (int i = 0; i < 26; i++) {
        int c = kids[n][i];
        if (!c) continue;
        putchar('a' + i);
        if (word[c]) putchar('*');
        if (cnt[c] > word[c]) {
            putchar('(');
            ser(c);
            putchar(')');
        }
    }
}

static int words_left, printed;
static char buf[64];

static void list(int n, int len) {
    if (words_left == 0) return;
    if (word[n]) {
        buf[len] = 0;
        printf(printed++ ? " %s" : "%s", buf);
        words_left--;
    }
    for (int i = 0; i < 26 && words_left; i++)
        if (kids[n][i]) {
            buf[len] = (char)('a' + i);
            list(kids[n][i], len + 1);
        }
}

int main(void) {
    int q;
    char line[128], op[8], a[48], b[48];
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &q) != 1) return 1;
    while (q-- > 0 && fgets(line, sizeof line, stdin)) {
        a[0] = b[0] = 0;
        if (sscanf(line, "%7s %47s %47s", op, a, b) < 1) return 1;
        if (!strcmp(op, "insert")) {
            int f = find(a);
            if (f >= 0 && word[f]) {
                puts("exists");
                continue;
            }
            int n = 0;
            for (const char *p = a; *p; p++) {
                cnt[n]++;
                int *c = &kids[n][*p - 'a'];
                if (!*c) {
                    *c = used++;
                    nodes++;
                }
                n = *c;
            }
            cnt[n]++;
            word[n] = 1;
            puts("added");
        } else if (!strcmp(op, "delete")) {
            int f = find(a);
            if (f >= 0 && word[f]) {
                remove_words(a, 1);
                puts("deleted");
            } else {
                puts("missing");
            }
        } else if (!strcmp(op, "prune") || !strcmp(op, "count")) {
            int f = find(a), k = f >= 0 ? cnt[f] : 0;
            if (op[0] == 'p' && k) {
                if (a[0]) {
                    remove_words(a, k);
                } else {
                    memset(kids[0], 0, sizeof kids[0]);
                    cnt[0] = 0;
                    nodes = 1;
                }
            }
            printf("%d\n", k);
        } else if (!strcmp(op, "list")) {
            int f = find(b);
            if (f < 0 || cnt[f] == 0) {
                puts("none");
                continue;
            }
            words_left = atoi(a);
            printed = 0;
            memcpy(buf, b, sizeof b);
            list(f, (int)strlen(b));
            putchar('\n');
        } else if (!strcmp(op, "nodes")) {
            printf("%d\n", nodes);
        } else {
            fputs("trie:", stdout);
            if (cnt[0]) putchar(' ');
            ser(0);
            putchar('\n');
        }
    }
    return 0;
}
