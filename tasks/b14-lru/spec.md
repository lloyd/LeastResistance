# LRU cache

Implement a least-recently-used cache of integer keys and values, and drive it with a script of operations. Every operation must take O(1) time apart from its output, and the cache's recency order is checked, so follow the rules exactly.

Keep the recency order in a doubly linked list you write yourself, with a hash map from key to list node. Library ordered or linked containers are not allowed (such as `OrderedDict`, `functools.lru_cache`, `std::list`, `container/list`, `LinkedList` or `VecDeque`), and neither is relying on the iteration order of a hash map or object (such as the insertion order of a Python `dict` or a JavaScript `Map` or object).

## The cache

The cache holds distinct keys, each with a value, ordered by recency: the most recently used entry first, the least recently used last. It has a capacity `c`, which can change.

- **Evicting:** while the cache holds more than `c` entries, remove the least recently used entry and print `evict k v` for its key `k` and value `v`.
- **`put k v`:** if `k` is in the cache, set its value to `v` and make it the most recently used entry. Otherwise insert it as the most recently used entry. Then evict. With capacity 0 the new entry is evicted at once.
- **`get k`:** if `k` is in the cache, print its value and make it the most recently used entry; otherwise print `miss`.
- **`peek k`:** if `k` is in the cache, print its value without changing the order; otherwise print `miss`.
- **`add k d`:** if `k` is in the cache, add `d` to its value, print the new value and make it the most recently used entry; otherwise print `miss`.
- **`del k`:** if `k` is in the cache, remove it and print `deleted`; otherwise print `miss`.
- **`cap c`:** set the capacity to `c`, then evict.
- **`dump`:** print `cache:` then, for each entry from the most to the least recently used, a space and `k=v`.

## Input

- Line 1: the initial capacity `c` and the number of operations `q`, separated by a space; 0 ≤ c ≤ 200000 and 1 ≤ q ≤ 200000.
- Then `q` lines, one operation each, as above.

Keys are integers from 0 to 10^18. In `put` and `add`, `v` and `d` have absolute value at most 10^18, and every value the cache ever holds has absolute value at most 9 × 10^18. The capacity in `cap` is from 0 to 400000. The dump operations print at most 200000 entries in total.

## Output

The lines printed by the operations, in order. Operations that print nothing (a `put` or `cap` that evicts nothing) produce no line.

## Examples

### Example 1

Input:
```
2 5
put 1 10
put 2 20
get 1
put 3 30
dump
```

Output:
```
10
evict 2 20
cache: 3=30 1=10
```

### Example 2

Input:
```
3 7
put 9007199254740993 9007199254740993
put 9007199254740992 1
add 9007199254740993 2
peek 9007199254740992
dump
cap 1
dump
```

Output:
```
9007199254740995
1
cache: 9007199254740993=9007199254740995 9007199254740992=1
evict 9007199254740992 1
cache: 9007199254740993=9007199254740995
```

### Example 3

Input:
```
2 10
add 1 1
put 1 1
put 1 2
put 1 3
dump
cap 0
dump
cap 5
put 7 7
dump
```

Output:
```
miss
cache: 1=3
evict 1 3
cache:
cache: 7=7
```
