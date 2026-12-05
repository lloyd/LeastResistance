import sys

d = sys.stdin.read().split()
r, c, k = int(d[0]), int(d[1]), int(d[2])
m = [d[3 + i * c:3 + (i + 1) * c] for i in range(r)]
for _ in range(k % 4):
    m = [list(row) for row in zip(*m[::-1], strict=True)]
s = []
top, bot, lef, rig = 0, len(m) - 1, 0, len(m[0]) - 1
while top <= bot and lef <= rig:
    s += m[top][lef:rig + 1]
    s += [m[i][rig] for i in range(top + 1, bot + 1)]
    if top < bot:
        s += m[bot][lef:rig][::-1]
    if lef < rig:
        s += [m[i][lef] for i in range(bot - 1, top, -1)]
    top, bot, lef, rig = top + 1, bot - 1, lef + 1, rig - 1
print("\n".join([" ".join(row) for row in m] + [" ".join(s)]))
