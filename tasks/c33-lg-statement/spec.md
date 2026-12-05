# ledger: account statements

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that prints a statement for each
account named on standard input, reading everything through the library.
Connect once: the tests check the library's final state, and a run may make
at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One account name per line.

## Output

For each name, look up the account's currency with @@lg_account_currency.
If that fails, print one line, `NAME: invalid` for a malformed name or
`NAME: not found` for an account that does not exist, and go on.

Otherwise print `NAME CODE`, where CODE is its currency, then one line for
each of the account's own lines in every entry, in sequence order:

```
SEQ DATE AMOUNT BALANCE
```

SEQ is the entry's sequence number, DATE its date as `YYYY-MM-DD`, AMOUNT the
line's amount and BALANCE the running total of the account's amounts so far,
starting from 0. Finish with `lines N balance BALANCE`, where N is how many
lines were printed for the account and BALANCE the final total.

Amounts are printed in the currency's major units: the minor units with a
decimal point placed by the currency's scale, so with scale 2, 12345 is
`123.45`, -5 is `-0.05` and 0 is `0.00`; with scale 0 there is no point. A
negative amount starts with `-`.

Read an account's lines with @@lg_register in pages of 100, each call
continuing after the last sequence number of the one before, until a page
comes back short. Ask for each currency's scale once and each entry's date
once, however many statements show it.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
liabilities:card
euro:bank
```

Output:
```
liabilities:card USD
4 2026-01-09 -86.45 -86.45
9 2026-02-10 -123.50 -209.95
10 2026-02-12 123.50 -86.45
13 2026-02-28 86.45 0.00
lines 4 balance 0.00
euro:bank EUR
2 2026-01-02 1200.00 1200.00
8 2026-02-03 460.85 1660.85
lines 2 balance 1660.85
```

Input:
```
yen:wallet
expenses:nope
Expenses:food
income:salary
```

Output:
```
yen:wallet JPY
11 2026-02-14 30000 30000
lines 1 balance 30000
expenses:nope: not found
Expenses:food: invalid
income:salary USD
5 2026-01-15 -3200.00 -3200.00
12 2026-02-15 -3200.00 -6400.00
lines 2 balance -6400.00
```

Input:
```
expenses:old
assets
fx_eur
```

Output:
```
expenses:old USD
lines 0 balance 0.00
assets USD
lines 0 balance 0.00
fx_eur EUR
8 2026-02-03 -460.85 -460.85
lines 1 balance -460.85
```
