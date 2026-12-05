#include <stdio.h>
#include <string.h>

static long long a[200000];

int main(void) {
    int q, n = 0;
    char op[8];
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "push")) {
            if (scanf("%lld", &a[n]) != 1) return 1;
            for (int i = n++; i > 0 && a[(i - 1) / 2] > a[i]; i = (i - 1) / 2) {
                long long t = a[i];
                a[i] = a[(i - 1) / 2];
                a[(i - 1) / 2] = t;
            }
        } else if ((!strcmp(op, "pop") || !strcmp(op, "peek")) && n == 0) {
            puts("empty");
        } else if (!strcmp(op, "peek")) {
            printf("%lld\n", a[0]);
        } else if (!strcmp(op, "pop")) {
            printf("%lld\n", a[0]);
            a[0] = a[--n];
            for (int i = 0, c; (c = 2 * i + 1) < n; i = c) {
                if (c + 1 < n && a[c + 1] < a[c]) c++;
                if (a[c] >= a[i]) break;
                long long t = a[i];
                a[i] = a[c];
                a[c] = t;
            }
        } else if (!strcmp(op, "size")) {
            printf("%d\n", n);
        } else {
            printf("heap:");
            for (int i = 0; i < n; i++) printf(" %lld", a[i]);
            putchar('\n');
        }
    }
    return 0;
}
