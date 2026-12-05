#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAXD = 1000, OFF = MAXD + 1, WIDTH = 2 * OFF + 1 };

static char a[50000][12], b[50000][12];
static int trace[MAXD + 1][WIDTH];
static const char *script[100001][2];

static int read_seq(char (*seq)[12]) {
    int n;
    if (scanf("%d", &n) != 1) exit(1);
    for (int i = 0; i < n; i++)
        if (scanf("%11s", seq[i]) != 1) exit(1);
    return n;
}

int main(void) {
    int n = read_seq(a), m = read_seq(b), v[WIDTH] = {0}, dist = -1;
    for (int d = 0; dist < 0; d++) {
        memcpy(trace[d], v, sizeof v);
        for (int k = -d; k <= d; k += 2) {
            int x = k == -d || (k != d && v[OFF + k - 1] < v[OFF + k + 1]) ? v[OFF + k + 1] : v[OFF + k - 1] + 1;
            int y = x - k;
            while (x < n && y < m && !strcmp(a[x], b[y])) x++, y++;
            v[OFF + k] = x;
            if (x >= n && y >= m) {
                dist = d;
                break;
            }
        }
    }
    int len = 0, x = n, y = m;
    for (int d = dist; d > 0; d--) {
        const int *t = trace[d];
        int k = x - y;
        int down = k == -d || (k != d && t[OFF + k - 1] < t[OFF + k + 1]);
        int pk = down ? k + 1 : k - 1, px = t[OFF + pk], py = px - pk;
        while (x > (down ? px : px + 1)) {
            x--;
            script[len][0] = "=", script[len++][1] = a[x];
        }
        script[len][0] = down ? "+" : "-", script[len++][1] = down ? b[py] : a[px];
        x = px, y = py;
    }
    while (x > 0) {
        x--;
        script[len][0] = "=", script[len++][1] = a[x];
    }
    printf("%d\n", dist);
    while (len-- > 0) printf("%s %s\n", script[len][0], script[len][1]);
    return 0;
}
