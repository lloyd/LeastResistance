#define _POSIX_C_SOURCE 200809L

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NDIR 6
#define DEFAULT_CAPACITY 10
#define MAX_WORDS 32
#define UNDO_DEPTH 10
#define SLOT_LEN 12

static const char *const DIRECTIONS[NDIR] = {"north", "south", "east", "west", "up", "down"};

static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(1);
    }
    return p;
}

static char *xstrdup(const char *s) {
    size_t n = strlen(s) + 1;
    return memcpy(xrealloc(NULL, n), s, n);
}

/* Output is collected and written at the end. */
static char **out_lines;
static size_t nout, capout;

static void emit(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *line = xrealloc(NULL, (size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(line, (size_t)n + 1, fmt, ap);
    va_end(ap);
    if (nout == capout) {
        capout = capout ? capout * 2 : 256;
        out_lines = xrealloc(out_lines, capout * sizeof *out_lines);
    }
    out_lines[nout++] = line;
}

/* A growable string for building lines piece by piece. */
struct buf {
    char *s;
    size_t len, cap;
};

static void put(struct buf *b, const char *text) {
    size_t n = strlen(text);
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n + 1) * 2;
        b->s = xrealloc(b->s, b->cap);
    }
    memcpy(b->s + b->len, text, n + 1);
    b->len += n;
}

static int direction_index(const char *s) {
    for (int d = 0; d < NDIR; d++)
        if (strcmp(DIRECTIONS[d], s) == 0) return d;
    return -1;
}

struct room {
    char *id, *title;
    bool dark, visited;
    int points;
    int exits[NDIR];    /* room index, or -1 */
    char *keys[NDIR];   /* id of the item that unlocks the exit, or NULL */
    bool locked[NDIR];
};

/* Items refer to their place by kind and index rather than by pointer. */
enum place_kind { IN_ROOM, IN_ITEM, IN_INVENTORY };

struct item {
    char *id;
    enum place_kind kind;
    int where;
    int weight, points, fuel;
    bool container, open, fixed, light, lit, has_fuel, taken;
};

/* The strings in rooms and items belong to the world and never change. */
static struct room *rooms;
static int nrooms;
static struct item *items;
static int nitems;
static int here, capacity = DEFAULT_CAPACITY, score, moves;

/* Everything a command can change. The arrays are copies; the strings their elements
 * point to belong to the world, are never changed or freed, and so can be shared. */
struct state {
    struct room *rooms;
    struct item *items;
    int here, score, moves;
};

static void *duplicate(const void *p, size_t n) { return memcpy(xrealloc(NULL, n), p, n); }

static struct state capture(void) {
    struct state s = {duplicate(rooms, sizeof *rooms * (size_t)nrooms), duplicate(items, sizeof *items * (size_t)nitems),
                      here, score, moves};
    return s;
}

/* Copies a stored state into the game, leaving the stored one as it was. */
static void apply(const struct state *s) {
    memcpy(rooms, s->rooms, sizeof *rooms * (size_t)nrooms);
    memcpy(items, s->items, sizeof *items * (size_t)nitems);
    here = s->here;
    score = s->score;
    moves = s->moves;
}

static void release(struct state *s) {
    free(s->rooms);
    free(s->items);
}

struct slot {
    char name[SLOT_LEN + 1];
    struct state state;
};

static struct slot *slots;
static int nslots;
static struct state history[UNDO_DEPTH];
static int nhistory;

static void record(struct state s) {
    if (nhistory == UNDO_DEPTH) {
        release(&history[0]);
        memmove(history, history + 1, sizeof *history * (UNDO_DEPTH - 1));
        nhistory--;
    }
    history[nhistory++] = s;
}

static int find_room(const char *id) {
    for (int i = 0; i < nrooms; i++)
        if (strcmp(rooms[i].id, id) == 0) return i;
    return -1;
}

static int find_item(const char *id) {
    for (int i = 0; i < nitems; i++)
        if (strcmp(items[i].id, id) == 0) return i;
    return -1;
}

static int split_words(char *line, char **words) {
    int n = 0;
    for (char *w = strtok(line, " \t"); w; w = strtok(NULL, " \t")) {
        /* Keep one more word than any line uses, so overlong lines are still told apart. */
        if (n <= MAX_WORDS) words[n++] = w;
    }
    return n;
}

static void define_room(char **w, int n) {
    rooms = xrealloc(rooms, sizeof *rooms * (size_t)(nrooms + 1));
    struct room *r = &rooms[nrooms++];
    memset(r, 0, sizeof *r);
    r->id = xstrdup(w[1]);
    struct buf title = {0};
    put(&title, "");
    for (int i = 2; i < n; i++) {
        if (i > 2) put(&title, " ");
        put(&title, w[i]);
    }
    r->title = title.s;
    for (int d = 0; d < NDIR; d++) r->exits[d] = -1;
}

static void define_item(char **w, int n) {
    items = xrealloc(items, sizeof *items * (size_t)(nitems + 1));
    struct item *it = &items[nitems];
    memset(it, 0, sizeof *it);
    it->id = xstrdup(w[1]);
    int container = find_item(w[2]);
    it->kind = container >= 0 ? IN_ITEM : IN_ROOM;
    it->where = container >= 0 ? container : find_room(w[2]);
    it->weight = 1;
    it->open = true;
    for (int i = 3; i < n; i++) {
        if (strncmp(w[i], "weight=", 7) == 0) {
            it->weight = atoi(w[i] + 7);
        } else if (strncmp(w[i], "points=", 7) == 0) {
            it->points = atoi(w[i] + 7);
        } else if (strncmp(w[i], "fuel=", 5) == 0) {
            it->has_fuel = true;
            it->fuel = atoi(w[i] + 5);
        } else if (strcmp(w[i], "container") == 0) {
            it->container = true;
        } else if (strcmp(w[i], "closed") == 0) {
            it->open = false;
        } else if (strcmp(w[i], "fixed") == 0) {
            it->fixed = true;
        } else if (strcmp(w[i], "light") == 0) {
            it->light = true;
        }
    }
    nitems++;
}

static void define(char *line) {
    char *w[MAX_WORDS + 1];
    int n = split_words(line, w);
    if (n < 2) return;
    int r = find_room(w[1]);
    if (strcmp(w[0], "room") == 0) {
        define_room(w, n);
    } else if (strcmp(w[0], "dark") == 0) {
        rooms[r].dark = true;
    } else if (strcmp(w[0], "points") == 0 && n == 3) {
        rooms[r].points = atoi(w[2]);
    } else if (strcmp(w[0], "exit") == 0 && n == 4) {
        rooms[r].exits[direction_index(w[2])] = find_room(w[3]);
    } else if (strcmp(w[0], "door") == 0 && n == 4) {
        int d = direction_index(w[2]);
        rooms[r].locked[d] = true;
        /* The key may be defined after the door, so it is kept by id. */
        rooms[r].keys[d] = xstrdup(w[3]);
    } else if (strcmp(w[0], "item") == 0 && n >= 3) {
        define_item(w, n);
    } else if (strcmp(w[0], "start") == 0) {
        here = r;
    } else if (strcmp(w[0], "capacity") == 0) {
        capacity = atoi(w[1]);
    }
}

static bool directly_in(const struct item *it, enum place_kind kind, int where) {
    return it->kind == kind && (kind == IN_INVENTORY || it->where == where);
}

static int compare_ids(const void *a, const void *b) {
    return strcmp(items[*(const int *)a].id, items[*(const int *)b].id);
}

/* Fills out with the indices of the items directly in a place, in byte order of ids. */
static int contents(enum place_kind kind, int where, int *out) {
    int n = 0;
    for (int i = 0; i < nitems; i++)
        if (directly_in(&items[i], kind, where)) out[n++] = i;
    if (n > 1) qsort(out, (size_t)n, sizeof *out, compare_ids);
    return n;
}

/* Follows an item outwards; returns the outermost place and whether every container on the way is open. */
static enum place_kind outer(int i, int *where, bool *all_open) {
    *all_open = true;
    while (items[i].kind == IN_ITEM) {
        i = items[i].where;
        *all_open = *all_open && items[i].open;
    }
    *where = items[i].where;
    return items[i].kind;
}

static bool carried(int i) {
    int where;
    bool all_open;
    return outer(i, &where, &all_open) == IN_INVENTORY;
}

/* Every container around the item is open and it is with the player or in the player's room. */
static bool present(int i) {
    int where;
    bool all_open;
    enum place_kind kind = outer(i, &where, &all_open);
    return all_open && (kind == IN_INVENTORY || where == here);
}

static bool room_lit(void) {
    if (!rooms[here].dark) return true;
    for (int i = 0; i < nitems; i++)
        if (items[i].lit && present(i)) return true;
    return false;
}

static int total_weight(int i) {
    int w = items[i].weight;
    for (int j = 0; j < nitems; j++)
        if (directly_in(&items[j], IN_ITEM, i)) w += total_weight(j);
    return w;
}

static int carried_weight(void) {
    int w = 0;
    for (int i = 0; i < nitems; i++)
        if (items[i].kind == IN_INVENTORY) w += total_weight(i);
    return w;
}

static void show_all(struct buf *b, enum place_kind kind, int where);

static void show(struct buf *b, int i) {
    put(b, items[i].id);
    if (items[i].lit) put(b, "(lit)");
    if (items[i].container && items[i].open) {
        put(b, "[");
        show_all(b, IN_ITEM, i);
        put(b, "]");
    }
}

static void show_all(struct buf *b, enum place_kind kind, int where) {
    int *list = xrealloc(NULL, sizeof *list * (size_t)nitems);
    int n = contents(kind, where, list);
    for (int k = 0; k < n; k++) {
        if (k > 0) put(b, ", ");
        show(b, list[k]);
    }
    free(list);
}

/* Commands fail by returning a message; NULL means success. */
typedef const char *error;

static error reachable(const char *id, int *out) {
    int i = find_item(id);
    if (i < 0 || !present(i) || (!carried(i) && !room_lit())) return "no such item";
    *out = i;
    return NULL;
}

static error in_inventory(const char *id, int *out) {
    int i = find_item(id);
    if (i < 0 || items[i].kind != IN_INVENTORY) return "not carried";
    *out = i;
    return NULL;
}

static error container(const char *id, int *out) {
    error err = reachable(id, out);
    if (err) return err;
    return items[*out].container ? NULL : "not a container";
}

static error lamp(const char *id, int *out) {
    error err = reachable(id, out);
    if (err) return err;
    return items[*out].light ? NULL : "not a light";
}

static void look(void) {
    if (!room_lit()) {
        emit("it is dark");
        return;
    }
    const struct room *r = &rooms[here];
    struct buf exits = {0}, list = {0};
    put(&exits, "");
    for (int d = 0; d < NDIR; d++) {
        if (r->exits[d] < 0) continue;
        if (exits.len > 0) put(&exits, " ");
        put(&exits, DIRECTIONS[d]);
        if (r->locked[d]) put(&exits, "*");
    }
    put(&list, "");
    show_all(&list, IN_ROOM, here);
    emit("%s", r->title);
    emit("exits: %s", exits.len > 0 ? exits.s : "none");
    emit("items: %s", list.len > 0 ? list.s : "none");
    free(exits.s);
    free(list.s);
}

/* Each command sets *turn when a turn passes. */
static error cmd_look(char **args, bool *turn) {
    (void)args;
    *turn = false;
    look();
    return NULL;
}

static error cmd_go(char **args, bool *turn) {
    int d = direction_index(args[0]);
    if (d < 0 || rooms[here].exits[d] < 0) return "no exit";
    if (rooms[here].locked[d]) return "locked";
    here = rooms[here].exits[d];
    if (!rooms[here].visited) {
        rooms[here].visited = true;
        score += rooms[here].points;
    }
    look();
    *turn = true;
    return NULL;
}

static error cmd_take(char **args, bool *turn) {
    int i;
    error err = reachable(args[0], &i);
    if (err) return err;
    if (items[i].kind == IN_INVENTORY) return "already carried";
    if (items[i].fixed) return "fixed";
    if (!carried(i) && carried_weight() + total_weight(i) > capacity) return "too heavy";
    items[i].kind = IN_INVENTORY;
    if (!items[i].taken) {
        items[i].taken = true;
        score += items[i].points;
    }
    emit("taken %s", items[i].id);
    *turn = true;
    return NULL;
}

static error cmd_drop(char **args, bool *turn) {
    int *list = xrealloc(NULL, sizeof *list * (size_t)nitems);
    int n = 1;
    error err = NULL;
    if (strcmp(args[0], "all") == 0) {
        n = contents(IN_INVENTORY, 0, list);
        if (n == 0) err = "not carried";
    } else {
        err = in_inventory(args[0], &list[0]);
    }
    for (int k = 0; !err && k < n; k++) {
        items[list[k]].kind = IN_ROOM;
        items[list[k]].where = here;
        emit("dropped %s", items[list[k]].id);
    }
    free(list);
    *turn = !err;
    return err;
}

static error cmd_examine(char **args, bool *turn) {
    int i;
    error err = reachable(args[0], &i);
    *turn = false;
    if (err) return err;
    const struct item *it = &items[i];
    char fuel[24] = "";
    if (it->has_fuel) snprintf(fuel, sizeof fuel, " fuel=%d", it->fuel);
    emit("%s weight=%d%s%s%s%s", it->id, total_weight(i), it->container ? (it->open ? " open" : " closed") : "",
         it->light ? (it->lit ? " lit" : " unlit") : "", fuel, it->fixed ? " fixed" : "");
    return NULL;
}

static error cmd_put(char **args, bool *turn) {
    int i, c;
    error err;
    if (strcmp(args[1], "in") != 0) return "unknown command";
    if ((err = in_inventory(args[0], &i)) || (err = container(args[2], &c))) return err;
    if (!items[c].open) return "closed";
    for (int k = c;; k = items[k].where) {
        if (k == i) return "impossible";
        if (items[k].kind != IN_ITEM) break;
    }
    items[i].kind = IN_ITEM;
    items[i].where = c;
    emit("done");
    *turn = true;
    return NULL;
}

static error set_open(const char *id, bool open, bool *turn) {
    int c;
    error err = container(id, &c);
    if (err) return err;
    if (items[c].open == open) return open ? "already open" : "already closed";
    items[c].open = open;
    emit("%s %s", open ? "opened" : "closed", items[c].id);
    *turn = true;
    return NULL;
}

static error cmd_open(char **args, bool *turn) { return set_open(args[0], true, turn); }

static error cmd_close(char **args, bool *turn) { return set_open(args[0], false, turn); }

static error cmd_unlock(char **args, bool *turn) {
    int d = direction_index(args[0]);
    if (d < 0 || rooms[here].exits[d] < 0) return "no exit";
    if (!rooms[here].locked[d]) return "not locked";
    int key = find_item(rooms[here].keys[d]);
    if (key < 0 || !carried(key)) return "no key";
    rooms[here].locked[d] = false;
    emit("unlocked %s", DIRECTIONS[d]);
    *turn = true;
    return NULL;
}

static error cmd_light(char **args, bool *turn) {
    int i;
    error err = lamp(args[0], &i);
    if (err) return err;
    if (items[i].lit) return "already lit";
    if (items[i].has_fuel && items[i].fuel == 0) return "no fuel";
    items[i].lit = true;
    emit("lit %s", items[i].id);
    *turn = true;
    return NULL;
}

static error cmd_extinguish(char **args, bool *turn) {
    int i;
    error err = lamp(args[0], &i);
    if (err) return err;
    if (!items[i].lit) return "not lit";
    items[i].lit = false;
    emit("extinguished %s", items[i].id);
    *turn = true;
    return NULL;
}

static error cmd_wait(char **args, bool *turn) {
    (void)args;
    emit("time passes");
    *turn = true;
    return NULL;
}

static error cmd_inventory(char **args, bool *turn) {
    (void)args;
    struct buf list = {0};
    put(&list, "");
    show_all(&list, IN_INVENTORY, 0);
    emit("carrying: %s weight=%d/%d", list.len > 0 ? list.s : "nothing", carried_weight(), capacity);
    free(list.s);
    *turn = false;
    return NULL;
}

static error cmd_score(char **args, bool *turn) {
    (void)args;
    emit("score %d moves %d", score, moves);
    *turn = false;
    return NULL;
}

static bool valid_slot(const char *s) {
    size_t n = strlen(s);
    if (n == 0 || n > SLOT_LEN) return false;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9'))) return false;
    return true;
}

static struct slot *find_slot(const char *name) {
    for (int i = 0; i < nslots; i++)
        if (strcmp(slots[i].name, name) == 0) return &slots[i];
    return NULL;
}

static error cmd_save(char **args, bool *turn) {
    *turn = false;
    if (!valid_slot(args[0])) return "unknown command";
    struct slot *slot = find_slot(args[0]);
    if (slot) {
        release(&slot->state);
    } else {
        slots = xrealloc(slots, sizeof *slots * (size_t)(nslots + 1));
        slot = &slots[nslots++];
        snprintf(slot->name, sizeof slot->name, "%s", args[0]);
    }
    slot->state = capture();
    emit("saved %s", args[0]);
    return NULL;
}

static error cmd_restore(char **args, bool *turn) {
    *turn = false;
    if (!valid_slot(args[0])) return "unknown command";
    const struct slot *slot = find_slot(args[0]);
    if (!slot) return "no such save";
    record(capture());
    apply(&slot->state);
    emit("restored %s", args[0]);
    look();
    return NULL;
}

static error cmd_undo(char **args, bool *turn) {
    (void)args;
    *turn = false;
    if (nhistory == 0) return "nothing to undo";
    struct state *previous = &history[--nhistory];
    apply(previous);
    release(previous);
    emit("undone");
    look();
    return NULL;
}

static int compare_slots(const void *a, const void *b) {
    return strcmp(((const struct slot *)a)->name, ((const struct slot *)b)->name);
}

static error cmd_saves(char **args, bool *turn) {
    (void)args;
    *turn = false;
    struct buf list = {0};
    char entry[SLOT_LEN + 24];
    put(&list, "");
    if (nslots > 1) qsort(slots, (size_t)nslots, sizeof *slots, compare_slots);
    for (int i = 0; i < nslots; i++) {
        snprintf(entry, sizeof entry, "%s%s(%d)", i > 0 ? ", " : "", slots[i].name, slots[i].state.moves);
        put(&list, entry);
    }
    emit("saves: %s", nslots > 0 ? list.s : "none");
    free(list.s);
    return NULL;
}

struct command {
    const char *name;
    int arity;
    error (*run)(char **args, bool *turn);
};

static const struct command COMMANDS[] = {
    {"look", 0, cmd_look},     {"go", 1, cmd_go},           {"take", 1, cmd_take},
    {"drop", 1, cmd_drop},     {"examine", 1, cmd_examine}, {"put", 3, cmd_put},
    {"open", 1, cmd_open},     {"close", 1, cmd_close},     {"unlock", 1, cmd_unlock},
    {"light", 1, cmd_light},   {"extinguish", 1, cmd_extinguish},
    {"wait", 0, cmd_wait},     {"inventory", 0, cmd_inventory},
    {"score", 0, cmd_score},   {"save", 1, cmd_save},       {"restore", 1, cmd_restore},
    {"undo", 0, cmd_undo},     {"saves", 0, cmd_saves},
};

/* These manage saves and history themselves rather than being recorded for undo. */
static bool undoable(const char *name) {
    return strcmp(name, "save") != 0 && strcmp(name, "restore") != 0 && strcmp(name, "undo") != 0 &&
           strcmp(name, "saves") != 0;
}

static void pass_turn(void) {
    int n = nitems;
    int *order = xrealloc(NULL, sizeof *order * (size_t)n);
    moves++;
    for (int i = 0; i < n; i++) order[i] = i;
    if (n > 1) qsort(order, (size_t)n, sizeof *order, compare_ids);
    for (int k = 0; k < n; k++) {
        struct item *it = &items[order[k]];
        if (!it->lit || !it->has_fuel) continue;
        if (--it->fuel == 0) {
            it->lit = false;
            emit("%s goes out", it->id);
        }
    }
    free(order);
}

static void play(char *line) {
    char *w[MAX_WORDS + 1];
    char go[] = "go";
    int n = split_words(line, w);
    if (n == 0) return;
    if (n == 1 && direction_index(w[0]) >= 0) {
        w[1] = w[0];
        w[0] = go;
        n = 2;
    }
    error err = "unknown command";
    bool turn = false, recorded = false;
    struct state before = {0};
    for (size_t k = 0; k < sizeof COMMANDS / sizeof COMMANDS[0]; k++) {
        if (strcmp(COMMANDS[k].name, w[0]) == 0) {
            if (COMMANDS[k].arity == n - 1) {
                if (undoable(w[0])) {
                    before = capture();
                    recorded = true;
                }
                err = COMMANDS[k].run(w + 1, &turn);
            }
            break;
        }
    }
    if (!err && turn) {
        record(before);
        pass_turn();
    } else {
        if (err) emit("error: %s", err);
        if (recorded) release(&before);
    }
}

int main(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    bool playing = false;
    while ((len = getline(&line, &cap, stdin)) >= 0) {
        if (len > 0 && line[len - 1] == '\n') line[len - 1] = '\0';
        if (!playing && strcmp(line, "%%") == 0) {
            playing = true;
            rooms[here].visited = true;
        } else if (playing) {
            play(line);
        } else {
            define(line);
        }
    }
    free(line);
    emit("final score %d moves %d", score, moves);
    for (size_t i = 0; i < nout; i++) {
        fputs(out_lines[i], stdout);
        fputc('\n', stdout);
    }
    return 0;
}
