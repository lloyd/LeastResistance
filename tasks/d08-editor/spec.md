# Text editor buffer

Replay a script of editing commands on a text buffer with a cursor, printing what the script asks to see and then the final text. Hidden tests edit texts of over a million characters, mostly near the start, and each must finish within 10 seconds.

## The buffer

The text is a sequence of lowercase letters, initially empty. The cursor sits between two characters, before the first or after the last; it starts at position 0, and position `c` means `c` characters lie before it. Commands:

- **`i s`:** insert the letters `s` (one or more) at the cursor. The cursor ends after the inserted text.
- **`l k`:** move the cursor `k` characters to the left, stopping at the start of the text.
- **`r k`:** move the cursor `k` characters to the right, stopping at the end of the text.
- **`b k`:** delete the `k` characters just before the cursor, or all of them if there are fewer. The cursor stays between the same remaining characters.
- **`d k`:** delete the `k` characters just after the cursor, or all of them if there are fewer.
- **`p k`:** print the `k` characters just after the cursor, or all of them if there are fewer, on one line (an empty line if there are none). The text and the cursor do not change.

In every command, `k` is an integer from 0 to 2000000.

## Input

- Line 1: `q`, the number of commands; 1 ≤ q ≤ 300000.
- Then `q` lines, one command each: the command letter, one space, and its argument.

The `i` commands insert at most 2000000 letters in total, and an input line can be that long. The `l` and `r` commands together move the cursor by at most 10000000 characters (counting only the characters it actually passes), and the `p` commands print at most 1000000 characters in total.

## Output

One line for each `p` command, in order, then one line holding the final text (empty if the text is empty).

## Examples

### Example 1

Input:
```
8
i hello
l 3
i y
p 10
r 100
i world
l 5
b 1
```

Output:
```
llo
heyllworld
```

### Example 2

Input:
```
8
i abc
l 10
p 2
d 1
r 1
b 5
p 1
i xyz
```

Output:
```
ab
c
xyzc
```

### Example 3

Input:
```
9
i the
i quick
l 5
i a
r 2
p 3
l 4
d 2
p 4
```

Output:
```
ick
quic
thquick
```
