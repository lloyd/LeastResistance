# kvtape: replay a change script

Your workspace holds kvtape, a key-value tape library, with its reference in
`kvtape.md`. Write a program that applies a change script to one tape through
the library and reports each result. Connect once and make every change
through the client: the tests check the library's final state, and a run may
make at most twice the calls a careful solution makes.

The store starts from `kvtape_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

The first line is `tape NAME`. Each later line is one command:

- `set KEY VALUE`: put the key; print the record's offset.
- `get KEY`: print the key's value.
- `del KEY`: remove the key; print the delete record's offset.
- `has KEY`: print `yes` if the key is live, else `no`.
- `count`: print the number of live keys.
- `list PREFIX` or `list`: print every live key that starts with the prefix
  (any key, without one), in ascending order, one `KEY VALUE` line each, then
  `listed N`, where N is how many were printed. Read them with @@scan, at most
  100 per call, each call continuing after the last key of the one before.
- `compact`: compact the tape; print `dropped N`.

VALUE is an integer with absolute value below 2^53.

## Output

Before the first command, check the tape with @@open; if it does not exist,
create it with @@create and print `created NAME`.

For each command print its line or lines. A command that fails because a key
is not live prints `missing`; one that fails because a key is malformed prints
`invalid`. Use the library for every check: do not validate keys yourself.

## Examples

These use the store in `kvtape_fixture.txt`.

Input:
```
tape pantry
get flour
get sugar
set sugar 7
has sugar
count
list
```

Output:
```
12
missing
5
yes
4
flour 12
oil 2
salt 1
sugar 7
listed 4
```

Input:
```
tape cellar
set wine 6
set wine 5
del wine
del wine
list
compact
```

Output:
```
created cellar
0
1
2
missing
listed 0
dropped 3
```

Input:
```
tape garage
list n
set Nails 3
set nails 900719925474099
compact
list
```

Output:
```
nuts 38
listed 1
invalid
2
dropped 0
bolts 40
nails 900719925474099
nuts 38
listed 3
```
