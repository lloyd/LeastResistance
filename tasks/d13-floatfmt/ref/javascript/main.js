const f64 = new Float64Array(1);
const u64 = new BigUint64Array(f64.buffer);
const bitsOf = (x) => {
  f64[0] = x;
  return u64[0];
};
const fromBits = (b) => {
  u64[0] = b;
  return f64[0];
};
const negative = (x) => bitsOf(x) >> 63n === 1n;
const infText = (x) => (x < 0 ? "-inf" : "inf");

// |x| = m * 2^e exactly.
const decompose = (x) => {
  const b = bitsOf(x), field = Number((b >> 52n) & 0x7ffn), frac = b & ((1n << 52n) - 1n);
  return field === 0 ? [frac, -1074] : [frac | (1n << 52n), field - 1075];
};

// num / den rounded to the nearest integer, ties to even.
const roundDiv = (num, den) => {
  const q = num / den, r2 = 2n * (num % den);
  return r2 > den || (r2 === den && q % 2n === 1n) ? q + 1n : q;
};

// |x| * 10^s rounded half-even; toFixed and toExponential round ties away from zero instead.
const scaled = (x, s) => {
  const [m, e] = decompose(x);
  let num = m, den = 1n;
  if (e >= 0) num <<= BigInt(e);
  else den <<= BigInt(-e);
  if (s >= 0) num *= 10n ** BigInt(s);
  else den *= 10n ** BigInt(-s);
  return roundDiv(num, den);
};

const sign = (x) => (negative(x) ? "-" : "");

const fix = (x, k) => {
  if (!Number.isFinite(x)) return infText(x);
  const s = scaled(x, k).toString().padStart(k + 1, "0");
  return sign(x) + (k ? s.slice(0, s.length - k) + "." + s.slice(s.length - k) : s);
};

// Whether |x| >= 10^p, compared exactly.
const atLeastPow10 = (x, p) => {
  const [m, e] = decompose(x);
  const left = (m << BigInt(Math.max(e, 0))) * 10n ** BigInt(Math.max(-p, 0));
  return left >= (10n ** BigInt(Math.max(p, 0))) << BigInt(Math.max(-e, 0));
};

const sci = (x, k) => {
  if (!Number.isFinite(x)) return infText(x);
  let p = 0, q = 0n;
  if (x !== 0) {
    // Math.log10 can be off by one next to a power of ten.
    p = Math.floor(Math.log10(Math.abs(x)));
    while (!atLeastPow10(x, p)) p--;
    while (atLeastPow10(x, p + 1)) p++;
    q = scaled(x, k - p);
    if (q === 10n ** BigInt(k + 1)) {
      q /= 10n;
      p++;
    }
  }
  const d = q.toString().padStart(k + 1, "0");
  const exp = String(Math.abs(p)).padStart(2, "0");
  return `${sign(x)}${d[0]}${k ? "." + d.slice(1) : ""}e${p < 0 ? "-" : "+"}${exp}`;
};

const short = (x) => {
  if (!Number.isFinite(x)) return infText(x);
  if (x === 0) return sign(x) + "0";
  // toExponential() with no argument prints the shortest round-tripping digits.
  const [mant, ex] = Math.abs(x).toExponential().split("e");
  const d = mant.replace(".", ""), p = Number(ex), n = d.length;
  let body;
  if (p >= -5 && p <= 14) {
    if (p >= n - 1) body = d + "0".repeat(p - n + 1);
    else if (p >= 0) body = d.slice(0, p + 1) + "." + d.slice(p + 1);
    else body = "0." + "0".repeat(-p - 1) + d;
  } else body = d[0] + (n > 1 ? "." + d.slice(1) : "") + "e" + (p < 0 ? "-" : "+") + Math.abs(p);
  return sign(x) + body;
};

const next = (x) => {
  if (x === Infinity) return x;
  if (x === 0) return fromBits(1n);
  return fromBits(negative(x) ? bitsOf(x) - 1n : bitsOf(x) + 1n);
};

const run = (line) => {
  const [op, a, b] = line.split(" ");
  const x = Number(a);
  switch (op) {
    case "short":
      return short(x);
    case "fix":
      return fix(x, Number(b));
    case "sci":
      return sci(x, Number(b));
    case "bits":
      return bitsOf(x).toString(16).padStart(16, "0");
    case "next":
      return short(next(x));
    case "add":
      return short(x + Number(b));
    default:
      return short(x * Number(b));
  }
};

const lines = require("fs").readFileSync(0, "utf8").split("\n");
process.stdout.write(lines.slice(1, 1 + Number(lines[0])).map(run).join("\n") + "\n");
