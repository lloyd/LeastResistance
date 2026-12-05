#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 8

static const char *m, *layer, *trail;
static int64_t wall;
static bool have_extent;
static gridline_rect extent;
static gridline_polyline route;

static int command(gridline_client *c, char **f, int count, char *text, size_t size) {
    int64_t n[MAX_WORDS] = {0};
    for (int i = 1; i < count; i++) n[i - 1] = strtoll(f[i], NULL, 10);
    int st;
    if (strcmp(f[0], "trail") == 0) {
        if (!have_extent) {
            st = gridline_@@gl_extent(c, «m», &extent);
            if (st != GRIDLINE_OK) return st;
            have_extent = true;
        }
        int64_t bare = 0;
        st = gridline_@@gl_count(c, «m, trail, extent, 0», &bare);
        if (st == GRIDLINE_OK) snprintf(text, size, "trail %" PRId64, extent.w * extent.h - bare);
        return st;
    }
    gridline_point a = {n[0], n[1]}, b = {n[2], n[3]};
    if (strcmp(f[0], "dist") == 0) {
        static const char *const metrics[] = {"manhattan", "chebyshev", "euclid2"};
        int64_t d[3] = {0};
        for (int i = 0; i < 3; i++) {
            st = gridline_@@gl_distance(c, «a, b, metrics[i]», &d[i]);
            if (st != GRIDLINE_OK) return st;
        }
        snprintf(text, size, "manhattan %" PRId64 " chebyshev %" PRId64 " euclid2 %" PRId64, d[0], d[1], d[2]);
    } else if (strcmp(f[0], "steps") == 0) {
        int64_t v = 0;
        st = gridline_@@gl_steps(c, «m, layer, a, b, wall», &v);
        if (st != GRIDLINE_OK) return st;
        snprintf(text, size, "%" PRId64, v);
    } else if (strcmp(f[0], "look") == 0) {
        gridline_point p;
        st = gridline_@@gl_first_hit(c, «m, layer, a, b, wall», &p);
        if (st == GRIDLINE_NOT_FOUND) snprintf(text, size, "clear");
        else if (st == GRIDLINE_OK) snprintf(text, size, "hit %" PRId64 " %" PRId64, p.x, p.y);
        else return st;
    } else if (strcmp(f[0], "walk") == 0) {
        int64_t cost = 0, k = 0;
        st = gridline_@@gl_route(c, «m, layer, a, b, wall», &route);
        if (st != GRIDLINE_OK) return st;
        st = gridline_@@gl_path_cost(c, «m, layer, &route», &cost);
        if (st != GRIDLINE_OK) return st;
        int used = snprintf(text, size, "steps %" PRId64 " cost %" PRId64, route.len - 1, cost);
        st = gridline_@@gl_fill_line(c, «m, trail, &route, n[4]», &k);
        if (st == GRIDLINE_LOCKED) snprintf(text + used, size - (size_t)used, " locked");
        else if (st == GRIDLINE_OK) snprintf(text + used, size - (size_t)used, " marked %" PRId64, k);
        else return st;
    }
    return GRIDLINE_OK;
}

/* Prepares the trail layer; *found is false when the layer to read is missing. */
static int open_layers(gridline_client *c, bool *found, bool *added) {
    *added = false;
    int st = gridline_@@gl_has_layer(c, «m, layer», found);
    if (st != GRIDLINE_OK || !*found) return st;
    bool has_trail = false;
    st = gridline_@@gl_has_layer(c, «m, trail», &has_trail);
    if (st != GRIDLINE_OK || has_trail) return st;
    *added = true;
    return gridline_@@gl_add_layer(c, «m, trail, 0»);
}

int main(void) {
    static char buf[1 << 12];
    char mb[64], lb[64], tb[64];
    if (!fgets(buf, sizeof buf, stdin) || sscanf(buf, "map %63s %63s %" SCNd64 " %63s", mb, lb, &wall, tb) != 4)
        return 1;
    m = mb;
    layer = lb;
    trail = tb;
    gridline_client *c = gridline_connect();
    bool found = false, added = false;
    int st = open_layers(c, &found, &added);
    if (st == GRIDLINE_NOT_FOUND || (st == GRIDLINE_OK && !found)) {
        puts(st == GRIDLINE_OK ? "no layer" : "no map");
        gridline_disconnect(c);
        return 0;
    }
    if (st != GRIDLINE_OK) return 1;
    if (added) puts("new trail");

    while (fgets(buf, sizeof buf, stdin)) {
        char *f[MAX_WORDS] = {0};
        int count = 0;
        for (char *w = strtok(buf, " \t\r\n"); w && count < MAX_WORDS; w = strtok(NULL, " \t\r\n")) f[count++] = w;
        if (count == 0) continue;
        char text[128] = "";
        st = command(c, f, count, text, sizeof text);
        if (st == GRIDLINE_OUT_OF_BOUNDS) puts("outside");
        else if (st == GRIDLINE_UNREACHABLE) puts("unreachable");
        else if (st == GRIDLINE_INVALID) puts("invalid");
        else if (st != GRIDLINE_OK) return 1;
        else puts(text);
    }
    gridline_disconnect(c);
    return 0;
}
