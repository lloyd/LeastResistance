#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Texts may hold NUL bytes, so every string here is a pointer and a length. */
typedef const unsigned char *bytes;

static int is_cont(unsigned char c) { return (c & 0xC0) == 0x80; }

static size_t count_cps(bytes t, size_t n) {
    size_t k = 0;
    for (size_t i = 0; i < n; i++) k += !is_cont(t[i]);
    return k;
}

/* Byte offset of code point i, or n when the text has at most i code points. */
static size_t offset_of(bytes t, size_t n, size_t i) {
    size_t p = 0;
    while (p < n && i > 0) {
        p++;
        while (p < n && is_cont(t[p])) p++;
        i--;
    }
    return p;
}

static unsigned long decode(bytes t) {
    if (t[0] < 0x80) return t[0];
    int len = t[0] >= 0xF0 ? 4 : t[0] >= 0xE0 ? 3 : 2;
    unsigned long cp = t[0] & (0x3F >> (len - 1));
    for (int k = 1; k < len; k++) cp = (cp << 6) | (t[k] & 0x3F);
    return cp;
}

static void emit(bytes t, size_t n) { fwrite(t, 1, n, stdout); }

static void run(bytes cmd, size_t n) {
    bytes tab = memchr(cmd, '\t', n);
    bytes t = tab + 1;
    size_t tn = n - (size_t)(t - cmd);
    char head[64] = {0}, op[16] = {0};
    size_t hn = (size_t)(tab - cmd) < sizeof head - 1 ? (size_t)(tab - cmd) : sizeof head - 1;
    memcpy(head, cmd, hn);
    size_t a = 0, b = 0;
    if (sscanf(head, "%15s %zu %zu", op, &a, &b) < 1) return;
    if (!strcmp(op, "len")) {
        size_t wide = 0;
        for (size_t i = 0; i < tn; i++) wide += t[i] >= 0xF0;
        printf("%zu %zu %zu", tn, count_cps(t, tn), count_cps(t, tn) + wide);
    } else if (!strcmp(op, "rev")) {
        size_t end = tn;
        while (end > 0) {
            size_t start = end - 1;
            while (start > 0 && is_cont(t[start])) start--;
            emit(t + start, end - start);
            end = start;
        }
    } else if (!strcmp(op, "upper") || !strcmp(op, "lower")) {
        int up = op[0] == 'u';
        for (size_t i = 0; i < tn; i++) {
            unsigned char c = t[i];
            if (up && c >= 'a' && c <= 'z') c -= 32;
            else if (!up && c >= 'A' && c <= 'Z') c += 32;
            putchar(c);
        }
    } else if (!strcmp(op, "sub")) {
        size_t from = offset_of(t, tn, a);
        emit(t + from, offset_of(t + from, tn - from, b));
    } else if (!strcmp(op, "trunc")) {
        size_t end = a < tn ? a : tn;
        while (end < tn && end > 0 && is_cont(t[end])) end--;
        emit(t, end);
    } else if (!strcmp(op, "at")) {
        size_t p = offset_of(t, tn, a);
        if (p < tn) printf("U+%04lX", decode(t + p));
        else fputs("none", stdout);
    } else if (!strcmp(op, "pad")) {
        for (size_t k = count_cps(t, tn); k < a; k++) putchar('.');
        emit(t, tn);
    } else {
        bytes sep = memchr(t, '\t', tn);
        size_t nn = (size_t)(sep - t), hn2 = tn - nn - 1;
        bytes hay = sep + 1;
        long at = -1;
        for (size_t i = 0; nn <= hn2 && i <= hn2 - nn; i++)
            if (!memcmp(hay + i, t, nn)) {
                at = (long)count_cps(hay, i);
                break;
            }
        printf("%ld", at);
    }
    putchar('\n');
}

int main(void) {
    size_t cap = 1 << 20, len = 0, got;
    unsigned char *buf = malloc(cap);
    if (!buf) return 1;
    while ((got = fread(buf + len, 1, cap - len, stdin)) > 0) {
        len += got;
        if (len == cap) {
            unsigned char *bigger = realloc(buf, cap *= 2);
            if (!bigger) return 1;
            buf = bigger;
        }
    }
    bytes p = buf, end = buf + len;
    bytes nl = memchr(p, '\n', len);
    if (!nl) return 1;
    long count = strtol((const char *)p, NULL, 10);
    p = nl + 1;
    for (long i = 0; i < count && p < end; i++) {
        nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) nl = end;
        run(p, (size_t)(nl - p));
        p = nl + 1;
    }
    free(buf);
    return 0;
}
