# kvtape: roll up keys across tapes

Your workspace holds kvtape, a key-value tape library, with its reference in
`kvtape.md`. Write a program that totals the live keys of several tapes
through the library. Connect once and read everything through the client:
the tests check the library's final state, and a run may make at most twice
the calls a careful solution makes.

The store starts from `kvtape_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

The first line is `tapes` followed by one or more distinct tape names,
separated by spaces. Each later line is a query, `sum PREFIX` or `sum`
(no prefix: every key).

## Output

First check each listed tape once with @@open, in the order listed. For a
tape that does not exist print `NAME missing`; for a malformed name print
`NAME invalid`. Leave such tapes out of every query. Use the library for
these checks: do not validate names yourself.

Then answer each query in order. Collect every live key that starts with the
prefix from every remaining tape, reading each tape with @@scan in pages of
at most 100 keys, each call continuing after the last key of the one before.
For each distinct key, in ascending byte order, print `KEY TOTAL COUNT`:
the sum of its values over the tapes that hold it, and how many tapes hold
it. Then print `matched K total T`, where K is the number of key lines just
printed and T the sum of their totals.

Values are integers with absolute value below 2^53; every total fits in a
64-bit signed integer and stays below 2^53 in absolute value.

## Examples

These use the store in `kvtape_fixture.txt`.

Input:
```
tapes north south
sum bolt.
sum washer
```

Output:
```
bolt.m4 100 2
bolt.m6 55 1
bolt.m8 9 1
matched 3 total 164
washer 75 1
matched 1 total 75
```

Input:
```
tapes south attic north Bad
sum nut
sum zzz
```

Output:
```
attic missing
Bad invalid
nut.m4 300 1
nut.m6 18 1
matched 2 total 318
matched 0 total 0
```

Input:
```
tapes west east north
sum part.12
sum bolt
```

Output:
```
part.120 47 1
part.121 -17 1
part.122 20 1
part.123 -44 1
part.124 -7 1
part.125 30 1
part.126 -34 1
part.127 3 1
part.128 40 1
part.129 -24 1
matched 10 total 14
bolt.m4 121 2
bolt.m6 55 1
matched 2 total 176
```
