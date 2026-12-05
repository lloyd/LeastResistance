import re
import sys
from collections import Counter

k, _, text = sys.stdin.read().partition("\n")
counts = Counter(re.findall(r"[a-z]+", text.lower()))
print("".join(f"{w} {n}\n" for w, n in sorted(counts.items(), key=lambda x: (-x[1], x[0]))[:int(k)]), end="")
