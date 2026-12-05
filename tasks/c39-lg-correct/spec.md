# ledger: correct entries with rollback

Your workspace holds ledger, a double-entry bookkeeping library, with its
reference in `ledger.md`. Write a program that corrects posted entries: each
correction reverses an entry and posts a replacement, and if the replacement
cannot be posted it undoes the reversal. The store's commits sometimes fail.
Connect once: the tests check the library's final state, and a run may make
at most twice the calls a careful solution makes.

The store starts from `ledger_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

A sequence of corrections, each a block of lines:

```
fix SEQ KEY DATE
ACCOUNT AMOUNT
ACCOUNT AMOUNT
...
end
```

SEQ is the sequence number of the entry to correct, KEY the correction's
idempotency key and DATE is `YYYY-MM-DD`. Each following line until `end` is
a line of the replacement entry, with AMOUNT an integer number of minor
units.

## Output

Every commit below is made with retries: make the call, and while it fails
with `retryable`, make it again, up to 3 calls in all. If all 3 fail with
`retryable`, look its key up with @@lg_entry_by_key: an entry with the key
means a call committed after all, and that entry is the result; no entry
means the commit gave up.

Handle the corrections in order, and for each print one line starting with
`KEY: `:

1. Look KEY up. If an entry has it, print `KEY: already SEQ` with its
   sequence number and go on.
2. Read entry SEQ's memo, open a draft with that memo, and add the lines in
   order.
3. Reverse entry SEQ with the key `KEY:rev` and the date as the integer
   `YYYYMMDD`, with retries. If it gives up, print `KEY: gave up`.
4. Post the draft with KEY and the date, with retries. If it returns, print
   `KEY: reversed SEQ as R posted N` with the sequence numbers of the
   reversal and the replacement.
5. If the post fails, or gives up (its kind is then `retryable`), discard
   the draft and undo the reversal: reverse entry R with the key `KEY:undo`
   and the same date, with retries. If that returns, print
   `KEY: rolled back KIND`, where KIND is the post's failure; if it fails
   or gives up, print `KEY: rollback failed KIND`.

When any other library call fails, print `KEY: KIND`, where KIND is the
failure's kind as the reference names it (`invalid`, `not_found`,
`conflict`, `closed`, and so on), and go on. Make the calls in the order
given and use the library for every check: do not validate keys, names,
dates or balances yourself. When a correction is done, no draft opened for
it may be left open.

After the last correction print `fixed F failed X already A`: how many
corrections were posted, failed (including those given up or rolled back),
and found already done.

## Examples

These use the store in `ledger_fixture.txt`.

Input:
```
fix 3 fix:rent 2026-03-01
expenses:rent 150000
assets:bank -150000
end
fix 4 fix:card 2026-03-01
expenses:travel 8645
liabilities:card -8645
end
fix 3 fix:rent 2026-03-02
expenses:rent 150000
assets:bank -150000
end
fix 16 fix:a 2026-03-02
expenses:food 1
assets:cash -1
end
```

Output:
```
fix:rent: reversed 3 as 121 posted 122
fix:card: reversed 4 as 123 posted 124
fix:rent: already 122
fix:a: already 119
fixed 2 failed 0 already 2
```

Input:
```
fix 9 fix:train 2026-03-01
expenses:travel 100
liabilities:card -100
end
fix 200 fix:none 2026-03-01
expenses:food 8645
liabilities:card -8645
end
fix 4 fix:skew 2026-03-01
expenses:food 8645
liabilities:card -8600
end
fix 4 fix:early 2025-12-31
expenses:food 8645
liabilities:card -8645
end
fix 4 fix:old 2026-03-01
expenses:old 8645
liabilities:card -8645
end
fix 4 Fix:caps 2026-03-01
expenses:food 8645
liabilities:card -8645
end
fix 12 fix:one 2026-03-01
assets:bank 320000
end
```

Output:
```
fix:train: conflict
fix:none: not_found
fix:skew: rolled back unbalanced
fix:early: invalid
fix:old: closed
Fix:caps: invalid
fix:one: rolled back invalid
fixed 0 failed 7 already 0
```

Input:
```
fix 3 fix:rent 2026-03-01
expenses:rent 150000
assets:bank -150000
end
fix 4 fix:card 2026-03-01
expenses:travel 8645
liabilities:card -8645
end
fix 7 fix:coffee 2026-03-02
expenses:food 54
assets:cash -54
end
fix 17 fix:c17 2026-03-28
expenses:food 400
assets:cash -400
end
fix 18 fix:c18 2026-03-28
expenses:food 400
assets:cash -400
end
fix 19 fix:c19 2026-03-28
expenses:food 400
assets:cash -400
end
fix 20 fix:c20 2026-03-28
expenses:food 400
assets:cash -400
end
```

Output:
```
fix:rent: reversed 3 as 121 posted 122
fix:card: reversed 4 as 123 posted 124
fix:coffee: reversed 7 as 125 posted 126
fix:c17: gave up
fix:c18: rolled back retryable
fix:c19: rollback failed retryable
fix:c20: reversed 20 as 130 posted 131
fixed 4 failed 3 already 0
```
