#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXK 4

typedef struct {
    int col, desc;
    char typ;
} key;

typedef union {
    const char *s;
    long long i;
    double f;
} val;

typedef struct {
    const char *line;
    int idx;
    val v[MAXK];
} rec;

static key keys[MAXK];
static int nkeys;

static int cmp3(int lt, int gt) { return lt ? -1 : gt; }

static int cmp_rec(const void *pa, const void *pb) {
    const rec *a = pa, *b = pb;
    for (int j = 0; j < nkeys; j++) {
        int c;
        switch (keys[j].typ) {
        case 's':
        case 'i':
            c = strcmp(a->v[j].s, b->v[j].s); /* strcmp compares as unsigned char: UTF-8 byte order */
            break;
        case 'f':
            c = cmp3(a->v[j].f < b->v[j].f, a->v[j].f > b->v[j].f);
            break;
        default:
            /* a - b could overflow for values near ±2^63. */
            c = cmp3(a->v[j].i < b->v[j].i, a->v[j].i > b->v[j].i);
        }
        if (c) return keys[j].desc ? -c : c;
    }
    /* qsort is not stable: the input position breaks every tie. */
    return (a->idx > b->idx) - (a->idx < b->idx);
}

static void *xmalloc(size_t n) {
    void *p = malloc(n);
    if (!p) exit(1);
    return p;
}

/* Folded copies of fields go to one arena, sized for every key folding every byte. */
static char *arena;

static val convert(char typ, char *f) {
    val v;
    if (typ == 's') v.s = f;
    else if (typ == 'i') {
        v.s = arena;
        for (;; f++) {
            *arena++ = (*f >= 'A' && *f <= 'Z') ? (char)(*f + 32) : *f;
            if (!*f) break;
        }
    } else if (typ == 'n') v.i = strtoll(f, NULL, 10);
    else if (typ == 'f') v.f = strtod(f, NULL);
    else {
        long long n = 0;
        for (const unsigned char *p = (const unsigned char *)f; *p; p++) n += (*p & 0xC0) != 0x80;
        v.i = n;
    }
    return v;
}

static size_t len;

static char *read_all(void) {
    size_t cap = 1 << 20, got;
    char *buf = xmalloc(cap + 1);
    while ((got = fread(buf + len, 1, cap - len, stdin)) > 0) {
        len += got;
        if (len == cap) {
            char *bigger = realloc(buf, (cap *= 2) + 1);
            if (!bigger) exit(1);
            buf = bigger;
        }
    }
    buf[len] = 0;
    return buf;
}

static char *next_line(char **p) {
    char *line = *p, *nl = strchr(line, '\n');
    if (nl) {
        *nl = 0;
        *p = nl + 1;
    } else *p = line + strlen(line);
    return line;
}

int main(void) {
    char *buf = read_all(), *p = buf;
    /* Fields are cut from a copy of the input so each line stays printable whole. */
    char *copy = xmalloc(len + 1);
    arena = xmalloc((len + 1) * MAXK);
    memcpy(copy, buf, len + 1);
    char *arena_start = arena;
    int n = atoi(next_line(&p));
    for (char *k = strtok(next_line(&p), ","); k && nkeys < MAXK; k = strtok(NULL, ",")) {
        char *end;
        keys[nkeys].col = (int)strtol(k, &end, 10) - 1;
        keys[nkeys].typ = *end;
        keys[nkeys].desc = end[1] == '-';
        nkeys++;
    }
    rec *recs = xmalloc((size_t)n * sizeof *recs);
    for (int i = 0; i < n; i++) {
        char *line = next_line(&p), *fields[8];
        char *q = copy + (line - buf);
        recs[i].line = line;
        recs[i].idx = i;
        int m = 0;
        fields[m++] = q;
        for (; *q && *q != '\n' && m < 8; q++)
            if (*q == '|') {
                *q = 0;
                fields[m++] = q + 1;
            }
        *q = 0;
        for (int j = 0; j < nkeys; j++) recs[i].v[j] = convert(keys[j].typ, fields[keys[j].col]);
    }
    qsort(recs, (size_t)n, sizeof *recs, cmp_rec);
    for (int i = 0; i < n; i++) puts(recs[i].line);
    free(recs);
    free(arena_start);
    free(copy);
    free(buf);
    return 0;
}
