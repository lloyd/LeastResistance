/* kvtape: named append-only key-value tapes. See kvtape.md. */
#ifndef KVTAPE_H
#define KVTAPE_H

#include <stdbool.h>
#include <stdint.h>

enum {
    KVTAPE_OK = 0,
    KVTAPE_INVALID = 1,
    KVTAPE_NOT_FOUND = 2,
    KVTAPE_CONFLICT = 3,
};

/* Keys are at most 32 bytes, so a key buffer of KVTAPE_KEY_MAX + 1 holds any. */
#define KVTAPE_KEY_MAX 32

typedef struct kvtape_client kvtape_client;

typedef struct {
    char key[KVTAPE_KEY_MAX + 1];
    int64_t value;
} kvtape_entry;

/* Loads the store. Not counted as a call. Never NULL. */
kvtape_client *kvtape_connect(void);
void kvtape_disconnect(kvtape_client *c);

/* Creates an empty tape. */
int kvtape_@@create(kvtape_client *c, «const char *tape»);
/* Checks that a tape exists. */
int kvtape_@@open(kvtape_client *c, «const char *tape»);
/* Appends a put record; its offset goes to *offset. */
int kvtape_@@put(kvtape_client *c, «const char *tape, const char *key, int64_t value», int64_t *offset);
/* The value of a live key goes to *value. */
int kvtape_@@get(kvtape_client *c, «const char *tape, const char *key», int64_t *value);
/* Appends a delete record for a live key; its offset goes to *offset. */
int kvtape_@@remove(kvtape_client *c, «const char *tape, const char *key», int64_t *offset);
/* Whether a key is live goes to *found. */
int kvtape_@@contains(kvtape_client *c, «const char *tape, const char *key», bool *found);
/* The number of live keys goes to *count. */
int kvtape_@@size(kvtape_client *c, «const char *tape», int64_t *count);
/* The number of records goes to *count. */
int kvtape_@@records(kvtape_client *c, «const char *tape», int64_t *count);
/* Up to limit live keys with the prefix that sort after `after`, ascending,
   into out, which must hold limit entries; how many goes to *count. */
int kvtape_@@scan(kvtape_client *c, «const char *tape, const char *prefix, const char *after, int64_t limit»,
                  kvtape_entry *out, int64_t *count);
/* Rewrites the log as one put per live key; how many records were dropped goes to *dropped. */
int kvtape_@@compact(kvtape_client *c, «const char *tape», int64_t *dropped);
/* The current number of records, an offset for rewinding, goes to *offset. */
int kvtape_@@mark(kvtape_client *c, «const char *tape», int64_t *offset);
/* Truncates the log to its first offset records. */
int kvtape_@@rewind(kvtape_client *c, «const char *tape, int64_t offset»);

#endif
