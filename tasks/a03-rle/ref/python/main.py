import re
import sys

lines = sys.stdin.read().split("\n")
out = []
for line in lines[1:int(lines[0]) + 1]:
    op, s = line.split()
    if op == "E":
        out.append("".join(f"{len(m[0])}{m[1]}" for m in re.finditer(r"([A-Za-z])\1*", s)))
    else:
        out.append("".join(c * int(n) for n, c in re.findall(r"(\d+)(\D)", s)))
print("\n".join(out))
