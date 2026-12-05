# Discrete-event simulation of a multi-server queue

Simulate a queue with several servers, driven by an event queue ordered by time and then by the order in which events were scheduled, and print the event log and summary statistics. Every number is an exact integer or fraction.

You may use a library priority queue.

## Random numbers

All randomness comes from SplitMix64 on a 64-bit unsigned `state`, initialised to `seed`. Each call to `next()` does, with all arithmetic modulo 2^64 and `>>` a logical shift:

```
state = (state + 0x9E3779B97F4A7C15) mod 2^64
z = state
z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
return z xor (z >> 31)
```

The result is an unsigned 64-bit integer. Before the simulation, for customers `i = 1, 2, ..., N` in order, draw two numbers:

- the gap `next() mod A`; customer `i` arrives at time `arrival[i] = arrival[i−1] + gap`, with `arrival[0] = 0` (so gaps may be 0 and arrivals may coincide);
- the service time `service[i] = 1 + (next() mod S)`.

## The system

There are `c` servers numbered 1 to `c`, all idle at the start, and a FIFO waiting line holding at most `K` customers (not counting those in service).

## Events

An event is an arrival of customer `i`, or a departure of customer `i` from server `s`. Every scheduled event gets a sequence number from a counter that starts at 0 and increases by one with each event scheduled. The simulation repeatedly removes the pending event with the smallest time, and among equal times the smallest sequence number, and processes it, until none are pending. Each step below that prints writes one line to the event log, prefixed by the current time `t`.

Start by scheduling the arrival of customer 1 at `arrival[1]`.

**Arrival of customer `i` at time `t`:**

1. Print `t arrive i`.
2. If `i < N`, schedule the arrival of customer `i + 1` at `arrival[i+1]`.
3. If some server is idle, **start** customer `i` on the lowest-numbered idle server. Otherwise, if fewer than `K` customers are waiting, append `i` to the waiting line and print `t queue i`. Otherwise print `t reject i`; that customer leaves for good.

**Departure of customer `i` from server `s` at time `t`:**

1. Print `t depart i s`. Server `s` becomes idle.
2. If the waiting line is not empty, remove its first customer and **start** it on server `s`.

**Start customer `j` on server `s` at time `t`:** print `t start j s`, make server `s` busy, and schedule the departure of `j` from `s` at `t + service[j]`. The customer's wait is `t − arrival[j]`.

## Input

One line: `N c K A S seed`, with 1 ≤ N ≤ 30000, 1 ≤ c ≤ 100, 0 ≤ K ≤ N, 1 ≤ A ≤ 10^6, 1 ≤ S ≤ 10^6 and 0 ≤ seed < 2^63.

## Output

The event log, one line per printed step, then the summary:

- `served X rejected Y`: the number of customers who started service, and who were rejected.
- `wait total W max M mean F`: the sum and the maximum of the waits of served customers, and the mean wait `W / X`.
- `queue max L`: the largest number of customers ever in the waiting line at once.
- `end T`: the time of the last event processed.
- For each server `s` from 1 to `c`: `server s served k busy B utilization U`, where `k` is the number of customers it started, `B` the sum of their service times, and `U = B / T`.

A fraction `F` or `U` is printed in lowest terms as `p/q` with `q ≥ 1`, even when `q = 1` (so zero is `0/1`).

## Examples

### Example 1

Input:
```
5 2 1 4 10 1
```

Output:
```
1 arrive 1
1 start 1 1
3 arrive 2
3 start 2 2
4 arrive 3
4 queue 3
5 arrive 4
5 reject 4
5 arrive 5
5 reject 5
9 depart 2 2
9 start 3 2
11 depart 1 1
18 depart 3 2
served 3 rejected 2
wait total 5 max 5 mean 5/3
queue max 1
end 18
server 1 served 1 busy 10 utilization 5/9
server 2 served 2 busy 15 utilization 5/6
```

### Example 2

Input:
```
8 3 2 1 4 7
```

Output:
```
0 arrive 1
0 start 1 1
0 arrive 2
0 start 2 2
0 arrive 3
0 start 3 3
0 arrive 4
0 queue 4
0 arrive 5
0 queue 5
0 arrive 6
0 reject 6
0 arrive 7
0 reject 7
0 arrive 8
0 reject 8
1 depart 1 1
1 start 4 1
2 depart 3 3
2 start 5 3
4 depart 2 2
4 depart 4 1
4 depart 5 3
served 5 rejected 3
wait total 3 max 2 mean 3/5
queue max 2
end 4
server 1 served 2 busy 4 utilization 1/1
server 2 served 1 busy 4 utilization 1/1
server 3 served 2 busy 4 utilization 1/1
```

### Example 3

Input:
```
10 2 3 5 8 123456789
```

Output:
```
2 arrive 1
2 start 1 1
2 arrive 2
2 start 2 2
5 arrive 3
5 queue 3
5 arrive 4
5 queue 4
6 arrive 5
6 queue 5
8 depart 2 2
8 start 3 2
9 depart 1 1
9 start 4 1
10 arrive 6
10 queue 6
13 arrive 7
13 queue 7
14 depart 4 1
14 start 5 1
14 arrive 8
14 queue 8
14 arrive 9
14 reject 9
14 arrive 10
14 reject 10
15 depart 3 2
15 start 6 2
20 depart 5 1
20 start 7 1
22 depart 6 2
22 start 8 2
26 depart 7 1
27 depart 8 2
served 8 rejected 2
wait total 35 max 8 mean 35/8
queue max 3
end 27
server 1 served 4 busy 24 utilization 8/9
server 2 served 4 busy 25 utilization 25/27
```
