#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"

#define PAGE 100
#define MAX_TAPES 64

static int cmp_entry(const void *a, const void *b) {
    return strcmp(((const kvtape_entry *)a)->key, ((const kvtape_entry *)b)->key);
}

/* Appends every live key of tape under prefix to *all, growing it as pages arrive. */
static void collect(kvtape_client *c, const char *tape, const char *prefix, kvtape_entry **all, size_t *n,
                    size_t *cap) {
    char after[KVTAPE_KEY_MAX + 1] = "";
    for (;;) {
        if (*cap - *n < PAGE) {
            *cap = *cap * 2 + PAGE;
            kvtape_entry *grown = realloc(*all, *cap * sizeof **all);
            if (!grown) exit(1);
            *all = grown;
        }
        int64_t got = 0;
        int st = kvtape_@@scan(c, «tape, prefix, after, PAGE», *all + *n, &got);
        if (st != KVTAPE_OK) {
            fprintf(stderr, "scan %s: status %d\n", tape, st);
            exit(1);
        }
        *n += (size_t)got;
        if (got < PAGE) return;
        snprintf(after, sizeof after, "%s", (*all)[*n - 1].key);
    }
}

int main(void) {
    static char line[8192];
    static char names[MAX_TAPES][64];
    const char *tapes[MAX_TAPES];
    size_t ntapes = 0;
    kvtape_client *c = kvtape_connect();

    if (!fgets(line, sizeof line, stdin)) return 1;
    char word[64];
    int used = 0;
    const char *p = line;
    if (sscanf(p, "%63s%n", word, &used) != 1) return 1;
    for (p += used; sscanf(p, "%63s%n", word, &used) == 1; p += used) {
        int st = kvtape_@@open(c, «word»);
        if (st == KVTAPE_OK && ntapes < MAX_TAPES) {
            snprintf(names[ntapes], sizeof names[ntapes], "%s", word);
            tapes[ntapes] = names[ntapes];
            ntapes++;
        } else if (st == KVTAPE_NOT_FOUND) {
            printf("%s missing\n", word);
        } else if (st == KVTAPE_INVALID) {
            printf("%s invalid\n", word);
        }
    }

    kvtape_entry *all = NULL;
    size_t cap = 0;
    while (fgets(line, sizeof line, stdin)) {
        char cmd[16] = "", prefix[128] = "";
        if (sscanf(line, "%15s %127s", cmd, prefix) < 1) continue;
        size_t n = 0;
        for (size_t i = 0; i < ntapes; i++) collect(c, tapes[i], prefix, &all, &n, &cap);
        if (n > 0) qsort(all, n, sizeof *all, cmp_entry);
        size_t matched = 0;
        int64_t grand = 0;
        for (size_t i = 0; i < n;) {
            size_t j = i;
            int64_t sum = 0;
            for (; j < n && strcmp(all[j].key, all[i].key) == 0; j++) sum += all[j].value;
            printf("%s %" PRId64 " %zu\n", all[i].key, sum, j - i);
            grand += sum;
            matched++;
            i = j;
        }
        printf("matched %zu total %" PRId64 "\n", matched, grand);
    }
    free(all);
    kvtape_disconnect(c);
    return 0;
}
