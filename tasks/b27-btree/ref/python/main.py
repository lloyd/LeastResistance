import sys
from bisect import bisect_left


def main():
    lines = sys.stdin.read().split("\n")
    t, q = map(int, lines[0].split())
    root = [[], []]
    out = []

    def find(k):
        x = root
        while True:
            i = bisect_left(x[0], k)
            if i < len(x[0]) and x[0][i] == k:
                return True
            if not x[1]:
                return False
            x = x[1][i]

    def split(x, i):
        c = x[1][i]
        right = [c[0][t:], c[1][t:]]
        x[0].insert(i, c[0][t - 1])
        x[1].insert(i + 1, right)
        del c[0][t - 1:], c[1][t:]

    def insert(k):
        nonlocal root
        if len(root[0]) == 2 * t - 1:
            root = [[], [root]]
            split(root, 0)
        x = root
        while x[1]:
            i = bisect_left(x[0], k)
            if len(x[1][i][0]) == 2 * t - 1:
                split(x, i)
                if k > x[0][i]:
                    i += 1
            x = x[1][i]
        x[0].insert(bisect_left(x[0], k), k)

    def merge(x, i):
        a, b = x[1][i], x[1][i + 1]
        a[0] += [x[0].pop(i)] + b[0]
        a[1] += b[1]
        del x[1][i + 1]
        return a

    def delete(k):
        nonlocal root
        x = root
        while True:
            i = bisect_left(x[0], k)
            if i < len(x[0]) and x[0][i] == k:
                if not x[1]:
                    del x[0][i]
                    return
                y, z = x[1][i], x[1][i + 1]
                if len(y[0]) >= t:
                    w = y
                    while w[1]:
                        w = w[1][-1]
                    k = x[0][i] = w[0][-1]
                    x = y
                elif len(z[0]) >= t:
                    w = z
                    while w[1]:
                        w = w[1][0]
                    k = x[0][i] = w[0][0]
                    x = z
                else:
                    x = merge(x, i)
            else:
                c = x[1][i]
                if len(c[0]) == t - 1:
                    if i > 0 and len(x[1][i - 1][0]) >= t:
                        s = x[1][i - 1]
                        c[0].insert(0, x[0][i - 1])
                        x[0][i - 1] = s[0].pop()
                        if s[1]:
                            c[1].insert(0, s[1].pop())
                    elif i < len(x[0]) and len(x[1][i + 1][0]) >= t:
                        s = x[1][i + 1]
                        c[0].append(x[0][i])
                        x[0][i] = s[0].pop(0)
                        if s[1]:
                            c[1].append(s[1].pop(0))
                    elif i < len(x[0]):
                        c = merge(x, i)
                    else:
                        c = merge(x, i - 1)
                x = c
            if not root[0] and root[1]:
                root = root[1][0]

    for line in lines[1:1 + q]:
        op, *arg = line.split()
        if op == "dump":
            parts, st = [], [root]
            while st:
                x = st.pop()
                parts.append("[" + " ".join(map(str, x[0])) + "]")
                st += reversed(x[1])
            out.append(" ".join(parts))
            continue
        k = int(arg[0])
        if op == "find":
            out.append("yes" if find(k) else "no")
        elif op == "insert" and not find(k):
            insert(k)
        elif op == "delete" and find(k):
            delete(k)
    sys.stdout.write("".join(s + "\n" for s in out))



main()
