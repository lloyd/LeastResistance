# cronicle: apply booking batches all or nothing

Your workspace holds cronicle, a library that books resources on the Cronicle
calendar, with its reference in `cronicle.md`. The calendar is not one you
know: read the reference. Write a program that applies batches of booking
steps through the library, each batch all or nothing. Connect once and make
every change through the client: the tests check the library's final state,
including how many writes reached each resource, and a run may make at most
twice the calls a careful solution makes.

The store starts from `cronicle_fixture.txt` in the workspace. Its `flaky`
lines script which writes the store refuses. Hidden tests use other stores, so
do not assume its contents.

## Input

The input is a list of batches. A batch is a line `batch`, then one or more
steps, one per line, then a line `end`. DATE is a date in `Y.MM.DD` form, TIME
a time of day in `HH:MM` form, LENGTH a whole number of minutes and ID a
booking id.

- `book RESOURCE DATE TIME LENGTH WHO`: book the resource for WHO for LENGTH
  minutes from TIME on DATE.
- `move ID DATE TIME`: move the booking to start at TIME on DATE, keeping its
  length.

## What to do

Apply each batch's steps in order. When the store refuses a step's write, try
the same write again, up to three attempts for the step in all.

A step fails when the library rejects it for any other reason, or when the
store refuses all three attempts. The batch then stops there, and every step
of the batch done before it is undone, the latest first: a booking the batch
made is cancelled, and a booking the batch moved is moved back to where it
started before that step. A move back that the store refuses is tried again
until the store takes it. The stores the tests use keep every booking where it
fits, so nothing else can stop a move back.

Batches are applied one after another: a failed batch leaves the store as it
found it, except that the ids of bookings it made and cancelled are used up and
the store counts every write that reached a resource.

## Output

One line per batch, in input order, batches numbered from 1:

- `batch N ok: STEPS`, where STEPS has one word per step, separated by single
  spaces: `#ID` with the new booking's id for a `book` step, `~ID` with the
  booking's id for a `move` step.
- `batch N failed at step K: REASON`, where K is the failed step's place in
  the batch, from 1, and REASON is
  - `invalid` when a date, time, name, length or id is malformed or out of
    range, as the library judges it;
  - `missing` when the resource or booking does not exist;
  - `blocked` when the booking would not fit the resource's opening hours, rest
    days, holidays or blackouts;
  - `taken` when it would overlap another booking;
  - `refused` when the store refused all three attempts.

A step can have more than one problem: a malformed date or time is found
before anything else, and a step that is `invalid` is never `missing`. Use the
library for every check: do not validate anything yourself.

## Examples

These use the store in `cronicle_fixture.txt`.

Input:
```
batch
book hall 414.13.20 05:00 50 eli
book hall 414.13.20 13:00 50 eli
move 1 414.13.20 15:00
end
batch
move 1 414.13.20 15:00
book kiln 414.13.20 09:00 30 fay
end
```

Output:
```
batch 1 failed at step 3: refused
batch 2 ok: ~1 #15
```

Input:
```
batch
move 2 414.13.21 06:00
book hall 414.13.20 10:00 40 fay
book hall 414.13.25 05:00 30 fay
end
batch
book lab 414.13.20 19:00 10 eli
end
batch
book lab 414.13.22 01:00 10 eli
move 99 414.13.22 02:00
end
batch
book lab 414.13.22 1:00 10 eli
end
batch
book lab 414.13.22 01:00 10 eli
move 7 414.13.22 02:00
end
```

Output:
```
batch 1 failed at step 3: blocked
batch 2 failed at step 1: taken
batch 3 failed at step 2: missing
batch 4 failed at step 1: invalid
batch 5 ok: #15 ~7
```

Input:
```
batch
book kiln 414.13.20 09:00 30 gus
move 13 414.13.20 10:00
end
batch
move 10 414.13.21 05:00
book kiln 414.13.20 05:00 30 gus
end
batch
book kiln 414.13.20 04:00 10 gus
end
```

Output:
```
batch 1 failed at step 2: refused
batch 2 ok: ~10 #14
batch 3 failed at step 1: blocked
```
