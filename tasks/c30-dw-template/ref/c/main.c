#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"

#define MAX_LINE 4096
#define MAX_LINES 4096

static const char *const KIND_NAMES[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};

static docweave_client *client;
static char doc[MAX_LINE];
static int64_t ids[DOCWEAVE_IDS_MAX];
static char render_buf[DOCWEAVE_RENDER_MAX];

static int add_lines(docweave_builder *b, char **lines, int n, int rows) {
    int st = DOCWEAVE_OK;
    for (int i = 0; i < n && st == DOCWEAVE_OK; i++) {
        char *line = lines[i];
        if (!rows) {
            st = docweave_@@dw_item(b, «line»);
            continue;
        }
        st = docweave_@@dw_open_row(b);
        for (char *cell = line; cell && st == DOCWEAVE_OK;) {
            char *sep = strstr(cell, " | ");
            if (sep) *sep = '\0';
            st = docweave_@@dw_cell(b, «cell»);
            cell = sep ? sep + 3 : NULL;
        }
        if (st == DOCWEAVE_OK) st = docweave_@@dw_close_row(b);
    }
    return st;
}

static int add(const char *slot, char **lines, int n, int rows) {
    int64_t count = 0, last = 0, made = 0;
    int st = docweave_@@dw_find(client, «doc, "slot", slot», ids, &count);
    if (st) return st;
    if (count == 0) {
        printf("%s: no match\n", slot);
        return DOCWEAVE_OK;
    }
    docweave_builder *b = NULL;
    int64_t parent = ids[0];
    st = docweave_@@dw_graft(client, «doc, parent, -1», &b);
    if (st) return st;
    st = add_lines(b, lines, n, rows);
    if (st == DOCWEAVE_OK) st = docweave_@@dw_last_id(b, &last);
    if (st == DOCWEAVE_OK) st = docweave_@@dw_commit(b, &made);
    if (st) {
        docweave_@@dw_abandon(b);
        return st;
    }
    printf("%s: added %" PRId64 ", last %" PRId64 "\n", slot, made, last);
    return DOCWEAVE_OK;
}

static int fill(const char *slot, const char *text) {
    int64_t count = 0;
    int st = docweave_@@dw_find(client, «doc, "slot", slot», ids, &count);
    if (st) return st;
    if (count == 0) {
        printf("%s: no match\n", slot);
        return DOCWEAVE_OK;
    }
    for (int64_t i = 0; i < count; i++) {
        int64_t node = ids[i];
        st = docweave_@@dw_set_text(client, «doc, node, text»);
        if (st) return st;
    }
    printf("%s: filled %" PRId64 "\n", slot, count);
    return DOCWEAVE_OK;
}

static void finish(void) {
    int64_t size = 0, root = 0;
    docweave_@@dw_size(client, «doc», &size);
    docweave_@@dw_root(client, «doc», &root);
    docweave_@@dw_render(client, «doc, root», render_buf);
    printf("%s: %" PRId64 " nodes\n%s", doc, size, render_buf);
}

int main(void) {
    static char *lines[MAX_LINES];
    static char buf[MAX_LINE];
    int n = 0;
    while (n < MAX_LINES && fgets(buf, sizeof buf, stdin)) {
        buf[strcspn(buf, "\n")] = '\0';
        size_t len = strlen(buf) + 1;
        lines[n] = malloc(len);
        memcpy(lines[n++], buf, len);
    }
    client = docweave_connect();
    int live = 0;
    for (int i = 0; i < n;) {
        char *line = lines[i++];
        char op[MAX_LINE], slot[MAX_LINE] = "";
        sscanf(line, "%4095s %4095s", op, slot);
        int first = i, count = 0;
        int block = strcmp(op, "rows") == 0 || strcmp(op, "items") == 0;
        while (block && i < n && strcmp(lines[i], "end") != 0) i++;
        if (block) {
            count = i - first;
            i++;
        }
        if (strcmp(op, "use") == 0) {
            char src[MAX_LINE];
            sscanf(line, "use %4095s as %4095s", src, doc);
            int st = docweave_@@dw_copy(client, «src, doc»);
            live = st == DOCWEAVE_OK;
            if (st) printf("%s: %s\n", doc, KIND_NAMES[st]);
            continue;
        }
        if (!live) continue;
        if (strcmp(op, "done") == 0) {
            finish();
            live = 0;
            continue;
        }
        int st;
        if (strcmp(op, "fill") == 0) {
            size_t skip = strlen(op) + strlen(slot) + 2;
            const char *text = skip <= strlen(line) ? line + skip : "";
            st = fill(slot, text);
        } else {
            st = add(slot, lines + first, count, strcmp(op, "rows") == 0);
        }
        if (st) printf("%s: %s\n", slot, KIND_NAMES[st]);
    }
    docweave_disconnect(client);
    for (int i = 0; i < n; i++) free(lines[i]);
    return 0;
}
