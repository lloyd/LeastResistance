#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 16

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }
static int64_t num(const char *s) { return s ? strtoll(s, NULL, 10) : 0; }

static gridline_rect rect_of(int64_t x0, int64_t y0, int64_t x1, int64_t y1) {
    return (gridline_rect){imin(x0, x1), imin(y0, y1), iabs(x1 - x0) + 1, iabs(y1 - y0) + 1};
}

static const char *word(int st) {
    switch (st) {
    case GRIDLINE_NOT_FOUND: return "missing";
    case GRIDLINE_CONFLICT: return "exists";
    case GRIDLINE_FULL: return "full";
    case GRIDLINE_OUT_OF_BOUNDS: return "outside";
    case GRIDLINE_LOCKED: return "locked";
    case GRIDLINE_INVALID: return "invalid";
    default: return NULL;
    }
}

/* A new layer target: the first source with the others stamped on it in
   order, or no new layer at all when a step fails. */
static int flatten(gridline_client *c, const char *m, gridline_rect extent, const char *target, char **sources,
                   int count, int64_t *total) {
    int st = gridline_@@gl_clone_layer(c, «m, sources[0], target»);
    if (st != GRIDLINE_OK) return st;
    *total = 0;
    for (int i = 1; i < count; i++) {
        int64_t n = 0;
        st = gridline_@@gl_stamp(c, «m, sources[i], extent, target, (gridline_point){0, 0}, 0», &n);
        if (st != GRIDLINE_OK) {
            if (gridline_@@gl_drop_layer(c, «m, target») != GRIDLINE_OK) exit(1);
            return st;
        }
        *total += n;
    }
    return GRIDLINE_OK;
}

/* Runs one command, printing its output unless it fails; returns its status. */
static int command(gridline_client *c, const char *m, gridline_rect extent, char **f, int count) {
    const char *cmd = f[0];
    int64_t n = 0;
    int st = GRIDLINE_OK;
    if (strcmp(cmd, "new") == 0) {
        st = gridline_@@gl_add_layer(c, «m, f[1], num(f[2])»);
    } else if (strcmp(cmd, "dup") == 0) {
        st = gridline_@@gl_clone_layer(c, «m, f[1], f[2]»);
    } else if (strcmp(cmd, "rename") == 0) {
        st = gridline_@@gl_rename_layer(c, «m, f[1], f[2]»);
    } else if (strcmp(cmd, "drop") == 0) {
        st = gridline_@@gl_drop_layer(c, «m, f[1]»);
    } else if (strcmp(cmd, "unlock") == 0) {
        st = gridline_@@gl_unlock(c, «m, num(f[1])»);
    } else if (strcmp(cmd, "layers") == 0) {
        gridline_name names[GRIDLINE_LAYERS_MAX];
        st = gridline_@@gl_layers(c, «m», names, &n);
        if (st == GRIDLINE_OK) {
            fputs("layers", stdout);
            for (int64_t i = 0; i < n; i++) printf(" %s", names[i]);
            putchar('\n');
        }
        return st;
    } else if (strcmp(cmd, "stamp") == 0 || strcmp(cmd, "copy") == 0) {
        gridline_rect r = rect_of(num(f[2]), num(f[3]), num(f[4]), num(f[5]));
        gridline_point at = {num(f[7]), num(f[8])};
        if (strcmp(cmd, "stamp") == 0) st = gridline_@@gl_stamp(c, «m, f[1], r, f[6], at, 0», &n);
        else st = gridline_@@gl_copy_rect(c, «m, f[1], r, f[6], at», &n);
        if (st == GRIDLINE_OK) printf("changed %" PRId64 "\n", n);
        return st;
    } else if (strcmp(cmd, "lock") == 0) {
        st = gridline_@@gl_lock(c, «m, rect_of(num(f[1]), num(f[2]), num(f[3]), num(f[4]))», &n);
        if (st == GRIDLINE_OK) printf("lock %" PRId64 "\n", n);
        return st;
    } else if (strcmp(cmd, "locks") == 0) {
        gridline_lock held[GRIDLINE_LOCKS_MAX];
        st = gridline_@@gl_locks(c, «m», held, &n);
        if (st != GRIDLINE_OK) return st;
        for (int64_t i = 0; i < n; i++) {
            gridline_rect r = held[i].area;
            printf("%" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 " %" PRId64 "\n", held[i].id, r.x, r.y,
                   r.x + r.w - 1, r.y + r.h - 1);
        }
        printf("locks %" PRId64 "\n", n);
        return st;
    } else if (strcmp(cmd, "flatten") == 0) {
        st = flatten(c, m, extent, f[1], f + 2, count - 2, &n);
        if (st == GRIDLINE_OK) printf("changed %" PRId64 "\n", n);
        return st;
    } else {
        return GRIDLINE_OK;
    }
    if (st == GRIDLINE_OK) puts("ok");
    return st;
}

int main(void) {
    static char buf[1 << 12];
    char m[64] = "";
    if (!fgets(buf, sizeof buf, stdin) || sscanf(buf, "map %63s", m) != 1) return 1;
    gridline_client *c = gridline_connect();
    gridline_rect extent;
    int st = gridline_@@gl_extent(c, «m», &extent);
    if (st == GRIDLINE_NOT_FOUND) {
        puts("no map");
        gridline_disconnect(c);
        return 0;
    }
    if (st != GRIDLINE_OK) return 1;

    while (fgets(buf, sizeof buf, stdin)) {
        char *f[MAX_WORDS] = {0};
        int count = 0;
        for (char *w = strtok(buf, " \t\r\n"); w && count < MAX_WORDS; w = strtok(NULL, " \t\r\n")) f[count++] = w;
        if (count == 0) continue;
        st = command(c, m, extent, f, count);
        if (st != GRIDLINE_OK) {
            const char *w = word(st);
            if (!w) return 1;
            puts(w);
        }
    }
    gridline_disconnect(c);
    return 0;
}
