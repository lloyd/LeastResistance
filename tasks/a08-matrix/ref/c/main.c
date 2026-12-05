#include <stdio.h>
#include <string.h>

static long long m[90000], t[90000];

int main(void) {
    int r, c;
    long long k;
    if (scanf("%d %d %lld", &r, &c, &k) != 3) return 1;
    for (int i = 0; i < r * c; i++)
        if (scanf("%lld", &m[i]) != 1) return 1;
    for (int s = 0; s < k % 4; s++) {
        for (int i = 0; i < r; i++)
            for (int j = 0; j < c; j++) t[j * r + (r - 1 - i)] = m[i * c + j];
        memcpy(m, t, sizeof m);
        int tmp = r;
        r = c;
        c = tmp;
    }
    for (int i = 0; i < r; i++)
        for (int j = 0; j < c; j++) printf(j + 1 < c ? "%lld " : "%lld\n", m[i * c + j]);
    int top = 0, bot = r - 1, lef = 0, rig = c - 1, first = 1;
#define OUT(i, j) (printf(first ? "%lld" : " %lld", m[(i) * c + (j)]), first = 0)
    while (top <= bot && lef <= rig) {
        for (int j = lef; j <= rig; j++) OUT(top, j);
        for (int i = top + 1; i <= bot; i++) OUT(i, rig);
        for (int j = rig - 1; top < bot && j >= lef; j--) OUT(bot, j);
        for (int i = bot - 1; lef < rig && i > top; i--) OUT(i, lef);
        top++, bot--, lef++, rig--;
    }
    putchar('\n');
    return 0;
}
