import sys


def main():
    key, col, L, R, P, S = [0], [0], [0], [0], [0], [0]
    C = (L, R)
    root = 0
    out = []

    def rot(x, d):
        nonlocal root
        a, b = C[1 - d], C[d]
        y = a[x]
        m = b[y]
        a[x] = m
        if m:
            P[m] = x
        p = P[x]
        P[y] = p
        if p == 0:
            root = y
        elif L[p] == x:
            L[p] = y
        else:
            R[p] = y
        b[y] = x
        P[x] = y
        S[y] = S[x]
        S[x] = S[L[x]] + S[R[x]] + 1

    def find(k):
        n = root
        while n and key[n] != k:
            n = L[n] if k < key[n] else R[n]
        return n

    def transplant(u, v):
        nonlocal root
        p = P[u]
        if p == 0:
            root = v
        elif L[p] == u:
            L[p] = v
        else:
            R[p] = v
        P[v] = p

    def insert(k):
        nonlocal root
        if find(k):
            return
        z = len(key)
        key.append(k)
        col.append(1)
        L.append(0)
        R.append(0)
        S.append(1)
        p, n = 0, root
        while n:
            S[n] += 1
            p = n
            n = L[n] if k < key[n] else R[n]
        P.append(p)
        if p == 0:
            root = z
        elif k < key[p]:
            L[p] = z
        else:
            R[p] = z
        while col[P[z]]:
            p = P[z]
            g = P[p]
            d = 0 if L[g] == p else 1
            y = C[1 - d][g]
            if col[y]:
                col[p] = col[y] = 0
                col[g] = 1
                z = g
            else:
                if z == C[1 - d][p]:
                    z = p
                    rot(z, d)
                col[P[z]] = 0
                col[P[P[z]]] = 1
                rot(P[P[z]], 1 - d)
        col[root] = 0

    def delete(k):
        z = find(k)
        if not z:
            return
        y = z
        if L[z] and R[z]:
            y = R[z]
            while L[y]:
                y = L[y]
        n = P[y]
        while n:
            S[n] -= 1
            n = P[n]
        orig = col[y]
        if not L[z]:
            x = R[z]
            transplant(z, x)
        elif not R[z]:
            x = L[z]
            transplant(z, x)
        else:
            x = R[y]
            if P[y] == z:
                P[x] = y
            else:
                transplant(y, x)
                R[y] = R[z]
                P[R[y]] = y
            transplant(z, y)
            L[y] = L[z]
            P[L[y]] = y
            col[y] = col[z]
            S[y] = S[z]
        if orig:
            return
        while x != root and not col[x]:
            p = P[x]
            d = 0 if x == L[p] else 1
            w = C[1 - d][p]
            if col[w]:
                col[w] = 0
                col[p] = 1
                rot(p, d)
                w = C[1 - d][p]
            if not col[L[w]] and not col[R[w]]:
                col[w] = 1
                x = p
            else:
                if not col[C[1 - d][w]]:
                    col[C[d][w]] = 0
                    col[w] = 1
                    rot(w, 1 - d)
                    w = C[1 - d][p]
                col[w] = col[p]
                col[p] = 0
                col[C[1 - d][w]] = 0
                rot(p, d)
                x = root
        col[x] = 0

    lines = sys.stdin.read().split("\n")
    for line in lines[1:1 + int(lines[0])]:
        op, *arg = line.split()
        v = int(arg[0]) if arg else 0
        if op == "insert":
            insert(v)
        elif op == "delete":
            delete(v)
        elif op == "rank":
            r, n = 0, root
            while n:
                if key[n] < v:
                    r += S[L[n]] + 1
                    n = R[n]
                else:
                    n = L[n]
            out.append(str(r))
        elif op == "select":
            if v > S[root]:
                out.append("none")
                continue
            n = root
            while v != S[L[n]] + 1:
                if v <= S[L[n]]:
                    n = L[n]
                else:
                    v -= S[L[n]] + 1
                    n = R[n]
            out.append(str(key[n]))
        else:
            parts, st = [], [root] if root else []
            while st:
                n = st.pop()
                parts.append(f"{key[n]}{'R' if col[n] else 'B'}")
                if R[n]:
                    st.append(R[n])
                if L[n]:
                    st.append(L[n])
            out.append(" ".join(["tree:", *parts]))
    sys.stdout.write("".join(s + "\n" for s in out))



main()
