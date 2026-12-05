#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAXLEVEL 8
#define MAXN 120001

/* Node 0 is the head; a link to 0 marks the end of a list. */
static long long key[MAXN];
static int nxt[MAXN][MAXLEVEL], level[MAXN], n;
static uint64_t state;

static uint64_t draw(void) {
    uint64_t z = state += 0x9E3779B97F4A7C15u;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return z ^ (z >> 31);
}

static int height(void) {
    int h = MAXLEVEL;
    while (h && !nxt[0][h - 1]) h--;
    return h;
}

int main(void) {
    int q, upd[MAXLEVEL];
    char op[8];
    long long k;
    if (scanf("%" SCNu64 " %d", &state, &q) != 2) return 1;
    while (q-- > 0 && scanf("%7s", op) == 1) {
        if (!strcmp(op, "dump")) {
            int h = height();
            if (!h) puts("empty");
            for (int lv = h - 1; lv >= 0; lv--) {
                printf("L%d:", lv + 1);
                for (int x = nxt[0][lv]; x; x = nxt[x][lv]) printf(" %lld", key[x]);
                putchar('\n');
            }
            continue;
        }
        if (scanf("%lld", &k) != 1) return 1;
        int x = 0, steps = 0;
        /* Levels above the height are empty, so walking them adds no moves. */
        for (int lv = MAXLEVEL - 1; lv >= 0; lv--) {
            for (; nxt[x][lv] && key[nxt[x][lv]] < k; steps++) x = nxt[x][lv];
            upd[lv] = x;
        }
        int y = nxt[x][0];
        int found = y && key[y] == k;
        if (!strcmp(op, "search")) {
            printf("%s %d\n", found ? "yes" : "no", steps);
        } else if (!strcmp(op, "insert") && !found) {
            int lvl = 1;
            while (lvl < MAXLEVEL && draw() >> 63) lvl++;
            y = ++n;
            key[y] = k;
            level[y] = lvl;
            for (int lv = 0; lv < lvl; lv++) {
                nxt[y][lv] = nxt[upd[lv]][lv];
                nxt[upd[lv]][lv] = y;
            }
        } else if (!strcmp(op, "delete") && found) {
            for (int lv = 0; lv < level[y]; lv++) nxt[upd[lv]][lv] = nxt[y][lv];
        }
    }
    return 0;
}
