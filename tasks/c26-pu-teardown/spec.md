# pulse: tear down a stream and everything downstream

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that deletes streams together with every stream
derived from them, after cleaning up every subscription on them so the
library lets them go. Connect once and make every change through the client:
the tests check the library's final state, and a run may make at most twice
the calls a careful solution makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One stream name per line. Process the lines in order.

## Output

For a line NAME, first ask the library for the streams derived directly from
NAME. If it reports that no stream has the name, print `NAME missing`; if it
reports the name as malformed, print `NAME invalid`; either way go on to the
next line. Otherwise print `teardown NAME` and delete NAME and every stream
derived from it, directly or through other streams, in this order: visit
NAME; visiting a stream first visits each stream derived directly from it
that has not been visited yet, in ascending name order, and then deletes the
stream itself. Every stream is visited once, even when it is derived from
several of the streams being deleted. Ask the library for each stream's
derived streams once.

Before deleting a stream, clean up each subscription on it, in ascending id
order:

1. Discard its backlog with @@pu_skip_backlog; call the result B.
2. Attach a handler that handles an event when its value is 0 or more and
   fails it otherwise.
3. Redrive its dead letters. A redrive that fails with `retryable` is
   retried right away, with at most 3 @@pu_redrive calls in all. If one
   succeeds, call what it returns M.
4. If all 3 failed, or the handler failed any event during the redrive,
   discard the dead letters with @@pu_purge and call the result P;
   otherwise make no call and let P be 0.
5. Acknowledge every pending event with one @@pu_ack call; call the result A.
6. Unsubscribe it.

Then print `  sub ID skipped B redriven M purged P acked A`, or
`  sub ID skipped B stalled purged P acked A` if all 3 redrives failed.

After a stream's subscriptions, delete it with @@pu_drop_stream and print
`  dropped STREAM`. Lines that start with spaces start with exactly two.

Read the list of subscriptions and the stream each is on once, at the start.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
clicks
```

Output:
```
teardown clicks
  sub 1 skipped 0 stalled purged 2 acked 0
  dropped big
  dropped both
  sub 3 skipped 2 redriven 0 purged 0 acked 0
  dropped dbl
  dropped trio
  sub 2 skipped 0 redriven 0 purged 1 acked 2
  dropped clicks
```

Input:
```
temps
```

Output:
```
teardown temps
  sub 6 skipped 1 redriven 0 purged 0 acked 0
  dropped calm
  sub 4 skipped 0 redriven 2 purged 0 acked 3
  dropped temps
```

Input:
```
orders
both
ghost
Bad!
```

Output:
```
teardown orders
  dropped both
  dropped orders
both missing
ghost missing
Bad! invalid
```
