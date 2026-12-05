import sys

n_str, s = sys.stdin.read().split()
n = int(n_str)
rank = [ord(c) for c in s]
k = 1
while True:
    # Byte values reach 122, so the multiplier must exceed both n and 123.
    key = [rank[i] * (n + 128) + (rank[i + k] + 1 if i + k < n else 0) for i in range(n)]
    pos = {v: i for i, v in enumerate(sorted(set(key)))}
    rank = list(map(pos.__getitem__, key))
    if len(pos) == n:
        break
    k *= 2
sa = [0] * n
for i, r in enumerate(rank):
    sa[r] = i
lcp, h = [0] * n, 0
for i in range(n):
    if rank[i] == 0:
        h = 0
        continue
    j = sa[rank[i] - 1]
    while i + h < n and j + h < n and s[i + h] == s[j + h]:
        h += 1
    lcp[rank[i]] = h
    h = max(h - 1, 0)
print(n * (n + 1) // 2 - sum(lcp))
print(*sa)
print(*lcp)
