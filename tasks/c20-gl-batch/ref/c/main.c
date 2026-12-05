#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 64
#define MAX_LINES 1024
#define TRIES 3

static const char *const WORDS[] = {
    [GRIDLINE_INVALID] = "invalid",         [GRIDLINE_NOT_FOUND] = "not_found", [GRIDLINE_CONFLICT] = "conflict",
    [GRIDLINE_OUT_OF_BOUNDS] = "outside",   [GRIDLINE_BUSY] = "busy",           [GRIDLINE_LOCKED] = "locked",
    [GRIDLINE_UNREACHABLE] = "unreachable", [GRIDLINE_FULL] = "full",
};

struct line {
    int count;
    char *f[MAX_WORDS];
};

static struct line lines[MAX_LINES];
static gridline_polyline pts;

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }

static gridline_rect rect_of(const int64_t *n) {
    return (gridline_rect){imin(n[0], n[2]), imin(n[1], n[3]), iabs(n[2] - n[0]) + 1, iabs(n[3] - n[1]) + 1};
}

static void must(int st) {
    if (st != GRIDLINE_OK) exit(1);
}

/* One batch command as one write call; how many cells it changed goes to *changed. */
static int apply(gridline_client *c, const char *m, const char *layer, const struct line *l, int64_t *changed) {
    int64_t n[MAX_WORDS] = {0};
    int k = l->count - 1;
    for (int i = 0; i < k; i++) n[i] = strtoll(l->f[i + 1], NULL, 10);
    const char *cmd = l->f[0];
    if (strcmp(cmd, "set") == 0) {
        int64_t was = 0;
        int st = gridline_@@gl_set(c, «m, layer, (gridline_point){n[0], n[1]}, n[2]», &was);
        *changed = was != n[2];
        return st;
    }
    if (strcmp(cmd, "fill") == 0) return gridline_@@gl_fill_rect(c, «m, layer, rect_of(n), n[4]», changed);
    if (strcmp(cmd, "flood") == 0) return gridline_@@gl_flood(c, «m, layer, (gridline_point){n[0], n[1]}, n[2]», changed);
    if (strcmp(cmd, "recolor") == 0) return gridline_@@gl_replace(c, «m, layer, rect_of(n), n[4], n[5]», changed);
    if (strcmp(cmd, "bump") == 0) return gridline_@@gl_shift(c, «m, layer, rect_of(n), n[4]», changed);
    if (strcmp(cmd, "paste") == 0)
        return gridline_@@gl_copy_rect(c, «m, layer, rect_of(n), layer, (gridline_point){n[4], n[5]}», changed);
    pts.len = 0;
    for (int i = 0; i + 1 < k; i += 2) pts.pts[pts.len++] = (gridline_point){n[i], n[i + 1]};
    return gridline_@@gl_fill_line(c, «m, layer, &pts, n[k - 1]», changed);
}

/* Applies every command or none and prints the outcome. */
static void run_batch(gridline_client *c, const char *m, const char *layer, const struct line *body, int count) {
    char scratch[64];
    snprintf(scratch, sizeof scratch, "%s_undo", layer);
    int st = gridline_@@gl_clone_layer(c, «m, layer, scratch»);
    if (st == GRIDLINE_NOT_FOUND) {
        puts("no layer");
        return;
    }
    must(st);
    int64_t total = 0;
    for (int k = 0; k < count; k++) {
        int64_t v = 0;
        st = GRIDLINE_BUSY;
        for (int t = 0; t < TRIES && st == GRIDLINE_BUSY; t++) st = apply(c, m, layer, &body[k], &v);
        if (st != GRIDLINE_OK) {
            must(gridline_@@gl_drop_layer(c, «m, layer»));
            must(gridline_@@gl_rename_layer(c, «m, scratch, layer»));
            printf("undone at %d %s\n", k + 1, WORDS[st]);
            return;
        }
        total += v;
    }
    must(gridline_@@gl_drop_layer(c, «m, scratch»));
    printf("done %" PRId64 "\n", total);
}

int main(void) {
    static char text[1 << 16];
    size_t len = fread(text, 1, sizeof text - 1, stdin);
    text[len] = '\0';
    int count = 0;
    for (char *save = NULL, *row = strtok_r(text, "\n", &save); row && count < MAX_LINES;
         row = strtok_r(NULL, "\n", &save)) {
        struct line *l = &lines[count];
        l->count = 0;
        for (char *ws = NULL, *w = strtok_r(row, " \t\r", &ws); w && l->count < MAX_WORDS; w = strtok_r(NULL, " \t\r", &ws))
            l->f[l->count++] = w;
        if (l->count > 0) count++;
    }
    if (count == 0 || lines[0].count < 2) return 1;
    const char *m = lines[0].f[1];
    gridline_client *c = gridline_connect();
    gridline_rect extent;
    int st = gridline_@@gl_extent(c, «m», &extent);
    if (st == GRIDLINE_NOT_FOUND) {
        puts("no map");
        gridline_disconnect(c);
        return 0;
    }
    must(st);
    for (int i = 1; i < count;) {
        int j = i + 1;
        while (j < count && strcmp(lines[j].f[0], "end") != 0) j++;
        run_batch(c, m, lines[i].f[1], &lines[i + 1], j - i - 1);
        i = j + 1;
    }
    gridline_name names[GRIDLINE_LAYERS_MAX];
    int64_t n = 0;
    must(gridline_@@gl_layers(c, «m», names, &n));
    for (int64_t i = 0; i < n; i++) {
        int64_t sum = 0;
        must(gridline_@@gl_sum(c, «m, names[i], extent», &sum));
        printf("%s %" PRId64 "\n", names[i], sum);
    }
    gridline_disconnect(c);
    return 0;
}
