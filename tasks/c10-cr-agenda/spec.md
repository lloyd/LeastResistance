# cronicle: print a resource's agenda

Your workspace holds cronicle, a library that books resources on the Cronicle
calendar, with its reference in `cronicle.md`. The calendar is not one you
know: read the reference. Write a program that prints the agendas asked for,
reading everything through the library. Connect once and get every booking,
date, weekday and time through the client: the tests check the library's
final state, and a run may make at most twice the calls a careful solution
makes.

The store starts from `cronicle_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is one query: `RESOURCE FROM TO`, where FROM and TO are dates in
`Y.MM.DD` form.

## Output

For each query, in input order:

- If FROM or TO is not a valid date, print `bad date`.
- Otherwise, if TO is before FROM, print `bad range`.
- Otherwise, if the resource does not exist or its name is malformed, print
  `no such resource`.
- Otherwise print every booking of the resource that starts on a day from FROM
  to TO (both included), in order of start, one line each:
  `DATE WEEKDAY START-STOP WHO #ID`, then `total N`, where N is how many were
  printed.

DATE is the booking's day in `Y.MM.DD` form. WEEKDAY is `w` followed by the
day's weekday (`w0` to `w8`), or `fold` on a fold day. START and STOP are the
booking's start and stop as `HH:MM` times of that day, so a booking that runs
to the end of the day stops at `20:00`.

Read bookings with @@cr_bookings in pages of at most 20, the most it returns:
each page starts one minute after the start of the last booking of the page
before, and a page of fewer than 20 is the last. Use the library for every
check: do not validate dates yourself.

## Examples

These use the store in `cronicle_fixture.txt`.

Input:
```
hall 414.13.19 415.01.02
```

Output:
```
414.13.20 w0 03:00-04:20 ana #1
414.13.20 w0 10:00-12:00 bo #2
414.13.21 w1 02:00-05:00 cy #3
414.14.02 fold 08:00-09:10 ana #4
415.01.01 w0 15:00-18:00 dee #5
total 5
```

Input:
```
lab 414.13.20 414.14.02
pool 414.13.20 414.13.21
kiln 413.14.02 414.01.01
```

Output:
```
414.13.20 w0 18:00-20:00 bo #6
414.13.21 w1 00:00-01:00 ana #7
414.13.26 w6 12:30-14:00 cy #8
414.14.02 fold 19:00-20:00 dee #9
total 4
no such resource
bad date
```

Input:
```
kiln 414.13.26 414.13.20
kiln 414.13.20 414.13.20
lab 414.5.01 414.05.02
```

Output:
```
bad range
414.13.20 w0 05:00-08:00 ana #10
total 1
bad date
```
