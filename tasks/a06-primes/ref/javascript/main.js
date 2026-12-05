const N = 2000100;
const sieve = new Uint8Array(N).fill(1);
const cnt = new Int32Array(N);
const primes = [];
for (let i = 2; i * i < N; i++) if (sieve[i]) for (let j = i * i; j < N; j += i) sieve[j] = 0;
for (let i = 2; i < N; i++) {
  if (sieve[i]) primes.push(i);
  cnt[i] = primes.length;
}
const out = [];
for (const t of require("fs").readFileSync(0, "utf8").split(/\s+/).filter(Boolean).slice(1)) {
  const c = cnt[+t];
  out.push(`${c} ${primes[c] - primes[c - 1]}`);
}
process.stdout.write(out.join("\n") + "\n");
