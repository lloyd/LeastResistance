# Quotient filter

Implement a quotient filter, a compact hash table of fingerprints, and drive two of them, `A` and `B`, with a script of operations. The slot array of each filter is checked, metadata bits included, so follow the layout rules exactly.

Library hash maps, sets and filters must not hold the fingerprints: the filter is the slot array described below.

## Fingerprints

Both filters have the same parameters `q` and `r`. All arithmetic is on unsigned 64-bit integers: `>>` is a logical shift, and `+` and `*` wrap modulo 2^64.

```
mix64(x):
  z = (x + 0x9E3779B97F4A7C15) mod 2^64
  z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
  z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
  return z xor (z >> 31)
```

The fingerprint of key `k` is `f = mix64(k) >> (64 - q - r)`, the top `q + r` bits of the hash. Its *quotient* is `f >> r` (the top `q` bits) and its *remainder* is `f mod 2^r` (the low `r` bits). Two keys with the same fingerprint are indistinguishable to the filter.

## The filter

A filter is an array of `2^q` slots, numbered 0 to `2^q - 1`. Slot numbers wrap around: the slot after `2^q - 1` is 0, and every "next", "previous", "before" and "after" below is taken that way. A filter holds a set of fingerprints, each stored as its remainder in one slot. Each slot has three bits:

- **occupied:** 1 if the filter holds a fingerprint whose quotient is this slot's number, wherever that fingerprint is stored;
- **continuation:** 1 if the slot holds a remainder that is not the first of its run;
- **shifted:** 1 if the slot holds a fingerprint whose quotient is not this slot's number.

A slot is *empty* if it holds no remainder; then all three bits are 0. A slot that holds a remainder never has all three bits 0.

The fingerprints with the same quotient `x` form the *run* of `x`: their remainders, in ascending order, in consecutive slots. A *cluster* is a maximal sequence of consecutive non-empty slots that starts with a slot whose shifted bit is 0. Within a cluster, the runs appear one after another with no gaps, in the order of the occupied slots: the first run belongs to the cluster's first slot, the next run to the next slot (after it, in the cluster) whose occupied bit is 1, and so on. Every run starts at its quotient's slot or after it, as early as these rules allow.

### Insert

To insert the fingerprint with quotient `x` and remainder `v`:

1. If slot `x` is empty, store `v` there and set its occupied bit. Done.
2. Otherwise find the start of the run of `x`: go back from slot `x` to the nearest slot, at or before `x`, whose shifted bit is 0; that is the start of the cluster, and the start of its first run. From there, step forward run by run: each step moves the run position to the next slot whose continuation bit is 0 (the start of the next run) and moves the quotient to the next slot whose occupied bit is 1, until the quotient reaches `x`. If `x` has no run yet, count slot `x` as occupied for this walk; the position found is then where the new run starts.
3. If `x` already has a run that contains `v`, the fingerprint is a duplicate: change nothing. Otherwise the new remainder goes at the first slot of the run of `x` whose remainder is greater than `v`, or right after the run's last slot if there is none (or at the position found in step 2 if `x` has no run).
4. Move the contents of every slot from that position up to, but not including, the first empty slot at or after it, one slot forward (each remainder keeps its continuation bit and gets shifted bit 1; occupied bits stay with their slots). Store `v` at the position and set the occupied bit of slot `x`. Then set the continuation and shifted bits of the new slot, and the continuation bit of the slot after it, to what the definitions above require.

The rules determine the layout from the set of fingerprints alone: inserting the same fingerprints in any order gives the same slots.

## Operations

- **`insert F k`:** insert the fingerprint of key `k` into filter `F`; print `ok` if it was added or `dup` if it was already there.
- **`lookup F k`:** print `yes` if filter `F` holds the fingerprint of key `k`, otherwise `no`.
- **`merge D S`:** insert every fingerprint of filter `S` into filter `D`, in ascending order of quotient and then remainder, and print how many were added. `S` is unchanged. `D` and `S` are different filters.
- **`count F`:** print how many fingerprints filter `F` holds.
- **`dump F`:** print `F:` then, for each slot in order, a space and either `.` for an empty slot, or the occupied, continuation and shifted bits as three digits, a colon and the remainder in decimal (for example `011:42`).

## Input

- Line 1: `q`, `r` and the number of operations `n`, separated by spaces; 1 ≤ q ≤ 16, 1 ≤ r, q + r ≤ 64, 1 ≤ n ≤ 200000.
- Then `n` lines, one operation each, as above. `F`, `D` and `S` are `A` or `B`.

Keys are integers from 0 to 10^18 − 1. No filter ever holds more than `2^q - 1` fingerprints, so every filter always has an empty slot. The dump operations print at most 300000 slots in total.

## Output

One line for each operation.

## Examples

### Example 1

Input:
```
3 4 8
insert A 1
insert A 2
insert A 3
insert A 4
dump A
lookup A 2
lookup A 5
count A
```

Output:
```
ok
ok
ok
ok
A: 100:14 . . 100:7 100:8 011:11 . .
yes
no
4
```

### Example 2

Input:
```
2 1 6
insert A 1
insert A 2
insert A 1
insert A 7
lookup A 9
dump A
```

Output:
```
ok
dup
dup
ok
no
A: . 100:1 100:0 .
```

### Example 3

Input:
```
4 48 13
insert A 1
insert A 2
insert A 3
insert A 4
insert A 5
insert A 6
insert A 7
insert A 8
insert A 9
insert A 10
dump A
lookup A 3
lookup A 11
```

Output:
```
ok
ok
ok
ok
ok
ok
ok
ok
ok
ok
A: 100:150019649348994 100:229459941503000 . . . . 100:52998567508124 011:66787249328928 011:254254399759160 100:18291708432421 111:129207076243829 111:252222408423763 001:258338791876358 001:235614886354686 . .
yes
no
```
