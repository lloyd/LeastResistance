#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Names have at most six bytes, so each packs into one integer key for an
   open-addressing table. A name keeps its slot after deletion, so entries are
   never removed and the table needs no tombstones. */
#define TABLE_BITS 20
#define TABLE_SIZE (1u << TABLE_BITS)

static uint64_t keys[TABLE_SIZE];
static uint32_t slots[TABLE_SIZE];

static uint64_t pack(const char *s) {
    uint64_t k = 0;
    for (; *s; s++) k = k << 8 | (unsigned char)*s;
    return k;
}

static uint32_t *nxt, *prv;
static char (*names)[8];
static uint32_t used = 1;

static uint32_t slot_of(const char *name) {
    uint64_t k = pack(name);
    uint32_t h = (uint32_t)((k * 0x9E3779B97F4A7C15ull) >> (64 - TABLE_BITS));
    while (keys[h] && keys[h] != k) h = (h + 1) & (TABLE_SIZE - 1);
    if (!keys[h]) {
        keys[h] = k;
        slots[h] = used;
        memcpy(names[used], name, sizeof names[used]);
        used++;
    }
    return slots[h];
}

static void link_after(uint32_t x, uint32_t y) {
    uint32_t z = nxt[y];
    nxt[y] = x;
    prv[x] = y;
    nxt[x] = z;
    prv[z] = x;
}

static void unlink_slot(uint32_t x) {
    nxt[prv[x]] = nxt[x];
    prv[nxt[x]] = prv[x];
}

int main(void) {
    size_t q = 0;
    if (scanf("%zu", &q) != 1) return 1;
    /* Slot 0 is the sentinel before the first track and after the last. */
    nxt = calloc(q + 2, sizeof *nxt);
    prv = calloc(q + 2, sizeof *prv);
    names = calloc(q + 2, sizeof *names);
    if (!nxt || !prv || !names) return 1;
    static char obuf[1 << 16];
    setvbuf(stdout, obuf, _IOFBF, sizeof obuf);
    char op[8], name[8], arg[8];
    for (size_t n = 0; n < q; n++) {
        if (scanf("%7s %7s", op, name) != 2) return 1;
        uint32_t x = slot_of(name);
        if (strcmp(op, "add") == 0) {
            link_after(x, prv[0]);
        } else if (strcmp(op, "ins") == 0) {
            if (scanf("%7s", arg) != 1) return 1;
            link_after(x, slot_of(arg));
        } else if (strcmp(op, "del") == 0) {
            unlink_slot(x);
        } else if (strcmp(op, "mv") == 0) {
            if (scanf("%7s", arg) != 1) return 1;
            uint32_t y = slot_of(arg);
            if (prv[x] != y) {
                unlink_slot(x);
                link_after(x, y);
            }
        } else if (strcmp(op, "top") == 0) {
            unlink_slot(x);
            link_after(x, 0);
        } else {
            int k = 0;
            if (scanf("%d", &k) != 1) return 1;
            for (uint32_t s = x; s != 0 && k > 0; s = nxt[s], k--) {
                if (s != x) putchar(' ');
                fputs(names[s], stdout);
            }
            putchar('\n');
        }
    }
    size_t count = 0;
    for (uint32_t s = nxt[0]; s != 0; s = nxt[s]) count++;
    printf("%zu\n", count);
    for (uint32_t s = nxt[0]; s != 0; s = nxt[s]) printf("%s\n", names[s]);
    free(nxt);
    free(prv);
    free(names);
    return 0;
}
