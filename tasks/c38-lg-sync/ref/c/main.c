#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ledger.h"

#define TRIES 3

static const char *const KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

static ledger_client *client;

static int discard(int64_t draft, int st) {
    if (ledger_@@lg_draft_discard(client, «draft») != LEDGER_OK) exit(1);
    return st;
}

/* Syncs one item; the text after "ID: " goes to why. Returns 0 posted, 1 seen, 2 failed. */
static int sync_item(const char *fid, const char *day, const char *debit, const char *credit, int64_t amount,
                     const char *memo, char *why, size_t size) {
    char key[128];
    snprintf(key, sizeof key, "feed:%s", fid);
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(client, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(why, size, "seen %" PRId64, seq);
        return 1;
    }
    int64_t draft = 0;
    if (st == LEDGER_NOT_FOUND) st = ledger_@@lg_new_draft(client, «memo», &draft);
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[st]);
        return 2;
    }
    st = ledger_@@lg_draft_add(client, «draft, debit, amount»);
    if (st == LEDGER_OK) st = ledger_@@lg_draft_add(client, «draft, credit, -amount»);
    char digits[16] = "";
    size_t k = 0;
    for (const char *p = day; *p && k + 1 < sizeof digits; p++)
        if (*p != '-') digits[k++] = *p;
    int tries = 0;
    while (st == LEDGER_OK && tries < TRIES) {
        tries++;
        st = ledger_@@lg_post(client, «draft, key, strtoll(digits, NULL, 10)», &seq);
        if (st == LEDGER_OK) {
            snprintf(why, size, "posted %" PRId64 " tries %d", seq, tries);
            return 0;
        }
        if (st == LEDGER_RETRYABLE) st = LEDGER_OK;
    }
    if (st != LEDGER_OK) {
        snprintf(why, size, "%s", KINDS[discard(draft, st)]);
        return 2;
    }
    /* A retryable failure may hide a commit, and only the key can tell. */
    st = ledger_@@lg_entry_by_key(client, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(why, size, "posted %" PRId64 " tries %d", seq, TRIES);
        return 0;
    }
    if (st == LEDGER_NOT_FOUND) {
        discard(draft, st);
        snprintf(why, size, "gave up");
    } else {
        snprintf(why, size, "%s", KINDS[st]);
    }
    return 2;
}

int main(void) {
    client = ledger_connect();
    static char line[512];
    int counts[3] = {0, 0, 0};
    while (fgets(line, sizeof line, stdin)) {
        char fid[64], day[64], debit[64], credit[64], amount[64], memo[64];
        if (sscanf(line, "%63s %63s %63s %63s %63s %63s", fid, day, debit, credit, amount, memo) < 6) continue;
        char why[96];
        counts[sync_item(fid, day, debit, credit, strtoll(amount, NULL, 10), memo, why, sizeof why)]++;
        printf("%s: %s\n", fid, why);
    }
    printf("posted %d seen %d failed %d\n", counts[0], counts[1], counts[2]);
    ledger_disconnect(client);
    return 0;
}
