from collections import deque

MAX_SLICES = 10 ** 6


def schedule(q, jobs):
    """Yields (job number, finish time) in completion order."""
    rem = [b for _, b in jobs]
    queue, nxt, t, n = deque(), 0, 0, len(jobs)
    done = 0
    while done < n:
        while nxt < n and jobs[nxt][0] <= t:
            queue.append(nxt)
            nxt += 1
        if not queue:
            t = jobs[nxt][0]
            continue
        j = queue.popleft()
        r = min(q, rem[j])
        t += r
        rem[j] -= r
        while nxt < n and jobs[nxt][0] <= t:
            queue.append(nxt)
            nxt += 1
        if rem[j]:
            queue.append(j)
        else:
            done += 1
            yield j + 1, t


def solve(inp: str) -> str:
    tok = inp.split()
    n, q = int(tok[0]), int(tok[1])
    jobs = [(int(tok[2 + 2 * i]), int(tok[3 + 2 * i])) for i in range(n)]
    return "".join(f"{j} {t}\n" for j, t in schedule(q, jobs))


def fmt(q, jobs):
    return f"{len(jobs)} {q}\n" + "".join(f"{a} {b}\n" for a, b in jobs)


def slices(q, jobs):
    return sum(-(-b // q) for _, b in jobs)


def public():
    return [
        fmt(2, [(0, 3), (0, 1), (1, 2)]),
        fmt(3, [(5, 4), (20, 3), (21, 1)]),
        fmt(4, [(0, 4), (0, 4), (4, 1)]),
        fmt(1000000000, [(0, 1000000000), (999999999999, 7)]),
        fmt(1, [(0, 3), (1, 2), (1, 1), (2, 2)]),
    ]


def random_jobs(rng, n, q, span, burst):
    arrivals = sorted(rng.randint(0, span) for _ in range(n))
    return [(a, rng.randint(1, burst)) for a in arrivals]


def big(rng, n, q, spread):
    """Most jobs wait in the queue for a long time, so it stays near n long."""
    jobs = random_jobs(rng, n, q, spread, 9 * q)
    while slices(q, jobs) > MAX_SLICES:
        i = rng.randrange(n)
        jobs[i] = (jobs[i][0], rng.randint(1, q))
    return jobs


def hidden(rng):
    cases = []
    for _ in range(13):
        n, q = rng.randint(1, 12), rng.randint(1, 6)
        cases.append(fmt(q, random_jobs(rng, n, q, rng.choice([0, 5, 30, 200]), rng.choice([1, 3, 20]))))
    for _ in range(8):
        n, q = rng.randint(100, 5000), rng.randint(1, 1000)
        cases.append(fmt(q, random_jobs(rng, n, q, rng.choice([0, 10 ** 4, 10 ** 7, 10 ** 12]), rng.choice([q, 10 * q]))))
    for _ in range(2):
        q = rng.randint(1, 10 ** 9)
        cases.append(fmt(q, random_jobs(rng, 1000, q, 10 ** 12, 10 ** 9)))
    for _ in range(7):
        q = rng.randint(50, 200)
        cases.append(fmt(q, big(rng, 200000, q, rng.choice([0, 1000, 100000]))))
    rng.shuffle(cases)
    return cases
