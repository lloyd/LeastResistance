#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct buf {
    char *p;
    size_t n, cap;
};

static void reserve(struct buf *b, size_t need) {
    if (need <= b->cap) return;
    size_t cap = b->cap ? b->cap : 1 << 16;
    while (cap < need) cap *= 2;
    char *p = realloc(b->p, cap);
    if (!p) exit(1);
    b->p = p;
    b->cap = cap;
}

static char *read_all(size_t *len) {
    size_t cap = 1 << 20, n = 0;
    char *buf = malloc(cap + 1);
    if (!buf) exit(1);
    for (;;) {
        n += fread(buf + n, 1, cap - n, stdin);
        if (n < cap) break;
        cap *= 2;
        char *grown = realloc(buf, cap + 1);
        if (!grown) exit(1);
        buf = grown;
    }
    buf[n] = '\0';
    *len = n;
    return buf;
}

int main(void) {
    size_t len;
    char *s = read_all(&len);
    char *p = s;
    long q = strtol(p, &p, 10);
    p++;
    /* Splicing one string copies the whole text on every edit; two stacks that
       meet at the cursor make every edit cost only the characters it touches.
       The text after the cursor is kept reversed, its first character last. */
    struct buf left = {0}, right = {0}, out = {0};
    reserve(&left, 1);
    reserve(&right, 1);
    reserve(&out, 1);
    for (long n = 0; n < q; n++) {
        char cmd = p[0];
        p += 2;
        if (cmd == 'i') {
            char *e = strchr(p, '\n');
            size_t m = (size_t)(e - p);
            reserve(&left, left.n + m);
            memcpy(left.p + left.n, p, m);
            left.n += m;
            p = e + 1;
            continue;
        }
        size_t k = strtoul(p, &p, 10);
        p++;
        if (cmd == 'l') {
            if (k > left.n) k = left.n;
            reserve(&right, right.n + k);
            for (size_t j = 0; j < k; j++) right.p[right.n++] = left.p[--left.n];
        } else if (cmd == 'r') {
            if (k > right.n) k = right.n;
            reserve(&left, left.n + k);
            for (size_t j = 0; j < k; j++) left.p[left.n++] = right.p[--right.n];
        } else if (cmd == 'b') {
            left.n -= k < left.n ? k : left.n;
        } else if (cmd == 'd') {
            right.n -= k < right.n ? k : right.n;
        } else {
            if (k > right.n) k = right.n;
            reserve(&out, out.n + k + 1);
            for (size_t j = 0; j < k; j++) out.p[out.n++] = right.p[right.n - 1 - j];
            out.p[out.n++] = '\n';
        }
    }
    reserve(&out, out.n + left.n + right.n + 1);
    if (left.n) memcpy(out.p + out.n, left.p, left.n);
    out.n += left.n;
    for (size_t j = right.n; j > 0; j--) out.p[out.n++] = right.p[j - 1];
    out.p[out.n++] = '\n';
    fwrite(out.p, 1, out.n, stdout);
    free(left.p);
    free(right.p);
    free(out.p);
    free(s);
    return 0;
}
