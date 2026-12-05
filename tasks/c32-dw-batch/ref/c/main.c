#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "docweave.h"

#define MAX_LINE 4096
#define MAX_LINES 8192
#define NO_MATCH (-1)

static const char *const KIND_NAMES[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};

static docweave_client *client;
static int64_t ids[DOCWEAVE_IDS_MAX];
static char *lines[MAX_LINES];
static int nlines;

/* Splits "key=value" in place at the first '='. */
static const char *split_eq(char *s) {
    char *eq = strchr(s, '=');
    if (!eq) return "";
    *eq = '\0';
    return eq + 1;
}

static int select_node(const char *doc, char *sel, int64_t *node) {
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

static int fill_rows(docweave_builder *b, int first, int count) {
    int st = DOCWEAVE_OK;
    for (int i = first; i < first + count && st == DOCWEAVE_OK; i++) {
        st = docweave_@@dw_open_row(b);
        for (char *cell = lines[i]; cell && st == DOCWEAVE_OK;) {
            char *sep = strstr(cell, " | ");
            if (sep) *sep = '\0';
            st = docweave_@@dw_cell(b, «cell»);
            cell = sep ? sep + 3 : NULL;
        }
        if (st == DOCWEAVE_OK) st = docweave_@@dw_close_row(b);
    }
    if (st) return st;
    for (int attempt = 1;; attempt++) {
        int64_t made = 0;
        st = docweave_@@dw_commit(b, &made);
        if (st != DOCWEAVE_BUSY || attempt == 3) return st;
    }
}

static int add_rows(const char *doc, int64_t node, int first, int count) {
    docweave_builder *b = NULL;
    int st = docweave_@@dw_graft(client, «doc, node, -1», &b);
    if (st) return st;
    st = fill_rows(b, first, count);
    if (st) docweave_@@dw_abandon(b);
    return st;
}

/* Runs the step on line `at`, whose rows, if any, follow it. */
static int run_step(const char *doc, int at, int count) {
    char line[MAX_LINE], sel[MAX_LINE];
    snprintf(line, sizeof line, "%s", lines[at]);
    char *rest = strchr(line, ' ');
    if (!rest) return NO_MATCH;
    *rest++ = '\0';
    char *sp = strchr(rest, ' ');
    if (sp) *sp = '\0';
    snprintf(sel, sizeof sel, "%s", rest);
    rest = sp ? sp + 1 : "";
    int64_t node = 0, n = 0;
    int st = select_node(doc, sel, &node);
    if (st) return st;
    if (strcmp(line, "add") == 0) return docweave_@@dw_insert_para(client, «doc, node, -1, rest», &n);
    if (strcmp(line, "rows") == 0) return add_rows(doc, node, at + 1, count);
    if (strcmp(line, "title") == 0) return docweave_@@dw_set_text(client, «doc, node, rest»);
    if (strcmp(line, "drop") == 0) return docweave_@@dw_delete(client, «doc, node», &n);
    const char *value = split_eq(rest);
    const char *key = rest;
    return docweave_@@dw_set_attr(client, «doc, node, key, value»);
}

/* Edits go to a copy, so a failed job only has to throw the copy away and
   the original keeps its id counter untouched. Returns the line after the job. */
static int job(int at) {
    char doc[MAX_LINE], wip[MAX_LINE + 8];
    snprintf(doc, sizeof doc, "%s", lines[at] + 4);
    snprintf(wip, sizeof wip, "%s_wip", doc);
    int st = docweave_@@dw_copy(client, «doc, wip»);
    int failed = st != DOCWEAVE_OK;
    if (failed) printf("%s: %s\n", doc, KIND_NAMES[st]);
    int i = at + 1;
    for (int k = 1; i < nlines && strcmp(lines[i], "done") != 0; k++) {
        int step = i++, count = 0;
        if (strncmp(lines[step], "rows ", 5) == 0) {
            while (i < nlines && strcmp(lines[i], "end") != 0) i++;
            count = i - step - 1;
            i++;
        }
        if (failed) continue;
        st = run_step(wip, step, count);
        if (st == DOCWEAVE_OK) continue;
        failed = 1;
        docweave_@@dw_drop(client, «wip»);
        printf("%s: failed at step %d (%s)\n", doc, k, st == NO_MATCH ? "no match" : KIND_NAMES[st]);
    }
    if (!failed) {
        int64_t size = 0;
        docweave_@@dw_size(client, «wip», &size);
        docweave_@@dw_drop(client, «doc»);
        docweave_@@dw_rename(client, «wip, doc»);
        printf("%s: ok, %" PRId64 " nodes\n", doc, size);
    }
    return i + 1;
}

int main(void) {
    static char pool[1 << 22];
    static char buf[MAX_LINE];
    size_t used = 0;
    while (nlines < MAX_LINES && fgets(buf, sizeof buf, stdin)) {
        buf[strcspn(buf, "\n")] = '\0';
        size_t len = strlen(buf) + 1;
        if (used + len > sizeof pool) break;
        lines[nlines++] = memcpy(pool + used, buf, len);
        used += len;
    }
    client = docweave_connect();
    for (int at = 0; at < nlines;) at = job(at);
    docweave_disconnect(client);
    return 0;
}
