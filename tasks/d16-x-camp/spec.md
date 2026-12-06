# liftlog + cronicle + ledger: plan a training camp

Your workspace holds three libraries: liftlog, the client library of a
workout-logging site (`liftlog.md`), cronicle, a resource booking calendar
(`cronicle.md`), and ledger, a double-entry bookkeeping library
(`ledger.md`). Write a program that plans a club's training camp: it sorts
the club's athletes into a heavy and a light track by their personal record
on one lift, books each athlete's sessions on the track's resource, and
bills each athlete for the camp. An earlier run of the program may have
stopped part way, so the program must pick up where it left off: every
athlete is billed at most once however often it runs, and an athlete keeps
camp sessions only when billed.

Connect to each library once and go through the clients for everything: the
tests check all three libraries' final state, and a run may make at most
twice the calls a careful solution makes on each library. The stores start
from `liftlog_fixture.txt`, `cronicle_fixture.txt` and `ledger_fixture.txt`
in the workspace. Hidden tests use other stores, so do not assume their
contents.

## Input

Nine lines, in this order:

```
coach HANDLE PASSWORD
club CLUB
camp CAMP DATE CURRENCY
start FIRST
days DAYS
length MINUTES
cutoff EXERCISE GRAMS
heavy RESOURCE SESSIONS FEE
light RESOURCE SESSIONS FEE
```

DATE is an integer `YYYYMMDD` for the books; FIRST is the camp's first day
as cronicle date text `Y.MM.DD`. The camp lasts DAYS days (1 or more), from
FIRST on. A session is MINUTES minutes long (1 to 1000). GRAMS, SESSIONS
(1 or more) and FEE (1 or more) are integers. Every value is a single word,
not necessarily a valid one.

## Setup

1. Log in as the coach with @@ll_login. If that fails, print `coach: KIND`
   and stop.
2. Find the club by name with @@ll_club_find; if that fails, print
   `club: KIND` and stop. Find the lift with @@ll_exercise_find; if that
   fails, print `lift: KIND` and stop. Read FIRST with @@cr_parse_date and
   get its day number with @@cr_day_number; if either fails, print
   `start: KIND` and stop.
3. The attendees are the club's members (@@ll_club_members, in pages of 50)
   other than you, in the order listed. Get their handles with
   @@ll_athletes_get_many, at most 50 athletes per call.

The camp's span runs from the start of FIRST (its day number times 1000) up
to the start of the day DAYS days later; the camp's bookings on a resource
are its bookings that start within the span.

## Each attendee

Handle the attendees in order. Print one line for each, `HANDLE: RESULT`:

1. The athlete's entry in the books has the idempotency key
   `camp:CAMP:HANDLE`. Look it up with @@lg_entry_by_key: if an entry has
   it, the athlete was billed before; RESULT is `billed SEQ` with its
   sequence number. If the books reject the key, RESULT is `invalid`.
2. Find the athlete's record for the lift with @@ll_record_find. If you may
   not see it (`denied`), RESULT is `hidden`. The athlete's track is
   `heavy` when the record has GRAMS grams or more, else `light` (also when
   there is no record).
3. If the books have no account `receivable:HANDLE`
   (@@lg_account_exists), open it as an `asset` account in CURRENCY. If
   either call fails, RESULT is the failure's kind.
4. The athlete's sessions are the camp's bookings on the track's resource
   whose `who` is HANDLE, in order of start; an earlier run may have made
   some. Read each resource's camp bookings once per run, the first time an
   attendee needs them, with @@cr_bookings in pages of 20 (each page
   starting just after the start of the last booking read). If that fails,
   RESULT is `unbooked KIND` for every attendee on that track.
5. Book sessions until the athlete holds SESSIONS of them. Each new session
   is searched for with @@cr_first_fit from the start of the day after the
   athlete's last session (from the start of FIRST when they have none), so
   an athlete has at most one session a day. If no slot is found, or the
   slot found starts after the camp's last day, booking fails with `full`.
   Book the slot with @@cr_book for HANDLE; if the calendar refuses the
   write (`refused`), book it again, up to 3 tries in all; the third
   refusal fails booking with `refused`. Any other failure fails booking
   with its kind.
6. Bill the athlete SESSIONS times FEE: open a draft with the memo `camp`,
   add the lines `receivable:HANDLE` the amount, then `income:camp` minus
   the amount, and post it with the key and DATE. If the post fails with
   `retryable`, post the same draft with the same key again, up to 3 posts
   in all; if all 3 fail, look the key up once more, and if an entry has it
   the last post committed after all. RESULT is
   `TRACK billed SEQ sessions ID ID ...` with the entry's sequence number
   and the ids of all the athlete's sessions, in the order of step 4 and
   then in the order booked.
7. If booking fails, or billing fails for good (any ledger failure, or 3
   retryable posts that did not commit), cancel every session of the
   athlete from step 4 and 5 with @@cr_cancel, discard the draft if there
   is one, and RESULT is `unbooked KIND` or `unbilled KIND` (`retryable`
   when the posts did not commit).

Never leave a draft open, and leave drafts you did not open alone.

After the last attendee print `camp CAMP billed B sessions S total T`: how
many athletes were billed in this run, how many sessions this run booked
for them, and the sum of their bills.

Any liftlog call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them. KIND is always the
failure's kind as the library's reference names it. Use the libraries for
every check: do not validate names, handles, dates, keys or amounts
yourself.

## Examples

These use the stores in `liftlog_fixture.txt`, `cronicle_fixture.txt` and
`ledger_fixture.txt`.

Input:
```
coach coach coach-pw96
club camp_club
camp spring 20260315 USD
start 414.13.20
days 8
length 200
cutoff squat 100000
heavy platform 3 4000
light rack_a 2 2500
```

Output:
```
ann: billed 2
bo: heavy billed 3 sessions 10 11 12
cy: heavy billed 4 sessions 13 14 15
dee: light billed 5 sessions 16 17
eve: hidden
fay: light billed 6 sessions 18 19
gus: unbooked refused
hal: unbilled retryable
ivy: heavy billed 7 sessions 24 25 26
camp spring billed 5 sessions 11 total 46000
```

Input:
```
coach coach coach-pw96
club camp_club
camp fold_camp 20260316 USD
start 414.13.24
days 4
length 300
cutoff deadlift 150000
heavy platform 2 5000
light rack_a 3 3000
```

Output:
```
ann: light billed 3 sessions 12 13 14
bo: unbooked refused
cy: light billed 4 sessions 17 18 19
dee: unbooked full
eve: hidden
fay: unbooked full
gus: unbooked full
hal: unbooked full
ivy: unbooked full
camp fold_camp billed 2 sessions 6 total 18000
```

Input:
```
coach coach coach-pw96
club camp_club
camp winter_camp_2026 20260317 USD
start 414.13.20
days 8
length 100
cutoff squat 100000
heavy platform 1 4000
light rack_a 1 2500
```

Output:
```
ann: heavy billed 3 sessions 7 8 9
bo: heavy billed 4 sessions 10 11
cy: heavy billed 5 sessions 12
dee: light billed 6 sessions 13
eve: hidden
fay: unbilled retryable
gus: light billed 7 sessions 15
hal: heavy billed 8 sessions 16
ivy: heavy billed 9 sessions 17
camp winter_camp_2026 billed 7 sessions 5 total 25000
```
