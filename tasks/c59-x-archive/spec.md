# pulse + kvtape: archive subscriptions behind a watermark

Your workspace holds two libraries: pulse, an event stream library, with its
reference in `pulse.md`, and kvtape, a store of append-only key-value tapes,
with its reference in `kvtape.md`. Write a program that drains the events
waiting on pulse subscriptions into tapes, acknowledging only what a tape
holds for good, so that a run that stops part way can simply be run again.
Connect to each library once and go through the clients for everything: the
tests check both libraries' final state, and a run may make at most twice
the calls a careful solution makes on each library.

The event store starts from `pulse_fixture.txt` and the tapes from
`kvtape_fixture.txt` in the workspace. Hidden tests use other stores, so do
not assume their contents.

## Tapes and watermarks

A subscription is archived to one tape. An event goes to the tape as a put
of the key `e:` followed by its id written with 10 digits (zero-padded, so
event 42 is `e:0000000042`) and its value. Events are written in batches in
ascending id order; after each batch a put of the key `upto` with the
batch's last event id makes the batch durable, and only then are the
batch's events acknowledged with one @@pu_ack through that id.

The tape's watermark is the value of its live key `upto`, or 0 if it has
none. Every event up to the watermark is on the tape for good. A run that
stopped part way can leave event puts after the last `upto` record; they are
not durable, and the program takes them back before writing: they are
exactly the live event keys above the watermark, and the last records on
the tape, so @@rewind cuts the tape back to just before them. Removing them
one by one with @@remove would add records instead of taking them back. It can also leave events up to
the watermark unacknowledged.

## Input

```
batch N
notify SOURCE
drain SUB TAPE
...
```

N is a positive integer, SUB an integer and SOURCE and TAPE are single
words, not necessarily valid names.

## Output

Handle the drain lines in order:

1. Attach a handler to SUB with @@pu_attach; the handler handles every
   event (and needs to record nothing). If attaching fails, print
   `SUB: KIND` and go on to the next line.
2. Check that TAPE exists with @@open; if it does not, create it. If either
   fails, print `SUB: KIND` and go on to the next line.
3. If the subscription has dead letters, redrive them with @@pu_redrive,
   repeating the call while it fails with `retryable`.
4. Read the watermark and count the live event keys above it with @@scan
   in pages of 100; D is how many. If D is not 0, @@rewind the tape to
   @@records minus D.
5. Read the pending events with @@pu_pending in pages of 100. If any are at
   or below the watermark, acknowledge them with one @@pu_ack through the
   watermark. Write the others in batches of N as above, acknowledging
   after each batch.
6. Print `SUB: dropped D wrote W acked A at C`: the records removed, the
   events written, the events acknowledged (the sum of what @@pu_ack
   returned) and the watermark at the end.
7. If W is not 0, publish W on SOURCE with @@pu_publish, repeating the call
   while it fails with `retryable`, and print `notified ID` with the event's
   id; if it fails otherwise, print `notify KIND`.

KIND is always the failure's kind as the library's reference names it.
After the last line print `archived T`, the sum of the events written.

Handlers stay attached until the program ends, so an event published later
in the run reaches an attached subscription's pending list. Use the
libraries for every check: do not validate names or ids yourself.

## Examples

These use the stores in `pulse_fixture.txt` and `kvtape_fixture.txt`.

Input:
```
batch 3
notify audit
drain 2 clicks_log
drain 3 dbl_log
drain 4 orders_log
```

Output:
```
2: dropped 2 wrote 8 acked 9 at 135
notified 140
3: dropped 0 wrote 7 acked 7 at 136
notified 142
4: dropped 0 wrote 5 acked 5 at 121
notified 144
archived 20
```

Input:
```
batch 2
notify audit
drain 5 both_log
drain 6 audit_log
drain 5 both_log
drain 9 lost_log
drain 4 Bad
```

Output:
```
5: dropped 0 wrote 2 acked 4 at 112
notified 140
6: dropped 0 wrote 2 acked 2 at 140
notified 142
5: conflict
9: not_found
4: invalid
archived 4
```

Input:
```
batch 100
notify dbl
drain 6 notes
drain 4 x
drain 2 clicks_log
```

Output:
```
6: dropped 0 wrote 1 acked 1 at 122
notify invalid
4: dropped 0 wrote 5 acked 5 at 121
notify invalid
2: dropped 2 wrote 8 acked 9 at 135
notify invalid
archived 14
```
