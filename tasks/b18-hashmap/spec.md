# Open-addressing hash map

Implement a hash map from 64-bit integer keys to integer values with open addressing, and drive it with a script of operations. The slot array is checked, so follow the hashing, probing and resizing rules exactly.

Library hash maps, dictionaries and sets (such as `dict`, `set`, `map`, `std::unordered_map`, `HashMap`, `Map`, or tables or objects indexed by key) are not allowed for the map: store the entries in a slot array you manage.

## Hashing

A key `k` is a signed 64-bit integer. Its hash is `mix64(x)`, where `x` is the two's complement bit pattern of `k` read as an unsigned 64-bit integer, and all arithmetic is on unsigned 64-bit integers (`>>` is a logical shift, `*` and `+` wrap modulo 2^64):

```
mix64(x):
  z = (x + 0x9E3779B97F4A7C15) mod 2^64
  z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
  z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
  return z xor (z >> 31)
```

## The table

The table is an array of `m` slots, where `m` is a power of two, initially 8. Each slot is *empty*, a *tombstone*, or *live*, holding one key and its value. The map tracks `live`, the number of live slots, and `tomb`, the number of tombstones.

The **probe sequence** of key `k` in a table of `m` slots is `p0, p1, p2, ...` where `p0 = mix64(k) mod m` and `p(j) = (p(j-1) + j) mod m`; that is, the offsets from `p0` are the triangular numbers 0, 1, 3, 6, 10, ...

**Search for `k`:** follow the probe sequence until a live slot holding `k` (found) or an empty slot (not found). Tombstones and live slots holding other keys are passed over.

- **`get k`:** search; print the value if found, otherwise `missing`.
- **`del k`:** search; if found, turn the slot into a tombstone (`live` decreases and `tomb` increases by one) and print `deleted`, otherwise print `missing`.
- **`put k v`:** search. If found, replace the value in place and print `updated`. If not found:
  1. If `4 × (live + tomb + 1) > 3 × m`, **rebuild**: the new size `m'` is the smallest power of two that is at least 8 and at least `2 × (live + 1)` (it may be smaller than `m`). Make an array of `m'` empty slots, then take the live entries of the old array in increasing slot index and put each one in the first empty slot of its probe sequence in the new array. Tombstones are discarded, so `tomb` becomes 0. Finally put `(k, v)` in the first empty slot of its probe sequence in the new array.
  2. Otherwise, put `(k, v)` in the first tombstone passed during the search (then `tomb` decreases by one), or, if the search passed none, in the empty slot where it stopped.

  Then `live` increases by one and the operation prints `inserted`.
- **`dump`:** print `size m live L tomb T:` with the current values, then, for each slot in index order, a space and `.` for an empty slot, `#` for a tombstone or `k=v` for a live slot.

## Input

- Line 1: `q`, 1 ≤ q ≤ 200000.
- Then `q` lines, one operation each, as above.

Keys and values are signed 64-bit integers: from -9223372036854775808 to 9223372036854775807. The dump operations print at most 400000 slots in total.

## Output

One line for each operation.

## Examples

### Example 1

Input:
```
6
put 1 100
put 2 200
get 1
get 3
del 2
dump
```

Output:
```
inserted
inserted
100
missing
deleted
size 8 live 1 tomb 1: . 1=100 . . . . # .
```

### Example 2

Input:
```
12
put 1 10
put 2 20
put 3 30
put 4 40
put 5 50
put 6 60
put 7 70
dump
del 3
del 4
put 3 33
dump
```

Output:
```
inserted
inserted
inserted
inserted
inserted
inserted
inserted
size 16 live 7 tomb 0: 6=60 1=10 . . . . . 7=70 . . 4=40 5=50 . 3=30 2=20 .
deleted
deleted
inserted
size 16 live 6 tomb 1: 6=60 1=10 . . . . . 7=70 . . # 5=50 . 3=33 2=20 .
```

### Example 3

Input:
```
16
put 10 10
put 11 11
put 12 12
put 13 13
put 14 14
put 15 15
del 10
del 11
del 12
del 13
del 14
dump
put 1 1
put 2 2
dump
get 15
```

Output:
```
inserted
inserted
inserted
inserted
inserted
inserted
deleted
deleted
deleted
deleted
deleted
size 8 live 1 tomb 5: 15=15 . # # . # # #
inserted
inserted
size 8 live 3 tomb 0: . 1=1 . . . 15=15 2=2 .
15
```
