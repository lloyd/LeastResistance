# kvtape: merge tapes with conflict rules

Your workspace holds kvtape, a key-value tape library, with its reference in
`kvtape.md`. Write a program that merges tapes into one another through the
library. Connect once and make every change through the client: the tests
check the library's final state, and a run may make at most twice the calls
a careful solution makes.

The store starts from `kvtape_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is a job, run in order; later jobs see the changes of earlier ones:

- `merge SRC DST RULE PREFIX` or `merge SRC DST RULE`
- `drain SRC DST RULE PREFIX` or `drain SRC DST RULE`

SRC and DST are different tape names. RULE is `keep`, `take`, `sum` or
`max`. A job covers the live keys that start with PREFIX (every key, without
one).

## A job

1. Read the covered keys of SRC, then those of DST, each with @@scan in pages
   of at most 100 keys, each call continuing after the last key of the one
   before. If SRC does not exist print `SRC missing`; if its name is
   malformed print `SRC invalid`; either way the job ends there. If DST's
   name is malformed print `DST invalid` and end the job. If DST does not
   exist, create it with @@create, print `created DST`, and treat it as empty.
2. Go through SRC's covered keys in ascending byte order. A key DST does not
   hold is put into DST with SRC's value: it is added. For a key DST holds,
   the rule gives a new value from DST's value D and SRC's value S: `keep`
   gives D, `take` gives S, `sum` gives D + S, `max` gives the larger. If the
   new value equals D the key is unchanged and nothing is written. Otherwise
   put the new value into DST: it is updated, unless the library rejects the
   value as `invalid` (a sum out of range), in which case it is rejected and
   DST keeps D.
3. If anything was added or updated, compact DST; X is the number of
   records it dropped (0 when nothing was written).
4. `drain` then removes from SRC, in ascending order, every covered key that
   was added, updated or unchanged (rejected keys stay), and if it removed
   any, compacts SRC; Y is the number of records that dropped (else 0).

Print one line per job that gets past step 1:

```
merge SRC DST added A updated U unchanged N rejected R dropped X
drain SRC DST added A updated U unchanged N rejected R dropped X cleared Y
```

Use the library for every check: do not validate names or values yourself.
Values are integers with absolute value below 2^53.

## Examples

These use the store in `kvtape_fixture.txt`.

Input:
```
merge branch main take
merge branch main keep
```

Output:
```
merge branch main added 2 updated 2 unchanged 1 rejected 0 dropped 5
merge branch main added 0 updated 0 unchanged 5 rejected 0 dropped 0
```

Input:
```
merge stage main sum
merge stage branch max p
drain branch fresh keep
```

Output:
```
merge stage main added 0 updated 1 unchanged 0 rejected 1 dropped 4
merge stage branch added 0 updated 1 unchanged 0 rejected 0 dropped 1
created fresh
drain branch fresh added 5 updated 0 unchanged 0 rejected 0 dropped 0 cleared 10
```

Input:
```
merge ghost main take
merge main Bad! sum
drain stage main sum
```

Output:
```
ghost missing
Bad! invalid
drain stage main added 0 updated 1 unchanged 0 rejected 1 dropped 4 cleared 2
```
