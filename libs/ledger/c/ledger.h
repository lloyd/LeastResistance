/* ledger: double-entry books in integer minor units. See ledger.md. */
#ifndef LEDGER_H
#define LEDGER_H

#include <stdbool.h>
#include <stdint.h>

enum {
    LEDGER_OK = 0,
    LEDGER_INVALID = 1,
    LEDGER_NOT_FOUND = 2,
    LEDGER_CONFLICT = 3,
    LEDGER_UNBALANCED = 4,
    LEDGER_CLOSED = 5,
    LEDGER_RETRYABLE = 6,
};

/* Longest account name, key, memo and currency code, in bytes. */
#define LEDGER_NAME_MAX 48
#define LEDGER_KEY_MAX 40
#define LEDGER_MEMO_MAX 32
#define LEDGER_CODE_MAX 3
/* Every text result (a type, code, key or memo) fits in LEDGER_TEXT_MAX + 1 bytes. */
#define LEDGER_TEXT_MAX 48
/* The most items a paged list returns: its limit, at most LEDGER_PAGE_MAX. */
#define LEDGER_PAGE_MAX 100
/* The most lines on a draft or entry, open drafts and currencies. */
#define LEDGER_LINES_MAX 20
#define LEDGER_DRAFTS_MAX 8
#define LEDGER_CURRENCIES_MAX 16

typedef struct ledger_client ledger_client;

/* One line of a draft or entry: an account and a signed amount. */
typedef struct {
    char account[LEDGER_NAME_MAX + 1];
    int64_t amount;
} ledger_line;

/* An idempotency key and the sequence number of its entry. */
typedef struct {
    char key[LEDGER_KEY_MAX + 1];
    int64_t seq;
} ledger_keyed;

/* One of an account's lines: the entry's sequence number and the amount. */
typedef struct {
    int64_t seq;
    int64_t amount;
} ledger_hit;

/* An account name or currency code in a list. */
typedef struct {
    char name[LEDGER_NAME_MAX + 1];
} ledger_name;

/* Loads the store. Not counted as a call. Never NULL. */
ledger_client *ledger_connect(void);
void ledger_disconnect(ledger_client *c);

/* Adds a currency. */
int ledger_@@lg_add_currency(ledger_client *c, «const char *code, int64_t scale»);
/* A currency's scale goes to *scale. */
int ledger_@@lg_currency_scale(ledger_client *c, «const char *code», int64_t *scale);
/* Every currency code, ascending, into out (room for LEDGER_CURRENCIES_MAX); how many goes to *count. */
int ledger_@@lg_currencies(ledger_client *c, ledger_name *out, int64_t *count);
/* Removes a currency no account or rate uses. */
int ledger_@@lg_drop_currency(ledger_client *c, «const char *code»);
/* Sets the rate from base to quote. */
int ledger_@@lg_set_rate(ledger_client *c, «const char *base, const char *quote, int64_t num, int64_t den»);
/* The rate from base to quote goes to *num and *den. */
int ledger_@@lg_rate(ledger_client *c, «const char *base, const char *quote», int64_t *num, int64_t *den);
/* Removes the rate from base to quote. */
int ledger_@@lg_drop_rate(ledger_client *c, «const char *base, const char *quote»);
/* An amount converted from base to quote, rounding half to even, goes to *result. */
int ledger_@@lg_convert(ledger_client *c, «const char *base, const char *quote, int64_t amount», int64_t *result);

/* Opens an account. */
int ledger_@@lg_open_account(ledger_client *c, «const char *name, const char *kind, const char *currency»);
/* An account's type goes to out (LEDGER_TEXT_MAX + 1 bytes). */
int ledger_@@lg_account_type(ledger_client *c, «const char *name», char *out);
/* An account's currency code goes to out (LEDGER_TEXT_MAX + 1 bytes). */
int ledger_@@lg_account_currency(ledger_client *c, «const char *name», char *out);
/* Whether an account exists, open or closed, goes to *exists. */
int ledger_@@lg_account_exists(ledger_client *c, «const char *name», bool *exists);
/* Whether an account is closed goes to *closed. */
int ledger_@@lg_account_closed(ledger_client *c, «const char *name», bool *closed);
/* Closes an account with a zero balance and no open account below it. */
int ledger_@@lg_close_account(ledger_client *c, «const char *name»);
/* Reopens a closed account. */
int ledger_@@lg_reopen_account(ledger_client *c, «const char *name»);
/* The accounts directly below parent ("" for the top level), ascending, at most
   limit of them, into out (room for limit); how many goes to *count. */
int ledger_@@lg_children(ledger_client *c, «const char *parent, const char *after, int64_t limit», ledger_name *out,
                         int64_t *count);
/* Every account name after `after`, ascending, at most limit, into out; how many goes to *count. */
int ledger_@@lg_accounts(ledger_client *c, «const char *after, int64_t limit», ledger_name *out, int64_t *count);

/* Opens an empty draft; its number goes to *draft. */
int ledger_@@lg_new_draft(ledger_client *c, «const char *memo», int64_t *draft);
/* Adds a line to a draft. */
int ledger_@@lg_draft_add(ledger_client *c, «int64_t draft, const char *account, int64_t amount»);
/* Removes an account's line from a draft. */
int ledger_@@lg_draft_remove(ledger_client *c, «int64_t draft, const char *account»);
/* A draft's lines in order into out (room for LEDGER_LINES_MAX); how many goes to *count. */
int ledger_@@lg_draft_lines(ledger_client *c, «int64_t draft», ledger_line *out, int64_t *count);
/* The sum of a draft's lines in a currency goes to *sum. */
int ledger_@@lg_draft_imbalance(ledger_client *c, «int64_t draft, const char *currency», int64_t *sum);
/* Discards a draft. */
int ledger_@@lg_draft_discard(ledger_client *c, «int64_t draft»);
/* The open draft numbers, ascending, into out (room for LEDGER_DRAFTS_MAX); how many goes to *count. */
int ledger_@@lg_drafts(ledger_client *c, int64_t *out, int64_t *count);
/* Posts a draft as the next entry; its sequence number goes to *seq. */
int ledger_@@lg_post(ledger_client *c, «int64_t draft, const char *key, int64_t date», int64_t *seq);
/* Posts the reversal of an entry; the reversal's sequence number goes to *reversal. */
int ledger_@@lg_reverse(ledger_client *c, «int64_t seq, const char *key, int64_t date», int64_t *reversal);

/* The sequence number of the entry with a key goes to *seq. */
int ledger_@@lg_entry_by_key(ledger_client *c, «const char *key», int64_t *seq);
/* An entry's date goes to *date. */
int ledger_@@lg_entry_date(ledger_client *c, «int64_t seq», int64_t *date);
/* An entry's memo goes to out (LEDGER_TEXT_MAX + 1 bytes). */
int ledger_@@lg_entry_memo(ledger_client *c, «int64_t seq», char *out);
/* An entry's key, or "" if it has none, goes to out (LEDGER_TEXT_MAX + 1 bytes). */
int ledger_@@lg_entry_key(ledger_client *c, «int64_t seq», char *out);
/* An entry's lines in order into out (room for LEDGER_LINES_MAX); how many goes to *count. */
int ledger_@@lg_entry_lines(ledger_client *c, «int64_t seq», ledger_line *out, int64_t *count);
/* The entry this one reverses, or 0, goes to *original. */
int ledger_@@lg_entry_reverses(ledger_client *c, «int64_t seq», int64_t *original);
/* The entry that reverses this one, or 0, goes to *reversal. */
int ledger_@@lg_entry_reversed_by(ledger_client *c, «int64_t seq», int64_t *reversal);
/* The last sequence number, or 0, goes to *seq. */
int ledger_@@lg_last_seq(ledger_client *c, int64_t *seq);
/* Sequence numbers after `after` of entries dated first to last, ascending, at
   most limit, into out (room for limit); how many goes to *count. */
int ledger_@@lg_entries_dated(ledger_client *c, «int64_t first, int64_t last, int64_t after, int64_t limit», int64_t *out,
                              int64_t *count);
/* Keys with a prefix that sort after `after`, ascending, at most limit, with
   their sequence numbers, into out (room for limit); how many goes to *count. */
int ledger_@@lg_keys(ledger_client *c, «const char *prefix, const char *after, int64_t limit», ledger_keyed *out,
                     int64_t *count);

/* The sum of an account's own lines in entries 1 to as_of goes to *balance. */
int ledger_@@lg_balance(ledger_client *c, «const char *account, int64_t as_of», int64_t *balance);
/* The sum over an account and every account below it in entries 1 to as_of goes to *balance. */
int ledger_@@lg_rollup(ledger_client *c, «const char *account, int64_t as_of», int64_t *balance);
/* An account's own lines after sequence number `after`, at most limit, into out
   (room for limit); how many goes to *count. */
int ledger_@@lg_register(ledger_client *c, «const char *account, int64_t after, int64_t limit», ledger_hit *out,
                         int64_t *count);

/* Closes a period. */
int ledger_@@lg_close_period(ledger_client *c, «int64_t period»);
/* Reopens a closed period. */
int ledger_@@lg_reopen_period(ledger_client *c, «int64_t period»);
/* Whether a period is closed goes to *closed. */
int ledger_@@lg_period_closed(ledger_client *c, «int64_t period», bool *closed);
/* Closed periods after `after`, ascending, at most limit, into out (room for limit); how many goes to *count. */
int ledger_@@lg_closed_periods(ledger_client *c, «int64_t after, int64_t limit», int64_t *out, int64_t *count);

#endif
