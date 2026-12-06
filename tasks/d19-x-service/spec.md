# quant + cronicle + kvtape: book machine services from meter readings

Your workspace holds three libraries: quant, exact arithmetic on quantities
with registers and series of readings (`quant.md`), cronicle, a resource
booking calendar (`cronicle.md`), and kvtape, a store of append-only
key-value tapes (`kvtape.md`). Write a program that keeps a fleet of
machines serviced: it adds up each machine's meter readings since its last
service, books a service slot on the machine's resource once the usage
reaches the machine's service interval, and notices when a booked service
has taken place. The program runs again and again as days go by, and a run
may have stopped part way, so the tape is where it keeps its progress and
no machine ever holds two service bookings.

Connect to each library once and go through the clients for everything: the
tests check all three libraries' final state, and a run may make at most
twice the calls a careful solution makes on each library. The stores start
from `quant_fixture.txt`, `cronicle_fixture.txt` and `kvtape_fixture.txt`
in the workspace. Hidden tests use other stores, so do not assume their
contents.

## Input

```
tape TAPE
today DATE
machine NAME SERIES RESOURCE AMOUNT UNIT LENGTH
decommission NAME
...
```

The first two lines come in this order, then any number of `machine` and
`decommission` lines in any order. DATE is cronicle date text `Y.MM.DD`; AMOUNT
and LENGTH are integers; every other value is a single word, not
necessarily a valid name.

## Setup

1. Check that TAPE exists with @@open; if it does not, create it. If either
   fails, print `tape: KIND` and stop.
2. Read DATE with @@cr_parse_date and get its day number with
   @@cr_day_number; if either fails, print `today: KIND` and stop. NOW is
   the start of that day, its day number times 1000.

## A machine line

The machine's service interval is AMOUNT UNIT; the tape keeps two keys for
it: `from:NAME`, the index of the first reading of SERIES since its last
service (0 when the key is not live), and `job:NAME`, the id of its booked
service, if it has one. Print `NAME: KIND` and go on to the next line if a
step below fails in a way it does not handle.

1. Make the interval with @@qu_make.
2. Read `from:NAME` and `job:NAME` with @@get.
3. If the machine has a job, look the booking up with @@cr_booking. If it
   is gone (`not_found`), remove `job:NAME` (@@remove): the machine has no
   job. If it stops at or before NOW, the service took place: put
   `from:NAME` with the length of SERIES (@@qu_series_length; 0 when the
   series does not exist), remove `job:NAME`, print `NAME: serviced JOB`,
   and go on with the new `from:NAME` and no job.
4. The usage is the sum of the readings of SERIES from index `from:NAME`
   on, read with @@qu_readings in pages of 100 (no readings when the series
   does not exist). Add them up in order with @@qu_add, starting from 0 in
   UNIT. When an add fails with `inexact`, convert the running total to the
   reading's unit with @@qu_convert in mode `exact` and add the reading to
   that. A reading is odd when its add fails with `overflow`, or the
   conversion or the second add fails with `inexact` or `overflow`: leave
   it out and keep the total as it was.
5. The machine is due when the usage is at least the interval
   (@@qu_compare). Store the usage in the register `use_NAME` with
   @@qu_store; when that fails with `busy`, store again, up to 3 stores in
   all. If the store fails for good, the machine is `unsaved` with the kind
   of the last failure.
6. The machine's status:
   - `waiting JOB` if it still has a job;
   - else `ok` if it is not due;
   - else it needs a service, and its status comes from booking one, below.
7. Print `NAME: STATUS USAGE of INTERVAL`, each quantity written as its
   amount, a space and its unit, followed by ` odd N` when N readings were
   odd and ` unsaved KIND` when the store failed.

To book a service on RESOURCE:

1. A crashed run may have booked the service without writing the job down.
   Read the resource's bookings from NOW on with @@cr_bookings, from NOW up
   to NOW + 100000, in pages of 20 (each page starting just after the start
   of the last booking read). Read each resource once per run, the first
   time a machine needs it, and keep the list up to date with the bookings
   you make and cancel. If the read fails, the status is `unbooked KIND`
   for every machine needing that resource.
2. If one of them is for NAME (its `who`), the first of those is the
   machine's: put `job:NAME` with its id; the status is `adopted ID`.
3. Otherwise find a slot with @@cr_first_fit from NOW for LENGTH minutes
   (`not_found`: the status is `unbooked full`) and book it for NAME with
   @@cr_book, from the slot's start for LENGTH minutes. If the calendar
   refuses the write (`refused`), book again, up to 3 tries in all. Put
   `job:NAME` with the new id; the status is `booked ID`. Any other
   failure of either call makes the status `unbooked KIND` (`refused` after
   3 refusals).

## A decommission line

The machine leaves the fleet. If @@get of `job:NAME` fails other than with
`not_found`, print `NAME: KIND` and go on to the next line. If it has a job,
cancel the booking with @@cr_cancel (a booking that is gone is fine) and
remove `job:NAME`. Remove `from:NAME` if it is live (try @@remove; it fails
with `not_found` if not). Remove the register `use_NAME` with @@qu_clear
(`not_found` is fine); retry `busy` as for a store. Print `NAME: retired`,
followed by ` cancelled JOB` when a booking was cancelled and
` unsaved KIND` when clearing failed for good.

## End of the run

If the tape holds more than twice as many records (@@records) as live keys
(@@size), compact it with @@compact and print `compacted N` with what it
returned. Then print
`checked C due D booked B adopted A serviced S retired R`: the machine lines
that printed a status, how many of those needed a booking, how many were
booked and adopted, the services found to have taken place and the decommission
lines that printed `retired`.

KIND is always the failure's kind as the library's reference names it. Use
the libraries for every check: do not validate names, dates, units or
amounts yourself.

## Examples

These use the stores in `quant_fixture.txt`, `cronicle_fixture.txt` and
`kvtape_fixture.txt`.

Input:
```
tape fleet
today 415.02.14
machine press press_hours bay 12 h 300
machine lathe lathe_hours bay 600 min 200
machine mill mill_hours shop_a 9 h 400
machine saw saw_hours shop_a 40 h 100
machine kiln kiln_temp yard 5 h 300
machine pump pump_hours bay 8 h 250
```

Output:
```
press: serviced 60
press: ok 0 h of 12 h
lathe: serviced 61
lathe: ok 0 min of 600 min
mill: serviced 62
mill: ok 0 h of 9 h
saw: ok 94886 s of 40 h unsaved busy
kiln: mismatch
pump: booked 64 1171 min of 8 h
compacted 6
checked 5 due 1 booked 1 adopted 0 serviced 3 retired 0
```

Input:
```
tape fleet
today 415.02.08
machine press press_hours bay 12 h 300
machine lathe lathe_hours bay 600 min 200
machine mill mill_hours shop_a 9 h 400
machine saw saw_hours shop_a 40 h 100
machine kiln kiln_temp yard 5 h 300
machine pump pump_hours bay 8 h 250
```

Output:
```
press: waiting 60 29 h of 12 h
lathe: waiting 61 64381 tck of 600 min
mill: waiting 62 54489 tck of 9 h
saw: ok 94886 s of 40 h unsaved busy
kiln: mismatch
pump: adopted 63 1171 min of 8 h
checked 5 due 1 booked 0 adopted 1 serviced 0 retired 0
```

Input:
```
tape fleet
today 415.02.14
machine press press_hours bay 12 h 300
machine lathe lathe_hours bay 600 min 200
machine mill mill_hours shop_a 9 h 400
decommission pump
decommission drill
machine saw saw_hours shop_a 40 h 100
```

Output:
```
press: serviced 60
press: ok 0 h of 12 h
lathe: serviced 61
lathe: ok 0 min of 600 min
mill: serviced 62
mill: ok 0 h of 9 h
pump: retired
drill: retired
saw: ok 94886 s of 40 h unsaved busy
compacted 6
checked 4 due 0 booked 0 adopted 0 serviced 3 retired 2
```
