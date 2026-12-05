# quant: report on measurement series

Your workspace holds quant, a library of exact integer quantities and units,
with its reference in `quant.md`. Write a program that summarises series of
readings kept in the library's store. Connect once and do all the work
through the client: the tests check the library's final state, and a run may
make at most twice the calls a careful solution makes.

The store starts from `quant_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Each line is `SERIES UNIT MODE`: a series name, a unit and a rounding mode,
separated by single spaces. Pass them to the library as they are; it checks
them.

## Output

One line per input line, starting with the series name as given and `: `.

Read the whole series with @@qu_readings, at most 100 readings per call,
each call starting where the one before ended, until a call returns fewer
than 100. If the series has no readings, print `SERIES: n=0`.

Otherwise go through the readings in order. Convert each to UNIT with
@@qu_convert in mode MODE. Keep a running sum of the converted readings with
@@qu_add, starting from the first converted reading. Then, for every reading
after the first, compare the reading as recorded (not converted) with the
smallest and largest so far using @@qu_compare: it becomes the smallest if it
is less than the smallest, otherwise the largest if it is greater than the
largest. Ties keep the earlier reading. Print

```
SERIES: n=N sum=AMOUNT UNIT min=AMOUNT UNIT max=AMOUNT UNIT
```

where N is the number of readings, sum is the running sum, and min and max
are the smallest and largest readings as recorded.

If any library call for a line fails, stop that line and print
`SERIES: KIND`, where KIND is the failure's kind as the library names it
(`not_found`, `invalid`, `mismatch`, `inexact`, `overflow`, ...).

## Examples

These use the store in `quant_fixture.txt`.

Input:
```
rain mm floor
rain cm nearest
laps km exact
laps m ceil
```

Output:
```
rain: n=4 sum=74 mm min=7 mm max=3 cm
rain: n=4 sum=8 cm min=7 mm max=3 cm
laps: inexact
laps: n=5 sum=3001 m min=1 hand max=1200 m
```

Input:
```
laps m floor
empty s nearest
nothing m floor
sizes B ceil
sizes KiB floor
```

Output:
```
laps: n=5 sum=3000 m min=1 hand max=1200 m
empty: n=0
nothing: not_found
sizes: n=2 sum=527288 B min=3000 B max=512 KiB
sizes: n=2 sum=514 KiB min=3000 B max=512 KiB
```

Input:
```
rain kg floor
laps furlong floor
laps m round
Rain mm floor
huge km floor
huge mm floor
laps hand nearest
```

Output:
```
rain: mismatch
laps: not_found
laps: invalid
Rain: invalid
huge: n=2 sum=1200000 km min=600000000 m max=600000000 m
huge: overflow
laps: n=5 sum=29529 hand min=1 hand max=1200 m
```
