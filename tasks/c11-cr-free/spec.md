# cronicle: answer availability queries

Your workspace holds cronicle, a library that books resources on the Cronicle
calendar, with its reference in `cronicle.md`. The calendar is not one you
know: read the reference. Write a program that answers availability queries
through the library. Connect once and get every date, window and time through
the client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `cronicle_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is one query: `RESOURCE DATE LENGTH`, where DATE is in `Y.MM.DD`
form and LENGTH is a number of minutes from 1 to 1000.

## Output

One line per query, in input order:

- If DATE is not a valid date, print `bad date`.
- Otherwise, if the resource does not exist or its name is malformed, print
  `no such resource`.
- Otherwise, if the resource is closed that day, print `closed: NAME` when the
  day is a holiday, NAME being the holiday's name, or else `closed: rest`.
- Otherwise, if any of the resource's free windows that day is at least LENGTH
  minutes long, print `free: ` and every such window as `START-STOP`, in
  order, separated by single spaces. START and STOP are `HH:MM` times of that
  day, so a window that runs to the end of the day stops at `20:00`.
- Otherwise print `full; next: STAMP`, where STAMP is the earliest start, from
  the beginning of the next day on, at which LENGTH minutes would fit, as
  @@cr_first_fit finds it, in `Y.MM.DD@HH:MM` form; or `full; next: none` if it
  finds none.

Use the library for every check: do not validate dates or names yourself.

## Examples

These use the store in `cronicle_fixture.txt`.

Input:
```
hall 414.13.20 60
hall 414.13.25 30
kiln 414.13.23 30
lab 414.14.01 10
lab 414.14.02 100
```

Output:
```
free: 04:20-10:00 12:00-18:00
closed: founding
closed: rest
closed: foldfeast
free: 00:00-19:00
```

Input:
```
kiln 414.13.22 450
kiln 414.13.22 400
lab 414.13.20 1000
hall 414.13.20 900
```

Output:
```
full; next: 414.13.27@05:00
free: 07:00-15:00
full; next: 414.13.22@00:00
full; next: none
```

Input:
```
hall 414.05.12 20
hall 414.05.13 560
hall 414.05.13 561
lab 414.13.21 950
```

Output:
```
closed: harvest
free: 06:40-18:00
full; next: 414.06.01@02:00
free: 01:00-20:00
```
