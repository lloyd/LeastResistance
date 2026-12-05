#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "docweave.h"

#define PAGE 50

typedef struct {
    int64_t node;
    char number[64];
    char title[DOCWEAVE_TEXT_MAX + 1];
    int paras;
} row;

static void fail(int st) {
    fprintf(stderr, "unexpected status %d\n", st);
    exit(1);
}

/* Reads every step of a document into *steps (the caller frees it); returns the walk's status. */
static int walk(docweave_client *c, const char *name, docweave_step **steps, int64_t *n) {
    int64_t after = 0;
    *steps = NULL;
    *n = 0;
    for (;;) {
        docweave_step *grown = realloc(*steps, (size_t)(*n + PAGE) * sizeof **steps);
        if (!grown) exit(1);
        *steps = grown;
        int64_t got = 0;
        int st = docweave_@@dw_walk(c, «name, after, PAGE», *steps + *n, &got);
        if (st != DOCWEAVE_OK) return st;
        *n += got;
        if (got < PAGE) return DOCWEAVE_OK;
        after = (*steps)[*n - 1].id;
    }
}

static void outline(docweave_client *c, const char *name) {
    docweave_step *steps = NULL;
    int64_t n = 0;
    int st = walk(c, name, &steps, &n);
    if (st == DOCWEAVE_INVALID || st == DOCWEAVE_NOT_FOUND) {
        printf("%s: %s\n", name, st == DOCWEAVE_INVALID ? "invalid" : "not_found");
        free(steps);
        return;
    }
    if (st != DOCWEAVE_OK) fail(st);
    printf("%s: %" PRId64 " nodes\n", name, n);
    row *rows = malloc((size_t)(n + 1) * sizeof *rows);
    /* The step last seen at each depth: the parent of the next step one deeper. */
    docweave_step *last = malloc((size_t)(n + 1) * sizeof *last);
    int *numbers = malloc((size_t)(n + 1) * sizeof *numbers);
    if (!rows || !last || !numbers) exit(1);
    int64_t nrows = 0, depth_of_numbers = 0;
    for (int64_t i = 0; i < n; i++) {
        const docweave_step *s = &steps[i];
        last[s->depth] = *s;
        if (strcmp(s->kind, "section") == 0) {
            if (depth_of_numbers >= s->depth) {
                depth_of_numbers = s->depth;
                numbers[s->depth - 1]++;
            } else {
                numbers[depth_of_numbers++] = 1;
            }
            row *r = &rows[nrows++];
            r->node = s->id;
            r->paras = 0;
            size_t len = 0;
            for (int64_t k = 0; k < depth_of_numbers; k++)
                len += (size_t)snprintf(r->number + len, sizeof r->number - len, "%s%d", k ? "." : "", numbers[k]);
            int64_t section = s->id;
            st = docweave_@@dw_text_of(c, «name, section», r->title);
            if (st != DOCWEAVE_OK) fail(st);
        } else if (strcmp(s->kind, "para") == 0 && strcmp(last[s->depth - 1].kind, "section") == 0) {
            for (int64_t k = nrows; k-- > 0;) {
                if (rows[k].node == last[s->depth - 1].id) {
                    rows[k].paras++;
                    break;
                }
            }
        }
    }
    for (int64_t k = 0; k < nrows; k++) printf("%s %s (%d)\n", rows[k].number, rows[k].title, rows[k].paras);
    free(rows);
    free(last);
    free(numbers);
    free(steps);
}

int main(void) {
    static char line[256];
    docweave_client *c = docweave_connect();
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;
        if (strcmp(line, "*") != 0) {
            outline(c, line);
            continue;
        }
        char after[DOCWEAVE_NAME_MAX + 1] = "";
        for (;;) {
            char page[PAGE][DOCWEAVE_NAME_MAX + 1];
            int64_t got = 0;
            int st = docweave_@@dw_docs(c, «after, PAGE», page, &got);
            if (st != DOCWEAVE_OK) fail(st);
            for (int64_t i = 0; i < got; i++) outline(c, page[i]);
            if (got < PAGE) break;
            snprintf(after, sizeof after, "%s", page[PAGE - 1]);
        }
    }
    docweave_disconnect(c);
    return 0;
}
