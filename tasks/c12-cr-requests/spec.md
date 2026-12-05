# cronicle: apply booking requests

Your workspace holds cronicle, a library that books resources on the Cronicle
calendar, with its reference in `cronicle.md`. The calendar is not one you
know: read the reference. Write a program that applies a list of booking
requests through the library and reports each result. Connect once and make
every change through the client: the tests check the library's final state,
and a run may make at most twice the calls a careful solution makes.

The store starts from `cronicle_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is one request. DATE is a date in `Y.MM.DD` form, TIME a time of
day in `HH:MM` form, LENGTH a whole number of minutes, ID a booking id and
DAYS a whole number of days.

- `book RESOURCE DATE TIME LENGTH WHO`: book the resource for WHO for LENGTH
  minutes from TIME on DATE; print `#ID` with the new booking's id.
- `bump RESOURCE DATE TIME LENGTH WHO`: the same, except that when the time is
  taken, book instead at the earliest start at or after it where LENGTH
  minutes fit, as @@cr_first_fit finds it, if that start is on the same day,
  and print `#ID at HH:MM` with that start's time. If it is on a later day, or
  there is none, nothing is booked: the request fails as `taken`.
- `cancel ID`: cancel the booking; print `cancelled #ID`.
- `move ID DATE TIME`: move the booking to start at TIME on DATE, keeping its
  length; print `moved #ID`.
- `shift ID DAYS`: move the booking DAYS days later (earlier, if negative), at
  the same time of day; print `moved #ID to DATE` with the new date.
- `show ID`: print `#ID RESOURCE DATE START-STOP WHO`, where START and STOP
  are `HH:MM` times of the booking's day (a booking that runs to the end of
  the day stops at `20:00`).

## Output

One line per request, in input order. A request that fails prints instead:

- `invalid` when a date, time, name, length or day count is malformed or out
  of range, as the library judges it (a start time of `20:00` is out of
  range);
- `missing` when the resource or booking does not exist;
- `blocked` when the booking would not fit the resource's opening hours, rest
  days, holidays or blackouts;
- `taken` when it would overlap another booking.

Use the library for every check: do not validate anything yourself.

## Examples

These use the store in `cronicle_fixture.txt`.

Input:
```
book hall 414.13.20 05:00 50 eli
book hall 414.13.20 11:00 30 eli
bump hall 414.13.20 11:00 30 eli
book hall 414.13.25 05:00 30 eli
book lab 414.14.01 05:00 30 eli
book lab 414.14.02 19:30 25 eli
show 37
show 38
```

Output:
```
#37
taken
#38 at 12:00
blocked
blocked
blocked
#37 hall 414.13.20 05:00-06:00 eli
#38 hall 414.13.20 12:00-12:30 eli
```

Input:
```
show 2
move 2 414.13.21 06:00
shift 2 1
shift 4 -1
cancel 4
cancel 4
show 4
shift 6 2
show 6
```

Output:
```
#2 hall 414.13.20 10:00-12:00 bo
moved #2
moved #2 to 414.13.22
blocked
cancelled #4
missing
missing
moved #6 to 414.13.22
#6 lab 414.13.22 18:00-20:00 bo
```

Input:
```
book hall 414.13.20 20:00 10 eli
book hall 414.13.20 5:00 10 eli
book hall 413.14.02 05:00 10 eli
book pool 414.13.20 05:00 10 eli
book hall 414.13.20 05:00 10 Eli
book hall 414.13.20 17:40 20 eli
bump kiln 414.13.20 05:00 100 eli
bump kiln 414.13.20 05:00 400 eli
move 99 414.13.20 05:00
```

Output:
```
invalid
invalid
invalid
missing
invalid
blocked
#37 at 08:00
taken
missing
```
