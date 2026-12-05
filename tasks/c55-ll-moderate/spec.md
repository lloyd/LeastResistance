# liftlog: moderate club comments on a flaky site

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in as a club
moderator, removes the club comments that use banned words, warns or removes
the members who wrote them and posts a note about it, on a site that limits
and drops calls. Connect once and go through the client for everything: the
tests check the site's final state, and a run may make at most twice the
calls a careful solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is
`moderate CLUB WORD...`: a club name (a single word, not necessarily a valid
name) and one or more banned words, each of lowercase letters `a-z`.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise handle each `moderate` line in order:

1. If there is no club of that name, or the name is malformed, print
   `CLUB: no such club`. Else, unless you are the club's owner or one of its
   admins, print `CLUB: not a moderator`. Either way the line is done.
2. A comment is offensive if one of its words is banned. The words of a
   comment are its longest runs of ASCII letters (`A-Z`, `a-z`), compared
   without regard to case: `Spam!`, `cheap-SPAM` and `spam` all use `spam`,
   but `spammer` does not. Delete every offensive comment on the club, in id
   order, printing `removed ID by HANDLE` with the author's handle. Your own
   offensive comments go too.
3. Then go through the other authors of the comments this line removed, by
   handle in byte order. If this line removed one comment of theirs, post
   the club comment `@HANDLE please keep it civil` and print
   `warned HANDLE`. If it removed two or more, remove them from the club and
   print `kicked HANDLE`, or `HANDLE: may not kick` if the site does not let
   you, or `HANDLE: already gone` if they are no longer a member.
4. If the line removed any comments, post the club comment
   `Moderated: N removed` with N the number removed.
5. Print `CLUB: N removed, W warned, K kicked`.

Read every list in pages of 50 and look the authors' handles up in batches
(@@ll_athletes_get_many).

The site is busy, and any call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat the
  call with the new token.

These can also strike the calls that recover from them.

Posting a comment may also fail as `retryable`, and such a failure may have
taken effect: only its answer was lost. Never post the same comment twice:
find out whether the comment went through before posting it again. Nobody
else posts or deletes comments while your program runs.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw39
moderate iron lol spam scam darn heck
moderate chalk spam
moderate racks spam
```

Output:
```
removed 36 by cy
removed 38 by cy
removed 39 by eve
removed 40 by bo
removed 41 by ann
removed 42 by dee
removed 43 by cy
removed 45 by ann
warned bo
kicked cy
warned dee
warned eve
iron: 8 removed, 3 warned, 1 kicked
chalk: not a moderator
racks: no such club
```

Input:
```
login bo bo-pw28
moderate iron lol heck
moderate iron darn scam spam
moderate Iron lol
```

Output:
```
removed 36 by cy
removed 38 by cy
removed 40 by bo
removed 41 by ann
removed 45 by ann
ann: may not kick
kicked cy
iron: 5 removed, 0 warned, 1 kicked
removed 39 by eve
removed 42 by dee
removed 43 by cy
warned cy
warned dee
warned eve
iron: 3 removed, 3 warned, 0 kicked
Iron: no such club
```

Input:
```
login gus gus-pw16
moderate chalk pills darn noob lol
moderate chalk spam
```

Output:
```
removed 46 by gus
removed 48 by gus
removed 49 by ann
removed 52 by fay
warned ann
warned fay
chalk: 4 removed, 2 warned, 0 kicked
removed 47 by eve
warned eve
chalk: 1 removed, 1 warned, 0 kicked
```
