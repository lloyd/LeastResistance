#include <stdio.h>
#include <stdlib.h>

static char s[400001];

int main(void) {
    int q;
    char op;
    if (scanf("%d", &q) != 1) return 1;
    while (q-- > 0 && scanf(" %c %400000s", &op, s) == 2) {
        for (int i = 0, j; s[i]; i = j) {
            j = i;
            if (op == 'E') {
                while (s[j] == s[i]) j++;
                printf("%d%c", j - i, s[i]);
            } else {
                char *end;
                long n = strtol(s + i, &end, 10);
                j = (int)(end - s);
                while (n-- > 0) putchar(s[j]);
                j++;
            }
        }
        putchar('\n');
    }
    return 0;
}
