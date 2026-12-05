# ledger

ledger keeps double-entry books. Money is always an integer number of a
currency's minor units (cents for a currency with scale 2); there are no
fractions anywhere. Accounts form a chart; a journal entry is a set of lines
that move money between accounts and must balance; entries are numbered by a
sequence number from 1 and are never changed or deleted, only reversed.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns, whether it succeeds or fails.

## Names and values

- A currency code is three letters `A`-`Z`, as in `USD`. A currency has a
  scale from 0 to 4: the number of minor-unit digits after the decimal point.
  There are at most 16 currencies.
- An account name is 1 to 4 segments joined by `:`, at most 48 characters in
  all; a segment is a lowercase letter followed by up to 15 characters from
  `a-z`, `0-9` and `_`. `assets:bank:main` is the child of `assets:bank`.
- An account type is one of `asset`, `liability`, `equity`, `income`,
  `expense`. An account has one type and one currency, fixed when it opens.
- A key is 1 to 40 characters from `a-z`, `0-9`, `_`, `.`, `:` and `-`,
  starting with a letter or digit. Functions that take an optional key take
  the empty string for none.
- A memo is 1 to 32 characters from `a-z`, `0-9`, `_`, `.`, `:` and `-`.
- A date is an integer `YYYYMMDD` with year 1900 to 2999, month 1 to 12 and
  day 1 to 31 (no calendar check). A period is a month, an integer `YYYYMM`
  with the same ranges; a date's period is the date divided by 100.
- An amount is an integer with absolute value at most 10^9. A line's amount is
  positive for a debit and negative for a credit.
- A sequence number names an entry: 1 is the first entry, and the last is
  @@lg_last_seq. A balance "as of" sequence number N counts entries 1 to N;
  N may be 0 to the last sequence number.
- Lists that page take `after` and `limit`: they return items that sort after
  `after`, at most `limit` of them, where `limit` must be 1 to 100. Text sorts
  bytewise; for names and keys, `after` may be any text, and the empty string
  starts from the beginning.

## Checks

Every function checks in the same order: first every malformed argument fails
with `invalid`; then anything named that does not exist fails with
`not_found`; then the function's own checks run in the order its description
gives them. A failed call changes nothing, unless its description says
otherwise.

## Currencies and rates

A rate converts minor units of one currency (the base) into minor units of
another (the quote): `amount * num / den`, rounded to the nearest integer,
with an exact half rounded to the even neighbour; a negative amount converts
as the negation of its absolute value. Rates are directed: a rate from `USD`
to `EUR` says nothing about `EUR` to `USD`.

### @@lg_add_currency(«code, scale»)

Adds a currency. Fails with `conflict` if it exists, then with `conflict` if
there are already 16.

### @@lg_currency_scale(«code»)

Returns the currency's scale.

### @@lg_currencies()

Returns every currency code, in ascending order.

### @@lg_drop_currency(«code»)

Removes a currency. Fails with `conflict` if an account uses it, then with
`conflict` if a rate names it.

### @@lg_set_rate(«base, quote, num, den»)

Sets the rate from base to quote, replacing any earlier one. `num` and `den`
must be 1 to 10^6, and base and quote must differ, or it fails with `invalid`.

### @@lg_rate(«base, quote»)

Returns the rate from base to quote as the pair `num`, `den`. Fails with
`not_found` if there is none.

### @@lg_drop_rate(«base, quote»)

Removes the rate from base to quote. Fails with `not_found` if there is none.

### @@lg_convert(«base, quote, amount»)

Converts an amount (which may be 0) from base to quote with the rate from base
to quote, as above. Converting a currency to itself returns the amount.
Fails with `not_found` if there is no rate.

## Accounts

### @@lg_open_account(«name, kind, currency»)

Opens an account of type `kind` in `currency`. An account below the top
level needs its parent: a missing parent fails with `not_found`. Then fails
with `conflict` if the account exists (open or closed); with `conflict` if the
parent's type or currency differs; with `closed` if the parent is closed.

### @@lg_account_type(«name»)

Returns the account's type.

### @@lg_account_currency(«name»)

Returns the account's currency code.

### @@lg_account_exists(«name»)

Whether the account exists, open or closed.

### @@lg_account_closed(«name»)

Whether the account is closed.

### @@lg_close_account(«name»)

Closes an account, so no draft or entry may use it. Fails with `conflict` if
it is already closed; with `conflict` if its own balance is not zero; with
`conflict` if any account below it is open.

### @@lg_reopen_account(«name»)

Reopens a closed account. Fails with `conflict` if it is open; with `closed`
if its parent is closed.

### @@lg_children(«parent, after, limit»)

The names of the accounts directly below `parent`, open or closed, in
ascending order, paged. `parent` is an account name, or the empty string for
the top-level accounts.

### @@lg_accounts(«after, limit»)

The names of all accounts, open or closed, in ascending order, paged.

## Drafts

An entry is built in a draft: a numbered, unposted list of lines, at most one
per account and at most 20 in all, kept in the order they were added. A new
draft is numbered one above the highest draft number the client has seen (1
if none), so numbers are not reused. At most 8 drafts may be open; a
draft stays open, and is saved with the store, until it is posted or
discarded.

### @@lg_new_draft(«memo»)

Opens an empty draft with the memo its entry will carry and returns its
number. Fails with `conflict` if 8 drafts are open.

### @@lg_draft_add(«draft, account, amount»)

Adds a line. The amount must not be 0 (`invalid`). Then fails with `closed`
if the account is closed; with `conflict` if the account already has a line
on the draft; with `conflict` if the draft has 20 lines.

### @@lg_draft_remove(«draft, account»)

Removes the account's line from the draft. Fails with `not_found` if the
account has no line on it.

### @@lg_draft_lines(«draft»)

The draft's lines in order, as account and amount pairs.

### @@lg_draft_imbalance(«draft, currency»)

The sum of the amounts of the draft's lines whose accounts are in
`currency`: what the draft lacks to balance in that currency, negated.

### @@lg_draft_discard(«draft»)

Discards a draft.

### @@lg_drafts()

The numbers of the open drafts, in ascending order.

## Posting

### @@lg_post(«draft, key, date»)

Posts a draft as the next entry, dated `date`, and returns its sequence
number; the draft is gone. `key` is an idempotency key, or empty for none.

If an entry already has the key, returns that entry's sequence number and
changes nothing: the draft is neither checked nor used, and stays open if it
exists. This check comes after the `invalid` checks and before the draft's
`not_found`.

Otherwise fails with `closed` if the date's period is closed; with `invalid`
if the draft has fewer than 2 lines; with `closed` if a line's account is
closed; with `unbalanced` unless, for every currency, the amounts of the lines
in that currency sum to 0.

A post that passes every check is a commit attempt, and the store may refuse
it: then it fails with `retryable`. A `retryable` failure may come after the
entry was in fact committed and the draft consumed; posting again with the
same key then returns that entry. Without a key there is no way to tell.

### @@lg_reverse(«seq, key, date»)

Posts the reversal of entry `seq`, dated `date`: the same lines with every
amount negated, and the same memo. Returns its sequence number. The key works
as in @@lg_post, checked at the same point. Then fails with `invalid` if
`date` is before the entry's date; with `closed` if the date's period is
closed; with `conflict` if the entry has already been reversed; with `closed`
if a line's account is closed. A reversal is itself an entry and can be
reversed. A reverse that passes every check is a commit attempt, as in
@@lg_post, and may fail with `retryable` in the same two ways.

## Entries

### @@lg_entry_by_key(«key»)

The sequence number of the entry with this key. The key must not be empty
(`invalid`). Fails with `not_found` if no entry has it.

### @@lg_entry_date(«seq»)

The entry's date.

### @@lg_entry_memo(«seq»)

The entry's memo.

### @@lg_entry_key(«seq»)

The entry's key, or the empty string if it has none.

### @@lg_entry_lines(«seq»)

The entry's lines in order, as account and amount pairs.

### @@lg_entry_reverses(«seq»)

The sequence number of the entry this one reverses, or 0.

### @@lg_entry_reversed_by(«seq»)

The sequence number of the entry that reverses this one, or 0.

### @@lg_last_seq()

The sequence number of the last entry, or 0 if there is none.

### @@lg_entries_dated(«first, last, after, limit»)

The sequence numbers greater than `after` of the entries dated `first` to
`last` inclusive, in ascending order, at most `limit` of them. Fails with
`invalid` if `first` is after `last`.

### @@lg_keys(«prefix, after, limit»)

The keys that start with `prefix` (which may be empty) and sort after
`after`, in ascending order, paged, each as a key and sequence number pair.
`prefix` is not checked as a key.

## Balances

### @@lg_balance(«account, as_of»)

The sum of the amounts of the account's own lines in entries 1 to `as_of`.

### @@lg_rollup(«account, as_of»)

The same sum over the account and every account below it.

### @@lg_register(«account, after, limit»)

The account's own lines in entries with sequence numbers greater than
`after`, in ascending order, at most `limit` of them, each as a sequence
number and amount pair.

## Periods

### @@lg_close_period(«period»)

Closes a period: no entry may then be dated in it. Fails with `conflict` if
it is already closed.

### @@lg_reopen_period(«period»)

Reopens a closed period. Fails with `conflict` if it is open.

### @@lg_period_closed(«period»)

Whether the period is closed.

### @@lg_closed_periods(«after, limit»)

The closed periods greater than `after`, in ascending order, paged.

## Errors

`invalid`, `not_found`, `conflict`, `unbalanced`, `closed`, `retryable`.
Messages are for people; programs should branch on the kind only.
