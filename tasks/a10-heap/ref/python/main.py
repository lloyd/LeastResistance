import sys

lines = sys.stdin.read().split("\n")
a, out = [], []
for line in lines[1:int(lines[0]) + 1]:
    op = line.split()
    if op[0] == "push":
        a.append(int(op[1]))
        i = len(a) - 1
        while i > 0 and a[(i - 1) // 2] > a[i]:
            p = (i - 1) // 2
            a[p], a[i] = a[i], a[p]
            i = p
    elif op[0] in ("pop", "peek") and not a:
        out.append("empty")
    elif op[0] == "peek":
        out.append(str(a[0]))
    elif op[0] == "pop":
        out.append(str(a[0]))
        last = a.pop()
        if a:
            a[0], i = last, 0
            while 2 * i + 1 < len(a):
                c = 2 * i + 1
                if c + 1 < len(a) and a[c + 1] < a[c]:
                    c += 1
                if a[c] >= a[i]:
                    break
                a[c], a[i] = a[i], a[c]
                i = c
    elif op[0] == "size":
        out.append(str(len(a)))
    else:
        out.append(" ".join(["heap:", *map(str, a)]))
print("\n".join(out))
