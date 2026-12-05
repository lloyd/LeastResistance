#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gridline.h"
#include "ledger.h"
#include "parcelpost.h"
#include "quant.h"

#define TRIES 3
#define FIELD 64
#define RESULT 256
#define CELLS (GRIDLINE_DIM_MAX * GRIDLINE_DIM_MAX)
#define ITEMS 512

static const char *const GL_KINDS[] = {"ok",   "invalid", "not_found",   "conflict", "out_of_bounds",
                                       "busy", "locked",  "unreachable", "full"};
static const char *const QU_KINDS[] = {"ok",       "invalid", "not_found",    "conflict", "denied", "busy",
                                       "mismatch", "inexact", "insufficient", "overflow", "full"};
static const char *const PP_KINDS[] = {"ok",          "invalid", "not_found",    "conflict",  "denied", "bad_address",
                                       "unavailable", "expired", "insufficient", "retryable", "illegal"};
static const char *const LG_KINDS[] = {"ok", "invalid", "not_found", "conflict", "unbalanced", "closed", "retryable"};

typedef struct {
    int64_t sku, x, y, stock;
} bin;

/* An amount taken from a bin. */
typedef struct {
    bin *b;
    int64_t n;
} take;

/* An SKU's unit mass and unit cost, or the status that loading them met. */
typedef struct {
    int64_t sku;
    int status;
    quant_qty mass, cost;
} item;

static gridline_client *grid;
static quant_client *units;
static parcelpost_client *post;
static ledger_client *books;
static char account[FIELD], dock[FIELD], map[FIELD], value[FIELD];
static int64_t date, shipped, cost_sum, postage;
static bin bins[CELLS];
static int64_t n_bins;
static item items[ITEMS];
static int n_items;

static void check(int st) {
    if (st != 0) {
        fprintf(stderr, "unexpected status %d\n", st);
        exit(1);
    }
}

static quant_qty qty_of(int64_t amount, const char *unit) {
    quant_qty q;
    q.amount = amount;
    snprintf(q.unit, sizeof q.unit, "%s", unit);
    return q;
}

/* Reads the map once: the bins of every SKU, in row-major order, leaving out
   locked cells. Returns the status of a read that failed. */
static int setup(void) {
    gridline_rect area;
    static int64_t skus[CELLS], stock[CELLS];
    static gridline_lock locks[GRIDLINE_LOCKS_MAX];
    int64_t n_locks = 0;
    int st = gridline_@@gl_extent(grid, «map», &area);
    if (st == GRIDLINE_OK) st = gridline_@@gl_read_rect(grid, «map, "sku", area», skus);
    if (st == GRIDLINE_OK) st = gridline_@@gl_read_rect(grid, «map, "stock", area», stock);
    if (st == GRIDLINE_OK) st = gridline_@@gl_locks(grid, «map», locks, &n_locks);
    if (st != GRIDLINE_OK) return st;
    for (int64_t y = 0; y < area.h; y++) {
        for (int64_t x = 0; x < area.w; x++) {
            int64_t i = y * area.w + x;
            bool locked = false;
            for (int64_t k = 0; k < n_locks; k++) {
                const gridline_rect *r = &locks[k].area;
                if (r->x <= x && x < r->x + r->w && r->y <= y && y < r->y + r->h) locked = true;
            }
            if (skus[i] != 0 && !locked) bins[n_bins++] = (bin){skus[i], x, y, stock[i]};
        }
    }
    return GRIDLINE_OK;
}

/* The SKU's unit mass and unit cost, loaded once per run. */
static const item *item_of(int64_t sku) {
    for (int i = 0; i < n_items; i++)
        if (items[i].sku == sku) return &items[i];
    if (n_items == ITEMS) exit(1);
    item *it = &items[n_items++];
    it->sku = sku;
    char name[FIELD];
    snprintf(name, sizeof name, "mass_%" PRId64, sku);
    it->status = quant_@@qu_load(units, «name», &it->mass);
    if (it->status == QUANT_OK) {
        snprintf(name, sizeof name, "cost_%" PRId64, sku);
        it->status = quant_@@qu_load(units, «name», &it->cost);
    }
    return it;
}

/* Shifts a bin's stock, trying again while busy, up to tries attempts (0 for
   no limit). Returns the status of the last attempt. */
static int shift(bin *b, int64_t delta, int tries) {
    gridline_rect cell = {b->x, b->y, 1, 1};
    for (int n = 1;; n++) {
        int64_t changed = 0;
        int st = gridline_@@gl_shift(grid, «map, "stock", cell, delta», &changed);
        if (st == GRIDLINE_OK) b->stock += delta;
        if (st != GRIDLINE_BUSY || n == tries) return st;
    }
}

static void put_back(const take *taken, int n) {
    for (int i = 0; i < n; i++) check(shift(taken[i].b, taken[i].n, 0));
}

/* Takes qty units from the SKU's bins into taken (*n of them). Returns what
   to print when it cannot, or NULL. */
static const char *take_stock(int64_t sku, int64_t qty, take *taken, int *n) {
    static take plan[CELLS];
    int planned = 0;
    int64_t left = qty;
    for (int64_t i = 0; i < n_bins && left > 0; i++) {
        if (bins[i].sku != sku || bins[i].stock <= 0) continue;
        int64_t k = bins[i].stock < left ? bins[i].stock : left;
        plan[planned++] = (take){&bins[i], k};
        left -= k;
    }
    if (left > 0) return "short";
    *n = 0;
    for (int i = 0; i < planned; i++) {
        int st = shift(plan[i].b, -plan[i].n, TRIES);
        if (st != GRIDLINE_OK) {
            put_back(taken, *n);
            return GL_KINDS[st];
        }
        taken[(*n)++] = plan[i];
    }
    return NULL;
}

/* Buys a label for the parcel; returns the status that ends trying. */
static int buy(const char *parcel, const char *carrier, const char *service, char *label) {
    char quote[PARCELPOST_TEXT_MAX];
    int st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
    int failed = 0;
    while (st == PARCELPOST_OK) {
        st = parcelpost_@@pp_buy_label(post, «quote», label);
        if (st == PARCELPOST_RETRYABLE && ++failed < TRIES) {
            st = PARCELPOST_OK;
        } else if (st == PARCELPOST_EXPIRED) {
            st = parcelpost_@@pp_get_quote(post, «parcel, carrier, service», quote);
        } else {
            return st;
        }
    }
    return st;
}

static void void_label(const char *label) {
    int64_t refund = 0;
    int st;
    while ((st = parcelpost_@@pp_void_label(post, «label», &refund)) == PARCELPOST_RETRYABLE) {
    }
    check(st);
}

static int withdraw(int64_t amount) {
    quant_qty q = qty_of(amount, "ct"), left;
    for (int n = 1;; n++) {
        int st = quant_@@qu_withdraw(units, «value, q», &left);
        if (st != QUANT_BUSY || n == TRIES) return st;
    }
}

static void refund(int64_t amount) {
    quant_qty q = qty_of(amount, "ct"), held;
    int st;
    while ((st = quant_@@qu_deposit(units, «value, q», &held)) == QUANT_BUSY) {
    }
    check(st);
}

/* Posts the draft. Returns a ledger status; *seq is 0 when no post committed. */
static int post_draft(int64_t draft, const char *key, int64_t *seq) {
    for (int n = 0; n < TRIES; n++) {
        int st = ledger_@@lg_post(books, «draft, key, date», seq);
        if (st != LEDGER_RETRYABLE) return st;
    }
    /* A retryable failure may hide a commit, and only the key can tell. */
    int st = ledger_@@lg_entry_by_key(books, «key», seq);
    if (st == LEDGER_NOT_FOUND) {
        *seq = 0;
        return LEDGER_OK;
    }
    return st;
}

/* Books the order. Returns NULL with the sequence number in *seq, or the kind
   of the failure. */
static const char *book(const char *key, const char *carrier, int64_t cost, int64_t price, int64_t *seq) {
    int64_t draft = 0;
    check(ledger_@@lg_new_draft(books, «"ord"», &draft));
    char shipping[FIELD + 16];
    snprintf(shipping, sizeof shipping, "shipping:%s", carrier);
    const char *names[] = {"cogs", "inventory", shipping, "postage"};
    const int64_t amounts[] = {cost, -cost, price, -price};
    int st = LEDGER_OK;
    for (int i = 0; i < 4 && st == LEDGER_OK; i++) {
        const char *name = names[i];
        int64_t amount = amounts[i];
        st = ledger_@@lg_draft_add(books, «draft, name, amount»);
    }
    *seq = 0;
    if (st == LEDGER_OK) st = post_draft(draft, key, seq);
    if (st == LEDGER_OK && *seq != 0) return NULL;
    check(ledger_@@lg_draft_discard(books, «draft»));
    return st != LEDGER_OK ? LG_KINDS[st] : "retryable";
}

static void order(char f[9][FIELD], char *result) {
    const char *oid = f[0], *dst = f[3], *carrier = f[7], *service = f[8];
    int64_t sku = strtoll(f[1], NULL, 10), qty = strtoll(f[2], NULL, 10);
    int64_t length = strtoll(f[4], NULL, 10), width = strtoll(f[5], NULL, 10), height = strtoll(f[6], NULL, 10);
    char key[FIELD + 8];
    snprintf(key, sizeof key, "ord:%s", oid);
    int64_t seq = 0;
    int st = ledger_@@lg_entry_by_key(books, «key», &seq);
    if (st == LEDGER_OK) {
        snprintf(result, RESULT, "booked %" PRId64, seq);
        return;
    }
    if (st != LEDGER_NOT_FOUND) {
        snprintf(result, RESULT, "%s", LG_KINDS[st]);
        return;
    }
    const item *it = item_of(sku);
    if (it->status != QUANT_OK) {
        snprintf(result, RESULT, "%s", QU_KINDS[it->status]);
        return;
    }
    quant_qty total_mass, weight, total_cost, cost;
    st = quant_@@qu_scale(units, «it->mass, qty, 1, "exact"», &total_mass);
    if (st == QUANT_OK) st = quant_@@qu_convert(units, «total_mass, "g", "ceil"», &weight);
    if (st == QUANT_OK) st = quant_@@qu_scale(units, «it->cost, qty, 1, "exact"», &total_cost);
    if (st == QUANT_OK) st = quant_@@qu_convert(units, «total_cost, "ct", "exact"», &cost);
    if (st != QUANT_OK) {
        snprintf(result, RESULT, "%s", QU_KINDS[st]);
        return;
    }
    static take taken[CELLS];
    int n_taken = 0;
    const char *why = take_stock(sku, qty, taken, &n_taken);
    if (why) {
        snprintf(result, RESULT, "%s", why);
        return;
    }
    char parcel[PARCELPOST_TEXT_MAX], label[PARCELPOST_TEXT_MAX];
    st = parcelpost_@@pp_create_parcel(post, «account, weight.amount, length, width, height», parcel);
    if (st != PARCELPOST_OK) {
        put_back(taken, n_taken);
        snprintf(result, RESULT, "%s", PP_KINDS[st]);
        return;
    }
    st = parcelpost_@@pp_set_route(post, «parcel, dock, dst»);
    if (st == PARCELPOST_OK) st = buy(parcel, carrier, service, label);
    if (st != PARCELPOST_OK) {
        check(parcelpost_@@pp_cancel_parcel(post, «parcel»));
        put_back(taken, n_taken);
        snprintf(result, RESULT, "%s", PP_KINDS[st]);
        return;
    }
    int64_t price = 0;
    check(parcelpost_@@pp_label_price(post, «label», &price));
    st = withdraw(cost.amount);
    if (st != QUANT_OK) {
        snprintf(result, RESULT, "unvalued %s", QU_KINDS[st]);
    } else if ((why = book(key, carrier, cost.amount, price, &seq)) != NULL) {
        refund(cost.amount);
        snprintf(result, RESULT, "voided %s", why);
    } else {
        shipped++;
        cost_sum += cost.amount;
        postage += price;
        snprintf(result, RESULT, "shipped %s %s weight %" PRId64 " cost %" PRId64 " price %" PRId64 " as %" PRId64,
                 parcel, label, weight.amount, cost.amount, price, seq);
        return;
    }
    void_label(label);
    check(parcelpost_@@pp_cancel_parcel(post, «parcel»));
    put_back(taken, n_taken);
}

int main(void) {
    grid = gridline_connect();
    units = quant_connect();
    post = parcelpost_connect();
    books = ledger_connect();
    static char line[1024];
    static char orders[1024][9][FIELD];
    int n_orders = 0;
    while (fgets(line, sizeof line, stdin)) {
        char word[FIELD], a[FIELD] = "";
        if (sscanf(line, "%63s %63s", word, a) < 1) continue;
        if (strcmp(word, "order") == 0 && n_orders < 1024) {
            char(*f)[FIELD] = orders[n_orders];
            if (sscanf(line, "%*s %63s %63s %63s %63s %63s %63s %63s %63s %63s", f[0], f[1], f[2], f[3], f[4], f[5], f[6],
                       f[7], f[8]) == 9)
                n_orders++;
        } else if (strcmp(word, "account") == 0) {
            snprintf(account, sizeof account, "%s", a);
        } else if (strcmp(word, "dock") == 0) {
            snprintf(dock, sizeof dock, "%s", a);
        } else if (strcmp(word, "map") == 0) {
            snprintf(map, sizeof map, "%s", a);
        } else if (strcmp(word, "value") == 0) {
            snprintf(value, sizeof value, "%s", a);
        } else if (strcmp(word, "date") == 0) {
            date = strtoll(a, NULL, 10);
        }
    }
    int st = setup();
    if (st != GRIDLINE_OK) {
        printf("map: %s\n", GL_KINDS[st]);
    } else {
        static char result[RESULT];
        for (int i = 0; i < n_orders; i++) {
            order(orders[i], result);
            printf("%s: %s\n", orders[i][0], result);
        }
        quant_qty held;
        char text[QUANT_TEXT_MAX + 1];
        st = quant_@@qu_load(units, «value», &held);
        if (st == QUANT_OK) st = quant_@@qu_format(units, «held», text);
        printf("shipped %" PRId64 " cost %" PRId64 " postage %" PRId64 " value %s\n", shipped, cost_sum, postage,
               st == QUANT_OK ? text : QU_KINDS[st]);
    }
    gridline_disconnect(grid);
    quant_disconnect(units);
    parcelpost_disconnect(post);
    ledger_disconnect(books);
    return 0;
}
