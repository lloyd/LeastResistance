#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS (1 << 20)

typedef struct {
    const char *w;
    int len, count;
} Entry;

static char buf[1 << 21];
static Entry tab[SLOTS];

static int cmp(const void *pa, const void *pb) {
    const Entry *a = pa, *b = pb;
    if (a->count != b->count) return b->count - a->count;
    int c = memcmp(a->w, b->w, (size_t)(a->len < b->len ? a->len : b->len));
    return c ? c : a->len - b->len;
}

int main(void) {
    size_t len = fread(buf, 1, sizeof buf - 1, stdin);
    buf[len] = 0;
    char *p = buf;
    long k = strtol(p, &p, 10);
    while (*p) {
        if (!isalpha((unsigned char)*p)) {
            p++;
            continue;
        }
        char *w = p;
        unsigned h = 2166136261u;
        for (; isalpha((unsigned char)*p); p++) {
            *p = (char)tolower((unsigned char)*p);
            h = (h ^ (unsigned char)*p) * 16777619u;
        }
        int n = (int)(p - w);
        size_t i = h & (SLOTS - 1);
        while (tab[i].w && !(tab[i].len == n && !memcmp(tab[i].w, w, (size_t)n))) i = (i + 1) & (SLOTS - 1);
        if (!tab[i].w) tab[i] = (Entry){w, n, 0};
        tab[i].count++;
    }
    size_t m = 0;
    for (size_t i = 0; i < SLOTS; i++)
        if (tab[i].w) tab[m++] = tab[i];
    qsort(tab, m, sizeof *tab, cmp);
    for (size_t i = 0; i < m && (long)i < k; i++) printf("%.*s %d\n", tab[i].len, tab[i].w, tab[i].count);
    return 0;
}
