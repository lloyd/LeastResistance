# liftlog: digest the feed since a day

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and sums up
the recent training of the athletes you follow, as your feed shows it.
Connect once and go through the client for everything: the tests check the
site's final state, and a run may make at most twice the calls a careful
solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is `digest DAY`,
with DAY a day number from 0 to 100000.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise answer each `digest` line in order. Take the workouts in your feed
(@@ll_feed) whose day is DAY or later, and print

```
digest DAY: W workouts from A athletes
```

where W counts those workouts and A the athletes they belong to. Then print
one line per such athlete:

```
HANDLE W workouts, S sets, KG kg, best EXERCISE KG x REPS
```

W counts the athlete's workouts among them, S the sets of those workouts and
the first KG their volume: the sum of grams times reps over the sets. The
best set is the one with the most grams, then the most reps, then the lowest
set id; EXERCISE is its exercise's name. Leave out `, best ...` for an
athlete whose workouts have no sets. Print every weight in kilograms with
exactly three decimals (`102.500`, `0.000`); weights are whole grams. Order
the athletes by volume, largest first, then by handle in byte order.

The feed lists the latest workouts first and may be long. Read it in pages
of 50 and stop after the first page that reaches a workout before DAY. Fetch
sets for up to 20 workouts at a time with @@ll_sets_for_workouts (a workout
without sets needs no fetching), and look athletes and exercises up in
batches (@@ll_athletes_get_many, @@ll_exercises_get_many).

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw12
digest 30
digest 100000
```

Output:
```
digest 30: 71 workouts from 2 athletes
eve 70 workouts, 142 sets, 59984.000 kg, best carry 184.000 x 5
bo 1 workouts, 5 sets, 1822.000 kg, best curl 72.500 x 15
digest 100000: 0 workouts from 0 athletes
```

Input:
```
login fay fay-pw77
digest 0
digest 30
```

Output:
```
digest 0: 14 workouts from 3 athletes
ann 4 workouts, 17 sets, 8459.500 kg, best snatch 154.500 x 11
dee 5 workouts, 19 sets, 7854.000 kg, best squat 186.500 x 4
gus 5 workouts, 9 sets, 4512.000 kg, best lunge 172.500 x 7
digest 30: 2 workouts from 2 athletes
dee 1 workouts, 3 sets, 1570.000 kg, best squat 167.500 x 4
gus 1 workouts, 2 sets, 1407.500 kg, best lunge 172.500 x 7
```

Input:
```
login cy ann-pw12
digest 0
```

Output:
```
login denied
```
