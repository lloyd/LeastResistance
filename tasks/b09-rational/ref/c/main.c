#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int64_t n, d;
} Frac;

static int64_t gcd(int64_t a, int64_t b) {
    if (a < 0) a = -a;
    while (a) {
        int64_t t = b % a;
        b = a;
        a = t;
    }
    return b;
}

static int64_t floordiv(int64_t a, int64_t b) {
    int64_t q = a / b;
    return (a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q;
}

static Frac parse(const char *s) {
    char *end;
    int64_t n = strtoll(s, &end, 10), d = strtoll(end + 1, NULL, 10);
    if (d == 0) exit(1);
    int64_t g = gcd(n, d < 0 ? -d : d);
    n /= g;
    d /= g;
    return d < 0 ? (Frac){-n, -d} : (Frac){n, d};
}

static Frac add(Frac x, Frac y) {
    int64_t g = gcd(x.d, y.d);
    int64_t t = x.n * (y.d / g) + y.n * (x.d / g);
    int64_t h = gcd(t, g);
    return (Frac){t / h, x.d / g * (y.d / h)};
}

static Frac mul(Frac x, Frac y) {
    int64_t g1 = gcd(x.n, y.d), g2 = gcd(y.n, x.d);
    return (Frac){x.n / g1 * (y.n / g2), x.d / g2 * (y.d / g1)};
}

int main(void) {
    int q;
    char op[8], s1[48], s2[48];
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%7s %47s", op, s1) == 2) {
        Frac x = parse(s1);
        if (!strcmp(op, "floor")) {
            printf("%lld\n", (long long)floordiv(x.n, x.d));
            continue;
        }
        if (!strcmp(op, "cf")) {
            for (int k = 0; x.d; k++) {
                int64_t f = floordiv(x.n, x.d);
                printf("%s%lld", k == 0 ? "[" : k == 1 ? "; " : ", ", (long long)f);
                x = (Frac){x.d, x.n - f * x.d};
            }
            puts("]");
            continue;
        }
        if (scanf("%47s", s2) != 1) return 1;
        Frac y = parse(s2), r;
        if (!strcmp(op, "div")) {
            if (y.n == 0) {
                puts("division by zero");
                continue;
            }
            r = mul(x, y.n > 0 ? (Frac){y.d, y.n} : (Frac){-y.d, -y.n});
        } else if (!strcmp(op, "mul")) {
            r = mul(x, y);
        } else {
            r = add(x, (Frac){strcmp(op, "add") ? -y.n : y.n, y.d});
        }
        if (!strcmp(op, "cmp"))
            puts(r.n < 0 ? "<" : r.n > 0 ? ">" : "=");
        else
            printf("%lld/%lld\n", (long long)r.n, (long long)r.d);
    }
    return 0;
}
