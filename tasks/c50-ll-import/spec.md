# liftlog: import workouts through a busy site

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and imports
a list of workouts as your own, through uploads. Connect once and go through
the client for everything: the tests check the site's final state, and a run
may make at most twice the calls a careful solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Then come workouts, each a line
`workout KEY DAY TITLE` followed by zero or more lines
`set EXERCISE GRAMS REPS`, where EXERCISE is an exercise's name. All numbers
are integers; KEY, TITLE and EXERCISE are single words, not necessarily
valid ones.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise import each workout in order and print one line for it, checking
in this order:

1. Look for a workout of yours with the key (@@ll_workout_find). If the key
   is malformed print `KEY: invalid`; if you have one print
   `KEY: exists as ID` with its id.
2. If the workout has no sets, print `KEY: empty`.
3. Look up the exercises by name, in the order of the sets. At the first
   name that no exercise has (or that is malformed), print
   `KEY: unknown exercise NAME`. Look each name up at most once per run.
4. Begin an upload with the day, title and key, add the sets as lines in
   order, then commit it, and print `KEY: imported as ID` with the new
   workout's id. If beginning fails as `invalid`, print `KEY: invalid`. If
   a line fails as `invalid`, abort the upload and print `KEY: invalid`.
   Check values only through the library, so that what is created matches.

After the last workout print `imported N`, where N counts the imported
workouts.

The site is busy, and any call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.
- `retryable`: repeat the call. On this site such a failure never takes
  effect, so repeating is safe.

These can also strike the calls that recover from them.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw84
workout garmin-17 20 Legs
set carry 100000 5
workout garmin-18 21 Push
set deadlift 60000 8
set deadlift 62500 6
set pullup 20000 12
workout garmin-19 22 Pull
```

Output:
```
garmin-17: exists as 54
garmin-18: imported as 64
garmin-19: empty
imported 1
```

Input:
```
login bo bo-pw25
workout w1 30 Heavy
set shrug 140000 3
set zercher 80000 5
workout w2 30 Heavy
set shrug 140000 3
set squat 1000001 1
workout w3 100001 Easy
set shrug 40000 10
workout w4 31 Easy
set shrug 40000 10
set step_up 0 30
```

Output:
```
w1: unknown exercise zercher
w2: invalid
w3: invalid
w4: imported as 65
imported 1
```

Input:
```
login dee dee-pw75
workout k/1 3 Test
set carry 1 1
workout a 3 Test
set carry 1 1
workout a 4 Test
set carry 1 1
workout b 5 x/y
set carry 1 1
```

Output:
```
k/1: invalid
a: imported as 64
a: exists as 64
b: invalid
imported 1
```
