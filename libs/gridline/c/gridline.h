/* gridline: named maps of integer layers. See gridline.md. */
#ifndef GRIDLINE_H
#define GRIDLINE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    GRIDLINE_OK = 0,
    GRIDLINE_INVALID = 1,
    GRIDLINE_NOT_FOUND = 2,
    GRIDLINE_CONFLICT = 3,
    GRIDLINE_OUT_OF_BOUNDS = 4,
    GRIDLINE_BUSY = 5,
    GRIDLINE_LOCKED = 6,
    GRIDLINE_UNREACHABLE = 7,
    GRIDLINE_FULL = 8,
};

/* Names are at most 16 bytes; a map is at most 64 by 64 cells. */
#define GRIDLINE_NAME_MAX 16
#define GRIDLINE_DIM_MAX 64
#define GRIDLINE_MAPS_MAX 16
#define GRIDLINE_LAYERS_MAX 16
#define GRIDLINE_LOCKS_MAX 64
/* The most points in a polyline, and the most cells one may trace to. */
#define GRIDLINE_LINE_MAX 4096

typedef struct gridline_client gridline_client;

/* A cell: x is its column, y its row. */
typedef struct {
    int64_t x, y;
} gridline_point;

/* The cells from column x to x + w - 1 and row y to y + h - 1. */
typedef struct {
    int64_t x, y, w, h;
} gridline_rect;

/* len points in pts[0] to pts[len - 1]. */
typedef struct {
    int64_t len;
    gridline_point pts[GRIDLINE_LINE_MAX];
} gridline_polyline;

typedef struct {
    int64_t id;
    gridline_rect area;
} gridline_lock;

typedef char gridline_name[GRIDLINE_NAME_MAX + 1];

/* Loads the store. Not counted as a call. Never NULL. */
gridline_client *gridline_connect(void);
void gridline_disconnect(gridline_client *c);

/* Every function returns a status. Results go to the pointers after the
   inputs; a NULL pointer for a single value skips it, while list outputs
   must be arrays of the size given. */

/* Creates a map with no layers and no locks. */
int gridline_@@gl_create_map(gridline_client *c, «const char *mapname, int64_t width, int64_t height»);
/* Deletes a map with its layers and locks. */
int gridline_@@gl_drop_map(gridline_client *c, «const char *mapname»);
/* The names of all maps, ascending, into out (GRIDLINE_MAPS_MAX names); how many to *count. */
int gridline_@@gl_maps(gridline_client *c, gridline_name *out, int64_t *count);
/* The rect of the whole map. */
int gridline_@@gl_extent(gridline_client *c, «const char *mapname», gridline_rect *out);
/* Adds a layer with every cell set to fill. */
int gridline_@@gl_add_layer(gridline_client *c, «const char *mapname, const char *layer, int64_t fill»);
/* Deletes a layer. */
int gridline_@@gl_drop_layer(gridline_client *c, «const char *mapname, const char *layer»);
/* The map's layer names, ascending, into out (GRIDLINE_LAYERS_MAX names); how many to *count. */
int gridline_@@gl_layers(gridline_client *c, «const char *mapname», gridline_name *out, int64_t *count);
/* Whether the map has the layer. */
int gridline_@@gl_has_layer(gridline_client *c, «const char *mapname, const char *layer», bool *found);
/* Renames a layer. */
int gridline_@@gl_rename_layer(gridline_client *c, «const char *mapname, const char *layer, const char *newname»);
/* Adds a layer newname holding a copy of layer. */
int gridline_@@gl_clone_layer(gridline_client *c, «const char *mapname, const char *layer, const char *newname»);

/* The value of one cell. */
int gridline_@@gl_get(gridline_client *c, «const char *mapname, const char *layer, gridline_point at», int64_t *value);
/* The values of row y into out (GRIDLINE_DIM_MAX values); the width to *count. */
int gridline_@@gl_read_row(gridline_client *c, «const char *mapname, const char *layer, int64_t y», int64_t *out,
                           int64_t *count);
/* The values of a rect's cells, row by row, into out, which holds rect.w * rect.h values. */
int gridline_@@gl_read_rect(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *out);
/* The values of a polyline's cells into out (GRIDLINE_LINE_MAX values); how many to *count. */
int gridline_@@gl_read_line(gridline_client *c, «const char *mapname, const char *layer, const gridline_polyline *line»,
                            int64_t *out, int64_t *count);
/* The sum of a rect's values. */
int gridline_@@gl_sum(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *sum);
/* The smallest and the largest of a rect's values. */
int gridline_@@gl_extrema(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect», int64_t *min,
                          int64_t *max);
/* How many of a rect's cells hold value. */
int gridline_@@gl_count(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t value»,
                        int64_t *count);
/* The first cell holding value at or after start, row by row. */
int gridline_@@gl_find(gridline_client *c, «const char *mapname, const char *layer, int64_t value, gridline_point start»,
                       gridline_point *out);

/* The number of cells in the seed's region. */
int gridline_@@gl_region_size(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed»,
                              int64_t *size);
/* The smallest rect holding the seed's region. */
int gridline_@@gl_region_bounds(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed»,
                                gridline_rect *out);
/* The smallest rect holding every cell whose value is value. */
int gridline_@@gl_bounds(gridline_client *c, «const char *mapname, const char *layer, int64_t value», gridline_rect *out);

/* The cells of the line from origin to target. */
int gridline_@@gl_trace(gridline_client *c, «gridline_point origin, gridline_point target», gridline_polyline *out);
/* The distance between two points: metric "manhattan", "chebyshev" or "euclid2". */
int gridline_@@gl_distance(gridline_client *c, «gridline_point a, gridline_point b, const char *metric», int64_t *out);
/* The first cell after origin, up to target, whose value is at least opaque. */
int gridline_@@gl_first_hit(gridline_client *c,
                            «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t opaque»,
                            gridline_point *out);

/* The sum of a polyline's values without its first cell. */
int gridline_@@gl_path_cost(gridline_client *c, «const char *mapname, const char *layer, const gridline_polyline *line»,
                            int64_t *cost);
/* The fewest steps of a path from origin to target. */
int gridline_@@gl_steps(gridline_client *c,
                        «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t wall»,
                        int64_t *steps);
/* A pinned path with the fewest steps: every cell from origin to target. */
int gridline_@@gl_route(gridline_client *c,
                        «const char *mapname, const char *layer, gridline_point origin, gridline_point target, int64_t wall»,
                        gridline_polyline *out);

/* Writes return how many cells changed value through *changed. */

/* Writes one cell; the value it held before goes to *previous. */
int gridline_@@gl_set(gridline_client *c, «const char *mapname, const char *layer, gridline_point at, int64_t value»,
                      int64_t *previous);
/* Sets every cell of the rect to value. */
int gridline_@@gl_fill_rect(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t value»,
                            int64_t *changed);
/* Sets every cell of a polyline to value. */
int gridline_@@gl_fill_line(gridline_client *c,
                            «const char *mapname, const char *layer, const gridline_polyline *line, int64_t value»,
                            int64_t *changed);
/* Sets every cell of the seed's region to value. */
int gridline_@@gl_flood(gridline_client *c, «const char *mapname, const char *layer, gridline_point seed, int64_t value»,
                        int64_t *changed);
/* Sets the cells of the rect that hold was to now. */
int gridline_@@gl_replace(gridline_client *c,
                          «const char *mapname, const char *layer, gridline_rect rect, int64_t was, int64_t now»,
                          int64_t *changed);
/* Adds delta to every cell of the rect. */
int gridline_@@gl_shift(gridline_client *c, «const char *mapname, const char *layer, gridline_rect rect, int64_t delta»,
                        int64_t *changed);
/* Sets the rect's cells, row by row, to values, which holds rect.w * rect.h values. */
int gridline_@@gl_write_rect(gridline_client *c,
                             «const char *mapname, const char *layer, gridline_rect rect, const int64_t *values»,
                             int64_t *changed);
/* Copies a rect of layer src to the same-sized rect at `at` on layer dst. */
int gridline_@@gl_copy_rect(gridline_client *c,
                            «const char *mapname, const char *src, gridline_rect rect, const char *dst, gridline_point at»,
                            int64_t *changed);
/* As copying, but only the cells whose source value is not clear. */
int gridline_@@gl_stamp(gridline_client *c,
                        «const char *mapname, const char *src, gridline_rect rect, const char *dst, gridline_point at, int64_t clear»,
                        int64_t *changed);

/* Locks a rect; its number goes to *id. */
int gridline_@@gl_lock(gridline_client *c, «const char *mapname, gridline_rect rect», int64_t *id);
/* Removes a lock. */
int gridline_@@gl_unlock(gridline_client *c, «const char *mapname, int64_t id»);
/* The map's locks, ascending by number, into out (GRIDLINE_LOCKS_MAX locks); how many to *count. */
int gridline_@@gl_locks(gridline_client *c, «const char *mapname», gridline_lock *out, int64_t *count);
/* Whether any lock holds the cell. */
int gridline_@@gl_is_locked(gridline_client *c, «const char *mapname, gridline_point at», bool *locked);

#endif
