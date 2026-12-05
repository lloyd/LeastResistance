# quant: archive registers into a series

Your workspace holds quant, a library of exact integer quantities and units,
with its reference in `quant.md`. Write a program that moves registers into
a series of readings, cleaning up after writes that fail. Connect once and
make every change through the client: the tests check the library's final
state, and a run may make at most twice the calls a careful solution makes.

The store starts from `quant_fixture.txt` in the workspace. Some registers
in it may be sealed, and some may be busy for their next few writes. Hidden
tests use other stores, so do not assume its contents.

## Input

The first line is `archive SERIES UNIT`. Each later line is a register name,
or a prefix followed by `*`, which stands for every register whose name
starts with the prefix (an empty prefix matches all), in ascending order.
Pass names to the library as they are; it checks them.

## Output

First check UNIT with @@qu_dimension_of. If that fails, print `UNIT: KIND`
and nothing else, where KIND is the failure's kind as the library names it.

For a `PREFIX*` line, list the matching registers with @@qu_registers before
archiving any of them, at most 100 names per call, each call continuing after
the last name of the one before. If none match, print `PREFIX*: none`.

Archive each register REG in turn:

1. Load it, and convert its quantity to UNIT with @@qu_convert in mode
   `nearest`.
2. Record the converted quantity in SERIES with @@qu_record, which gives its
   index I.
3. Clear the register. A clear that fails with `busy` is tried again, up to 3
   attempts in all. If it still fails, with `busy` or anything else, truncate
   SERIES back to I readings with @@qu_truncate, so the reading is gone again.
4. Print `REG: archived as SERIES[I] = AMOUNT UNIT`.

If any step fails, print `REG: KIND` with the kind of the failure that
stopped it (for a clear that is the last attempt's) and go on with the next
register.

At the end print `SERIES: N readings`, where N is the series length from
@@qu_series_length, or 0 if the series does not exist.

## Examples

These use the store in `quant_fixture.txt`.

Input:
```
archive pantry_log kg
flour
sugar
salt
spare
yeast
```

Output:
```
flour: archived as pantry_log[2] = 2 kg
sugar: archived as pantry_log[3] = 0 kg
salt: archived as pantry_log[4] = 0 kg
spare: denied
yeast: archived as pantry_log[5] = 0 kg
pantry_log: 6 readings
```

Input:
```
archive tanks l
tank*
oil
ghost
Oil
zz*
```

Output:
```
tank_a: busy
tank_b: archived as tanks[0] = 2 l
tank_c: archived as tanks[1] = 0 l
oil: archived as tanks[2] = 2 l
ghost: not_found
Oil: invalid
zz*: none
tanks: 3 readings
```

Input:
```
archive pantry_log g
yeast
yeast
tank_a
sugar
*
```

Output:
```
yeast: archived as pantry_log[2] = 7 g
yeast: not_found
tank_a: mismatch
sugar: archived as pantry_log[3] = 400 g
flour: archived as pantry_log[4] = 2500 g
oil: mismatch
salt: archived as pantry_log[5] = 30 g
spare: denied
tank_a: mismatch
tank_b: mismatch
tank_c: mismatch
pantry_log: 6 readings
```
