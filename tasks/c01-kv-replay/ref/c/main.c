#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "kvtape.h"

#define PAGE 100

/* Prints the line a failed command prints, or exits on a status no command expects. */
static void report(int st) {
    if (st == KVTAPE_NOT_FOUND) {
        puts("missing");
    } else if (st == KVTAPE_INVALID) {
        puts("invalid");
    } else {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static void list(kvtape_client *c, const char *tape, const char *prefix) {
    kvtape_entry *all = NULL;
    char after[KVTAPE_KEY_MAX + 1] = "";
    int64_t n = 0;
    for (;;) {
        kvtape_entry *grown = realloc(all, (size_t)(n + PAGE) * sizeof *all);
        if (!grown) exit(1);
        all = grown;
        int64_t got = 0;
        int st = kvtape_@@scan(c, «tape, prefix, after, PAGE», all + n, &got);
        if (st != KVTAPE_OK) {
            free(all);
            report(st);
            return;
        }
        n += got;
        if (got < PAGE) break;
        snprintf(after, sizeof after, "%s", all[n - 1].key);
    }
    for (int64_t i = 0; i < n; i++) printf("%s %" PRId64 "\n", all[i].key, all[i].value);
    printf("listed %" PRId64 "\n", n);
    free(all);
}

int main(void) {
    static char line[4096];
    char tape[64] = "";
    if (!fgets(line, sizeof line, stdin) || sscanf(line, "tape %63s", tape) != 1) return 1;
    kvtape_client *c = kvtape_connect();

    int st = kvtape_@@open(c, «tape»);
    if (st == KVTAPE_NOT_FOUND) {
        if (kvtape_@@create(c, «tape») != KVTAPE_OK) return 1;
        printf("created %s\n", tape);
    } else if (st != KVTAPE_OK) {
        return 1;
    }

    while (fgets(line, sizeof line, stdin)) {
        char cmd[16] = "", key[128] = "";
        long long value = 0;
        int n = sscanf(line, "%15s %127s %lld", cmd, key, &value);
        if (n < 1) continue;
        int64_t r = 0;
        bool found = false;
        if (strcmp(cmd, "set") == 0) {
            st = kvtape_@@put(c, «tape, key, (int64_t)value», &r);
        } else if (strcmp(cmd, "get") == 0) {
            st = kvtape_@@get(c, «tape, key», &r);
        } else if (strcmp(cmd, "del") == 0) {
            st = kvtape_@@remove(c, «tape, key», &r);
        } else if (strcmp(cmd, "has") == 0) {
            st = kvtape_@@contains(c, «tape, key», &found);
            if (st == KVTAPE_OK) {
                puts(found ? "yes" : "no");
                continue;
            }
        } else if (strcmp(cmd, "count") == 0) {
            st = kvtape_@@size(c, «tape», &r);
        } else if (strcmp(cmd, "list") == 0) {
            list(c, tape, n >= 2 ? key : "");
            continue;
        } else if (strcmp(cmd, "compact") == 0) {
            st = kvtape_@@compact(c, «tape», &r);
            if (st == KVTAPE_OK) {
                printf("dropped %" PRId64 "\n", r);
                continue;
            }
        } else {
            continue;
        }
        if (st == KVTAPE_OK) printf("%" PRId64 "\n", r);
        else report(st);
    }
    kvtape_disconnect(c);
    return 0;
}
