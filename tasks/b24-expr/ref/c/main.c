#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Evaluates while parsing: post-order evaluation is the order in which the
 * recursive descent finishes each node. Only the first syntax error and the
 * first evaluation error are kept; parsing after a syntax error is harmless
 * because every loop iteration consumes a token. */
static const char *s;
static size_t len, pos, col, tlen;
static char syn[300], err[64];

static void advance(void) {
    while (pos < len && s[pos] == ' ') pos++;
    size_t j = pos < len ? pos + 1 : pos;
    if (pos < len && isdigit((unsigned char)s[pos]))
        while (j < len && isdigit((unsigned char)s[j])) j++;
    col = pos + 1;
    tlen = j - pos;
    pos = j;
}

static bool at(const char *ops) { return tlen == 1 && strchr(ops, s[col - 1]) != NULL; }

static void unexpected(void) {
    if (syn[0]) return;
    if (tlen)
        snprintf(syn, sizeof syn, "error at %zu: unexpected '%.*s'", col, (int)tlen, s + col - 1);
    else
        snprintf(syn, sizeof syn, "error at %zu: unexpected end of input", col);
}

static int64_t bad(size_t c, const char *msg) {
    if (!err[0]) snprintf(err, sizeof err, "error at %zu: %s", c, msg);
    return 0;
}

static int64_t expr(void);

static int64_t primary(void) {
    if (tlen && isdigit((unsigned char)s[col - 1])) {
        int64_t v = 0;
        for (size_t k = col - 1; k < pos; k++) {
            int d = s[k] - '0';
            if (v > (INT64_MAX - d) / 10) {
                if (!syn[0]) snprintf(syn, sizeof syn, "error at %zu: number too large", col);
                break;
            }
            v = v * 10 + d;
        }
        advance();
        return v;
    }
    if (!at("(")) {
        unexpected();
        return 0;
    }
    advance();
    int64_t v = expr();
    if (!at(")")) unexpected();
    advance();
    return v;
}

static int64_t unary(void) {
    int64_t r = 0;
    if (at("-")) {
        size_t c = col;
        advance();
        int64_t a = unary();
        return a == INT64_MIN ? bad(c, "overflow") : -a;
    }
    int64_t a = primary();
    if (!at("^")) return a;
    size_t c = col;
    advance();
    int64_t b = unary();
    if (b < 0) return bad(c, "negative exponent");
    if (b >= 64) {
        if (a < -1 || a > 1) return bad(c, "overflow");
        b = 62 + b % 2;
    }
    for (r = 1; b > 0; b--)
        if (__builtin_mul_overflow(r, a, &r)) return bad(c, "overflow");
    return r;
}

static int64_t term(void) {
    int64_t a = unary(), r = 0;
    while (at("*/%")) {
        char op = s[col - 1];
        size_t c = col;
        advance();
        int64_t b = unary();
        if (op == '*')
            a = __builtin_mul_overflow(a, b, &r) ? bad(c, "overflow") : r;
        else if (b == 0)
            a = bad(c, "division by zero");
        else if (op == '/')
            a = a == INT64_MIN && b == -1 ? bad(c, "overflow") : a / b;
        else
            a = b == -1 ? 0 : a % b;
    }
    return a;
}

static int64_t expr(void) {
    int64_t a = term(), r = 0;
    while (at("+-")) {
        char op = s[col - 1];
        size_t c = col;
        advance();
        int64_t b = term();
        bool over = op == '+' ? __builtin_add_overflow(a, b, &r) : __builtin_sub_overflow(a, b, &r);
        a = over ? bad(c, "overflow") : r;
    }
    return a;
}

int main(void) {
    static char line[512];
    int n = 0;
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &n) != 1) return 1;
    while (n-- > 0) {
        if (!fgets(line, sizeof line, stdin)) line[0] = '\0';
        line[strcspn(line, "\n")] = '\0';
        s = line;
        len = strlen(line);
        pos = 0;
        syn[0] = err[0] = '\0';
        advance();
        int64_t v = expr();
        if (tlen) unexpected();
        if (syn[0] || err[0])
            puts(syn[0] ? syn : err);
        else
            printf("%lld\n", (long long)v);
    }
    return 0;
}
