# liftlog: reschedule and retag your workouts

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and edits
your own workouts: it moves runs of them to other days without letting two
workouts with the same title land on one day, and it sets and renames their
tags. Connect once and go through the client for everything: the tests check
the site's final state, and a run may make at most twice the calls a careful
solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is one of

```
shift FIRST LAST N
tags KEY TAG...
retag OLD NEW
```

FIRST, LAST and N are integers, N not zero. KEY is a single word, not
necessarily a valid key. Every TAG, OLD and NEW is a valid tag, and OLD and
NEW differ.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else. Otherwise handle each line in order.

`shift FIRST LAST N` moves each of your workouts on days FIRST to LAST
inclusive by N days. If the site rejects the span of days, print
`shift FIRST LAST N: bad range`. Otherwise go through those workouts in the
direction of the shift: when N is positive, latest day first and, within a
day, highest id first; when N is negative, earliest day first and lowest id
first. For each, with ID its id, DAY its day and NEW = DAY + N:

- if NEW is not a valid day (0 to 100000), print `kept ID: bad day`;
- else if another of your workouts with the same title is on day NEW at that
  moment, print `kept ID: clash with OTHER`, with OTHER the lowest id of
  such a workout;
- else move it and print `moved ID DAY to NEW`.

Then print `shift FIRST LAST N: M moved, K kept`.

`tags KEY TAG...` makes the tags of your workout with key KEY exactly the
listed ones (a tag may be listed more than once; there may be none). If you
have no workout with the key, or the key is malformed, print
`KEY: no such workout`. Else, if more than 8 different tags are listed,
print `KEY: too many tags` and change nothing. Else remove and add tags so
that the workout has exactly the listed ones, and print `KEY:` followed by
` -TAG` for each removed tag and then ` +TAG` for each added tag, each group
in byte order, or `KEY: unchanged` if nothing changed.

`retag OLD NEW` replaces tag OLD by NEW on every workout of yours tagged
OLD; a workout that already has NEW just loses OLD. Print
`retag OLD NEW: N workouts`, where N counts the workouts that had OLD.

Read every list in pages of 50. A careful solution reads the workouts it
needs for a `shift` with at most two @@ll_workouts_list ranges, not one read
per day, and makes no call for a tag that stays.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw39
shift 10 14 3
tags w-3 pr legs
tags w-9 am
retag legs leg
```

Output:
```
moved 64 13 to 16
moved 34 13 to 16
moved 38 11 to 14
moved 51 10 to 13
kept 41: clash with 51
moved 33 10 to 13
kept 9: clash with 33
shift 10 14 3: 5 moved, 2 kept
w-3: -home +legs +pr
w-9: +am
retag legs leg: 3 workouts
```

Input:
```
login ann ann-pw39
shift 18 24 -4
tags w-15 pr
shift 5 4 1
tags w-2 a b c d e f g h i
retag heavy pr
```

Output:
```
kept 55: clash with 35
kept 58: clash with 61
moved 14 22 to 18
moved 56 23 to 19
shift 18 24 -4: 2 moved, 2 kept
w-15: no such workout
shift 5 4 1: bad range
w-2: too many tags
retag heavy pr: 1 workouts
```

Input:
```
login bo bo-pw8
retag legs pull
shift 0 30 99990
tags w-1 legs
shift 0 100001 1
```

Output:
```
retag legs pull: 2 workouts
kept 24: bad day
kept 19: bad day
shift 0 30 99990: 0 moved, 2 kept
w-1: no such workout
shift 0 100001 1: bad range
```
