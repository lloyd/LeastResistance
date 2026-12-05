import math
import struct
import sys


def short(x):
    if math.isinf(x):
        return "-inf" if x < 0 else "inf"
    sign = "-" if math.copysign(1.0, x) < 0 else ""
    if x == 0:
        return sign + "0"
    # repr gives the shortest round-tripping digits; only its layout must change.
    mant, _, e = repr(abs(x)).partition("e")
    whole, _, frac = mant.partition(".")
    digits = (whole + frac).lstrip("0")
    d = digits.rstrip("0")
    p = int(e or 0) - len(frac) + len(digits) - 1
    n = len(d)
    if -5 <= p <= 14:
        if p >= n - 1:
            return sign + d + "0" * (p - n + 1)
        if p >= 0:
            return sign + d[:p + 1] + "." + d[p + 1:]
        return sign + "0." + "0" * (-p - 1) + d
    return sign + d[0] + ("." + d[1:] if n > 1 else "") + "e" + ("+" if p >= 0 else "-") + str(abs(p))


def inf_or(x, text):
    if math.isinf(x):
        return "-inf" if x < 0 else "inf"
    return text()


def run(line):
    op, *a = line.split(" ")
    x = float(a[0])
    if op == "short":
        return short(x)
    if op == "fix":
        return inf_or(x, lambda: "%.*f" % (int(a[1]), x))
    if op == "sci":
        return inf_or(x, lambda: "%.*e" % (int(a[1]), x))
    if op == "bits":
        return "%016x" % struct.unpack("<Q", struct.pack("<d", x))[0]
    if op == "next":
        return short(math.nextafter(x, math.inf))
    if op == "add":
        return short(x + float(a[1]))
    return short(x * float(a[1]))


def main():
    lines = sys.stdin.read().split("\n")
    sys.stdout.write("".join(run(c) + "\n" for c in lines[1:1 + int(lines[0])]))


main()
