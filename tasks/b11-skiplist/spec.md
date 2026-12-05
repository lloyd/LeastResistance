# Skip list with SplitMix64 levels

Implement a skip list of distinct integer keys whose node levels come from a seeded SplitMix64 generator, and drive it with a script of operations. Every level of the list is checked, so follow the rules exactly.

Library ordered containers and balanced trees (such as `std::map`, `std::set`, `BTreeMap`, `BTreeSet` or `TreeMap`) and library random number generators are not allowed.

## The generator

The generator has a 64-bit unsigned state, initially the seed. Each draw does the following, where every operation is on unsigned 64-bit integers and `mod 2^64` keeps the low 64 bits:

```
state = (state + 0x9E3779B97F4A7C15) mod 2^64
z = state
z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
return z xor (z >> 31)
```

## The skip list

Each node holds a key and a level between 1 and 8; a node of level `h` is linked into lists 1 to `h`. List `i` holds, in ascending order, every key whose node has level at least `i`, so list 1 holds every key. The *height* of the skip list is the largest level of any node in it, or 0 when it is empty.

- **Insert `k`:** if `k` is already present, do nothing and draw nothing. Otherwise choose the new node's level as below, then link it into lists 1 to its level.
  ```
  level = 1
  while level < 8:
      r = draw()
      if r < 2^63: stop
      level = level + 1
  ```
  The generator is drawn only here, and no draw happens once the level reaches 8.
- **Delete `k`:** if `k` is present, unlink its node from every list it is in; otherwise do nothing.
- **Search `k`:** start before the first node at level `h`, the current height. For each level `i` from `h` down to 1, move forward along list `i` while the next node's key is smaller than `k`, counting each move. Then `k` is present if the next node along list 1 has key `k`. Print `yes` or `no`, a space, and the number of moves.

## Input

- Line 1: `seed` and `q`, 0 ≤ seed < 2^63, 1 ≤ q ≤ 120000.
- Then `q` lines, each an operation, with the absolute value of `k` at most 10^9:
  - `insert k`, `delete k`, `search k`: as above.
  - `dump`: print `empty` if the skip list is empty. Otherwise, for each level `i` from the height down to 1, print a line `Li:` followed by, for each key in list `i` in ascending order, a space and the key.

The dump operations print at most 300000 keys in total.

## Output

One line for each `search`, and the lines of each `dump`.

## Examples

### Example 1

Input:
```
1 9
insert 30
insert 10
insert 50
insert 20
insert 40
dump
search 40
search 35
search 5
```

Output:
```
L4: 30 50
L3: 30 50
L2: 20 30 40 50
L1: 10 20 30 40 50
yes 1
no 1
no 0
```

### Example 2

Input:
```
42 10
dump
search 7
insert 7
insert 7
dump
delete 7
delete 7
dump
insert 9
dump
```

Output:
```
empty
no 0
L2: 7
L1: 7
empty
L1: 9
```

### Example 3

Input:
```
9223372036854775807 10
insert -3
insert 8
insert -1
insert 0
insert 5
insert 2
dump
search 100
delete 0
dump
```

Output:
```
L5: 2
L4: 2
L3: 2 8
L2: 2 8
L1: -3 -1 0 2 5 8
no 2
L5: 2
L4: 2
L3: 2 8
L2: 2 8
L1: -3 -1 2 5 8
```
