# liftlog: import workouts and recover from lost and failed calls

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in, clears away
the uploads an earlier run left behind, and imports a list of workouts as
your own through uploads, on a site that drops answers and breaks uploads.
Connect once and go through the client for everything: the tests check the
site's final state, and a run may make at most twice the calls a careful
solution makes.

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

Otherwise first list all your uploads and abort each one that is not
committed, in id order, printing `aborted ID` for each.

Then import each workout in order and print one line for it, checking in
this order:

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

If a line or the commit fails as `failed`, the upload is broken: abort it
and start the workout's upload over from the beginning. After three broken
uploads for one workout, print `KEY: failed` and go on.

After the last workout print `imported N`, where N counts the imported
workouts.

Any call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them.

Beginning an upload, adding a line or committing may also fail as
`retryable`, and here such a failure may have taken effect: only its answer
was lost. Never create a second upload for the same attempt or add a line
twice. Find out what happened before repeating a begin or an add, and use
the upload that a lost begin created; a commit can be repeated, but its
upload is no longer open if the lost one went through.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw19
workout garmin-17 20 Legs
set carry 100000 5
workout garmin-20 30 Legs
set carry 100000 5
set pullup 40000 10
workout garmin-21 31 Push
set lunge 60000 8
set lunge 62500 6
workout garmin-22 33 Pull
set press 80000 6
```

Output:
```
aborted 59
aborted 60
garmin-17: exists as 53
garmin-20: imported as 66
garmin-21: failed
garmin-22: imported as 75
imported 2
```

Input:
```
login bo bo-pw92
workout w1 30 Heavy
set pullup 140000 3
set pullup 140000 2
set pullup 140000 1
workout w2 31 Heavy
set row 90000 3
workout w3 32 Easy
set shrug 40000 10
workout w4 33 Easy
set shrug 40000 10
workout w5 34 Easy
set lunge 1000001 1
```

Output:
```
aborted 64
w1: imported as 66
w2: failed
w3: imported as 76
w4: imported as 79
w5: invalid
imported 3
```

Input:
```
login ann ann-pw19
workout garmin-16 19 Pull
set press 80000 6
workout garmin-20 30 Legs
workout garmin-21 31 Push
set zercher 1 1
workout garmin-23 34 Test
set carry 1 1
```

Output:
```
aborted 59
aborted 60
garmin-16: exists as 62
garmin-20: empty
garmin-21: unknown exercise zercher
garmin-23: imported as 66
imported 1
```
