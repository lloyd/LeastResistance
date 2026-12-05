#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"

#define MAX_LINE 4096
#define MAX_CELLS 64

static const char *const KIND_NAMES[] = {"ok", "invalid", "not_found", "conflict", "nesting", "broken", "busy"};

enum holder { PARA, ITEM, CELL };
enum block { NONE, BULLET, ORDERED, TABLE };

typedef struct {
    docweave_builder *b;
    int sections;
    enum block block;
} import;

static const char *style_name(char ch) {
    switch (ch) {
    case '*':
        return "bold";
    case '_':
        return "italic";
    case '`':
        return "code";
    default:
        return NULL;
    }
}

/* Adds the spans of a marked-up text, a single plain span through the holder's one-call form. */
static int add_inline(docweave_builder *b, enum holder h, const char *text) {
    size_t n = strlen(text);
    char *plain = malloc(n + 1), *styled = malloc(n + 1);
    if (!plain || !styled) exit(1);
    /* Two passes over the text: the first only finds whether it is one plain span. */
    for (int pass = 0; pass < 2; pass++) {
        size_t np = 0, segs = 0;
        bool only_plain = true;
        int st = DOCWEAVE_OK;
        if (pass == 1) {
            st = h == PARA ? docweave_@@dw_open_para(b) : h == ITEM ? docweave_@@dw_open_item(b) : docweave_@@dw_open_cell(b);
        }
        for (size_t i = 0; i < n && st == DOCWEAVE_OK;) {
            const char *style = style_name(text[i]);
            const char *close = style ? strchr(text + i + 1, text[i]) : NULL;
            if (close && close > text + i + 1) {
                size_t len = (size_t)(close - (text + i + 1));
                if (np > 0) {
                    plain[np] = '\0';
                    if (pass == 1) st = docweave_@@dw_plain(b, «plain»);
                    np = 0;
                    segs++;
                }
                memcpy(styled, text + i + 1, len);
                styled[len] = '\0';
                if (pass == 1 && st == DOCWEAVE_OK) st = docweave_@@dw_styled(b, «styled, style»);
                only_plain = false;
                segs++;
                i += len + 2;
            } else {
                plain[np++] = text[i++];
            }
        }
        if (np > 0 && st == DOCWEAVE_OK) {
            plain[np] = '\0';
            if (pass == 1) st = docweave_@@dw_plain(b, «plain»);
            segs++;
        }
        if (pass == 0 && only_plain && segs == 1) {
            st = h == PARA ? docweave_@@dw_para(b, «plain») : h == ITEM ? docweave_@@dw_item(b, «plain») : docweave_@@dw_cell(b, «plain»);
            free(plain);
            free(styled);
            return st;
        }
        if (pass == 1) {
            if (st == DOCWEAVE_OK)
                st = h == PARA ? docweave_@@dw_close_para(b) : h == ITEM ? docweave_@@dw_close_item(b) : docweave_@@dw_close_cell(b);
            free(plain);
            free(styled);
            return st;
        }
    }
    free(plain);
    free(styled);
    return DOCWEAVE_OK;
}

static int end_block(import *im) {
    int st = DOCWEAVE_OK;
    if (im->block == TABLE) st = docweave_@@dw_close_table(im->b);
    else if (im->block != NONE) st = docweave_@@dw_close_list(im->b);
    im->block = NONE;
    return st;
}

static int open_block(import *im, enum block kind, int64_t columns) {
    if (im->block == kind) return DOCWEAVE_OK;
    int st = end_block(im);
    if (st) return st;
    st = kind == TABLE ? docweave_@@dw_open_table(im->b, «columns») : docweave_@@dw_open_list(im->b, «kind == ORDERED»);
    if (st == DOCWEAVE_OK) im->block = kind;
    return st;
}

static int add_row(import *im, char *line) {
    size_t len = strlen(line);
    line[len - 2] = '\0';
    char *cells[MAX_CELLS];
    int ncells = 0;
    char *from = line + 2;
    for (char *at = strstr(from, " | "); at && ncells < MAX_CELLS - 1; at = strstr(from, " | ")) {
        *at = '\0';
        cells[ncells++] = from;
        from = at + 3;
    }
    cells[ncells++] = from;
    int st = open_block(im, TABLE, ncells);
    if (st == DOCWEAVE_OK) st = docweave_@@dw_open_row(im->b);
    for (int i = 0; i < ncells && st == DOCWEAVE_OK; i++) st = add_inline(im->b, CELL, cells[i]);
    if (st == DOCWEAVE_OK) st = docweave_@@dw_close_row(im->b);
    return st;
}

static int add_line(import *im, char *line) {
    size_t len = strlen(line);
    size_t level = strspn(line, "#");
    if (level > 0 && line[level] == ' ') {
        int st = end_block(im);
        for (; st == DOCWEAVE_OK && im->sections >= (int)level; im->sections--) st = docweave_@@dw_close_section(im->b);
        if (st == DOCWEAVE_OK) st = docweave_@@dw_open_section(im->b, «line + level + 1»);
        if (st == DOCWEAVE_OK) im->sections++;
        return st;
    }
    if (strncmp(line, "- ", 2) == 0) {
        int st = open_block(im, BULLET, 0);
        return st ? st : add_inline(im->b, ITEM, line + 2);
    }
    size_t digits = strspn(line, "0123456789");
    if (digits > 0 && strncmp(line + digits, ". ", 2) == 0) {
        int st = open_block(im, ORDERED, 0);
        return st ? st : add_inline(im->b, ITEM, line + digits + 2);
    }
    if (len >= 4 && strncmp(line, "| ", 2) == 0 && strcmp(line + len - 2, " |") == 0) return add_row(im, line);
    char *eq = strchr(line, '=');
    if (line[0] == '@' && eq) {
        *eq = '\0';
        return docweave_@@dw_attr(im->b, «line + 1, eq + 1»);
    }
    int st = end_block(im);
    return st ? st : add_inline(im->b, PARA, line);
}

static int finish(import *im, int64_t *made) {
    int st = end_block(im);
    for (; st == DOCWEAVE_OK && im->sections > 0; im->sections--) st = docweave_@@dw_close_section(im->b);
    return st ? st : docweave_@@dw_commit(im->b, made);
}

int main(void) {
    static char line[MAX_LINE];
    char name[MAX_LINE] = "";
    bool in_doc = false, live = false;
    import im = {0};
    docweave_client *c = docweave_connect();
    for (int n = 1; fgets(line, sizeof line, stdin); n++) {
        line[strcspn(line, "\n")] = '\0';
        int st = DOCWEAVE_OK;
        if (!in_doc) {
            snprintf(name, sizeof name, "%s", line + 4);
            in_doc = true;
            im = (import){0};
            st = docweave_@@dw_begin(c, «name», &im.b);
            live = st == DOCWEAVE_OK;
        } else if (strcmp(line, "end") == 0) {
            in_doc = false;
            if (!live) continue;
            int64_t made = 0;
            st = finish(&im, &made);
            if (st == DOCWEAVE_OK) printf("%s: %" PRId64 " nodes\n", name, made);
        } else if (live) {
            st = add_line(&im, line);
        }
        if (st != DOCWEAVE_OK) {
            printf("%s: %s at line %d\n", name, KIND_NAMES[st], n);
            if (live && docweave_@@dw_abandon(im.b) != DOCWEAVE_OK) return 1;
            live = false;
        }
    }
    docweave_disconnect(c);
    return 0;
}
