/* parcelpost: a shipping service with a tracking state machine. See parcelpost.md. */
#ifndef PARCELPOST_H
#define PARCELPOST_H

#include <stdbool.h>
#include <stdint.h>

enum {
    PARCELPOST_OK = 0,
    PARCELPOST_INVALID = 1,
    PARCELPOST_NOT_FOUND = 2,
    PARCELPOST_CONFLICT = 3,
    PARCELPOST_DENIED = 4,
    PARCELPOST_BAD_ADDRESS = 5,
    PARCELPOST_UNAVAILABLE = 6,
    PARCELPOST_EXPIRED = 7,
    PARCELPOST_INSUFFICIENT = 8,
    PARCELPOST_RETRYABLE = 9,
    PARCELPOST_ILLEGAL = 10,
};

/* Every text the library hands back (identifiers, names, statuses, event
   codes, places, memos, tracking numbers) fits in PARCELPOST_TEXT_MAX bytes
   with its NUL, so a char[PARCELPOST_TEXT_MAX] holds any. A function with a
   char *out parameter writes such a text there. */
#define PARCELPOST_TEXT_MAX 32

typedef struct parcelpost_client parcelpost_client;

typedef struct {
    char text[PARCELPOST_TEXT_MAX];
} parcelpost_text;

/* A route (from, to), a carrier and service, or an event (code, place). */
typedef struct {
    char first[PARCELPOST_TEXT_MAX];
    char second[PARCELPOST_TEXT_MAX];
} parcelpost_pair;

typedef struct {
    int64_t amount;
    char memo[PARCELPOST_TEXT_MAX];
} parcelpost_entry;

/* Lists. A paged function (one with a limit) writes at most limit items to
   out, which must hold limit of them; *count gets how many it wrote. Any
   other list function takes cap, how many items out holds: it writes at most
   cap of them, and *count gets the full length of the list, which may be
   more than cap. */

/* Loads the store. Not counted as a call. Never NULL. */
parcelpost_client *parcelpost_connect(void);
void parcelpost_disconnect(parcelpost_client *c);

/* Accounts */
int parcelpost_@@pp_open_account(parcelpost_client *c, «const char *account»);
int parcelpost_@@pp_close_account(parcelpost_client *c, «const char *account»);
int parcelpost_@@pp_balance(parcelpost_client *c, «const char *account», int64_t *balance);
int parcelpost_@@pp_account_status(parcelpost_client *c, «const char *account», char *status);
int parcelpost_@@pp_deposit(parcelpost_client *c, «const char *account, int64_t amount», int64_t *balance);
int parcelpost_@@pp_withdraw(parcelpost_client *c, «const char *account, int64_t amount», int64_t *balance);
int parcelpost_@@pp_list_accounts(parcelpost_client *c, «const char *after, int64_t limit», parcelpost_text *out, int64_t *count);
int parcelpost_@@pp_ledger(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_entry *out,
                         int64_t *count);
int parcelpost_@@pp_ledger_size(parcelpost_client *c, «const char *account», int64_t *count);

/* Addresses */
int parcelpost_@@pp_add_address(parcelpost_client *c, «const char *account, const char *country, const char *postal, const char *city»,
                              char *address);
int parcelpost_@@pp_check_address(parcelpost_client *c, «const char *country, const char *postal, const char *city», int64_t *zone);
int parcelpost_@@pp_address_zone(parcelpost_client *c, «const char *address», int64_t *zone);
int parcelpost_@@pp_address_owner(parcelpost_client *c, «const char *address», char *account);
int parcelpost_@@pp_list_addresses(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_text *out,
                                 int64_t *count);
int parcelpost_@@pp_remove_address(parcelpost_client *c, «const char *address»);

/* Parcels */
int parcelpost_@@pp_create_parcel(parcelpost_client *c, «const char *account, int64_t weight, int64_t length, int64_t width, int64_t height»,
                                char *parcel);
int parcelpost_@@pp_set_route(parcelpost_client *c, «const char *parcel, const char *from, const char *to»);
int parcelpost_@@pp_parcel_status(parcelpost_client *c, «const char *parcel», char *status);
int parcelpost_@@pp_parcel_owner(parcelpost_client *c, «const char *parcel», char *account);
int parcelpost_@@pp_parcel_route(parcelpost_client *c, «const char *parcel», parcelpost_pair *route);
int parcelpost_@@pp_parcel_weight(parcelpost_client *c, «const char *parcel», int64_t *weight);
int parcelpost_@@pp_billable_weight(parcelpost_client *c, «const char *parcel», int64_t *weight);
int parcelpost_@@pp_resize_parcel(parcelpost_client *c, «const char *parcel, int64_t weight, int64_t length, int64_t width, int64_t height»);
int parcelpost_@@pp_cancel_parcel(parcelpost_client *c, «const char *parcel»);
int parcelpost_@@pp_list_parcels(parcelpost_client *c, «const char *account, const char *status, int64_t offset, int64_t limit»,
                               parcelpost_text *out, int64_t *count);
int parcelpost_@@pp_count_parcels(parcelpost_client *c, «const char *account, const char *status», int64_t *count);
int parcelpost_@@pp_parcel_label(parcelpost_client *c, «const char *parcel», char *label);
int parcelpost_@@pp_parcel_pickup(parcelpost_client *c, «const char *parcel», char *pickup);

/* Carriers and quotes */
int parcelpost_@@pp_list_carriers(parcelpost_client *c, parcelpost_text *out, int64_t cap, int64_t *count);
int parcelpost_@@pp_carrier_up(parcelpost_client *c, «const char *carrier», bool *up);
int parcelpost_@@pp_list_services(parcelpost_client *c, «const char *carrier», parcelpost_text *out, int64_t cap, int64_t *count);
int parcelpost_@@pp_get_quote(parcelpost_client *c, «const char *parcel, const char *carrier, const char *service», char *quote);
int parcelpost_@@pp_quote_price(parcelpost_client *c, «const char *quote», int64_t *price);
int parcelpost_@@pp_quote_left(parcelpost_client *c, «const char *quote», int64_t *left);
int parcelpost_@@pp_quote_parcel(parcelpost_client *c, «const char *quote», char *parcel);
int parcelpost_@@pp_quote_service(parcelpost_client *c, «const char *quote», parcelpost_pair *offer);
int parcelpost_@@pp_list_quotes(parcelpost_client *c, «const char *parcel», parcelpost_text *out, int64_t cap, int64_t *count);

/* Labels */
int parcelpost_@@pp_buy_label(parcelpost_client *c, «const char *quote», char *label);
int parcelpost_@@pp_label_price(parcelpost_client *c, «const char *label», int64_t *price);
int parcelpost_@@pp_label_tracking(parcelpost_client *c, «const char *label», char *tracking);
int parcelpost_@@pp_label_parcel(parcelpost_client *c, «const char *label», char *parcel);
int parcelpost_@@pp_label_status(parcelpost_client *c, «const char *label», char *status);
int parcelpost_@@pp_label_carrier(parcelpost_client *c, «const char *label», parcelpost_pair *offer);
int parcelpost_@@pp_void_label(parcelpost_client *c, «const char *label», int64_t *refunded);
int parcelpost_@@pp_find_tracking(parcelpost_client *c, «const char *tracking», char *parcel);
int parcelpost_@@pp_list_labels(parcelpost_client *c, «const char *parcel», parcelpost_text *out, int64_t cap, int64_t *count);

/* Pickups */
int parcelpost_@@pp_create_pickup(parcelpost_client *c, «const char *account, const char *address, int64_t day», char *pickup);
int parcelpost_@@pp_pickup_add(parcelpost_client *c, «const char *pickup, const char *parcel»);
int parcelpost_@@pp_pickup_remove(parcelpost_client *c, «const char *pickup, const char *parcel»);
int parcelpost_@@pp_pickup_parcels(parcelpost_client *c, «const char *pickup», parcelpost_text *out, int64_t cap, int64_t *count);
int parcelpost_@@pp_pickup_status(parcelpost_client *c, «const char *pickup», char *status);
int parcelpost_@@pp_cancel_pickup(parcelpost_client *c, «const char *pickup»);
int parcelpost_@@pp_complete_pickup(parcelpost_client *c, «const char *pickup», int64_t *accepted);
int parcelpost_@@pp_list_pickups(parcelpost_client *c, «const char *account, int64_t offset, int64_t limit», parcelpost_text *out,
                               int64_t *count);

/* Tracking */
int parcelpost_@@pp_scan(parcelpost_client *c, «const char *parcel, const char *event, const char *place», char *status);
int parcelpost_@@pp_history(parcelpost_client *c, «const char *parcel, int64_t after, int64_t limit», parcelpost_pair *out,
                          int64_t *count);
int parcelpost_@@pp_event_count(parcelpost_client *c, «const char *parcel», int64_t *count);
int parcelpost_@@pp_hold(parcelpost_client *c, «const char *parcel, const char *reason»);
int parcelpost_@@pp_release(parcelpost_client *c, «const char *parcel», char *status);
int parcelpost_@@pp_hold_reason(parcelpost_client *c, «const char *parcel», char *reason);
int parcelpost_@@pp_create_return(parcelpost_client *c, «const char *parcel», char *parcel_out);
int parcelpost_@@pp_return_of(parcelpost_client *c, «const char *parcel», char *parcel_out);

#endif
