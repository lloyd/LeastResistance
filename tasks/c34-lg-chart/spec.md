# ledger: chart of accounts with rolled-up balances

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that prints the chart of accounts,
or one branch of it, with each account's rolled-up balance as of a point in
the journal. Connect once: the tests check the library's final state, and a
run may make at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One query per line: `AS_OF` or `AS_OF ROOT`. AS_OF is a sequence number or
the word `last`, meaning the last entry's sequence number. ROOT is an account
name.

## Output

Call @@lg_last_seq once, before the first query. For each query, if AS_OF is
not a sequence number from 0 to the last one (or `last`), print
`as of AS_OF: invalid` and go on. Otherwise print `as of N`, with N the
sequence number, then the tree.

A tree is printed depth first: an account's line, then the trees of its
children in ascending order of name. An account's line is two spaces for
each level below the tree's root, then

```
NAME BALANCE CODE
```

with ` closed` appended if the account is closed. NAME is the full account
name, BALANCE its rolled-up balance (@@lg_rollup) as of N, and CODE its
currency. Amounts are printed in major units: the minor units with a decimal
point placed by the currency's scale, so with scale 2, 12345 is `123.45` and
-5 is `-0.05`; with scale 0 there is no point.

With ROOT, print the tree of ROOT only. If ROOT is malformed print
`ROOT: invalid`, and if it does not exist `ROOT: not found`, instead.

Without ROOT, print the tree of every top-level account, in ascending order,
then the totals: for each account type in the order `asset`, `liability`,
`equity`, `income`, `expense`, and within a type for each currency in
ascending order of code, a line `total TYPE CODE AMOUNT`, the sum of the
balances of the top-level accounts of that type and currency. Types and
currencies with no top-level account print nothing.

An account below another has its parent's type and currency, so ask for the
currency (and, without ROOT, the type) of the tree's roots only, and for each
currency's scale once. List children with @@lg_children in pages of 100,
each call continuing after the last name of the one before, until a page
comes back short.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
9 liabilities
13 expenses
```

Output:
```
as of 9
liabilities -209.95 USD
  liabilities:card -209.95 USD
as of 13
expenses 1536.90 USD
  expenses:food 86.90 USD
  expenses:old 0.00 USD closed
  expenses:rent 1450.00 USD
  expenses:travel 0.00 USD
```

Input:
```
last euro
200
5 Bad
5 assets:nope
```

Output:
```
as of 117
euro 1660.85 EUR
  euro:bank 1660.85 EUR
as of 200: invalid
as of 5
Bad: invalid
as of 5
assets:nope: not found
```

Input:
```
8
```

Output:
```
as of 8
assets 6249.55 USD
  assets:bank 6050.00 USD
  assets:cash 199.55 USD
equity -5000.00 USD
  equity:opening -5000.00 USD
  equity:retained 0.00 USD
euro 1660.85 EUR
  euro:bank 1660.85 EUR
expenses 1536.90 USD
  expenses:food 86.90 USD
  expenses:old 0.00 USD closed
  expenses:rent 1450.00 USD
  expenses:travel 0.00 USD
fx_eur -460.85 EUR
fx_usd 500.00 USD
income -3200.00 USD
  income:salary -3200.00 USD
liabilities -86.45 USD
  liabilities:card -86.45 USD
opening_eur -1200.00 EUR
opening_jpy 0 JPY
yen 0 JPY
  yen:wallet 0 JPY
total asset EUR 1660.85
total asset JPY 0
total asset USD 6249.55
total liability USD -86.45
total equity EUR -1660.85
total equity JPY 0
total equity USD -4500.00
total income USD -3200.00
total expense USD 1536.90
```
