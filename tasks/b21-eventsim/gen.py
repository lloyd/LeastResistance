import heapq
from math import gcd

M64 = (1 << 64) - 1


def splitmix(state):
    while True:
        state = (state + 0x9E3779B97F4A7C15) & M64
        z = state
        z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
        z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
        yield z ^ (z >> 31)


def frac(a, b):
    g = gcd(a, b)
    return f"{a // g}/{b // g}"


def solve(inp: str) -> str:
    n, c, k, amax, smax, seed = map(int, inp.split())
    rnd = splitmix(seed)
    arr, svc, t = [], [], 0
    for _ in range(n):
        t += next(rnd) % amax
        arr.append(t)
        svc.append(1 + next(rnd) % smax)
    out = []
    events, seq = [], 0

    def schedule(time, kind, i, s):
        nonlocal seq
        heapq.heappush(events, (time, seq, kind, i, s))
        seq += 1

    idle = [True] * c
    served, busy = [0] * c, [0] * c
    queue, qhead = [], 0
    wait_total = wait_max = qmax = last = 0
    nserved = rejected = 0

    def start(i, s, now):
        nonlocal wait_total, wait_max, nserved
        out.append(f"{now} start {i + 1} {s + 1}")
        idle[s] = False
        served[s] += 1
        busy[s] += svc[i]
        nserved += 1
        w = now - arr[i]
        wait_total += w
        wait_max = max(wait_max, w)
        schedule(now + svc[i], 1, i, s)

    schedule(arr[0], 0, 0, -1)
    while events:
        now, _, kind, i, s = heapq.heappop(events)
        last = now
        if kind == 0:
            out.append(f"{now} arrive {i + 1}")
            if i + 1 < n:
                schedule(arr[i + 1], 0, i + 1, -1)
            free = next((j for j in range(c) if idle[j]), None)
            if free is not None:
                start(i, free, now)
            elif len(queue) - qhead < k:
                queue.append(i)
                qmax = max(qmax, len(queue) - qhead)
                out.append(f"{now} queue {i + 1}")
            else:
                rejected += 1
                out.append(f"{now} reject {i + 1}")
        else:
            out.append(f"{now} depart {i + 1} {s + 1}")
            idle[s] = True
            if qhead < len(queue):
                qhead += 1
                start(queue[qhead - 1], s, now)
    out.append(f"served {nserved} rejected {rejected}")
    out.append(f"wait total {wait_total} max {wait_max} mean {frac(wait_total, nserved)}")
    out.append(f"queue max {qmax}")
    out.append(f"end {last}")
    for s in range(c):
        out.append(f"server {s + 1} served {served[s]} busy {busy[s]} utilization {frac(busy[s], last)}")
    return "\n".join(out) + "\n"


def public():
    return ["5 2 1 4 10 1\n", "6 1 0 3 5 42\n", "8 3 2 1 4 7\n", "10 2 3 5 8 123456789\n", "1 4 0 1 1 0\n"]


def hidden(rng):
    cases = []
    for i in range(45):
        if i < 3:
            n = 30000
        else:
            n = rng.choice([1, 2, 5, 12, 40, 200, 1000, 3000])
        c = rng.choice([1, 1, 2, 3, 4, 8, 20, 100])
        k = rng.choice([0, 1, 2, 5, 20, n])
        a = rng.choice([1, 2, 3, 5, 10, 100, 1000000])
        load = rng.choice([0.5, 1, 1.5, 3])
        s = max(1, min(1000000, int(a * c * load / 2) + rng.randint(0, 2)))
        seed = rng.getrandbits(63)
        cases.append(f"{n} {c} {k} {a} {s} {seed}\n")
    return cases
