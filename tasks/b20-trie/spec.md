# Trie with prefix counts

Implement a trie (prefix tree) over lowercase words, with a count of words in every subtree, and drive it with a script of operations.

Library ordered containers, sorting and binary search (such as `sorted`, `bisect`, `std::set`, `std::map`, `std::sort`, `BTreeMap`, `sort.Strings`, `slices.Sort`, `Array.prototype.sort` or `table.sort`) are not allowed: every ordered result must come from walking the trie. Hash maps and arrays are allowed.

## The trie

The trie stores a set of distinct words. It has a root node for the empty prefix and one node for every nonempty string that is a prefix of at least one stored word (a word is a prefix of itself), and no other nodes. A node's children are labelled with distinct letters.

Words are ordered lexicographically by letter: a word comes before every longer word it is a prefix of, so `ban` < `banana` < `band`.

When words are removed, by `delete` or `prune`, every node that is no longer a prefix of any stored word is removed too, so the node count always follows the definition above. This includes nodes above the removed words: if `abc` is the only stored word, `prune ab` leaves only the root, not the nodes `a` and `ab`.

## Input

- Line 1: `q`, 1 ≤ q ≤ 70000.
- Then `q` lines, each an operation. `w` is a word of 1 to 40 letters `a` to `z`. `p` is a prefix of 0 to 40 letters `a` to `z`; when `p` is empty, it is omitted together with the space before it, so the line is just `count`, `prune` or `list k`.
  - `insert w`: add `w`; print `added`, or `exists` if `w` is already stored.
  - `delete w`: remove `w`; print `deleted`, or `missing` if `w` is not stored.
  - `prune p`: remove every stored word that starts with `p` (all words, if `p` is empty); print how many were removed.
  - `count p`: print how many stored words start with `p`.
  - `list k p`: with 1 ≤ k ≤ 1000, print the first `k` stored words that start with `p`, in lexicographic order, separated by single spaces (fewer if there are fewer), or `none` if there are none.
  - `nodes`: print the number of nodes in the trie, including the root.
  - `dump`: print `trie:`, then, if the trie has more than the root, a space and the serialization of the root.

The serialization of a node is the concatenation, over its children in alphabetical order, of: the child's letter; then `*` if the child's string is a stored word; then, if the child has children, `(`, the serialization of the child, and `)`. For the words `a`, `ab` and `b` it is `a*(b*)b*`.

The words inserted have at most 500000 letters in total, `list` operations have `k` summing to at most 200000, and dump operations print at most 2000000 characters in total.

## Output

One line for each operation.

## Examples

### Example 1

Input:
```
8
insert car
insert cat
insert cart
insert dog
count ca
list 10 ca
nodes
dump
```

Output:
```
added
added
added
added
3
car cart cat
9
trie: c(a(r*(t*)t*))d(o(g*))
```

### Example 2

Input:
```
12
insert a
insert ab
insert abc
delete ab
delete ab
dump
nodes
prune ab
dump
count
insert a
list 5
```

Output:
```
added
added
added
deleted
missing
trie: a*(b(c*))
4
1
trie: a*
1
exists
a
```

### Example 3

Input:
```
11
count
list 3
list 3 x
nodes
dump
prune
delete a
insert zz
prune zz
nodes
dump
```

Output:
```
0
none
none
1
trie:
0
missing
added
1
1
trie:
```
