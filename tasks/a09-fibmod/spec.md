# Fibonacci mod p by matrix exponentiation

Compute Fibonacci numbers modulo `p` for very large indices, using matrix exponentiation (or fast doubling).

`F(0) = 0`, `F(1) = 1`, and `F(n) = F(n-1) + F(n-2)`.

## Input

- Line 1: `q`, 1 ≤ q ≤ 10000.
- Then `q` lines, each `n p`, with 0 ≤ n ≤ 10^18 and 2 ≤ p ≤ 2147483647.

## Output

One line per query: `F(n) mod p`.

## Examples

### Example 1

Input:
```
3
0 7
1 7
10 1000
```

Output:
```
0
1
55
```

### Example 2

Input:
```
1
90 1000000007
```

Output:
```
210345902
```

### Example 3

Input:
```
2
100 2
5 5
```

Output:
```
1
0
```
