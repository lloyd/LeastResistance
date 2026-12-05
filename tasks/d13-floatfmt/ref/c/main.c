#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A positive decimal d[0].d[1]...d[n-1] x 10^e, digits as characters. */
typedef struct {
    char d[24];
    int n, e;
} decimal;

static int roundtrips(const decimal *c, double a) {
    char buf[64];
    snprintf(buf, sizeof buf, "%.*se%d", c->n, c->d, c->e - c->n + 1);
    return strtod(buf, NULL) == a;
}

static void bump(decimal *c, int up) {
    int i = c->n - 1;
    if (up) {
        while (i >= 0 && c->d[i] == '9') c->d[i--] = '0';
        if (i >= 0) c->d[i]++;
        else {
            c->d[0] = '1';
            c->e++;
        }
    } else {
        while (i >= 0 && c->d[i] == '0') c->d[i--] = '9';
        c->d[i]--;
        if (c->d[0] == '0') {
            /* 1000 minus one unit becomes 999 one decade lower, still n digits. */
            memset(c->d, '9', (size_t)c->n);
            c->e--;
        }
    }
}

/* C has no shortest round-trip printing. printf's %.*e gives the nearest n-digit
   decimal (ties to even); when it misses, at a power of two the round-trip interval
   is lopsided and the neighbour on the other side may still hit. */
static decimal shortest(double a) {
    decimal c = {0};
    for (c.n = 1; c.n < 17; c.n++) {
        char buf[64];
        snprintf(buf, sizeof buf, "%.*e", c.n - 1, a);
        char *ep = strchr(buf, 'e');
        c.e = atoi(ep + 1);
        c.d[0] = buf[0];
        if (c.n > 1) memcpy(c.d + 1, buf + 2, (size_t)(c.n - 1));
        c.d[c.n] = 0;
        if (roundtrips(&c, a)) return c;
        for (int up = 0; up < 2; up++) {
            decimal t = c;
            bump(&t, up);
            if (roundtrips(&t, a)) return t;
        }
    }
    char buf[64];
    snprintf(buf, sizeof buf, "%.16e", a);
    c.d[0] = buf[0];
    memcpy(c.d + 1, buf + 2, 16);
    c.d[17] = 0;
    c.e = atoi(strchr(buf, 'e') + 1);
    return c;
}

static void zeros(int k) {
    while (k-- > 0) putchar('0');
}

static void put_short(double x) {
    if (isinf(x)) {
        puts(x < 0 ? "-inf" : "inf");
        return;
    }
    if (signbit(x)) putchar('-');
    if (x == 0) {
        puts("0");
        return;
    }
    decimal c = shortest(fabs(x));
    while (c.n > 1 && c.d[c.n - 1] == '0') c.d[--c.n] = 0;
    int p = c.e, n = c.n;
    if (p < -5 || p > 14) {
        printf("%c%s%se%c%d\n", c.d[0], n > 1 ? "." : "", c.d + 1, p < 0 ? '-' : '+', abs(p));
    } else if (p >= n - 1) {
        fputs(c.d, stdout);
        zeros(p - n + 1);
        putchar('\n');
    } else if (p >= 0) {
        printf("%.*s.%s\n", p + 1, c.d, c.d + p + 1);
    } else {
        fputs("0.", stdout);
        zeros(-p - 1);
        puts(c.d);
    }
}

int main(void) {
    static char line[2048];
    int n;
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "%d", &n) != 1) return 1;
    while (n-- > 0 && fgets(line, sizeof line, stdin)) {
        char op[8], a[1024], b[1024];
        int args = sscanf(line, "%7s %1023s %1023s", op, a, b);
        if (args < 2) return 1;
        double x = strtod(a, NULL);
        if (!strcmp(op, "short")) put_short(x);
        else if (!strcmp(op, "fix") || !strcmp(op, "sci")) {
            if (isinf(x)) puts(x < 0 ? "-inf" : "inf");
            else printf(op[0] == 'f' ? "%.*f\n" : "%.*e\n", atoi(b), x);
        } else if (!strcmp(op, "bits")) {
            uint64_t u;
            memcpy(&u, &x, sizeof u);
            printf("%016llx\n", (unsigned long long)u);
        } else if (!strcmp(op, "next")) put_short(nextafter(x, INFINITY));
        else if (!strcmp(op, "add")) put_short(x + strtod(b, NULL));
        else put_short(x * strtod(b, NULL));
    }
    return 0;
}
