# Sieve of Eratosthenes with prime-gap queries

Answer prime-counting and prime-gap queries with a sieve of Eratosthenes.

## Input

- Line 1: `q`, 1 ≤ q ≤ 100000.
- Then `q` lines, each one integer `n`, 2 ≤ n ≤ 2000000.

## Output

One line per query: `c g`, where `c` is the number of primes less than or equal to `n`, and `g` is `p_next - p_prev`: `p_prev` is the largest prime less than or equal to `n`, and `p_next` is the smallest prime greater than `n`.

## Examples

### Example 1

Input:
```
3
2
10
24
```

Output:
```
1 1
4 4
9 6
```

### Example 2

Input:
```
1
3
```

Output:
```
2 2
```

### Example 3

Input:
```
2
100
97
```

Output:
```
25 4
25 4
```
