#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define TRIES 3
#define LINES 64
#define GAVE_UP (-1)

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

typedef struct {
    int64_t seq, date;
    char key[64];
    char account[LINES][64];
    int64_t amount[LINES];
    int n;
} block;

typedef enum { REVERSE, POST } commit_kind;

static ledger_client *client;

/* One commit: a reversal of target or a post of the draft target, under key. */
static int commit(commit_kind kind, int64_t target, const char *key, int64_t date, int64_t *seq) {
    if (kind == REVERSE) return ledger_@@lg_reverse(client, «target, key, date», seq);
    return ledger_@@lg_post(client, «target, key, date», seq);
}

/* The commit, retried while the store says to; after the last try the key tells whether one committed, and
   GAVE_UP says none did. */
static int retried(commit_kind kind, int64_t target, const char *key, int64_t date, int64_t *seq) {
    for (int i = 0; i < TRIES; i++) {
        int st = commit(kind, target, key, date, seq);
        if (st != LEDGER_RETRYABLE) return st;
    }
    int st = ledger_@@lg_entry_by_key(client, «key», seq);
    return st == LEDGER_NOT_FOUND ? GAVE_UP : st;
}

static void discard(int64_t draft) {
    if (ledger_@@lg_draft_discard(client, «draft») != LEDGER_OK) exit(1);
}

/* Applies one correction; the text after "KEY: " goes to why. Returns 0 fixed, 1 failed, 2 already. */
static int fix(const block *b, char *why, size_t size) {
    int64_t done = 0;
    int st = ledger_@@lg_entry_by_key(client, «b->key», &done);
    if (st == LEDGER_OK) {
        snprintf(why, size, "already %" PRId64, done);
        return 2;
    }
    char memo[LEDGER_TEXT_MAX + 1] = "";
    int64_t draft = 0;
    if (st == LEDGER_NOT_FOUND) st = ledger_@@lg_entry_memo(client, «b->seq», memo);
    if (st == LEDGER_OK) st = ledger_@@lg_new_draft(client, «memo», &draft);
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[st]);
        return 1;
    }
    for (int i = 0; i < b->n && st == LEDGER_OK; i++) st = ledger_@@lg_draft_add(client, «draft, b->account[i], b->amount[i]»);
    char rev_key[80];
    snprintf(rev_key, sizeof rev_key, "%s:rev", b->key);
    int64_t rev = 0;
    if (st == LEDGER_OK) st = retried(REVERSE, b->seq, rev_key, b->date, &rev);
    if (st != LEDGER_OK) {
        discard(draft);
        snprintf(why, size, "%s", st == GAVE_UP ? "gave up" : KINDS[st]);
        return 1;
    }
    int64_t made = 0;
    st = retried(POST, draft, b->key, b->date, &made);
    if (st == LEDGER_OK) {
        snprintf(why, size, "reversed %" PRId64 " as %" PRId64 " posted %" PRId64, b->seq, rev, made);
        return 0;
    }
    const char *reason = st == GAVE_UP ? "retryable" : KINDS[st];
    discard(draft);
    char undo_key[80];
    snprintf(undo_key, sizeof undo_key, "%s:undo", b->key);
    int64_t undo = 0;
    st = retried(REVERSE, rev, undo_key, b->date, &undo);
    snprintf(why, size, "%s %s", st == LEDGER_OK ? "rolled back" : "rollback failed", reason);
    return 1;
}

int main(void) {
    static block blocks[256];
    int nb = 0;
    static char line[512];
    while (fgets(line, sizeof line, stdin)) {
        char a[64] = "", b[64] = "", c[64] = "", d[64] = "";
        int nf = sscanf(line, "%63s %63s %63s %63s", a, b, c, d);
        if (nf < 1 || strcmp(a, "end") == 0) continue;
        if (strcmp(a, "fix") == 0) {
            if (nb == 256) exit(1);
            block *k = &blocks[nb++];
            memset(k, 0, sizeof *k);
            k->seq = strtoll(b, NULL, 10);
            snprintf(k->key, sizeof k->key, "%s", c);
            char digits[16] = "";
            size_t n = 0;
            for (const char *p = d; *p && n + 1 < sizeof digits; p++)
                if (*p != '-') digits[n++] = *p;
            k->date = strtoll(digits, NULL, 10);
        } else if (nb > 0 && blocks[nb - 1].n < LINES) {
            block *k = &blocks[nb - 1];
            snprintf(k->account[k->n], sizeof k->account[k->n], "%s", a);
            k->amount[k->n++] = strtoll(b, NULL, 10);
        }
    }
    client = ledger_connect();
    int counts[3] = {0, 0, 0};
    for (int i = 0; i < nb; i++) {
        char why[128];
        counts[fix(&blocks[i], why, sizeof why)]++;
        printf("%s: %s\n", blocks[i].key, why);
    }
    printf("fixed %d failed %d already %d\n", counts[0], counts[1], counts[2]);
    ledger_disconnect(client);
    return 0;
}
