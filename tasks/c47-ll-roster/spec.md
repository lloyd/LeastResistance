# liftlog: print club rosters

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and prints
the roster of each club it is asked about. Connect once and go through the
client for everything: the tests check the site's final state, and a run may
make at most twice the calls a careful solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is `club NAME`.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise, for each `club NAME` line in order, find the club by its name.
If there is no club of that name, or the name is malformed, print
`NAME: no such club`. Else print `NAME: N`, where N is how many members the
club has, then one line per member:

```
ROLE HANDLE SINCE
```

ROLE is `owner`, `admin` or `member`, HANDLE the member's handle and SINCE
the day they joined. The owner comes first, then the admins, then the plain
members; within a role, by handle in byte order.

A club may have many members. Read the members in pages of 50, and look up
the athletes of each page with one batch read (@@ll_athletes_get_many), not
one by one. The same club may be asked about more than once; print it each
time.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw82
club chalk
club grip
club racks
```

Output:
```
chalk: 5
owner eve 27
admin bo 29
member ann3 36
member dee 78
member ivy2 41
grip: 1
owner zoe 63
racks: no such club
```

Input:
```
login zoe zoe-pw44
club Chalk
club grip
club grip
club ccccccccccccccccccccccccc
club chalk
```

Output:
```
Chalk: no such club
grip: 1
owner zoe 63
grip: 1
owner zoe 63
ccccccccccccccccccccccccc: no such club
chalk: 5
owner eve 27
admin bo 29
member ann3 36
member dee 78
member ivy2 41
```

Input:
```
login cy cy-pw72x
club chalk
```

Output:
```
login denied
```
