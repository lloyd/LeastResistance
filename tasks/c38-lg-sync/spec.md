# ledger: sync a feed through a flaky store

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that posts a feed of payments into
the books exactly once each, through a store whose commits sometimes fail.
Connect once: the tests check the library's final state, and a run may make
at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One feed item per line:

```
ID DATE DEBIT CREDIT AMOUNT MEMO
```

ID names the item in the feed, DATE is `YYYY-MM-DD`, DEBIT and CREDIT are
account names, AMOUNT is an integer number of minor units (it may be
negative) and MEMO the entry's memo. The item's idempotency key is `feed:ID`.

## Output

Handle the items in order, and for each print one line starting with `ID: `:

1. Look the key up with @@lg_entry_by_key. If an entry has it, print
   `ID: seen SEQ` with its sequence number and go on.
2. Open a draft with the memo and add the lines DEBIT AMOUNT, then CREDIT
   minus AMOUNT.
3. Post the draft with the key and the date as the integer `YYYYMMDD`. If the
   post fails with `retryable`, post the same draft with the same key again,
   up to 3 posts in all. When a post returns, print `ID: posted SEQ tries N`,
   with N the number of posts made for the item.
4. If all 3 posts fail with `retryable`, look the key up once more: if an
   entry has it, the last post committed after all, so print
   `ID: posted SEQ tries 3`. If not, discard the draft and print
   `ID: gave up`.

When any other library call fails, print `ID: KIND`, where KIND is the
failure's kind as the reference names it (`invalid`, `not_found`,
`conflict`, `unbalanced`, `closed`), and go on. Use the library for every
check: do not validate IDs, names, amounts, memos or dates yourself. When an
item is done, no draft opened for it may be left open.

After the last item print `posted P seen S failed F`: how many items were
posted, seen, and failed (including those given up).

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
r1 2026-03-03 expenses:food assets:bank 1250 lunch
r2 2026-03-04 expenses:rent assets:bank 145000 rent
r1 2026-03-05 expenses:food assets:bank 1250 lunch
a7 2026-03-06 expenses:food assets:bank 1200 gym
```

Output:
```
r1: posted 119 tries 1
r2: posted 120 tries 3
r1: seen 119
a7: seen 118
posted 2 seen 2 failed 0
```

Input:
```
r1 2026-03-03 expenses:food assets:bank 1250 lunch
r2 2026-03-04 expenses:rent assets:bank 145000 rent
r3 2026-03-05 expenses:food assets:bank 300 snack
r4 2026-03-06 expenses:travel assets:bank 900 bus
r5 2026-03-07 expenses:travel assets:bank 900 bus
r6 2026-03-08 expenses:food assets:bank 50 gum
r7 2026-03-09 expenses:food assets:bank 70 gum
```

Output:
```
r1: posted 119 tries 1
r2: posted 120 tries 3
r3: posted 121 tries 1
r4: gave up
r5: posted 122 tries 1
r6: posted 123 tries 2
r7: posted 124 tries 3
posted 6 seen 0 failed 1
```

Input:
```
x1 2025-12-03 expenses:food assets:bank 1250 late
x2 2026-03-04 expenses:nope assets:bank 1 nope
x3 2026-03-04 euro:bank assets:bank 100 fx
X4 2026-03-05 expenses:food assets:bank 1 caps
x5 2026-03-05 expenses:food assets:bank 0 zero
x6 2026-03-06 expenses:old assets:bank 5 old
x7 2026-03-07 expenses:food assets:bank 7 ok
```

Output:
```
x1: closed
x2: not_found
x3: unbalanced
X4: invalid
x5: invalid
x6: closed
x7: posted 119 tries 1
posted 1 seen 0 failed 6
```
