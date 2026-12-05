#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ERR_LEN 200

enum status { OK = 0, FAIL = 1 };

/* Every fallible function writes its message here and returns FAIL. */
static char err_msg[ERR_LEN];

static enum status fail(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err_msg, sizeof err_msg, fmt, ap);
    va_end(ap);
    return FAIL;
}

static void *xmalloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) {
        perror("malloc");
        exit(1);
    }
    return p;
}

static void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) {
        perror("realloc");
        exit(1);
    }
    return p;
}

static char *xstrndup(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static char *xstrdup(const char *s) { return xstrndup(s, strlen(s)); }

/* A growable string. */
struct buf {
    char *data;
    size_t len, cap;
};

static void buf_putn(struct buf *b, const char *s, size_t n) {
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n + 1) * 2;
        b->data = xrealloc(b->data, b->cap);
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

static void buf_puts(struct buf *b, const char *s) { buf_putn(b, s, strlen(s)); }

static bool is_ws(char c) { return c == ' ' || c == '\t'; }

/* Trims in place by moving the end; returns the new start. */
static char *trim(char *s) {
    while (is_ws(*s)) s++;
    size_t n = strlen(s);
    while (n > 0 && is_ws(s[n - 1])) s[--n] = '\0';
    return s;
}

static bool is_name_n(const char *s, size_t n) {
    if (n == 0 || s[0] < 'a' || s[0] > 'z') return false;
    for (size_t i = 1; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

static bool is_name(const char *s) { return is_name_n(s, strlen(s)); }

enum kind { KIND_INT, KIND_BOOL, KIND_STRING, KIND_LIST };
static const char *const KIND_NAMES[] = {"int", "bool", "string", "list"};

/* Literal text (key == NULL), or a ${...} reference; section == NULL names a
 * key of the section the value is expanded for. */
struct part {
    char *text;
    char *section;
    char *key;
};

struct value {
    enum kind kind;
    long long num;
    bool flag;
    struct part *parts;
    int nparts;
    struct value *items;
    int nitems;
};

static void free_value(struct value *v) {
    for (int i = 0; i < v->nparts; i++) {
        free(v->parts[i].text);
        free(v->parts[i].section);
        free(v->parts[i].key);
    }
    free(v->parts);
    for (int i = 0; i < v->nitems; i++) free_value(&v->items[i]);
    free(v->items);
    memset(v, 0, sizeof *v);
}

static void add_part(struct value *v, struct part p) {
    v->parts = xrealloc(v->parts, sizeof *v->parts * (size_t)(v->nparts + 1));
    v->parts[v->nparts++] = p;
}

static void flush_text(struct value *v, struct buf *b) {
    if (b->len == 0) return;
    add_part(v, (struct part){xstrndup(b->data, b->len), NULL, NULL});
    b->len = 0;
}

static enum status parse_parts(const char *text, size_t n, bool escapes, struct value *out) {
    struct buf b = {0};
    out->kind = KIND_STRING;
    for (size_t i = 0; i < n;) {
        char c = text[i];
        if (escapes && c == '\\') {
            char e = i + 1 < n ? text[i + 1] : '\0';
            if (e == 't') e = '\t';
            else if (e != '"' && e != '\\' && e != '$') {
                free(b.data);
                return fail("bad escape");
            }
            buf_putn(&b, &e, 1);
            i += 2;
        } else if (c == '$' && i + 1 < n && text[i + 1] == '{') {
            const char *end = memchr(text + i, '}', n - i);
            if (!end) {
                free(b.data);
                return fail("bad reference");
            }
            const char *inner = text + i + 2;
            size_t len = (size_t)(end - inner);
            const char *dot = memchr(inner, '.', len);
            struct part p = {NULL, NULL, NULL};
            if (is_name_n(inner, len)) {
                p.key = xstrndup(inner, len);
            } else if (dot && is_name_n(inner, (size_t)(dot - inner)) &&
                       is_name_n(dot + 1, (size_t)(end - dot - 1))) {
                p.section = xstrndup(inner, (size_t)(dot - inner));
                p.key = xstrndup(dot + 1, (size_t)(end - dot - 1));
            } else {
                free(b.data);
                return fail("bad reference");
            }
            flush_text(out, &b);
            add_part(out, p);
            i = (size_t)(end - text) + 1;
        } else {
            buf_putn(&b, &c, 1);
            i++;
        }
    }
    flush_text(out, &b);
    free(b.data);
    return OK;
}

/* Finds the closing quote of the string starting at text[start]. */
static enum status scan_quoted(const char *text, size_t start, size_t *close) {
    size_t n = strlen(text);
    for (size_t i = start + 1; i < n; i++) {
        if (text[i] == '\\') i++;
        else if (text[i] == '"') {
            *close = i;
            return OK;
        }
    }
    return fail("unterminated string");
}

/* Sets *found to false when the text is not a scalar at all. */
static enum status parse_scalar(const char *text, size_t n, struct value *out, bool *found) {
    *found = true;
    memset(out, 0, sizeof *out);
    if ((n == 4 && strncmp(text, "true", 4) == 0) || (n == 5 && strncmp(text, "false", 5) == 0)) {
        out->kind = KIND_BOOL;
        out->flag = n == 4;
        return OK;
    }
    size_t i = n > 0 && text[0] == '-' ? 1 : 0;
    if (i == n) {
        *found = false;
        return OK;
    }
    for (size_t j = i; j < n; j++) {
        if (text[j] < '0' || text[j] > '9') {
            *found = false;
            return OK;
        }
    }
    char *copy = xstrndup(text, n);
    errno = 0;
    long long v = strtoll(copy, NULL, 10);
    free(copy);
    if (errno == ERANGE) return fail("integer out of range");
    out->kind = KIND_INT;
    out->num = v;
    return OK;
}

static size_t skip_ws(const char *s, size_t i) {
    while (is_ws(s[i])) i++;
    return i;
}

static void add_item(struct value *list, struct value item) {
    list->items = xrealloc(list->items, sizeof *list->items * (size_t)(list->nitems + 1));
    list->items[list->nitems++] = item;
}

static enum status parse_list(const char *text, struct value *out) {
    memset(out, 0, sizeof *out);
    out->kind = KIND_LIST;
    size_t i = 1;
    for (;;) {
        i = skip_ws(text, i);
        if (out->nitems == 0 && text[i] == ']') {
            i++;
            break;
        }
        struct value item = {0};
        if (text[i] == '"') {
            size_t close = 0;
            if (scan_quoted(text, i, &close) != OK || parse_parts(text + i + 1, close - i - 1, true, &item) != OK) {
                free_value(&item);
                free_value(out);
                return FAIL;
            }
            i = close + 1;
        } else {
            size_t end = i + strcspn(text + i, ",]");
            size_t a = i, b = end;
            while (a < b && is_ws(text[a])) a++;
            while (b > a && is_ws(text[b - 1])) b--;
            bool found;
            if (parse_scalar(text + a, b - a, &item, &found) != OK) {
                free_value(out);
                return FAIL;
            }
            if (!found) {
                free_value(out);
                return fail("bad list");
            }
            i = end;
        }
        add_item(out, item);
        i = skip_ws(text, i);
        if (text[i] == ',') {
            i++;
            continue;
        }
        if (text[i] == ']') {
            i++;
            break;
        }
        free_value(out);
        return fail("bad list");
    }
    if (text[skip_ws(text, i)] != '\0') {
        free_value(out);
        return fail("bad list");
    }
    return OK;
}

/* text is already trimmed. */
static enum status parse_value(const char *text, struct value *out) {
    memset(out, 0, sizeof *out);
    size_t n = strlen(text);
    if (n == 0) return fail("missing value");
    bool found;
    if (parse_scalar(text, n, out, &found) != OK) return FAIL;
    if (found) return OK;
    if (text[0] == '"') {
        size_t close = 0;
        if (scan_quoted(text, 0, &close) != OK) return FAIL;
        if (text[skip_ws(text, close + 1)] != '\0') return fail("trailing text");
        if (parse_parts(text + 1, close - 1, true, out) != OK) {
            free_value(out);
            return FAIL;
        }
        return OK;
    }
    if (text[0] == '[') return parse_list(text, out);
    if (parse_parts(text, n, false, out) != OK) {
        free_value(out);
        return FAIL;
    }
    return OK;
}

struct entry {
    char *key;
    struct value value;
};

/* Parents are indexes into the config's section array, which moves as it grows. */
struct section {
    char *name;
    int *parents;
    int nparents;
    struct entry *entries;
    int nentries;
};

struct config {
    struct section *sections;
    int nsections;
};

static struct section *find_section(struct config *c, const char *name) {
    for (int i = 0; i < c->nsections; i++)
        if (strcmp(c->sections[i].name, name) == 0) return &c->sections[i];
    return NULL;
}

static struct entry *own_entry(struct section *s, const char *key) {
    for (int i = 0; i < s->nentries; i++)
        if (strcmp(s->entries[i].key, key) == 0) return &s->entries[i];
    return NULL;
}

static void visit(struct config *c, int index, int *order, int *count) {
    for (int i = 0; i < *count; i++)
        if (order[i] == index) return;
    order[(*count)++] = index;
    struct section *s = &c->sections[index];
    for (int i = 0; i < s->nparents; i++) visit(c, s->parents[i], order, count);
}

/* The section, then each parent's lineage in turn, each section once, as
 * indexes into the section array; the array is the caller's. */
static int *lineage(struct config *c, struct section *s, int *count) {
    int *order = xmalloc(sizeof *order * (size_t)c->nsections);
    *count = 0;
    visit(c, (int)(s - c->sections), order, count);
    return order;
}

/* The section of s's lineage that holds key, or NULL. */
static struct section *find_owner(struct config *c, struct section *s, const char *key) {
    int n;
    int *order = lineage(c, s, &n);
    struct section *owner = NULL;
    for (int i = 0; i < n && !owner; i++)
        if (own_entry(&c->sections[order[i]], key)) owner = &c->sections[order[i]];
    free(order);
    return owner;
}

/* The value of key as seen from s, or NULL. */
static struct value *lookup(struct config *c, struct section *s, const char *key) {
    struct section *owner = find_owner(c, s, key);
    return owner ? &own_entry(owner, key)->value : NULL;
}

static int compare_strings(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The sorted keys of s and its lineage, each once; the array is the
 * caller's, the strings are not. */
static char **section_keys(struct config *c, struct section *s, int *count) {
    int n, total = 0;
    int *order = lineage(c, s, &n);
    for (int i = 0; i < n; i++) total += c->sections[order[i]].nentries;
    char **keys = xmalloc(sizeof *keys * (size_t)total);
    total = 0;
    for (int i = 0; i < n; i++) {
        struct section *l = &c->sections[order[i]];
        for (int j = 0; j < l->nentries; j++) keys[total++] = l->entries[j].key;
    }
    free(order);
    qsort(keys, (size_t)total, sizeof *keys, compare_strings);
    int unique = 0;
    for (int i = 0; i < total; i++)
        if (unique == 0 || strcmp(keys[unique - 1], keys[i]) != 0) keys[unique++] = keys[i];
    *count = unique;
    return keys;
}

static void store(struct section *s, const char *key, struct value v) {
    struct entry *e = own_entry(s, key);
    if (e) {
        free_value(&e->value);
        e->value = v;
        return;
    }
    s->entries = xrealloc(s->entries, sizeof *s->entries * (size_t)(s->nentries + 1));
    s->entries[s->nentries++] = (struct entry){xstrdup(key), v};
}

static void free_config(struct config *c) {
    for (int i = 0; i < c->nsections; i++) {
        struct section *s = &c->sections[i];
        for (int j = 0; j < s->nentries; j++) {
            free(s->entries[j].key);
            free_value(&s->entries[j].value);
        }
        free(s->entries);
        free(s->parents);
        free(s->name);
    }
    free(c->sections);
}

static enum status header(struct config *c, char *line, struct section **current) {
    size_t n = strlen(line);
    if (line[n - 1] != ']') return fail("bad section header");
    line[n - 1] = '\0';
    char *colon = strchr(line, ':');
    if (colon) *colon = '\0';
    char *name = trim(line + 1);
    char *names[256];
    int nnames = 0;
    if (colon) {
        for (char *p = colon + 1;; p++) {
            char *comma = strchr(p, ',');
            if (comma) *comma = '\0';
            if (nnames == 256) return fail("bad section header");
            names[nnames++] = trim(p);
            if (!is_name(names[nnames - 1])) return fail("bad section header");
            if (!comma) break;
            p = comma;
        }
    }
    if (!is_name(name)) return fail("bad section header");
    struct section *s = find_section(c, name);
    if (s && colon) return fail("parents redeclared");
    int parents[256];
    for (int i = 0; i < nnames; i++) {
        for (int j = 0; j < i; j++)
            if (strcmp(names[i], names[j]) == 0) return fail("duplicate parent %s", names[i]);
        struct section *p = find_section(c, names[i]);
        if (!p) return fail("unknown parent %s", names[i]);
        parents[i] = (int)(p - c->sections);
    }
    if (!s) {
        c->sections = xrealloc(c->sections, sizeof *c->sections * (size_t)(c->nsections + 1));
        s = &c->sections[c->nsections++];
        *s = (struct section){xstrdup(name), NULL, nnames, NULL, 0};
        if (nnames > 0) {
            s->parents = xmalloc(sizeof *s->parents * (size_t)nnames);
            memcpy(s->parents, parents, sizeof *parents * (size_t)nnames);
        }
    }
    *current = s;
    return OK;
}

static enum status entry(struct section *current, char *line) {
    char *eq = strchr(line, '=');
    if (!eq) return fail("missing =");
    *eq = '\0';
    char *key = trim(line);
    if (!is_name(key)) return fail("bad key");
    if (!current) return fail("key outside section");
    struct value v;
    if (parse_value(trim(eq + 1), &v) != OK) return FAIL;
    if (own_entry(current, key)) {
        free_value(&v);
        return fail("duplicate key %s", key);
    }
    store(current, key, v);
    return OK;
}

static enum status parse_config(struct config *c, char **lines, int nlines) {
    struct section *current = NULL;
    for (int i = 0; i < nlines; i++) {
        char *line = trim(lines[i]);
        enum status st = OK;
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') {
            st = header(c, line, &current);
        } else {
            st = entry(current, line);
        }
        if (st != OK) {
            char msg[ERR_LEN];
            snprintf(msg, sizeof msg, "%s", err_msg);
            return fail("line %d: %s", i + 1, msg);
        }
    }
    return OK;
}

/* Expansion keeps the active section.key pairs to detect cycles. A bare
 * reference resolves in the section the value is expanded for, which for an
 * inherited value is not the one holding it. */
struct expander {
    struct config *config;
    char **active;
    int nactive;
};

static enum status display(struct expander *e, const struct value *v, const char *context, bool quote,
                           struct buf *out);

static enum status resolve(struct expander *e, const struct part *p, const char *context, struct buf *out) {
    const char *sec = p->section ? p->section : context;
    struct section *s = find_section(e->config, sec);
    struct value *v = s ? lookup(e->config, s, p->key) : NULL;
    if (!v) return fail("undefined reference %s.%s", sec, p->key);
    struct buf pair = {0};
    buf_puts(&pair, sec);
    buf_puts(&pair, ".");
    buf_puts(&pair, p->key);
    for (int i = 0; i < e->nactive; i++) {
        if (strcmp(e->active[i], pair.data) == 0) {
            fail("reference cycle at %s", pair.data);
            free(pair.data);
            return FAIL;
        }
    }
    e->active = xrealloc(e->active, sizeof *e->active * (size_t)(e->nactive + 1));
    e->active[e->nactive++] = pair.data;
    enum status st = display(e, v, s->name, false, out);
    free(e->active[--e->nactive]);
    return st;
}

static enum status display(struct expander *e, const struct value *v, const char *context, bool quote,
                           struct buf *out) {
    char num[32];
    switch (v->kind) {
    case KIND_INT:
        snprintf(num, sizeof num, "%lld", v->num);
        buf_puts(out, num);
        return OK;
    case KIND_BOOL:
        buf_puts(out, v->flag ? "true" : "false");
        return OK;
    case KIND_STRING:
        if (quote) buf_puts(out, "\"");
        for (int i = 0; i < v->nparts; i++) {
            const struct part *p = &v->parts[i];
            if (!p->key) buf_puts(out, p->text);
            else if (resolve(e, p, context, out) != OK) return FAIL;
        }
        if (quote) buf_puts(out, "\"");
        return OK;
    case KIND_LIST:
        buf_puts(out, "[");
        for (int i = 0; i < v->nitems; i++) {
            if (i > 0) buf_puts(out, ", ");
            if (display(e, &v->items[i], context, true, out) != OK) return FAIL;
        }
        buf_puts(out, "]");
        return OK;
    }
    return OK;
}

/* Expands the value of sec.key into a new string, or returns NULL with err_msg set. */
static char *expand(struct config *c, const char *sec, const char *key, const struct value *v) {
    struct expander e = {c, NULL, 0};
    struct buf out = {0};
    struct buf pair = {0};
    buf_puts(&pair, sec);
    buf_puts(&pair, ".");
    buf_puts(&pair, key);
    e.active = xmalloc(sizeof *e.active);
    e.active[e.nactive++] = pair.data;
    enum status st = display(&e, v, sec, false, &out);
    while (e.nactive > 0) free(e.active[--e.nactive]);
    free(e.active);
    if (st != OK) {
        free(out.data);
        return NULL;
    }
    buf_puts(&out, "");
    return out.data;
}

static enum status split_path(const char *path, char *sec, char *key, size_t size) {
    const char *dot = strchr(path, '.');
    if (!dot || strlen(path) >= size || !is_name_n(path, (size_t)(dot - path)) || !is_name(dot + 1))
        return fail("bad query");
    memcpy(sec, path, (size_t)(dot - path));
    sec[dot - path] = '\0';
    memcpy(key, dot + 1, strlen(dot + 1) + 1);
    return OK;
}

static struct section *need_section(struct config *c, const char *name) {
    struct section *s = find_section(c, name);
    if (!s) fail("no section %s", name);
    return s;
}

static void print_error(void) { printf("error: %s\n", err_msg); }

static void query_set(struct config *c, char *line) {
    char *rest = line + 3;
    while (is_ws(*rest)) rest++;
    size_t cut = strcspn(rest, " \t");
    if (rest[cut] == '\0') {
        fail("bad query");
        print_error();
        return;
    }
    rest[cut] = '\0';
    char *text = trim(rest + cut + 1);
    char sec[256], key[256];
    struct section *s;
    struct value v;
    if (split_path(rest, sec, key, sizeof sec) != OK || !(s = need_section(c, sec)) || parse_value(text, &v) != OK) {
        print_error();
        return;
    }
    store(s, key, v);
    printf("ok\n");
}

static void dump(struct config *c, struct section *s) {
    int n;
    char **keys = section_keys(c, s, &n);
    printf("[%s]\n", s->name);
    for (int i = 0; i < n; i++) {
        char *text = expand(c, s->name, keys[i], lookup(c, s, keys[i]));
        if (text) printf("%s = %s\n", keys[i], text);
        else printf("%s ! %s\n", keys[i], err_msg);
        free(text);
    }
    free(keys);
}

static void sum(const struct value *v) {
    if (v->kind == KIND_INT) {
        printf("%lld\n", v->num);
        return;
    }
    if (v->kind != KIND_LIST) {
        printf("error: not numeric\n");
        return;
    }
    for (int i = 0; i < v->nitems; i++) {
        if (v->items[i].kind != KIND_INT) {
            printf("error: not numeric\n");
            return;
        }
    }
    long long total = 0;
    for (int i = 0; i < v->nitems; i++) {
        if (__builtin_add_overflow(total, v->items[i].num, &total)) {
            printf("error: overflow\n");
            return;
        }
    }
    printf("%lld\n", total);
}

static void query(struct config *c, char *line) {
    line = trim(line);
    if (strncmp(line, "set", 3) == 0 && (line[3] == '\0' || is_ws(line[3]))) {
        query_set(c, line);
        return;
    }
    char *words[3];
    int n = 0;
    for (char *w = strtok(line, " \t"); w; w = strtok(NULL, " \t")) {
        if (n == 3) {
            n++;
            break;
        }
        words[n++] = w;
    }
    static const char *const one_arg[] = {"keys", "get", "type", "has", "len", "sum", "dump", "unset", "origin", "lineage"};
    bool known = n == 1 && strcmp(words[0], "sections") == 0;
    for (size_t i = 0; i < sizeof one_arg / sizeof *one_arg; i++)
        if (n == 2 && strcmp(words[0], one_arg[i]) == 0) known = true;
    if (!known) {
        printf("error: bad query\n");
        return;
    }
    const char *cmd = words[0];
    if (strcmp(cmd, "sections") == 0) {
        if (c->nsections == 0) printf("(none)");
        for (int i = 0; i < c->nsections; i++) printf(i ? " %s" : "%s", c->sections[i].name);
        printf("\n");
        return;
    }
    if (strcmp(cmd, "keys") == 0 || strcmp(cmd, "dump") == 0 || strcmp(cmd, "lineage") == 0) {
        struct section *s = need_section(c, words[1]);
        if (!s) {
            print_error();
        } else if (strcmp(cmd, "lineage") == 0) {
            int count;
            int *order = lineage(c, s, &count);
            for (int i = 0; i < count; i++) printf(i ? " %s" : "%s", c->sections[order[i]].name);
            printf("\n");
            free(order);
        } else if (strcmp(cmd, "dump") == 0) {
            dump(c, s);
        } else {
            int count;
            char **keys = section_keys(c, s, &count);
            if (count == 0) printf("(none)");
            for (int i = 0; i < count; i++) printf(i ? " %s" : "%s", keys[i]);
            printf("\n");
            free(keys);
        }
        return;
    }
    char sec[256], key[256];
    struct section *s;
    if (split_path(words[1], sec, key, sizeof sec) != OK || !(s = need_section(c, sec))) {
        print_error();
        return;
    }
    if (strcmp(cmd, "unset") == 0) {
        struct entry *e = own_entry(s, key);
        if (!e) {
            printf("error: no key %s.%s\n", sec, key);
            return;
        }
        free(e->key);
        free_value(&e->value);
        *e = s->entries[--s->nentries];
        printf("ok\n");
        return;
    }
    struct value *v = lookup(c, s, key);
    if (strcmp(cmd, "has") == 0) {
        printf("%s\n", v ? "true" : "false");
        return;
    }
    if (!v) {
        printf("error: no key %s.%s\n", sec, key);
        return;
    }
    if (strcmp(cmd, "origin") == 0) {
        printf("%s\n", find_owner(c, s, key)->name);
    } else if (strcmp(cmd, "type") == 0) {
        printf("%s\n", KIND_NAMES[v->kind]);
    } else if (strcmp(cmd, "sum") == 0) {
        sum(v);
    } else if (strcmp(cmd, "len") == 0 && v->kind == KIND_LIST) {
        printf("%d\n", v->nitems);
    } else if (strcmp(cmd, "len") == 0 && v->kind != KIND_STRING) {
        printf("error: no length\n");
    } else {
        char *text = expand(c, sec, key, v);
        if (!text) print_error();
        else if (strcmp(cmd, "len") == 0) printf("%zu\n", strlen(text));
        else printf("%s\n", text);
        free(text);
    }
}

static char *read_all(void) {
    struct buf b = {0};
    char chunk[65536];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, stdin)) > 0) buf_putn(&b, chunk, got);
    buf_puts(&b, "");
    return b.data;
}

int main(void) {
    char *input = read_all();
    char **lines = NULL;
    int nlines = 0;
    for (char *p = input; *p;) {
        char *nl = strchr(p, '\n');
        lines = xrealloc(lines, sizeof *lines * (size_t)(nlines + 1));
        lines[nlines++] = p;
        if (!nl) break;
        *nl = '\0';
        p = nl + 1;
    }
    int split = nlines;
    for (int i = 0; i < nlines; i++) {
        char *copy = xstrdup(lines[i]);
        bool sep = strcmp(trim(copy), "%%") == 0;
        free(copy);
        if (sep) {
            split = i;
            break;
        }
    }
    struct config config = {NULL, 0};
    if (parse_config(&config, lines, split) != OK) {
        printf("error: %s\n", err_msg);
    } else {
        for (int i = split + 1; i < nlines; i++) {
            if (trim(lines[i])[0] != '\0') query(&config, lines[i]);
        }
    }
    free_config(&config);
    free(lines);
    free(input);
    return 0;
}
