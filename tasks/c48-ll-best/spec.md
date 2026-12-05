# liftlog: best sets over a span of days

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and, for
each request, summarises one athlete's training over a span of days. Connect
once and go through the client for everything: the tests check the site's
final state, and a run may make at most twice the calls a careful solution
makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is
`best HANDLE FIRST LAST`: the athlete's handle and two day numbers.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise answer each `best` line in order. Every answer starts with
`HANDLE FIRST-LAST:` (the three values as given), followed by:

- ` unknown` if no athlete has the handle, or the handle is malformed;
- else ` bad range` if the site rejects the span of days;
- else ` private` if you may not see the athlete's training;
- else ` W workouts, S sets, V kg`, where W counts the athlete's workouts on
  days FIRST to LAST inclusive, S counts their sets and V is the volume: the
  sum of grams times reps over those sets, in kilograms.

After a summary, print one line per exercise that the sets use, by exercise
name in byte order:

```
- NAME KG x REPS, N sets
```

KG and REPS are the exercise's best set in the span: the most grams, and
among sets with those grams the most reps. N counts the exercise's sets in
the span. Print every weight in kilograms with exactly three decimals
(`102.500`, `0.000`); weights are whole grams.

A span may hold many workouts. Read workouts in pages of 50, fetch sets for
up to 20 workouts at a time with @@ll_sets_for_workouts (a workout without
sets needs no fetching), and look exercises up in batches with
@@ll_exercises_get_many.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw40
best ann 0 30
best fay 0 60
best gus 0 60
```

Output:
```
ann 0-30: 5 workouts, 12 sets, 3856.000 kg
- bench 0.000 x 8, 1 sets
- carry 81.500 x 14, 5 sets
- clean 195.500 x 10, 4 sets
- shrug 107.500 x 1, 2 sets
fay 0-60: private
gus 0-60: unknown
```

Input:
```
login ann ann-pw40
best bo 20 34
best bo 34 20
best cy 0 100000
```

Output:
```
bo 20-34: 60 workouts, 132 sets, 50562.500 kg
- bench 147.500 x 1, 24 sets
- carry 135.000 x 11, 9 sets
- clean 196.000 x 14, 16 sets
- press 181.000 x 5, 20 sets
- pullup 192.500 x 4, 17 sets
- row 179.500 x 1, 17 sets
- shrug 178.000 x 7, 8 sets
- squat 187.500 x 2, 21 sets
bo 34-20: bad range
cy 0-100000: 4 workouts, 5 sets, 3744.000 kg
- clean 199.500 x 10, 5 sets
```

Input:
```
login fay fay-pw32
best fay 0 60
best cy 0 60
best bo 0 19
```

Output:
```
fay 0-60: 4 workouts, 17 sets, 6488.500 kg
- carry 0.000 x 5, 1 sets
- press 56.000 x 15, 2 sets
- pullup 0.000 x 13, 2 sets
- row 115.000 x 7, 4 sets
- shrug 113.000 x 6, 5 sets
- squat 40.000 x 1, 3 sets
cy 0-60: private
bo 0-19: 3 workouts, 12 sets, 3829.000 kg
- bench 40.000 x 2, 1 sets
- carry 140.000 x 3, 4 sets
- press 89.500 x 12, 7 sets
```
