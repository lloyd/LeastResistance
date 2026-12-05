# liftlog: run a script of club admin commands

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that runs a script of
club commands, each as the athlete who logged in last, and reports what each
did. Connect once and go through the client for everything: the tests check
the site's final state, and a run may make at most twice the calls a careful
solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

One command per line; the first is always a `login`. CLUB is a club name and
HANDLE an athlete's handle, single words but not necessarily valid ones.

```
login HANDLE PASSWORD
join CLUB
leave CLUB
invite CLUB HANDLE...      one or more handles
staff CLUB HANDLE...       zero or more handles
kick CLUB HANDLE
give CLUB HANDLE
```

## Output

`login` logs in with @@ll_login and prints nothing, or `HANDLE: login
denied` if the site refuses the handle and password. Every later command
acts as the athlete of the last login; while that login was refused, each
prints `CLUB: no session` and does nothing.

Every other command first finds the club by its name: if there is no club of
that name, or the name is malformed, it prints `CLUB: no such club`. Below,
"you" are the logged-in athlete, a handle is *unknown* if no athlete has it
or it is malformed, and each output line starts with `CLUB: `.

- `join`: join the club. Prints `joined`, or `not invited` if the club is
  closed to you, or `already a member`.
- `leave`: leave the club. Prints `left`, or `not a member`, or `owner cannot
  leave`.
- `invite`: unless you are the club's owner or an admin, print `not an
  admin` and nothing else. Otherwise invite each athlete in order, printing
  `invited HANDLE`, or `HANDLE unknown`, or `HANDLE already in` if they are
  a member or already invited.
- `staff`: unless you own the club, print `not the owner` and nothing else.
  Otherwise make the club's admins exactly the listed athletes. Go through
  the handles in order: print `HANDLE unknown`, `HANDLE is the owner` for
  yourself, `HANDLE not a member`, or, for a plain member, make them an
  admin and print `promoted HANDLE` (an admin already stays as is). Then
  make each admin who was not listed a plain member, in handle byte order,
  printing `demoted HANDLE`. Last print `N admins`, the number of admins the
  club has now.
- `kick`: remove the athlete from the club. Prints `HANDLE unknown`,
  `removed HANDLE`, or as the site refuses: `HANDLE not a member`, `may not
  remove HANDLE` or `HANDLE is the owner`.
- `give`: make the athlete the club's owner. Prints `HANDLE unknown`,
  `handed to HANDLE`, or as the site refuses: `HANDLE not a member`, `not the
  owner` or `already yours`.

When the site could refuse a command for more than one reason, it reports
the first in its own check order, and so do you. Read the members of a club
in pages of 50, look athletes up by handle at most once per handle per run,
and look up the handles of the admins you demote in batches
(@@ll_athletes_get_many).

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw36
staff iron cy dee gus
invite iron gus hal zed
kick iron eve
staff iron
login gus gus-pw37
join iron
join iron
leave chalk
give iron ann
```

Output:
```
iron: promoted cy
iron: promoted dee
iron: gus not a member
iron: demoted bo
iron: 2 admins
iron: gus already in
iron: invited hal
iron: zed unknown
iron: removed eve
iron: demoted cy
iron: demoted dee
iron: 0 admins
iron: joined
iron: already a member
chalk: left
iron: not the owner
```

Input:
```
login bo bo-pw26
invite iron fay
kick iron cy
kick iron ann
staff iron bo
login cy bo-pw26
join chalk
login hal hal-pw90
invite chalk eve eve
kick chalk ann
kick chalk fay
join racks
```

Output:
```
iron: invited fay
iron: removed cy
iron: may not remove ann
iron: not the owner
cy: login denied
chalk: no session
chalk: invited eve
chalk: eve already in
chalk: removed ann
chalk: may not remove fay
racks: no such club
```

Input:
```
login fay fay-pw30
give chalk gus
staff chalk hal
give chalk fay
login gus gus-pw37
staff chalk ann fay Hal
leave chalk
give chalk fay
leave chalk
```

Output:
```
chalk: handed to gus
chalk: not the owner
chalk: not the owner
chalk: promoted ann
chalk: Hal unknown
chalk: demoted hal
chalk: 2 admins
chalk: owner cannot leave
chalk: handed to fay
chalk: left
```
