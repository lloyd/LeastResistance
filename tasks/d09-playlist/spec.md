# Playlist editor

Replay a script of edits to a playlist of named tracks, printing the parts the script asks to see and then the whole playlist. Hidden tests run 250000 commands on playlists of about 100000 tracks, and each must finish within 10 seconds.

## The playlist

The playlist is a sequence of distinct track names, initially empty. A name is 1 to 6 characters from `a` to `z` and `0` to `9`. Commands:

- **`add x`:** append `x` at the end. `x` is not in the playlist.
- **`ins x y`:** insert `x` right after `y`. `x` is not in the playlist; `y` is.
- **`del x`:** remove `x`, which is in the playlist. It may be added again later.
- **`mv x y`:** move `x` to right after `y`. Both are in the playlist and `x` is not `y`. If `x` is already right after `y`, nothing changes.
- **`top x`:** move `x`, which is in the playlist, to the front.
- **`show x k`:** print `x` and the tracks after it, at most `k` names in all (fewer at the end of the playlist), separated by single spaces, on one line; 1 ≤ k ≤ 20. `x` is in the playlist.

Every command is valid as described.

## Input

- Line 1: `q`, the number of commands; 1 ≤ q ≤ 300000.
- Then `q` lines, one command each, its words separated by single spaces.

## Output

One line for each `show` command, in order. Then a line with the number of tracks in the final playlist, followed by its tracks, one per line, from first to last.

## Examples

### Example 1

Input:
```
8
add a
add b
add c
ins x a
show a 3
mv a c
show b 9
del x
```

Output:
```
a x b
b c a
3
b
c
a
```

### Example 2

Input:
```
8
add song1
add song2
top song2
ins song3 song2
mv song1 song2
show song2 2
del song2
add song2
```

Output:
```
song2 song1
3
song1
song3
song2
```

### Example 3

Input:
```
8
add a1
ins b2 a1
ins c3 a1
show a1 20
top c3
show a1 20
mv a1 b2
show c3 4
```

Output:
```
a1 c3 b2
a1 b2
c3 b2 a1
3
c3
b2
a1
```
