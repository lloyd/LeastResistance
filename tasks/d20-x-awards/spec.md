# liftlog + docweave + parcelpost: club awards that resume

Your workspace holds three libraries: liftlog, the client library of a
workout-logging site (`liftlog.md`), docweave, a store of structured
documents built with builders (`docweave.md`), and parcelpost, a shipping
service (`parcelpost.md`). Write a program that hands out a club's awards on
one lift: it ranks the club's athletes by their personal record on the lift,
and for each winner writes a certificate document, ships a medal and posts a
comment on the winning record. An earlier run of the program may have
stopped part way, so each certificate doubles as a journal: the program
records on it what it has done for the winner, carries on from there, and
never ships a winner two medals or posts the same comment twice.

Connect to each library once and go through the clients for everything: the
tests check all three libraries' final state, and a run may make at most
twice the calls a careful solution makes on each library. The stores start
from `liftlog_fixture.txt`, `docweave_fixture.txt` and
`parcelpost_fixture.txt` in the workspace. Hidden tests use other stores, so
do not assume their contents.

## Input

```
coach HANDLE PASSWORD
club CLUB
lift EXERCISE
since DAY
prefix PREFIX
post ACCOUNT ORIGIN CARRIER SERVICE
medal WEIGHT LENGTH WIDTH HEIGHT
budget CENTS
winners N
address HANDLE ADDRESS
address HANDLE ADDRESS
...
```

The first nine lines come in this order, then any number of `address`
lines. DAY, WEIGHT, LENGTH, WIDTH, HEIGHT, CENTS and N (1 or more) are
integers; every other value is a single word, not necessarily a valid one.
An `address` line names the parcelpost address a winner's medal goes to;
when a handle has several, the first one counts.

## Setup

1. Log in as the coach with @@ll_login. If that fails, print `coach: KIND`
   and stop. You are the coach: get your id with @@ll_whoami.
2. Find the club by name with @@ll_club_find; if that fails, print
   `club: KIND` and stop. Find the lift with @@ll_exercise_find; if that
   fails, print `lift: KIND` and stop.
3. The contenders are the club's members (@@ll_club_members, in pages of
   50) other than you. Get them with @@ll_athletes_get_many, at most 50
   athletes per call, in the order listed, and keep the order the calls
   return them in.
4. For each contender, read their records from DAY on with
   @@ll_records_since, in pages of 50. If you may not see them (`denied`),
   the contender is hidden. A contender whose records include one of the
   lift is ranked with that record.
5. Order the ranked contenders by the record's grams, most first, then by
   the record's day, earliest first, then by athlete id. The first N are the
   winners (all of them when fewer are ranked); a winner's place is their
   position from 1. Print `ranked R hidden H`.

## Each winner

Handle the winners in order of place. Print one line for each:

```
HANDLE: place P G g doc DOC STATE
```

where G is the record's grams and DOC is PREFIX followed by the athlete's
id in decimal. STATE is the failure's kind if step 1 fails, `taken` if
step 2 finds the certificate is someone else's, and otherwise
`MADE SHIP NOTE` from steps 1, 3 and 4.

### 1. The certificate

If @@dw_exists says DOC exists, MADE is `kept`. Otherwise build it with
@@dw_begin and MADE is `made`. The new document holds exactly:

- on the root, the attributes `who` HANDLE, `place` P and `grams` G;
- a section titled `Place P` holding one paragraph with the text
  `HANDLE lifted G g`.

Use @@dw_attr, @@dw_open_section, @@dw_para and @@dw_close_section, then
@@dw_commit. A build fails like this:

- a builder call that fails with `broken`: abandon the builder and build
  the certificate again from the start with a new builder, up to 3 builds
  in all; the third `broken` fails the build;
- a commit that fails with `busy`: commit the same builder again, up to 3
  commits in all; after the third `busy` abandon it and fail the build;
- any other failure: abandon the builder and fail the build.

If @@dw_exists or the build fails, STATE is the failure's kind.

### 2. The journal

Read the root of DOC with @@dw_root and its attributes with one
@@dw_attrs call. If it has no attribute `who`, or `who` is not HANDLE, the
certificate is someone else's: STATE is `taken`, and the winner gets
nothing more.

The journal is the root's attributes `parcel`, `label` and `comment`. A
parcelpost identifier is journaled as its number: parcel `P12` as `12`,
label `L14` as `14`. Write each with @@dw_set_attr on the root the moment
the step below says so, and remove `parcel` with @@dw_del_attr when a
parcel is given up.

### 3. The medal

SHIP is one of `sent TRACKING`, `shipped TRACKING`, `noaddress` or
`unshipped WHY`.

1. If the journal has a `label`, an earlier run shipped the medal: SHIP is
   `sent TRACKING` with the label's tracking number from
   @@pp_label_tracking.
2. If the input gives the winner no address, SHIP is `noaddress`.
3. If the journal has a `parcel`, get its status with @@pp_parcel_status
   (`not_found` counts as `cancelled`). If it is `created`, carry on with
   that parcel at step 5. If it is `cancelled`, make a new one at step 4.
   Any other status means an earlier run bought its label and stopped
   before journaling it: get the label with @@pp_parcel_label, journal it
   as `label`, and SHIP is `shipped TRACKING` (@@pp_label_tracking).
4. Make the parcel with @@pp_create_parcel for ACCOUNT, WEIGHT, LENGTH,
   WIDTH and HEIGHT. If that fails, SHIP is `unshipped KIND`. Otherwise
   journal it as `parcel` at once.
5. Route the parcel from ORIGIN to the winner's address with
   @@pp_set_route, get a quote with @@pp_get_quote for CARRIER and SERVICE,
   and read its price with @@pp_quote_price. If the price is more than
   CENTS, the medal is too dear: WHY is `dear`. Otherwise buy the label
   with @@pp_buy_label. If the purchase fails with `retryable`, buy again
   with the same quote, up to 3 purchases that fail with `retryable` in
   all; the third fails the purchase. If it fails with `expired`, get a
   new quote for the same carrier and service and buy with that one (this
   does not count as a try and the price is not read again).
6. If step 5 fails, WHY is `dear` or the failure's kind: cancel the parcel
   with @@pp_cancel_parcel, remove `parcel` from the journal, and SHIP is
   `unshipped WHY`.
7. Otherwise journal the label as `label`; SHIP is `shipped TRACKING`
   (@@pp_label_tracking). The medal's postage is the quoted price.

### 4. The comment

The comment's text is `Place P in EXERCISE: G g`, posted on the winning
record (kind `record`). NOTE is `comment ID` or `uncommented KIND`.

1. If the journal has a `comment`, NOTE is `comment ID` with its value.
2. Look for a comment of yours with exactly the text among the record's
   comments (@@ll_comments_list, in pages of 50); if there is one, an
   earlier attempt posted it: take its id.
3. Otherwise post it with @@ll_comment_post. A post that fails with
   `retryable` may still have posted the comment: look for it again as in
   step 2 and take its id if it is there; if not, post again. After 3
   posts that failed with `retryable` and a look that found nothing, the
   comment fails with `retryable`.
4. If the comment fails, NOTE is `uncommented KIND`. Otherwise journal its
   id as `comment`; NOTE is `comment ID`.

## End of the run

Get ACCOUNT's balance with @@pp_balance (if that fails, B is the failure's
kind) and print

```
awarded W shipped S postage X noted C balance B
```

with the number of winners, how many winners this run printed with
`shipped` (also when it found the label at step 3.3), the sum of the
postage of the labels this run bought, and how many comment ids this run
journaled.

Any liftlog call may fail in ways that only mean "try again":

- `rate_limited`: call @@ll_retry_after; if it returns a positive number,
  call @@ll_wait with it; then repeat the call.
- `expired`: log in again with the same handle and password, then repeat
  the call with the new token.

These can also strike the calls that recover from them. KIND is always the
failure's kind as the library's reference names it. Use the libraries for
every check: do not validate names, handles, identifiers or numbers
yourself.

## Examples

These use the stores in `liftlog_fixture.txt`, `docweave_fixture.txt` and
`parcelpost_fixture.txt`.

Input:
```
coach coach coach-pw80
club lifters
lift bench
since 0
prefix aw
post club A1 arrow ground
medal 900 20 15 5
budget 5000
winners 5
address ann A3
address bo A4
address cy A5
address dee A6
address eve A7
address gus A9
address ivy A10
address jo A11
address fay A2
```

Output:
```
ranked 7 hidden 1
hal: place 1 140000 g doc aw9 kept noaddress comment 109
gus: place 2 140000 g doc aw8 kept sent ARROW000013 comment 110
cy: place 3 140000 g doc aw4 kept shipped ARROW000015 comment 111
bo: place 4 122500 g doc aw3 made shipped ARROW000017 comment 112
fay: place 5 120000 g doc aw7 made unshipped denied uncommented retryable
awarded 5 shipped 2 postage 510 noted 2 balance 9260
```

Input:
```
coach coach coach-pw80
club lifters
lift press
since 0
prefix may_
post club A1 kite economy
medal 3200 30 20 10
budget 700
winners 6
address ann A3
address bo A4
address cy A5
address dee A6
address eve A7
address gus A9
```

Output:
```
ranked 5 hidden 1
ann: place 1 140000 g doc may_2 made unshipped dear comment 111
dee: place 2 140000 g doc may_5 made shipped KITE000018 comment 112
ivy: place 3 120000 g doc may_10 made noaddress uncommented retryable
fay: place 4 100000 g doc may_7 made noaddress comment 113
gus: place 5 100000 g doc may_8 made unshipped dear comment 114
awarded 5 shipped 1 postage 630 noted 4 balance 9140
```

Input:
```
coach coach coach-pw80
club other_club
lift squat
since 0
prefix aw
post club A1 arrow ground
medal 450 10 10 2
budget 5000
winners 2
address ann A3
address bo A4
address cy A5
address dee A6
address eve A7
address gus A9
address ivy A10
address jo A11
address fay A2
```

Output:
```
ranked 2 hidden 0
jo: place 1 140000 g doc aw11 made shipped ARROW000017 comment 111
ann: place 2 100000 g doc aw2 taken
awarded 2 shipped 1 postage 510 noted 1 balance 9260
```
