# Red-black tree with rank and select

Implement a red-black tree of distinct integer keys, augmented with subtree sizes, and drive it with a script of operations. The tree's shape and colors are checked, so follow the algorithm exactly: it is the one in *Introduction to Algorithms* (Cormen, Leiserson, Rivest and Stein, 3rd edition, chapter 13).

Library ordered containers and balanced trees (such as `std::map`, `std::set`, `BTreeMap`, `BTreeSet` or `TreeMap`) are not allowed.

## The tree

Every node has a key, a color (red or black), a left child, a right child and a parent. A missing child is the leaf `nil`, which is black. Keys in the left subtree of a node are smaller than its key and keys in the right subtree are larger. The parent of the root is `nil`.

`LEFT-ROTATE(x)`, where `y = x.right` is not `nil`: `y`'s left subtree becomes `x`'s right subtree, `y` takes `x`'s place under `x`'s parent (or becomes the root), and `x` becomes `y`'s left child. `RIGHT-ROTATE(x)` is the mirror image, with left and right exchanged.

`TRANSPLANT(u, v)` puts `v` in `u`'s place under `u`'s parent (or makes `v` the root) and sets `v.p = u.p`, even when `v` is `nil`.

### Insert `k`

If `k` is already in the tree, do nothing. Otherwise descend from the root, going left when `k` is smaller than the node's key and right otherwise, and attach a new red node `z` with key `k` where the descent reached `nil`. Then:

```
while z.p is red:
    if z.p == z.p.p.left:
        y = z.p.p.right
        if y is red:
            z.p.color = black; y.color = black; z.p.p.color = red
            z = z.p.p
        else:
            if z == z.p.right:
                z = z.p
                LEFT-ROTATE(z)
            z.p.color = black; z.p.p.color = red
            RIGHT-ROTATE(z.p.p)
    else:
        (the same, with left and right exchanged)
root.color = black
```

### Delete `k`

If `k` is not in the tree, do nothing. Otherwise let `z` be its node:

```
y = z; y-original-color = y.color
if z.left == nil:
    x = z.right; TRANSPLANT(z, z.right)
elif z.right == nil:
    x = z.left; TRANSPLANT(z, z.left)
else:
    y = the node with the smallest key in z's right subtree
    y-original-color = y.color
    x = y.right
    if y.p == z:
        x.p = y
    else:
        TRANSPLANT(y, y.right)
        y.right = z.right; y.right.p = y
    TRANSPLANT(z, y)
    y.left = z.left; y.left.p = y
    y.color = z.color
if y-original-color is black:
    while x != root and x is black:
        if x == x.p.left:
            w = x.p.right
            if w is red:
                w.color = black; x.p.color = red
                LEFT-ROTATE(x.p)
                w = x.p.right
            if w.left is black and w.right is black:
                w.color = red
                x = x.p
            else:
                if w.right is black:
                    w.left.color = black; w.color = red
                    RIGHT-ROTATE(w)
                    w = x.p.right
                w.color = x.p.color; x.p.color = black; w.right.color = black
                LEFT-ROTATE(x.p)
                x = root
        else:
            (the same, with left and right exchanged)
    x.color = black
```

`x` may be `nil`; its parent is then the one recorded by `TRANSPLANT` or by `x.p = y`, and `x == x.p.left` holds when `x.p.left` is `nil`.

## Input

- Line 1: `q`, 1 ≤ q ≤ 120000.
- Then `q` lines, each an operation:
  - `insert k`: insert `k`, with the absolute value of `k` at most 10^9.
  - `delete k`: delete `k`, with the absolute value of `k` at most 10^9.
  - `rank k`: print the number of keys in the tree smaller than `k`, with the absolute value of `k` at most 10^9 + 1.
  - `select i`: print the `i`-th smallest key in the tree (counting from 1), or `none` if the tree has fewer than `i` keys; 1 ≤ i ≤ 120002.
  - `dump`: print `tree:` then, for each node in preorder (a node, then its left subtree, then its right subtree), a space, its key and `R` if it is red or `B` if it is black.

The dump operations print at most 200000 nodes in total.

## Output

One line for each `rank`, `select` and `dump`.

## Examples

### Example 1

Input:
```
9
insert 10
insert 20
insert 30
dump
insert 15
insert 25
dump
rank 20
select 2
```

Output:
```
tree: 20B 10R 30R
tree: 20B 10B 15R 30B 25R
2
15
```

### Example 2

Input:
```
19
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
delete 8
dump
delete 1
dump
select 5
rank 6
```

Output:
```
tree: 4B 2B 1B 3B 6B 5B 8R 7B 9B 10R
tree: 5B 2B 1B 3B 8B 6B 7R 9B 10R
tree: 5B 2B 1B 3B 9B 6B 7R 10B
tree: 5B 2B 3R 9R 6B 7R 10B
7
3
```

### Example 3

Input:
```
18
insert -5
insert 3
insert -9
insert 0
insert 7
insert -2
insert 11
insert 4
insert -7
dump
rank -3
rank 0
rank 1000
select 1
select 9
select 10
delete 3
dump
```

Output:
```
tree: -5B -9B -7R 3R 0B -2R 7B 4R 11R
3
4
9
-9
11
none
tree: -5B -9B -7R 4R 0B -2R 7B 11R
```
