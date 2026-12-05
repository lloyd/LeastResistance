# ledger: month-end close

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that closes months of the books:
it moves each month's income and expenses into retained earnings with a
closing entry, then closes the period. Connect once: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One period per line, as the integer `YYYYMM`.

## Output

Before the first period, ask for the currency of the account
`equity:retained` and that currency's scale. If either call fails, print
`equity:retained: KIND` and stop.

Then handle the periods in order, and for each print one line starting with
`PERIOD: `:

1. If the period is closed (@@lg_period_closed), print `PERIOD: already closed`.
2. The closing entry's key is `close:PERIOD`, as in `close:202601`. If an
   entry has that key, a run before this one posted it: print
   `PERIOD: entry SEQ exists` with its sequence number, close the period, and
   go on.
3. Otherwise find the period's entries: the library does no calendar check,
   so they are the entries dated `PERIOD01` to `PERIOD31`. Page through them
   with @@lg_entries_dated in pages of 100, each call continuing after the
   last sequence number of the one before, until a page comes back short.
   Sum the amounts of their lines by account, counting only accounts of type
   `income` or `expense` in the retained earnings currency. Accounts whose
   sum is 0 take no further part.
4. If no account is left, print `PERIOD: no entry` and close the period.
5. Otherwise open a draft with the memo `closing`. Add, for each account left
   in ascending order of name, a line with its sum negated; then, unless it
   is 0, a line for `equity:retained` with the total of the sums. Post it
   with the key, dated the period's last calendar day (February has 29 days
   in years divisible by 4, except years divisible by 100 but not by 400).
   Close the period and print `PERIOD: entry SEQ profit AMOUNT CODE`: the
   entry's sequence number, the total of the sums negated, and the retained
   earnings currency. AMOUNT is in major units: the minor units with a
   decimal point placed by the scale (none with scale 0), with a leading `-`
   if negative.

When a library call fails, print `PERIOD: KIND`, where KIND is the failure's
kind as the reference names it (`invalid`, `not_found`, `conflict`,
`closed`, and so on), and go on; the period stays open, and no draft may be
left open. Use the library for every check: do not validate periods
yourself.

Ask for each account's type, and each income or expense account's currency,
at most once per run.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
202601
202601
```

Output:
```
202601: entry 127 profit 1663.10 USD
202601: already closed
```

Input:
```
202512
202602
202613
202608
```

Output:
```
202512: already closed
202602: entry 127 profit 3200.00 USD
202613: invalid
202608: no entry
```

Input:
```
202802
202605
202604
202607
```

Output:
```
202802: entry 127 profit 0.00 USD
202605: entry 122 exists
202604: closed
202607: no entry
```
