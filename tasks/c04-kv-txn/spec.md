# kvtape: all-or-nothing groups with mark and rewind

Your workspace holds kvtape, a key-value tape library, with its reference in
`kvtape.md`. Write a program that applies groups of operations to tapes so
that each group either takes effect whole or leaves no trace. Connect once
and make every change through the client: the tests check the library's
final state, and a run may make at most twice the calls a careful solution
makes.

The store starts from `kvtape_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

Top-level lines, run in order:

- `begin LABEL`, then operation lines, then `end`: a group.
- `check TAPE`: print `TAPE records R live L`, from @@records then @@size.
- `compact TAPE`: compact the tape; print `TAPE dropped D`.

For `check` and `compact`, a tape that does not exist prints `TAPE missing`
and a malformed name prints `TAPE invalid`.

Operations, numbered from 1 within their group:

- `set TAPE KEY VALUE`: put the key.
- `del TAPE KEY`: remove the key.
- `add TAPE KEY DELTA`: get the key's value, then put the value plus DELTA.
- `move SRC DST KEY`: get the key's value from SRC, put it into DST, then
  remove the key from SRC. SRC and DST may be the same tape.
- `expect TAPE KEY VALUE`: get the key's value; the operation fails with
  kind `mismatch` if it is not VALUE.
- `abort`: fails with kind `aborted`.

VALUE and DELTA are integers that fit in 64 bits; the library decides which
values it accepts.

## Groups

`set`, `del`, `add` and `move` write. Before an operation that writes, take
a @@mark of each tape it writes that the group has not marked yet (for
`move`, SRC then DST). A failing mark fails the operation with its kind.

Run the operations in order. An operation fails when a library call it makes
fails; its kind is that call's kind (`invalid` or `not_found`), or `mismatch`
or `aborted` as above. At the first failure, stop the group: @@rewind every
tape the group marked to its mark, and skip the group's remaining
operations. Print `LABEL failed N KIND undone U`, where N is the failing
operation's number and U the number of records the group had appended.
A group with no failure prints `LABEL ok W`, where W is the number of
records it appended.

Use the library for every check: do not validate names, keys or values
yourself.

## Examples

These use the store in `kvtape_fixture.txt`.

Input:
```
begin pay
add cash alice -30
add cash bob 30
set audit pay.1 30
end
check cash
check audit
```

Output:
```
pay ok 3
cash records 6 live 3
audit records 1 live 1
```

Input:
```
begin sell
move stock cash fig
set audit sold.fig 9
expect cash fig 8
set audit x 1
end
begin bad
set audit ok 1
del stock apple
end
check stock
check audit
```

Output:
```
sell failed 3 mismatch undone 3
bad failed 2 not_found undone 1
stock records 4 live 2
audit records 0 live 0
```

Input:
```
begin ship
add cash bob 1
move stock vault pear
end
begin huge
add cash alice 9007199254740891
add cash alice 1
end
check cash
compact cash
check cash
check vault
```

Output:
```
ship failed 2 not_found undone 1
huge failed 2 invalid undone 1
cash records 4 live 3
cash dropped 1
cash records 3 live 3
vault missing
```
