# pulse: audit streams and subscriptions

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that reports on streams and the subscriptions on
them, reading everything through the library. Connect once: the tests check
the library's final state, and a run may make at most twice the calls a
careful solution makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One query per line: a stream name, or `*` for every stream in ascending name
order.

## Output

For each stream a query names, print a report:

```
NAME KIND emitted N
```

for a source, or for a derived stream

```
NAME KIND from PARENT emitted N
NAME KIND from LEFT RIGHT emitted N
```

with its parents as @@pu_parents returns them, then for a source the line
`  scheduled K`, the number of events scheduled on it, then for each
subscription on the stream, in ascending id order,

```
  sub ID pending P dead D backlog B
```

with the number of events on each of its three lists. Lines that start with
spaces start with exactly two.

If the library reports that no stream has the name, print `NAME missing`; if
it reports the name as malformed, print `NAME invalid`. Use the library for
these checks: do not validate names yourself.

The store does not change while your program runs. Read each stream's details
and each subscription's lists at most once, however many queries ask for
them, and read the list of subscriptions and their streams only once. The
library has no counting functions: read lists in pages of 100, each page
continuing after the last event (or scheduled entry) of the one before, and
stop at the first page shorter than 100.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
clicks
temps
```

Output:
```
clicks source emitted 41
  scheduled 4
  sub 2 pending 2 dead 1 backlog 0
temps source emitted 25
  scheduled 4
  sub 4 pending 1 dead 2 backlog 0
```

Input:
```
dbl
ghost
Calm
both
```

Output:
```
dbl map from clicks emitted 30
  sub 3 pending 0 dead 0 backlog 2
ghost missing
Calm invalid
both merge from clicks orders emitted 12
```

Input:
```
calm
*
clicks
```

Output:
```
calm debounce from temps emitted 3
  sub 6 pending 0 dead 0 backlog 1
big filter from clicks emitted 9
both merge from clicks orders emitted 12
calm debounce from temps emitted 3
  sub 6 pending 0 dead 0 backlog 1
clicks source emitted 41
  scheduled 4
  sub 2 pending 2 dead 1 backlog 0
dbl map from clicks emitted 30
  sub 3 pending 0 dead 0 backlog 2
orders source emitted 9
  scheduled 2
temps source emitted 25
  scheduled 4
  sub 4 pending 1 dead 2 backlog 0
trio window from clicks emitted 13
clicks source emitted 41
  scheduled 4
  sub 2 pending 2 dead 1 backlog 0
```
