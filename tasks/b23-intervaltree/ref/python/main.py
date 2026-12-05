import sys

LO, HI, MX, H, L, R = range(6)


def h(n):
    return n[H] if n else 0


def fix(n):
    n[H] = 1 + max(h(n[L]), h(n[R]))
    n[MX] = max(n[HI], n[L][MX] if n[L] else n[HI], n[R][MX] if n[R] else n[HI])


def rot_right(n):
    x = n[L]
    n[L], x[R] = x[R], n
    fix(n)
    fix(x)
    return x


def rot_left(n):
    x = n[R]
    n[R], x[L] = x[L], n
    fix(n)
    fix(x)
    return x


def balance(n):
    fix(n)
    b = h(n[L]) - h(n[R])
    if b > 1:
        if h(n[L][L]) < h(n[L][R]):
            n[L] = rot_left(n[L])
        return rot_right(n)
    if b < -1:
        if h(n[R][R]) < h(n[R][L]):
            n[R] = rot_right(n[R])
        return rot_left(n)
    return n


def insert(n, k):
    if n is None:
        return [k[0], k[1], k[1], 1, None, None]
    if k < (n[LO], n[HI]):
        n[L] = insert(n[L], k)
    else:
        n[R] = insert(n[R], k)
    return balance(n)


def delete(n, k):
    nk = (n[LO], n[HI])
    if k < nk:
        n[L] = delete(n[L], k)
    elif k > nk:
        n[R] = delete(n[R], k)
    elif n[L] is None:
        return n[R]
    elif n[R] is None:
        return n[L]
    else:
        s = n[R]
        while s[L]:
            s = s[L]
        n[LO], n[HI] = s[LO], s[HI]
        n[R] = delete(n[R], (s[LO], s[HI]))
    return balance(n)


def contains(n, k):
    while n and k != (n[LO], n[HI]):
        n = n[L] if k < (n[LO], n[HI]) else n[R]
    return n is not None


def query(n, a, b, out):
    if n is None or n[MX] < a:
        return out
    query(n[L], a, b, out)
    if n[LO] <= b:
        if n[HI] >= a:
            out.append(f"{n[LO]},{n[HI]}")
        query(n[R], a, b, out)
    return out


def pre(n, out):
    if n:
        out.append(f"{n[LO]},{n[HI]},{n[MX]}")
        pre(n[L], out)
        pre(n[R], out)
    return out


root, size, out = None, 0, []
lines = sys.stdin.read().split("\n")
for line in lines[1:int(lines[0]) + 1]:
    op, *args = line.split()
    nums = [int(x) for x in args]
    if op in ("insert", "delete"):
        k = tuple(nums)
        has = contains(root, k)
        if op == "insert":
            if not has:
                root, size = insert(root, k), size + 1
            out.append("exists" if has else "added")
        else:
            if has:
                root, size = delete(root, k), size - 1
            out.append("deleted" if has else "missing")
    elif op in ("stab", "overlap"):
        out.append(" ".join(query(root, nums[0], nums[-1], [])) or "none")
    elif op == "size":
        out.append(str(size))
    else:
        out.append(" ".join(pre(root, ["tree:"])))
print("\n".join(out))
