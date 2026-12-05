#include <stdio.h>
#include <stdlib.h>

#define MAXC (501 * 501)

static char grid[MAXC + 512], moves[MAXC];
static long long g[MAXC], heap[4 * MAXC + 1];
static int parent[MAXC], closed[MAXC], hn;

static void push(long long x) {
    int i = hn++;
    while (i > 0 && heap[(i - 1) / 2] > x) {
        heap[i] = heap[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    heap[i] = x;
}

static long long pop(void) {
    long long top = heap[0], x = heap[--hn];
    int i = 0;
    for (;;) {
        int c = 2 * i + 1;
        if (c >= hn) break;
        if (c + 1 < hn && heap[c + 1] < heap[c]) c++;
        if (heap[c] >= x) break;
        heap[i] = heap[c];
        i = c;
    }
    heap[i] = x;
    return top;
}

int main(void) {
    int rows, cols, start = 0, goal = 0;
    if (scanf("%d %d", &rows, &cols) != 2) return 1;
    for (int r = 0; r < rows; r++)
        if (scanf("%501s", grid + (size_t)r * cols) != 1) return 1;
    int cells = rows * cols;
    for (int x = 0; x < cells; x++) {
        if (grid[x] == 'S') start = x;
        if (grid[x] == 'G') goal = x;
        g[x] = -1;
    }
    int gr = goal / cols, gc = goal % cols, expanded = 0;
    // A key packs (g + h, h, cell) into one integer that orders like the tuple.
    g[start] = 0;
    long long h0 = abs(start / cols - gr) + abs(start % cols - gc);
    push((h0 * 1024 + h0) << 18 | start);
    while (hn) {
        long long key = pop();
        int x = (int)(key & 262143);
        long long h = (key >> 18) & 1023, f = key >> 28;
        if (closed[x] || f - h != g[x]) continue;
        closed[x] = 1;
        expanded++;
        if (x == goal) break;
        int r = x / cols, c = x % cols;
        int nb[4] = {r > 0 ? x - cols : -1, r + 1 < rows ? x + cols : -1, c > 0 ? x - 1 : -1, c + 1 < cols ? x + 1 : -1};
        for (int k = 0; k < 4; k++) {
            int y = nb[k];
            if (y < 0 || grid[y] == '#' || closed[y]) continue;
            long long ng = g[x] + (grid[y] >= '1' && grid[y] <= '9' ? grid[y] - '0' : 1);
            if (g[y] < 0 || ng < g[y]) {
                g[y] = ng;
                parent[y] = x;
                long long nh = abs(y / cols - gr) + abs(y % cols - gc);
                push(((ng + nh) * 1024 + nh) << 18 | y);
            }
        }
    }
    if (!closed[goal]) {
        printf("unreachable\nexpanded %d\n", expanded);
        return 0;
    }
    int len = 0;
    for (int y = goal; y != start; y = parent[y]) {
        int d = y - parent[y];
        moves[len++] = "UDLR"[d == -cols ? 0 : d == cols ? 1 : d == -1 ? 2 : 3];
    }
    printf("cost %lld\nexpanded %d\npath ", g[goal], expanded);
    while (len) putchar(moves[--len]);
    putchar('\n');
    return 0;
}
