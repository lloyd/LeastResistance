import sys
from collections import deque


def main():
    tok = sys.stdin.buffer.read().split()
    n, q = int(tok[0]), int(tok[1])
    arrive = [int(x) for x in tok[2:2 + 2 * n:2]]
    rem = [int(x) for x in tok[3:3 + 2 * n:2]]
    queue = deque()
    out = []
    nxt = t = done = 0
    while done < n:
        while nxt < n and arrive[nxt] <= t:
            queue.append(nxt)
            nxt += 1
        if not queue:
            t = arrive[nxt]
            continue
        j = queue.popleft()
        r = rem[j] if rem[j] < q else q
        t += r
        rem[j] -= r
        while nxt < n and arrive[nxt] <= t:
            queue.append(nxt)
            nxt += 1
        if rem[j]:
            queue.append(j)
        else:
            done += 1
            out.append(f"{j + 1} {t}\n")
    sys.stdout.write("".join(out))


main()
