import heapq
import sys


def main():
    tok = sys.stdin.buffer.read().split()
    q = int(tok[0])
    # A sorted list would shift up to half a million entries on every add;
    # two heaps make each command O(log n). low is a max-heap (values negated)
    # holding the smaller ceil(m/2) values, so its top is the median.
    low, high, out = [], [], []
    push, pop = heapq.heappush, heapq.heappop
    for t in tok[1:1 + q]:
        if t == b"?":
            out.append(-low[0])
            continue
        if t == b"-":
            pop(low)
        else:
            x = int(t)
            if low and x > -low[0]:
                push(high, x)
            else:
                push(low, -x)
        if len(low) > len(high) + 1:
            push(high, -pop(low))
        elif len(low) < len(high):
            push(low, -pop(high))
    sys.stdout.write("\n".join(map(str, out)) + "\n")


main()
