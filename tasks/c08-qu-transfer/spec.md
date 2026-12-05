# quant: all-or-nothing transfer batches

Your workspace holds quant, a library of exact integer quantities and units,
with its reference in `quant.md`. Write a program that applies batches of
transfers between the library's registers, each batch all or nothing.
Connect once and make every change through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `quant_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents. Registers there hold amounts of
zero or more.

## Input

Each line is a batch, numbered from 1: one or more moves separated by `; `.
A move is `SRC DST AMOUNT UNIT`: move the quantity AMOUNT UNIT (AMOUNT is a
decimal integer of at least 1) from register SRC to register DST. Build the
quantity from AMOUNT and UNIT yourself and pass names and units to the
library as they are; it checks them.

## Output

Apply a batch's moves in order. A move is @@qu_withdraw of the quantity from
SRC, then @@qu_deposit of the same quantity into DST. If every move succeeds,
print `batch N ok`.

If a withdraw or deposit fails, stop the batch and undo every withdraw and
deposit of the batch that succeeded, newest first: undo a withdraw with
@@qu_deposit of the same quantity into the same register, and a deposit with
@@qu_withdraw of the same quantity from it. These undo steps cannot fail.
Then print `batch N failed at move K: KIND`, where K numbers the move within
the batch from 1 and KIND is the failure's kind as the library names it
(`insufficient`, `inexact`, `mismatch`, `denied`, ...).

After the last batch, list every register with @@qu_registers, at most 100
names per call, each call continuing after the last name of the one before,
and print `REG = AMOUNT UNIT` for each, as @@qu_load gives it, in that order.

## Examples

These use the store in `quant_fixture.txt`.

Input:
```
bank shelf 1 kg; shelf bin 500 g
jug mug 1 l
mug jug 250 ml; jug cask 3 l
```

Output:
```
batch 1 failed at move 2: inexact
batch 2 ok
batch 3 failed at move 1: inexact
bank = 5000 g
bin = 0 g
cask = 20 l
jug = 1 l
mug = 5 cup
safe = 100 kg
shelf = 3 kg
tape = 30 m
vault = 999999990 g
```

Input:
```
safe bin 1 kg
bin safe 1 g
tape bank 1 m
cask jug 30 l
bank bin 1 kg; bin ghost 1 kg
bank bin 2 kg; bin shelf 2 kg; shelf bank 5 kg
```

Output:
```
batch 1 failed at move 1: denied
batch 2 failed at move 1: insufficient
batch 3 failed at move 1: mismatch
batch 4 failed at move 1: insufficient
batch 5 failed at move 2: not_found
batch 6 ok
bank = 8000 g
bin = 0 g
cask = 20 l
jug = 2 l
mug = 1 cup
safe = 100 kg
shelf = 0 kg
tape = 30 m
vault = 999999990 g
```

Input:
```
bank bin 2000000000 g
bank Bin 1 g
bank bin 1 furlong
cask jug 1 cl
cask jug 15 l; jug cask 999999999 ml
bank vault 1 kg
bank vault 10 g; vault bank 3 kg
```

Output:
```
batch 1 failed at move 1: invalid
batch 2 failed at move 1: invalid
batch 3 failed at move 1: not_found
batch 4 failed at move 1: inexact
batch 5 failed at move 2: inexact
batch 6 failed at move 1: overflow
batch 7 ok
bank = 7990 g
bin = 0 g
cask = 20 l
jug = 2 l
mug = 1 cup
safe = 100 kg
shelf = 3 kg
tape = 30 m
vault = 999997000 g
```
