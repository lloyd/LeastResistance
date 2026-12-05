#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIGN 0x8000000000000000ULL

/* Signed arithmetic in C is undefined on overflow, so words stay uint64_t and
   only comparisons and divisions that cannot overflow use int64_t. */
static int64_t sv(uint64_t x) { return (x & SIGN) ? -(int64_t)(~x) - 1 : (int64_t)x; }

static uint64_t tdiv(uint64_t a, uint64_t b) {
    if (b == UINT64_MAX) return 0 - a;
    return (uint64_t)(sv(a) / sv(b));
}

static uint64_t tmod(uint64_t a, uint64_t b) {
    if (b == UINT64_MAX) return 0;
    return (uint64_t)(sv(a) % sv(b));
}

static uint64_t fdiv(uint64_t a, uint64_t b) {
    uint64_t q = tdiv(a, b);
    if (tmod(a, b) != 0 && ((a ^ b) & SIGN)) q -= 1;
    return q;
}

static uint64_t mulhu(uint64_t a, uint64_t b) { return (uint64_t)(((unsigned __int128)a * b) >> 64); }

static uint64_t sar(uint64_t a, unsigned n) {
    uint64_t r = a >> n;
    return (a & SIGN) && n ? r | ~(UINT64_MAX >> n) : r;
}

static int is_div(const char *op) {
    return !strcmp(op, "div") || !strcmp(op, "mod") || !strcmp(op, "fdiv") || !strcmp(op, "fmod") ||
           !strcmp(op, "udiv") || !strcmp(op, "umod");
}

/* Returns 0 for an unknown name, so the caller can treat the token as a literal. */
static int binary(const char *op, uint64_t a, uint64_t b, uint64_t *r) {
    unsigned n = (unsigned)(b & 63);
    int64_t t;
    if (!strcmp(op, "add")) *r = a + b;
    else if (!strcmp(op, "sub")) *r = a - b;
    else if (!strcmp(op, "mul")) *r = a * b;
    else if (!strcmp(op, "div")) *r = tdiv(a, b);
    else if (!strcmp(op, "mod")) *r = tmod(a, b);
    else if (!strcmp(op, "fdiv")) *r = fdiv(a, b);
    else if (!strcmp(op, "fmod")) *r = a - b * fdiv(a, b);
    else if (!strcmp(op, "udiv")) *r = a / b;
    else if (!strcmp(op, "umod")) *r = a % b;
    else if (!strcmp(op, "and")) *r = a & b;
    else if (!strcmp(op, "or")) *r = a | b;
    else if (!strcmp(op, "xor")) *r = a ^ b;
    else if (!strcmp(op, "shl")) *r = a << n;
    else if (!strcmp(op, "shr")) *r = a >> n;
    else if (!strcmp(op, "sar")) *r = sar(a, n);
    else if (!strcmp(op, "rotl")) *r = n ? (a << n) | (a >> (64 - n)) : a;
    else if (!strcmp(op, "lt")) *r = sv(a) < sv(b);
    else if (!strcmp(op, "ult")) *r = a < b;
    else if (!strcmp(op, "mulhu")) *r = mulhu(a, b);
    else if (!strcmp(op, "mulhs")) *r = mulhu(a, b) - ((a & SIGN) ? b : 0) - ((b & SIGN) ? a : 0);
    else if (!strcmp(op, "addv")) *r = __builtin_add_overflow(sv(a), sv(b), &t);
    else if (!strcmp(op, "subv")) *r = __builtin_sub_overflow(sv(a), sv(b), &t);
    else if (!strcmp(op, "mulv")) *r = __builtin_mul_overflow(sv(a), sv(b), &t);
    else return 0;
    return 1;
}

static uint64_t st[512];

static void run(char *line) {
    int n = 0;
    for (char *tok = strtok(line, " "); tok; tok = strtok(NULL, " ")) {
        uint64_t r;
        if (!strcmp(tok, "neg")) st[n - 1] = 0 - st[n - 1];
        else if (!strcmp(tok, "not")) st[n - 1] = ~st[n - 1];
        else if (!strcmp(tok, "dup")) { st[n] = st[n - 1]; n++; }
        else if (!strcmp(tok, "drop")) n--;
        else if (!strcmp(tok, "swap")) { r = st[n - 1]; st[n - 1] = st[n - 2]; st[n - 2] = r; }
        else if (!strcmp(tok, "over")) { st[n] = st[n - 2]; n++; }
        else if (is_div(tok) && st[n - 1] == 0) {
            puts("error");
            return;
        } else if (n >= 2 && binary(tok, st[n - 2], st[n - 1], &r)) {
            st[n - 2] = r;
            n--;
        } else if (!strncmp(tok, "0x", 2)) st[n++] = strtoull(tok + 2, NULL, 16);
        else st[n++] = strtoull(tok, NULL, 10); /* strtoull wraps a leading minus mod 2^64, as the spec does */
    }
    printf("%" PRId64 " %" PRIu64 " %016" PRIx64 "\n", sv(st[n - 1]), st[n - 1], st[n - 1]);
}

int main(void) {
    static char line[16384];
    int count;
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &count) != 1) return 1;
    for (int i = 0; i < count && fgets(line, sizeof line, stdin); i++) {
        line[strcspn(line, "\n")] = 0;
        run(line);
    }
    return 0;
}
