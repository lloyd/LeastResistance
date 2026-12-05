# parcelpost

parcelpost is a shipping service. Accounts hold prepaid funds and addresses.
A parcel belongs to an account; it gets a route between two of the account's
addresses, a quote from a carrier, a label bought with that quote, and then
moves through a tracking state machine as it is picked up and scanned.
Amounts are integer cents, weights integer grams, sizes integer centimetres.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns, whether it succeeds or fails.

## Names and identifiers

- An account name is 1 to 16 characters from `a-z`, `0-9` and `_`.
- Records get identifiers made of a letter and a number from one shared
  sequence: addresses `A12`, parcels `P13`, labels `L14`, pickups `K15`.
  Quotes are numbered on their own: `Q1`, `Q2`, ... within one connection.
  An identifier is its letter followed by a number without leading zeros
  (at most 9 digits); anything else, including an identifier of the wrong
  kind, is malformed.
- A carrier or service name is 1 to 16 characters from `a-z`.
- A place or reason is 1 to 16 characters from `a-z`, `0-9` and `_`.
- A tracking number is the label's carrier in upper case followed by the
  label's number padded to at least 6 digits: label `L14` from carrier
  `atlas` has tracking number `ATLAS000014`.
- A parcel status is one of `created`, `labeled`, `in_transit`,
  `out_for_delivery`, `delivered`, `held`, `lost`, `cancelled`.

## Checks and errors

Checks run in this order: any malformed argument fails with `invalid`
(this includes every number outside its stated range); then any record an
argument names that does not exist fails with `not_found`; then the
function's own checks, in the order its section lists them. A call that
fails changes nothing, except where its section says it counts an attempt.

Error kinds:

- `invalid`: a malformed argument.
- `not_found`: a named record does not exist, or a lookup finds nothing.
- `conflict`: the record is not in a state that allows the call.
- `denied`: the account is closed, or a record belongs to another account.
- `bad_address`: an address fails validation.
- `unavailable`: the carrier is down.
- `expired`: the quote has expired.
- `insufficient`: the account's balance is too low.
- `retryable`: a transient failure; the same call may succeed if repeated.
- `illegal`: the parcel's status does not allow the tracking transition.

Messages are for people; programs should branch on the kind only.

### Scripted failures

Some calls are attempts: each one that passes every other check counts one
attempt for the account it acts for, per kind of call, and the store may
script some attempts to fail with `retryable` (for example, the second label
purchase attempt for an account). A failed attempt changes nothing else; a
later attempt may succeed. The calls that count attempts are @@pp_buy_label,
@@pp_void_label and @@pp_complete_pickup.

## Accounts

A new account has balance 0 and is open. Every change to the balance appends
a ledger entry: an amount (positive or negative) and a memo, which is
`deposit`, `withdraw`, or the label's identifier.

### @@pp_open_account(«account»)

Creates an account. Fails with `conflict` if it exists.

### @@pp_close_account(«account»)

Closes the account. Fails with `conflict` if it is already closed, then
with `conflict` if its balance is not 0.

### @@pp_balance(«account»)

The account's balance.

### @@pp_account_status(«account»)

`open` or `closed`.

### @@pp_deposit(«account, amount»)

Adds 1 to 1000000000 cents and returns the new balance. Fails with `denied`
if the account is closed.

### @@pp_withdraw(«account, amount»)

Takes 1 to 1000000000 cents and returns the new balance. Fails with `denied`
if the account is closed, then with `insufficient` if the balance is lower
than the amount.

### @@pp_list_accounts(«after, limit»)

Account names that sort after `after` (bytewise; empty means from the start;
not checked as a name), in ascending order, at most `limit` (1 to 50).

### @@pp_ledger(«account, offset, limit»)

The account's ledger entries from position `offset` (0 or more; the first
entry is at 0), at most `limit` (1 to 50) of them, oldest first, as amount
and memo pairs. An offset at or past the end gives an empty list.

### @@pp_ledger_size(«account»)

The number of ledger entries.

## Addresses

An address belongs to an account and has a country, a postal code and a
city. The store has a table of countries: each has a code, the number of
digits its postal codes have, and a zone number.

### @@pp_add_address(«account, country, postal, city»)

Validates and saves an address; returns its identifier. Fails with `denied`
if the account is closed, then with `bad_address` if the country is not in
the table, the postal code is not exactly the country's number of digits
`0-9`, or the city is not 1 to 20 characters from `a-z`.

### @@pp_check_address(«country, postal, city»)

Validates an address as @@pp_add_address does without saving it; returns the
country's zone.

### @@pp_address_zone(«address»)

The zone of the address's country.

### @@pp_address_owner(«address»)

The account the address belongs to.

### @@pp_list_addresses(«account, offset, limit»)

The account's address identifiers in ascending order from position `offset`
(0 or more), at most `limit` (1 to 50).

### @@pp_remove_address(«address»)

Deletes the address. Fails with `conflict` if a parcel that is not
cancelled routes from or to it, or an open pickup is at it.

## Parcels

A new parcel has status `created`, no route, and one tracking event,
`create`. Its weight is 1 to 70000 grams and each side 1 to 200 cm.
Its billable weight is the larger of its weight and its volume weight,
`length * width * height / 5` rounded up.

### @@pp_create_parcel(«account, weight, length, width, height»)

Creates a parcel; returns its identifier. Fails with `denied` if the
account is closed.

### @@pp_set_route(«parcel, from, to»)

Sets or replaces the parcel's route. Fails with `conflict` if its status is
not `created`, then with `denied` if either address belongs to another
account, then with `bad_address` if `from` and `to` are the same address.

### @@pp_parcel_status(«parcel»)

The parcel's status.

### @@pp_parcel_owner(«parcel»)

The account the parcel belongs to.

### @@pp_parcel_route(«parcel»)

The route as a pair of address identifiers, from and to. Fails with
`conflict` if the parcel has no route.

### @@pp_parcel_weight(«parcel»)

The parcel's weight.

### @@pp_billable_weight(«parcel»)

The parcel's billable weight.

### @@pp_resize_parcel(«parcel, weight, length, width, height»)

Replaces the parcel's weight and sides. Fails with `conflict` if its status
is not `created`.

### @@pp_cancel_parcel(«parcel»)

Sets the status to `cancelled` and records a `cancel` event. Fails with
`conflict` if the status is not `created`.

### @@pp_list_parcels(«account, status, offset, limit»)

The account's parcel identifiers in ascending order, only those with the
given status (empty means any; anything else that is not a status is
malformed), from position `offset` (0 or more), at most `limit` (1 to 50).

### @@pp_count_parcels(«account, status»)

How many of the account's parcels have the status (empty means any).

### @@pp_parcel_label(«parcel»)

The parcel's active label. Fails with `not_found` if it has none.

### @@pp_parcel_pickup(«parcel»)

The open pickup the parcel is on. Fails with `not_found` if none.

## Carriers and quotes

The store lists carriers, each up or down, and a rate table: for a carrier,
a service and a zone, a base price and a price per kilogram. A parcel's zone
is 1 plus the difference between its two addresses' zones (1 within one
zone). Its price is the base plus the per-kilogram price times its billable
weight in kilograms, rounded up: 1001 grams is 2 kilograms.

A quote fixes a price for one parcel, carrier and service. It is made on
some call; it expires once more than the store's quote lifetime (a number of
calls) have been made since: with a lifetime of 3, a quote made on call 10
can be used on calls 11 to 13 but not on call 14. It also expires if the
parcel's billable weight changes. Every function that takes a quote fails
with `expired` once it has expired, after the `not_found` check.

### @@pp_list_carriers()

Every carrier's name, in ascending order.

### @@pp_carrier_up(«carrier»)

Whether the carrier is up.

### @@pp_list_services(«carrier»)

The carrier's services (those in its rate table), in ascending order.

### @@pp_get_quote(«parcel, carrier, service»)

Makes a quote; returns its identifier. Fails with `conflict` if the parcel's
status is not `created`, then with `conflict` if it has no route, then with
`unavailable` if the carrier is down, then with `not_found` if the carrier
has no rate for that service and the parcel's zone.

### @@pp_quote_price(«quote»)

The quoted price.

### @@pp_quote_left(«quote»)

How many more calls may use the quote after this one.

### @@pp_quote_parcel(«quote»)

The quote's parcel.

### @@pp_quote_service(«quote»)

The quote's carrier and service, as a pair.

### @@pp_list_quotes(«parcel»)

The parcel's quotes that have not expired, oldest first.

## Labels

A label is bought with a quote. It is `active` until voided, then `void`.

### @@pp_buy_label(«quote»)

Buys a label at the quoted price for the quote's parcel and returns its
identifier. Fails with `conflict` if the parcel's status is not `created`,
then with `unavailable` if the carrier is down, then with `insufficient` if
the account's balance is below the price; then it counts an attempt and may
fail with `retryable`. On success the price is taken from the balance
(ledger memo: the label), the parcel's status becomes `labeled` and it
records a `label` event.

### @@pp_label_price(«label»)

The price paid for the label.

### @@pp_label_tracking(«label»)

The label's tracking number.

### @@pp_label_parcel(«label»)

The label's parcel.

### @@pp_label_status(«label»)

`active` or `void`.

### @@pp_label_carrier(«label»)

The label's carrier and service, as a pair.

### @@pp_void_label(«label»)

Voids an unused label and refunds it; returns the amount refunded. Fails
with `conflict` if the label is already void, then with `conflict` if the
parcel's status is not `labeled`, then with `conflict` if the parcel is on
an open pickup; then it counts an attempt and may fail with `retryable`. On
success the price goes back to the balance (ledger memo: the label), the
label becomes `void`, and the parcel returns to `created` with a `void`
event.

### @@pp_find_tracking(«tracking»)

The parcel whose active label has the tracking number. A tracking number is
malformed unless it is 1 to 16 letters `A-Z` followed by 6 to 9 digits.
Fails with `not_found` if no active label has it.

### @@pp_list_labels(«parcel»)

Every label of the parcel, active or void, oldest first.

## Pickups

A pickup collects an account's labeled parcels from one of its addresses on
a day (1 to 366). It is `open`, then `done` or `cancelled`.

### @@pp_create_pickup(«account, address, day»)

Creates an open pickup; returns its identifier. Fails with `denied` if the
account is closed, then with `denied` if the address belongs to another
account, then with `conflict` if an open pickup exists at that address on
that day.

### @@pp_pickup_add(«pickup, parcel»)

Adds the parcel to the pickup. Fails with `conflict` if the pickup is not
open, then with `denied` if the parcel belongs to another account, then with
`conflict` if the parcel's status is not `labeled`, then with `conflict` if
it is on an open pickup already, then with `conflict` if its route does not
start at the pickup's address.

### @@pp_pickup_remove(«pickup, parcel»)

Takes the parcel off the pickup. Fails with `conflict` if the pickup is not
open, then with `conflict` if the parcel is not on it.

### @@pp_pickup_parcels(«pickup»)

The pickup's parcels, in the order they were added.

### @@pp_pickup_status(«pickup»)

`open`, `done` or `cancelled`.

### @@pp_cancel_pickup(«pickup»)

Cancels the pickup and takes every parcel off it. Fails with `conflict` if
it is not open.

### @@pp_complete_pickup(«pickup»)

Collects the pickup; returns how many parcels were accepted. Fails with
`conflict` if it is not open, then with `conflict` if it has no parcels;
then it counts an attempt and may fail with `retryable`. On success each of
its parcels whose status is still `labeled` becomes `in_transit` with an
`accept` event at place `pickup`, and the pickup becomes `done`.

### @@pp_list_pickups(«account, offset, limit»)

The account's pickup identifiers in ascending order from position `offset`
(0 or more), at most `limit` (1 to 50).

## Tracking

A parcel's history is its list of events, numbered from 1, each an event
code and a place (`-` when it has none). Scans move a parcel by this table;
any other scan of a known code is `illegal`, and an unknown code is
malformed:

| code | from status | to status |
|---|---|---|
| `accept` | `labeled` | `in_transit` |
| `arrive` | `in_transit` | `in_transit` |
| `depart` | `in_transit` | `in_transit` |
| `out` | `in_transit` | `out_for_delivery` |
| `miss` | `out_for_delivery` | `in_transit` |
| `deliver` | `out_for_delivery` | `delivered` |
| `lose` | `in_transit` | `lost` |

Other calls record events too: `create`, `label`, `void`, `cancel`, `hold`
(place: the reason), `release`, and `return` on the original parcel (place:
the return parcel's identifier).

### @@pp_scan(«parcel, event, place»)

Records a scan at a place; returns the new status. Fails with `illegal` if
the table has no row for the event code and the parcel's status.

### @@pp_history(«parcel, after, limit»)

The parcel's events numbered after `after` (0 or more), at most `limit`
(1 to 20) of them, in order, as code and place pairs.

### @@pp_event_count(«parcel»)

The number of events in the parcel's history.

### @@pp_hold(«parcel, reason»)

Holds the parcel: its status becomes `held` and it records a `hold` event.
Fails with `illegal` unless its status is `in_transit` or
`out_for_delivery`.

### @@pp_release(«parcel»)

Releases a held parcel to the status it had before the hold, records a
`release` event, and returns that status. Fails with `illegal` unless its
status is `held`.

### @@pp_hold_reason(«parcel»)

Why a held parcel is held. Fails with `conflict` unless its status is
`held`.

### @@pp_create_return(«parcel»)

Creates a return for a delivered parcel: a new parcel of the same account,
weight and sides, routed back from the original's destination to its
origin. Returns the new parcel's identifier. Fails with `conflict` if the
parcel's status is not `delivered`, then with `conflict` if it has a return
that is not cancelled.

### @@pp_return_of(«parcel»)

The parcel's latest return. Fails with `not_found` if it has none.
