# quant: keep a ledger of registers

Your workspace holds quant, a library of exact integer quantities and units,
with its reference in `quant.md`. Write a program that runs a script of
ledger commands against the library's registers and units. Connect once and
make every change through the client: the tests check the library's final
state, and a run may make at most twice the calls a careful solution makes.

The store starts from `quant_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One command per line; words are separated by single spaces. REG is a
register name, TEXT is a quantity as two words `AMOUNT UNIT` (read it with
@@qu_parse, passing the two words joined by one space), and NUM and DEN are
decimal integers. Pass names, units and modes to the library as they are; it
checks them.

- `set REG TEXT`: store TEXT in the register. Print `REG = Q`.
- `add REG TEXT`: deposit TEXT into the register; if the register does not
  exist, store TEXT in it instead. Print `REG = Q` with the new quantity.
- `sub REG TEXT`: withdraw TEXT from the register. Print `REG = Q`.
- `in REG UNIT MODE`: rebase the register to UNIT, rounding by MODE. Print
  `REG = Q`.
- `scale REG NUM DEN MODE`: load the register, scale it by NUM/DEN rounding
  by MODE, and store the result. Print `REG = Q`.
- `drop REG`: clear the register. Print `REG dropped`.
- `seal REG`, `unseal REG`: print `REG sealed` or `REG unsealed`.
- `unit NAME NUM DEN BASE`: define unit NAME as NUM/DEN of unit BASE. Print
  `NAME = N/D B`, where N/D is the new unit's factor as @@qu_factor gives it and
  B is the base unit of its dimension.
- `dim DIM UNIT`: define a dimension with base unit UNIT. Print `DIM base UNIT`.
- `forget NAME`: remove the unit. Print `NAME forgotten`.
- `total UNIT`: start from a zero of UNIT made with @@qu_make. List every
  register with @@qu_registers, at most 100 names per call, each call
  continuing after the last name of the one before. Load each, convert it to
  UNIT in mode `nearest` and add it to the total with @@qu_add; skip a
  register whose conversion fails with `mismatch`. Print
  `total Q over N registers`, where N counts the registers added.
- `dims`: for each dimension in @@qu_dimensions order print `DIM BASE N`,
  where BASE is its base unit and N the number of its units.

Q is a quantity printed as `AMOUNT UNIT`.

## Output

Each command prints its line or lines. If a library call fails (other than a
`mismatch` skipped by `total`, or the deposit of `add` failing with
`not_found`), the command stops and prints only the failure's kind as the
library names it, such as `not_found`, `denied` or `insufficient`. Earlier
calls of the same command keep their effect.

## Examples

These use the store in `quant_fixture.txt`.

Input:
```
add flour 500 g
add sugar 2 kg
sub milk 1 l
sub milk 1 cup
in jar cup nearest
set spare 1 kg
total g
```

Output:
```
flour = 2000 g
sugar = 2 kg
insufficient
milk = 500 ml
jar = 8 cup
denied
total 7000 g over 3 registers
```

Input:
```
unit tbsp 15 1 ml
unit pinch 1 3 tbsp
unit huge 10000 1 km
dim money cent
unit eur 100 1 cent
set wallet 250 eur
add wallet 5 cent
in wallet cent exact
add wallet 5 cent
set extra 1 eur
forget eur
forget cent
forget cup
dims
```

Output:
```
tbsp = 15/1 ml
pinch = 5/1 ml
overflow
money base cent
eur = 100/1 cent
wallet = 250 eur
inexact
wallet = 25000 cent
wallet = 25005 cent
full
eur forgotten
denied
conflict
data B 2
length m 7
liquid ml 6
mass g 3
money cent 1
time s 4
```

Input:
```
scale rope 3 2 floor
scale rope 1 7 nearest
scale rope 1 0 floor
drop rope
drop rope
seal flour
seal flour
unseal spare
set spare 1 kg
add Rope 1 m
set mix 5 parsec
sub flour 5 m
```

Output:
```
rope = 18 m
rope = 3 m
invalid
rope dropped
not_found
flour sealed
conflict
spare unsealed
spare = 1 kg
invalid
not_found
denied
```
