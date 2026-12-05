# pulse: build a pipeline and watch it run

Your workspace holds pulse, an event stream library, with its reference in
`pulse.md`. Write a program that runs a script of commands against the
library: it builds streams, subscribes to some of them, publishes values and
advances the clock, printing every event its subscriptions receive. Connect
once and make every change through the client: the tests check the library's
final state, and a run may make at most twice the calls a careful solution
makes.

The store starts from `pulse_fixture.txt` in the workspace. Hidden tests use
other stores, so do not assume its contents.

## Input

One command per line. NAME, PARENT, LEFT, RIGHT, SOURCE and STREAM are
stream names; every other argument is an integer.

- `source NAME`: create a source with @@pu_open_source; print `ok`.
- `map NAME PARENT FACTOR OFFSET`, `filter NAME PARENT MODULUS REMAINDER`,
  `window NAME PARENT SIZE`, `debounce NAME PARENT QUIET`,
  `merge NAME LEFT RIGHT`: create a derived stream with the function of that
  kind (@@pu_map, @@pu_filter, @@pu_window, @@pu_debounce, @@pu_merge); print
  `ok`.
- `watch STREAM`: subscribe to the stream; print `watching STREAM as ID`
  with the new subscription's id.
- `publish SOURCE VALUE`: publish the value; print `published ID` with the
  event's id.
- `run TICKS`: advance the clock by TICKS; print `emitted N` with the number
  @@pu_advance returns.

## Output

Every subscription made by `watch` has a callback that prints
`got SUB ID TICK VALUE` (its subscription id, then the event's id, tick and
value) and reports the event as handled. Callback lines appear in the order
the library calls the callbacks, before the line of the command that caused
them.

A command that fails prints `error KIND`, where KIND is the library's error
kind (`invalid`, `not_found`, `conflict` or `retryable`), and changes nothing
else. Use the library for every check: do not validate names or numbers
yourself.

After the last command, close each subscription made by `watch`, in
ascending id order: acknowledge every event it received with one @@pu_ack
call through the last id it received (no call when it received nothing) and
print `SUB acked N` with the number acknowledged (0 when it received
nothing); then unsubscribe it and print `SUB closed`. Subscriptions already
in the store are left alone.

## Examples

These use the store in `pulse_fixture.txt`.

Input:
```
map tens clicks 10 0
watch tens
watch big
run 6
```

Output:
```
ok
watching tens as 7
watching big as 8
got 7 143 22 50
got 8 148 25 10
got 7 151 25 100
got 7 156 25 -30
emitted 17
7 acked 3
7 closed
8 acked 1
8 closed
```

Input:
```
source pings
window pairs pings 2
merge mix pings pairs
watch mix
publish pings 4
publish pings 7
publish orders 3
publish dbl 1
```

Output:
```
ok
ok
ok
watching mix as 7
got 7 141 20 4
published 140
got 7 143 20 7
got 7 145 20 11
published 142
error retryable
error invalid
7 acked 3
7 closed
```

Input:
```
map dbl clicks 2 0
filter odd clicks 0 1
debounce slow nope 3
watch Big
debounce slow temps 2
watch slow
watch temps
run 10
```

Output:
```
error conflict
error invalid
error not_found
error invalid
ok
watching slow as 7
watching temps as 8
got 8 143 22 18
got 7 146 24 18
got 8 156 27 21
got 8 157 28 22
got 7 158 30 22
emitted 23
7 acked 2
7 closed
8 acked 3
8 closed
```
