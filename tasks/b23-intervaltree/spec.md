# AVL interval tree

Implement an interval tree as an AVL tree of closed intervals, each node augmented with the largest right endpoint in its subtree, and drive it with a script of operations. The tree's shape is checked, so follow the algorithm exactly.

Library ordered containers and binary search (such as `bisect`, `std::set`, `std::map`, `BTreeMap`, `BTreeSet` or `sort.Search`) are not allowed.

## The tree

The tree stores a set of distinct intervals `[lo, hi]` with `lo ≤ hi`. Intervals are ordered by key `(lo, hi)`: by `lo`, then by `hi`. Every node holds one interval, its height and its `max`. Every interval in a node's left subtree has a smaller key than the node's, and every one in its right subtree a larger key.

- The height of an empty subtree is 0; a node's height is 1 plus the larger of its children's heights.
- A node's `max` is the largest of its own `hi` and its children's `max`.
- **Update** a node: recompute its height and `max` from its children.
- **Rotate right** at node `n` with left child `x`: `x`'s right subtree becomes `n`'s left subtree, `n` becomes `x`'s right child, and `x` takes `n`'s place. Update `n`, then `x`. **Rotate left** is the mirror image.
- **Rebalance** a node `n`: update `n`, then let `b` be the height of its left subtree minus that of its right subtree.
  - If `b > 1`: if the left child's left subtree has a smaller height than the left child's right subtree, rotate left at the left child. Then rotate right at `n`.
  - If `b < -1`: if the right child's right subtree has a smaller height than the right child's left subtree, rotate right at the right child. Then rotate left at `n`.
- **Insert** `k` into a subtree: if it is empty, the result is a new leaf. Otherwise insert `k` into the left subtree if `k` is smaller than the node's key, else into the right subtree, then rebalance the node.
- **Delete** `k` from a subtree rooted at `n`: if `k` is smaller than `n`'s key, delete it from the left subtree; if larger, from the right subtree. If it is `n`'s key: when `n` has no left child, the result is its right subtree; otherwise, when `n` has no right child, the result is its left subtree; otherwise copy the interval of `n`'s in-order successor (the smallest key in its right subtree) into `n` and delete that key from `n`'s right subtree. Unless the result was `n`'s child subtree, rebalance `n`.

Insert and delete start at the root. So every node on the path from the root to the changed position is rebalanced, from the bottom up.

## Input

- Line 1: `q`, 1 ≤ q ≤ 80000.
- Then `q` lines, each an operation. All numbers are integers with absolute value at most 10^9, and `lo ≤ hi`, `a ≤ b`.
  - `insert lo hi`: insert `[lo, hi]`; print `added`, or `exists` if it is already stored (the tree does not change).
  - `delete lo hi`: delete `[lo, hi]`; print `deleted`, or `missing` if it is not stored (the tree does not change).
  - `stab x`: print every stored interval that contains `x`, that is with `lo ≤ x ≤ hi`.
  - `overlap a b`: print every stored interval that shares a point with `[a, b]`, that is with `lo ≤ b` and `a ≤ hi`.
  - `size`: print the number of stored intervals.
  - `dump`: print `tree:`, then, for each node in preorder (node, then its left subtree, then its right subtree), a space and `lo,hi,max`.

`stab` and `overlap` print the matching intervals in increasing key order, each as `lo,hi`, separated by single spaces, or `none` if no interval matches. They print at most 200000 intervals in total, and dump operations print at most 50000 nodes in total.

## Output

One line for each operation.

## Examples

### Example 1

Input:
```
7
insert 5 10
insert 1 3
insert 12 15
stab 2
stab 11
overlap 3 12
dump
```

Output:
```
added
added
added
1,3
none
1,3 5,10 12,15
tree: 5,10,15 1,3,3 12,15,15
```

### Example 2

Input:
```
11
insert 1 1
insert 2 2
insert 3 3
dump
insert 4 4
insert 5 5
dump
delete 2 2
dump
delete 2 2
size
```

Output:
```
added
added
added
tree: 2,2,3 1,1,1 3,3,3
added
added
tree: 2,2,5 1,1,1 4,4,5 3,3,3 5,5,5
deleted
tree: 3,3,5 1,1,1 4,4,5 5,5,5
missing
4
```

### Example 3

Input:
```
13
insert 10 20
insert 5 30
insert 15 16
insert 1 2
insert 25 40
insert 3 4
dump
delete 10 20
dump
overlap 4 15
stab 30
delete 5 30
dump
```

Output:
```
added
added
added
added
added
added
tree: 10,20,40 3,4,30 1,2,2 5,30,30 15,16,40 25,40,40
deleted
tree: 15,16,40 3,4,30 1,2,2 5,30,30 25,40,40
3,4 5,30 15,16
5,30 25,40
deleted
tree: 15,16,40 3,4,4 1,2,2 25,40,40
```
