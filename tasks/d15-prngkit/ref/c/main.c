#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint64_t JUMP[4] = {0x180EC6D33CFD0ABAULL, 0xD5A61266F0C9392CULL, 0xA9582618E03FC9AAULL,
                                 0x39ABDC4529B1661CULL};
static uint64_t s[4];

static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }

static void seed(uint64_t x) {
    for (int i = 0; i < 4; i++) {
        x += 0x9E3779B97F4A7C15ULL;
        uint64_t z = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        s[i] = z ^ (z >> 31);
    }
}

static uint64_t next(void) {
    uint64_t result = rotl(s[1] * 5, 7) * 9, t = s[1] << 17;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 45);
    return result;
}

static void jump(void) {
    uint64_t a[4] = {0};
    for (int w = 0; w < 4; w++)
        for (int b = 0; b < 64; b++) {
            if (JUMP[w] >> b & 1)
                for (int i = 0; i < 4; i++) a[i] ^= s[i];
            next();
        }
    memcpy(s, a, sizeof s);
}

/* Bounds are carried as uint64_t: signed overflow in hi - lo + 1 would be undefined. */
static uint64_t range(uint64_t lo, uint64_t hi) {
    uint64_t span = hi - lo + 1;
    if (span == 0) return next();
    unsigned __int128 m = (unsigned __int128)next() * span;
    if ((uint64_t)m < span) {
        uint64_t t = (0 - span) % span;
        while ((uint64_t)m < t) m = (unsigned __int128)next() * span;
    }
    return lo + (uint64_t)(m >> 64);
}

/* The hashed text may hold NUL bytes, so it is a pointer and a length, never a C string. */
static uint64_t fnv(const unsigned char *p, size_t n) {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ULL;
    return h;
}

int main(void) {
    size_t cap = 1 << 16, len = 0, got;
    unsigned char *buf = malloc(cap + 1);
    if (!buf) return 1;
    while ((got = fread(buf + len, 1, cap - len, stdin)) > 0) {
        len += got;
        if (len == cap) {
            unsigned char *bigger = realloc(buf, (cap *= 2) + 1);
            if (!bigger) exit(1);
            buf = bigger;
        }
    }
    buf[len] = 0;
    unsigned char *p = buf, *end = buf + len;
    seed(strtoull((char *)p, (char **)&p, 10));
    int n = (int)strtol((char *)p, (char **)&p, 10);
    p++;
    static int a[30000];
    for (int c = 0; c < n && p < end; c++) {
        unsigned char *nl = memchr(p, '\n', (size_t)(end - p));
        if (!nl) nl = end;
        unsigned char *sp = memchr(p, ' ', (size_t)(nl - p));
        unsigned char *arg = sp ? sp + 1 : nl;
        size_t oplen = (size_t)((sp ? sp : nl) - p);
        if (!strncmp((char *)p, "next", oplen)) {
            int k = atoi((char *)arg);
            for (int i = 0; i < k; i++) printf("%" PRId64 "%c", (int64_t)next(), i + 1 < k ? ' ' : '\n');
        } else if (!strncmp((char *)p, "hash", oplen)) {
            printf("%" PRIu64 "\n", fnv(arg, (size_t)(nl - arg)));
        } else if (!strncmp((char *)p, "reseed", oplen)) {
            seed(fnv(arg, (size_t)(nl - arg)));
        } else if (!strncmp((char *)p, "jump", oplen)) {
            jump();
        } else if (!strncmp((char *)p, "range", oplen)) {
            char *q;
            long long lo = strtoll((char *)arg, &q, 10), hi = strtoll(q, NULL, 10);
            printf("%" PRId64 "\n", (int64_t)range((uint64_t)lo, (uint64_t)hi));
        } else {
            int k = atoi((char *)arg);
            for (int i = 0; i < k; i++) a[i] = i;
            for (int i = k - 1; i > 0; i--) {
                int j = (int)range(0, (uint64_t)i), t = a[i];
                a[i] = a[j];
                a[j] = t;
            }
            for (int i = 0; i < k; i++) printf("%d%c", a[i], i + 1 < k ? ' ' : '\n');
        }
        p = nl + 1;
    }
    free(buf);
    return 0;
}
