#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 64

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }

static gridline_polyline line;
static int64_t cells[GRIDLINE_DIM_MAX * GRIDLINE_DIM_MAX];

static void set_points(const int64_t *n, int count) {
    line.len = 0;
    for (int i = 0; i + 1 < count; i += 2) line.pts[line.len++] = (gridline_point){n[i], n[i + 1]};
}

/* Reads the whole layer, then prints it or writes it back with two values swapped. */
static int swap_or_show(gridline_client *c, const char *m, const char *layer, gridline_rect r, bool show,
                        const int64_t *n) {
    int st = gridline_@@gl_read_rect(c, «m, layer, r», cells);
    if (st != GRIDLINE_OK) return st;
    if (show) {
        for (int64_t i = 0; i < r.w * r.h; i++) printf("%" PRId64 "%c", cells[i], (i + 1) % r.w == 0 ? '\n' : ' ');
        return GRIDLINE_OK;
    }
    for (int64_t i = 0; i < r.w * r.h; i++) cells[i] = cells[i] == n[0] ? n[1] : cells[i] == n[1] ? n[0] : cells[i];
    int64_t changed = 0;
    st = gridline_@@gl_write_rect(c, «m, layer, r, cells», &changed);
    if (st == GRIDLINE_OK) printf("changed %" PRId64 "\n", changed);
    return st;
}

int main(void) {
    static char buf[1 << 16];
    char m[64] = "", layer[64] = "";
    long long w = 0, h = 0;
    if (!fgets(buf, sizeof buf, stdin) || sscanf(buf, "canvas %63s %63s %lld %lld", m, layer, &w, &h) != 4) return 1;
    gridline_client *c = gridline_connect();

    bool has = false;
    int st = gridline_@@gl_has_layer(c, «m, layer», &has);
    if (st == GRIDLINE_NOT_FOUND) {
        if (gridline_@@gl_create_map(c, «m, (int64_t)w, (int64_t)h») != GRIDLINE_OK) return 1;
        puts("new map");
    } else if (st != GRIDLINE_OK) {
        return 1;
    }
    if (!has) {
        if (gridline_@@gl_add_layer(c, «m, layer, 0») != GRIDLINE_OK) return 1;
        puts("new layer");
    }

    gridline_rect extent = {0, 0, 0, 0};
    while (fgets(buf, sizeof buf, stdin)) {
        char *cmd = strtok(buf, " \t\r\n");
        if (!cmd) continue;
        int64_t n[MAX_WORDS] = {0};
        int count = 0;
        for (char *word = strtok(NULL, " \t\r\n"); word && count < MAX_WORDS; word = strtok(NULL, " \t\r\n"))
            n[count++] = strtoll(word, NULL, 10);
        int64_t v = 0;
        const char *label = "changed";
        if (strcmp(cmd, "dot") == 0) {
            st = gridline_@@gl_set(c, «m, layer, (gridline_point){n[0], n[1]}, n[2]», &v);
            label = "was";
        } else if (strcmp(cmd, "rect") == 0) {
            gridline_rect r = {imin(n[0], n[2]), imin(n[1], n[3]), iabs(n[2] - n[0]) + 1, iabs(n[3] - n[1]) + 1};
            st = gridline_@@gl_fill_rect(c, «m, layer, r, n[4]», &v);
        } else if (strcmp(cmd, "frame") == 0) {
            int64_t corners[10] = {n[0], n[1], n[2], n[1], n[2], n[3], n[0], n[3], n[0], n[1]};
            set_points(corners, 10);
            st = gridline_@@gl_fill_line(c, «m, layer, &line, n[4]», &v);
        } else if (strcmp(cmd, "line") == 0 && count > 0) {
            set_points(n, count - 1);
            st = gridline_@@gl_fill_line(c, «m, layer, &line, n[count - 1]», &v);
        } else if (strcmp(cmd, "flood") == 0) {
            st = gridline_@@gl_flood(c, «m, layer, (gridline_point){n[0], n[1]}, n[2]», &v);
        } else if (strcmp(cmd, "swap") == 0 || strcmp(cmd, "show") == 0) {
            if (extent.w == 0 && gridline_@@gl_extent(c, «m», &extent) != GRIDLINE_OK) return 1;
            st = swap_or_show(c, m, layer, extent, strcmp(cmd, "show") == 0, n);
            label = NULL;
        } else {
            continue;
        }
        if (st == GRIDLINE_OK) {
            if (label) printf("%s %" PRId64 "\n", label, v);
        } else if (st == GRIDLINE_OUT_OF_BOUNDS) {
            puts("outside");
        } else if (st == GRIDLINE_LOCKED) {
            puts("locked");
        } else if (st == GRIDLINE_INVALID) {
            puts("invalid");
        } else {
            fprintf(stderr, "unexpected status %d\n", st);
            return 1;
        }
    }
    gridline_disconnect(c);
    return 0;
}
