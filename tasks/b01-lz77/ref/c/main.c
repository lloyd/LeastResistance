#include <stdio.h>
#include <string.h>

static char s[1000001];

int main(void) {
    char mode[16];
    if (scanf("%15s", mode) != 1) return 1;
    if (!strcmp(mode, "compress")) {
        int w, mx;
        if (scanf("%d %d %50000s", &w, &mx, s) != 3) return 1;
        int n = (int)strlen(s), k = 0;
        static int off[50000], len[50000];
        for (int i = 0; i < n; i += len[k++] + 1) {
            int cap = n - 1 - i < mx ? n - 1 - i : mx;
            off[k] = len[k] = 0;
            for (int j = i - 1; j >= 0 && j >= i - w && len[k] < cap; j--) {
                int l = 0;
                while (l < cap && s[j + l] == s[i + l]) l++;
                if (l > len[k]) len[k] = l, off[k] = i - j;
            }
        }
        printf("%d\n", k);
        for (int t = 0, i = 0; t < k; i += len[t++] + 1) printf("%d %d %c\n", off[t], len[t], s[i + len[t]]);
    } else {
        int k, n = 0;
        if (scanf("%d", &k) != 1) return 1;
        while (k-- > 0) {
            int off, len;
            char c;
            if (scanf("%d %d %c", &off, &len, &c) != 3) return 1;
            for (; len > 0; len--, n++) s[n] = s[n - off];
            s[n++] = c;
        }
        puts(s);
    }
    return 0;
}
