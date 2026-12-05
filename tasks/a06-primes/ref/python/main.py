import sys
from itertools import accumulate

N = 2000100
sieve = bytearray([1]) * N
sieve[0] = sieve[1] = 0
for i in range(2, int(N ** 0.5) + 1):
    if sieve[i]:
        sieve[i * i::i] = bytes(len(range(i * i, N, i)))
primes = [i for i in range(N) if sieve[i]]
cnt = list(accumulate(sieve))
out = []
for n in map(int, sys.stdin.buffer.read().split()[1:]):
    c = cnt[n]
    out.append(f"{c} {primes[c] - primes[c - 1]}")
print("\n".join(out))
