#include <stdint.h>
#include <stdio.h>

typedef struct {
    int64_t time, seq;
    int cust, server;
} Event;

static Event heap[128];
static int hn;
static int64_t seq, now;
static uint64_t state;

static uint64_t next(void) {
    state += 0x9E3779B97F4A7C15ULL;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static int less(const Event *a, const Event *b) {
    return a->time < b->time || (a->time == b->time && a->seq < b->seq);
}

static void schedule(int64_t time, int cust, int server) {
    int i = hn++;
    heap[i] = (Event){time, seq++, cust, server};
    for (; i > 0 && less(&heap[i], &heap[(i - 1) / 2]); i = (i - 1) / 2) {
        Event t = heap[i];
        heap[i] = heap[(i - 1) / 2];
        heap[(i - 1) / 2] = t;
    }
}

static Event pop(void) {
    Event top = heap[0];
    heap[0] = heap[--hn];
    for (int i = 0, c; (c = 2 * i + 1) < hn; i = c) {
        if (c + 1 < hn && less(&heap[c + 1], &heap[c])) c++;
        if (!less(&heap[c], &heap[i])) break;
        Event t = heap[i];
        heap[i] = heap[c];
        heap[c] = t;
    }
    return top;
}

static int64_t gcd(int64_t a, int64_t b) {
    while (b) {
        int64_t t = a % b;
        a = b;
        b = t;
    }
    return a;
}

static void frac(int64_t a, int64_t b) {
    int64_t g = gcd(a, b);
    printf("%lld/%lld\n", (long long)(a / g), (long long)(b / g));
}

static int64_t arr[30001], svc[30001], busy[101], wait_total, wait_max;
static int served[101], idle[101], queue[30000];

static void start(int i, int s) {
    printf("%lld start %d %d\n", (long long)now, i, s);
    idle[s] = 0;
    served[s]++;
    busy[s] += svc[i];
    int64_t w = now - arr[i];
    wait_total += w;
    if (w > wait_max) wait_max = w;
    schedule(now + svc[i], i, s);
}

int main(void) {
    int n, c, k;
    long long amax, smax;
    unsigned long long seed;
    if (scanf("%d %d %d %lld %lld %llu", &n, &c, &k, &amax, &smax, &seed) != 6) return 1;
    state = seed;
    for (int i = 1; i <= n; i++) {
        arr[i] = arr[i - 1] + (int64_t)(next() % (uint64_t)amax);
        svc[i] = 1 + (int64_t)(next() % (uint64_t)smax);
    }
    for (int s = 1; s <= c; s++) idle[s] = 1;
    int qhead = 0, qtail = 0, qmax = 0, rejected = 0;
    schedule(arr[1], 1, 0);
    while (hn > 0) {
        Event e = pop();
        now = e.time;
        if (e.server == 0) {
            printf("%lld arrive %d\n", (long long)now, e.cust);
            if (e.cust < n) schedule(arr[e.cust + 1], e.cust + 1, 0);
            int s = 1;
            while (s <= c && !idle[s]) s++;
            if (s <= c) {
                start(e.cust, s);
            } else if (qtail - qhead < k) {
                queue[qtail++] = e.cust;
                if (qtail - qhead > qmax) qmax = qtail - qhead;
                printf("%lld queue %d\n", (long long)now, e.cust);
            } else {
                rejected++;
                printf("%lld reject %d\n", (long long)now, e.cust);
            }
        } else {
            printf("%lld depart %d %d\n", (long long)now, e.cust, e.server);
            idle[e.server] = 1;
            if (qhead < qtail) start(queue[qhead++], e.server);
        }
    }
    int x = 0;
    for (int s = 1; s <= c; s++) x += served[s];
    printf("served %d rejected %d\nwait total %lld max %lld mean ", x, rejected, (long long)wait_total,
           (long long)wait_max);
    frac(wait_total, x);
    printf("queue max %d\nend %lld\n", qmax, (long long)now);
    for (int s = 1; s <= c; s++) {
        printf("server %d served %d busy %lld utilization ", s, served[s], (long long)busy[s]);
        frac(busy[s], now);
    }
    return 0;
}
