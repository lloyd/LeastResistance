/* gridline: named maps of integer layers. See gridline.md. */
#include "gridline.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VMAX 999999999
#define CMAX 1000000
#define CELLS_MAX (GRIDLINE_DIM_MAX * GRIDLINE_DIM_MAX)

typedef struct {
    gridline_name name;
    int64_t *cells;
} layer_t;

typedef struct {
    gridline_name name;
    int64_t w, h;
    layer_t layers[GRIDLINE_LAYERS_MAX];
    int64_t nlayers;
    gridline_lock locks[GRIDLINE_LOCKS_MAX];
    int64_t nlocks;
} map_t;

/* A scripted busy attempt, or an attempt count, for one layer of one map. */
typedef struct {
    gridline_name map, layer;
    int64_t n;
} tally_t;

struct gridline_client {
    map_t maps[GRIDLINE_MAPS_MAX];
    int64_t nmaps;
    tally_t *busy, *attempts;
    size_t nbusy, nattempts;
    long long calls;
    bool save;
    /* Scratch for one call: the cells a write covers and their new values. */
    size_t idx[CELLS_MAX];
    int64_t vals[CELLS_MAX];
    size_t todo[CELLS_MAX];
    size_t prev[CELLS_MAX];
    unsigned char mark[CELLS_MAX];
    gridline_point trace[GRIDLINE_LINE_MAX];
};

static const int64_t NEIGHBOURS[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n ? n : 1);
    if (!q) {
        fputs("gridline: out of memory\n", stderr);
        exit(70);
    }
    return q;
}

static int64_t iabs(int64_t v) { return v < 0 ? -v : v; }
static int64_t imax(int64_t a, int64_t b) { return a > b ? a : b; }
static int64_t imin(int64_t a, int64_t b) { return a < b ? a : b; }

static bool valid_name(const char *s) {
    size_t n = s ? strlen(s) : 0;
    if (n < 1 || n > GRIDLINE_NAME_MAX) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')) return false;
    }
    return true;
}

static bool valid_value(int64_t v) { return v >= -VMAX && v <= VMAX; }

static map_t *find_map(gridline_client *c, const char *name) {
    for (int64_t i = 0; i < c->nmaps; i++)
        if (strcmp(c->maps[i].name, name) == 0) return &c->maps[i];
    return NULL;
}

static layer_t *find_layer(map_t *m, const char *name) {
    for (int64_t i = 0; i < m->nlayers; i++)
        if (strcmp(m->layers[i].name, name) == 0) return &m->layers[i];
    return NULL;
}

/* Maps and layers are kept sorted by name, so listing and saving need no sort. */
static map_t *add_map(gridline_client *c, const char *name, int64_t w, int64_t h) {
    int64_t at = 0;
    while (at < c->nmaps && strcmp(c->maps[at].name, name) < 0) at++;
    memmove(&c->maps[at + 1], &c->maps[at], (size_t)(c->nmaps - at) * sizeof c->maps[0]);
    c->nmaps++;
    map_t *m = &c->maps[at];
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "%s", name);
    m->w = w;
    m->h = h;
    return m;
}

static layer_t *add_layer(map_t *m, const char *name, int64_t *cells) {
    int64_t at = 0;
    while (at < m->nlayers && strcmp(m->layers[at].name, name) < 0) at++;
    memmove(&m->layers[at + 1], &m->layers[at], (size_t)(m->nlayers - at) * sizeof m->layers[0]);
    m->nlayers++;
    layer_t *l = &m->layers[at];
    snprintf(l->name, sizeof l->name, "%s", name);
    l->cells = cells;
    return l;
}

static void remove_layer(map_t *m, layer_t *l) {
    int64_t at = l - m->layers;
    memmove(&m->layers[at], &m->layers[at + 1], (size_t)(m->nlayers - at - 1) * sizeof m->layers[0]);
    m->nlayers--;
}

static int64_t *new_cells(const map_t *m) { return xrealloc(NULL, (size_t)(m->w * m->h) * sizeof(int64_t)); }

static void save(gridline_client *c) {
    if (!c->save) return;
    FILE *f = fopen("gridline_state.txt", "w");
    if (!f) return;
    for (int64_t i = 0; i < c->nmaps; i++) {
        const map_t *m = &c->maps[i];
        fprintf(f, "map %s %lld %lld\n", m->name, (long long)m->w, (long long)m->h);
        for (int64_t k = 0; k < m->nlocks; k++) {
            const gridline_lock *lk = &m->locks[k];
            fprintf(f, "lock %lld %lld %lld %lld %lld\n", (long long)lk->id, (long long)lk->area.x,
                    (long long)lk->area.y, (long long)lk->area.w, (long long)lk->area.h);
        }
        for (int64_t k = 0; k < m->nlayers; k++) {
            fprintf(f, "layer %s\n", m->layers[k].name);
            for (int64_t y = 0; y < m->h; y++) {
                fputs("row", f);
                for (int64_t x = 0; x < m->w; x++) fprintf(f, " %lld", (long long)m->layers[k].cells[y * m->w + x]);
                fputc('\n', f);
            }
        }
    }
    fprintf(f, "calls %lld\n", c->calls);
    fclose(f);
}

static int done(gridline_client *c, int status) {
    save(c);
    return status;
}

/* Splits a line into at most max words. */
static int split(char *line, char **w, int max) {
    int n = 0;
    char *p = line;
    while (*p && n < max) {
        while (*p == ' ' || *p == '\t' || *p == '\r') p++;
        if (!*p) break;
        w[n++] = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
        if (*p) *p++ = '\0';
    }
    return n;
}

static void parse(gridline_client *c, char *text) {
    map_t *m = NULL;
    layer_t *l = NULL;
    int64_t filled = 0;
    char *line = text;
    while (line && *line) {
        char *next = strchr(line, '\n');
        if (next) *next++ = '\0';
        if (l && strncmp(line, "row", 3) == 0 && (line[3] == ' ' || line[3] == '\0')) {
            char *p = line + 3, *end = NULL;
            for (;;) {
                long long v = strtoll(p, &end, 10);
                if (end == p || filled >= m->w * m->h) break;
                l->cells[filled++] = v;
                p = end;
            }
            line = next;
            continue;
        }
        char *w[8];
        int n = split(line, w, 8);
        if (n >= 4 && strcmp(w[0], "map") == 0 && c->nmaps < GRIDLINE_MAPS_MAX) {
            m = add_map(c, w[1], strtoll(w[2], NULL, 10), strtoll(w[3], NULL, 10));
            l = NULL;
        } else if (n >= 6 && m && strcmp(w[0], "lock") == 0 && m->nlocks < GRIDLINE_LOCKS_MAX) {
            gridline_lock *lk = &m->locks[m->nlocks++];
            lk->id = strtoll(w[1], NULL, 10);
            lk->area = (gridline_rect){strtoll(w[2], NULL, 10), strtoll(w[3], NULL, 10), strtoll(w[4], NULL, 10),
                                       strtoll(w[5], NULL, 10)};
        } else if (n >= 2 && m && strcmp(w[0], "layer") == 0 && m->nlayers < GRIDLINE_LAYERS_MAX) {
            int64_t *cells = new_cells(m);
            memset(cells, 0, (size_t)(m->w * m->h) * sizeof *cells);
            l = add_layer(m, w[1], cells);
            filled = 0;
        } else if (n >= 4 && strcmp(w[0], "busy") == 0) {
            c->busy = xrealloc(c->busy, (c->nbusy + 1) * sizeof *c->busy);
            tally_t *b = &c->busy[c->nbusy++];
            snprintf(b->map, sizeof b->map, "%s", w[1]);
            snprintf(b->layer, sizeof b->layer, "%s", w[2]);
            b->n = strtoll(w[3], NULL, 10);
        }
        line = next;
    }
}

static int cmp_locks(const void *a, const void *b) {
    int64_t x = ((const gridline_lock *)a)->id, y = ((const gridline_lock *)b)->id;
    return (x > y) - (x < y);
}

gridline_client *gridline_connect(void) {
    gridline_client *c = xrealloc(NULL, sizeof *c);
    memset(c, 0, sizeof *c);
    c->save = true;
    FILE *f = fopen("gridline_fixture.txt", "rb");
    if (!f) return c;
    char *text = NULL;
    size_t len = 0, got;
    char buf[4096];
    while ((got = fread(buf, 1, sizeof buf, f)) > 0) {
        text = xrealloc(text, len + got + 1);
        memcpy(text + len, buf, got);
        len += got;
    }
    fclose(f);
    if (!text) return c;
    text[len] = '\0';
    parse(c, text);
    free(text);
    for (int64_t i = 0; i < c->nmaps; i++)
        if (c->maps[i].nlocks) qsort(c->maps[i].locks, (size_t)c->maps[i].nlocks, sizeof c->maps[i].locks[0], cmp_locks);
    return c;
}

void gridline_disconnect(gridline_client *c) {
    if (!c) return;
    for (int64_t i = 0; i < c->nmaps; i++)
        for (int64_t k = 0; k < c->maps[i].nlayers; k++) free(c->maps[i].layers[k].cells);
    free(c->busy);
    free(c->attempts);
    free(c);
}

static size_t at_of(const map_t *m, gridline_point p) { return (size_t)(p.y * m->w + p.x); }
static gridline_point point_of(const map_t *m, size_t i) {
    return (gridline_point){(int64_t)i % m->w, (int64_t)i / m->w};
}
static bool has(const map_t *m, gridline_point p) { return p.x >= 0 && p.x < m->w && p.y >= 0 && p.y < m->h; }
static bool rect_inside(const map_t *m, gridline_rect r) {
    return r.x >= 0 && r.y >= 0 && r.w <= m->w && r.h <= m->h && r.x <= m->w - r.w && r.y <= m->h - r.h;
}
static bool valid_rect(gridline_rect r) { return r.w >= 1 && r.h >= 1; }
static bool valid_coord(gridline_point p) { return iabs(p.x) <= CMAX && iabs(p.y) <= CMAX; }

/* Names, then the map and the layer: the checks every layer function begins with. */
static int open_layer(gridline_client *c, const char *mapname, const char *layer, map_t **m, layer_t **l) {
    if (!valid_name(mapname) || !valid_name(layer)) return GRIDLINE_INVALID;
    *m = find_map(c, mapname);
    if (!*m) return GRIDLINE_NOT_FOUND;
    *l = find_layer(*m, layer);
    return *l ? GRIDLINE_OK : GRIDLINE_NOT_FOUND;
}

static int open_map(gridline_client *c, const char *mapname, map_t **m) {
    if (!valid_name(mapname)) return GRIDLINE_INVALID;
    *m = find_map(c, mapname);
    return *m ? GRIDLINE_OK : GRIDLINE_NOT_FOUND;
}

static size_t rect_idx(const map_t *m, gridline_rect r, size_t *out) {
    size_t n = 0;
    for (int64_t y = r.y; y < r.y + r.h; y++)
        for (int64_t x = r.x; x < r.x + r.w; x++) out[n++] = (size_t)(y * m->w + x);
    return n;
}

static int64_t segment(gridline_point a, gridline_point b, gridline_point *out) {
    int64_t x0 = a.x, y0 = a.y;
    int64_t dx = iabs(b.x - x0), dy = -iabs(b.y - y0);
    int64_t sx = x0 < b.x ? 1 : -1, sy = y0 < b.y ? 1 : -1;
    int64_t err = dx + dy, n = 0;
    for (;;) {
        out[n++] = (gridline_point){x0, y0};
        if (x0 == b.x && y0 == b.y) return n;
        int64_t e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

/* The polyline's cells into c->trace; the length is known from the points,
   so an overlong polyline is refused before anything is traced. */
static int trace_line(gridline_client *c, const gridline_polyline *line, int64_t *count) {
    int64_t n = 1;
    for (int64_t i = 1; i < line->len; i++)
        n += imax(iabs(line->pts[i].x - line->pts[i - 1].x), iabs(line->pts[i].y - line->pts[i - 1].y));
    if (n > GRIDLINE_LINE_MAX) return GRIDLINE_INVALID;
    c->trace[0] = line->pts[0];
    n = 1;
    for (int64_t i = 1; i < line->len; i++) n += segment(line->pts[i - 1], line->pts[i], c->trace + n - 1) - 1;
    *count = n;
    return GRIDLINE_OK;
}

/* The checks of a polyline call, then its cells as offsets into c->idx. */
static int line_call(gridline_client *c, const char *mapname, const char *layer, const gridline_polyline *line,
                     map_t **m, layer_t **l, size_t *count) {
    if (!line || line->len < 1 || line->len > GRIDLINE_LINE_MAX) return GRIDLINE_INVALID;
    int st = open_layer(c, mapname, layer, m, l);
    if (st) return st;
    for (int64_t i = 0; i < line->len; i++)
        if (!has(*m, line->pts[i])) return GRIDLINE_OUT_OF_BOUNDS;
    int64_t n = 0;
    st = trace_line(c, line, &n);
    if (st) return st;
    for (int64_t i = 0; i < n; i++) c->idx[i] = at_of(*m, c->trace[i]);
    *count = (size_t)n;
    return GRIDLINE_OK;
}

static int rect_call(gridline_client *c, const char *mapname, const char *layer, gridline_rect r, map_t **m,
                     layer_t **l) {
    if (!valid_rect(r)) return GRIDLINE_INVALID;
    int st = open_layer(c, mapname, layer, m, l);
    if (st) return st;
    return rect_inside(*m, r) ? GRIDLINE_OK : GRIDLINE_OUT_OF_BOUNDS;
}

static int seed_call(gridline_client *c, const char *mapname, const char *layer, gridline_point p, map_t **m,
                     layer_t **l) {
    int st = open_layer(c, mapname, layer, m, l);
    if (st) return st;
    return has(*m, p) ? GRIDLINE_OK : GRIDLINE_OUT_OF_BOUNDS;
}

/* The seed's region as offsets into c->idx; returns how many. */
static size_t region(gridline_client *c, const map_t *m, const int64_t *cells, gridline_point seed) {
    size_t start = at_of(m, seed), n = 0, ntodo = 0;
    int64_t want = cells[start];
    memset(c->mark, 0, (size_t)(m->w * m->h));
    c->mark[start] = 1;
    c->idx[n++] = start;
    c->todo[ntodo++] = start;
    while (ntodo > 0) {
        gridline_point p = point_of(m, c->todo[--ntodo]);
        for (int d = 0; d < 4; d++) {
            gridline_point q = {p.x + NEIGHBOURS[d][0], p.y + NEIGHBOURS[d][1]};
            if (!has(m, q)) continue;
            size_t j = at_of(m, q);
            if (!c->mark[j] && cells[j] == want) {
                c->mark[j] = 1;
                c->idx[n++] = j;
                c->todo[ntodo++] = j;
            }
        }
    }
    return n;
}

static gridline_rect cover(const map_t *m, const size_t *idx, size_t n) {
    int64_t x0 = m->w, y0 = m->h, x1 = -1, y1 = -1;
    for (size_t k = 0; k < n; k++) {
        gridline_point p = point_of(m, idx[k]);
        x0 = imin(x0, p.x);
        y0 = imin(y0, p.y);
        x1 = imax(x1, p.x);
        y1 = imax(y1, p.y);
    }
    return (gridline_rect){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

/* A shortest path into c->trace; returns its length in cells, 0 when there is none. */
static int64_t bfs(gridline_client *c, const map_t *m, const int64_t *cells, gridline_point a, gridline_point b,
                   int64_t wall) {
    size_t ia = at_of(m, a), ib = at_of(m, b), head = 0, tail = 0;
    if (cells[ia] >= wall || cells[ib] >= wall) return 0;
    memset(c->mark, 0, (size_t)(m->w * m->h));
    c->mark[ia] = 1;
    c->prev[ia] = ia;
    c->todo[tail++] = ia;
    while (head < tail) {
        size_t i = c->todo[head++];
        if (i == ib) {
            int64_t n = 0;
            for (size_t k = ib;; k = c->prev[k]) {
                c->trace[n++] = point_of(m, k);
                if (k == ia) break;
            }
            for (int64_t l = 0, r = n - 1; l < r; l++, r--) {
                gridline_point t = c->trace[l];
                c->trace[l] = c->trace[r];
                c->trace[r] = t;
            }
            return n;
        }
        gridline_point p = point_of(m, i);
        for (int d = 0; d < 4; d++) {
            gridline_point q = {p.x + NEIGHBOURS[d][0], p.y + NEIGHBOURS[d][1]};
            if (!has(m, q)) continue;
            size_t j = at_of(m, q);
            if (!c->mark[j] && cells[j] < wall) {
                c->mark[j] = 1;
                c->prev[j] = i;
                c->todo[tail++] = j;
            }
        }
    }
    return 0;
}

static tally_t *tally_for(tally_t **list, size_t *n, const char *map, const char *layer) {
    for (size_t i = 0; i < *n; i++)
        if (strcmp((*list)[i].map, map) == 0 && strcmp((*list)[i].layer, layer) == 0) return &(*list)[i];
    *list = xrealloc(*list, (*n + 1) * sizeof **list);
    tally_t *t = &(*list)[(*n)++];
    snprintf(t->map, sizeof t->map, "%s", map);
    snprintf(t->layer, sizeof t->layer, "%s", layer);
    t->n = 0;
    return t;
}

/* The shared tail of every write: the attempt, busy, locks, then the n cells
   in c->idx get the values in c->vals. */
static int commit(gridline_client *c, const char *mapname, const char *layer, const map_t *m, int64_t *cells, size_t n,
                  int64_t *changed) {
    int64_t attempt = ++tally_for(&c->attempts, &c->nattempts, mapname, layer)->n;
    for (size_t i = 0; i < c->nbusy; i++)
        if (c->busy[i].n == attempt && strcmp(c->busy[i].map, mapname) == 0 && strcmp(c->busy[i].layer, layer) == 0)
            return GRIDLINE_BUSY;
    for (size_t k = 0; k < n; k++) {
        gridline_point p = point_of(m, c->idx[k]);
        for (int64_t j = 0; j < m->nlocks; j++) {
            gridline_rect r = m->locks[j].area;
            if (p.x >= r.x && p.x < r.x + r.w && p.y >= r.y && p.y < r.y + r.h) return GRIDLINE_LOCKED;
        }
    }
    int64_t count = 0;
    memset(c->mark, 0, (size_t)(m->w * m->h));
    for (size_t k = 0; k < n; k++) {
        size_t i = c->idx[k];
        if (cells[i] != c->vals[k] && !c->mark[i]) {
            c->mark[i] = 1;
            count++;
        }
        cells[i] = c->vals[k];
    }
    if (changed) *changed = count;
    return GRIDLINE_OK;
}

static void fill_vals(gridline_client *c, size_t n, int64_t v) {
    for (size_t k = 0; k < n; k++) c->vals[k] = v;
}

int gridline_@@gl_create_map(gridline_client *c, «const char *mapname, int64_t width, int64_t height») {
    c->calls++;
    if (!valid_name(mapname) || width < 1 || width > GRIDLINE_DIM_MAX || height < 1 || height > GRIDLINE_DIM_MAX)
        return done(c, GRIDLINE_INVALID);
    if (find_map(c, mapname)) return done(c, GRIDLINE_CONFLICT);
    if (c->nmaps >= GRIDLINE_MAPS_MAX) return done(c, GRIDLINE_FULL);
    add_map(c, mapname, width, height);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_drop_map(gridline_client *c, «const char *mapname») {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    for (int64_t k = 0; k < m->nlayers; k++) free(m->layers[k].cells);
    int64_t at = m - c->maps;
    memmove(&c->maps[at], &c->maps[at + 1], (size_t)(c->nmaps - at - 1) * sizeof c->maps[0]);
    c->nmaps--;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_maps(gridline_client *c, gridline_name *out, int64_t *count) {
    c->calls++;
    for (int64_t i = 0; i < c->nmaps; i++) snprintf(out[i], sizeof out[i], "%s", c->maps[i].name);
    if (count) *count = c->nmaps;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_extent(gridline_client *c, «const char *mapname», gridline_rect *out) {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    if (out) *out = (gridline_rect){0, 0, m->w, m->h};
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_add_layer(gridline_client *c, «const char *mapname, const char *layer, int64_t fill») {
    c->calls++;
    if (!valid_name(layer) || !valid_value(fill)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    if (find_layer(m, layer)) return done(c, GRIDLINE_CONFLICT);
    if (m->nlayers >= GRIDLINE_LAYERS_MAX) return done(c, GRIDLINE_FULL);
    int64_t *cells = new_cells(m);
    for (int64_t i = 0; i < m->w * m->h; i++) cells[i] = fill;
    add_layer(m, layer, cells);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_drop_layer(gridline_client *c, «const char *mapname, const char *layer») {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    free(l->cells);
    remove_layer(m, l);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_layers(gridline_client *c, «const char *mapname», gridline_name *out, int64_t *count) {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    for (int64_t i = 0; i < m->nlayers; i++) snprintf(out[i], sizeof out[i], "%s", m->layers[i].name);
    if (count) *count = m->nlayers;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_has_layer(gridline_client *c, «const char *mapname, const char *layer», bool *found) {
    c->calls++;
    if (!valid_name(layer)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    if (found) *found = find_layer(m, layer) != NULL;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_rename_layer(gridline_client *c, «const char *mapname, const char *layer, const char *newname») {
    c->calls++;
    if (!valid_name(newname)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    if (find_layer(m, newname)) return done(c, GRIDLINE_CONFLICT);
    int64_t *cells = l->cells;
    remove_layer(m, l);
    add_layer(m, newname, cells);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_clone_layer(gridline_client *c, «const char *mapname, const char *layer, const char *newname») {
    c->calls++;
    if (!valid_name(newname)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    if (find_layer(m, newname)) return done(c, GRIDLINE_CONFLICT);
    if (m->nlayers >= GRIDLINE_LAYERS_MAX) return done(c, GRIDLINE_FULL);
    int64_t *cells = new_cells(m);
    memcpy(cells, l->cells, (size_t)(m->w * m->h) * sizeof *cells);
    add_layer(m, newname, cells);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_get(gridline_client *c, «const char *mapname, const char *layer, gridline_point at», int64_t *value) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, at, &m, &l);
    if (st) return done(c, st);
    if (value) *value = l->cells[at_of(m, at)];
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_read_row(gridline_client *c, «const char *mapname, const char *layer, int64_t y», int64_t *out,
                           int64_t *count) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    if (y < 0 || y >= m->h) return done(c, GRIDLINE_OUT_OF_BOUNDS);
    memcpy(out, l->cells + y * m->w, (size_t)m->w * sizeof *out);
    if (count) *count = m->w;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_read_rect(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *out) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    for (size_t k = 0; k < n; k++) out[k] = l->cells[c->idx[k]];
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_read_line(gridline_client *c, «const char *mapname, const char *layer, const gridline_polyline *line»,
                            int64_t *out, int64_t *count) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    size_t n = 0;
    int st = line_call(c, mapname, layer, line, &m, &l, &n);
    if (st) return done(c, st);
    for (size_t k = 0; k < n; k++) out[k] = l->cells[c->idx[k]];
    if (count) *count = (int64_t)n;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_sum(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *sum) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    int64_t s = 0;
    for (size_t k = 0; k < n; k++) s += l->cells[c->idx[k]];
    if (sum) *sum = s;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_extrema(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *min,
                          int64_t *max) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    int64_t lo = VMAX, hi = -VMAX;
    for (size_t k = 0; k < n; k++) {
        lo = imin(lo, l->cells[c->idx[k]]);
        hi = imax(hi, l->cells[c->idx[k]]);
    }
    if (min) *min = lo;
    if (max) *max = hi;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_count(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t value»,
                        int64_t *count) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    int64_t hits = 0;
    for (size_t k = 0; k < n; k++) hits += l->cells[c->idx[k]] == value;
    if (count) *count = hits;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_find(gridline_client *c, «const char *mapname, const char *layer, int64_t value, gridline_point start»,
                       gridline_point *out) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, start, &m, &l);
    if (st) return done(c, st);
    for (size_t i = at_of(m, start); i < (size_t)(m->w * m->h); i++) {
        if (l->cells[i] == value) {
            if (out) *out = point_of(m, i);
            return done(c, GRIDLINE_OK);
        }
    }
    return done(c, GRIDLINE_NOT_FOUND);
}

int gridline_@@gl_region_size(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed»,
                              int64_t *size) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, seed, &m, &l);
    if (st) return done(c, st);
    size_t n = region(c, m, l->cells, seed);
    if (size) *size = (int64_t)n;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_region_bounds(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed»,
                                gridline_rect *out) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, seed, &m, &l);
    if (st) return done(c, st);
    size_t n = region(c, m, l->cells, seed);
    if (out) *out = cover(m, c->idx, n);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_bounds(gridline_client *c, «const char *mapname, const char *layer, int64_t value», gridline_rect *out) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    size_t n = 0;
    for (size_t i = 0; i < (size_t)(m->w * m->h); i++)
        if (l->cells[i] == value) c->idx[n++] = i;
    if (n == 0) return done(c, GRIDLINE_NOT_FOUND);
    if (out) *out = cover(m, c->idx, n);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_trace(gridline_client *c, «gridline_point origin, gridline_point target», gridline_polyline *out) {
    c->calls++;
    if (!valid_coord(origin) || !valid_coord(target)) return done(c, GRIDLINE_INVALID);
    if (imax(iabs(target.x - origin.x), iabs(target.y - origin.y)) + 1 > GRIDLINE_LINE_MAX)
        return done(c, GRIDLINE_INVALID);
    out->len = segment(origin, target, out->pts);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_distance(gridline_client *c, «gridline_point a, gridline_point b, const char *metric», int64_t *out) {
    c->calls++;
    if (!valid_coord(a) || !valid_coord(b) || !metric) return done(c, GRIDLINE_INVALID);
    int64_t dx = iabs(b.x - a.x), dy = iabs(b.y - a.y), d = 0;
    if (strcmp(metric, "manhattan") == 0) d = dx + dy;
    else if (strcmp(metric, "chebyshev") == 0) d = imax(dx, dy);
    else if (strcmp(metric, "euclid2") == 0) d = dx * dx + dy * dy;
    else return done(c, GRIDLINE_INVALID);
    if (out) *out = d;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_first_hit(gridline_client *c,
                            «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t opaque»,
                            gridline_point *out) {
    c->calls++;
    if (!valid_value(opaque)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return done(c, st);
    if (!has(m, origin) || !has(m, target)) return done(c, GRIDLINE_OUT_OF_BOUNDS);
    int64_t n = segment(origin, target, c->trace);
    for (int64_t k = 1; k < n; k++) {
        if (l->cells[at_of(m, c->trace[k])] >= opaque) {
            if (out) *out = c->trace[k];
            return done(c, GRIDLINE_OK);
        }
    }
    return done(c, GRIDLINE_NOT_FOUND);
}

int gridline_@@gl_path_cost(gridline_client *c, «const char *mapname, const char *layer, const gridline_polyline *line»,
                            int64_t *cost) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    size_t n = 0;
    int st = line_call(c, mapname, layer, line, &m, &l, &n);
    if (st) return done(c, st);
    int64_t s = 0;
    for (size_t k = 1; k < n; k++) s += l->cells[c->idx[k]];
    if (cost) *cost = s;
    return done(c, GRIDLINE_OK);
}

/* The checks of a path call, then the path into c->trace; its length goes to *n. */
static int path_call(gridline_client *c, const char *mapname, const char *layer, gridline_point origin,
                     gridline_point target, int64_t wall, int64_t *n) {
    if (!valid_value(wall)) return GRIDLINE_INVALID;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = open_layer(c, mapname, layer, &m, &l);
    if (st) return st;
    if (!has(m, origin) || !has(m, target)) return GRIDLINE_OUT_OF_BOUNDS;
    *n = bfs(c, m, l->cells, origin, target, wall);
    return *n ? GRIDLINE_OK : GRIDLINE_UNREACHABLE;
}

int gridline_@@gl_steps(gridline_client *c,
                        «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t wall»,
                        int64_t *steps) {
    c->calls++;
    int64_t n = 0;
    int st = path_call(c, mapname, layer, origin, target, wall, &n);
    if (st) return done(c, st);
    if (steps) *steps = n - 1;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_route(gridline_client *c,
                        «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t wall»,
                        gridline_polyline *out) {
    c->calls++;
    int64_t n = 0;
    int st = path_call(c, mapname, layer, origin, target, wall, &n);
    if (st) return done(c, st);
    out->len = n;
    memcpy(out->pts, c->trace, (size_t)n * sizeof out->pts[0]);
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_set(gridline_client *c, «const char *mapname, const char *layer, gridline_point at, int64_t value»,
                      int64_t *previous) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, at, &m, &l);
    if (st) return done(c, st);
    int64_t old = l->cells[at_of(m, at)];
    c->idx[0] = at_of(m, at);
    c->vals[0] = value;
    st = commit(c, mapname, layer, m, l->cells, 1, NULL);
    if (st) return done(c, st);
    if (previous) *previous = old;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_fill_rect(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t value»,
                            int64_t *changed) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    fill_vals(c, n, value);
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

int gridline_@@gl_fill_line(gridline_client *c,
                            «const char *mapname, const char *layer, const gridline_polyline *line, int64_t value»,
                            int64_t *changed) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    size_t n = 0;
    int st = line_call(c, mapname, layer, line, &m, &l, &n);
    if (st) return done(c, st);
    fill_vals(c, n, value);
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

int gridline_@@gl_flood(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed, int64_t value»,
                        int64_t *changed) {
    c->calls++;
    if (!valid_value(value)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = seed_call(c, mapname, layer, seed, &m, &l);
    if (st) return done(c, st);
    size_t n = region(c, m, l->cells, seed);
    fill_vals(c, n, value);
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

int gridline_@@gl_replace(gridline_client *c,
                          «const char *mapname, const char *layer, gridline_rect rect, int64_t was, int64_t now»,
                          int64_t *changed) {
    c->calls++;
    if (!valid_value(was) || !valid_value(now)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t all = rect_idx(m, rect, c->idx), n = 0;
    for (size_t k = 0; k < all; k++)
        if (l->cells[c->idx[k]] == was) c->idx[n++] = c->idx[k];
    fill_vals(c, n, now);
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

int gridline_@@gl_shift(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t delta»,
                        int64_t *changed) {
    c->calls++;
    if (!valid_value(delta)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    for (size_t k = 0; k < n; k++) {
        c->vals[k] = l->cells[c->idx[k]] + delta;
        if (!valid_value(c->vals[k])) return done(c, GRIDLINE_INVALID);
    }
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

int gridline_@@gl_write_rect(gridline_client *c,
                             «const char *mapname, const char *layer, gridline_rect rect, const int64_t *values»,
                             int64_t *changed) {
    c->calls++;
    map_t *m = NULL;
    layer_t *l = NULL;
    int st = rect_call(c, mapname, layer, rect, &m, &l);
    if (st) return done(c, st);
    size_t n = rect_idx(m, rect, c->idx);
    for (size_t k = 0; k < n; k++)
        if (!values || !valid_value(values[k])) return done(c, GRIDLINE_INVALID);
    memcpy(c->vals, values, n * sizeof *values);
    return done(c, commit(c, mapname, layer, m, l->cells, n, changed));
}

static int copy_cells(gridline_client *c, const char *mapname, const char *src, gridline_rect rect, const char *dst,
                      gridline_point at, const int64_t *clear, int64_t *changed) {
    if (!valid_name(mapname) || !valid_name(src) || !valid_name(dst) || !valid_rect(rect)) return GRIDLINE_INVALID;
    if (clear && !valid_value(*clear)) return GRIDLINE_INVALID;
    map_t *m = find_map(c, mapname);
    if (!m) return GRIDLINE_NOT_FOUND;
    layer_t *s = find_layer(m, src);
    if (!s) return GRIDLINE_NOT_FOUND;
    layer_t *d = find_layer(m, dst);
    if (!d) return GRIDLINE_NOT_FOUND;
    if (!rect_inside(m, rect) || !rect_inside(m, (gridline_rect){at.x, at.y, rect.w, rect.h}))
        return GRIDLINE_OUT_OF_BOUNDS;
    size_t n = 0;
    for (int64_t dy = 0; dy < rect.h; dy++) {
        for (int64_t dx = 0; dx < rect.w; dx++) {
            int64_t v = s->cells[(rect.y + dy) * m->w + rect.x + dx];
            if (!clear || v != *clear) {
                c->idx[n] = (size_t)((at.y + dy) * m->w + at.x + dx);
                c->vals[n++] = v;
            }
        }
    }
    return commit(c, mapname, dst, m, d->cells, n, changed);
}

int gridline_@@gl_copy_rect(gridline_client *c,
                            «const char *mapname, const char *src, gridline_rect rect, const char *dst, gridline_point at»,
                            int64_t *changed) {
    c->calls++;
    return done(c, copy_cells(c, mapname, src, rect, dst, at, NULL, changed));
}

int gridline_@@gl_stamp(gridline_client *c,
                        «const char *mapname, const char *src, gridline_rect rect, const char *dst, gridline_point at, int64_t clear»,
                        int64_t *changed) {
    c->calls++;
    return done(c, copy_cells(c, mapname, src, rect, dst, at, &clear, changed));
}

int gridline_@@gl_lock(gridline_client *c, «const char *mapname, gridline_rect rect», int64_t *id) {
    c->calls++;
    if (!valid_rect(rect)) return done(c, GRIDLINE_INVALID);
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    if (!rect_inside(m, rect)) return done(c, GRIDLINE_OUT_OF_BOUNDS);
    if (m->nlocks >= GRIDLINE_LOCKS_MAX) return done(c, GRIDLINE_FULL);
    int64_t n = m->nlocks ? m->locks[m->nlocks - 1].id + 1 : 1;
    m->locks[m->nlocks++] = (gridline_lock){n, rect};
    if (id) *id = n;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_unlock(gridline_client *c, «const char *mapname, int64_t id») {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    for (int64_t k = 0; k < m->nlocks; k++) {
        if (m->locks[k].id == id) {
            memmove(&m->locks[k], &m->locks[k + 1], (size_t)(m->nlocks - k - 1) * sizeof m->locks[0]);
            m->nlocks--;
            return done(c, GRIDLINE_OK);
        }
    }
    return done(c, GRIDLINE_NOT_FOUND);
}

int gridline_@@gl_locks(gridline_client *c, «const char *mapname», gridline_lock *out, int64_t *count) {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    memcpy(out, m->locks, (size_t)m->nlocks * sizeof *out);
    if (count) *count = m->nlocks;
    return done(c, GRIDLINE_OK);
}

int gridline_@@gl_is_locked(gridline_client *c, «const char *mapname, gridline_point at», bool *locked) {
    c->calls++;
    map_t *m = NULL;
    int st = open_map(c, mapname, &m);
    if (st) return done(c, st);
    if (!has(m, at)) return done(c, GRIDLINE_OUT_OF_BOUNDS);
    bool hit = false;
    for (int64_t k = 0; k < m->nlocks; k++) {
        gridline_rect r = m->locks[k].area;
        if (at.x >= r.x && at.x < r.x + r.w && at.y >= r.y && at.y < r.y + r.h) hit = true;
    }
    if (locked) *locked = hit;
    return done(c, GRIDLINE_OK);
}
