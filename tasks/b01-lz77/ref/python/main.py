import sys

lines = sys.stdin.read().split("\n")
head = lines[0].split()
out = []
if head[0] == "compress":
    s, w, mx = lines[1], int(head[1]), int(head[2])
    i, n = 0, len(s)
    out.append("")
    while i < n:
        best = off = 0
        for length in range(1, min(mx, n - 1 - i) + 1):
            # The end bound lets a match run past i but start no later than i - 1.
            j = s.rfind(s[i:i + length], max(0, i - w), i - 1 + length)
            if j < 0:
                break
            best, off = length, i - j
        out.append(f"{off} {best} {s[i + best]}")
        i += best + 1
    out[0] = str(len(out) - 1)
else:
    text = []
    for line in lines[2:2 + int(lines[1])]:
        off, length, c = line.split()
        for _ in range(int(length)):
            text.append(text[-int(off)])
        text.append(c)
    out.append("".join(text))
print("\n".join(out))
