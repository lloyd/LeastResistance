#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 64

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }

/* The rect between two corners given in any order. */
static gridline_rect rect_of(const int64_t *n) {
    return (gridline_rect){imin(n[0], n[2]), imin(n[1], n[3]), iabs(n[2] - n[0]) + 1, iabs(n[3] - n[1]) + 1};
}

static void print_corners(gridline_rect r) {
    printf("%" PRId64 " %" PRId64 " %" PRId64 " %" PRId64, r.x, r.y, r.x + r.w - 1, r.y + r.h - 1);
}

/* Runs one query, printing its line unless it fails; returns its status. */
static int query(gridline_client *c, const char *m, const char *layer, const char *cmd, const int64_t *n, int count) {
    static gridline_polyline line;
    if (strcmp(cmd, "at") == 0) {
        int64_t v = 0;
        int st = gridline_@@gl_get(c, «m, layer, (gridline_point){n[0], n[1]}», &v);
        if (st == GRIDLINE_OK) printf("%" PRId64 "\n", v);
        return st;
    }
    if (strcmp(cmd, "box") == 0) {
        gridline_rect r = rect_of(n);
        int64_t sum = 0, lo = 0, hi = 0;
        int st = gridline_@@gl_sum(c, «m, layer, r», &sum);
        if (st == GRIDLINE_OK) st = gridline_@@gl_extrema(c, «m, layer, r», &lo, &hi);
        if (st == GRIDLINE_OK) printf("sum %" PRId64 " min %" PRId64 " max %" PRId64 "\n", sum, lo, hi);
        return st;
    }
    if (strcmp(cmd, "where") == 0) {
        gridline_rect r;
        int st = gridline_@@gl_bounds(c, «m, layer, n[0]», &r);
        if (st == GRIDLINE_NOT_FOUND) {
            puts("none");
            return GRIDLINE_OK;
        }
        if (st == GRIDLINE_OK) {
            print_corners(r);
            putchar('\n');
        }
        return st;
    }
    if (strcmp(cmd, "region") == 0) {
        gridline_point p = {n[0], n[1]};
        int64_t size = 0;
        gridline_rect r;
        int st = gridline_@@gl_region_size(c, «m, layer, p», &size);
        if (st == GRIDLINE_OK) st = gridline_@@gl_region_bounds(c, «m, layer, p», &r);
        if (st == GRIDLINE_OK) {
            printf("%" PRId64 " in ", size);
            print_corners(r);
            putchar('\n');
        }
        return st;
    }
    if (strcmp(cmd, "sight") == 0) {
        gridline_point a = {n[0], n[1]}, b = {n[2], n[3]}, hit;
        int st = gridline_@@gl_first_hit(c, «m, layer, a, b, n[4]», &hit);
        if (st == GRIDLINE_NOT_FOUND) {
            puts("clear");
            return GRIDLINE_OK;
        }
        if (st == GRIDLINE_OK) printf("blocked at %" PRId64 " %" PRId64 "\n", hit.x, hit.y);
        return st;
    }
    if (strcmp(cmd, "cost") == 0) {
        line.len = 0;
        for (int i = 0; i + 1 < count; i += 2) line.pts[line.len++] = (gridline_point){n[i], n[i + 1]};
        int64_t cost = 0;
        int st = gridline_@@gl_path_cost(c, «m, layer, &line», &cost);
        if (st == GRIDLINE_OK) printf("%" PRId64 "\n", cost);
        return st;
    }
    return GRIDLINE_OK;
}

int main(void) {
    static char buf[1 << 16];
    char m[64] = "", layer[64] = "";
    if (!fgets(buf, sizeof buf, stdin) || sscanf(buf, "survey %63s %63s", m, layer) != 2) return 1;
    gridline_client *c = gridline_connect();

    bool has = false;
    int st = gridline_@@gl_has_layer(c, «m, layer», &has);
    if (st == GRIDLINE_NOT_FOUND || (st == GRIDLINE_OK && !has)) {
        puts(st == GRIDLINE_NOT_FOUND ? "no map" : "no layer");
        gridline_disconnect(c);
        return 0;
    }
    if (st != GRIDLINE_OK) return 1;

    while (fgets(buf, sizeof buf, stdin)) {
        char *cmd = strtok(buf, " \t\r\n");
        if (!cmd) continue;
        int64_t n[MAX_WORDS] = {0};
        int count = 0;
        for (char *w = strtok(NULL, " \t\r\n"); w && count < MAX_WORDS; w = strtok(NULL, " \t\r\n"))
            n[count++] = strtoll(w, NULL, 10);
        st = query(c, m, layer, cmd, n, count);
        if (st == GRIDLINE_OUT_OF_BOUNDS) {
            puts("outside");
        } else if (st != GRIDLINE_OK) {
            fprintf(stderr, "unexpected status %d\n", st);
            return 1;
        }
    }
    gridline_disconnect(c);
    return 0;
}
