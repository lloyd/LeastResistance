#include <stdio.h>
#include <stdlib.h>

/* A sorted array would shift up to half a million entries on every add; two
   binary heaps make each command O(log n). Both are min-heaps; low stores
   negated values, so it acts as a max-heap holding the smaller ceil(m/2)
   values, its top the median. */
struct heap {
    int *a;
    size_t n;
};

static void push(struct heap *h, int v) {
    size_t i = h->n++;
    while (i > 0) {
        size_t p = (i - 1) / 2;
        if (h->a[p] <= v) break;
        h->a[i] = h->a[p];
        i = p;
    }
    h->a[i] = v;
}

static int pop(struct heap *h) {
    int top = h->a[0];
    int v = h->a[--h->n];
    size_t n = h->n, i = 0;
    for (;;) {
        size_t c = 2 * i + 1;
        if (c >= n) break;
        if (c + 1 < n && h->a[c + 1] < h->a[c]) c++;
        if (h->a[c] >= v) break;
        h->a[i] = h->a[c];
        i = c;
    }
    h->a[i] = v;
    return top;
}

int main(void) {
    size_t q = 0;
    if (scanf("%zu", &q) != 1) return 1;
    struct heap low = {malloc((q + 1) * sizeof(int)), 0};
    struct heap high = {malloc((q + 1) * sizeof(int)), 0};
    if (!low.a || !high.a) return 1;
    static char obuf[1 << 16];
    setvbuf(stdout, obuf, _IOFBF, sizeof obuf);
    char t[16];
    for (size_t k = 0; k < q; k++) {
        if (scanf("%15s", t) != 1) return 1;
        if (t[0] == '?') {
            printf("%d\n", -low.a[0]);
            continue;
        }
        if (t[0] == '-') {
            pop(&low);
        } else {
            int x = atoi(t);
            if (low.n > 0 && x > -low.a[0]) push(&high, x);
            else push(&low, -x);
        }
        if (low.n > high.n + 1) push(&high, -pop(&low));
        else if (low.n < high.n) push(&low, -pop(&high));
    }
    free(low.a);
    free(high.a);
    return 0;
}
