# ledger: post a batch of transactions

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that posts a batch of transactions
through the library, each exactly once, and reports what became of each.
Connect once: the tests check the library's final state, and a run may make
at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

A sequence of transactions, each a block of lines:

```
txn KEY DATE MEMO
ACCOUNT AMOUNT
ACCOUNT AMOUNT
...
end
```

KEY is the transaction's idempotency key, DATE is `YYYY-MM-DD` and MEMO the
entry's memo. Each following line until `end` is one line of the entry.
AMOUNT is in the account currency's major units: an optional `-`, digits,
and optionally a `.` and more digits. With scale 2, `12.5` and `12.50` are
1250 minor units and `-0.05` is -5; with scale 0, `300` is 300.

## Output

Handle the transactions in order, and for each print one line starting with
`KEY: `:

1. Look the key up with @@lg_entry_by_key. If an entry has it, print
   `KEY: exists SEQ` with its sequence number and go to the next transaction.
2. Line by line, find the account's currency and that currency's scale, and
   convert the amount to minor units. An amount with more digits after the
   point than the scale prints `KEY: bad amount`. The first line that fails
   decides what the transaction prints.
3. Open a draft with the memo, add the lines in order, and post it with the
   key and the date as the integer `YYYYMMDD`. On success print
   `KEY: posted SEQ`.

When a library call fails, print `KEY: KIND`, where KIND is the failure's
kind as the reference names it (`invalid`, `not_found`, `conflict`,
`unbalanced`, `closed`), and go on. Use the library for every check: do not
validate keys, names, memos, dates or balances yourself. A failed
transaction must leave no draft open.

After the last transaction print `posted P failed F skipped S`: how many
were posted, failed, and skipped because their key existed.

Ask for each account's currency and each currency's scale at most once per
run.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
txn inv:1 2026-03-02 lunch
expenses:food 12.5
assets:cash -12.50
end
txn pay:0115 2026-03-03 salary
assets:bank 3200
income:salary -3200
end
txn inv:2 2026-03-04 taxi
expenses:travel -0.05
liabilities:card 0.05
end
```

Output:
```
inv:1: posted 118
pay:0115: exists 5
inv:2: posted 119
posted 2 failed 0 skipped 1
```

Input:
```
txn inv:3 2026-03-05 dinner
expenses:food 40
assets:cash -39.99
end
txn inv:4 2025-12-30 late
expenses:food 1
assets:cash -1
end
txn inv:5 2026-03-06 books
expenses:books 9
assets:cash -9
end
txn inv:6 2026-03-06 old
expenses:old 9
assets:cash -9
end
```

Output:
```
inv:3: unbalanced
inv:4: closed
inv:5: not_found
inv:6: closed
posted 0 failed 4 skipped 0
```

Input:
```
txn inv:7 2026-03-07 trip
yen:wallet -1500
euro:bank 9.6
opening_jpy 1500
opening_eur -9.60
end
txn inv:8 2026-03-08 trip
yen:wallet -1500.5
opening_jpy 1500.5
end
txn Inv:9 2026-03-08 fee
expenses:food 1
assets:bank -1
end
txn inv:7 2026-03-09 again
expenses:food 1
assets:bank -1
end
```

Output:
```
inv:7: posted 118
inv:8: bad amount
Inv:9: invalid
inv:7: exists 118
posted 1 failed 2 skipped 1
```
