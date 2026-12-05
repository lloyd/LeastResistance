#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define M 1000003

struct frame {
    char op;
    int64_t acc, count;
};

static int64_t fold(char op, int64_t acc, int64_t v) {
    switch (op) {
    case '+': return (acc + v) % M;
    case '*': return acc * v % M;
    case '-': return ((acc - v) % M + M) % M;
    case 'a': return acc > v ? acc : v;
    default: return acc < v ? acc : v;
    }
}

static char *read_all(size_t *len) {
    size_t cap = 1 << 20, n = 0;
    char *buf = malloc(cap);
    if (!buf) exit(1);
    for (;;) {
        n += fread(buf + n, 1, cap - n, stdin);
        if (n < cap) break;
        cap *= 2;
        char *grown = realloc(buf, cap);
        if (!grown) exit(1);
        buf = grown;
    }
    *len = n;
    return buf;
}

int main(void) {
    size_t len;
    char *s = read_all(&len);
    size_t pos = 0;
    long t = strtol(s, NULL, 10);
    while (s[pos] != '\n') pos++;
    pos++;
    /* Nesting reaches hundreds of thousands of levels, more than the stack
       holds as recursion, so open expressions live on a heap array. */
    size_t cap = 1024, sp = 0;
    struct frame *stack = malloc(cap * sizeof *stack);
    if (!stack) return 1;
    for (long k = 0; k < t; k++) {
        size_t e = pos;
        while (e < len && s[e] != '\n') e++;
        int64_t result = 0;
        size_t i = pos;
        sp = 0;
        while (i < e) {
            char c = s[i];
            if (c == ' ') {
                i++;
                continue;
            }
            if (c == '(') {
                char op = s[i + 1];
                if (op == 'm') {
                    op = s[i + 2];
                    i += 4;
                } else {
                    i += 2;
                }
                if (sp == cap) {
                    cap *= 2;
                    struct frame *grown = realloc(stack, cap * sizeof *stack);
                    if (!grown) return 1;
                    stack = grown;
                }
                stack[sp++] = (struct frame){op, 0, 0};
                continue;
            }
            int64_t v = 0;
            while (i < e && s[i] >= '0' && s[i] <= '9') v = v * 10 + (s[i++] - '0');
            for (;;) {
                if (sp == 0) {
                    result = v;
                    break;
                }
                struct frame *top = &stack[sp - 1];
                top->acc = top->count == 0 ? v : fold(top->op, top->acc, v);
                top->count++;
                if (i >= e || s[i] != ')') break;
                i++;
                v = top->op == '-' && top->count == 1 ? (M - top->acc) % M : top->acc;
                sp--;
            }
        }
        printf("%lld\n", (long long)result);
        pos = e + 1;
    }
    free(stack);
    free(s);
    return 0;
}
