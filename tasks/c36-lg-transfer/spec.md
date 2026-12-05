# ledger: transfers across currencies

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that posts money transfers between
accounts through the library, converting between currencies where the two
accounts differ. Connect once: the tests check the library's final state,
and a run may make at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One transfer per line:

```
KEY DATE FROM TO AMOUNT
```

KEY is the transfer's idempotency key, DATE is `YYYY-MM-DD`, FROM and TO are
account names, and AMOUNT is in FROM's currency's major units: digits,
optionally followed by a `.` and more digits. With scale 2, `12.5` is 1250
minor units; with scale 0, `300` is 300.

## Output

Handle the transfers in order, and for each print one line starting with
`KEY: `:

1. Look the key up with @@lg_entry_by_key. If an entry has it, print
   `KEY: exists SEQ` with its sequence number and go to the next transfer.
2. Find FROM's currency and its scale, then TO's currency and its scale.
3. Convert AMOUNT to minor units A. If it has more digits after the point
   than the scale, or A is 0, print `KEY: bad amount`.
4. If the currencies are the same, B is A. Otherwise B is A converted from
   FROM's currency to TO's with @@lg_convert; if B is 0, print
   `KEY: too small`.
5. If the currencies differ, the transfer passes through two trading
   accounts named `fx_` and the lowercase currency code, such as `fx_usd`:
   an `equity` account in that currency. Open any that does not exist yet,
   FROM's currency first.
6. Open a draft with the memo `transfer` and add the lines FROM -A, then,
   only if the currencies differ, FROM's trading account A and TO's trading
   account -B, then TO B. Post it with the key and the date as the integer
   `YYYYMMDD`, and print `KEY: posted SEQ AMOUNT_A CODE_A -> AMOUNT_B CODE_B`,
   with A and B in major units: the minor units with a decimal point placed
   by the currency's scale (no point with scale 0) and their currency codes.

When a library call fails, print `KEY: KIND`, where KIND is the failure's
kind as the reference names it (`invalid`, `not_found`, `conflict`,
`closed`, and so on), and go on. Use the library for every check: do not
validate keys, names or dates yourself. A failed transfer must leave no
draft open; a trading account opened for it stays.

After the last transfer print `posted P failed F skipped S`: how many were
posted, failed, and skipped because their key existed.

Ask for each account's currency, each currency's scale and whether each
trading account exists at most once per run.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
t1 2026-03-02 assets:bank euro:bank 100
t2 2026-03-02 euro:bank assets:cash 0.5
fx:0203 2026-03-03 assets:bank euro:bank 1
```

Output:
```
t1: posted 118 100.00 USD -> 92.17 EUR
t2: posted 119 0.50 EUR -> 0.54 USD
fx:0203: exists 8
posted 2 failed 0 skipped 1
```

Input:
```
t3 2026-03-04 assets:bank yen:wallet 25.60
t4 2026-03-04 yen:wallet assets:bank 1
t5 2026-03-05 yen:wallet euro:bank 100
```

Output:
```
t3: posted 118 25.60 USD -> 4000 JPY
t4: posted 119 1 JPY -> 0.01 USD
t5: not_found
posted 2 failed 1 skipped 0
```

Input:
```
m0 2026-03-01 euro:bank assets:bank 1.00
m1 2026-03-02 euro:bank assets:bank 3
m2 2026-03-03 assets:bank euro:bank 0.05
m3 2026-03-04 assets:bank euro:bank 0.06
m4 2026-03-05 assets:bank yen:wallet 0.08
m5 2026-03-06 assets:bank yen:wallet 0.24
m6 2026-03-07 yen:wallet assets:bank 3
m7 2026-03-08 assets:bank expenses:old 1
m8 2026-03-09 assets:bank euro:bank 0
```

Output:
```
m0: posted 118 1.00 EUR -> 1.08 USD
m1: posted 119 3.00 EUR -> 3.26 USD
m2: posted 120 0.05 USD -> 0.05 EUR
m3: posted 121 0.06 USD -> 0.06 EUR
m4: posted 122 0.08 USD -> 12 JPY
m5: posted 123 0.24 USD -> 38 JPY
m6: posted 124 3 JPY -> 0.02 USD
m7: closed
m8: bad amount
posted 7 failed 2 skipped 0
```
