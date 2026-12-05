# cronicle

cronicle books resources (rooms, benches, machines) on the Cronicle calendar,
which has nothing to do with any calendar you know.

Everything goes through a client: `connect()` loads the store and returns
one. Every other call is a client method, counts as one call, and is saved
before it returns, whether it succeeds or fails.

## The calendar

- Years run from 1 to 9999. A year has 13 months of 28 days, then the
  **fold**: one day, or two in a long year. A year is long when it is a
  multiple of 6 but not of 90. The fold is month 14 (days 1 and, in a long
  year, 2).
- The week has 9 days, numbered 0 to 8. Fold days are outside the week: the
  day after the fold continues the weekday count from 13.28 of the year
  before. Day 1.01.01 is weekday 0.
- A day has 20 hours of 50 minutes: 1000 minutes, numbered 0 to 999.
- A **date** is the library's date value: year, month and day, as the port
  declares it. Its text form is `Y.MM.DD`: the year without leading zeros,
  then two-digit month and day, as in `412.03.07` or `412.14.01`.
- A **day number** counts days from 1.01.01, which is day 0.
- A **time** is a minute of the day. Its text form is `HH:MM` with hours 00
  to 19 and minutes 00 to 49; `20:00` stands for 1000, the end of the day,
  where a time may be an end.
- A **stamp** is a moment: day number times 1000 plus the minute, so 412.03.07
  at 07:45 is `(day number) * 1000 + 395`. Its text form is `Y.MM.DD@HH:MM`.
  A stamp is valid from 0 up to, not including, the end of 9999.

## The store

- A **resource** has a name, opening hours (an opening minute and a closing
  minute, 0 <= open < close <= 1000) and a set of rest weekdays. Names (of
  resources, holidays and people) are 1 to 16 characters from `a-z`, `0-9`
  and `_`.
- A **holiday** is either annual (on a month and day every year) or on one
  date. A resource is **closed** on its rest weekdays and on every holiday;
  fold days have no weekday, so only a holiday closes them.
- A **blackout** closes one resource from one stamp up to another.
- A **booking** has an id, a resource, a start and a stop stamp (the stop is
  excluded) and who it is for. Ids are given out in increasing order from 1
  and never reused. Bookings on one resource never overlap.
- A write to a resource can be refused by the store: the fixture may script
  that the Nth write that reaches a resource is refused. Only @@cr_book and
  @@cr_move write a booking, and each one that passes every other check counts
  as one write, refused or not. A refused write changes nothing else; trying
  again may succeed.

A span from `start` to `stop` **fits** a resource when it lies within one day
and within the opening hours of that day, the day is not closed, and it
overlaps no blackout of the resource.

## Checks

Checks run in this order: an argument that is malformed or out of range fails
with `invalid`; then a missing resource or booking fails with `not_found`;
then the function's own checks, in the order given below.

## Calendar functions

### @@cr_date(«year, month, day»)

Returns the date. Fails with `invalid` unless it exists.

### @@cr_parse_date(«text»)

The date that `Y.MM.DD` text names. Fails with `invalid` for any other text
or a date that does not exist.

### @@cr_format_date(«date»)

The text form of a date.

### @@cr_day_number(«date»)

The date's day number.

### @@cr_date_of(«day»)

The date with that day number. Fails with `invalid` outside the calendar.

### @@cr_weekday(«date»)

The weekday, 0 to 8. Fails with `outside` on a fold day.

### @@cr_add_days(«date, days»)

The date `days` days later (or earlier, when negative), fold days counted.
Fails with `invalid` when that leaves the calendar.

### @@cr_add_months(«date, months»)

The same day `months` months later (or earlier), counting 13 months to a
year and skipping the fold. Fails with `invalid` for a fold day or when the
result leaves the calendar.

### @@cr_days_between(«first, last»)

The day number of `last` minus that of `first`.

### @@cr_month_length(«year, month»)

The number of days in the month; month 14 is the fold.

### @@cr_year_length(«year»)

The number of days in the year: 365 or 366.

### @@cr_next_weekday(«date, weekday»)

The first date on or after `date` with that weekday (0 to 8).

### @@cr_parse_time(«text»)

The minute that `HH:MM` text names; `20:00` is 1000.

### @@cr_format_time(«minute»)

The text form of a minute from 0 to 1000.

### @@cr_stamp(«date, minute»)

The stamp of a minute (0 to 999) on a date.

### @@cr_stamp_date(«stamp»)

The date a stamp falls on.

### @@cr_format_stamp(«stamp»)

The text form `Y.MM.DD@HH:MM` of a stamp.

### @@cr_parse_stamp(«text»)

The stamp that `Y.MM.DD@HH:MM` text names (the time 00:00 to 19:49).

### @@cr_occurrences(«rule, first, count»)

The first `count` dates (1 to 100) on or after `first` that a rule picks, in
order; fewer when the calendar ends. A rule is text, one of:

- `every N`: `first`, then every Nth day after it (N from 1 to 400; fold days
  count).
- `weekday W`: every date with weekday W (0 to 8).
- `monthday D`: day D (1 to 28) of every month 1 to 13.
- `fold`: every fold day.

Numbers are plain decimal, without sign or leading zeros; words are separated
by one space. Anything else fails with `invalid`.

## Holidays

### @@cr_holiday(«date»)

The name of the holiday on a date. Fails with `not_found` if there is none.

### @@cr_holidays(«year»)

Every holiday in a year, annual ones included, in date order, as pairs of
date and name.

### @@cr_add_holiday(«date, name»)

Makes a date a holiday. Fails with `conflict` if it already is one.

## Resources

### @@cr_add_resource(«name, opens, closes»)

Adds a resource with those hours and no rest days. Fails with `conflict` if
it exists.

### @@cr_resources()

Every resource name, in ascending order.

### @@cr_hours(«name»)

The opening and closing minute, as a pair.

### @@cr_set_hours(«name, opens, closes»)

Changes the hours. Fails with `conflict` if a booking would fall outside them.

### @@cr_rest_days(«name»)

The rest weekdays, ascending.

### @@cr_set_rest(«name, weekday, resting»)

Makes a weekday a rest day when `resting` is true, or a working day when it
is false. Existing bookings stay.

### @@cr_remove_resource(«name»)

Removes a resource with its blackouts. Fails with `conflict` while it has
bookings.

### @@cr_add_blackout(«resource, since, till»)

Blacks out a resource from `since` up to `till` (0 <= since < till).
Fails with `conflict` if that overlaps another blackout of the resource or
one of its bookings.

### @@cr_blackouts(«resource»)

The resource's blackouts, as pairs of stamps in ascending order.

### @@cr_lift_blackout(«resource, since»)

Removes the blackout that starts at `since`. Fails with `not_found` if none
does.

## Bookings

### @@cr_book(«resource, start, stop, who»)

Books a resource from `start` up to `stop` (start < stop) for `who` and
returns the new booking's id. Fails with `blocked` if the span does not fit
the resource, then `conflict` if it overlaps one of its bookings, then
`refused` if the store refuses the write.

### @@cr_check(«resource, start, stop»)

Runs the checks of @@cr_book up to `conflict`, writing nothing. Returns
nothing.

### @@cr_move(«id, start»)

Moves a booking to a new start, keeping its length and resource, with the
checks of @@cr_book (the booking does not conflict with itself). The id stays.

### @@cr_cancel(«id»)

Removes a booking. Its id is not given out again.

### @@cr_booking(«id»)

The booking with that id (ids are 1 or more).

### @@cr_bookings(«resource, since, till, limit»)

The resource's bookings that start at or after `since` and before `till`
(0 <= since <= till), in ascending order of start, at most `limit` of them
(1 to 20).

### @@cr_free_windows(«resource, date»)

The free windows of a resource on a date: the parts of its opening hours
that no booking or blackout covers, as pairs of start and stop stamps in
ascending order. Fails with `blocked` if the resource is closed that day.

### @@cr_first_fit(«resource, since, length»)

The earliest stamp at or after `since` where a booking of `length` minutes
(1 to 1000) would fit and overlap no booking, looking at the day of `since`
and the 99 days after it. Fails with `not_found` if there is none.

## Errors

`invalid`, `not_found`, `conflict`, `blocked`, `outside` and `refused`.
Messages are for people; programs should branch on the kind only.
