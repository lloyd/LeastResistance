# Sum, min, max and mean

Read a list of integers and print their sum, minimum, maximum and mean.

## Input

- Line 1: `n`, the number of integers, 1 ≤ n ≤ 100000.
- Line 2: `n` integers separated by single spaces, each with absolute value at most 1000000.

## Output

Four lines:

```
sum S
min A
max B
mean M
```

`M` is the exact mean `S / n` rounded to the nearest hundredth, with ties rounded away from zero. Write it with at least one digit before the decimal point and exactly two after it. Write a leading `-` only when the rounded value is below zero, so a mean that rounds to zero is `0.00`.

## Examples

### Example 1

Input:
```
4
1 2 3 4
```

Output:
```
sum 10
min 1
max 4
mean 2.50
```

### Example 2

Input:
```
3
-1 -1 0
```

Output:
```
sum -2
min -1
max 0
mean -0.67
```

### Example 3

Input:
```
8
1 0 0 0 0 0 0 -2
```

Output:
```
sum -1
min -2
max 1
mean -0.13
```
