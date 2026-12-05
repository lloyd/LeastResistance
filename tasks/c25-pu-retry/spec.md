# pulse: a session script with retries

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that runs a session script against the library:
subscribing and attaching handlers, publishing and scheduling values,
advancing the clock and working through acknowledgements and dead letters.
Some calls fail with `retryable` a few times before they succeed, and the
script must retry them. Connect once and make every change through the
client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Handlers

Every handler this program gives the library (to @@pu_subscribe or
@@pu_attach) belongs to one subscription. It handles an event when the
event's value is 0 or more and fails it otherwise, and it prints
`got SUB ID VALUE ok` or `got SUB ID VALUE fail` (its subscription id, then
the event's id and value). Handler lines appear in the order the library
calls the handlers, before the line of the command that caused them.

## Input

One command per line. SUB, ID, TICK, TICKS and VALUE are integers; STREAM
and SOURCE are stream names.

- `watch STREAM`: subscribe a handler; print `watching STREAM as SUB`.
- `attach SUB`: attach a handler; print `attached SUB handled N` with N from
  @@pu_attach.
- `detach SUB`: detach it; print `detached SUB`.
- `status SUB`: print `SUB on STREAM attached` or `SUB on STREAM detached`.
- `publish SOURCE VALUE`: publish; print `published ID tries K`, where K is
  the number of @@pu_publish calls it took.
- `at SOURCE TICK VALUE`: schedule the value; print `scheduled`.
- `cancel SOURCE TICK`: cancel what is scheduled on the source at TICK;
  print `cancelled N`.
- `run TICKS`: advance the clock; print `emitted N`.
- `next`: print `next TICK`, the tick @@pu_next_due returns, or `next none`
  if nothing is due.
- `now`: print `now TICK`.
- `redrive SUB`: redrive the dead letters; print
  `redriven SUB moved N tries K`, where K is the number of @@pu_redrive calls
  it took.
- `nack SUB ID`: move a pending event to the dead letters; print `nacked`.
- `ack SUB`: acknowledge every pending event of the subscription with one
  @@pu_ack call; print `acked N`.

## Retries and errors

`publish` and `redrive` retry a call that fails with `retryable` right away,
making at most 3 calls in all; if the third also fails with `retryable`,
print `gave up after 3 tries`.

Any other failure prints `error KIND`, where KIND is the library's error kind
(`invalid`, `not_found`, `conflict` or `retryable`), and the command does
nothing else. Use the library for every check: do not validate names, ids or
numbers yourself.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
attach 4
redrive 4
status 4
ack 4
status 5
redrive 2
```

Output:
```
attached 4 handled 0
got 4 110 30 ok
got 4 112 31 ok
redriven 4 moved 2 tries 3
4 on temps attached
acked 3
error not_found
error conflict
```

Input:
```
watch orders
publish orders 7
publish orders -8
at orders 21 3
next
run 3
now
ack 7
```

Output:
```
watching orders as 7
got 7 140 7 ok
published 140 tries 3
got 7 142 -8 fail
published 142 tries 1
scheduled
next 21
got 7 144 3 ok
got 7 150 40 ok
emitted 8
now 23
acked 3
```

Input:
```
attach 2
nack 2 104
nack 2 104
redrive 2
detach 2
detach 2
redrive 2
ack 2
```

Output:
```
attached 2 handled 0
nacked
error not_found
got 2 99 -5 fail
got 2 104 10 ok
redriven 2 moved 1 tries 1
detached 2
error conflict
error conflict
acked 2
```
