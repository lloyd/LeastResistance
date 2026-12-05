#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"

#define MAX_LINE 4096
#define NO_MATCH (-1)

static const char *const KIND_NAMES[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};

static docweave_client *client;
static char doc[MAX_LINE];
static char render_buf[DOCWEAVE_RENDER_MAX];
static int64_t ids[DOCWEAVE_IDS_MAX];

/* Splits "key=value" in place at the first '='. */
static const char *split_eq(char *s) {
    char *eq = strchr(s, '=');
    if (!eq) return "";
    *eq = '\0';
    return eq + 1;
}

/* Resolves a selector (modified in place) into *node; NO_MATCH when nothing matches. */
static int select_node(char *sel, int64_t *node) {
    if (strcmp(sel, "root") == 0) return docweave_@@dw_root(client, «doc», node);
    const char *value = split_eq(sel);
    const char *key = sel;
    int64_t n = 0;
    int st = docweave_@@dw_find(client, «doc, key, value», ids, &n);
    if (st) return st;
    if (n == 0) return NO_MATCH;
    *node = ids[0];
    return DOCWEAVE_OK;
}

static int path(int64_t node) {
    char kinds[256][DOCWEAVE_WORD_MAX + 1];
    int n = 0;
    for (int64_t cur = node; cur != 0 && n < 256; n++) {
        int st = docweave_@@dw_kind(client, «doc, cur», kinds[n]);
        if (st == DOCWEAVE_OK) st = docweave_@@dw_parent(client, «doc, cur», &cur);
        if (st) return st;
    }
    for (int i = n; i-- > 0;) printf("%s%s", kinds[i], i ? "/" : "\n");
    return DOCWEAVE_OK;
}

static int attrs(int64_t node) {
    docweave_attr pairs[DOCWEAVE_ATTRS_MAX];
    int64_t n = 0;
    int st = docweave_@@dw_attrs(client, «doc, node», pairs, &n);
    if (st) return st;
    if (n == 0) puts("(none)");
    for (int64_t i = 0; i < n; i++) printf("%s=%s%s", pairs[i].key, pairs[i].value, i + 1 < n ? " " : "\n");
    return DOCWEAVE_OK;
}

static int restyle(int64_t node, const char *style) {
    int64_t kids[DOCWEAVE_IDS_MAX], n = 0, done = 0;
    int st = docweave_@@dw_children(client, «doc, node», kids, &n);
    for (int64_t i = 0; i < n && st == DOCWEAVE_OK; i++) {
        char kind[DOCWEAVE_WORD_MAX + 1], cur[DOCWEAVE_WORD_MAX + 1];
        int64_t kid = kids[i];
        st = docweave_@@dw_kind(client, «doc, kid», kind);
        if (st || strcmp(kind, "span") != 0) continue;
        st = docweave_@@dw_style_of(client, «doc, kid», cur);
        if (st || strcmp(cur, style) == 0) continue;
        st = docweave_@@dw_restyle(client, «doc, kid, style»);
        if (st == DOCWEAVE_OK) done++;
    }
    if (st == DOCWEAVE_OK) printf("restyled %" PRId64 "\n", done);
    return st;
}

/* Runs one command, printing its output; returns its failure status, if any. */
static int run(char *line) {
    char *rest = line, *f[4] = {NULL, NULL, NULL, NULL};
    for (int i = 0; i < 4 && rest; i++) {
        f[i] = rest;
        rest = strchr(rest, ' ');
        if (rest && i < 2) *rest++ = '\0';
        else if (rest && i >= 2) rest++;
    }
    char *text = f[2] ? f[2] : "";
    char word[MAX_LINE];
    snprintf(word, sizeof word, "%s", text);
    word[strcspn(word, " ")] = '\0';
    int64_t node = 0, n = 0;
    int st = select_node(f[1] ? f[1] : text, &node);
    if (st) return st;
    const char *op = f[0];
    if (strcmp(op, "show") == 0) {
        st = docweave_@@dw_render(client, «doc, node», render_buf);
        if (st == DOCWEAVE_OK) fputs(render_buf[0] ? render_buf : "(empty)\n", stdout);
    } else if (strcmp(op, "path") == 0) {
        st = path(node);
    } else if (strcmp(op, "attrs") == 0) {
        st = attrs(node);
    } else if (strcmp(op, "set") == 0) {
        const char *value = split_eq(word);
        const char *key = word;
        st = docweave_@@dw_set_attr(client, «doc, node, key, value»);
        if (st == DOCWEAVE_OK) puts("ok");
    } else if (strcmp(op, "unset") == 0) {
        st = docweave_@@dw_del_attr(client, «doc, node, word»);
        if (st == DOCWEAVE_OK) puts("ok");
    } else if (strcmp(op, "text") == 0) {
        st = docweave_@@dw_set_text(client, «doc, node, text»);
        if (st == DOCWEAVE_OK) puts("ok");
    } else if (strcmp(op, "add") == 0) {
        st = docweave_@@dw_insert_para(client, «doc, node, -1, text», &n);
        if (st == DOCWEAVE_OK) printf("%" PRId64 "\n", n);
    } else if (strcmp(op, "drop") == 0) {
        st = docweave_@@dw_delete(client, «doc, node», &n);
        if (st == DOCWEAVE_OK) printf("dropped %" PRId64 "\n", n);
    } else if (strcmp(op, "move") == 0) {
        char *index = strchr(text, ' ');
        if (index) *index++ = '\0';
        int64_t target = 0;
        st = select_node(text, &target);
        if (st == DOCWEAVE_OK) st = docweave_@@dw_move(client, «doc, node, target, strtoll(index ? index : "0", NULL, 10)»);
        if (st == DOCWEAVE_OK) puts("ok");
    } else {
        st = restyle(node, word);
    }
    return st;
}

int main(void) {
    static char line[MAX_LINE];
    if (!fgets(line, sizeof line, stdin)) return 1;
    line[strcspn(line, "\n")] = '\0';
    snprintf(doc, sizeof doc, "%s", line + 4);
    client = docweave_connect();
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;
        int st = run(line);
        if (st == NO_MATCH) puts("no match");
        else if (st != DOCWEAVE_OK) puts(KIND_NAMES[st]);
    }
    docweave_disconnect(client);
    return 0;
}
