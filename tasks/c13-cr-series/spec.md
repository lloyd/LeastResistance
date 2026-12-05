# cronicle: book recurring series and clear them

Your workspace holds cronicle, a library that books resources on the Cronicle
calendar, with its reference in `cronicle.md`. The calendar is not one you
know: read the reference. Write a program that books recurring series and
clears bookings through the library. Connect once and make every change
through the client: the tests check the library's final state, and a run may
make at most twice the calls a careful solution makes.

The store starts from `cronicle_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is one command. Dates are in `Y.MM.DD` form and times of day in
`HH:MM` form.

- `series RESOURCE FROM COUNT TIME LENGTH WHO RULE`: RULE is the rest of the
  line, a recurrence rule as @@cr_occurrences takes it (such as `every 3`,
  `weekday 4`, `monthday 20` or `fold`). Take the first COUNT dates on or
  after FROM that the rule picks, and on each, in order, book the resource
  for WHO for LENGTH minutes from TIME.
- `clear RESOURCE WHO FROM TO`: cancel every booking of the resource for WHO
  that starts on a day from FROM to TO, both included.

## Output

For a `series`, one line per date: `DATE #ID` when it was booked, with the new
booking's id, `DATE closed` when the booking would not fit the resource's
opening hours, rest days, holidays or blackouts, or `DATE taken` when it would
overlap another booking; then `booked K of N`, where K dates of the N were
booked. DATE is in `Y.MM.DD` form.

If FROM, TIME, COUNT or the rule is malformed or out of range as the library
judges it, or the bookings' resource name, WHO, LENGTH or start is, the
series prints only `invalid`; if the resource does not exist, it prints only
`missing`. The first booking attempt shows these, and nothing is printed for
the dates.

For a `clear`, print `cleared N` with the number of bookings cancelled, or
`invalid` if a date is not valid or TO is before FROM, or `missing` if the
resource does not exist. Read the bookings with @@cr_bookings in pages of at
most 20, the most it returns: each page starts one minute after the start of
the last booking of the page before, and a page of fewer than 20 is the last.

Use the library for every check: do not validate anything yourself.

## Examples

These use the store in `cronicle_fixture.txt`.

Input:
```
series hall 414.13.18 6 06:00 60 eli weekday 1
series hall 414.13.18 3 06:30 60 fay weekday 1
```

Output:
```
414.13.21 #37
415.01.02 #38
415.01.11 #39
415.01.20 #40
415.02.01 #41
415.02.10 #42
booked 6 of 6
414.13.21 taken
415.01.02 taken
415.01.11 taken
booked 0 of 3
```

Input:
```
series lab 414.13.20 4 19:00 50 eli fold
series kiln 414.13.19 5 05:00 30 gus monthday 20
series kiln 414.13.19 2 05:00 30 gus monthday 29
```

Output:
```
414.14.01 closed
414.14.02 taken
415.14.01 closed
416.14.01 closed
booked 0 of 4
414.13.20 taken
415.01.20 #37
415.02.20 #38
415.03.20 closed
415.04.20 closed
booked 2 of 5
invalid
```

Input:
```
clear hall ed 414.05.01 414.05.28
clear hall ed 414.05.01 414.05.28
clear hall ana 414.13.01 415.13.01
clear pool ana 414.13.01 415.01.01
clear hall ana 415.01.01 414.13.01
```

Output:
```
cleared 24
cleared 0
cleared 2
missing
invalid
```
