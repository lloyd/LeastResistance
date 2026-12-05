# Word frequency

Count the words in a text and print the most frequent ones.

## Input

- Line 1: `k`, 1 ≤ k ≤ 1000.
- The rest of the input is the text: printable ASCII characters and newlines, at most 1000000 bytes. It contains at least one word.

A word is a maximal run of ASCII letters (`A`-`Z`, `a`-`z`). Words are compared without regard to case: `The`, `THE` and `the` are the same word.

## Output

The `k` most frequent words, one per line, as the word in lowercase, a space, and its count. Order by count, highest first; break ties by the word in ascending byte order. If there are fewer than `k` distinct words, print them all.

## Examples

### Example 1

Input:
```
2
the cat and the hat
```

Output:
```
the 2
and 1
```

### Example 2

Input:
```
10
Don't stop. DON'T!
```

Output:
```
don 2
t 2
stop 1
```

### Example 3

Input:
```
1
b a B A c
```

Output:
```
a 2
```
