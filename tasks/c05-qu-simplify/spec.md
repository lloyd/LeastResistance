# quant: simplify quantities

Your workspace holds quant, a library of exact integer quantities and units,
with its reference in `quant.md`. Write a program that rewrites each
quantity in the largest unit that keeps its amount whole. Connect once and
do all the work through the client: the tests check the library's final
state, and a run may make at most twice the calls a careful solution makes.

The store starts from `quant_fixture.txt` in the workspace. It may define
units and dimensions beyond the built-in ones. Hidden tests use other stores,
so do not assume its contents.

## Input

Each line is a quantity as text, such as `3000 mm`. Pass each line, without
its newline but otherwise exactly as it is, to @@qu_parse.

## Output

One line per input line:

- If @@qu_parse fails with `invalid`, print `invalid`; if it fails with
  `not_found`, print `unknown`.
- Otherwise print the quantity as `AMOUNT UNIT` in the unit of its dimension
  with the largest factor in which the amount is a whole number. Among units
  with equal factors, use the one whose name sorts first bytewise (so `5 meter`
  prints `5 m` when `meter` is defined as 1/1 of a metre). The quantity's own
  unit always qualifies, so there is always an answer.

Find a unit's dimension with @@qu_dimension_of, a dimension's units with
@@qu_units and a unit's factor with @@qu_factor, each at most once per
run for any unit or dimension, and only once a line needs it. Then try
candidate units with @@qu_convert in mode `exact`, from the largest factor
down, and stop at the first that succeeds.

## Examples

These use the store in `quant_fixture.txt`.

Input:
```
3000 mm
1500 m
36 in
5 meter
-7200 s
0 cl
```

Output:
```
3 m
1500 m
1 yd
5 m
-2 h
0 l
```

Input:
```
4096 KiB
8000 B
250 ml
5 furlong
12 m 
007 m
-0 kg
```

Output:
```
4096 KiB
8 kB
1 cup
unknown
invalid
invalid
0 kg
```

Input:
```
1000000000 mg
1250 hand
125 dm
3 ft
ten m
60000 ms
```

Output:
```
1000 kg
127 m
125 dm
1 yd
invalid
1 min
```
