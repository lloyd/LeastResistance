# liftlog: cheer a club's new records

Your workspace holds liftlog, the client library of a workout-logging site,
with its reference in `liftlog.md`. Write a program that logs in and leaves
a comment on the recent personal records of the other members of clubs.
Connect once and go through the client for everything: the tests check the
site's final state, and a run may make at most twice the calls a careful
solution makes.

The site starts from `liftlog_fixture.txt` in the workspace. Hidden tests use
other sites, so do not assume its contents.

## Input

The first line is `login HANDLE PASSWORD`. Each later line is
`cheer CLUB DAY`: a club name and a day number from 0 to 100000.

## Output

Log in with @@ll_login. If the site refuses the handle and password, print
`login denied` and nothing else.

Otherwise handle each `cheer` line in order:

- If there is no club of that name, or the name is malformed, print
  `CLUB: no such club`.
- Else, if you are not a member of the club, print `CLUB: not a member`.
- Else go through the club's other members by athlete id, ascending. If you
  may not see a member's training, print `HANDLE private`. Otherwise take
  their records whose day is DAY or later, in the order @@ll_records_since
  gives them, and skip every record you have already commented on, whether
  in an earlier run or earlier in this one. Post one comment on each
  remaining record, with exactly this text:

  ```
  Nice EXERCISE: KG kg x REPS
  ```

  and print `HANDLE EXERCISE KG x REPS`. EXERCISE is the exercise's name,
  KG the record's weight in kilograms with exactly three decimals (`102.500`)
  and REPS its reps.
- Finally print `CLUB: N new`, where N counts the comments this line posted.

Your own records are never cheered, and only your own comments count as
already cheered. Read every list in pages of 50, and look athletes and
exercises up in batches (@@ll_athletes_get_many, @@ll_exercises_get_many)
rather than one at a time. Checking each record for comments one by one
costs too many calls: @@ll_comments_by lists the comments you have made.

## Examples

These use the site in `liftlog_fixture.txt`.

Input:
```
login ann ann-pw7
cheer iron 30
cheer grip 0
cheer racks 0
```

Output:
```
cy private
dee dip 20.000 x 10
eve bench 199.500 x 14
eve shrug 108.500 x 7
iron: 3 new
grip: not a member
racks: no such club
```

Input:
```
login ann ann-pw7
cheer chalk 35
cheer chalk 0
cheer iron 0
```

Output:
```
fay shrug 20.000 x 5
chalk: 1 new
fay press 52.500 x 1
fay snatch 27.000 x 7
hal bench 20.000 x 12
chalk: 3 new
cy private
dee dip 20.000 x 10
eve bench 199.500 x 14
eve shrug 108.500 x 7
iron: 3 new
```

Input:
```
login bo bo-pw67
cheer iron 100000
cheer Iron 0
cheer iron 20
```

Output:
```
iron: 0 new
Iron: no such club
ann shrug 150.000 x 14
cy press 20.000 x 4
cy bench 150.000 x 1
cy dip 56.000 x 10
cy shrug 20.000 x 6
dee dip 20.000 x 10
eve bench 199.500 x 14
eve shrug 108.500 x 7
iron: 8 new
```
