/* docweave: named documents built as trees of nodes. See docweave.md. */
#ifndef DOCWEAVE_H
#define DOCWEAVE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    DOCWEAVE_OK = 0,
    DOCWEAVE_INVALID = 1,
    DOCWEAVE_NOT_FOUND = 2,
    DOCWEAVE_CONFLICT = 3,
    DOCWEAVE_NESTING = 4,
    DOCWEAVE_BROKEN = 5,
    DOCWEAVE_BUSY = 6,
};

/* Limits, in bytes without the NUL: a buffer of LIMIT + 1 holds any value. */
#define DOCWEAVE_NAME_MAX 16
#define DOCWEAVE_TEXT_MAX 64
#define DOCWEAVE_KEY_MAX 16
#define DOCWEAVE_VALUE_MAX 32
/* Kinds and styles: "section" is the longest. */
#define DOCWEAVE_WORD_MAX 7
/* A node holds at most this many attributes. */
#define DOCWEAVE_ATTRS_MAX 8
/* Id lists are written to caller arrays of this many entries; no document in
   the tests comes near it. *count always gives the full number. */
#define DOCWEAVE_IDS_MAX 1024
/* A rendering is written to a caller buffer of this many bytes, NUL
   included, and cut short if longer; no document in the tests comes near it. */
#define DOCWEAVE_RENDER_MAX 65536

typedef struct docweave_client docweave_client;
/* Builders belong to their client and stay valid until it is disconnected,
   committed and abandoned ones included. */
typedef struct docweave_builder docweave_builder;

/* One node met by a walk. */
typedef struct {
    int64_t id;
    int64_t depth;
    char kind[DOCWEAVE_WORD_MAX + 1];
} docweave_step;

typedef struct {
    char key[DOCWEAVE_KEY_MAX + 1];
    char value[DOCWEAVE_VALUE_MAX + 1];
} docweave_attr;

/* What docweave_@@dw_build runs: fills the builder, returns DOCWEAVE_OK or a
   failure status, which the build then returns. */
typedef int (*docweave_plan)(docweave_builder *b, void *ctx);

/* Loads the store. Not counted as a call. Never NULL. */
docweave_client *docweave_connect(void);
void docweave_disconnect(docweave_client *c);

/* Store functions. */

/* Up to limit names after `after` into names, which must hold limit entries. */
int docweave_@@dw_docs(docweave_client *c, «const char *after, int64_t limit», char names[][DOCWEAVE_NAME_MAX + 1],
                       int64_t *count);
int docweave_@@dw_exists(docweave_client *c, «const char *doc», bool *found);
int docweave_@@dw_drop(docweave_client *c, «const char *doc»);
int docweave_@@dw_copy(docweave_client *c, «const char *src, const char *dst»);
int docweave_@@dw_rename(docweave_client *c, «const char *src, const char *dst»);
int docweave_@@dw_size(docweave_client *c, «const char *doc», int64_t *count);
/* out holds DOCWEAVE_RENDER_MAX bytes. */
int docweave_@@dw_render(docweave_client *c, «const char *doc, int64_t node», char *out);

/* Builders. */

int docweave_@@dw_begin(docweave_client *c, «const char *doc», docweave_builder **out);
int docweave_@@dw_graft(docweave_client *c, «const char *doc, int64_t parent, int64_t index», docweave_builder **out);
/* How many nodes the commit made goes to *made. */
int docweave_@@dw_build(docweave_client *c, «const char *doc, docweave_plan plan, void *ctx», int64_t *made);

int docweave_@@dw_commit(docweave_builder *b, int64_t *made);
int docweave_@@dw_abandon(docweave_builder *b);
int docweave_@@dw_open_section(docweave_builder *b, «const char *title»);
int docweave_@@dw_close_section(docweave_builder *b);
int docweave_@@dw_open_para(docweave_builder *b);
int docweave_@@dw_close_para(docweave_builder *b);
int docweave_@@dw_open_list(docweave_builder *b, «bool ordered»);
int docweave_@@dw_close_list(docweave_builder *b);
int docweave_@@dw_open_item(docweave_builder *b);
int docweave_@@dw_close_item(docweave_builder *b);
int docweave_@@dw_open_table(docweave_builder *b, «int64_t columns»);
int docweave_@@dw_close_table(docweave_builder *b);
int docweave_@@dw_open_row(docweave_builder *b);
int docweave_@@dw_close_row(docweave_builder *b);
int docweave_@@dw_open_cell(docweave_builder *b);
int docweave_@@dw_close_cell(docweave_builder *b);
int docweave_@@dw_plain(docweave_builder *b, «const char *text»);
int docweave_@@dw_styled(docweave_builder *b, «const char *text, const char *style»);
int docweave_@@dw_para(docweave_builder *b, «const char *text»);
int docweave_@@dw_item(docweave_builder *b, «const char *text»);
int docweave_@@dw_cell(docweave_builder *b, «const char *text»);
int docweave_@@dw_attr(docweave_builder *b, «const char *key, const char *value»);
int docweave_@@dw_last_id(docweave_builder *b, int64_t *id);

/* Node functions. */

int docweave_@@dw_root(docweave_client *c, «const char *doc», int64_t *id);
int docweave_@@dw_parent(docweave_client *c, «const char *doc, int64_t node», int64_t *id);
/* ids holds DOCWEAVE_IDS_MAX entries. */
int docweave_@@dw_children(docweave_client *c, «const char *doc, int64_t node», int64_t *ids, int64_t *count);
/* kind holds DOCWEAVE_WORD_MAX + 1 bytes. */
int docweave_@@dw_kind(docweave_client *c, «const char *doc, int64_t node», char *kind);
/* text holds DOCWEAVE_TEXT_MAX + 1 bytes. */
int docweave_@@dw_text_of(docweave_client *c, «const char *doc, int64_t node», char *text);
/* style holds DOCWEAVE_WORD_MAX + 1 bytes. */
int docweave_@@dw_style_of(docweave_client *c, «const char *doc, int64_t node», char *style);
/* out must hold limit entries. */
int docweave_@@dw_walk(docweave_client *c, «const char *doc, int64_t after, int64_t limit», docweave_step *out,
                       int64_t *count);
/* ids holds DOCWEAVE_IDS_MAX entries. */
int docweave_@@dw_find(docweave_client *c, «const char *doc, const char *key, const char *value», int64_t *ids,
                       int64_t *count);
/* value holds DOCWEAVE_VALUE_MAX + 1 bytes. */
int docweave_@@dw_get_attr(docweave_client *c, «const char *doc, int64_t node, const char *key», char *value);
/* out holds DOCWEAVE_ATTRS_MAX entries. */
int docweave_@@dw_attrs(docweave_client *c, «const char *doc, int64_t node», docweave_attr *out, int64_t *count);

/* Edit functions. */

int docweave_@@dw_set_attr(docweave_client *c, «const char *doc, int64_t node, const char *key, const char *value»);
int docweave_@@dw_del_attr(docweave_client *c, «const char *doc, int64_t node, const char *key»);
int docweave_@@dw_set_text(docweave_client *c, «const char *doc, int64_t node, const char *text»);
int docweave_@@dw_restyle(docweave_client *c, «const char *doc, int64_t node, const char *style»);
int docweave_@@dw_insert_para(docweave_client *c, «const char *doc, int64_t parent, int64_t index, const char *text»,
                              int64_t *id);
/* How many nodes went goes to *removed. */
int docweave_@@dw_delete(docweave_client *c, «const char *doc, int64_t node», int64_t *removed);
int docweave_@@dw_move(docweave_client *c, «const char *doc, int64_t node, int64_t parent, int64_t index»);

#endif
