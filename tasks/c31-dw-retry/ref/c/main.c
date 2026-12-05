#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "docweave.h"

#define MAX_LINE 4096
#define MAX_BODY 4096

static const char *const KIND_NAMES[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};

typedef struct {
    char **lines;
    int count;
} outline;

static int line_step(docweave_builder *b, char *line, bool *section, bool *listing) {
    int st = DOCWEAVE_OK;
    char *eq = strchr(line, '=');
    if (strncmp(line, "- ", 2) == 0) {
        if (!*listing) st = docweave_@@dw_open_list(b, «false»);
        *listing = true;
        const char *text = line + 2;
        return st ? st : docweave_@@dw_item(b, «text»);
    }
    if (line[0] == '@' && eq) {
        char key[MAX_LINE];
        snprintf(key, sizeof key, "%.*s", (int)(eq - line - 1), line + 1);
        const char *value = eq + 1;
        return docweave_@@dw_attr(b, «key, value»);
    }
    if (*listing) st = docweave_@@dw_close_list(b);
    *listing = false;
    if (st) return st;
    if (strncmp(line, "# ", 2) == 0) {
        if (*section) st = docweave_@@dw_close_section(b);
        *section = true;
        const char *title = line + 2;
        return st ? st : docweave_@@dw_open_section(b, «title»);
    }
    return docweave_@@dw_para(b, «line»);
}

static int plan(docweave_builder *b, void *ctx) {
    const outline *o = ctx;
    bool section = false, listing = false;
    for (int i = 0; i < o->count; i++) {
        int st = line_step(b, o->lines[i], &section, &listing);
        if (st) return st;
    }
    int st = listing ? docweave_@@dw_close_list(b) : DOCWEAVE_OK;
    if (st == DOCWEAVE_OK && section) st = docweave_@@dw_close_section(b);
    return st;
}

static void build(docweave_client *c, const char *name, outline *o) {
    int st = DOCWEAVE_OK;
    for (int attempt = 1; attempt <= 3; attempt++) {
        int64_t made = 0;
        st = docweave_@@dw_build(c, «name, plan, o», &made);
        if (st == DOCWEAVE_OK) {
            printf("%s: %" PRId64 " nodes, attempt %d\n", name, made, attempt);
            return;
        }
        if (st != DOCWEAVE_BROKEN && st != DOCWEAVE_BUSY) {
            printf("%s: %s\n", name, KIND_NAMES[st]);
            return;
        }
    }
    printf("%s: gave up (%s)\n", name, KIND_NAMES[st]);
}

static int redo(docweave_client *c, const char *name) {
    bool found = false;
    int st = docweave_@@dw_exists(c, «name», &found);
    if (st == DOCWEAVE_OK && found) st = docweave_@@dw_drop(c, «name»);
    return st;
}

int main(void) {
    static char line[MAX_LINE], op[MAX_LINE], name[MAX_LINE];
    static char *lines[MAX_BODY];
    static char pool[1 << 20];
    size_t used = 0;
    outline o = {lines, 0};
    bool open = false;
    docweave_client *c = docweave_connect();
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = '\0';
        if (!open) {
            char *sp = strchr(line, ' ');
            snprintf(name, sizeof name, "%s", sp ? sp + 1 : "");
            if (sp) *sp = '\0';
            snprintf(op, sizeof op, "%s", line);
            open = true;
            continue;
        }
        if (strcmp(line, "end") != 0) {
            size_t len = strlen(line) + 1;
            if (o.count < MAX_BODY && used + len <= sizeof pool) {
                lines[o.count++] = memcpy(pool + used, line, len);
                used += len;
            }
            continue;
        }
        open = false;
        int st = strcmp(op, "redo") == 0 ? redo(c, name) : DOCWEAVE_OK;
        if (st) printf("%s: %s\n", name, KIND_NAMES[st]);
        else build(c, name, &o);
        o.count = 0;
        used = 0;
    }
    docweave_disconnect(c);
    return 0;
}
