# B-tree of minimum degree t

Implement a B-tree of distinct integer keys with minimum degree `t` and drive it with a script of operations. The contents of every node are checked, so follow the algorithm exactly: it is the single-pass insertion and deletion of *Introduction to Algorithms* (Cormen, Leiserson, Rivest and Stein, 3rd edition, chapter 18), with the choices that book leaves open fixed below.

Library ordered containers and balanced trees (such as `std::map`, `std::set`, `BTreeMap`, `BTreeSet` or `TreeMap`) are not allowed.

## The tree

Each node holds a sorted list of keys. A leaf has no children; an internal node with `m` keys has `m + 1` children, and the keys of child `j` (counting from 0) lie between key `j - 1` and key `j` of the node. All leaves are at the same depth. Every node other than the root has between `t - 1` and `2t - 1` keys. A node is *full* when it has `2t - 1` keys. The empty tree is a single leaf with no keys.

**Splitting** child `j` of node `x`, where the child `c` is full with keys `c[0] .. c[2t-2]`: `c` keeps keys `c[0] .. c[t-2]` and its first `t` children; a new node gets keys `c[t] .. c[2t-2]` and the last `t` children of `c`; key `c[t-1]` is inserted into `x` as its key `j`, and the new node becomes child `j + 1` of `x`.

**Merging** children `j` and `j + 1` of node `x`: child `j` gets key `j` of `x` appended, then all keys and children of child `j + 1`; key `j` and child `j + 1` are removed from `x`.

After any merge, if the root has no keys, its only child becomes the root.

### Insert `k`

If `k` is already in the tree, do nothing. Otherwise:

1. If the root is full, make a new root with no keys whose only child is the old root, and split that child.
2. Let `x` be the root. While `x` is internal: let `j` be the number of keys of `x` smaller than `k`. If child `j` is full, split it, and then if `k` is greater than key `j` of `x`, add 1 to `j`. Let `x` be child `j`.
3. Insert `k` into the leaf `x` in sorted position.

### Delete `k`

If `k` is not in the tree, do nothing. Otherwise let `x` be the root and repeat:

1. If `k` is key `j` of `x` and `x` is a leaf: remove it and stop.
2. If `k` is key `j` of `x` and `x` is internal, let `y` be child `j` and `z` child `j + 1`:
   - (a) If `y` has at least `t` keys: let `k'` be the largest key in the subtree of `y` (follow last children down to a leaf and take its last key). Replace key `j` of `x` with `k'`, then continue deleting `k'` with `x = y`.
   - (b) Otherwise, if `z` has at least `t` keys: let `k'` be the smallest key in the subtree of `z`. Replace key `j` of `x` with `k'`, then continue deleting `k'` with `x = z`.
   - (c) Otherwise merge children `j` and `j + 1` of `x`, and continue deleting `k` with `x = y`.
3. Otherwise `x` is internal and `k` is not in it. Let `j` be the number of keys of `x` smaller than `k`, and `c` child `j`. If `c` has exactly `t - 1` keys, the first rule that applies is used:
   - (a) If `c` has a left sibling (child `j - 1`) with at least `t` keys: key `j - 1` of `x` is inserted at the front of `c`'s keys, the last key of the sibling replaces key `j - 1` of `x`, and if the sibling is internal its last child moves to the front of `c`'s children.
   - (b) If `c` has a right sibling (child `j + 1`) with at least `t` keys: key `j` of `x` is appended to `c`'s keys, the first key of the sibling replaces key `j` of `x`, and if the sibling is internal its first child moves to the end of `c`'s children.
   - (c) If `c` has a right sibling: merge children `j` and `j + 1` of `x`.
   - (d) Otherwise merge children `j - 1` and `j` of `x`, and let `c` be the merged node.

   Continue with `x = c`.

## Input

- Line 1: `t` and `q`, 2 ≤ t ≤ 10, 1 ≤ q ≤ 120000.
- Then `q` lines, each an operation, with the absolute value of `k` at most 10^9:
  - `insert k`: insert `k`.
  - `delete k`: delete `k`.
  - `find k`: print `yes` if `k` is in the tree, otherwise `no`.
  - `dump`: print every node in preorder (a node, then the subtrees of its children from first to last), separated by single spaces. A node is printed as `[`, its keys separated by single spaces, then `]`. The empty tree is printed as `[]`.

The dump operations print at most 200000 keys in total.

## Output

One line for each `find` and `dump`.

## Examples

### Example 1

Input:
```
2 17
insert 1
insert 2
insert 3
insert 4
insert 5
insert 6
insert 7
insert 8
insert 9
insert 10
dump
delete 4
dump
delete 6
dump
find 6
find 7
```

Output:
```
[4] [2] [1] [3] [6 8] [5] [7] [9 10]
[5] [2] [1] [3] [8] [6 7] [9 10]
[2 5 8] [1] [3] [7] [9 10]
no
yes
```

### Example 2

Input:
```
2 18
insert 50
insert 40
insert 30
insert 20
insert 10
insert 60
insert 70
insert 80
insert 90
dump
delete 50
dump
delete 20
dump
delete 10
dump
delete 80
dump
```

Output:
```
[40 60] [10 20 30] [50] [70 80 90]
[30 60] [10 20] [40] [70 80 90]
[30 60] [10] [40] [70 80 90]
[60] [30 40] [70 80 90]
[60] [30 40] [70 90]
```

### Example 3

Input:
```
2 26
insert 8
insert -3
insert 15
insert 0
insert 22
insert -10
insert 4
insert 9
insert 1
insert 30
insert -7
insert 12
insert 5
dump
delete 15
dump
delete 0
dump
delete 8
dump
delete -10
dump
delete 22
dump
delete 4
dump
```

Output:
```
[8] [-3 1] [-10 -7] [0] [4 5] [15] [9 12] [22 30]
[1] [-3] [-10 -7] [0] [8 12] [4 5] [9] [22 30]
[8] [-7 1] [-10] [-3] [4 5] [12] [9] [22 30]
[5] [-7 1] [-10] [-3] [4] [12] [9] [22 30]
[5] [1] [-7 -3] [4] [12] [9] [22 30]
[1 5 12] [-7 -3] [4] [9] [30]
[-3 5 12] [-7] [1] [9] [30]
```
