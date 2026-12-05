import math
from fractions import Fraction
import struct


def neg(x):
    return math.copysign(1.0, x) < 0


def short(x):
    if math.isinf(x):
        return "-inf" if x < 0 else "inf"
    sign = "-" if neg(x) else ""
    if x == 0:
        return sign + "0"
    m, _, e = repr(abs(x)).partition("e")
    whole, _, frac = m.partition(".")
    digits = (whole + frac).lstrip("0")
    exp10 = int(e or 0) - len(frac)
    stripped = digits.rstrip("0")
    exp10 += len(digits) - len(stripped)
    d, n = stripped, len(stripped)
    p = exp10 + n - 1
    if -5 <= p <= 14:
        if p >= n - 1:
            body = d + "0" * (p - n + 1)
        elif p >= 0:
            body = d[:p + 1] + "." + d[p + 1:]
        else:
            body = "0." + "0" * (-p - 1) + d
    else:
        body = d[0] + ("." + d[1:] if n > 1 else "") + "e" + ("+" if p >= 0 else "-") + str(abs(p))
    return sign + body


def special(x):
    return ("-inf" if x < 0 else "inf") if math.isinf(x) else None


def fix(x, k):
    return special(x) or "%.*f" % (k, x)


def sci(x, k):
    return special(x) or "%.*e" % (k, x)


def bits(x):
    return "%016x" % struct.unpack("<Q", struct.pack("<d", x))[0]


def run(line):
    op, *a = line.split(" ")
    x = float(a[0])
    if op == "short":
        return short(x)
    if op == "fix":
        return fix(x, int(a[1]))
    if op == "sci":
        return sci(x, int(a[1]))
    if op == "bits":
        return bits(x)
    if op == "next":
        return short(math.nextafter(x, math.inf))
    if op == "add":
        return short(x + float(a[1]))
    return short(x * float(a[1]))


def solve(inp: str) -> str:
    lines = inp.split("\n")
    return "".join(run(c) + "\n" for c in lines[1:1 + int(lines[0])])


def fmt(cmds):
    return f"{len(cmds)}\n" + "".join(c + "\n" for c in cmds)


EX1 = ["short 0.1", "short 100", "short 1e15", "short 123456789012345.6", "short 0.00001", "short 0.0000012",
       "short -0", "short 5e-324", "short 1e400", "short 2.5E-3", "short .5", "short +7."]
EX2 = ["fix 0.125 2", "fix 0.375 2", "fix 2.5 0", "fix 3.5 0", "fix -0.001 2", "fix 1e22 0", "fix 0.1 20",
       "sci 2.5 0", "sci 12345 2", "sci -0 3", "sci 1e-310 4"]
EX3 = ["bits 1", "bits -0", "bits 9007199254740993", "next 0", "next -5e-324", "next 1.7976931348623157e308",
       "add 0.1 0.2", "add 9007199254740992 1", "mul 4294967296 4294967296", "add -0 -0", "mul 1e200 -1e200"]


def public():
    return [
        fmt(EX1),
        fmt(EX2),
        fmt(EX3),
        fmt(["short 7.120236347223045e-307", "short 9007199254740993", "fix 1.0625 3", "sci 0.0001234565 5",
             "fix -1e-400 3", "bits 2.4703282292062328e-324", "next 1e15", "add 9007199254740993 2",
             "mul -0 7", "short 0.000012345678901234567890123"]),
        fmt(["short 1e14", "short 100000000000000.5", "short 1e-5", "short 9.9999e-6", "fix 1e21 1",
             "sci 9.995 2", "sci 1e23 0", "bits -1e400", "next -0", "next 1e400", "add 1e308 1e308"]),
    ]


def fbits(u):
    return struct.unpack("<d", struct.pack("<Q", u))[0]


def spell(rng, x):
    """A decimal spelling of x that parses back to exactly x, in one of the allowed shapes."""
    if math.isinf(x):
        return rng.choice(["1e400", "2E309", "17976931348623159" + "0" * 292]) if x > 0 else "-1e999"
    r = rng.random()
    if r < 0.4:
        s = repr(x)
    elif r < 0.55:
        s = "%.*e" % (rng.randint(17, 30), x)
    elif r < 0.65 and abs(x) < 1e25:
        s = "%.*f" % (rng.randint(0, 40) if abs(x) >= 1e-4 else 340, x)
        if float(s) != x:
            s = repr(x)
    elif r < 0.75:
        s = repr(x).upper()
    else:
        s = repr(x)
    if s.endswith(".0"):
        s = rng.choice([s, s[:-1], s[:-2]])
    if s.startswith("0.") and len(s) > 2 and rng.random() < 0.3:
        s = s[1:]
    if not s.startswith("-") and rng.random() < 0.1:
        s = "+" + s
    if rng.random() < 0.05 and not s.startswith(("-", "+")):
        s = "00" + s
    assert bits(float(s)) == bits(x), (s, x)
    return s


POW2 = [2.0 ** k for k in range(-1074, 1024)]
NASTY = [7.120236347223045e-307, 7.291122019556398e-304, 8.209073602596753e-289, 5.641232424577593e-278,
         5.858190679279809e-244, 7.678447687145631e-239, 1.7976931348623157e308, 2.2250738585072014e-308,
         2.225073858507201e-308, 5e-324, 1e-323, 9007199254740992.0, 9007199254740994.0, 1e15, 1e14,
         999999999999999.9, 99999999999999.98, 1e-5, 9.99999999999999e-6, 1.0000000000000002, 0.30000000000000004,
         0.1, 1 / 3, 2 / 3, 123456789012345.67, 4.35, 0.15, 1e21, 1e22, 1e23, 2.0 ** -25, 563938105061730.25]


def double(rng):
    r = rng.random()
    if r < 0.2:
        x = rng.choice(POW2)
    elif r < 0.3:
        x = rng.choice(NASTY)
    elif r < 0.5:
        x = fbits(rng.getrandbits(63) % (0x7FF << 52))
    elif r < 0.65:
        x = rng.uniform(-1, 1) * 10 ** rng.randint(-8, 18)
    elif r < 0.8:
        x = float(rng.randint(-10 ** 6, 10 ** 6)) / rng.choice([1, 2, 4, 8, 10, 100, 1000, 1024])
    elif r < 0.9:
        x = float(rng.choice([0, 1, 3, 7, 2 ** 53 - 1, 2 ** 53, 2 ** 53 + 2, 2 ** 62, 2 ** 63, 2 ** 64, 10 ** 15, 10 ** 16]))
    else:
        x = rng.choice([0.0, -0.0, math.inf, -math.inf, fbits(rng.randint(1, 1 << 52))])
    if math.isinf(x) or rng.random() < 0.5:
        return x
    return -x


def tie(rng):
    """A double n / 2^j and a digit count at which rounding its exact value meets a half."""
    while True:
        j = rng.randint(0, 30)
        n = rng.randrange(1, 1 << rng.randint(1, 45), 2)
        if j == 0:
            n *= 5
        exact = str(n * 5 ** j)
        if rng.random() < 0.5 and j >= 1:
            return n / 2 ** j, j - 1, "fix"
        if 2 <= len(exact) <= 42:
            return n / 2 ** j, len(exact) - 2, "sci"


def int_spell(rng):
    return str(rng.choice([rng.randint(-1000, 1000), rng.randint(-2 ** 53, 2 ** 53), 2 ** 53 + rng.randint(-3, 3),
                           rng.randint(2 ** 60, 2 ** 63 - 1), 2 ** 63 - 1, -2 ** 63, 2 ** 32, 2 ** 31 + 1, 3037000500,
                           10 ** 18 + 1, 2 ** 64 + 1]))


def command(rng):
    op = rng.choice(["short", "short", "fix", "sci", "bits", "next", "add", "mul"])
    if op in ("fix", "sci") and rng.random() < 0.35:
        x, k, op = tie(rng)
        if rng.random() < 0.5:
            x = -x
        return f"{op} {spell(rng, x)} {k}"
    if op in ("add", "mul"):
        while True:
            if rng.random() < 0.4:
                a, b = int_spell(rng), int_spell(rng)
            else:
                a, b = spell(rng, double(rng)), spell(rng, double(rng))
            if not math.isnan(float(a) + float(b)) and not math.isnan(float(a) * float(b)):
                return f"{op} {a} {b}"
    if op in ("short", "bits", "next") and rng.random() < 0.15:
        return f"{op} {int_spell(rng)}"
    x = spell(rng, double(rng))
    if op == "fix":
        k = rng.randint(0, 30)
        if abs(float(x)) > 1e300:
            k = min(k, 10)
        return f"fix {x} {k}"
    if op == "sci":
        return f"sci {x} {rng.randint(0, 30)}"
    return f"{op} {x}"


def long_spell(rng):
    """Hundreds of digits near the midpoint of two neighbouring doubles."""
    x = abs(double(rng))
    if math.isinf(x) or x == 0 or x == 1.7976931348623157e308:
        x = 1.5
    hi = math.nextafter(x, math.inf)
    mid = (Fraction(x) + Fraction(hi)) / 2
    exp = 0
    while mid >= 10:
        mid /= 10
        exp += 1
    while mid < 1:
        mid *= 10
        exp -= 1
    digits = str(mid.numerator * 10 ** 780 // mid.denominator)
    digits = digits[:-1] + rng.choice("0123456789")
    if rng.random() < 0.3:
        digits = digits[:rng.randint(17, 60)]
    return digits[0] + "." + digits[1:] + f"e{exp}"


def hidden(rng):
    cases = []
    for i in range(40):
        n = rng.choice([10, 100, 1000]) if i < 34 else 5000
        cmds = [command(rng) for _ in range(n)]
        for _ in range(n // 20):
            cmds.insert(rng.randrange(len(cmds)), rng.choice(["short", "bits", "next"]) + " " + long_spell(rng))
        if i < 3:
            lo = 30 * i
            cmds += [f"short {spell(rng, x)}" for x in POW2[lo * 24:(lo + 30) * 24 if i < 2 else None]]
        cases.append(fmt(cmds))
    return cases
