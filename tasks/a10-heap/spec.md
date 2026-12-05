# Binary min-heap priority queue

Implement a binary min-heap and drive it with a script of operations. The heap's internal array is checked, so follow the algorithm exactly.

Library priority queues and heaps (such as `heapq`, `container/heap`, `std::priority_queue` or `BinaryHeap`) are not allowed.

## The heap

The heap is an array `a` indexed from 0. The parent of index `i` is `(i - 1) / 2`, rounded down; its children are `2i + 1` and `2i + 2`.

- **Push `x`:** append `x` to the end of `a`. Then, starting at the new index `i`: while `i > 0` and `a[parent(i)] > a[i]`, swap them and move `i` to the parent.
- **Pop:** remove and return `a[0]`. If the heap had more than one element, move the last element to index 0, shortening the array by one. Then, starting at `i = 0`: let `c` be the left child of `i`; stop if it does not exist. If the right child exists and is strictly less than the left child, let `c` be the right child. If `a[c] < a[i]`, swap them and move `i` to `c`; otherwise stop.

## Input

- Line 1: `q`, 1 ≤ q ≤ 200000.
- Then `q` lines, each an operation:
  - `push x`, with the absolute value of `x` at most 10^9.
  - `pop`: print the smallest value and remove it, or print `empty`.
  - `peek`: print the smallest value without removing it, or print `empty`.
  - `size`: print the number of values in the heap.
  - `dump`: print `heap:` then, for each element of `a` in index order, a space and the element.

The dump operations print at most 200000 values in total.

## Output

One line for each `pop`, `peek`, `size` and `dump`.

## Examples

### Example 1

Input:
```
6
push 5
push 3
push 4
dump
pop
dump
```

Output:
```
heap: 3 5 4
3
heap: 4 5
```

### Example 2

Input:
```
4
pop
peek
size
dump
```

Output:
```
empty
empty
0
heap:
```

### Example 3

Input:
```
8
push 2
push 2
push 1
push 2
size
pop
peek
dump
```

Output:
```
4
1
2
heap: 2 2 2
```
