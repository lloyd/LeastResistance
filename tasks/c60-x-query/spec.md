# liftlog and kvtape: an incremental training index with a query language

Your workspace holds two libraries: liftlog, the client of a workout-logging
site, with its reference in `liftlog.md`, and kvtape, a store of append-only
key-value tapes, with its reference in `kvtape.md`. Write a program that keeps
an index of some athletes' training in a kvtape tape, brings it up to date
from the site while reading only what changed, and answers queries in a small
query language from the index. Connect to each library once and go through
the clients for everything: the tests check the final state of both, and a
run may make at most twice the calls a careful solution makes, counted for
each library separately.

The site starts from `liftlog_fixture.txt` and the store from
`kvtape_fixture.txt` in the workspace. Hidden tests use other sites and
stores, so do not assume their contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is a command or a
query. A line whose first word is `track`, `untrack` or `refresh` is a
command, always one of `track HANDLE`, `untrack HANDLE` or `refresh`, where
HANDLE is a single word, not necessarily a valid handle. Every other line is
a query. Lines are 1 to 200 printable ASCII characters and do not start or
end with a space.

## The index

The index is the kvtape tape `lift`. Start by reading the whole tape with
@@scan, at most 100 keys per call, each call continuing after the last key of
the one before; if the tape does not exist, create it with @@create. Keep the
index in memory from then on: queries make no library calls.

These are its keys and values, with ids written in decimal:

- `ath:HANDLE`: the id of a tracked athlete with that handle.
- `ex:NAME`: the id of the exercise named NAME.
- `w:W`, `d:W` and `n:W`: the athlete, the day and the number of sets of the
  indexed workout with id W.
- `l:W:E:s`, `l:W:E:r`, `l:W:E:v` and `l:W:E:t`: for each exercise E with at
  least one set in workout W, the number of those sets, their total reps,
  their total volume (grams times reps) and their top weight (the largest
  grams of any of them).

The tape holds no other keys. Every indexed workout belongs to a tracked
athlete, and every exercise in an `l:` key has an `ex:` key.

A command that changes the index writes only the differences, in ascending
bytewise order of key: @@put for a key that is new or whose value changes,
@@remove for a key that goes away. It never writes a key whose value stays
the same.

## Logging in

Then log in with @@ll_login. If the site refuses the handle and password,
print `login denied` and nothing else.

Any liftlog call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them.

## Commands

`track HANDLE`: if HANDLE is tracked, print `track HANDLE: already tracked`.
Otherwise look the athlete up with @@ll_athlete_find; if that fails, print
`track HANDLE: KIND` with the failure's kind (as in `not_found`); else put
`ath:HANDLE` and print `track HANDLE: tracked as ID`. Tracking reads no
workouts.

`untrack HANDLE`: if HANDLE is not tracked, print
`untrack HANDLE: not tracked`. Otherwise remove `ath:HANDLE` and every key of
the athlete's indexed workouts, and print `untrack HANDLE: removed N workouts`
with the number of those workouts. Exercise keys stay.

`refresh`: for each tracked athlete in ascending order of handle, list all of
their workouts with @@ll_workouts_list over days 0 to 100000, 50 per page. If
that fails, print `refresh HANDLE: KIND` and leave the athlete's indexed
workouts as they are. Otherwise compare the listed workouts with the indexed
ones of the athlete:

- *new*: listed but not indexed;
- *gone*: indexed but not listed;
- *changed*: listed and indexed, with a different day or number of sets;
- *kept*: listed and indexed with the same day and number of sets.

Print `refresh HANDLE: A new, B changed, C gone, D kept`. A kept workout is
not read again and keeps its index entries as they are, even if its sets have
changed on the site. Read the sets of every new or changed workout that has
sets with @@ll_sets_for_workouts, at most 20 workouts per call, and look up
the names of the exercises they use that have no `ex:` key with
@@ll_exercises_get_many, at most 50 ids per call. When every tracked athlete
has been listed, write the differences: new and changed workouts get keys
for what was read and listed (a workout without sets has only its `w:`, `d:`
and `n:` keys), gone workouts lose all their keys, and each newly looked up
exercise gets its `ex:` key. Then print `refresh: N writes` with the number
of @@put and @@remove calls this made.

## Queries

A query reads one of two tables built from the index:

- `workouts`: one row per indexed workout, in ascending order of workout id,
  with the attributes `athlete` (the handle of its athlete), `workout` (its
  id), `day`, `sets`, and `reps`, `volume` and `top`: the total reps, the
  total volume and the top weight over all its exercises (0 for a workout
  without sets).
- `lifts`: one row per `l:` entry, that is per workout and exercise, in
  ascending order of workout id, then exercise id, with the attributes
  `athlete`, `workout`, `day`, `exercise` (the exercise's name), `sets`,
  `reps`, `volume` and `top`.

Values are integers or names: `athlete` and `exercise` are names, every other
attribute is an integer.

### Tokens

A query is split into tokens, read from left to right, each as long as
possible; spaces separate tokens and are otherwise ignored. Columns count the
line's characters from 1.

- An integer: 1 to 15 digits, in decimal. A longer run of digits is an error.
- A name literal: `'`, then 1 to 24 characters from `a-z`, `0-9` and `_`,
  then `'`. A `'` that does not start one is an error.
- A word: a character from `a-z` or `_`, then any characters from `a-z`,
  `0-9` and `_`. The words `select`, `from`, `where`, `group`, `by`,
  `order`, `asc`, `desc`, `limit`, `and`, `or`, `not`, `count`, `sum`,
  `min`, `max`, `avg`, `workouts` and `lifts` are keywords; every other word
  is an identifier.
- A symbol: `,` `(` `)` `*` `+` `-` `/` `%` `=` `!=` `<` `<=` `>` `>=`.

Anything else is an error too. The whole line is split before the grammar
below applies, so a line with an error in its tokens prints only
`error at C: bad token` for the first one, where C is the column of the
error's first character (the opening `'`, the first digit).

### Grammar

```
query = "select" expr { "," expr } "from" ( "workouts" | "lifts" )
        [ "where" expr ]
        [ "group" "by" IDENT { "," IDENT } ]
        [ "order" "by" key { "," key } ]
        [ "limit" INTEGER ]
key   = expr [ "asc" | "desc" ]
expr  = conj { "or" conj }
conj  = neg { "and" neg }
neg   = "not" neg | cmp
cmp   = sum [ ( "=" | "!=" | "<" | "<=" | ">" | ">=" ) sum ]
sum   = term { ( "+" | "-" ) term }
term  = unary { ( "*" | "/" | "%" ) unary }
unary = "-" unary | atom
atom  = INTEGER | NAME | IDENT | "(" expr ")" | "count" "(" "*" ")"
      | ( "sum" | "min" | "max" | "avg" ) "(" expr ")"
```

Binary operators group from the left; a comparison cannot be the operand of
another comparison without parentheses. The query must end after its last
clause. If the tokens do not form a query, find the first token such that the
tokens before it begin some query but the tokens up to and including it begin
none, counting the end of the line as a last token at the column after the
line's last character. Print `error at C: unexpected T`, where C is that
token's column and T is its text as written, or `end` for the end of the
line.

### Checks

A query is *aggregated* if it has a `group by` clause or its select list
holds an aggregate (`count`, `sum`, `min`, `max` or `avg`) at any depth.

A query that parses is checked in this order: the select list from left to
right, then the `where` condition, then the `group by` identifiers from left
to right, then the `order by` keys from left to right. Within an expression,
the operands of each operator or aggregate are checked before it, from left to
right. The first problem found is printed as `error at C: PROBLEM`, where C is
the column of the token named below; when one token has two problems, the
one listed first wins:

- An identifier the table lacks: `unknown attribute X` at it, with X its text.
- In a select expression or `order by` key of an aggregated query, an
  attribute outside every aggregate's argument that is not in the
  `group by` list: `ungrouped attribute X` at it.
- An aggregate in the `where` condition, in an `order by` key of a query that
  is not aggregated, or inside another aggregate's argument:
  `misplaced aggregate` at its keyword. Then, a `sum`, `min`, `max` or `avg`
  of a name: `type mismatch` at its keyword.
- A unary `-`, `*`, `/`, `%`, `+`, binary `-`, `not`, `and` or `or` with a
  name operand, or a comparison of a name with an integer: `type mismatch` at
  the operator.
- After its expression, a `where` condition that is a name: `type mismatch`
  at the `where` keyword.

Integers, arithmetic, comparisons, `not`, `and`, `or` and aggregates are
integers; name literals and the attributes `athlete` and `exercise` are
names.

### Answers

Take the table's rows and keep those whose `where` condition is not 0 (all of
them without one).

If the query is not aggregated, each kept row gives one result row, in the
table's order: the values of the select expressions for it.

If it is aggregated, the kept rows form groups: rows with equal values of all
the `group by` attributes form one group, and groups are in ascending order of
those values, compared in the order of the list. Without `group by`, all kept
rows form one group, even if there are none. Each group gives one result
row, in the order of the groups.
An attribute outside an aggregate has the group's value; `count(*)` is the
number of rows in the group, and `sum`, `min`, `max` and `avg` take their
argument over the group's rows. `avg` is the sum divided by the count, rounded
to the nearest integer, with halves rounded away from zero. Over no rows
every aggregate is 0.

Then sort the result rows by the `order by` keys, each evaluated for the row
(or group): by the first key, ties by the second and so on, ascending unless
the key says `desc`. Rows that tie on every key keep their order. Finally
keep only the first N rows if there is `limit N`.

Integers compare by value and names bytewise. `/` divides and truncates
toward zero, `%` gives the remainder with the sign of the dividend, and both
give 0 when the divisor is 0. A comparison, `not`, `and` and `or` give 1 for
true and 0 for false; `not`, `and` and `or` take any integer but 0 as true. In
the tests no value, partial sum or product a query computes reaches 2^50 in
size, so 64-bit integers (and doubles) hold every one exactly.

Print `rows N`, then each result row as its values separated by single
spaces.

## Examples

These use the site in `liftlog_fixture.txt` and the store in
`kvtape_fixture.txt`.

Input:
```
login ann ann-pw56
refresh
select workout, day, sets, volume from workouts where athlete = 'ann' order by day, workout
select athlete, count(*), sum(volume), max(top) from workouts group by athlete
select exercise, avg(top), count(*) from lifts where day >= 10 group by exercise order by avg(top) desc limit 3
```

Output:
```
refresh ann: 1 new, 0 changed, 0 gone, 5 kept
refresh bo: 1 new, 1 changed, 0 gone, 3 kept
refresh: 20 writes
rows 6
28 3 3 380000
12 17 2 440000
22 26 5 1303000
19 31 1 0
16 33 1 1062000
99 39 2 260000
rows 2
ann 6 3445000 177000
bo 5 4455000 133500
rows 3
snatch 106750 4
squat 70000 2
dip 57500 1
```

Input:
```
login bo bo-pw40
track dee
track cy
track bo
track zed
track Eve
refresh
select athlete, exercise, max(top), sum(reps) from lifts group by athlete, exercise order by athlete, max(top) desc
select day / 10, count(*), sum(sets) from workouts where not athlete = 'bo' group by day order by day / 10 desc limit 5
```

Output:
```
track dee: tracked as 4
track cy: tracked as 3
track bo: already tracked
track zed: not_found
track Eve: invalid
refresh ann: 1 new, 0 changed, 0 gone, 5 kept
refresh bo: 1 new, 1 changed, 0 gone, 3 kept
refresh cy: 3 new, 0 changed, 0 gone, 0 kept
refresh dee: 5 new, 0 changed, 0 gone, 0 kept
refresh: 88 writes
rows 13
ann snatch 177000 65
ann squat 120000 26
ann carry 20000 9
bo snatch 133500 20
bo carry 90000 32
bo dip 57500 4
cy row 122500 71
cy squat 69500 16
cy snatch 0 27
dee row 177000 4
dee squat 132500 5
dee carry 131000 24
dee dip 106000 27
rows 5
4 1 4
4 1 2
3 1 1
3 1 1
3 2 4
```

Input:
```
login bo bo-pw40
select day from workouts where (day > 3
select dya from workouts
select day, sum(volume) from workouts
select athlete + 1 from lifts
select max(top) from lifts where sum(reps) > 3
select day from lifts where top >= 50000 and day = 'cy'
select workout, -day % 7, top / 1000 from workouts order by top desc limit 2
untrack ann
select count(*), sum(sets), avg(volume) from workouts
untrack ann
```

Output:
```
error at 40: unexpected end
error at 8: unknown attribute dya
error at 8: ungrouped attribute day
error at 16: type mismatch
error at 34: misplaced aggregate
error at 50: type mismatch
rows 2
42 -2 198
16 -5 177
untrack ann: removed 5 workouts
rows 1
4 8 1600750
untrack ann: not tracked
```
