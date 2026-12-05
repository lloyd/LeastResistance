# Round-robin scheduler

Simulate a single CPU that runs jobs in round-robin order with a fixed time quantum, and print when each job finishes. Hidden tests reach the limits given under Input, and each must finish within 10 seconds.

## Simulation

Jobs are numbered 1 to `n` in input order. Job `i` arrives at time `a_i` and needs `b_i` units of CPU time. The clock starts at time 0 with an empty queue and an idle CPU. Repeat until every job has finished:

1. Append to the back of the queue, in job number order, every job that has arrived (`a_i <=` the current time) and has not been queued before.
2. If the queue is empty, set the clock to the arrival time of the next job that has not arrived yet, and go back to step 1.
3. Take the job at the front of the queue and run it for `r = min(q, remaining time of the job)` units: the clock advances by `r` and the job's remaining time falls by `r`.
4. Append to the back of the queue, in job number order, every job that has now arrived and has not been queued before. Jobs arriving during the slice, or at the very moment it ends, are queued before the job that just ran.
5. If the job that just ran still has time remaining, append it to the back of the queue. Otherwise it finishes at the current time.

## Input

- Line 1: `n` and `q`, separated by a space; 1 ≤ n ≤ 200000, 1 ≤ q ≤ 10^9.
- Then `n` lines, line `i` holding `a_i` and `b_i`; 0 ≤ a_i ≤ 10^12, 1 ≤ b_i ≤ 10^9, and the arrival times never decrease from one line to the next.

The total number of slices run in step 3, the sum of `ceil(b_i / q)`, is at most 1000000.

## Output

One line per job, in the order the jobs finish: the job number and its finish time, separated by a space.

## Examples

### Example 1

Input:
```
3 2
0 3
0 1
1 2
```

Output:
```
2 3
3 5
1 6
```

### Example 2

Input:
```
3 3
5 4
20 3
21 1
```

Output:
```
1 9
2 23
3 24
```

### Example 3

Input:
```
4 1
0 3
1 2
1 1
2 2
```

Output:
```
3 3
2 6
1 7
4 8
```
