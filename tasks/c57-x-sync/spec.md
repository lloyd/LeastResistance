# liftlog + ledger: book training load exactly once

Your workspace holds two libraries: liftlog, the client library of a
workout-logging site, with its reference in `liftlog.md`, and ledger, a
double-entry bookkeeping library, with its reference in `ledger.md`. Write a
program that books the training load of athletes' workouts from the site
into the books, so that every workout is booked exactly once however often
the program runs. Connect to each library once and go through the clients
for everything: the tests check both libraries' final state, and a run may
make at most twice the calls a careful solution makes on each library.

The site starts from `liftlog_fixture.txt` and the books from
`ledger_fixture.txt` in the workspace. Hidden tests use other stores, so do
not assume their contents.

## Input

The first line is `date DATE`, with DATE an integer `YYYYMMDD`. Each later
line is `athlete HANDLE PASSWORD FIRST LAST`, with FIRST and LAST integer
days. Handles and passwords are single words, not necessarily valid ones.

## What a workout books

Only workouts with a key take part; the others are ignored. A workout's
load is the sum of grams times reps over its sets, divided by 1000 and
rounded down. Its entry has the idempotency key `lift:HANDLE:KEY` (the
athlete's handle and the workout's key), the memo `wID` with the workout's
id, the date DATE, and two lines in this order: `load:HANDLE` the load,
then `pool` minus the load. A booked workout carries the tag `booked` on
the site.

## Output

Handle the athlete lines in order:

1. Log in as the athlete with @@ll_login. If the site refuses, print
   `HANDLE: login denied` and go on to the next line.
2. If the books have no account `load:HANDLE` (@@lg_account_exists), open
   it as an `expense` account in currency `KGR` and print
   `HANDLE: opened load:HANDLE`. If either call fails, print `HANDLE: KIND`
   with the failure's kind and go on to the next line.
3. List your workouts on days FIRST to LAST with @@ll_workouts_list, in
   pages of 50. If the site rejects the days, print `HANDLE: invalid` and go
   on to the next line.
4. For each of those workouts with a key, in the order listed, print
   `HANDLE KEY: RESULT`, deciding in this order:
   - It is tagged `booked`: RESULT is `booked`. Find these with
     @@ll_workouts_tagged (pages of 50), not workout by workout.
   - Look the entry key up with @@lg_entry_by_key. If the books reject it,
     RESULT is `invalid`. If an entry has it, an earlier run booked the
     workout but did not tag it: tag it and RESULT is `found SEQ` with the
     entry's sequence number.
   - Its load is 0 (or it has no sets): RESULT is `no load`. Read sets with
     @@ll_sets_for_workouts, up to 20 workouts per call, and only for
     workouts that need their load.
   - Otherwise open a draft, add the two lines, and post it with the key and
     DATE. If the post fails with `retryable`, post the same draft with the
     same key again, up to 3 posts in all. When a post returns, tag the
     workout and RESULT is `posted SEQ tries N`, with N the number of posts
     made. If all 3 fail with `retryable`, look the key up once more: if an
     entry has it, the last post committed after all; tag the workout and
     RESULT is `posted SEQ tries 3`. If not, discard the draft and RESULT is
     `gave up`.
   - If any other ledger call fails for the workout, discard its draft and
     RESULT is the failure's kind as the reference names it (`invalid`,
     `not_found`, `conflict`, `unbalanced` or `closed`).

   Post workouts in the order listed. A workout's draft must never be left
   open, and drafts you did not open must be left alone.

After the last line print `posted P found F load L`: how many workouts were
posted and found, and the sum of the loads posted.

Any liftlog call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them. Use the libraries
for every check: do not validate handles, keys, days or amounts yourself.

## Examples

These use the stores in `liftlog_fixture.txt` and `ledger_fixture.txt`.

Input:
```
date 20260315
athlete ann ann-pw99 0 60
```

Output:
```
ann garmin-01: booked
ann garmin-02: booked
ann garmin-03: found 6
ann Strava-9: invalid
ann garmin-04: no load
ann garmin-05: posted 7 tries 1
ann garmin-06: posted 8 tries 3
ann garmin-07: posted 9 tries 1
ann garmin-08: gave up
posted 3 found 1 load 1332
```

Input:
```
date 20260316
athlete bo bo-pw21 0 60
athlete cy cy-pw72 0 60
athlete dee ann-pw99 0 60
athlete ann ann-pw99 10 20
```

Output:
```
bo: opened load:bo
bo polar-1: posted 7 tries 1
bo polar-2: posted 8 tries 3
bo polar-3: posted 9 tries 1
cy watch-1: no load
cy watch-2: closed
dee: login denied
ann Strava-9: invalid
ann garmin-04: no load
ann garmin-05: gave up
ann garmin-06: posted 10 tries 1
posted 4 found 0 load 2639
```

Input:
```
date 20260317
athlete ann ann-pw99 20 10
athlete dee dee-pw8 0 60
athlete ann ann-pw99 0 15
athlete ann ann-pw99 0 60
```

Output:
```
ann: invalid
dee dee-1: posted 7 tries 1
ann garmin-01: booked
ann garmin-02: booked
ann garmin-03: found 6
ann Strava-9: invalid
ann garmin-04: no load
ann garmin-05: posted 8 tries 3
ann garmin-01: booked
ann garmin-02: booked
ann garmin-03: booked
ann Strava-9: invalid
ann garmin-04: no load
ann garmin-05: booked
ann garmin-06: posted 9 tries 1
ann garmin-07: gave up
ann garmin-08: posted 10 tries 1
posted 4 found 1 load 1480
```
