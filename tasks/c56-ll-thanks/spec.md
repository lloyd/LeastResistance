# liftlog: thank commenters once, cleaning up after earlier runs

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and answers
every comment other athletes left on your workouts with one thank-you reply,
removing the duplicate and stale replies that earlier, less careful runs
left behind, on a site that limits and drops calls. Connect once and go
through the client for everything: the tests check the site's final state,
and a run may make at most twice the calls a careful solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is
`thank FIRST LAST`, two day numbers.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise handle each `thank` line in order. If the site rejects the span of
days, print `thank FIRST LAST: bad range`. Otherwise go through your
workouts on days FIRST to LAST inclusive, by day and then id, and for each
look at the comments on it:

- The reply to a comment with id ID by another athlete with handle HANDLE is
  a comment of yours on the same workout with exactly the text
  `thanks @HANDLE re #ID`.
- A comment of yours whose text starts with `thanks @` is a reply. If it is
  the reply to some comment on the workout and no comment of yours with a
  lower id has the same text, keep it. Otherwise it is a duplicate or stale:
  delete it and print `removed ID` with its id. Go through these in id
  order, and delete before you reply.
- Then, in id order, reply to each comment by another athlete that has no
  reply, and print `reply NEW to ID` with NEW the reply's id and ID the
  comment's.

Your other comments are left alone. Last print
`thank FIRST LAST: R replied, D removed`, counting this line's replies and
deletions.

Read every list in pages of 50, read each workout's comments once per line
(and again only to check on a lost reply), and look the commenters' handles
up in batches (@@ll_athletes_get_many).

The site is busy, and any call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them.

Posting a comment may also fail as `retryable`, and such a failure may have
taken effect: only its answer was lost. Never post the same reply twice:
find out whether it went through, and what its id is, before posting it
again. Nobody else posts or deletes comments while your program runs.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw95
thank 0 30
thank 0 30
```

Output:
```
removed 65
reply 83 to 72
removed 69
reply 84 to 60
reply 85 to 66
removed 76
reply 86 to 59
thank 0 30: 4 replied, 3 removed
thank 0 30: 0 replied, 0 removed
```

Input:
```
login ann ann-pw95
thank 0 12
thank 13 100000
thank 20 10
```

Output:
```
thank 0 12: 0 replied, 0 removed
removed 65
reply 83 to 72
removed 69
reply 84 to 60
reply 85 to 66
removed 76
reply 86 to 59
thank 13 100000: 4 replied, 3 removed
thank 20 10: bad range
```

Input:
```
login bo bo-pw20
thank 0 100001
thank 0 30
```

Output:
```
thank 0 100001: bad range
reply 83 to 82
reply 84 to 77
thank 0 30: 2 replied, 0 removed
```
