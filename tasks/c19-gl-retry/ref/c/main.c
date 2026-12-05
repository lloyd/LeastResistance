#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"

#define MAX_WORDS 16
#define TRIES 3

static const char *const WORDS[] = {
    [GRIDLINE_INVALID] = "invalid",         [GRIDLINE_NOT_FOUND] = "missing", [GRIDLINE_CONFLICT] = "conflict",
    [GRIDLINE_OUT_OF_BOUNDS] = "outside",   [GRIDLINE_BUSY] = "busy",         [GRIDLINE_LOCKED] = "locked",
    [GRIDLINE_UNREACHABLE] = "unreachable", [GRIDLINE_FULL] = "full",
};

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }

static gridline_rect rect_of(const int64_t *n) {
    return (gridline_rect){imin(n[0], n[2]), imin(n[1], n[3]), iabs(n[2] - n[0]) + 1, iabs(n[3] - n[1]) + 1};
}

/* One write call: what it is and its arguments. */
enum op { SET, FILL, FLOOD, RECOLOR, BUMP, COPY, WRITE };

struct write {
    enum op op;
    const char *layer, *dst;
    gridline_rect r;
    gridline_point p;
    int64_t a, b;
    const int64_t *values;
};

static const char *m;
static int64_t calls, busy;
static int64_t vals[GRIDLINE_DIM_MAX * GRIDLINE_DIM_MAX], left[GRIDLINE_DIM_MAX * GRIDLINE_DIM_MAX];

static int call(gridline_client *c, const struct write *w, int64_t *out) {
    switch (w->op) {
    case SET: return gridline_@@gl_set(c, «m, w->layer, w->p, w->a», out);
    case FILL: return gridline_@@gl_fill_rect(c, «m, w->layer, w->r, w->a», out);
    case FLOOD: return gridline_@@gl_flood(c, «m, w->layer, w->p, w->a», out);
    case RECOLOR: return gridline_@@gl_replace(c, «m, w->layer, w->r, w->a, w->b», out);
    case BUMP: return gridline_@@gl_shift(c, «m, w->layer, w->r, w->a», out);
    case COPY: return gridline_@@gl_copy_rect(c, «m, w->layer, w->r, w->dst, w->p», out);
    case WRITE: return gridline_@@gl_write_rect(c, «m, w->layer, w->r, w->values», out);
    }
    return GRIDLINE_INVALID;
}

/* Makes a write, trying it again at once while it is busy, and counts the calls. */
static int attempt(gridline_client *c, const struct write *w, int64_t *out) {
    int st = GRIDLINE_BUSY;
    for (int n = 0; n < TRIES && st == GRIDLINE_BUSY; n++) {
        calls++;
        st = call(c, w, out);
        if (st == GRIDLINE_BUSY) busy++;
    }
    return st;
}

static int move(gridline_client *c, const char *layer, gridline_rect src, gridline_point at, char *text, size_t size) {
    int st = gridline_@@gl_read_rect(c, «m, layer, src», vals);
    if (st != GRIDLINE_OK) return st;
    int64_t moved = 0, cleared = 0;
    struct write w = {.op = COPY, .layer = layer, .dst = layer, .r = src, .p = at};
    st = attempt(c, &w, &moved);
    if (st != GRIDLINE_OK) return st;
    size_t k = 0;
    for (int64_t y = src.y; y < src.y + src.h; y++)
        for (int64_t x = src.x; x < src.x + src.w; x++) {
            bool inside = at.x <= x && x < at.x + src.w && at.y <= y && y < at.y + src.h;
            left[k++] = inside ? vals[(y - at.y) * src.w + x - at.x] : 0;
        }
    w = (struct write){.op = WRITE, .layer = layer, .r = src, .values = left};
    st = attempt(c, &w, &cleared);
    if (st == GRIDLINE_OK) snprintf(text, size, "moved %" PRId64 " cleared %" PRId64, moved, cleared);
    else snprintf(text, size, "moved %" PRId64 " then %s", moved, WORDS[st]);
    return GRIDLINE_OK;
}

static int command(gridline_client *c, char **f, int count, char *text, size_t size) {
    int64_t n[MAX_WORDS] = {0};
    int k = 0;
    for (int i = 2; i < count; i++) {
        char *end;
        int64_t v = strtoll(f[i], &end, 10);
        if (*end == '\0') n[k++] = v;
    }
    struct write w;
    if (strcmp(f[0], "move") == 0) return move(c, f[1], rect_of(n), (gridline_point){n[4], n[5]}, text, size);
    if (strcmp(f[0], "set") == 0) {
        w = (struct write){.op = SET, .layer = f[1], .p = {n[0], n[1]}, .a = n[2]};
    } else if (strcmp(f[0], "fill") == 0) {
        w = (struct write){.op = FILL, .layer = f[1], .r = rect_of(n), .a = n[4]};
    } else if (strcmp(f[0], "flood") == 0) {
        w = (struct write){.op = FLOOD, .layer = f[1], .p = {n[0], n[1]}, .a = n[2]};
    } else if (strcmp(f[0], "recolor") == 0) {
        w = (struct write){.op = RECOLOR, .layer = f[1], .r = rect_of(n), .a = n[4], .b = n[5]};
    } else if (strcmp(f[0], "bump") == 0) {
        w = (struct write){.op = BUMP, .layer = f[1], .r = rect_of(n), .a = n[4]};
    } else if (strcmp(f[0], "copy") == 0 && count > 6) {
        w = (struct write){.op = COPY, .layer = f[1], .dst = f[6], .r = rect_of(n), .p = {n[4], n[5]}};
    } else {
        return GRIDLINE_OK;
    }
    int64_t v = 0;
    int st = attempt(c, &w, &v);
    if (st == GRIDLINE_OK) snprintf(text, size, "%s %" PRId64, w.op == SET ? "was" : "changed", v);
    return st;
}

int main(void) {
    static char buf[1 << 12];
    char mb[64];
    if (!fgets(buf, sizeof buf, stdin) || sscanf(buf, "map %63s", mb) != 1) return 1;
    m = mb;
    gridline_client *c = gridline_connect();
    while (fgets(buf, sizeof buf, stdin)) {
        char *f[MAX_WORDS] = {0};
        int count = 0;
        for (char *w = strtok(buf, " \t\r\n"); w && count < MAX_WORDS; w = strtok(NULL, " \t\r\n")) f[count++] = w;
        if (count < 2) continue;
        char text[128] = "";
        int st = command(c, f, count, text, sizeof text);
        puts(st == GRIDLINE_OK ? text : WORDS[st]);
    }
    printf("attempts %" PRId64 " busy %" PRId64 "\n", calls, busy);
    gridline_disconnect(c);
    return 0;
}
