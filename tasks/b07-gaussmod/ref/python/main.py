import sys

tok = sys.stdin.read().split()
p, n, m = int(tok[0]), int(tok[1]), int(tok[2])
vals = [int(t) % p for t in tok[3:3 + n * (m + 1)]]
rows = [vals[i * (m + 1):(i + 1) * (m + 1)] for i in range(n)]
piv = []
for col in range(m + 1):
    r = len(piv)
    k = next((i for i in range(r, n) if rows[i][col]), None)
    if k is None:
        continue
    rows[r], rows[k] = rows[k], rows[r]
    inv = pow(rows[r][col], p - 2, p)
    pr = rows[r] = [v * inv % p for v in rows[r]]
    for i in range(n):
        f = rows[i][col]
        if i != r and f:
            rows[i] = [(v - f * w) % p for v, w in zip(rows[i], pr, strict=True)]
    piv.append(col)
if piv and piv[-1] == m:
    print(f"rank {len(piv) - 1}\nnone")
    sys.exit()
out = [f"rank {len(piv)}", "unique" if len(piv) == m else "many"]
x = [0] * m
for i, c in enumerate(piv):
    x[c] = rows[i][m]
out.append(" ".join(map(str, x)))
for f in sorted(set(range(m)) - set(piv)):
    v = [0] * m
    v[f] = 1
    for i, c in enumerate(piv):
        v[c] = -rows[i][f] % p
    out.append(" ".join(map(str, v)))
print("\n".join(out))
