import heapq
import sys
from math import gcd

M64 = (1 << 64) - 1
n, c, k, amax, smax, state = map(int, sys.stdin.read().split())


def rand():
    global state
    state = (state + 0x9E3779B97F4A7C15) & M64
    z = state
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


def frac(a, b):
    g = gcd(a, b)
    return f"{a // g}/{b // g}"


arr, svc, t = [0], [0], 0
for _ in range(n):
    t += rand() % amax
    arr.append(t)
    svc.append(1 + rand() % smax)

out, events, seq = [], [], 0
idle = [True] * (c + 1)
served, busy = [0] * (c + 1), [0] * (c + 1)
queue, qhead = [], 0
wait_total = wait_max = qmax = now = rejected = 0


def schedule(time, i, s):
    global seq
    heapq.heappush(events, (time, seq, i, s))
    seq += 1


def start(i, s):
    global wait_total, wait_max
    out.append(f"{now} start {i} {s}")
    idle[s] = False
    served[s] += 1
    busy[s] += svc[i]
    wait_total += now - arr[i]
    wait_max = max(wait_max, now - arr[i])
    schedule(now + svc[i], i, s)


schedule(arr[1], 1, 0)
while events:
    now, _, i, s = heapq.heappop(events)
    if s == 0:
        out.append(f"{now} arrive {i}")
        if i < n:
            schedule(arr[i + 1], i + 1, 0)
        free = next((j for j in range(1, c + 1) if idle[j]), 0)
        if free:
            start(i, free)
        elif len(queue) - qhead < k:
            queue.append(i)
            qmax = max(qmax, len(queue) - qhead)
            out.append(f"{now} queue {i}")
        else:
            rejected += 1
            out.append(f"{now} reject {i}")
    else:
        out.append(f"{now} depart {i} {s}")
        idle[s] = True
        if qhead < len(queue):
            qhead += 1
            start(queue[qhead - 1], s)
x = sum(served)
out.append(f"served {x} rejected {rejected}")
out.append(f"wait total {wait_total} max {wait_max} mean {frac(wait_total, x)}")
out.append(f"queue max {qmax}")
out.append(f"end {now}")
for s in range(1, c + 1):
    out.append(f"server {s} served {served[s]} busy {busy[s]} utilization {frac(busy[s], now)}")
print("\n".join(out))
